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

rkui_result rkui_opengl_load(rkui_opengl_get_function get_function, gl_functions* gl) {
    /* A pointer to one kind of function goes to another kind only through
     * the general kind, void (*)(void). */
    const get_string_function get_string = (get_string_function)get_function("glGetString");
    const char* version;
    memset(gl, 0, sizeof(*gl));
    version = get_string != NULL ? (const char*)get_string(GL_VERSION) : NULL;
    if (version == NULL) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    gl->version = read_version(version, &gl->is_es);
    if (gl->version < (gl->is_es ? 30 : 33)) {
        return RKUI_ERROR_VERSION_MISMATCH;
    }
    gl->has_buffer_masks = !gl->is_es || gl->version >= 32;
    gl->has_buffer_blend = gl->version >= (gl->is_es ? 32 : 40);

#define LOAD(result, name, arguments)                                                              \
    gl->name = (result(GL_CALL*) arguments)get_function("gl" #name);                               \
    if (gl->name == NULL) {                                                                        \
        return RKUI_ERROR_INVALID_ARGUMENT;                                                        \
    }
    RKUI_GL_FUNCTIONS(LOAD)
    if (!gl->is_es) {
        RKUI_GL_DESKTOP_FUNCTIONS(LOAD)
    }
    if (gl->has_buffer_blend) {
        RKUI_GL_DRAW_BUFFER_FUNCTIONS(LOAD)
    }
    if (gl->has_buffer_masks) {
        RKUI_GL_DRAW_BUFFER_MASK_FUNCTIONS(LOAD)
    }
#undef LOAD
    return RKUI_OK;
}
