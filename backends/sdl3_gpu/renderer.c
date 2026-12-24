/* Rakit UI SDL3 GPU backend. See rakit_ui_sdl3_gpu.h. */
#include "rakit_ui_sdl3_gpu.h"

#include "frame.h"
#include "glyph_coverage_frag_msl.h"
#include "glyph_coverage_frag_spv.h"
#include "glyph_frag_msl.h"
#include "glyph_frag_spv.h"
#include "gradient_frag_msl.h"
#include "gradient_frag_spv.h"
#include "nine_slice_frag_msl.h"
#include "nine_slice_frag_spv.h"
#include "rakit_ui.h"
#include "rounded_box_frag_msl.h"
#include "rounded_box_frag_spv.h"
#include "scissor.h"
#include "shadow_frag_msl.h"
#include "shadow_frag_spv.h"
#include "solid_frag_msl.h"
#include "solid_frag_spv.h"
#include "solid_vert_msl.h"
#include "solid_vert_spv.h"
#include "texture_updates.h"
#include "textured_frag_msl.h"
#include "textured_frag_spv.h"
#include "uniforms.h"

#include <SDL3/SDL.h>
#include <stddef.h>
#include <stdint.h>

/* A texture of the library: the texture handle points to it. */
typedef struct renderer_texture {
    SDL_GPUTexture* texture;
    /* The bytes of each pixel: 1 for R8, 4 for RGBA8. */
    Uint32 pixel_size;
} renderer_texture;

/* The pipelines of all materials for one format of the color target. */
typedef struct pipeline_set {
    SDL_GPUGraphicsPipeline* solid;
    SDL_GPUGraphicsPipeline* glyph;
    SDL_GPUGraphicsPipeline* coverage;
    SDL_GPUGraphicsPipeline* textured;
    SDL_GPUGraphicsPipeline* rounded_box;
    SDL_GPUGraphicsPipeline* shadow;
    SDL_GPUGraphicsPipeline* gradient;
    SDL_GPUGraphicsPipeline* nine_slice;
} pipeline_set;

/* The texture of the picture of an opacity group. */
typedef struct group_picture {
    SDL_GPUTexture* texture;
    Uint32 width;
    Uint32 height;
} group_picture;

struct rkui_sdl3_gpu_renderer {
    SDL_GPUDevice* device;
    pipeline_set pipelines;
    /* The format of the pictures of the opacity groups. When it is the format
     * of the color target, the pictures use `pipelines`, and
     * `picture_pipelines` is all null. */
    SDL_GPUTextureFormat picture_format;
    int shares_pipelines;
    pipeline_set picture_pipelines;
    /* The pictures of the opacity groups of the last upload. */
    group_picture* pictures;
    Uint32 picture_count;
    Uint32 picture_capacity;
    /* The pictures of the upload before, while an upload finds new ones. */
    group_picture* old_pictures;
    SDL_GPUSampler* sampler;
    /* Images repeat: background-repeat. */
    SDL_GPUSampler* repeat_sampler;
    /* The texture updates from the library since the last upload. The
     * library makes them during rkui_update, outside of a command buffer. */
    rkui_backend_texture_updates updates;
    SDL_GPUTransferBuffer* texture_transfer;
    Uint32 texture_transfer_capacity;
    /* True when the host could not keep a texture update: the texture can
     * have wrong pixels. */
    int lost_update;
    /* The GPU buffers and the transfer buffer grow when a draw list needs
     * more room. Each capacity is in bytes. */
    SDL_GPUBuffer* vertex_buffer;
    Uint32 vertex_capacity;
    SDL_GPUBuffer* index_buffer;
    Uint32 index_capacity;
    SDL_GPUTransferBuffer* transfer_buffer;
    Uint32 transfer_capacity;
    /* A copy of the commands of the last upload. */
    rkui_backend_frame frame;
    int uploaded;
};

/* The size of the color target, for the vertex shader. */
typedef struct target_uniform {
    float width;
    float height;
} target_uniform;

/* One shader in each format that the backend has. */
typedef struct shader_code {
    const unsigned char* spirv;
    size_t spirv_size;
    /* MSL source text, with no zero at the end. */
    const unsigned char* msl;
    size_t msl_size;
} shader_code;

#define SHADER_CODE(name) {name##_spv, name##_spv_size, name##_msl, name##_msl_size}

/* The shader format to use on `device`: SPIR-V if the device accepts it, else
 * MSL (Metal). Gives SDL_GPU_SHADERFORMAT_INVALID for a device that accepts
 * neither. */
static SDL_GPUShaderFormat choose_shader_format(SDL_GPUDevice* device) {
    const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(device);
    if ((formats & SDL_GPU_SHADERFORMAT_SPIRV) != 0) {
        return SDL_GPU_SHADERFORMAT_SPIRV;
    }
    if ((formats & SDL_GPU_SHADERFORMAT_MSL) != 0) {
        return SDL_GPU_SHADERFORMAT_MSL;
    }
    return SDL_GPU_SHADERFORMAT_INVALID;
}

static SDL_GPUShader* create_shader(SDL_GPUDevice* device, SDL_GPUShaderFormat format,
                                    const shader_code* code, SDL_GPUShaderStage stage,
                                    Uint32 uniform_buffers, Uint32 samplers) {
    SDL_GPUShaderCreateInfo info;
    SDL_zero(info);
    if (format == SDL_GPU_SHADERFORMAT_MSL) {
        /* Metal does not accept "main" as a function name, so slangc gives
         * the entry point another name. */
        info.code_size = code->msl_size;
        info.code = code->msl;
        info.entrypoint = "main_0";
    } else {
        info.code_size = code->spirv_size;
        info.code = code->spirv;
        info.entrypoint = "main";
    }
    info.format = format;
    info.stage = stage;
    info.num_uniform_buffers = uniform_buffers;
    info.num_samplers = samplers;
    return SDL_CreateGPUShader(device, &info);
}

/* Makes the pipeline of a material: the vertex shader of all materials and
 * the fragment shader `code`, with `samplers` samplers and two uniform
 * buffers (the material data and the clip). */
static SDL_GPUGraphicsPipeline* create_pipeline(SDL_GPUDevice* device,
                                                SDL_GPUShaderFormat shader_format,
                                                SDL_GPUTextureFormat color_format,
                                                const shader_code* code, Uint32 samplers) {
    static const shader_code vertex_code = SHADER_CODE(solid_vert);
    SDL_GPUShader* vertex_shader =
        create_shader(device, shader_format, &vertex_code, SDL_GPU_SHADERSTAGE_VERTEX, 1, 0);
    SDL_GPUShader* fragment_shader =
        create_shader(device, shader_format, code, SDL_GPU_SHADERSTAGE_FRAGMENT, 2, samplers);
    SDL_GPUGraphicsPipeline* pipeline = NULL;
    if (vertex_shader != NULL && fragment_shader != NULL) {
        SDL_GPUVertexBufferDescription buffer;
        SDL_GPUVertexAttribute attributes[3];
        SDL_GPUColorTargetDescription target;
        SDL_GPUGraphicsPipelineCreateInfo info;

        SDL_zero(buffer);
        buffer.slot = 0;
        buffer.pitch = sizeof(rkui_vertex);
        buffer.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

        SDL_zeroa(attributes);
        attributes[0].location = 0;
        attributes[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
        attributes[0].offset = offsetof(rkui_vertex, x);
        attributes[1].location = 1;
        attributes[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
        attributes[1].offset = offsetof(rkui_vertex, u);
        attributes[2].location = 2;
        attributes[2].format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM;
        attributes[2].offset = offsetof(rkui_vertex, color);

        /* The vertex colors have alpha that is not premultiplied. */
        SDL_zero(target);
        target.format = color_format;
        target.blend_state.enable_blend = true;
        target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        target.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;

        SDL_zero(info);
        info.vertex_shader = vertex_shader;
        info.fragment_shader = fragment_shader;
        info.vertex_input_state.vertex_buffer_descriptions = &buffer;
        info.vertex_input_state.num_vertex_buffers = 1;
        info.vertex_input_state.vertex_attributes = attributes;
        info.vertex_input_state.num_vertex_attributes = 3;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.target_info.color_target_descriptions = &target;
        info.target_info.num_color_targets = 1;
        pipeline = SDL_CreateGPUGraphicsPipeline(device, &info);
    }
    /* The pipeline keeps what it needs from the shaders. */
    if (vertex_shader != NULL) {
        SDL_ReleaseGPUShader(device, vertex_shader);
    }
    if (fragment_shader != NULL) {
        SDL_ReleaseGPUShader(device, fragment_shader);
    }
    return pipeline;
}

/* Makes the pipelines of all materials for a color target. Gives 0 on
 * failure; release_pipelines() releases the ones that it made. */
static int create_pipelines(SDL_GPUDevice* device, SDL_GPUShaderFormat format,
                            SDL_GPUTextureFormat color_format, pipeline_set* out) {
    static const shader_code solid = SHADER_CODE(solid_frag);
    static const shader_code glyph = SHADER_CODE(glyph_frag);
    static const shader_code coverage = SHADER_CODE(glyph_coverage_frag);
    static const shader_code textured = SHADER_CODE(textured_frag);
    static const shader_code rounded_box = SHADER_CODE(rounded_box_frag);
    static const shader_code shadow = SHADER_CODE(shadow_frag);
    static const shader_code gradient = SHADER_CODE(gradient_frag);
    static const shader_code nine_slice = SHADER_CODE(nine_slice_frag);
    out->solid = create_pipeline(device, format, color_format, &solid, 0);
    out->glyph = create_pipeline(device, format, color_format, &glyph, 1);
    out->coverage = create_pipeline(device, format, color_format, &coverage, 1);
    out->textured = create_pipeline(device, format, color_format, &textured, 1);
    out->rounded_box = create_pipeline(device, format, color_format, &rounded_box, 0);
    out->shadow = create_pipeline(device, format, color_format, &shadow, 0);
    out->gradient = create_pipeline(device, format, color_format, &gradient, 0);
    out->nine_slice = create_pipeline(device, format, color_format, &nine_slice, 1);
    return out->solid != NULL && out->glyph != NULL && out->coverage != NULL &&
           out->textured != NULL && out->rounded_box != NULL && out->shadow != NULL &&
           out->gradient != NULL && out->nine_slice != NULL;
}

static void release_pipelines(SDL_GPUDevice* device, const pipeline_set* pipelines) {
    SDL_ReleaseGPUGraphicsPipeline(device, pipelines->solid);
    SDL_ReleaseGPUGraphicsPipeline(device, pipelines->glyph);
    SDL_ReleaseGPUGraphicsPipeline(device, pipelines->coverage);
    SDL_ReleaseGPUGraphicsPipeline(device, pipelines->textured);
    SDL_ReleaseGPUGraphicsPipeline(device, pipelines->rounded_box);
    SDL_ReleaseGPUGraphicsPipeline(device, pipelines->shadow);
    SDL_ReleaseGPUGraphicsPipeline(device, pipelines->gradient);
    SDL_ReleaseGPUGraphicsPipeline(device, pipelines->nine_slice);
}

/* The format of the pictures of the opacity groups: 8 bits for each channel,
 * with alpha, and with the same color space as the color target. */
static SDL_GPUTextureFormat choose_picture_format(SDL_GPUTextureFormat color_format) {
    switch (color_format) {
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM:
    case SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM:
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB:
    case SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB:
        return color_format;
    default:
        return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    }
}

rkui_result rkui_sdl3_gpu_renderer_create(SDL_GPUDevice* device, SDL_GPUTextureFormat color_format,
                                          rkui_sdl3_gpu_renderer** out_renderer) {
    rkui_sdl3_gpu_renderer* renderer;
    SDL_GPUShaderFormat format;
    int has_pipelines;
    if (out_renderer == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_renderer = NULL;
    if (device == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    format = choose_shader_format(device);
    if (format == SDL_GPU_SHADERFORMAT_INVALID) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    renderer = (rkui_sdl3_gpu_renderer*)SDL_calloc(1, sizeof(*renderer));
    if (renderer == NULL) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    renderer->device = device;
    renderer->picture_format = choose_picture_format(color_format);
    renderer->shares_pipelines = renderer->picture_format == color_format;
    has_pipelines =
        create_pipelines(device, format, color_format, &renderer->pipelines) &&
        (renderer->shares_pipelines ||
         create_pipelines(device, format, renderer->picture_format, &renderer->picture_pipelines));
    {
        /* The SDF shader needs linear filtering. Coverage quads are on whole
         * pixels, so the filter does not change them. */
        SDL_GPUSamplerCreateInfo sampler_info;
        SDL_zero(sampler_info);
        sampler_info.min_filter = SDL_GPU_FILTER_LINEAR;
        sampler_info.mag_filter = SDL_GPU_FILTER_LINEAR;
        sampler_info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        sampler_info.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler_info.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler_info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        renderer->sampler = SDL_CreateGPUSampler(device, &sampler_info);
        sampler_info.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        sampler_info.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        sampler_info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
        renderer->repeat_sampler = SDL_CreateGPUSampler(device, &sampler_info);
    }
    if (!has_pipelines || renderer->sampler == NULL || renderer->repeat_sampler == NULL) {
        rkui_sdl3_gpu_renderer_destroy(renderer);
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    *out_renderer = renderer;
    return RKUI_OK;
}

rkui_result rkui_sdl3_gpu_renderer_destroy(rkui_sdl3_gpu_renderer* renderer) {
    Uint32 i;
    if (renderer == NULL) {
        return RKUI_OK;
    }
    SDL_ReleaseGPUBuffer(renderer->device, renderer->vertex_buffer);
    SDL_ReleaseGPUBuffer(renderer->device, renderer->index_buffer);
    SDL_ReleaseGPUTransferBuffer(renderer->device, renderer->transfer_buffer);
    SDL_ReleaseGPUTransferBuffer(renderer->device, renderer->texture_transfer);
    release_pipelines(renderer->device, &renderer->pipelines);
    release_pipelines(renderer->device, &renderer->picture_pipelines);
    for (i = 0; i < renderer->picture_count; ++i) {
        SDL_ReleaseGPUTexture(renderer->device, renderer->pictures[i].texture);
    }
    SDL_free(renderer->pictures);
    SDL_free(renderer->old_pictures);
    SDL_ReleaseGPUSampler(renderer->device, renderer->repeat_sampler);
    SDL_ReleaseGPUSampler(renderer->device, renderer->sampler);
    rkui_backend_texture_updates_release(&renderer->updates);
    rkui_backend_frame_release(&renderer->frame);
    SDL_free(renderer);
    return RKUI_OK;
}

/* Keeps a copy of pixels for a texture until the next upload. `data` null
 * gives zero pixels. Gives 0 when there is no memory. */
static int add_update(rkui_sdl3_gpu_renderer* renderer, const renderer_texture* texture, Uint32 x,
                      Uint32 y, Uint32 width, Uint32 height, const void* data, size_t row_pitch) {
    rkui_backend_texture_update update;
    SDL_zero(update);
    update.texture = texture->texture;
    update.x = x;
    update.y = y;
    update.width = width;
    update.height = height;
    return rkui_backend_texture_updates_add(&renderer->updates, &update, data, row_pitch,
                                            texture->pixel_size);
}

static rkui_result create_texture(void* user_data, uint32_t width, uint32_t height,
                                  rkui_texture_format format, uint64_t* out_texture) {
    rkui_sdl3_gpu_renderer* renderer = (rkui_sdl3_gpu_renderer*)user_data;
    SDL_GPUTextureCreateInfo info;
    renderer_texture* texture;
    if (format != RKUI_TEXTURE_FORMAT_R8 && format != RKUI_TEXTURE_FORMAT_RGBA8) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    texture = (renderer_texture*)SDL_calloc(1, sizeof(*texture));
    if (texture == NULL) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    SDL_zero(info);
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = format == RKUI_TEXTURE_FORMAT_R8 ? SDL_GPU_TEXTUREFORMAT_R8_UNORM
                                                   : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = width;
    info.height = height;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    texture->pixel_size = format == RKUI_TEXTURE_FORMAT_R8 ? 1 : 4;
    texture->texture = SDL_CreateGPUTexture(renderer->device, &info);
    if (texture->texture == NULL) {
        SDL_free(texture);
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    /* A new texture starts with all pixels 0. */
    if (!add_update(renderer, texture, 0, 0, width, height, NULL, 0)) {
        SDL_ReleaseGPUTexture(renderer->device, texture->texture);
        SDL_free(texture);
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    *out_texture = (uint64_t)(uintptr_t)texture;
    return RKUI_OK;
}

static void update_texture(void* user_data, uint64_t texture, uint32_t x, uint32_t y,
                           uint32_t width, uint32_t height, const void* data, size_t row_pitch) {
    rkui_sdl3_gpu_renderer* renderer = (rkui_sdl3_gpu_renderer*)user_data;
    const renderer_texture* target = (const renderer_texture*)(uintptr_t)texture;
    if (!add_update(renderer, target, x, y, width, height, data, row_pitch)) {
        renderer->lost_update = 1;
    }
}

static void destroy_texture(void* user_data, uint64_t texture) {
    rkui_sdl3_gpu_renderer* renderer = (rkui_sdl3_gpu_renderer*)user_data;
    renderer_texture* target = (renderer_texture*)(uintptr_t)texture;
    rkui_backend_texture_updates_forget(&renderer->updates, target->texture);
    SDL_ReleaseGPUTexture(renderer->device, target->texture);
    SDL_free(target);
    /* The commands of the last upload can use the texture: draw nothing until
     * the next upload, which copies the draw list also with `changed` 0. */
    renderer->uploaded = 0;
    renderer->frame.command_count = 0;
}

rkui_result rkui_sdl3_gpu_renderer_get_texture_interface(rkui_sdl3_gpu_renderer* renderer,
                                                         rkui_texture_interface* out_textures) {
    if (out_textures == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    SDL_zerop(out_textures);
    if (renderer == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    out_textures->user_data = renderer;
    out_textures->create = create_texture;
    out_textures->update = update_texture;
    out_textures->destroy = destroy_texture;
    return RKUI_OK;
}

/* Copies the texture updates that wait to their textures. */
static int upload_textures(rkui_sdl3_gpu_renderer* renderer, SDL_GPUCommandBuffer* command_buffer) {
    const Uint32 size = (Uint32)renderer->updates.byte_count;
    SDL_GPUCopyPass* copy_pass;
    unsigned char* mapped;
    Uint32 i;
    if (renderer->updates.count == 0) {
        return 1;
    }
    if (size > renderer->texture_transfer_capacity) {
        SDL_GPUTransferBufferCreateInfo info;
        SDL_GPUTransferBuffer* larger;
        SDL_zero(info);
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = size;
        larger = SDL_CreateGPUTransferBuffer(renderer->device, &info);
        if (larger == NULL) {
            return 0;
        }
        SDL_ReleaseGPUTransferBuffer(renderer->device, renderer->texture_transfer);
        renderer->texture_transfer = larger;
        renderer->texture_transfer_capacity = size;
    }
    mapped = (unsigned char*)SDL_MapGPUTransferBuffer(renderer->device, renderer->texture_transfer,
                                                      true);
    if (mapped == NULL) {
        return 0;
    }
    SDL_memcpy(mapped, renderer->updates.bytes, size);
    SDL_UnmapGPUTransferBuffer(renderer->device, renderer->texture_transfer);
    copy_pass = SDL_BeginGPUCopyPass(command_buffer);
    for (i = 0; i < renderer->updates.count; ++i) {
        const rkui_backend_texture_update* update = &renderer->updates.items[i];
        SDL_GPUTextureTransferInfo source;
        SDL_GPUTextureRegion destination;
        if (update->texture == NULL) {
            continue;
        }
        SDL_zero(source);
        source.transfer_buffer = renderer->texture_transfer;
        source.offset = (Uint32)update->offset;
        source.pixels_per_row = update->width;
        source.rows_per_layer = update->height;
        SDL_zero(destination);
        destination.texture = (SDL_GPUTexture*)update->texture;
        destination.x = update->x;
        destination.y = update->y;
        destination.w = update->width;
        destination.h = update->height;
        destination.d = 1;
        SDL_UploadToGPUTexture(copy_pass, &source, &destination, false);
    }
    SDL_EndGPUCopyPass(copy_pass);
    rkui_backend_texture_updates_clear(&renderer->updates);
    return 1;
}

/* Makes sure that `*buffer` has at least `size` bytes. A new buffer has no
 * content: the caller uploads all of it. */
static int reserve_buffer(SDL_GPUDevice* device, SDL_GPUBuffer** buffer, Uint32* capacity,
                          Uint32 size, SDL_GPUBufferUsageFlags usage) {
    SDL_GPUBufferCreateInfo info;
    SDL_GPUBuffer* larger;
    if (size <= *capacity) {
        return 1;
    }
    SDL_zero(info);
    info.usage = usage;
    info.size = size;
    larger = SDL_CreateGPUBuffer(device, &info);
    if (larger == NULL) {
        return 0;
    }
    SDL_ReleaseGPUBuffer(device, *buffer);
    *buffer = larger;
    *capacity = size;
    return 1;
}

static int reserve_transfer_buffer(rkui_sdl3_gpu_renderer* renderer, Uint32 size) {
    SDL_GPUTransferBufferCreateInfo info;
    SDL_GPUTransferBuffer* larger;
    if (size <= renderer->transfer_capacity) {
        return 1;
    }
    SDL_zero(info);
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size = size;
    larger = SDL_CreateGPUTransferBuffer(renderer->device, &info);
    if (larger == NULL) {
        return 0;
    }
    SDL_ReleaseGPUTransferBuffer(renderer->device, renderer->transfer_buffer);
    renderer->transfer_buffer = larger;
    renderer->transfer_capacity = size;
    return 1;
}

/* The pipeline of a command, or null for a material that the renderer does
 * not draw, or a textured material with no texture. */
static SDL_GPUGraphicsPipeline* pipeline_of(const pipeline_set* pipelines,
                                            const rkui_draw_command* command) {
    const int textured = command->texture != 0;
    switch (command->material) {
    case RKUI_MATERIAL_SOLID:
        return pipelines->solid;
    case RKUI_MATERIAL_GLYPH:
        return textured ? pipelines->glyph : NULL;
    case RKUI_MATERIAL_GLYPH_COVERAGE:
        return textured ? pipelines->coverage : NULL;
    case RKUI_MATERIAL_TEXTURED:
        return textured ? pipelines->textured : NULL;
    case RKUI_MATERIAL_ROUNDED_BOX:
        return pipelines->rounded_box;
    case RKUI_MATERIAL_SHADOW:
        return pipelines->shadow;
    case RKUI_MATERIAL_GRADIENT:
        return pipelines->gradient;
    case RKUI_MATERIAL_NINE_SLICE:
        return textured ? pipelines->nine_slice : NULL;
    case RKUI_MATERIAL_GROUP:
        return textured ? pipelines->textured : NULL;
    default:
        return NULL;
    }
}

static void bind_texture(const rkui_sdl3_gpu_renderer* renderer, SDL_GPURenderPass* render_pass,
                         const rkui_draw_command* command) {
    SDL_GPUTextureSamplerBinding binding;
    if (command->material == RKUI_MATERIAL_GROUP) {
        binding.texture = renderer->pictures[command->texture - 1].texture;
    } else {
        binding.texture = ((const renderer_texture*)(uintptr_t)command->texture)->texture;
    }
    binding.sampler =
        command->material == RKUI_MATERIAL_TEXTURED ? renderer->repeat_sampler : renderer->sampler;
    SDL_BindGPUFragmentSamplers(render_pass, 0, &binding, 1);
}

static void push_uniforms(const rkui_sdl3_gpu_renderer* renderer,
                          SDL_GPUCommandBuffer* command_buffer, Uint32 index) {
    const rkui_backend_frame* frame = &renderer->frame;
    const rkui_draw_command* command = &frame->commands[index];
    rkui_backend_clip_uniform clip;
    if (rkui_backend_uses_material_data(command->material)) {
        rkui_backend_material_uniform material;
        rkui_backend_fill_material(&frame->material_data[index], frame->stops, frame->stop_count,
                                   &material);
        if (command->material == RKUI_MATERIAL_GROUP) {
            /* The texture can be larger than the group. */
            const group_picture* picture = &renderer->pictures[command->texture - 1];
            material.geometry[2] = (float)picture->width;
            material.geometry[3] = (float)picture->height;
        }
        SDL_PushGPUFragmentUniformData(command_buffer, 0, &material, sizeof(material));
    }
    rkui_backend_fill_clip(&frame->clips[index], &clip);
    SDL_PushGPUFragmentUniformData(command_buffer, 1, &clip, sizeof(clip));
}

/* Draws the commands from `first` to `last` (not included), but not the
 * content of the groups between them: their pictures have it. */
static void draw_commands(const rkui_sdl3_gpu_renderer* renderer, const pipeline_set* pipelines,
                          SDL_GPUCommandBuffer* command_buffer, SDL_GPURenderPass* render_pass,
                          const rkui_backend_area* area, Uint32 first, Uint32 last) {
    target_uniform target;
    SDL_GPUBufferBinding binding;
    SDL_GPUGraphicsPipeline* bound = NULL;
    Uint32 i;
    target.width = (float)area->right;
    target.height = (float)area->bottom;
    SDL_PushGPUVertexUniformData(command_buffer, 0, &target, sizeof(target));
    SDL_zero(binding);
    binding.buffer = renderer->vertex_buffer;
    SDL_BindGPUVertexBuffers(render_pass, 0, &binding, 1);
    binding.buffer = renderer->index_buffer;
    SDL_BindGPUIndexBuffer(render_pass, &binding,
                           renderer->frame.index_size == 2 ? SDL_GPU_INDEXELEMENTSIZE_16BIT
                                                           : SDL_GPU_INDEXELEMENTSIZE_32BIT);
    for (i = first; i < last; ++i) {
        const rkui_draw_command* command = &renderer->frame.commands[i];
        const rkui_draw_group* group = rkui_backend_frame_group(&renderer->frame, command);
        SDL_GPUGraphicsPipeline* pipeline = NULL;
        rkui_backend_area scissor;
        SDL_Rect rect;
        if (group != NULL || command->material != RKUI_MATERIAL_GROUP) {
            pipeline = pipeline_of(pipelines, command);
        }
        if (pipeline != NULL && command->index_count != 0 &&
            rkui_backend_scissor(command, area, &scissor)) {
            if (pipeline != bound) {
                SDL_BindGPUGraphicsPipeline(render_pass, pipeline);
                bound = pipeline;
            }
            if (command->texture != 0) {
                bind_texture(renderer, render_pass, command);
            }
            push_uniforms(renderer, command_buffer, i);
            rect.x = (int)scissor.left;
            rect.y = (int)scissor.top;
            rect.w = (int)(scissor.right - scissor.left);
            rect.h = (int)(scissor.bottom - scissor.top);
            SDL_SetGPUScissor(render_pass, &rect);
            SDL_DrawGPUIndexedPrimitives(render_pass, command->index_count, 1,
                                         command->index_offset, (Sint32)command->vertex_offset, 0);
        }
        if (group != NULL) {
            i += group->command_count;
        }
    }
}

/* Makes room for the picture of each group. The pictures of the last upload go
 * to `old_pictures`, and the new groups have none. Gives 0 when there is no
 * memory. */
static int reserve_pictures(rkui_sdl3_gpu_renderer* renderer, Uint32* out_old_count) {
    const Uint32 count = renderer->frame.group_count;
    group_picture* swapped;
    *out_old_count = 0;
    if (count > renderer->picture_capacity) {
        void* larger = SDL_realloc(renderer->pictures, count * sizeof(group_picture));
        if (larger == NULL) {
            return 0;
        }
        renderer->pictures = (group_picture*)larger;
        larger = SDL_realloc(renderer->old_pictures, count * sizeof(group_picture));
        if (larger == NULL) {
            return 0;
        }
        renderer->old_pictures = (group_picture*)larger;
        renderer->picture_capacity = count;
    }
    swapped = renderer->old_pictures;
    renderer->old_pictures = renderer->pictures;
    renderer->pictures = swapped;
    *out_old_count = renderer->picture_count;
    renderer->picture_count = count;
    if (count > 0) {
        SDL_memset(renderer->pictures, 0, count * sizeof(group_picture));
    }
    return 1;
}

/* Gives each group a texture: one of the last upload with the same size, or a
 * new one. Then releases the old ones that no group uses, so that the
 * textures never need more memory than the library counted. */
static int find_pictures(rkui_sdl3_gpu_renderer* renderer, Uint32 old_count) {
    Uint32 i;
    Uint32 old;
    int found_all = 1;
    for (i = 0; i < renderer->picture_count; ++i) {
        group_picture* picture = &renderer->pictures[i];
        picture->width = rkui_backend_picture_size(renderer->frame.groups[i].bounds.width);
        picture->height = rkui_backend_picture_size(renderer->frame.groups[i].bounds.height);
        for (old = 0; old < old_count && picture->texture == NULL; ++old) {
            group_picture* candidate = &renderer->old_pictures[old];
            if (candidate->texture != NULL && candidate->width == picture->width &&
                candidate->height == picture->height) {
                picture->texture = candidate->texture;
                candidate->texture = NULL;
            }
        }
    }
    for (old = 0; old < old_count; ++old) {
        SDL_ReleaseGPUTexture(renderer->device, renderer->old_pictures[old].texture);
    }
    for (i = 0; i < renderer->picture_count; ++i) {
        group_picture* picture = &renderer->pictures[i];
        if (picture->texture == NULL) {
            SDL_GPUTextureCreateInfo info;
            SDL_zero(info);
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.format = renderer->picture_format;
            info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
            info.width = picture->width;
            info.height = picture->height;
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            picture->texture = SDL_CreateGPUTexture(renderer->device, &info);
            found_all = found_all && picture->texture != NULL;
        }
    }
    return found_all;
}

/* Draws the picture of each group, the inner groups first. */
static void draw_pictures(const rkui_sdl3_gpu_renderer* renderer,
                          SDL_GPUCommandBuffer* command_buffer) {
    const pipeline_set* pipelines =
        renderer->shares_pipelines ? &renderer->pipelines : &renderer->picture_pipelines;
    Uint32 i;
    for (i = 0; i < renderer->picture_count; ++i) {
        const rkui_draw_group* group = &renderer->frame.groups[i];
        SDL_GPUColorTargetInfo target;
        SDL_GPUViewport viewport;
        SDL_GPURenderPass* render_pass;
        rkui_backend_area area;
        area.left = (Uint32)group->bounds.x;
        area.top = (Uint32)group->bounds.y;
        area.right = area.left + rkui_backend_whole_size(group->bounds.width);
        area.bottom = area.top + rkui_backend_whole_size(group->bounds.height);
        SDL_zero(target);
        target.texture = renderer->pictures[i].texture;
        target.load_op = SDL_GPU_LOADOP_CLEAR;
        target.store_op = SDL_GPU_STOREOP_STORE;
        render_pass = SDL_BeginGPURenderPass(command_buffer, &target, 1, NULL);
        /* The vertices stay in draw list px. The viewport moves them, so that
         * the corner of the group is at the corner of the picture. */
        viewport.x = -(float)area.left;
        viewport.y = -(float)area.top;
        viewport.w = (float)area.right;
        viewport.h = (float)area.bottom;
        viewport.min_depth = 0.0F;
        viewport.max_depth = 1.0F;
        SDL_SetGPUViewport(render_pass, &viewport);
        draw_commands(renderer, pipelines, command_buffer, render_pass, &area, group->command + 1,
                      group->command + 1 + group->command_count);
        SDL_EndGPURenderPass(render_pass);
    }
}

rkui_result rkui_sdl3_gpu_renderer_upload(rkui_sdl3_gpu_renderer* renderer,
                                          SDL_GPUCommandBuffer* command_buffer,
                                          const rkui_draw_list* draw_list) {
    Uint32 vertex_bytes;
    Uint32 index_bytes;
    Uint32 old_picture_count;
    unsigned char* mapped;
    SDL_GPUCopyPass* copy_pass;
    SDL_GPUTransferBufferLocation source;
    SDL_GPUBufferRegion destination;
    if (renderer == NULL || command_buffer == NULL || draw_list == NULL ||
        (draw_list->index_size != 2 && draw_list->index_size != 4)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (!upload_textures(renderer, command_buffer) || renderer->lost_update) {
        renderer->lost_update = 0;
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    if (draw_list->changed == 0 && renderer->uploaded) {
        return RKUI_OK;
    }
    /* Until this upload ends well, the next frame must upload again, also
     * with `changed` 0. */
    renderer->uploaded = 0;
    if (!rkui_backend_frame_copy(&renderer->frame, draw_list) ||
        !reserve_pictures(renderer, &old_picture_count) ||
        !find_pictures(renderer, old_picture_count)) {
        renderer->frame.command_count = 0;
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    vertex_bytes = draw_list->vertex_count * (Uint32)sizeof(rkui_vertex);
    index_bytes = draw_list->index_count * draw_list->index_size;
    if (vertex_bytes == 0 || index_bytes == 0) {
        renderer->uploaded = 1;
        return RKUI_OK;
    }
    if (!reserve_buffer(renderer->device, &renderer->vertex_buffer, &renderer->vertex_capacity,
                        vertex_bytes, SDL_GPU_BUFFERUSAGE_VERTEX) ||
        !reserve_buffer(renderer->device, &renderer->index_buffer, &renderer->index_capacity,
                        index_bytes, SDL_GPU_BUFFERUSAGE_INDEX) ||
        !reserve_transfer_buffer(renderer, vertex_bytes + index_bytes)) {
        renderer->frame.command_count = 0;
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    /* Cycle the transfer buffer: the GPU can still read the data of the last
     * frame from it. */
    mapped =
        (unsigned char*)SDL_MapGPUTransferBuffer(renderer->device, renderer->transfer_buffer, true);
    if (mapped == NULL) {
        renderer->frame.command_count = 0;
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    SDL_memcpy(mapped, draw_list->vertices, vertex_bytes);
    SDL_memcpy(mapped + vertex_bytes, draw_list->indices, index_bytes);
    SDL_UnmapGPUTransferBuffer(renderer->device, renderer->transfer_buffer);

    copy_pass = SDL_BeginGPUCopyPass(command_buffer);
    SDL_zero(source);
    SDL_zero(destination);
    source.transfer_buffer = renderer->transfer_buffer;
    source.offset = 0;
    destination.buffer = renderer->vertex_buffer;
    destination.size = vertex_bytes;
    SDL_UploadToGPUBuffer(copy_pass, &source, &destination, true);
    source.offset = vertex_bytes;
    destination.buffer = renderer->index_buffer;
    destination.size = index_bytes;
    SDL_UploadToGPUBuffer(copy_pass, &source, &destination, true);
    SDL_EndGPUCopyPass(copy_pass);
    draw_pictures(renderer, command_buffer);
    renderer->uploaded = 1;
    return RKUI_OK;
}

rkui_result rkui_sdl3_gpu_renderer_draw(rkui_sdl3_gpu_renderer* renderer,
                                        SDL_GPUCommandBuffer* command_buffer,
                                        SDL_GPURenderPass* render_pass, uint32_t width,
                                        uint32_t height) {
    rkui_backend_area area;
    if (renderer == NULL || command_buffer == NULL || render_pass == NULL || width == 0 ||
        height == 0) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (renderer->frame.command_count == 0 || renderer->vertex_buffer == NULL) {
        return RKUI_OK;
    }
    area.left = 0;
    area.top = 0;
    area.right = width;
    area.bottom = height;
    draw_commands(renderer, &renderer->pipelines, command_buffer, render_pass, &area, 0,
                  renderer->frame.command_count);
    return RKUI_OK;
}
