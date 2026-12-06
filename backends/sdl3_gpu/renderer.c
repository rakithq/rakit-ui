/* Rakit UI SDL3 GPU backend. See rakit_ui_sdl3_gpu.h. */
#include "rakit_ui_sdl3_gpu.h"

#include "glyph_coverage_frag_spv.h"
#include "glyph_frag_spv.h"
#include "rakit_ui.h"
#include "solid_frag_spv.h"
#include "solid_vert_spv.h"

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

struct rkui_sdl3_gpu_renderer {
    SDL_GPUDevice* device;
    SDL_GPUGraphicsPipeline* pipeline;
    SDL_GPUGraphicsPipeline* glyph_pipeline;
    SDL_GPUGraphicsPipeline* coverage_pipeline;
    SDL_GPUSampler* sampler;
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
    Uint32 index_size;
    int uploaded;
};

/* The size of the color target, for the vertex shader. */
typedef struct target_uniform {
    float width;
    float height;
} target_uniform;

static SDL_GPUShader* create_shader(SDL_GPUDevice* device, const unsigned char* code,
                                    size_t code_size, SDL_GPUShaderStage stage,
                                    Uint32 uniform_buffers, Uint32 samplers) {
    SDL_GPUShaderCreateInfo info;
    SDL_zero(info);
    info.code_size = code_size;
    info.code = code;
    info.entrypoint = "main";
    info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    info.stage = stage;
    info.num_uniform_buffers = uniform_buffers;
    info.num_samplers = samplers;
    return SDL_CreateGPUShader(device, &info);
}

/* Makes the pipeline of a material: the vertex shader of all materials and
 * the fragment shader `code`, with `samplers` samplers. */
static SDL_GPUGraphicsPipeline* create_pipeline(SDL_GPUDevice* device,
                                                SDL_GPUTextureFormat color_format,
                                                const unsigned char* code, size_t code_size,
                                                Uint32 samplers) {
    SDL_GPUShader* vertex_shader = create_shader(device, solid_vert_spv, solid_vert_spv_size,
                                                 SDL_GPU_SHADERSTAGE_VERTEX, 1, 0);
    SDL_GPUShader* fragment_shader =
        create_shader(device, code, code_size, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, samplers);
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

rkui_result rkui_sdl3_gpu_renderer_create(SDL_GPUDevice* device, SDL_GPUTextureFormat color_format,
                                          rkui_sdl3_gpu_renderer** out_renderer) {
    rkui_sdl3_gpu_renderer* renderer;
    if (out_renderer == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_renderer = NULL;
    if (device == NULL || (SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_SPIRV) == 0) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    renderer = (rkui_sdl3_gpu_renderer*)SDL_calloc(1, sizeof(*renderer));
    if (renderer == NULL) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    renderer->device = device;
    renderer->pipeline =
        create_pipeline(device, color_format, solid_frag_spv, solid_frag_spv_size, 0);
    renderer->glyph_pipeline =
        create_pipeline(device, color_format, glyph_frag_spv, glyph_frag_spv_size, 1);
    renderer->coverage_pipeline = create_pipeline(device, color_format, glyph_coverage_frag_spv,
                                                  glyph_coverage_frag_spv_size, 1);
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
    }
    if (renderer->pipeline == NULL || renderer->glyph_pipeline == NULL ||
        renderer->coverage_pipeline == NULL || renderer->sampler == NULL) {
        rkui_sdl3_gpu_renderer_destroy(renderer);
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    *out_renderer = renderer;
    return RKUI_OK;
}

rkui_result rkui_sdl3_gpu_renderer_destroy(rkui_sdl3_gpu_renderer* renderer) {
    if (renderer == NULL) {
        return RKUI_OK;
    }
    SDL_ReleaseGPUBuffer(renderer->device, renderer->vertex_buffer);
    SDL_ReleaseGPUBuffer(renderer->device, renderer->index_buffer);
    SDL_ReleaseGPUTransferBuffer(renderer->device, renderer->transfer_buffer);
    SDL_ReleaseGPUTransferBuffer(renderer->device, renderer->texture_transfer);
    SDL_ReleaseGPUGraphicsPipeline(renderer->device, renderer->pipeline);
    SDL_ReleaseGPUGraphicsPipeline(renderer->device, renderer->glyph_pipeline);
    SDL_ReleaseGPUGraphicsPipeline(renderer->device, renderer->coverage_pipeline);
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
                      Uint32 width, Uint32 height, const void* data, size_t row_pitch) {
    const Uint32 size = width * height;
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
        unsigned char* target = renderer->pending_bytes + renderer->pending_size + (row * width);
        if (data == NULL) {
            SDL_memset(target, 0, width);
        } else {
            SDL_memcpy(target, (const unsigned char*)data + (row * row_pitch), width);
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
    SDL_GPUTexture* texture;
    if (format != RKUI_TEXTURE_FORMAT_R8) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    SDL_zero(info);
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = width;
    info.height = height;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    texture = SDL_CreateGPUTexture(renderer->device, &info);
    if (texture == NULL) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    /* A new texture starts with all pixels 0. */
    if (!add_update(renderer, texture, 0, 0, width, height, NULL, width)) {
        SDL_ReleaseGPUTexture(renderer->device, texture);
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    *out_texture = (uint64_t)(uintptr_t)texture;
    return RKUI_OK;
}

static void update_texture(void* user_data, uint64_t texture, uint32_t x, uint32_t y,
                           uint32_t width, uint32_t height, const void* data, size_t row_pitch) {
    rkui_sdl3_gpu_renderer* renderer = (rkui_sdl3_gpu_renderer*)user_data;
    if (!add_update(renderer, (SDL_GPUTexture*)(uintptr_t)texture, x, y, width, height, data,
                    row_pitch)) {
        renderer->lost_update = 1;
    }
}

static void destroy_texture(void* user_data, uint64_t texture) {
    rkui_sdl3_gpu_renderer* renderer = (rkui_sdl3_gpu_renderer*)user_data;
    SDL_GPUTexture* gpu_texture = (SDL_GPUTexture*)(uintptr_t)texture;
    Uint32 i;
    /* Updates of the texture that wait do nothing now. */
    for (i = 0; i < renderer->update_count; ++i) {
        if (renderer->updates[i].texture == gpu_texture) {
            renderer->updates[i].texture = NULL;
        }
    }
    SDL_ReleaseGPUTexture(renderer->device, gpu_texture);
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
    if (draw_list->command_count > renderer->command_capacity) {
        void* larger =
            SDL_realloc(renderer->commands, draw_list->command_count * sizeof(rkui_draw_command));
        if (larger == NULL) {
            return 0;
        }
        renderer->commands = (rkui_draw_command*)larger;
        renderer->command_capacity = draw_list->command_count;
    }
    if (draw_list->command_count > 0) {
        SDL_memcpy(renderer->commands, draw_list->commands,
                   draw_list->command_count * sizeof(rkui_draw_command));
    }
    renderer->command_count = draw_list->command_count;
    renderer->index_size = draw_list->index_size;
    return 1;
}

rkui_result rkui_sdl3_gpu_renderer_upload(rkui_sdl3_gpu_renderer* renderer,
                                          SDL_GPUCommandBuffer* command_buffer,
                                          const rkui_draw_list* draw_list) {
    Uint32 vertex_bytes;
    Uint32 index_bytes;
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
    if (!copy_commands(renderer, draw_list)) {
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
    renderer->uploaded = 1;
    return RKUI_OK;
}

rkui_result rkui_sdl3_gpu_renderer_draw(rkui_sdl3_gpu_renderer* renderer,
                                        SDL_GPUCommandBuffer* command_buffer,
                                        SDL_GPURenderPass* render_pass, uint32_t width,
                                        uint32_t height) {
    target_uniform target;
    SDL_GPUBufferBinding binding;
    SDL_Rect full_target;
    SDL_GPUGraphicsPipeline* bound = NULL;
    Uint32 i;
    if (renderer == NULL || command_buffer == NULL || render_pass == NULL || width == 0 ||
        height == 0) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (renderer->command_count == 0 || renderer->vertex_buffer == NULL) {
        return RKUI_OK;
    }
    target.width = (float)width;
    target.height = (float)height;
    full_target.x = 0;
    full_target.y = 0;
    full_target.w = (int)width;
    full_target.h = (int)height;

    SDL_PushGPUVertexUniformData(command_buffer, 0, &target, sizeof(target));
    SDL_zero(binding);
    binding.buffer = renderer->vertex_buffer;
    SDL_BindGPUVertexBuffers(render_pass, 0, &binding, 1);
    binding.buffer = renderer->index_buffer;
    SDL_BindGPUIndexBuffer(render_pass, &binding,
                           renderer->index_size == 2 ? SDL_GPU_INDEXELEMENTSIZE_16BIT
                                                     : SDL_GPU_INDEXELEMENTSIZE_32BIT);
    for (i = 0; i < renderer->command_count; ++i) {
        const rkui_draw_command* command = &renderer->commands[i];
        SDL_GPUGraphicsPipeline* pipeline;
        if (command->index_count == 0) {
            continue;
        }
        if (command->material == RKUI_MATERIAL_SOLID) {
            pipeline = renderer->pipeline;
        } else if (command->material == RKUI_MATERIAL_GLYPH && command->texture != 0) {
            pipeline = renderer->glyph_pipeline;
        } else if (command->material == RKUI_MATERIAL_GLYPH_COVERAGE && command->texture != 0) {
            pipeline = renderer->coverage_pipeline;
        } else {
            continue;
        }
        if (pipeline != bound) {
            SDL_BindGPUGraphicsPipeline(render_pass, pipeline);
            bound = pipeline;
        }
        if (command->material != RKUI_MATERIAL_SOLID) {
            SDL_GPUTextureSamplerBinding atlas;
            atlas.texture = (SDL_GPUTexture*)(uintptr_t)command->texture;
            atlas.sampler = renderer->sampler;
            SDL_BindGPUFragmentSamplers(render_pass, 0, &atlas, 1);
        }
        if (command->use_scissor != 0) {
            SDL_Rect scissor;
            scissor.x = (int)command->scissor.x;
            scissor.y = (int)command->scissor.y;
            scissor.w = (int)command->scissor.width;
            scissor.h = (int)command->scissor.height;
            SDL_SetGPUScissor(render_pass, &scissor);
        } else {
            SDL_SetGPUScissor(render_pass, &full_target);
        }
        SDL_DrawGPUIndexedPrimitives(render_pass, command->index_count, 1, command->index_offset,
                                     (Sint32)command->vertex_offset, 0);
    }
    return RKUI_OK;
}
