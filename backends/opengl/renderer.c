/* Rakit UI OpenGL backend. See rakit_ui_opengl.h. */
#include "rakit_ui_opengl.h"

#include "frame.h"
#include "gl.h"
#include "glyph_coverage_frag_glsl.h"
#include "glyph_frag_glsl.h"
#include "gradient_frag_glsl.h"
#include "nine_slice_frag_glsl.h"
#include "pictures.h"
#include "rakit_ui.h"
#include "rounded_box_frag_glsl.h"
#include "scissor.h"
#include "shadow_frag_glsl.h"
#include "solid_frag_glsl.h"
#include "state.h"
#include "texture_updates.h"
#include "textured_frag_glsl.h"
#include "uniforms.h"
#include "vertex_vert_glsl.h"

#include <float.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* The uniform buffer bindings of the fragment shaders. */
#define MATERIAL_BINDING 0
#define CLIP_BINDING 1

/* A texture of the library: the texture handle points to it. */
typedef struct renderer_texture {
    /* 0 until the next upload makes it. */
    GLuint name;
    uint32_t width;
    uint32_t height;
    rkui_texture_format format;
    /* The next texture that waits for its deletion. */
    struct renderer_texture* next;
} renderer_texture;

/* A program of the vertex shader and one fragment shader. */
typedef struct shader_program {
    GLuint name;
    GLint target;
} shader_program;

/* The programs, one for each fragment shader. */
enum {
    PROGRAM_SOLID,
    PROGRAM_GLYPH,
    PROGRAM_COVERAGE,
    PROGRAM_TEXTURED,
    PROGRAM_ROUNDED_BOX,
    PROGRAM_SHADOW,
    PROGRAM_GRADIENT,
    PROGRAM_NINE_SLICE,
    PROGRAM_COUNT
};

/* The places of the uniform blocks of a command in the uniform buffer. */
typedef struct command_blocks {
    size_t material;
    size_t clip;
} command_blocks;

struct rkui_opengl_renderer {
    gl_functions gl;
    shader_program programs[PROGRAM_COUNT];
    GLuint sampler;
    /* Images repeat: background-repeat. */
    GLuint repeat_sampler;
    GLuint vertex_array;
    GLuint vertex_buffer;
    GLuint index_buffer;
    GLuint uniform_buffer;
    /* The framebuffer for the pictures of the opacity groups. */
    GLuint framebuffer;
    /* The pictures of the opacity groups of the last upload. */
    rkui_backend_pictures pictures;
    /* The texture updates from the library since the last upload, and the
     * textures to delete. The library makes them during rkui_update, when the
     * context may not be current. */
    rkui_backend_texture_updates updates;
    renderer_texture* unused_textures;
    /* True when the host could not keep a texture update: the texture can
     * have wrong pixels. */
    int lost_update;
    /* A copy of the commands of the last upload. */
    rkui_backend_frame frame;
    /* The uniform blocks of the commands, and their places. A place is a
     * multiple of the alignment of the context. */
    command_blocks* blocks;
    uint32_t block_capacity;
    unsigned char* uniforms;
    size_t uniform_capacity;
    size_t uniform_alignment;
    /* The device pixels in one px of the next draw list and of the frame. */
    float pixel_ratio;
    float frame_ratio;
    /* False when the host does not need its OpenGL state back. */
    int saves_state;
    /* The largest width and height of a texture of the context. */
    uint32_t max_texture_size;
    int uploaded;
};

/* ---- The shaders ---- */

/* The text of a shader, with no zero at the end. */
typedef struct shader_text {
    const unsigned char* text;
    size_t size;
} shader_text;

#define SHADER_TEXT(name) {name##_glsl, name##_glsl_size}

/* Makes a shader. The files start with the version of desktop OpenGL: OpenGL
 * ES gets other lines in place of the first one. Gives 0 on failure. */
static GLuint create_shader(const gl_functions* gl, GLenum type, const shader_text* source) {
    static const char desktop_start[] = "#version 330 core\n";
    static const char es_start[] = "#version 300 es\n"
                                   "precision highp float;\n"
                                   "precision highp int;\n"
                                   "precision highp sampler2D;\n";
    const char* text = (const char*)source->text;
    const char* end = (const char*)memchr(text, '\n', source->size);
    const size_t first_line = (size_t)(end - text) + 1;
    const char* strings[2];
    GLint lengths[2];
    GLint compiled = 0;
    const GLuint shader = gl->CreateShader(type);
    if (shader == 0) {
        return 0;
    }
    strings[0] = gl->is_es ? es_start : desktop_start;
    lengths[0] = (GLint)strlen(strings[0]);
    strings[1] = text + first_line;
    lengths[1] = (GLint)(source->size - first_line);
    gl->ShaderSource(shader, 2, strings, lengths);
    gl->CompileShader(shader);
    gl->GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        gl->DeleteShader(shader);
        return 0;
    }
    return shader;
}

/* Gives a uniform block of a program its binding. The compiler can remove a
 * block that the shader does not use. */
static void bind_block(const gl_functions* gl, GLuint program, const char* name, GLuint binding) {
    const GLuint block = gl->GetUniformBlockIndex(program, name);
    if (block != GL_INVALID_INDEX) {
        gl->UniformBlockBinding(program, block, binding);
    }
}

static int create_program(const gl_functions* gl, GLuint vertex_shader, const shader_text* source,
                          shader_program* out) {
    const GLuint fragment_shader = create_shader(gl, GL_FRAGMENT_SHADER, source);
    GLint linked = 0;
    if (fragment_shader == 0) {
        return 0;
    }
    out->name = gl->CreateProgram();
    gl->AttachShader(out->name, vertex_shader);
    gl->AttachShader(out->name, fragment_shader);
    gl->LinkProgram(out->name);
    /* The program keeps the shader until the program goes away. */
    gl->DeleteShader(fragment_shader);
    gl->GetProgramiv(out->name, GL_LINK_STATUS, &linked);
    if (!linked) {
        return 0;
    }
    out->target = gl->GetUniformLocation(out->name, "target");
    bind_block(gl, out->name, "block_Material_0", MATERIAL_BINDING);
    bind_block(gl, out->name, "block_Clip_0", CLIP_BINDING);
    /* The only sampler of a shader reads texture unit 0, which is the value
     * of each new sampler uniform. */
    return 1;
}

/* Makes the programs of all materials. Gives 0 on failure; the destruction
 * of the renderer deletes the ones that it made. */
static int create_programs(rkui_opengl_renderer* renderer) {
    static const shader_text vertex_text = SHADER_TEXT(vertex_vert);
    /* In the order of the PROGRAM_ constants. */
    static const shader_text texts[PROGRAM_COUNT] = {
        SHADER_TEXT(solid_frag),    SHADER_TEXT(glyph_frag),       SHADER_TEXT(glyph_coverage_frag),
        SHADER_TEXT(textured_frag), SHADER_TEXT(rounded_box_frag), SHADER_TEXT(shadow_frag),
        SHADER_TEXT(gradient_frag), SHADER_TEXT(nine_slice_frag),
    };
    const gl_functions* gl = &renderer->gl;
    const GLuint vertex_shader = create_shader(gl, GL_VERTEX_SHADER, &vertex_text);
    int made_all = vertex_shader != 0;
    int i;
    for (i = 0; i < PROGRAM_COUNT && made_all; ++i) {
        made_all = create_program(gl, vertex_shader, &texts[i], &renderer->programs[i]);
    }
    gl->DeleteShader(vertex_shader);
    return made_all;
}

/* ---- The renderer ---- */

static GLuint create_sampler(const gl_functions* gl, GLint wrap) {
    GLuint sampler = 0;
    gl->GenSamplers(1, &sampler);
    /* The SDF shader needs linear filtering. Coverage quads are on whole
     * pixels, so the filter does not change them. */
    gl->SamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->SamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->SamplerParameteri(sampler, GL_TEXTURE_WRAP_S, wrap);
    gl->SamplerParameteri(sampler, GL_TEXTURE_WRAP_T, wrap);
    return sampler;
}

/* Makes the vertex array: the layout of rkui_vertex and the index buffer. The
 * draws set the start of the vertices. */
static void create_vertex_array(rkui_opengl_renderer* renderer) {
    const gl_functions* gl = &renderer->gl;
    GLuint attribute;
    gl->GenVertexArrays(1, &renderer->vertex_array);
    gl->BindVertexArray(renderer->vertex_array);
    for (attribute = 0; attribute < 3; ++attribute) {
        gl->EnableVertexAttribArray(attribute);
    }
    gl->GenBuffers(1, &renderer->index_buffer);
    gl->BindBuffer(GL_ELEMENT_ARRAY_BUFFER, renderer->index_buffer);
}

rkui_result rkui_opengl_renderer_create(rkui_opengl_get_function get_function,
                                        rkui_opengl_renderer** out_renderer) {
    rkui_opengl_renderer* renderer;
    gl_state state;
    rkui_result result;
    GLint alignment = 0;
    GLint max_texture_size = 0;
    if (out_renderer == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_renderer = NULL;
    if (get_function == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    renderer = (rkui_opengl_renderer*)calloc(1, sizeof(*renderer));
    if (renderer == NULL) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    renderer->pixel_ratio = 1.0f;
    renderer->frame_ratio = 1.0f;
    renderer->saves_state = 1;
    result = rkui_opengl_load(get_function, &renderer->gl);
    if (result != RKUI_OK) {
        free(renderer);
        return result;
    }
    if (!create_programs(renderer)) {
        rkui_opengl_renderer_destroy(renderer);
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    rkui_opengl_save_state(&renderer->gl, renderer->saves_state, &state);
    create_vertex_array(renderer);
    rkui_opengl_restore_state(&renderer->gl, &state);
    renderer->gl.GenBuffers(1, &renderer->vertex_buffer);
    renderer->gl.GenBuffers(1, &renderer->uniform_buffer);
    renderer->gl.GenFramebuffers(1, &renderer->framebuffer);
    renderer->sampler = create_sampler(&renderer->gl, GL_CLAMP_TO_EDGE);
    renderer->repeat_sampler = create_sampler(&renderer->gl, GL_REPEAT);
    renderer->gl.GetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &alignment);
    renderer->uniform_alignment = alignment > 0 ? (size_t)alignment : 1;
    renderer->gl.GetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_size);
    renderer->max_texture_size = max_texture_size > 0 ? (uint32_t)max_texture_size : 0;
    if (renderer->vertex_array == 0 || renderer->vertex_buffer == 0 ||
        renderer->index_buffer == 0 || renderer->uniform_buffer == 0 ||
        renderer->framebuffer == 0 || renderer->sampler == 0 || renderer->repeat_sampler == 0) {
        rkui_opengl_renderer_destroy(renderer);
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    *out_renderer = renderer;
    return RKUI_OK;
}

/* Deletes the textures that the library destroyed since the last call. */
static void delete_unused_textures(rkui_opengl_renderer* renderer) {
    while (renderer->unused_textures != NULL) {
        renderer_texture* texture = renderer->unused_textures;
        renderer->unused_textures = texture->next;
        renderer->gl.DeleteTextures(1, &texture->name);
        free(texture);
    }
}

/* Deletes the texture of a picture. */
static void delete_picture(const gl_functions* gl, const rkui_backend_picture* picture) {
    const GLuint name = (GLuint)picture->texture;
    gl->DeleteTextures(1, &name);
}

rkui_result rkui_opengl_renderer_destroy(rkui_opengl_renderer* renderer) {
    const gl_functions* gl;
    uint32_t i;
    if (renderer == NULL) {
        return RKUI_OK;
    }
    /* OpenGL ignores the name 0 in each of these calls. */
    gl = &renderer->gl;
    delete_unused_textures(renderer);
    for (i = 0; i < PROGRAM_COUNT; ++i) {
        gl->DeleteProgram(renderer->programs[i].name);
    }
    for (i = 0; i < renderer->pictures.count; ++i) {
        delete_picture(gl, &renderer->pictures.items[i]);
    }
    gl->DeleteSamplers(1, &renderer->sampler);
    gl->DeleteSamplers(1, &renderer->repeat_sampler);
    gl->DeleteVertexArrays(1, &renderer->vertex_array);
    gl->DeleteBuffers(1, &renderer->vertex_buffer);
    gl->DeleteBuffers(1, &renderer->index_buffer);
    gl->DeleteBuffers(1, &renderer->uniform_buffer);
    gl->DeleteFramebuffers(1, &renderer->framebuffer);
    rkui_backend_texture_updates_release(&renderer->updates);
    rkui_backend_frame_release(&renderer->frame);
    rkui_backend_pictures_release(&renderer->pictures);
    free(renderer->blocks);
    free(renderer->uniforms);
    free(renderer);
    return RKUI_OK;
}

rkui_result rkui_opengl_renderer_set_state_saving(rkui_opengl_renderer* renderer, uint32_t save) {
    if (renderer == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    renderer->saves_state = save != 0;
    return RKUI_OK;
}

rkui_result rkui_opengl_renderer_set_pixel_ratio(rkui_opengl_renderer* renderer,
                                                 float pixel_ratio) {
    /* A ratio that is not a number fails the first compare. */
    if (renderer == NULL || !(pixel_ratio >= 0.0f) || pixel_ratio > FLT_MAX) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    renderer->pixel_ratio = pixel_ratio == 0.0f ? 1.0f : pixel_ratio;
    return RKUI_OK;
}

/* ---- The textures ---- */

/* Keeps a copy of pixels for a texture until the next upload. `data` null
 * gives zero pixels. Gives 0 when there is no memory. */
static int add_update(rkui_opengl_renderer* renderer, renderer_texture* texture, uint32_t x,
                      uint32_t y, uint32_t width, uint32_t height, const void* data,
                      size_t row_pitch) {
    rkui_backend_texture_update update;
    memset(&update, 0, sizeof(update));
    update.texture = texture;
    update.x = x;
    update.y = y;
    update.width = width;
    update.height = height;
    return rkui_backend_texture_updates_add(&renderer->updates, &update, data, row_pitch,
                                            texture->format == RKUI_TEXTURE_FORMAT_R8 ? 1 : 4);
}

static rkui_result create_texture(void* user_data, uint32_t width, uint32_t height,
                                  rkui_texture_format format, uint64_t* out_texture) {
    rkui_opengl_renderer* renderer = (rkui_opengl_renderer*)user_data;
    renderer_texture* texture;
    if ((format != RKUI_TEXTURE_FORMAT_R8 && format != RKUI_TEXTURE_FORMAT_RGBA8) ||
        width > renderer->max_texture_size || height > renderer->max_texture_size) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    texture = (renderer_texture*)calloc(1, sizeof(*texture));
    if (texture == NULL) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    texture->width = width;
    texture->height = height;
    texture->format = format;
    /* A new texture starts with all pixels 0. */
    if (!add_update(renderer, texture, 0, 0, width, height, NULL, 0)) {
        free(texture);
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    *out_texture = (uint64_t)(uintptr_t)texture;
    return RKUI_OK;
}

static void update_texture(void* user_data, uint64_t texture, uint32_t x, uint32_t y,
                           uint32_t width, uint32_t height, const void* data, size_t row_pitch) {
    rkui_opengl_renderer* renderer = (rkui_opengl_renderer*)user_data;
    if (!add_update(renderer, (renderer_texture*)(uintptr_t)texture, x, y, width, height, data,
                    row_pitch)) {
        renderer->lost_update = 1;
    }
}

static void destroy_texture(void* user_data, uint64_t texture) {
    rkui_opengl_renderer* renderer = (rkui_opengl_renderer*)user_data;
    renderer_texture* target = (renderer_texture*)(uintptr_t)texture;
    rkui_backend_texture_updates_forget(&renderer->updates, target);
    target->next = renderer->unused_textures;
    renderer->unused_textures = target;
    /* The commands of the last upload can use the texture. The next upload
     * deletes it, so that one copies the draw list, also with `changed` 0. */
    renderer->uploaded = 0;
}

rkui_result rkui_opengl_renderer_get_texture_interface(rkui_opengl_renderer* renderer,
                                                       rkui_texture_interface* out_textures) {
    if (out_textures == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    memset(out_textures, 0, sizeof(*out_textures));
    if (renderer == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    out_textures->user_data = renderer;
    out_textures->create = create_texture;
    out_textures->update = update_texture;
    out_textures->destroy = destroy_texture;
    return RKUI_OK;
}

/* Makes a texture with no pixels and binds it. */
static GLuint make_texture(const gl_functions* gl, uint32_t width, uint32_t height, int is_r8) {
    GLuint name = 0;
    gl->GenTextures(1, &name);
    gl->BindTexture(GL_TEXTURE_2D, name);
    gl->TexImage2D(GL_TEXTURE_2D, 0, is_r8 ? GL_R8 : GL_RGBA8, (GLsizei)width, (GLsizei)height, 0,
                   is_r8 ? GL_RED : GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    return name;
}

/* Copies the texture updates that wait to their textures. */
static void upload_textures(rkui_opengl_renderer* renderer) {
    const gl_functions* gl = &renderer->gl;
    uint32_t i;
    for (i = 0; i < renderer->updates.count; ++i) {
        const rkui_backend_texture_update* update = &renderer->updates.items[i];
        renderer_texture* texture = (renderer_texture*)update->texture;
        int is_r8;
        if (texture == NULL) {
            continue;
        }
        is_r8 = texture->format == RKUI_TEXTURE_FORMAT_R8;
        if (texture->name == 0) {
            texture->name = make_texture(gl, texture->width, texture->height, is_r8);
        } else {
            gl->BindTexture(GL_TEXTURE_2D, texture->name);
        }
        gl->TexSubImage2D(GL_TEXTURE_2D, 0, (GLint)update->x, (GLint)update->y,
                          (GLsizei)update->width, (GLsizei)update->height, is_r8 ? GL_RED : GL_RGBA,
                          GL_UNSIGNED_BYTE, renderer->updates.bytes + update->offset);
    }
    rkui_backend_texture_updates_clear(&renderer->updates);
}

/* ---- The draws ---- */

/* The program of a command, or null for a material that the renderer does not
 * draw, or a textured material with no texture. */
static const shader_program* program_of(const rkui_opengl_renderer* renderer,
                                        const rkui_draw_command* command) {
    const shader_program* programs = renderer->programs;
    const int textured = command->texture != 0;
    switch (command->material) {
    case RKUI_MATERIAL_SOLID:
        return &programs[PROGRAM_SOLID];
    case RKUI_MATERIAL_GLYPH:
        return textured ? &programs[PROGRAM_GLYPH] : NULL;
    case RKUI_MATERIAL_GLYPH_COVERAGE:
        return textured ? &programs[PROGRAM_COVERAGE] : NULL;
    case RKUI_MATERIAL_TEXTURED:
        return textured ? &programs[PROGRAM_TEXTURED] : NULL;
    case RKUI_MATERIAL_ROUNDED_BOX:
        return &programs[PROGRAM_ROUNDED_BOX];
    case RKUI_MATERIAL_SHADOW:
        return &programs[PROGRAM_SHADOW];
    case RKUI_MATERIAL_GRADIENT:
        return &programs[PROGRAM_GRADIENT];
    case RKUI_MATERIAL_NINE_SLICE:
        return textured ? &programs[PROGRAM_NINE_SLICE] : NULL;
    case RKUI_MATERIAL_GROUP:
        return rkui_backend_frame_group(&renderer->frame, command) != NULL
                   ? &programs[PROGRAM_TEXTURED]
                   : NULL;
    default:
        return NULL;
    }
}

static void bind_texture(const rkui_opengl_renderer* renderer, const rkui_draw_command* command) {
    const gl_functions* gl = &renderer->gl;
    if (command->material == RKUI_MATERIAL_GROUP) {
        gl->BindTexture(GL_TEXTURE_2D,
                        (GLuint)renderer->pictures.items[command->texture - 1].texture);
    } else {
        gl->BindTexture(GL_TEXTURE_2D,
                        ((const renderer_texture*)(uintptr_t)command->texture)->name);
    }
    gl->BindSampler(0, command->material == RKUI_MATERIAL_TEXTURED ? renderer->repeat_sampler
                                                                   : renderer->sampler);
}

/* Binds the uniform blocks of a command. */
static void bind_blocks(const rkui_opengl_renderer* renderer, uint32_t index) {
    const gl_functions* gl = &renderer->gl;
    const command_blocks* blocks = &renderer->blocks[index];
    if (rkui_backend_uses_material_data(renderer->frame.commands[index].material)) {
        gl->BindBufferRange(GL_UNIFORM_BUFFER, MATERIAL_BINDING, renderer->uniform_buffer,
                            (GLintptr)blocks->material, sizeof(rkui_backend_material_uniform));
    }
    gl->BindBufferRange(GL_UNIFORM_BUFFER, CLIP_BINDING, renderer->uniform_buffer,
                        (GLintptr)blocks->clip, sizeof(rkui_backend_clip_uniform));
}

/* Moves the start of the vertices: OpenGL ES 3.0 has no draw with a number to
 * add to each index. */
static void set_first_vertex(const gl_functions* gl, uint32_t vertex) {
    const uintptr_t start = (uintptr_t)vertex * sizeof(rkui_vertex);
    gl->VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(rkui_vertex),
                            (const void*)(start + offsetof(rkui_vertex, x)));
    gl->VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(rkui_vertex),
                            (const void*)(start + offsetof(rkui_vertex, u)));
    gl->VertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(rkui_vertex),
                            (const void*)(start + offsetof(rkui_vertex, color)));
}

/* Draws the commands from `first` to `last` (not included), but not the
 * content of the groups between them: their pictures have it. The target
 * shows the part `area` of the draw list, in device pixels. In a picture, the
 * top row is the lowest row of the framebuffer (`is_picture`), so that all
 * textures have their top row first. */
static void draw_commands(const rkui_opengl_renderer* renderer, const rkui_backend_area* area,
                          int is_picture, uint32_t first, uint32_t last) {
    const gl_functions* gl = &renderer->gl;
    const rkui_backend_frame* frame = &renderer->frame;
    const GLenum index_type = frame->index_size == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
    /* The vertices stay in draw list px, so the size of the target does too. */
    const float right = (float)area->right / renderer->frame_ratio;
    const float bottom = (float)area->bottom / renderer->frame_ratio;
    const shader_program* bound = NULL;
    uint32_t first_vertex = 0;
    uint32_t i;
    /* The viewport moves the vertices, so that the corner of the area is at
     * the corner of the target. */
    gl->Viewport(-(GLint)area->left, -(GLint)area->top, (GLsizei)area->right,
                 (GLsizei)area->bottom);
    gl->BindVertexArray(renderer->vertex_array);
    gl->BindBuffer(GL_ARRAY_BUFFER, renderer->vertex_buffer);
    set_first_vertex(gl, 0);
    for (i = first; i < last; ++i) {
        const rkui_draw_command* command = &frame->commands[i];
        const rkui_draw_group* group = rkui_backend_frame_group(frame, command);
        const shader_program* program = program_of(renderer, command);
        rkui_backend_area scissor;
        if (program != NULL && command->index_count != 0 &&
            rkui_backend_scissor(command, area, &scissor)) {
            const uint32_t height = scissor.bottom - scissor.top;
            const uint32_t lowest = is_picture ? scissor.top : area->bottom - scissor.bottom;
            if (program != bound) {
                gl->UseProgram(program->name);
                gl->Uniform3f(program->target, right, bottom, is_picture ? -1.0f : 1.0f);
                bound = program;
            }
            if (command->texture != 0) {
                bind_texture(renderer, command);
            }
            bind_blocks(renderer, i);
            if (command->vertex_offset != first_vertex) {
                first_vertex = command->vertex_offset;
                set_first_vertex(gl, first_vertex);
            }
            gl->Scissor((GLint)scissor.left, (GLint)lowest, (GLsizei)(scissor.right - scissor.left),
                        (GLsizei)height);
            gl->DrawElements(GL_TRIANGLES, (GLsizei)command->index_count, index_type,
                             (const void*)((uintptr_t)command->index_offset * frame->index_size));
        }
        if (group != NULL) {
            i += group->command_count;
        }
    }
}

/* ---- The upload ---- */

/* Deletes the pictures that no group uses. */
static void delete_old_pictures(const rkui_opengl_renderer* renderer) {
    const rkui_backend_pictures* pictures = &renderer->pictures;
    uint32_t i;
    for (i = 0; i < pictures->old_count; ++i) {
        delete_picture(&renderer->gl, &pictures->old_items[i]);
    }
}

/* Makes the picture the target of the draws, and makes its texture when it has
 * none. Gives 0 when OpenGL cannot draw in the texture. */
static int bind_picture(const gl_functions* gl, rkui_backend_picture* picture) {
    const int is_new = picture->texture == 0;
    if (is_new) {
        picture->texture = make_texture(gl, picture->width, picture->height, 0);
    }
    gl->FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                             (GLuint)picture->texture, 0);
    /* The answer stays the same for a texture, and the question is slow in a
     * browser. */
    if (is_new && gl->CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        delete_picture(gl, picture);
        picture->texture = 0;
        return 0;
    }
    return 1;
}

/* Draws the picture of each group, the inner groups first. Gives 0 when
 * OpenGL cannot draw in one of the textures. */
static int draw_pictures(rkui_opengl_renderer* renderer) {
    static const GLfloat transparent[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const gl_functions* gl = &renderer->gl;
    GLint host_framebuffer = 0;
    int drew_all = 1;
    uint32_t i;
    if (renderer->pictures.count == 0) {
        return 1;
    }
    if (renderer->saves_state) {
        gl->GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &host_framebuffer);
    }
    gl->BindFramebuffer(GL_DRAW_FRAMEBUFFER, renderer->framebuffer);
    for (i = 0; i < renderer->pictures.count && drew_all; ++i) {
        const rkui_draw_group* group = &renderer->frame.groups[i];
        rkui_backend_picture* picture = &renderer->pictures.items[i];
        rkui_backend_area area;
        area.left = (uint32_t)group->bounds.x;
        area.top = (uint32_t)group->bounds.y;
        area.right = area.left + rkui_backend_whole_size(group->bounds.width);
        area.bottom = area.top + rkui_backend_whole_size(group->bounds.height);
        drew_all = bind_picture(gl, picture);
        if (drew_all) {
            /* The clear stays in the scissor rectangle. */
            gl->Scissor(0, 0, (GLsizei)picture->width, (GLsizei)picture->height);
            gl->ClearBufferfv(GL_COLOR, 0, transparent);
            draw_commands(renderer, &area, 1, group->command + 1,
                          group->command + 1 + group->command_count);
        }
    }
    gl->BindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)host_framebuffer);
    return drew_all;
}

/* Adds a uniform block of `size` bytes at a place that the context accepts.
 * Gives the place, or SIZE_MAX when there is no memory. */
static size_t add_block(rkui_opengl_renderer* renderer, size_t* used, const void* block,
                        size_t size) {
    const size_t alignment = renderer->uniform_alignment;
    const size_t place = (*used + alignment - 1) / alignment * alignment;
    if (place + size > renderer->uniform_capacity) {
        const size_t capacity = (place + size) * 2;
        void* larger = realloc(renderer->uniforms, capacity);
        if (larger == NULL) {
            return SIZE_MAX;
        }
        renderer->uniforms = (unsigned char*)larger;
        renderer->uniform_capacity = capacity;
    }
    memcpy(renderer->uniforms + place, block, size);
    *used = place + size;
    return place;
}

/* Makes the uniform blocks of all commands and copies them to their buffer.
 * Gives 0 when there is no memory. */
static int upload_blocks(rkui_opengl_renderer* renderer) {
    const gl_functions* gl = &renderer->gl;
    const rkui_backend_frame* frame = &renderer->frame;
    rkui_backend_clip_uniform clip;
    size_t used = 0;
    size_t no_clip;
    uint32_t i;
    if (frame->command_count > renderer->block_capacity) {
        void* larger = realloc(renderer->blocks, frame->command_count * sizeof(command_blocks));
        if (larger == NULL) {
            return 0;
        }
        renderer->blocks = (command_blocks*)larger;
        renderer->block_capacity = frame->command_count;
    }
    /* Most commands have no clip: they share one block. */
    memset(&clip, 0, sizeof(clip));
    no_clip = add_block(renderer, &used, &clip, sizeof(clip));
    if (no_clip == SIZE_MAX) {
        return 0;
    }
    for (i = 0; i < frame->command_count; ++i) {
        const rkui_draw_command* command = &frame->commands[i];
        command_blocks* blocks = &renderer->blocks[i];
        blocks->material = 0;
        blocks->clip = no_clip;
        if (rkui_backend_uses_material_data(command->material)) {
            rkui_backend_material_uniform material;
            rkui_backend_fill_material(&frame->material_data[i], frame->stops, frame->stop_count,
                                       &material);
            if (rkui_backend_frame_group(frame, command) != NULL) {
                /* The texture can be larger than the group. */
                const rkui_backend_picture* picture =
                    &renderer->pictures.items[command->texture - 1];
                material.geometry[2] = (float)picture->width / renderer->frame_ratio;
                material.geometry[3] = (float)picture->height / renderer->frame_ratio;
            }
            blocks->material = add_block(renderer, &used, &material, sizeof(material));
        }
        if (frame->clips[i].kind != RKUI_CLIP_NONE) {
            rkui_backend_fill_clip(&frame->clips[i], &clip);
            blocks->clip = add_block(renderer, &used, &clip, sizeof(clip));
        }
        if (blocks->material == SIZE_MAX || blocks->clip == SIZE_MAX) {
            return 0;
        }
    }
    gl->BindBuffer(GL_UNIFORM_BUFFER, renderer->uniform_buffer);
    gl->BufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)used, renderer->uniforms, GL_STREAM_DRAW);
    return 1;
}

/* Copies the draw list and draws the pictures of its groups. */
static int upload_draw_list(rkui_opengl_renderer* renderer, const rkui_draw_list* draw_list) {
    const gl_functions* gl = &renderer->gl;
    if (!rkui_backend_frame_copy(&renderer->frame, draw_list)) {
        return 0;
    }
    renderer->frame_ratio = renderer->pixel_ratio;
    if (renderer->frame_ratio != 1.0f) {
        rkui_backend_frame_scale(&renderer->frame, renderer->frame_ratio);
    }
    if (!rkui_backend_pictures_match(&renderer->pictures, &renderer->frame)) {
        return 0;
    }
    delete_old_pictures(renderer);
    if (draw_list->command_count == 0) {
        return 1;
    }
    if (!upload_blocks(renderer)) {
        return 0;
    }
    /* New data for the whole buffer lets the driver give new memory, while
     * the GPU still reads the data of the last frame. */
    gl->BindVertexArray(renderer->vertex_array);
    gl->BindBuffer(GL_ARRAY_BUFFER, renderer->vertex_buffer);
    gl->BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(draw_list->vertex_count * sizeof(rkui_vertex)),
                   draw_list->vertices, GL_STREAM_DRAW);
    gl->BufferData(GL_ELEMENT_ARRAY_BUFFER,
                   (GLsizeiptr)((size_t)draw_list->index_count * draw_list->index_size),
                   draw_list->indices, GL_STREAM_DRAW);
    return draw_pictures(renderer);
}

rkui_result rkui_opengl_renderer_upload(rkui_opengl_renderer* renderer,
                                        const rkui_draw_list* draw_list) {
    gl_state state;
    int has_textures;
    int has_draw_list;
    if (renderer == NULL || draw_list == NULL ||
        (draw_list->index_size != 2 && draw_list->index_size != 4)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    delete_unused_textures(renderer);
    has_textures = renderer->updates.count > 0;
    has_draw_list = draw_list->changed != 0 || !renderer->uploaded ||
                    renderer->pixel_ratio != renderer->frame_ratio;
    if (!has_textures && !has_draw_list && !renderer->lost_update) {
        return RKUI_OK;
    }
    rkui_opengl_save_state(&renderer->gl, renderer->saves_state, &state);
    upload_textures(renderer);
    if (renderer->lost_update) {
        renderer->lost_update = 0;
        renderer->uploaded = 0;
        renderer->frame.command_count = 0;
        rkui_opengl_restore_state(&renderer->gl, &state);
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    if (has_draw_list) {
        /* After a failure, the next frame uploads again, also with `changed`
         * 0. */
        renderer->uploaded = upload_draw_list(renderer, draw_list);
        if (!renderer->uploaded) {
            renderer->frame.command_count = 0;
        }
    }
    rkui_opengl_restore_state(&renderer->gl, &state);
    return renderer->uploaded ? RKUI_OK : RKUI_ERROR_OUT_OF_MEMORY;
}

rkui_result rkui_opengl_renderer_draw(rkui_opengl_renderer* renderer, uint32_t width,
                                      uint32_t height) {
    gl_state state;
    rkui_backend_area area;
    if (renderer == NULL || width == 0 || height == 0) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (renderer->frame.command_count == 0) {
        return RKUI_OK;
    }
    area.left = 0;
    area.top = 0;
    area.right = width;
    area.bottom = height;
    rkui_opengl_save_state(&renderer->gl, renderer->saves_state, &state);
    draw_commands(renderer, &area, 0, 0, renderer->frame.command_count);
    rkui_opengl_restore_state(&renderer->gl, &state);
    return RKUI_OK;
}
