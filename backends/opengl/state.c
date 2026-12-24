/* The OpenGL state of the host. See state.h. */
#include "state.h"

#include <string.h>

static void add_switch(gl_state* state, GLenum name) {
    state->switches[state->switch_count] = name;
    ++state->switch_count;
}

/* Lists the states of the context that turn on and off and that can change the
 * pixels. The scissor test is the first one, and the only one that the draws
 * need. */
static void list_switches(const gl_functions* gl, gl_state* state) {
    state->switch_count = 0;
    add_switch(state, GL_SCISSOR_TEST);
    add_switch(state, GL_CULL_FACE);
    add_switch(state, GL_DEPTH_TEST);
    add_switch(state, GL_STENCIL_TEST);
    add_switch(state, GL_DITHER);
    add_switch(state, GL_SAMPLE_ALPHA_TO_COVERAGE);
    add_switch(state, GL_SAMPLE_COVERAGE);
    add_switch(state, GL_RASTERIZER_DISCARD);
    if (gl->has_fixed_restart_index) {
        add_switch(state, GL_PRIMITIVE_RESTART_FIXED_INDEX);
    }
    if (!gl->is_es || gl->version >= 31) {
        add_switch(state, GL_SAMPLE_MASK);
    }
    if (gl->has_sample_shading) {
        add_switch(state, GL_SAMPLE_SHADING);
    }
    if (gl->has_depth_bounds) {
        add_switch(state, GL_DEPTH_BOUNDS_TEST);
    }
    if (!gl->is_es) {
        GLenum plane;
        add_switch(state, GL_POLYGON_SMOOTH);
        add_switch(state, GL_COLOR_LOGIC_OP);
        add_switch(state, GL_SAMPLE_ALPHA_TO_ONE);
        add_switch(state, GL_FRAMEBUFFER_SRGB);
        add_switch(state, GL_PRIMITIVE_RESTART);
        /* The vertex shader gives no clip distances: each context has at
         * least 8 of them. */
        for (plane = 0; plane < 8; ++plane) {
            add_switch(state, GL_CLIP_DISTANCE0 + plane);
        }
    }
}

static void save_blending(const gl_functions* gl, gl_state* state) {
    GLint buffers = 1;
    int i;
    gl->GetIntegerv(GL_MAX_DRAW_BUFFERS, &buffers);
    if (buffers > MAX_DRAW_BUFFERS) {
        buffers = MAX_DRAW_BUFFERS;
    }
    state->blend_count = gl->has_buffer_blend ? (int)buffers : 1;
    state->mask_count = gl->has_buffer_masks ? (int)buffers : 1;
    if (gl->has_buffer_blend) {
        for (i = 0; i < state->blend_count; ++i) {
            blend_state* blend = &state->blends[i];
            const GLuint buffer = (GLuint)i;
            gl->GetIntegeri_v(GL_BLEND_SRC_RGB, buffer, &blend->src_rgb);
            gl->GetIntegeri_v(GL_BLEND_DST_RGB, buffer, &blend->dst_rgb);
            gl->GetIntegeri_v(GL_BLEND_SRC_ALPHA, buffer, &blend->src_alpha);
            gl->GetIntegeri_v(GL_BLEND_DST_ALPHA, buffer, &blend->dst_alpha);
            gl->GetIntegeri_v(GL_BLEND_EQUATION_RGB, buffer, &blend->equation_rgb);
            gl->GetIntegeri_v(GL_BLEND_EQUATION_ALPHA, buffer, &blend->equation_alpha);
        }
    } else {
        blend_state* blend = &state->blends[0];
        gl->GetIntegerv(GL_BLEND_SRC_RGB, &blend->src_rgb);
        gl->GetIntegerv(GL_BLEND_DST_RGB, &blend->dst_rgb);
        gl->GetIntegerv(GL_BLEND_SRC_ALPHA, &blend->src_alpha);
        gl->GetIntegerv(GL_BLEND_DST_ALPHA, &blend->dst_alpha);
        gl->GetIntegerv(GL_BLEND_EQUATION_RGB, &blend->equation_rgb);
        gl->GetIntegerv(GL_BLEND_EQUATION_ALPHA, &blend->equation_alpha);
    }
    if (gl->has_buffer_masks) {
        for (i = 0; i < state->mask_count; ++i) {
            state->blending[i] = gl->IsEnabledi(GL_BLEND, (GLuint)i);
            gl->GetIntegeri_v(GL_COLOR_WRITEMASK, (GLuint)i, state->color_masks[i]);
        }
    } else {
        state->blending[0] = gl->IsEnabled(GL_BLEND);
        gl->GetIntegerv(GL_COLOR_WRITEMASK, state->color_masks[0]);
    }
}

static void restore_blending(const gl_functions* gl, const gl_state* state) {
    int i;
    if (state->is_saved && gl->has_buffer_blend) {
        for (i = 0; i < state->blend_count; ++i) {
            const blend_state* blend = &state->blends[i];
            const GLuint buffer = (GLuint)i;
            gl->BlendFuncSeparatei(buffer, (GLenum)blend->src_rgb, (GLenum)blend->dst_rgb,
                                   (GLenum)blend->src_alpha, (GLenum)blend->dst_alpha);
            gl->BlendEquationSeparatei(buffer, (GLenum)blend->equation_rgb,
                                       (GLenum)blend->equation_alpha);
        }
    } else {
        const blend_state* blend = &state->blends[0];
        gl->BlendFuncSeparate((GLenum)blend->src_rgb, (GLenum)blend->dst_rgb,
                              (GLenum)blend->src_alpha, (GLenum)blend->dst_alpha);
        gl->BlendEquationSeparate((GLenum)blend->equation_rgb, (GLenum)blend->equation_alpha);
    }
    for (i = 0; i < state->mask_count; ++i) {
        GLboolean mask[4];
        int channel;
        for (channel = 0; channel < 4; ++channel) {
            mask[channel] = state->color_masks[i][channel] != 0 ? GL_TRUE : GL_FALSE;
        }
        if (state->is_saved && gl->has_buffer_masks) {
            if (state->blending[i]) {
                gl->Enablei(GL_BLEND, (GLuint)i);
            } else {
                gl->Disablei(GL_BLEND, (GLuint)i);
            }
            gl->ColorMaski((GLuint)i, mask[0], mask[1], mask[2], mask[3]);
        } else {
            if (state->blending[i]) {
                gl->Enable(GL_BLEND);
            } else {
                gl->Disable(GL_BLEND);
            }
            gl->ColorMask(mask[0], mask[1], mask[2], mask[3]);
        }
    }
}

/* Asks OpenGL for the state of the host. */
static void read_state(const gl_functions* gl, gl_state* state) {
    int i;
    GLuint binding;
    state->is_saved = 1;
    for (i = 0; i < state->switch_count; ++i) {
        state->switched_on[i] = gl->IsEnabled(state->switches[i]);
    }
    save_blending(gl, state);
    if (!gl->is_es) {
        gl->GetIntegerv(GL_POLYGON_MODE, state->polygon_mode);
    }
    if (gl->has_clip_control) {
        gl->GetIntegerv(GL_CLIP_ORIGIN, &state->clip_origin);
        gl->GetIntegerv(GL_CLIP_DEPTH_MODE, &state->clip_depth);
    }
    gl->GetIntegerv(GL_VIEWPORT, state->viewport);
    gl->GetIntegerv(GL_SCISSOR_BOX, state->scissor);
    gl->GetIntegerv(GL_CURRENT_PROGRAM, &state->program);
    gl->GetIntegerv(GL_VERTEX_ARRAY_BINDING, &state->vertex_array);
    gl->GetIntegerv(GL_ARRAY_BUFFER_BINDING, &state->array_buffer);
    gl->GetIntegerv(GL_ACTIVE_TEXTURE, &state->active_texture);
    gl->ActiveTexture(GL_TEXTURE0);
    gl->GetIntegerv(GL_TEXTURE_BINDING_2D, &state->texture);
    gl->GetIntegerv(GL_SAMPLER_BINDING, &state->sampler);
    gl->GetIntegerv(GL_UNIFORM_BUFFER_BINDING, &state->uniform_buffer);
    for (binding = 0; binding < UNIFORM_BINDINGS; ++binding) {
        gl->GetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, binding, &state->uniform_buffers[binding]);
        gl->GetInteger64i_v(GL_UNIFORM_BUFFER_START, binding, &state->uniform_starts[binding]);
        gl->GetInteger64i_v(GL_UNIFORM_BUFFER_SIZE, binding, &state->uniform_sizes[binding]);
    }
    gl->GetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &state->unpack_buffer);
    gl->GetIntegerv(GL_UNPACK_ALIGNMENT, &state->unpack_alignment);
    gl->GetIntegerv(GL_UNPACK_ROW_LENGTH, &state->unpack_row_length);
    gl->GetIntegerv(GL_UNPACK_SKIP_ROWS, &state->unpack_skip_rows);
    gl->GetIntegerv(GL_UNPACK_SKIP_PIXELS, &state->unpack_skip_pixels);
    if (gl->is_webgl) {
        gl->GetIntegerv(GL_UNPACK_FLIP_Y_WEBGL, &state->unpack_flip_y);
        gl->GetIntegerv(GL_UNPACK_PREMULTIPLY_ALPHA_WEBGL, &state->unpack_premultiply_alpha);
    }
}

/* Gives the state of a new context. The names of its objects are 0. */
static void take_new_state(const gl_functions* gl, gl_state* state) {
    static const blend_state no_blending = {GL_ONE,  GL_ZERO,     GL_ONE,
                                            GL_ZERO, GL_FUNC_ADD, GL_FUNC_ADD};
    int i;
    for (i = 0; i < state->switch_count; ++i) {
        state->switched_on[i] = state->switches[i] == GL_DITHER ? GL_TRUE : GL_FALSE;
    }
    /* The functions with no number set all draw buffers. */
    state->blend_count = 1;
    state->blends[0] = no_blending;
    state->mask_count = 1;
    for (i = 0; i < 4; ++i) {
        state->color_masks[0][i] = GL_TRUE;
    }
    if (!gl->is_es) {
        state->polygon_mode[0] = GL_FILL;
    }
    if (gl->has_clip_control) {
        state->clip_origin = GL_LOWER_LEFT;
        state->clip_depth = GL_NEGATIVE_ONE_TO_ONE;
    }
    state->active_texture = GL_TEXTURE0;
    state->unpack_alignment = 4;
}

void rkui_opengl_save_state(const gl_functions* gl, int save, gl_state* state) {
    int i;
    memset(state, 0, sizeof(*state));
    list_switches(gl, state);
    if (save) {
        read_state(gl, state);
    } else {
        take_new_state(gl, state);
    }
    gl->ActiveTexture(GL_TEXTURE0);
    gl->Enable(GL_SCISSOR_TEST);
    for (i = 1; i < state->switch_count; ++i) {
        gl->Disable(state->switches[i]);
    }
    gl->Enable(GL_BLEND);
    /* The vertex colors have alpha that is not premultiplied. */
    gl->BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gl->BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    gl->ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (!gl->is_es) {
        gl->PolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    }
    if (gl->has_clip_control) {
        gl->ClipControl(GL_LOWER_LEFT, (GLenum)state->clip_depth);
    }
    gl->BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    gl->PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl->PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    gl->PixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    gl->PixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    if (gl->is_webgl) {
        gl->PixelStorei(GL_UNPACK_FLIP_Y_WEBGL, 0);
        gl->PixelStorei(GL_UNPACK_PREMULTIPLY_ALPHA_WEBGL, 0);
    }
}

void rkui_opengl_restore_state(const gl_functions* gl, const gl_state* state) {
    int i;
    GLuint binding;
    for (i = 0; i < state->switch_count; ++i) {
        if (state->switched_on[i]) {
            gl->Enable(state->switches[i]);
        } else {
            gl->Disable(state->switches[i]);
        }
    }
    restore_blending(gl, state);
    if (!gl->is_es) {
        gl->PolygonMode(GL_FRONT_AND_BACK, (GLenum)state->polygon_mode[0]);
    }
    if (gl->has_clip_control) {
        gl->ClipControl((GLenum)state->clip_origin, (GLenum)state->clip_depth);
    }
    if (state->is_saved) {
        gl->Viewport(state->viewport[0], state->viewport[1], state->viewport[2],
                     state->viewport[3]);
        gl->Scissor(state->scissor[0], state->scissor[1], state->scissor[2], state->scissor[3]);
    }
    /* A program that the host deleted while it was current is gone now. */
    gl->UseProgram(
        state->program != 0 && gl->IsProgram((GLuint)state->program) ? (GLuint)state->program : 0);
    gl->BindVertexArray((GLuint)state->vertex_array);
    gl->BindBuffer(GL_ARRAY_BUFFER, (GLuint)state->array_buffer);
    gl->BindTexture(GL_TEXTURE_2D, (GLuint)state->texture);
    gl->BindSampler(0, (GLuint)state->sampler);
    gl->ActiveTexture((GLenum)state->active_texture);
    for (binding = 0; binding < UNIFORM_BINDINGS; ++binding) {
        const GLuint buffer = (GLuint)state->uniform_buffers[binding];
        /* A size of 0 is a binding of the whole buffer. */
        if (buffer != 0 && state->uniform_sizes[binding] > 0) {
            gl->BindBufferRange(GL_UNIFORM_BUFFER, binding, buffer,
                                (GLintptr)state->uniform_starts[binding],
                                (GLsizeiptr)state->uniform_sizes[binding]);
        } else {
            gl->BindBufferBase(GL_UNIFORM_BUFFER, binding, buffer);
        }
    }
    /* After the numbered bindings, which also change this one. */
    gl->BindBuffer(GL_UNIFORM_BUFFER, (GLuint)state->uniform_buffer);
    gl->BindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)state->unpack_buffer);
    gl->PixelStorei(GL_UNPACK_ALIGNMENT, state->unpack_alignment);
    gl->PixelStorei(GL_UNPACK_ROW_LENGTH, state->unpack_row_length);
    gl->PixelStorei(GL_UNPACK_SKIP_ROWS, state->unpack_skip_rows);
    gl->PixelStorei(GL_UNPACK_SKIP_PIXELS, state->unpack_skip_pixels);
    if (gl->is_webgl) {
        gl->PixelStorei(GL_UNPACK_FLIP_Y_WEBGL, state->unpack_flip_y);
        gl->PixelStorei(GL_UNPACK_PREMULTIPLY_ALPHA_WEBGL, state->unpack_premultiply_alpha);
    }
}
