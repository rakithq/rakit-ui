/*
 * The part of OpenGL that the backend uses: types, constants and a table of
 * functions. It is internal to the backend. OpenGL 3.3 core and OpenGL ES 3.0
 * both have all of it, but for the functions that say something else.
 */
#ifndef RAKIT_UI_OPENGL_GL_H
#define RAKIT_UI_OPENGL_GL_H

#include "rakit_ui_opengl.h"

#include <stddef.h>
#include <stdint.h>

/* The calling convention of the OpenGL functions. */
#if defined(_WIN32) && !defined(__CYGWIN__)
#define GL_CALL __stdcall
#else
#define GL_CALL
#endif

typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLboolean;
typedef unsigned char GLubyte;
typedef char GLchar;
typedef float GLfloat;
typedef unsigned int GLbitfield;
typedef ptrdiff_t GLintptr;
typedef ptrdiff_t GLsizeiptr;
typedef int64_t GLint64;

#define GL_FALSE 0
#define GL_TRUE 1
#define GL_TRIANGLES 0x0004
#define GL_ZERO 0
#define GL_ONE 1
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_FUNC_ADD 0x8006
#define GL_FRONT_AND_BACK 0x0408
#define GL_FILL 0x1B02
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_SHORT 0x1403
#define GL_UNSIGNED_INT 0x1405
#define GL_FLOAT 0x1406
#define GL_COLOR 0x1800
#define GL_RED 0x1903
#define GL_RGBA 0x1908
#define GL_R8 0x8229
#define GL_RGBA8 0x8058
#define GL_VERSION 0x1F02
#define GL_EXTENSIONS 0x1F03
#define GL_NUM_EXTENSIONS 0x821D
#define GL_LOWER_LEFT 0x8CA1
#define GL_NEGATIVE_ONE_TO_ONE 0x935E
#define GL_LINEAR 0x2601
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_PIXEL_UNPACK_BUFFER 0x88EC
#define GL_UNIFORM_BUFFER 0x8A11
#define GL_STREAM_DRAW 0x88E0
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INVALID_INDEX 0xFFFFFFFFu
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5

/* States that a program turns on and off. */
#define GL_CULL_FACE 0x0B44
#define GL_DEPTH_TEST 0x0B71
#define GL_STENCIL_TEST 0x0B90
#define GL_DITHER 0x0BD0
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_TEST 0x0C11
#define GL_SAMPLE_ALPHA_TO_COVERAGE 0x809E
#define GL_SAMPLE_COVERAGE 0x80A0
#define GL_RASTERIZER_DISCARD 0x8C89
#define GL_PRIMITIVE_RESTART_FIXED_INDEX 0x8D69
#define GL_SAMPLE_MASK 0x8E51
#define GL_SAMPLE_SHADING 0x8C36
/* Only desktop OpenGL has these. */
#define GL_POLYGON_SMOOTH 0x0B41
#define GL_COLOR_LOGIC_OP 0x0BF2
#define GL_CLIP_DISTANCE0 0x3000
#define GL_SAMPLE_ALPHA_TO_ONE 0x809F
#define GL_FRAMEBUFFER_SRGB 0x8DB9
#define GL_PRIMITIVE_RESTART 0x8F9D
#define GL_DEPTH_BOUNDS_TEST 0x8890

/* Values that a program asks for. */
#define GL_POLYGON_MODE 0x0B40
#define GL_VIEWPORT 0x0BA2
#define GL_MAX_TEXTURE_SIZE 0x0D33
#define GL_SCISSOR_BOX 0x0C10
#define GL_COLOR_WRITEMASK 0x0C23
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#define GL_UNPACK_SKIP_ROWS 0x0CF3
#define GL_UNPACK_SKIP_PIXELS 0x0CF4
#define GL_UNPACK_ALIGNMENT 0x0CF5
/* Only WebGL has these two. */
#define GL_UNPACK_FLIP_Y_WEBGL 0x9240
#define GL_UNPACK_PREMULTIPLY_ALPHA_WEBGL 0x9241
#define GL_BLEND_EQUATION_RGB 0x8009
#define GL_TEXTURE_BINDING_2D 0x8069
#define GL_BLEND_DST_RGB 0x80C8
#define GL_BLEND_SRC_RGB 0x80C9
#define GL_BLEND_DST_ALPHA 0x80CA
#define GL_BLEND_SRC_ALPHA 0x80CB
#define GL_ACTIVE_TEXTURE 0x84E0
#define GL_VERTEX_ARRAY_BINDING 0x85B5
#define GL_MAX_DRAW_BUFFERS 0x8824
#define GL_BLEND_EQUATION_ALPHA 0x883D
#define GL_ARRAY_BUFFER_BINDING 0x8894
#define GL_PIXEL_UNPACK_BUFFER_BINDING 0x88EF
#define GL_SAMPLER_BINDING 0x8919
#define GL_UNIFORM_BUFFER_BINDING 0x8A28
#define GL_UNIFORM_BUFFER_START 0x8A29
#define GL_UNIFORM_BUFFER_SIZE 0x8A2A
#define GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT 0x8A34
#define GL_CURRENT_PROGRAM 0x8B8D
#define GL_CLIP_ORIGIN 0x935C
#define GL_CLIP_DEPTH_MODE 0x935D
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6

/* The functions that each context has: FUNCTION(result, name, arguments). */
#define RKUI_GL_FUNCTIONS(FUNCTION)                                                                \
    FUNCTION(void, ActiveTexture, (GLenum texture))                                                \
    FUNCTION(void, AttachShader, (GLuint program, GLuint shader))                                  \
    FUNCTION(void, BindBuffer, (GLenum target, GLuint buffer))                                     \
    FUNCTION(void, BindBufferBase, (GLenum target, GLuint index, GLuint buffer))                   \
    FUNCTION(void, BindBufferRange,                                                                \
             (GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size))       \
    FUNCTION(void, BindFramebuffer, (GLenum target, GLuint framebuffer))                           \
    FUNCTION(void, BindSampler, (GLuint unit, GLuint sampler))                                     \
    FUNCTION(void, BindTexture, (GLenum target, GLuint texture))                                   \
    FUNCTION(void, BindVertexArray, (GLuint array))                                                \
    FUNCTION(void, BlendEquationSeparate, (GLenum rgb, GLenum alpha))                              \
    FUNCTION(void, BlendFuncSeparate,                                                              \
             (GLenum src_rgb, GLenum dst_rgb, GLenum src_alpha, GLenum dst_alpha))                 \
    FUNCTION(void, BufferData, (GLenum target, GLsizeiptr size, const void* data, GLenum usage))   \
    FUNCTION(GLenum, CheckFramebufferStatus, (GLenum target))                                      \
    FUNCTION(void, ClearBufferfv, (GLenum buffer, GLint index, const GLfloat* value))              \
    FUNCTION(void, ColorMask, (GLboolean r, GLboolean g, GLboolean b, GLboolean a))                \
    FUNCTION(void, CompileShader, (GLuint shader))                                                 \
    FUNCTION(GLuint, CreateProgram, (void))                                                        \
    FUNCTION(GLuint, CreateShader, (GLenum type))                                                  \
    FUNCTION(void, DeleteBuffers, (GLsizei count, const GLuint* buffers))                          \
    FUNCTION(void, DeleteFramebuffers, (GLsizei count, const GLuint* framebuffers))                \
    FUNCTION(void, DeleteProgram, (GLuint program))                                                \
    FUNCTION(void, DeleteSamplers, (GLsizei count, const GLuint* samplers))                        \
    FUNCTION(void, DeleteShader, (GLuint shader))                                                  \
    FUNCTION(void, DeleteTextures, (GLsizei count, const GLuint* textures))                        \
    FUNCTION(void, DeleteVertexArrays, (GLsizei count, const GLuint* arrays))                      \
    FUNCTION(void, Disable, (GLenum state))                                                        \
    FUNCTION(void, DrawElements, (GLenum mode, GLsizei count, GLenum type, const void* offset))    \
    FUNCTION(void, Enable, (GLenum state))                                                         \
    FUNCTION(void, EnableVertexAttribArray, (GLuint index))                                        \
    FUNCTION(void, FramebufferTexture2D,                                                           \
             (GLenum target, GLenum attachment, GLenum kind, GLuint texture, GLint level))         \
    FUNCTION(void, GenBuffers, (GLsizei count, GLuint * buffers))                                  \
    FUNCTION(void, GenFramebuffers, (GLsizei count, GLuint * framebuffers))                        \
    FUNCTION(void, GenSamplers, (GLsizei count, GLuint * samplers))                                \
    FUNCTION(void, GenTextures, (GLsizei count, GLuint * textures))                                \
    FUNCTION(void, GenVertexArrays, (GLsizei count, GLuint * arrays))                              \
    FUNCTION(void, GetInteger64i_v, (GLenum name, GLuint index, GLint64 * values))                 \
    FUNCTION(void, GetIntegeri_v, (GLenum name, GLuint index, GLint * values))                     \
    FUNCTION(void, GetIntegerv, (GLenum name, GLint * values))                                     \
    FUNCTION(void, GetProgramiv, (GLuint program, GLenum name, GLint * values))                    \
    FUNCTION(void, GetShaderiv, (GLuint shader, GLenum name, GLint * values))                      \
    FUNCTION(const GLubyte*, GetStringi, (GLenum name, GLuint index))                              \
    FUNCTION(GLuint, GetUniformBlockIndex, (GLuint program, const GLchar* name))                   \
    FUNCTION(GLint, GetUniformLocation, (GLuint program, const GLchar* name))                      \
    FUNCTION(GLboolean, IsEnabled, (GLenum state))                                                 \
    FUNCTION(GLboolean, IsProgram, (GLuint program))                                               \
    FUNCTION(void, LinkProgram, (GLuint program))                                                  \
    FUNCTION(void, PixelStorei, (GLenum name, GLint value))                                        \
    FUNCTION(void, SamplerParameteri, (GLuint sampler, GLenum name, GLint value))                  \
    FUNCTION(void, Scissor, (GLint x, GLint y, GLsizei width, GLsizei height))                     \
    FUNCTION(void, ShaderSource,                                                                   \
             (GLuint shader, GLsizei count, const GLchar* const* strings, const GLint* lengths))   \
    FUNCTION(void, TexImage2D,                                                                     \
             (GLenum target, GLint level, GLint internal_format, GLsizei width, GLsizei height,    \
              GLint border, GLenum format, GLenum type, const void* pixels))                       \
    FUNCTION(void, TexSubImage2D,                                                                  \
             (GLenum target, GLint level, GLint x, GLint y, GLsizei width, GLsizei height,         \
              GLenum format, GLenum type, const void* pixels))                                     \
    FUNCTION(void, Uniform3f, (GLint location, GLfloat x, GLfloat y, GLfloat z))                   \
    FUNCTION(void, UniformBlockBinding, (GLuint program, GLuint block, GLuint binding))            \
    FUNCTION(void, UseProgram, (GLuint program))                                                   \
    FUNCTION(void, VertexAttribPointer,                                                            \
             (GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride,         \
              const void* offset))                                                                 \
    FUNCTION(void, Viewport, (GLint x, GLint y, GLsizei width, GLsizei height))

/* The functions of desktop OpenGL only. */
#define RKUI_GL_DESKTOP_FUNCTIONS(FUNCTION) FUNCTION(void, PolygonMode, (GLenum face, GLenum mode))

/* The functions for one draw buffer: OpenGL 4.0, OpenGL ES 3.2 or an
 * extension. */
#define RKUI_GL_DRAW_BUFFER_FUNCTIONS(FUNCTION)                                                    \
    FUNCTION(void, BlendEquationSeparatei, (GLuint buffer, GLenum rgb, GLenum alpha))              \
    FUNCTION(void, BlendFuncSeparatei,                                                             \
             (GLuint buffer, GLenum src_rgb, GLenum dst_rgb, GLenum src_alpha, GLenum dst_alpha))

/* The functions for the masks of one draw buffer: OpenGL 3.0, OpenGL ES 3.2
 * or an extension. */
#define RKUI_GL_DRAW_BUFFER_MASK_FUNCTIONS(FUNCTION)                                               \
    FUNCTION(void, ColorMaski,                                                                     \
             (GLuint buffer, GLboolean r, GLboolean g, GLboolean b, GLboolean a))                  \
    FUNCTION(void, Disablei, (GLenum state, GLuint buffer))                                        \
    FUNCTION(void, Enablei, (GLenum state, GLuint buffer))                                         \
    FUNCTION(GLboolean, IsEnabledi, (GLenum state, GLuint buffer))

/* OpenGL 4.5 or an extension. */
#define RKUI_GL_CLIP_CONTROL_FUNCTIONS(FUNCTION)                                                   \
    FUNCTION(void, ClipControl, (GLenum origin, GLenum depth))

#define RKUI_GL_FIELD(result, name, arguments) result(GL_CALL* name) arguments;

/* The OpenGL functions of the current context, with no "gl" in their names. */
typedef struct gl_functions {
    RKUI_GL_FUNCTIONS(RKUI_GL_FIELD)
    RKUI_GL_DESKTOP_FUNCTIONS(RKUI_GL_FIELD)
    RKUI_GL_DRAW_BUFFER_FUNCTIONS(RKUI_GL_FIELD)
    RKUI_GL_DRAW_BUFFER_MASK_FUNCTIONS(RKUI_GL_FIELD)
    RKUI_GL_CLIP_CONTROL_FUNCTIONS(RKUI_GL_FIELD)
    /* The version of the context, as 33 for 3.3. */
    int version;
    /* True for OpenGL ES, and so for WebGL. */
    int is_es;
    int is_webgl;
    /* True when each draw buffer can have a blend function of its own, and
     * when it can have a color mask and blending on or off of its own. */
    int has_buffer_blend;
    int has_buffer_masks;
    /* True when the host can turn the y axis around, and when it has each
     * of these switches. */
    int has_clip_control;
    int has_sample_shading;
    int has_fixed_restart_index;
    int has_depth_bounds;
} gl_functions;

/* Finds the version and the functions of the current context. Gives the
 * result of rkui_opengl_renderer_create. */
rkui_result rkui_opengl_load(rkui_opengl_get_function get_function, gl_functions* gl);

#endif /* RAKIT_UI_OPENGL_GL_H */
