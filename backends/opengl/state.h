/*
 * The OpenGL state of the host: the backend saves it before its calls, sets
 * what its draws need, and puts it back. When the host does not need its state
 * back, the backend asks OpenGL for nothing, and leaves the state of a new
 * context. It is internal to the backend.
 */
#ifndef RAKIT_UI_OPENGL_STATE_H
#define RAKIT_UI_OPENGL_STATE_H

#include "gl.h"

/* The most states that turn on and off, and the most draw buffers that the
 * backend saves. OpenGL lets a driver have more draw buffers, but no driver
 * that we know has more than 8. */
#define MAX_SWITCHES 32
#define MAX_DRAW_BUFFERS 8
/* The uniform buffer bindings of the backend: the material and the clip. */
#define UNIFORM_BINDINGS 2

typedef struct blend_state {
    GLint src_rgb;
    GLint dst_rgb;
    GLint src_alpha;
    GLint dst_alpha;
    GLint equation_rgb;
    GLint equation_alpha;
} blend_state;

typedef struct gl_state {
    /* False when the values are those of a new context, and not the ones of the
     * host. The viewport and the scissor rectangle then have no value: those of
     * a new context depend on its window. */
    int is_saved;
    /* The states that turn on and off, but blending. */
    GLenum switches[MAX_SWITCHES];
    GLboolean switched_on[MAX_SWITCHES];
    int switch_count;
    /* The states of the draw buffers. When a context has one state for all,
     * the count is 1. */
    int blend_count;
    blend_state blends[MAX_DRAW_BUFFERS];
    int mask_count;
    GLboolean blending[MAX_DRAW_BUFFERS];
    GLint color_masks[MAX_DRAW_BUFFERS][4];
    GLint polygon_mode[2];
    GLint clip_origin;
    GLint clip_depth;
    GLint viewport[4];
    GLint scissor[4];
    GLint program;
    GLint vertex_array;
    GLint array_buffer;
    GLint active_texture;
    /* Of texture unit 0. */
    GLint texture;
    GLint sampler;
    GLint uniform_buffer;
    GLint uniform_buffers[UNIFORM_BINDINGS];
    GLint64 uniform_starts[UNIFORM_BINDINGS];
    GLint64 uniform_sizes[UNIFORM_BINDINGS];
    GLint unpack_buffer;
    GLint unpack_alignment;
    GLint unpack_row_length;
    GLint unpack_skip_rows;
    GLint unpack_skip_pixels;
    /* Only in WebGL: these two change the pixels of a copy. */
    GLint unpack_flip_y;
    GLint unpack_premultiply_alpha;
} gl_state;

/* Saves the state, or with `save` false takes the state of a new context with
 * no question to OpenGL. Then sets the state of all draws and all copies of
 * the backend: blending on, all other tests off but the scissor test, texture
 * unit 0 active, and pixels with no space between the rows. It does not save
 * the framebuffer: only the pictures of the opacity groups change it. */
void rkui_opengl_save_state(const gl_functions* gl, int save, gl_state* state);

/* Puts the state back that rkui_opengl_save_state gave. */
void rkui_opengl_restore_state(const gl_functions* gl, const gl_state* state);

#endif /* RAKIT_UI_OPENGL_STATE_H */
