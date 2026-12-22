/* Rakit UI SDL3 GPU backend. See rakit_ui_sdl3_gpu.h. */
#include "rakit_ui_sdl3_gpu.h"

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
#include "textured_frag_msl.h"
#include "textured_frag_spv.h"

#include <SDL3/SDL.h>
#include <stddef.h>
#include <stdint.h>

/* A copy of pixels for a texture, which waits for the next upload. */
typedef struct pending_update {
    SDL_GPUTexture* texture;
    Uint32 x;
    Uint32 y;
    Uint32 width;
    Uint32 height;
    /* The place of the pixels in the pending bytes. */
    Uint32 offset;
} pending_update;

/* A texture of the library: the texture handle points to it. */
typedef struct renderer_texture {
    SDL_GPUTexture* texture;
    /* The bytes of each pixel: 1 for R8, 4 for RGBA8. */
    Uint32 pixel_size;
} renderer_texture;

/* The material data of a command, as the fragment shaders read it: the
 * material uniform block of shaders/slang/shapes.slang. */
typedef struct material_uniform {
    float shape_rect[4];
    float shape_radii[8];
    float clip_rect[4];
    float clip_radii[8];
    float border_widths[4];
    float border_colors[16];
    float geometry[4];
    float slice[4];
    float slice_widths[4];
    /* The blur, the flags and the number of stops. */
    float params[4];
    float stop_colors[32];
    float stop_offsets[8];
} material_uniform;

/* The clip of a command, as the fragment shaders read it: the clip uniform
 * block of shaders/slang/shapes.slang. */
typedef struct clip_uniform {
    float rect[4];
    float radii[8];
    /* The matrix to the space of the clip: a, b, c, d, then e, f, the kind
     * and 0. */
    float matrix[4];
    float offset_kind[4];
} clip_uniform;

/* The most stops of a gradient that the shader reads. */
#define MAX_SHADER_STOPS 8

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
    /* The opacity groups of the last upload, and their pictures. */
    rkui_draw_group* groups;
    group_picture* pictures;
    Uint32 group_count;
    Uint32 group_capacity;
    /* The pictures of the upload before, while an upload finds new ones. */
    group_picture* old_pictures;
    SDL_GPUSampler* sampler;
    /* Images repeat: background-repeat. */
    SDL_GPUSampler* repeat_sampler;
    /* The texture updates from the library since the last upload. The
     * library makes them during rkui_update, outside of a command buffer. */
    pending_update* updates;
    Uint32 update_count;
    Uint32 update_capacity;
    unsigned char* pending_bytes;
    Uint32 pending_size;
    Uint32 pending_capacity;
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
    /* A copy of the commands of the last upload. The draw list of the host
     * can change before the draw, and an unchanged frame uploads nothing. */
    rkui_draw_command* commands;
    Uint32 command_count;
    Uint32 command_capacity;
    /* The material data of the commands and the gradient stops of the last
     * upload, for the same reason. */
    rkui_material_data* material_data;
    /* The clips of the commands of the last upload. */
    rkui_command_clip* clips;
    rkui_gradient_stop* stops;
    Uint32 stop_count;
    Uint32 stop_capacity;
    Uint32 index_size;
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
    for (i = 0; i < renderer->group_count; ++i) {
        SDL_ReleaseGPUTexture(renderer->device, renderer->pictures[i].texture);
    }
    SDL_free(renderer->groups);
    SDL_free(renderer->pictures);
    SDL_free(renderer->old_pictures);
    SDL_ReleaseGPUSampler(renderer->device, renderer->repeat_sampler);
    SDL_free(renderer->material_data);
    SDL_free(renderer->clips);
    SDL_free(renderer->stops);
    SDL_ReleaseGPUSampler(renderer->device, renderer->sampler);
    SDL_free(renderer->updates);
    SDL_free(renderer->pending_bytes);
    SDL_free(renderer->commands);
    SDL_free(renderer);
    return RKUI_OK;
}

/* Keeps a copy of pixels for a texture until the next upload. `data` null
 * gives zero pixels. Gives 0 when there is no memory. */
static int add_update(rkui_sdl3_gpu_renderer* renderer, SDL_GPUTexture* texture, Uint32 x, Uint32 y,
                      Uint32 width, Uint32 height, const void* data, size_t row_pitch,
                      Uint32 pixel_size) {
    const Uint32 row_size = width * pixel_size;
    const Uint32 size = row_size * height;
    Uint32 row;
    pending_update* update;
    if (renderer->update_count == renderer->update_capacity) {
        const Uint32 capacity = renderer->update_capacity == 0 ? 64 : renderer->update_capacity * 2;
        void* larger = SDL_realloc(renderer->updates, capacity * sizeof(pending_update));
        if (larger == NULL) {
            return 0;
        }
        renderer->updates = (pending_update*)larger;
        renderer->update_capacity = capacity;
    }
    if (renderer->pending_size + size > renderer->pending_capacity) {
        Uint32 capacity = renderer->pending_capacity == 0 ? 65536 : renderer->pending_capacity;
        void* larger;
        while (capacity < renderer->pending_size + size) {
            capacity *= 2;
        }
        larger = SDL_realloc(renderer->pending_bytes, capacity);
        if (larger == NULL) {
            return 0;
        }
        renderer->pending_bytes = (unsigned char*)larger;
        renderer->pending_capacity = capacity;
    }
    for (row = 0; row < height; ++row) {
        unsigned char* target = renderer->pending_bytes + renderer->pending_size + (row * row_size);
        if (data == NULL) {
            SDL_memset(target, 0, row_size);
        } else {
            SDL_memcpy(target, (const unsigned char*)data + (row * row_pitch), row_size);
        }
    }
    update = &renderer->updates[renderer->update_count++];
    update->texture = texture;
    update->x = x;
    update->y = y;
    update->width = width;
    update->height = height;
    update->offset = renderer->pending_size;
    renderer->pending_size += size;
    return 1;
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
    if (!add_update(renderer, texture->texture, 0, 0, width, height, NULL, 0,
                    texture->pixel_size)) {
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
    if (!add_update(renderer, target->texture, x, y, width, height, data, row_pitch,
                    target->pixel_size)) {
        renderer->lost_update = 1;
    }
}

static void destroy_texture(void* user_data, uint64_t texture) {
    rkui_sdl3_gpu_renderer* renderer = (rkui_sdl3_gpu_renderer*)user_data;
    renderer_texture* target = (renderer_texture*)(uintptr_t)texture;
    Uint32 i;
    /* Updates of the texture that wait do nothing now. */
    for (i = 0; i < renderer->update_count; ++i) {
        if (renderer->updates[i].texture == target->texture) {
            renderer->updates[i].texture = NULL;
        }
    }
    SDL_ReleaseGPUTexture(renderer->device, target->texture);
    SDL_free(target);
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
    SDL_GPUCopyPass* copy_pass;
    unsigned char* mapped;
    Uint32 i;
    if (renderer->update_count == 0) {
        return 1;
    }
    if (renderer->pending_size > renderer->texture_transfer_capacity) {
        SDL_GPUTransferBufferCreateInfo info;
        SDL_GPUTransferBuffer* larger;
        SDL_zero(info);
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = renderer->pending_size;
        larger = SDL_CreateGPUTransferBuffer(renderer->device, &info);
        if (larger == NULL) {
            return 0;
        }
        SDL_ReleaseGPUTransferBuffer(renderer->device, renderer->texture_transfer);
        renderer->texture_transfer = larger;
        renderer->texture_transfer_capacity = renderer->pending_size;
    }
    mapped = (unsigned char*)SDL_MapGPUTransferBuffer(renderer->device, renderer->texture_transfer,
                                                      true);
    if (mapped == NULL) {
        return 0;
    }
    SDL_memcpy(mapped, renderer->pending_bytes, renderer->pending_size);
    SDL_UnmapGPUTransferBuffer(renderer->device, renderer->texture_transfer);
    copy_pass = SDL_BeginGPUCopyPass(command_buffer);
    for (i = 0; i < renderer->update_count; ++i) {
        const pending_update* update = &renderer->updates[i];
        SDL_GPUTextureTransferInfo source;
        SDL_GPUTextureRegion destination;
        if (update->texture == NULL) {
            continue;
        }
        SDL_zero(source);
        source.transfer_buffer = renderer->texture_transfer;
        source.offset = update->offset;
        source.pixels_per_row = update->width;
        source.rows_per_layer = update->height;
        SDL_zero(destination);
        destination.texture = update->texture;
        destination.x = update->x;
        destination.y = update->y;
        destination.w = update->width;
        destination.h = update->height;
        destination.d = 1;
        SDL_UploadToGPUTexture(copy_pass, &source, &destination, false);
    }
    SDL_EndGPUCopyPass(copy_pass);
    renderer->update_count = 0;
    renderer->pending_size = 0;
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

static int copy_commands(rkui_sdl3_gpu_renderer* renderer, const rkui_draw_list* draw_list) {
    const int has_data = draw_list->struct_size >= offsetof(rkui_draw_list, gradient_stop_count) +
                                                       sizeof(draw_list->gradient_stop_count) &&
                         draw_list->material_data != NULL;
    const int has_clips =
        draw_list->struct_size >= offsetof(rkui_draw_list, clips) + sizeof(draw_list->clips) &&
        draw_list->clips != NULL;
    if (draw_list->command_count > renderer->command_capacity) {
        void* larger =
            SDL_realloc(renderer->commands, draw_list->command_count * sizeof(rkui_draw_command));
        void* data;
        if (larger == NULL) {
            return 0;
        }
        renderer->commands = (rkui_draw_command*)larger;
        data = SDL_realloc(renderer->material_data,
                           draw_list->command_count * sizeof(rkui_material_data));
        if (data == NULL) {
            return 0;
        }
        renderer->material_data = (rkui_material_data*)data;
        data = SDL_realloc(renderer->clips, draw_list->command_count * sizeof(rkui_command_clip));
        if (data == NULL) {
            return 0;
        }
        renderer->clips = (rkui_command_clip*)data;
        renderer->command_capacity = draw_list->command_count;
    }
    if (draw_list->command_count > 0) {
        SDL_memcpy(renderer->commands, draw_list->commands,
                   draw_list->command_count * sizeof(rkui_draw_command));
        if (has_data) {
            SDL_memcpy(renderer->material_data, draw_list->material_data,
                       draw_list->command_count * sizeof(rkui_material_data));
        } else {
            SDL_memset(renderer->material_data, 0,
                       draw_list->command_count * sizeof(rkui_material_data));
        }
        if (has_clips) {
            SDL_memcpy(renderer->clips, draw_list->clips,
                       draw_list->command_count * sizeof(rkui_command_clip));
        } else {
            SDL_memset(renderer->clips, 0, draw_list->command_count * sizeof(rkui_command_clip));
        }
    }
    renderer->stop_count = 0;
    if (has_data && draw_list->gradient_stop_count > 0) {
        if (draw_list->gradient_stop_count > renderer->stop_capacity) {
            void* larger = SDL_realloc(renderer->stops,
                                       draw_list->gradient_stop_count * sizeof(rkui_gradient_stop));
            if (larger == NULL) {
                return 0;
            }
            renderer->stops = (rkui_gradient_stop*)larger;
            renderer->stop_capacity = draw_list->gradient_stop_count;
        }
        SDL_memcpy(renderer->stops, draw_list->gradient_stops,
                   draw_list->gradient_stop_count * sizeof(rkui_gradient_stop));
        renderer->stop_count = draw_list->gradient_stop_count;
    }
    renderer->command_count = draw_list->command_count;
    renderer->index_size = draw_list->index_size;
    return 1;
}

/* True for the materials whose shaders read the material data. */
static int uses_material_data(rkui_material material) {
    return material == RKUI_MATERIAL_TEXTURED || material == RKUI_MATERIAL_ROUNDED_BOX ||
           material == RKUI_MATERIAL_SHADOW || material == RKUI_MATERIAL_GRADIENT ||
           material == RKUI_MATERIAL_NINE_SLICE || material == RKUI_MATERIAL_GROUP;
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

static void copy_floats(float* target, const float* source, int count) {
    int i;
    for (i = 0; i < count; ++i) {
        target[i] = source[i];
    }
}

/* Fills the uniform block of the shaders from the material data of a
 * command. Colors go from bytes to the range from 0 to 1. */
static void fill_uniform(const rkui_sdl3_gpu_renderer* renderer, const rkui_material_data* data,
                         material_uniform* uniform) {
    int side;
    Uint32 stop;
    SDL_zerop(uniform);
    uniform->shape_rect[0] = data->shape.rect.x;
    uniform->shape_rect[1] = data->shape.rect.y;
    uniform->shape_rect[2] = data->shape.rect.width;
    uniform->shape_rect[3] = data->shape.rect.height;
    copy_floats(uniform->shape_radii, data->shape.radii, 8);
    uniform->clip_rect[0] = data->clip.rect.x;
    uniform->clip_rect[1] = data->clip.rect.y;
    uniform->clip_rect[2] = data->clip.rect.width;
    uniform->clip_rect[3] = data->clip.rect.height;
    copy_floats(uniform->clip_radii, data->clip.radii, 8);
    copy_floats(uniform->border_widths, data->border_widths, 4);
    for (side = 0; side < 4; ++side) {
        int channel;
        for (channel = 0; channel < 4; ++channel) {
            uniform->border_colors[(side * 4) + channel] =
                (float)data->border_colors[side][channel] / 255.0F;
        }
    }
    copy_floats(uniform->geometry, data->geometry, 4);
    copy_floats(uniform->slice, data->slice, 4);
    copy_floats(uniform->slice_widths, data->slice_widths, 4);
    uniform->params[0] = data->blur;
    uniform->params[1] = (float)data->flags;
    for (stop = 0; stop < data->stop_count && stop < MAX_SHADER_STOPS; ++stop) {
        const Uint32 index = data->first_stop + stop;
        int channel;
        if (index >= renderer->stop_count) {
            break;
        }
        for (channel = 0; channel < 4; ++channel) {
            uniform->stop_colors[(stop * 4) + (Uint32)channel] =
                (float)renderer->stops[index].color[channel] / 255.0F;
        }
        uniform->stop_offsets[stop] = renderer->stops[index].offset;
        uniform->params[2] = (float)(stop + 1);
    }
}

/* The part of the draw list px that a render pass draws, on whole px. The
 * color target starts at `left` and `top`. */
typedef struct target_area {
    Uint32 left;
    Uint32 top;
    Uint32 right;
    Uint32 bottom;
} target_area;

/* The scissor rectangle of a command in the color target. Gives 0 when the
 * command draws nothing. */
static int scissor_of(const rkui_draw_command* command, const target_area* area, SDL_Rect* out) {
    int left = (int)area->left;
    int top = (int)area->top;
    int right = (int)area->right;
    int bottom = (int)area->bottom;
    if (command->use_scissor != 0) {
        const rkui_rect* clip = &command->scissor;
        left = SDL_max(left, rkui_sdl3_gpu_scissor_edge(clip->x, area->right));
        top = SDL_max(top, rkui_sdl3_gpu_scissor_edge(clip->y, area->bottom));
        right = rkui_sdl3_gpu_scissor_edge(clip->x + clip->width, area->right);
        bottom = rkui_sdl3_gpu_scissor_edge(clip->y + clip->height, area->bottom);
    }
    out->x = left - (int)area->left;
    out->y = top - (int)area->top;
    out->w = right - left;
    out->h = bottom - top;
    return out->w > 0 && out->h > 0;
}

/* The group of a command of RKUI_MATERIAL_GROUP, or null for another command
 * or a group that the draw list does not have. */
static const rkui_draw_group* group_of(const rkui_sdl3_gpu_renderer* renderer,
                                       const rkui_draw_command* command) {
    if (command->material != RKUI_MATERIAL_GROUP || command->texture == 0 ||
        command->texture > renderer->group_count) {
        return NULL;
    }
    return &renderer->groups[command->texture - 1];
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
    const rkui_draw_command* command = &renderer->commands[index];
    const rkui_command_clip* clip = &renderer->clips[index];
    clip_uniform clip_block;
    if (uses_material_data(command->material)) {
        material_uniform uniform;
        fill_uniform(renderer, &renderer->material_data[index], &uniform);
        if (command->material == RKUI_MATERIAL_GROUP) {
            /* The texture can be larger than the group. */
            const group_picture* picture = &renderer->pictures[command->texture - 1];
            uniform.geometry[2] = (float)picture->width;
            uniform.geometry[3] = (float)picture->height;
        }
        SDL_PushGPUFragmentUniformData(command_buffer, 0, &uniform, sizeof(uniform));
    }
    SDL_zero(clip_block);
    clip_block.rect[0] = clip->shape.rect.x;
    clip_block.rect[1] = clip->shape.rect.y;
    clip_block.rect[2] = clip->shape.rect.width;
    clip_block.rect[3] = clip->shape.rect.height;
    copy_floats(clip_block.radii, clip->shape.radii, 8);
    copy_floats(clip_block.matrix, clip->to_shape, 4);
    clip_block.offset_kind[0] = clip->to_shape[4];
    clip_block.offset_kind[1] = clip->to_shape[5];
    clip_block.offset_kind[2] = (float)clip->kind;
    SDL_PushGPUFragmentUniformData(command_buffer, 1, &clip_block, sizeof(clip_block));
}

/* Draws the commands from `first` to `last` (not included), but not the
 * content of the groups between them: their pictures have it. */
static void draw_commands(const rkui_sdl3_gpu_renderer* renderer, const pipeline_set* pipelines,
                          SDL_GPUCommandBuffer* command_buffer, SDL_GPURenderPass* render_pass,
                          const target_area* area, Uint32 first, Uint32 last) {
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
                           renderer->index_size == 2 ? SDL_GPU_INDEXELEMENTSIZE_16BIT
                                                     : SDL_GPU_INDEXELEMENTSIZE_32BIT);
    for (i = first; i < last; ++i) {
        const rkui_draw_command* command = &renderer->commands[i];
        const rkui_draw_group* group = group_of(renderer, command);
        SDL_GPUGraphicsPipeline* pipeline = NULL;
        SDL_Rect scissor;
        if (group != NULL || command->material != RKUI_MATERIAL_GROUP) {
            pipeline = pipeline_of(pipelines, command);
        }
        if (pipeline != NULL && command->index_count != 0 && scissor_of(command, area, &scissor)) {
            if (pipeline != bound) {
                SDL_BindGPUGraphicsPipeline(render_pass, pipeline);
                bound = pipeline;
            }
            if (command->texture != 0) {
                bind_texture(renderer, render_pass, command);
            }
            push_uniforms(renderer, command_buffer, i);
            SDL_SetGPUScissor(render_pass, &scissor);
            SDL_DrawGPUIndexedPrimitives(render_pass, command->index_count, 1,
                                         command->index_offset, (Sint32)command->vertex_offset, 0);
        }
        if (group != NULL) {
            i += group->command_count;
        }
    }
}

/* Copies the groups of the draw list. The pictures of the last upload go to
 * `old_pictures`, and the new groups have none. Gives 0 when there is no
 * memory. */
static int copy_groups(rkui_sdl3_gpu_renderer* renderer, const rkui_draw_list* draw_list,
                       Uint32* out_old_count) {
    const int has_groups =
        draw_list->struct_size >= offsetof(rkui_draw_list, group_count) + sizeof(Uint32) &&
        draw_list->groups != NULL;
    const Uint32 count = has_groups ? draw_list->group_count : 0;
    group_picture* swapped;
    *out_old_count = 0;
    if (count > renderer->group_capacity) {
        void* larger = SDL_realloc(renderer->groups, count * sizeof(rkui_draw_group));
        if (larger == NULL) {
            return 0;
        }
        renderer->groups = (rkui_draw_group*)larger;
        larger = SDL_realloc(renderer->pictures, count * sizeof(group_picture));
        if (larger == NULL) {
            return 0;
        }
        renderer->pictures = (group_picture*)larger;
        larger = SDL_realloc(renderer->old_pictures, count * sizeof(group_picture));
        if (larger == NULL) {
            return 0;
        }
        renderer->old_pictures = (group_picture*)larger;
        renderer->group_capacity = count;
    }
    swapped = renderer->old_pictures;
    renderer->old_pictures = renderer->pictures;
    renderer->pictures = swapped;
    *out_old_count = renderer->group_count;
    renderer->group_count = count;
    if (count > 0) {
        SDL_memcpy(renderer->groups, draw_list->groups, count * sizeof(rkui_draw_group));
        SDL_memset(renderer->pictures, 0, count * sizeof(group_picture));
    }
    return 1;
}

static Uint32 picture_size(float size) {
    const Uint32 whole = SDL_max((Uint32)SDL_ceilf(size), 1);
    return (whole + RKUI_GROUP_SIZE_STEP - 1) / RKUI_GROUP_SIZE_STEP * RKUI_GROUP_SIZE_STEP;
}

/* Gives each group a texture: one of the last upload with the same size, or a
 * new one. Then releases the old ones that no group uses, so that the
 * textures never need more memory than the library counted. */
static int find_pictures(rkui_sdl3_gpu_renderer* renderer, Uint32 old_count) {
    Uint32 i;
    Uint32 old;
    int found_all = 1;
    for (i = 0; i < renderer->group_count; ++i) {
        group_picture* picture = &renderer->pictures[i];
        picture->width = picture_size(renderer->groups[i].bounds.width);
        picture->height = picture_size(renderer->groups[i].bounds.height);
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
    for (i = 0; i < renderer->group_count; ++i) {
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
    for (i = 0; i < renderer->group_count; ++i) {
        const rkui_draw_group* group = &renderer->groups[i];
        SDL_GPUColorTargetInfo target;
        SDL_GPUViewport viewport;
        SDL_GPURenderPass* render_pass;
        target_area area;
        area.left = (Uint32)group->bounds.x;
        area.top = (Uint32)group->bounds.y;
        area.right = area.left + (Uint32)SDL_ceilf(group->bounds.width);
        area.bottom = area.top + (Uint32)SDL_ceilf(group->bounds.height);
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
    if (!copy_commands(renderer, draw_list) ||
        !copy_groups(renderer, draw_list, &old_picture_count) ||
        !find_pictures(renderer, old_picture_count)) {
        renderer->command_count = 0;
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
        renderer->command_count = 0;
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    /* Cycle the transfer buffer: the GPU can still read the data of the last
     * frame from it. */
    mapped =
        (unsigned char*)SDL_MapGPUTransferBuffer(renderer->device, renderer->transfer_buffer, true);
    if (mapped == NULL) {
        renderer->command_count = 0;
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
    target_area area;
    if (renderer == NULL || command_buffer == NULL || render_pass == NULL || width == 0 ||
        height == 0) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (renderer->command_count == 0 || renderer->vertex_buffer == NULL) {
        return RKUI_OK;
    }
    area.left = 0;
    area.top = 0;
    area.right = width;
    area.bottom = height;
    draw_commands(renderer, &renderer->pipelines, command_buffer, render_pass, &area, 0,
                  renderer->command_count);
    return RKUI_OK;
}
