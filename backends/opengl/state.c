/* The OpenGL state of the host. See state.h. */
#include "state.h"

/* Saves a state that turns on and off, and sets it. */
static void set_switch(const gl_functions* gl, gl_state* state, GLenum name, int on) {
    state->switches[state->switch_count] = name;
    state->switched_on[state->switch_count] = gl->IsEnabled(name);
    ++state->switch_count;
    if (on) {
        gl->Enable(name);
    } else {
        gl->Disable(name);
    }
}

static void set_switches(const gl_functions* gl, gl_state* state) {
    state->switch_count = 0;
    set_switch(gl, state, GL_SCISSOR_TEST, 1);
    set_switch(gl, state, GL_CULL_FACE, 0);
    set_switch(gl, state, GL_DEPTH_TEST, 0);
    set_switch(gl, state, GL_STENCIL_TEST, 0);
    set_switch(gl, state, GL_DITHER, 0);
    set_switch(gl, state, GL_SAMPLE_ALPHA_TO_COVERAGE, 0);
    set_switch(gl, state, GL_SAMPLE_COVERAGE, 0);
    set_switch(gl, state, GL_RASTERIZER_DISCARD, 0);
    if (gl->has_fixed_restart_index) {
        set_switch(gl, state, GL_PRIMITIVE_RESTART_FIXED_INDEX, 0);
    }
    if (!gl->is_es || gl->version >= 31) {
        set_switch(gl, state, GL_SAMPLE_MASK, 0);
    }
    if (gl->has_sample_shading) {
        set_switch(gl, state, GL_SAMPLE_SHADING, 0);
    }
    if (gl->has_depth_bounds) {
        set_switch(gl, state, GL_DEPTH_BOUNDS_TEST, 0);
    }
    if (!gl->is_es) {
        GLenum plane;
        set_switch(gl, state, GL_POLYGON_SMOOTH, 0);
        set_switch(gl, state, GL_COLOR_LOGIC_OP, 0);
        set_switch(gl, state, GL_SAMPLE_ALPHA_TO_ONE, 0);
        set_switch(gl, state, GL_FRAMEBUFFER_SRGB, 0);
        set_switch(gl, state, GL_PRIMITIVE_RESTART, 0);
        /* The vertex shader gives no clip distances: each context has at
         * least 8 of them. */
        for (plane = 0; plane < 8; ++plane) {
            set_switch(gl, state, GL_CLIP_DISTANCE0 + plane, 0);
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
    if (gl->has_buffer_blend) {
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
        if (gl->has_buffer_masks) {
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

void rkui_opengl_save_state(const gl_functions* gl, gl_state* state) {
    GLuint i;
    save_blending(gl, state);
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
    for (i = 0; i < UNIFORM_BINDINGS; ++i) {
        gl->GetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, i, &state->uniform_buffers[i]);
        gl->GetInteger64i_v(GL_UNIFORM_BUFFER_START, i, &state->uniform_starts[i]);
        gl->GetInteger64i_v(GL_UNIFORM_BUFFER_SIZE, i, &state->uniform_sizes[i]);
    }
    gl->GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &state->draw_framebuffer);
    gl->GetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &state->unpack_buffer);
    gl->GetIntegerv(GL_UNPACK_ALIGNMENT, &state->unpack_alignment);
    gl->GetIntegerv(GL_UNPACK_ROW_LENGTH, &state->unpack_row_length);
    gl->GetIntegerv(GL_UNPACK_SKIP_ROWS, &state->unpack_skip_rows);
    gl->GetIntegerv(GL_UNPACK_SKIP_PIXELS, &state->unpack_skip_pixels);

    set_switches(gl, state);
    gl->Enable(GL_BLEND);
    /* The vertex colors have alpha that is not premultiplied. */
    gl->BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gl->BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    gl->ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (!gl->is_es) {
        gl->GetIntegerv(GL_POLYGON_MODE, state->polygon_mode);
        gl->PolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    }
    if (gl->has_clip_control) {
        gl->GetIntegerv(GL_CLIP_ORIGIN, &state->clip_origin);
        gl->GetIntegerv(GL_CLIP_DEPTH_MODE, &state->clip_depth);
        gl->ClipControl(GL_LOWER_LEFT, (GLenum)state->clip_depth);
    }
    gl->BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    gl->PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl->PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    gl->PixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    gl->PixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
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
    gl->Viewport(state->viewport[0], state->viewport[1], state->viewport[2], state->viewport[3]);
    gl->Scissor(state->scissor[0], state->scissor[1], state->scissor[2], state->scissor[3]);
    /* A program that the host deleted while it was current is gone now. */
    gl->UseProgram(gl->IsProgram((GLuint)state->program) ? (GLuint)state->program : 0);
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
    gl->BindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)state->draw_framebuffer);
    gl->BindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)state->unpack_buffer);
    gl->PixelStorei(GL_UNPACK_ALIGNMENT, state->unpack_alignment);
    gl->PixelStorei(GL_UNPACK_ROW_LENGTH, state->unpack_row_length);
    gl->PixelStorei(GL_UNPACK_SKIP_ROWS, state->unpack_skip_rows);
    gl->PixelStorei(GL_UNPACK_SKIP_PIXELS, state->unpack_skip_pixels);
}
