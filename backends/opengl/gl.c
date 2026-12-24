/* The OpenGL functions of the backend. See gl.h. */
#include "gl.h"

#include <string.h>

typedef const GLubyte*(GL_CALL* get_string_function)(GLenum name);

/* Reads the version from the text of GL_VERSION, which starts with "3.3" or
 * with "OpenGL ES 3.0". Gives 0 for another text. */
static int read_version(const char* text, int* is_es) {
    static const char es_prefix[] = "OpenGL ES";
    *is_es = strncmp(text, es_prefix, sizeof(es_prefix) - 1) == 0;
    if (*is_es) {
        /* OpenGL ES 1 has "OpenGL ES-CM 1.1". */
        text += sizeof(es_prefix) - 1;
        while (*text != '\0' && *text != ' ') {
            ++text;
        }
        while (*text == ' ') {
            ++text;
        }
    }
    if (text[0] < '1' || text[0] > '9' || text[1] != '.' || text[2] < '0' || text[2] > '9') {
        return 0;
    }
    return ((text[0] - '0') * 10) + (text[2] - '0');
}

static int has_extension(const gl_functions* gl, const char* name) {
    GLint count = 0;
    GLint i;
    gl->GetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (i = 0; i < count; ++i) {
        const GLubyte* text = gl->GetStringi(GL_EXTENSIONS, (GLuint)i);
        if (text != NULL && strcmp((const char*)text, name) == 0) {
            return 1;
        }
    }
    return 0;
}

/* The end of the names of the functions that OpenGL ES has only with one of
 * the extensions "GL_OES_`name`" and "GL_EXT_`name`", or null without them. */
static const char* find_es_suffix(const gl_functions* gl, const char* oes_name,
                                  const char* ext_name) {
    if (has_extension(gl, oes_name)) {
        return "OES";
    }
    return has_extension(gl, ext_name) ? "EXT" : NULL;
}

/* Finds a function whose name ends in `suffix`. */
static rkui_opengl_function find_function(rkui_opengl_get_function get_function, const char* name,
                                          const char* suffix) {
    char text[64];
    const size_t length = strlen(name);
    const size_t suffix_size = strlen(suffix) + 1;
    if (length + suffix_size > sizeof(text)) {
        return NULL;
    }
    memcpy(text, name, length);
    memcpy(text + length, suffix, suffix_size);
    return get_function(text);
}

/* Finds what the context has by its version or by an extension. The
 * suffixes are for the names of the functions, or null when the context does
 * not have them. */
static void find_features(gl_functions* gl, const char** blend_suffix, const char** mask_suffix,
                          const char** clip_suffix) {
    if (gl->is_es) {
        *mask_suffix = gl->version >= 32 ? ""
                                         : find_es_suffix(gl, "GL_OES_draw_buffers_indexed",
                                                          "GL_EXT_draw_buffers_indexed");
        *blend_suffix = *mask_suffix;
        *clip_suffix = has_extension(gl, "GL_EXT_clip_control") ? "EXT" : NULL;
        gl->has_sample_shading = gl->version >= 32 || has_extension(gl, "GL_OES_sample_shading");
        /* WebGL 2 always restarts at the largest index, with no switch. */
        gl->has_fixed_restart_index = !gl->is_webgl;
    } else {
        *mask_suffix = "";
        *blend_suffix = NULL;
        if (gl->version >= 40) {
            *blend_suffix = "";
        } else if (has_extension(gl, "GL_ARB_draw_buffers_blend")) {
            *blend_suffix = "ARB";
        }
        /* This extension has the names of OpenGL 4.5. */
        *clip_suffix = gl->version >= 45 || has_extension(gl, "GL_ARB_clip_control") ? "" : NULL;
        gl->has_sample_shading = gl->version >= 40 || has_extension(gl, "GL_ARB_sample_shading");
        gl->has_fixed_restart_index =
            gl->version >= 43 || has_extension(gl, "GL_ARB_ES3_compatibility");
    }
    gl->has_depth_bounds = has_extension(gl, "GL_EXT_depth_bounds_test");
}

rkui_result rkui_opengl_load(rkui_opengl_get_function get_function, gl_functions* gl) {
    /* A pointer to one kind of function goes to another kind only through
     * the general kind, void (*)(void). */
    const get_string_function get_string = (get_string_function)get_function("glGetString");
    const char* version;
    const char* suffix = "";
    const char* blend_suffix;
    const char* mask_suffix;
    const char* clip_suffix;
    int has_all;
    memset(gl, 0, sizeof(*gl));
    version = get_string != NULL ? (const char*)get_string(GL_VERSION) : NULL;
    if (version == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    gl->version = read_version(version, &gl->is_es);
    /* Emscripten gives "OpenGL ES 3.0 (WebGL 2.0 ...)". */
    gl->is_webgl = strstr(version, "WebGL") != NULL;
    if (gl->version < (gl->is_es ? 30 : 33)) {
        return RKUI_ERROR_VERSION_MISMATCH;
    }

#define LOAD(result, name, arguments)                                                              \
    gl->name = (result(GL_CALL*) arguments)find_function(get_function, "gl" #name, suffix);        \
    if (gl->name == NULL) {                                                                        \
        return RKUI_ERROR_INVALID_ARGUMENT;                                                        \
    }
    RKUI_GL_FUNCTIONS(LOAD)
    if (!gl->is_es) {
        RKUI_GL_DESKTOP_FUNCTIONS(LOAD)
    }
#undef LOAD

/* Some contexts name an extension but do not have all its functions. That is
 * as no extension. */
#define LOAD(result, name, arguments)                                                              \
    gl->name = (result(GL_CALL*) arguments)find_function(get_function, "gl" #name, suffix);        \
    has_all = has_all && gl->name != NULL;
    find_features(gl, &blend_suffix, &mask_suffix, &clip_suffix);
    if (blend_suffix != NULL) {
        suffix = blend_suffix;
        has_all = 1;
        RKUI_GL_DRAW_BUFFER_FUNCTIONS(LOAD)
        gl->has_buffer_blend = has_all;
    }
    if (mask_suffix != NULL) {
        suffix = mask_suffix;
        has_all = 1;
        RKUI_GL_DRAW_BUFFER_MASK_FUNCTIONS(LOAD)
        gl->has_buffer_masks = has_all;
    }
    if (clip_suffix != NULL) {
        suffix = clip_suffix;
        has_all = 1;
        RKUI_GL_CLIP_CONTROL_FUNCTIONS(LOAD)
        gl->has_clip_control = has_all;
    }
#undef LOAD
    return RKUI_OK;
}
