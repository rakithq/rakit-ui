/* Rakit UI SDL3 GPU backend. See rakit_ui_sdl3_gpu.h. */
#include "rakit_ui_sdl3_gpu.h"

#include "rakit_ui.h"
#include "solid_frag_spv.h"
#include "solid_vert_spv.h"

#include <SDL3/SDL.h>
#include <stddef.h>
#include <stdint.h>

struct rkui_sdl3_gpu_renderer {
    SDL_GPUDevice* device;
    SDL_GPUGraphicsPipeline* pipeline;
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
                                    Uint32 uniform_buffers) {
    SDL_GPUShaderCreateInfo info;
    SDL_zero(info);
    info.code_size = code_size;
    info.code = code;
    info.entrypoint = "main";
    info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    info.stage = stage;
    info.num_uniform_buffers = uniform_buffers;
    return SDL_CreateGPUShader(device, &info);
}

static SDL_GPUGraphicsPipeline* create_pipeline(SDL_GPUDevice* device,
                                                SDL_GPUTextureFormat color_format) {
    SDL_GPUShader* vertex_shader =
        create_shader(device, solid_vert_spv, solid_vert_spv_size, SDL_GPU_SHADERSTAGE_VERTEX, 1);
    SDL_GPUShader* fragment_shader =
        create_shader(device, solid_frag_spv, solid_frag_spv_size, SDL_GPU_SHADERSTAGE_FRAGMENT, 0);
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
    renderer->pipeline = create_pipeline(device, color_format);
    if (renderer->pipeline == NULL) {
        SDL_free(renderer);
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
    SDL_ReleaseGPUGraphicsPipeline(renderer->device, renderer->pipeline);
    SDL_free(renderer->commands);
    SDL_free(renderer);
    return RKUI_OK;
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

    SDL_BindGPUGraphicsPipeline(render_pass, renderer->pipeline);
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
        if (command->material != RKUI_MATERIAL_SOLID || command->texture != 0 ||
            command->index_count == 0) {
            continue;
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
