/*
 * Rakit UI: public C API.
 *
 * This header is the stable contract of the library. It follows the rules in
 * docs/c-api-rules.md. It must compile as C11 and as C++.
 */
#ifndef RAKIT_UI_H
#define RAKIT_UI_H

#include <stddef.h>
#include <stdint.h>

#if defined(RKUI_SHARED)
#if defined(_WIN32)
#if defined(RKUI_BUILD)
#define RKUI_API __declspec(dllexport)
#else
#define RKUI_API __declspec(dllimport)
#endif
#else
#define RKUI_API __attribute__((visibility("default")))
#endif
#else
#define RKUI_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------
 * Version
 * ------------------------------------------------------------------------ */

/** @brief The major version of this header. */
#define RKUI_VERSION_MAJOR 0
/** @brief The minor version of this header. */
#define RKUI_VERSION_MINOR 7
/** @brief The patch version of this header. */
#define RKUI_VERSION_PATCH 0

/** @brief Casts a value to uint32_t, with a C++ cast in C++ and a C cast in C. */
#ifdef __cplusplus
#define RKUI_U32(value) static_cast<uint32_t>(value)
#else
#define RKUI_U32(value) ((uint32_t)(value))
#endif

/**
 * @brief Packs a version into 32 bits: 10 bits major, 10 bits minor, 12 bits
 * patch.
 */
#define RKUI_MAKE_VERSION(major, minor, patch)                                                     \
    ((RKUI_U32(major) << 22u) | (RKUI_U32(minor) << 12u) | RKUI_U32(patch))
/** @brief Gives the major version from a packed version. */
#define RKUI_VERSION_GET_MAJOR(version) (RKUI_U32(version) >> 22u)
/** @brief Gives the minor version from a packed version. */
#define RKUI_VERSION_GET_MINOR(version) ((RKUI_U32(version) >> 12u) & 0x3FFu)
/** @brief Gives the patch version from a packed version. */
#define RKUI_VERSION_GET_PATCH(version) (RKUI_U32(version) & 0xFFFu)

/** @brief The packed version of this header. */
#define RKUI_VERSION RKUI_MAKE_VERSION(RKUI_VERSION_MAJOR, RKUI_VERSION_MINOR, RKUI_VERSION_PATCH)

/**
 * @brief Gives the version of the compiled library.
 *
 * It does not return a result code, because it cannot fail
 * (docs/c-api-rules.md, rule 5.5). A host can compare the result with
 * RKUI_VERSION.
 *
 * @return The version of the library, packed with RKUI_MAKE_VERSION.
 */
RKUI_API uint32_t rkui_get_version(void);

/* ------------------------------------------------------------------------
 * Build options
 * ------------------------------------------------------------------------ */

/**
 * @brief The library reads glyph outlines with stb_truetype in place of
 * FreeType (the build option RKUI_TEXT_RASTERIZER). stb_truetype does not
 * check font files, so use only fonts that you trust, and it gives no
 * hinting.
 */
#define RKUI_BUILD_OPTION_TEXT_RASTERIZER_STB RKUI_U32(0x1u)

/**
 * @brief Gives the build options of the compiled library.
 *
 * Build options are choices that change the compiled library, for example the
 * code that reads glyph outlines. They never change this header or the ABI
 * (docs/c-api-rules.md, section 10). A host or a language binding can use
 * this function to check what a prebuilt library can do. It does not return
 * a result code, because it cannot fail.
 *
 * @return A set of RKUI_BUILD_OPTION_* bits. A build with the default
 * options gives 0.
 */
RKUI_API uint32_t rkui_get_build_options(void);

/* ------------------------------------------------------------------------
 * Results
 * ------------------------------------------------------------------------ */

/** @brief The result of a function that can fail. RKUI_OK is zero. */
typedef int32_t rkui_result;
enum {
    /** @brief The function did its work. */
    RKUI_OK = 0,
    /** @brief An argument is null or has a value that the function cannot use. */
    RKUI_ERROR_INVALID_ARGUMENT = 1,
    /**
     * @brief The struct_size field of a struct is outside the range that the
     * library knows.
     */
    RKUI_ERROR_INVALID_STRUCT_SIZE = 2,
    /** @brief The version in a description cannot work with this library. */
    RKUI_ERROR_VERSION_MISMATCH = 3,
    /** @brief The host allocator returned null. */
    RKUI_ERROR_OUT_OF_MEMORY = 4,
    /**
     * @brief A file has an error, so the library cannot use it. The
     * diagnostic callback gets the error with its file, line and column.
     */
    RKUI_ERROR_PARSE = 5,
    /** @brief A handle is not valid, or its object does not exist any more. */
    RKUI_ERROR_INVALID_HANDLE = 6,
    /**
     * @brief The file interface could not give a file. The diagnostic
     * callback gets an error with the path.
     */
    RKUI_ERROR_FILE_READ = 7,
    /**
     * @brief The function changes the context, and the host called it from a
     * host function that the library called to read a value: a function in
     * a binding expression or in an argument of a `data-on-EVENT`
     * attribute, the `bind_item` function of a list, or the lookup function
     * of rkui_localization. Call it after the call of the library returns.
     */
    RKUI_ERROR_BUSY = 8
};

/* ------------------------------------------------------------------------
 * Memory
 * ------------------------------------------------------------------------ */

/** @brief Tells the host what an allocation is for. */
typedef uint32_t rkui_memory_tag;
enum {
    /** @brief The context object. */
    RKUI_MEMORY_TAG_CONTEXT = 0,
    /** @brief The data of a loaded document: its tree, names and text. */
    RKUI_MEMORY_TAG_DOCUMENT = 1,
    /** @brief The vertex, index and command arrays of the draw list. */
    RKUI_MEMORY_TAG_DRAW_LIST = 2,
    /**
     * @brief Fonts, text shaping and the glyph atlas: the font files, the
     * data of the shaping and glyph libraries, and the shaped text.
     */
    RKUI_MEMORY_TAG_TEXT = 3,
    /** @brief The data models, their bindings and the values that they read. */
    RKUI_MEMORY_TAG_BINDING = 4,
    /**
     * @brief Images: the list of image files, the work memory of the decoder
     * and the pixels before the upload to the texture.
     */
    RKUI_MEMORY_TAG_IMAGE = 5
};

/**
 * @brief The host allocator. The library gets all of its memory from it.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_allocator {
    /** @brief A value that the library gives back to each callback. */
    void* user_data;
    /**
     * @brief Gives a block of at least `size` bytes, aligned to `alignment`
     * (a power of two), or null when there is no memory.
     */
    void* (*allocate)(void* user_data, size_t size, size_t alignment, rkui_memory_tag tag);
    /**
     * @brief Releases a block from `allocate`. The library gives the same
     * size, alignment and tag as for `allocate`.
     */
    void (*deallocate)(void* user_data, void* memory, size_t size, size_t alignment,
                       rkui_memory_tag tag);
} rkui_allocator;

/* ------------------------------------------------------------------------
 * Files
 * ------------------------------------------------------------------------ */

/**
 * @brief The host file interface. The library reads all files through it, so
 * that the files can come from the package system of the host.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_file_interface {
    /** @brief A value that the library gives back to each callback. */
    void* user_data;
    /**
     * @brief Gives all bytes of the file at `path` (UTF-8, `path_length`
     * bytes, with no terminating zero). The host owns the bytes. They must
     * stay valid until the library calls `release` for them.
     *
     * Returns RKUI_OK, or another result when the host cannot give the file.
     */
    rkui_result (*load)(void* user_data, const char* path, size_t path_length,
                        const void** out_data, size_t* out_size);
    /**
     * @brief Tells the host that the library does not use the bytes from a
     * successful `load` any more. The library gives the same data and size.
     */
    void (*release)(void* user_data, const void* data, size_t size);
} rkui_file_interface;

/* ------------------------------------------------------------------------
 * Textures
 * ------------------------------------------------------------------------ */

/** @brief The pixel format of a texture. */
typedef uint32_t rkui_texture_format;
enum {
    /**
     * @brief One byte for each pixel, in the red channel, from 0 to 255. The
     * glyph atlas uses it.
     */
    RKUI_TEXTURE_FORMAT_R8 = 0,
    /**
     * @brief Four bytes for each pixel: red, green, blue and alpha, from 0 to
     * 255, with the color premultiplied by alpha. Images use it.
     */
    RKUI_TEXTURE_FORMAT_RGBA8 = 1
};

/**
 * @brief The host texture interface. The library makes its textures, for
 * example the glyph atlas, through it, so that they use the GPU code of the
 * host.
 *
 * The library calls these functions only during rkui_update and
 * rkui_context_destroy. A texture handle of the host is a number that is
 * not zero.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_texture_interface {
    /** @brief A value that the library gives back to each callback. */
    void* user_data;
    /**
     * @brief Makes a texture of `width` x `height` pixels in `format`, with
     * all pixels 0, and gives its handle in `out_texture`.
     *
     * Returns RKUI_OK, or another result when the host cannot make the
     * texture. Then the library does not draw what needs the texture.
     */
    rkui_result (*create)(void* user_data, uint32_t width, uint32_t height,
                          rkui_texture_format format, uint64_t* out_texture);
    /**
     * @brief Copies pixels into a rectangle of a texture. `data` has `height`
     * rows of `width` pixels, from the top. Each row starts `row_pitch` bytes
     * after the row before it. The data is valid only during the call. The
     * rectangles can overlap: copy the pixels in the order of the calls.
     */
    void (*update)(void* user_data, uint64_t texture, uint32_t x, uint32_t y, uint32_t width,
                   uint32_t height, const void* data, size_t row_pitch);
    /**
     * @brief Destroys a texture from `create`. After this call, no draw
     * command of the library uses it.
     */
    void (*destroy)(void* user_data, uint64_t texture);
} rkui_texture_interface;

/* ------------------------------------------------------------------------
 * Diagnostics
 * ------------------------------------------------------------------------ */

/** @brief How serious a diagnostic is. */
typedef uint32_t rkui_severity;
enum {
    /**
     * @brief The library continues, but the result can be different from
     * what the author wants. For example, an unknown element.
     */
    RKUI_SEVERITY_WARNING = 0,
    /** @brief The library cannot use the file. For example, a missing end tag. */
    RKUI_SEVERITY_ERROR = 1
};

/**
 * @brief A warning or an error about a file, for the author of the file.
 *
 * The library makes this struct and sets struct_size. A host reads only the
 * fields that struct_size covers. The text is valid only during the call to
 * the callback.
 */
typedef struct rkui_diagnostic {
    /** @brief The size of this struct in the library. */
    uint32_t struct_size;
    /** @brief RKUI_SEVERITY_WARNING or RKUI_SEVERITY_ERROR. */
    rkui_severity severity;
    /** @brief The path of the file as the host gave it (UTF-8, no zero). */
    const char* file;
    /** @brief The length of `file` in bytes. */
    size_t file_length;
    /**
     * @brief The line in the file, from 1, or 0 when the diagnostic is about
     * the full file.
     */
    uint32_t line;
    /**
     * @brief The column in the line, from 1, in Unicode code points, or 0
     * when the diagnostic is about the full file.
     */
    uint32_t column;
    /** @brief The message (UTF-8, no zero), in English. */
    const char* message;
    /** @brief The length of `message` in bytes. */
    size_t message_length;
} rkui_diagnostic;

/**
 * @brief The host callback for warnings and errors in files.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_diagnostic_callback {
    /** @brief A value that the library gives back to the callback. */
    void* user_data;
    /** @brief Gets one diagnostic. Null: the library gives no diagnostics. */
    void (*report)(void* user_data, const rkui_diagnostic* diagnostic);
} rkui_diagnostic_callback;

/* ------------------------------------------------------------------------
 * Localization
 * ------------------------------------------------------------------------ */

/**
 * @brief The host function that gives the translated text of a localization
 * key, for the `data-l10n="key"` attribute of an element.
 *
 * The element gets the text in place of all of its children, as textContent
 * does in a browser. Without a lookup function, and for a key that the
 * function does not find, the element shows the key. The library calls the
 * function during rkui_update (and rkui_document_load), once for each
 * element with data-l10n at each bind of its document: after the load, a
 * change of the models or of the element, and rkui_set_language. A frame
 * with no changes never calls it, except in a document whose expressions
 * call a host function: such a document binds at each update. The function
 * can only read: the functions that change the context return
 * RKUI_ERROR_BUSY.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_localization {
    /** @brief A value that the library gives back to the function. */
    void* user_data;
    /**
     * @brief Gives the text of `key` (UTF-8, `key_length` bytes) in
     * `language` (the UTF-8 text of the last rkui_set_language, or an empty
     * text before the first call). The function writes the text (UTF-8) and
     * its length in bytes to `out_text` and `out_text_length`. The library
     * copies the text right after the function returns, so the text must
     * stay valid after the return, until the next call of the function. A
     * byte that is not valid UTF-8 shows as U+FFFD, with a warning.
     *
     * Returns RKUI_OK when the function has a text for the key. Another
     * result tells the library that the key is missing: the element shows
     * the key, and the diagnostic callback gets a warning for a data-l10n
     * attribute of the file.
     */
    rkui_result (*lookup)(void* user_data, const char* key, size_t key_length, const char* language,
                          size_t language_length, const char** out_text, size_t* out_text_length);
} rkui_localization;

/* ------------------------------------------------------------------------
 * Sounds
 * ------------------------------------------------------------------------ */

/**
 * @brief An event of the player that can play a sound. Each event has a CSS
 * property that names its sound, for example
 * `button { -rk-sound-focus: "ui_move"; }`.
 */
typedef uint32_t rkui_sound_event;
enum {
    /**
     * @brief The pointer went onto the element (rkui_pointer_move):
     * `-rk-sound-hover`.
     */
    RKUI_SOUND_HOVER = 0,
    /**
     * @brief rkui_navigate moved the focus to the element:
     * `-rk-sound-focus`. A focus move by the pointer or by rkui_set_focus
     * gives no focus sound.
     */
    RKUI_SOUND_FOCUS = 1,
    /**
     * @brief A press of the primary pointer button or of the accept button
     * started :active on the element: `-rk-sound-press`.
     */
    RKUI_SOUND_PRESS = 2,
    /** @brief The element got a click, as for `data-on-click`: `-rk-sound-click`. */
    RKUI_SOUND_CLICK = 3,
    /** @brief The back button went to the element, as for `data-on-back`: `-rk-sound-back`. */
    RKUI_SOUND_BACK = 4,
    /**
     * @brief The player changed the value of a form control, as for
     * `data-on-input`: `-rk-sound-input`.
     */
    RKUI_SOUND_INPUT = 5
};

/** @brief A sound that the UI asks the game to play (see rkui_sound_callback). */
typedef struct rkui_sound rkui_sound;

/**
 * @brief The host function that plays the sounds of the `-rk-sound-*`
 * properties, with the audio library of the game.
 *
 * The library calls the function during the input call that causes the
 * event, for example rkui_navigate, before the listeners and the function of
 * the `data-on-EVENT` attribute of the same event. So a click that closes a
 * screen still plays its sound. The function can only read: the functions
 * that change the context return RKUI_ERROR_BUSY.
 *
 * Each event plays one sound or none: the sound of the nearest element, from
 * the target of the event up to the root, whose style has a sound for the
 * event. `none` gives the element no sound of its own, so the sound of a
 * parent still plays. For hover, only the elements that got :hover with this
 * move count;
 * an element that a scroll moves under a pointer that did not move gives no
 * sound. A range that the player drags can also change in rkui_update, when
 * the update moves it under the held pointer: its input sound then plays
 * during rkui_update. The name comes from the styles of the last rkui_update, that is from the
 * state before the event: write `.button { -rk-sound-press: "ui_press"; }`,
 * not a rule with :active. The library does not limit how often sounds come;
 * the audio library can limit the instances of a sound.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_sound_callback {
    /** @brief A value that the library gives back to the function. */
    void* user_data;
    /** @brief Plays one sound. Null: the library plays no sounds. */
    void (*play)(void* user_data, const rkui_sound* sound);
} rkui_sound_callback;

/* ------------------------------------------------------------------------
 * Context
 * ------------------------------------------------------------------------ */

/**
 * @brief Holds all state of the library.
 *
 * There is no global state, so a host can make more than one context. One
 * thread uses a context at a time.
 */
typedef struct rkui_context rkui_context;

/**
 * @brief The step of the picture sizes that rkui_context_desc.group_memory_limit
 * counts, in device pixels. A renderer that also rounds the size of its
 * pictures up to this step can use them again when a group changes its size a
 * little.
 */
#define RKUI_GROUP_SIZE_STEP 64

/**
 * @brief The settings for a new context.
 *
 * Set all fields to zero first, then set struct_size to
 * sizeof(rkui_context_desc) and version to RKUI_VERSION.
 */
typedef struct rkui_context_desc {
    /** @brief The size of this struct in the header of the host. */
    uint32_t struct_size;
    /** @brief The header version of the host: RKUI_VERSION. */
    uint32_t version;
    /** @brief The allocator for all memory of the context. */
    rkui_allocator allocator;
    /**
     * @brief The file interface for documents. All zero: the context cannot
     * load files.
     */
    rkui_file_interface files;
    /**
     * @brief The callback for warnings and errors in files. All zero: no
     * diagnostics.
     */
    rkui_diagnostic_callback diagnostics;
    /**
     * @brief The size of each index in the draw list: 2 (uint16_t) or 4
     * (uint32_t). 0 means 2.
     */
    uint32_t index_size;
    /**
     * @brief The texture interface for the glyph atlas. All zero: text gets
     * its place in the layout, but the draw list has no glyphs.
     * Images use it too: with all zero, the draw list has no images.
     */
    rkui_texture_interface textures;
    /**
     * @brief The lookup function for data-l10n text. All zero: each element
     * with data-l10n shows its key.
     */
    rkui_localization localization;
    /**
     * @brief The function that plays the sounds of the `-rk-sound-*`
     * properties. All zero: no sounds.
     */
    rkui_sound_callback sounds;
    /**
     * @brief The most memory, in bytes, that the pictures of the opacity
     * groups of one draw list can use (see rkui_draw_group). 0: no groups.
     *
     * With groups, an element with `opacity` below 1 fades as one picture, as
     * in a browser. Without groups, the opacity goes to each part of the
     * element, so parts below show through parts above them.
     *
     * Set it only when the renderer draws groups: it must draw
     * RKUI_MATERIAL_GROUP and read rkui_draw_list.groups. The library counts
     * 4 bytes for each device pixel of a picture, with its width and its
     * height rounded up to a multiple of RKUI_GROUP_SIZE_STEP. An element
     * whose group does not fit fades as without groups, and the first one
     * gives a warning.
     */
    size_t group_memory_limit;
} rkui_context_desc;

/**
 * @brief Makes a context.
 *
 * @param desc The settings of the context.
 * @param out_context Gets the new context on success, and null on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT,
 * RKUI_ERROR_INVALID_STRUCT_SIZE, RKUI_ERROR_VERSION_MISMATCH or
 * RKUI_ERROR_OUT_OF_MEMORY.
 */
RKUI_API rkui_result rkui_context_create(const rkui_context_desc* desc, rkui_context** out_context);

/**
 * @brief Destroys a context and its documents, and releases all of its memory
 * through the host allocator.
 *
 * @param context The context, or null. A null context does nothing.
 * @return RKUI_OK, or RKUI_ERROR_BUSY, and then the context stays.
 */
RKUI_API rkui_result rkui_context_destroy(rkui_context* context);

/**
 * @brief Sets the language that the context gives to the lookup function of
 * rkui_localization.
 *
 * At the next rkui_update, each element with data-l10n in all documents gets
 * its text again, and gets a new layout. The same language again also gets
 * all texts again, so a host can call it after a change of its translations.
 * The library does not read or check the bytes of the language: it gives
 * them to the lookup function as they are. A BCP 47 tag, such as "en" or
 * "id", is a good choice.
 *
 * @param context The context.
 * @param language The language, for example UTF-8 text.
 * @param language_length The length of `language` in bytes, from 1 to 64.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_set_language(rkui_context* context, const char* language,
                                       size_t language_length);

/* ------------------------------------------------------------------------
 * Documents
 * ------------------------------------------------------------------------ */

/**
 * @brief A document of a context: one HTML file and its styles.
 *
 * A handle with a generation count. Zero is never a valid handle. After
 * rkui_document_unload, the handle gives RKUI_ERROR_INVALID_HANDLE. A handle
 * also names its context, so a handle of another context almost always gives
 * RKUI_ERROR_INVALID_HANDLE too. The library cannot detect a handle of a
 * destroyed context: a new context at the same address can accept it. Drop
 * all handles of a context when you destroy it. A context holds at most 65535
 * documents. The place of a document is used again after an unload, at most
 * 65535 times, so that an old element handle never finds a new element.
 */
typedef uint64_t rkui_document;

/**
 * @brief Loads an HTML document through the file interface of the context.
 *
 * The diagnostic callback gets each warning and each error. After an error in
 * the HTML file, the parse continues to find more errors. After 20 errors, it
 * stops with one more error. The style sheets load only when the HTML file has
 * no error; after a style sheet with an error, the load tries the others. A
 * document with an error is not loaded, and the function returns the result
 * of the first error.
 *
 * @param context The context.
 * @param path The path of the file for the file interface (UTF-8).
 * @param path_length The length of `path` in bytes.
 * @param out_document Gets the new document on success, and zero on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT, RKUI_ERROR_FILE_READ,
 * RKUI_ERROR_PARSE, RKUI_ERROR_OUT_OF_MEMORY (also when the context has 65535
 * documents) or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_document_load(rkui_context* context, const char* path, size_t path_length,
                                        rkui_document* out_document);

/**
 * @brief Unloads a document and releases its memory.
 *
 * @param context The context of the document.
 * @param document The document, or zero. Zero does nothing.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT, RKUI_ERROR_INVALID_HANDLE or
 * RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_document_unload(rkui_context* context, rkui_document document);

/**
 * @brief Tells the context that a file changed, so that the documents that
 * use it load it again (hot reload).
 *
 * The library compares `path` with the path of the HTML file of each
 * document, as the host gave it to rkui_document_load, and with the path of
 * each style sheet that the document links (relative to the folder of the
 * HTML file). The bytes must be the same. A path that no document uses does
 * nothing. Images and fonts do not load again.
 *
 * A changed style sheet gives the document new styles, and keeps its tree,
 * its element handles, its listeners and the changes from code. A changed
 * HTML file gives the document a new tree, with the same document handle:
 * the bindings use the models of the context again, and the focus goes to
 * the element with the same id, else to the element at the same place in
 * the tree with the same tag name, else to the first element that can have
 * focus. Scroll positions follow the same rule. The old element handles give
 * RKUI_ERROR_INVALID_HANDLE, and the listeners and the changes from code go
 * with the old tree.
 *
 * The documents load during this call, and show at the next rkui_update.
 * The diagnostic callback gets each warning and each error. A document with
 * an error keeps its old tree and styles.
 *
 * @param context The context.
 * @param path The path of the file (UTF-8).
 * @param path_length The length of `path` in bytes.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT, RKUI_ERROR_BUSY, or the
 * result of the first document that could not load again:
 * RKUI_ERROR_FILE_READ, RKUI_ERROR_PARSE or RKUI_ERROR_OUT_OF_MEMORY.
 */
RKUI_API rkui_result rkui_file_changed(rkui_context* context, const char* path, size_t path_length);

/* ------------------------------------------------------------------------
 * Elements
 * ------------------------------------------------------------------------ */

/**
 * @brief An element of a document.
 *
 * A handle that names its document: after rkui_document_unload, the handle
 * gives RKUI_ERROR_INVALID_HANDLE. Zero is never a valid handle. While
 * data-if removes the element, its handle gives RKUI_ERROR_INVALID_HANDLE,
 * and it works again when the element comes back. The handle of an element
 * in a data-for copy works until an update adds or removes nodes of the
 * document (a change of text or attributes only keeps it). Also
 * rkui_element_set_text adds or removes nodes, except on an element with only
 * one text in it.
 */
typedef uint64_t rkui_element;

/**
 * @brief A sound that the UI asks the game to play, for the function of
 * rkui_sound_callback.
 *
 * The library makes this struct and sets struct_size. A host reads only the
 * fields that struct_size covers. The struct and the name are valid only
 * during the call to the function.
 */
struct rkui_sound {
    /** @brief The size of this struct in the library. */
    uint32_t struct_size;
    /** @brief The event, for example RKUI_SOUND_FOCUS. */
    rkui_sound_event event;
    /**
     * @brief The name of the sound from the style (UTF-8, no zero), as it is
     * in the file: a name with a backslash (a CSS escape) gives a warning.
     */
    const char* name;
    /** @brief The length of `name` in bytes. It is not 0. */
    size_t name_length;
    /** @brief The document of the element. */
    rkui_document document;
    /**
     * @brief The element whose style gives the sound: the target of the
     * event, or its nearest parent with a sound for the event. For a pan,
     * read its box with rkui_element_get_layout.
     */
    rkui_element element;
};

/**
 * @brief Finds the first element of a document, in document order, with an
 * `id` attribute equal to `element_id`.
 *
 * @param context The context of the document.
 * @param document The document.
 * @param element_id The id (UTF-8). The comparison depends on case, as in
 * a browser.
 * @param element_id_length The length of `element_id` in bytes.
 * @param out_element Gets the element, or zero when no element has the id.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or
 * RKUI_ERROR_INVALID_HANDLE.
 */
RKUI_API rkui_result rkui_document_find_element_by_id(rkui_context* context, rkui_document document,
                                                      const char* element_id,
                                                      size_t element_id_length,
                                                      rkui_element* out_element);

/**
 * @brief Finds the first element of a document, in document order, that a
 * CSS selector list matches, as querySelector does in a browser.
 *
 * The selectors are the same as in the style sheets:
 * - `*`, type, class, id and attribute selectors, compound selectors, and
 *   selector lists;
 * - the combinators for a descendant (white space), a child (`>`), the next
 *   sibling (`+`) and a later sibling (`~`);
 * - :is(), :where() and :not() with a selector list;
 * - :root, :empty, :first-child, :last-child, :only-child, :nth-child(),
 *   :nth-last-child(), and the same ones for the type, such as
 *   :first-of-type and :nth-of-type();
 * - :hover, :active, :focus, :focus-visible, :focus-within, :enabled,
 *   :disabled, :checked, :required, :optional, :read-only, :read-write,
 *   :placeholder-shown, :indeterminate, :valid and :invalid. Only the
 *   required attribute makes an element :invalid.
 *
 * The library does not support :has(), and no `of` in :nth-child(). In a
 * document with no html element, :root matches each element with no parent, and
 * the elements such as link and style before the content are not siblings of the
 * content, because a browser puts them into the head. A selector with a pseudo-element such as
 * ::before, or with :host, is valid but matches no element. The query uses the elements and
 * attributes of the last rkui_update, and the states of now, such as :hover and :focus: an input
 * call changes them at once.
 *
 * @param context The context of the document.
 * @param document The document.
 * @param selector The selector list (UTF-8), for example "#menu > .item".
 * @param selector_length The length of `selector` in bytes.
 * @param out_element Gets the element, or zero when no element matches.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for a selector that
 * is not valid or that the library does not support), RKUI_ERROR_INVALID_HANDLE
 * or RKUI_ERROR_OUT_OF_MEMORY.
 */
RKUI_API rkui_result rkui_document_query_selector(rkui_context* context, rkui_document document,
                                                  const char* selector, size_t selector_length,
                                                  rkui_element* out_element);

/**
 * @brief Finds all elements of a document that a CSS selector list matches,
 * in document order, as querySelectorAll does in a browser.
 *
 * The selectors are the same as for rkui_document_query_selector. When
 * `out_count` is larger than `capacity`, the library writes nothing to
 * `out_elements`: call again with an array of `out_count` handles. To get
 * only the count, give a null array and a capacity of 0.
 *
 * @param context The context of the document.
 * @param document The document.
 * @param selector The selector list (UTF-8).
 * @param selector_length The length of `selector` in bytes.
 * @param out_elements Gets the elements. It can be null when `capacity` is 0.
 * @param capacity The number of handles that `out_elements` can hold.
 * @param out_count Gets the number of elements that match.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for a selector that
 * is not valid or that the library does not support), RKUI_ERROR_INVALID_HANDLE
 * or RKUI_ERROR_OUT_OF_MEMORY.
 */
RKUI_API rkui_result rkui_document_query_selector_all(rkui_context* context, rkui_document document,
                                                      const char* selector, size_t selector_length,
                                                      rkui_element* out_elements, size_t capacity,
                                                      size_t* out_count);

/**
 * @brief Gives the computed value of a CSS property of an element, as text
 * in the form that a browser gives from getComputedStyle, for example
 * "10px" or "rgb(255, 0, 0)".
 *
 * When the element has a box after the last rkui_update, width, height and
 * the margin and padding properties give the used size in px, as in a
 * browser. Else they give the computed value, for example "auto" or "50%".
 * A logical name such as "margin-inline-start" gives the value of its side,
 * here "margin-left". A shorthand such as "margin" or "margin-inline" has no
 * value of its own: it gives RKUI_ERROR_INVALID_ARGUMENT.
 *
 * The text has no terminating zero. When `out_length` is larger than
 * `buffer_size`, the library writes nothing to `buffer`: call again with a
 * buffer of `out_length` bytes. To get only the length, give a null buffer
 * and a size of 0.
 *
 * @param context The context of the element.
 * @param element The element.
 * @param property The property name (UTF-8), for example "width" or
 * "--accent". A custom property that the element does not have gives an
 * empty value.
 * @param property_length The length of `property` in bytes.
 * @param buffer Gets the value. It can be null when `buffer_size` is 0.
 * @param buffer_size The size of `buffer` in bytes.
 * @param out_length Gets the length of the value in bytes.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for a property that
 * the library does not support) or RKUI_ERROR_INVALID_HANDLE.
 */
RKUI_API rkui_result rkui_element_get_computed_style(rkui_context* context, rkui_element element,
                                                     const char* property, size_t property_length,
                                                     char* buffer, size_t buffer_size,
                                                     size_t* out_length);

/**
 * @brief Gives the value of an attribute of an element after the last
 * rkui_update, as getAttribute gives it in a browser: with the values of the
 * bindings in it, for example "Score: 10" for "Score: {{score}}", and the
 * classes of `data-class-NAME` in the class attribute.
 *
 * The buffer rules are the same as for rkui_element_get_computed_style.
 *
 * @param context The context of the element.
 * @param element The element.
 * @param name The attribute name (UTF-8). The comparison does not depend on
 * ASCII case, as in HTML.
 * @param name_length The length of `name` in bytes.
 * @param buffer Gets the value. It can be null when `buffer_size` is 0.
 * @param buffer_size The size of `buffer` in bytes.
 * @param out_length Gets the length of the value in bytes, or 0 when the
 * element does not have the attribute.
 * @param out_found Gets 1 when the element has the attribute, else 0. It can
 * be null.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or
 * RKUI_ERROR_INVALID_HANDLE.
 */
RKUI_API rkui_result rkui_element_get_attribute(rkui_context* context, rkui_element element,
                                                const char* name, size_t name_length, char* buffer,
                                                size_t buffer_size, size_t* out_length,
                                                uint32_t* out_found);

/**
 * @brief Gives all text of an element and of the elements in it after the
 * last rkui_update, in document order, as textContent gives it in a browser.
 *
 * The buffer rules are the same as for rkui_element_get_computed_style.
 *
 * @param context The context of the element.
 * @param element The element.
 * @param buffer Gets the text. It can be null when `buffer_size` is 0.
 * @param buffer_size The size of `buffer` in bytes.
 * @param out_length Gets the length of the text in bytes.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or
 * RKUI_ERROR_INVALID_HANDLE.
 */
RKUI_API rkui_result rkui_element_get_text(rkui_context* context, rkui_element element,
                                           char* buffer, size_t buffer_size, size_t* out_length);

/**
 * @brief Adds a class to the class attribute of an element, as classList.add
 * does in a browser.
 *
 * The change shows at the next rkui_update, with all other changes: the
 * reads give the state of the last update until then. A change from code
 * wins over the bindings of the element: the class stays, also when a
 * data-class-NAME binding is false.
 *
 * @param context The context of the element.
 * @param element The element. It is not in a data-for copy.
 * @param name The class name (UTF-8). It is not empty and has no white space.
 * @param name_length The length of `name` in bytes.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for an element in a
 * data-for copy), RKUI_ERROR_INVALID_HANDLE, RKUI_ERROR_OUT_OF_MEMORY or
 * RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_element_add_class(rkui_context* context, rkui_element element,
                                            const char* name, size_t name_length);

/**
 * @brief Removes a class from the class attribute of an element, as
 * classList.remove does in a browser.
 *
 * The rules are the same as for rkui_element_add_class: the change shows at
 * the next rkui_update, and it wins over a data-class-NAME binding that is
 * true.
 *
 * @param context The context of the element.
 * @param element The element. It is not in a data-for copy.
 * @param name The class name (UTF-8). It is not empty and has no white space.
 * @param name_length The length of `name` in bytes.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for an element in a
 * data-for copy), RKUI_ERROR_INVALID_HANDLE, RKUI_ERROR_OUT_OF_MEMORY or
 * RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_element_remove_class(rkui_context* context, rkui_element element,
                                               const char* name, size_t name_length);

/**
 * @brief Sets the value of an attribute of an element, as setAttribute does
 * in a browser.
 *
 * The change shows at the next rkui_update, with all other changes. The
 * value replaces a `{{ }}` binding of the attribute for good. A change of
 * the class attribute replaces the class changes before it. Changes of
 * `style`, `id`, `tabindex` and `disabled` work as in HTML. The binding
 * attributes `data-model`, `data-if`, `data-for`, `data-value`,
 * `data-class-NAME` and `data-on-EVENT` cannot change.
 *
 * @param context The context of the element.
 * @param element The element. It is not in a data-for copy.
 * @param name The attribute name (UTF-8). It is not empty, and has no white
 * space, `"`, `'`, `>`, `/`, `=` or control character. The library changes
 * ASCII capitals to lower case, as in HTML.
 * @param name_length The length of `name` in bytes.
 * @param value The value (UTF-8). It can be null when `value_length` is 0.
 * @param value_length The length of `value` in bytes.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for an element in a
 * data-for copy and for a binding attribute), RKUI_ERROR_INVALID_HANDLE,
 * RKUI_ERROR_OUT_OF_MEMORY or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_element_set_attribute(rkui_context* context, rkui_element element,
                                                const char* name, size_t name_length,
                                                const char* value, size_t value_length);

/**
 * @brief Removes an attribute of an element, as removeAttribute does in a
 * browser.
 *
 * The rules are the same as for rkui_element_set_attribute. An attribute
 * that the element does not have changes nothing.
 *
 * @param context The context of the element.
 * @param element The element. It is not in a data-for copy.
 * @param name The attribute name (UTF-8), with the rules of
 * rkui_element_set_attribute.
 * @param name_length The length of `name` in bytes.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for an element in a
 * data-for copy and for a binding attribute), RKUI_ERROR_INVALID_HANDLE,
 * RKUI_ERROR_OUT_OF_MEMORY or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_element_remove_attribute(rkui_context* context, rkui_element element,
                                                   const char* name, size_t name_length);

/**
 * @brief Replaces all children of an element with one text, as setting
 * textContent does in a browser.
 *
 * The change shows at the next rkui_update, with all other changes. The old
 * children are gone for good: their bindings stop, and their handles give
 * RKUI_ERROR_INVALID_HANDLE (at once for the change and listener functions,
 * and after the next update for the reads). An empty text leaves the element
 * with no children. The text wins over the text of a data-l10n attribute.
 *
 * @param context The context of the element.
 * @param element The element. It is not in a data-for copy.
 * @param text The text (UTF-8). It can be null when `text_length` is 0.
 * @param text_length The length of `text` in bytes.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for an element in a
 * data-for copy), RKUI_ERROR_INVALID_HANDLE, RKUI_ERROR_OUT_OF_MEMORY or
 * RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_element_set_text(rkui_context* context, rkui_element element,
                                           const char* text, size_t text_length);

/**
 * @brief A rectangle in pixels.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_rect {
    /** @brief The left edge. */
    float x;
    /** @brief The top edge. */
    float y;
    /** @brief The width. */
    float width;
    /** @brief The height. */
    float height;
} rkui_rect;

/**
 * @brief The widths of the four sides of a box, in px.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_edges {
    /** @brief The top side. */
    float top;
    /** @brief The right side. */
    float right;
    /** @brief The bottom side. */
    float bottom;
    /** @brief The left side. */
    float left;
} rkui_edges;

/**
 * @brief The box of an element after layout, as the box model of CSS gives
 * it.
 *
 * Set all fields to zero first, then set struct_size to
 * sizeof(rkui_element_layout).
 */
typedef struct rkui_element_layout {
    /** @brief The size of this struct in the header of the host. */
    uint32_t struct_size;
    /**
     * @brief 1 when the element has a box, else 0. An element has no box
     * with display: none, inside an element with no box, in the head, and
     * before the first rkui_update after its document loads. With 0, all
     * other fields are zero.
     */
    uint32_t has_box;
    /**
     * @brief The border box in viewport coordinates, as getBoundingClientRect
     * gives it in a browser.
     */
    rkui_rect border_box;
    /** @brief The used widths of the margins. */
    rkui_edges margin;
    /** @brief The used widths of the borders. */
    rkui_edges border;
    /** @brief The used widths of the paddings. */
    rkui_edges padding;
    /**
     * @brief How far the content of a scroll container moved to the left, in
     * px, as scrollLeft gives it in a browser. 0 for another element.
     */
    float scroll_x;
    /** @brief How far the content of a scroll container moved up, in px. */
    float scroll_y;
    /**
     * @brief The width of the area that the content of the element fills, at
     * least the width of its padding box, as scrollWidth gives it in a
     * browser but not rounded to whole px.
     */
    float scroll_width;
    /** @brief The height of the same area, as scrollHeight gives it. */
    float scroll_height;
} rkui_element_layout;

/**
 * @brief Gives the box of an element from the last rkui_update.
 *
 * @param context The context of the element.
 * @param element The element.
 * @param out_layout Gets the box. The host sets its struct_size first. On
 * failure, all fields after struct_size are zero.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT,
 * RKUI_ERROR_INVALID_STRUCT_SIZE or RKUI_ERROR_INVALID_HANDLE.
 */
RKUI_API rkui_result rkui_element_get_layout(rkui_context* context, rkui_element element,
                                             rkui_element_layout* out_layout);

/**
 * @brief Scrolls the content of a scroll container, as scrollLeft and
 * scrollTop do in a browser.
 *
 * A scroll container is an element whose overflow-x or overflow-y is hidden,
 * scroll or auto. The new offset shows at the next rkui_update, which keeps
 * it between 0 and the scroll size less the size of the padding box. The
 * content of another element does not move.
 *
 * @param context The context of the element.
 * @param element The element.
 * @param x_offset How far the content moves to the left, in CSS px.
 * @param y_offset How far the content moves up, in CSS px.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for a value that is
 * not finite), RKUI_ERROR_INVALID_HANDLE or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_element_set_scroll(rkui_context* context, rkui_element element,
                                             float x_offset, float y_offset);

/* ------------------------------------------------------------------------
 * Viewport
 * ------------------------------------------------------------------------ */

/**
 * @brief The screen area of the documents of a context.
 *
 * Set all fields to zero first, then set struct_size to sizeof(rkui_viewport).
 */
typedef struct rkui_viewport {
    /** @brief The size of this struct in the header of the host. */
    uint32_t struct_size;
    /**
     * @brief The width in CSS px. One CSS px is one px of the draw list. 100vw
     * is this width, and @media width queries compare with it.
     */
    float width;
    /** @brief The height in CSS px. 100vh is this height. */
    float height;
    /**
     * @brief The device pixels in one CSS px, for @media resolution queries
     * and for glyph images. 0 means 1. The library does not scale the draw
     * list: for a screen with a high pixel density, the host scales it by
     * this ratio. Glyph images of RKUI_MATERIAL_GLYPH_COVERAGE have the size
     * of device pixels, and the library puts them and the baselines of text
     * on whole device pixels. The library also puts the edges of each box on
     * whole device pixels before the CSS transform of the box, as a browser
     * does, so straight edges stay sharp. For glyphs and box edges, a ratio
     * below 0.25 acts as 0.25, and a ratio above 256 acts as 256.
     */
    float pixel_ratio;
    /**
     * @brief The largest font size in device pixels (the font size in CSS px
     * multiplied by the pixel ratio) that gets RKUI_MATERIAL_GLYPH_COVERAGE
     * glyphs. Larger text gets RKUI_MATERIAL_GLYPH glyphs. 0 means 32, and a
     * value above 256 acts as 256. A value below 0 gives RKUI_MATERIAL_GLYPH glyphs for all text:
     * use it when the host scales or moves the draw list by other amounts than the pixel ratio, for
     * example in an animation.
     */
    float bitmap_text_limit;
} rkui_viewport;

/**
 * @brief Sets the viewport of all documents of a context.
 *
 * A new context has a viewport of 0 x 0 px. The documents get the new size
 * at the next rkui_update: it computes their styles and boxes again. The
 * same size again does nothing.
 *
 * @param context The context.
 * @param viewport The viewport. The width and the height are 0 or more and
 * at most 16777216, and the pixel ratio is 0 or more and finite.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT,
 * RKUI_ERROR_INVALID_STRUCT_SIZE or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_set_viewport(rkui_context* context, const rkui_viewport* viewport);

/* ------------------------------------------------------------------------
 * Frame
 * ------------------------------------------------------------------------ */

/** @brief The shader kind that a draw command needs. */
typedef uint32_t rkui_material;
enum {
    /** @brief Fill with the vertex color. The command has no texture. */
    RKUI_MATERIAL_SOLID = 0,
    /**
     * @brief Glyphs of text from a glyph atlas: an RKUI_TEXTURE_FORMAT_R8
     * texture of signed distance fields.
     *
     * The texture of the command is the atlas page, and u and v of each
     * vertex point into it. Sample it with linear filtering. The value d is
     * 0.5 at the edge of a glyph, and higher inside. The distance from the
     * edge to 0 or 1 is 6 pixels of the atlas, where a glyph is 48 px per em.
     * A reference shader takes w = fwidth(d) (the change of d over one screen
     * pixel), gets the coverage clamp((d - 0.5) / w + 0.5, 0, 1), corrects it
     * for the text color as for RKUI_MATERIAL_GLYPH_COVERAGE, and gives the
     * vertex color with its alpha multiplied by the result. See
     * backends/sdl3_gpu/shaders/glyph.frag.
     */
    RKUI_MATERIAL_GLYPH = 1,
    /**
     * @brief Glyphs of small text from a glyph atlas: an
     * RKUI_TEXTURE_FORMAT_R8 texture of coverage images at the size of
     * device pixels.
     *
     * The texture of the command is the atlas page, and u and v of each
     * vertex point into it. Each quad covers whole device pixels, one pixel
     * of the atlas for each, so linear and nearest filtering give the same
     * values. The value c is the part of the pixel inside the glyph, from 0
     * to 1. A reference shader corrects c for the luminance of the text
     * color, as Chrome does (contrast 0.2, gamma 1.2), and gives the vertex
     * color with its alpha multiplied by the result. Blending is the normal
     * blending of the color target. See
     * backends/sdl3_gpu/shaders/glyph_coverage.frag and
     * docs/adr/0004-coverage-glyphs-for-small-text.md.
     */
    RKUI_MATERIAL_GLYPH_COVERAGE = 2,
    /**
     * @brief An image: an RKUI_TEXTURE_FORMAT_RGBA8 texture, which fills the
     * shape of the material data of the command.
     *
     * The u and v of each vertex are the position in the local space of the
     * command, in px (see rkui_material_data). The geometry of the material
     * data is the rectangle of one copy of the image in that space: x, y,
     * width and height. With RKUI_MATERIAL_FLAG_REPEAT_X or
     * RKUI_MATERIAL_FLAG_REPEAT_Y, the copies repeat on that axis. A
     * reference shader samples the texture with linear filtering, multiplies
     * it by the vertex color, and multiplies the alpha by the coverage of the
     * shape. See backends/sdl3_gpu/shaders/textured.frag.
     */
    RKUI_MATERIAL_TEXTURED = 3,
    /**
     * @brief A box with round corners and a border: the vertex color fills
     * the shape of the material data, and the border colors fill the border.
     *
     * The u and v of each vertex are the position in the local space of the
     * command, in px. The border is the part of the shape that is not in the
     * inner shape: the shape made smaller by the border width of each side,
     * with radii made smaller in the same way. The border color of each side
     * goes over the vertex color, with normal blending. See
     * backends/sdl3_gpu/shaders/rounded_box.frag.
     */
    RKUI_MATERIAL_ROUNDED_BOX = 4,
    /**
     * @brief A box shadow: the shape of the material data, blurred with a
     * Gaussian blur, in the vertex color.
     *
     * The u and v of each vertex are the position in the local space of the
     * command, in px. `blur` is the standard deviation of the blur in px.
     * With RKUI_MATERIAL_FLAG_INSET, the shadow is inside the clip and
     * outside the shape. Else it is outside the clip. See
     * backends/sdl3_gpu/shaders/shadow.frag.
     */
    RKUI_MATERIAL_SHADOW = 5,
    /**
     * @brief A linear or radial gradient, which fills the shape of the
     * material data.
     *
     * The u and v of each vertex are the position in the local space of the
     * command, in px. The stops are `stop_count` items of
     * rkui_draw_list.gradient_stops from `first_stop`. Without
     * RKUI_MATERIAL_FLAG_RADIAL, the geometry is the start point and the end
     * point of the gradient line (offset 0 and 1). With it, the geometry is
     * the center and the horizontal and vertical radius of the ending shape
     * (offset 1). A reference shader interpolates the colors of the stops
     * with premultiplied alpha, and multiplies the alpha by the alpha of the
     * vertex color and the coverage of the shape. See
     * backends/sdl3_gpu/shaders/gradient.frag.
     */
    RKUI_MATERIAL_GRADIENT = 6,
    /**
     * @brief A nine-slice image: an RKUI_TEXTURE_FORMAT_RGBA8 texture in
     * nine parts, which fills the shape of the material data.
     *
     * The u and v of each vertex are the position in the local space of the
     * command, in px. `slice` gives the insets of the four sides of the
     * image in texture coordinates (top, right, bottom, left), and
     * `slice_widths` gives the size of the same sides in px. The corners keep
     * their size, the sides stretch on one axis, and the center stretches on
     * both axes. A reference shader multiplies the texture by the vertex
     * color. See backends/sdl3_gpu/shaders/nine_slice.frag.
     */
    RKUI_MATERIAL_NINE_SLICE = 7,
    /**
     * @brief The picture of an opacity group (see rkui_draw_group). A draw
     * list has it only when rkui_context_desc.group_memory_limit is not 0.
     *
     * `texture` of the command is not a texture handle: it is the index of
     * the group in rkui_draw_list.groups plus 1. The commands of the content
     * of the group come right after this command.
     *
     * Draw it as RKUI_MATERIAL_TEXTURED, with the picture as the texture. The
     * vertex color is white, and its alpha is the opacity of the group. The
     * geometry of the material data is the rectangle of the picture in px, the
     * same as the bounds of the group. When the picture of the renderer is
     * larger than the bounds, give the width and the height of the full
     * picture in px to the shader.
     */
    RKUI_MATERIAL_GROUP = 8
};

/** @brief The options of a draw command, in rkui_material_data.flags. */
typedef uint32_t rkui_material_flags;
enum {
    /** @brief RKUI_MATERIAL_SHADOW: the shadow is inside the clip. */
    RKUI_MATERIAL_FLAG_INSET = 1,
    /** @brief RKUI_MATERIAL_GRADIENT: a radial gradient, not a linear one. */
    RKUI_MATERIAL_FLAG_RADIAL = 2,
    /** @brief RKUI_MATERIAL_TEXTURED: the image repeats horizontally. */
    RKUI_MATERIAL_FLAG_REPEAT_X = 4,
    /** @brief RKUI_MATERIAL_TEXTURED: the image repeats vertically. */
    RKUI_MATERIAL_FLAG_REPEAT_Y = 8
};

/**
 * @brief One vertex of the draw list.
 *
 * Positions are in pixels: x goes right and y goes down from the top left
 * corner of the screen. The color is red, green, blue and alpha in this
 * order, with alpha not premultiplied.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_vertex {
    /** @brief The horizontal position in pixels. */
    float x;
    /** @brief The vertical position in pixels. */
    float y;
    /**
     * @brief The horizontal texture coordinate, from 0 to 1, for
     * RKUI_MATERIAL_GLYPH and RKUI_MATERIAL_GLYPH_COVERAGE. For the materials
     * with material data, the horizontal position in the local space of the
     * command, in px. RKUI_MATERIAL_SOLID does not use it.
     */
    float u;
    /** @brief The same as u, for the vertical direction. */
    float v;
    /** @brief Red, green, blue and alpha, from 0 to 255. */
    uint8_t color[4];
} rkui_vertex;

/**
 * @brief One draw call: a range of indices with one material, texture and
 * scissor rectangle.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_draw_command {
    /** @brief The shader kind, for example RKUI_MATERIAL_SOLID. */
    rkui_material material;
    /** @brief 1: clip to `scissor`. 0: no clip, and `scissor` is zero. */
    uint32_t use_scissor;
    /** @brief The texture of the host, or 0 for no texture. */
    uint64_t texture;
    /** @brief The clip rectangle, when use_scissor is 1. */
    rkui_rect scissor;
    /** @brief The first index of the command in the index array. */
    uint32_t index_offset;
    /** @brief The number of indices: 3 for each triangle. */
    uint32_t index_count;
    /** @brief The number to add to each index of the command. */
    uint32_t vertex_offset;
} rkui_draw_command;

/**
 * @brief A rectangle with round corners, in the local space of a draw
 * command.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_rounded_rect {
    /** @brief The rectangle. */
    rkui_rect rect;
    /**
     * @brief The horizontal and the vertical radius of each corner, in px:
     * top left, top right, bottom right and bottom left. A radius of 0 gives
     * a square corner.
     */
    float radii[8];
} rkui_rounded_rect;

/**
 * @brief One color stop of a gradient.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_gradient_stop {
    /**
     * @brief The place of the stop on the gradient line: 0 at the start and 1
     * at the end. The offsets of the stops of a gradient do not go down. An
     * offset can be below 0 or above 1.
     */
    float offset;
    /** @brief Red, green, blue and alpha, from 0 to 255, not premultiplied. */
    uint8_t color[4];
} rkui_gradient_stop;

/**
 * @brief The data that the shader of a draw command needs, other than the
 * vertices and the texture.
 *
 * The draw list has one for each command. The materials RKUI_MATERIAL_SOLID,
 * RKUI_MATERIAL_GLYPH and RKUI_MATERIAL_GLYPH_COVERAGE use none of it, and
 * their data is zero. For the other materials, the u and v of each vertex are
 * the position of the vertex in the local space of the command, in px. The
 * library moves the x and y of the vertices by the CSS transforms, but not u
 * and v, so the shapes stay in local space. With no transform, the local
 * space is the same as the space of x and y.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_material_data {
    /** @brief The shape that the command fills. */
    rkui_rounded_rect shape;
    /** @brief RKUI_MATERIAL_SHADOW: the box of the shadow. */
    rkui_rounded_rect clip;
    /**
     * @brief RKUI_MATERIAL_ROUNDED_BOX: the border width of each side in px:
     * top, right, bottom and left.
     */
    float border_widths[4];
    /**
     * @brief RKUI_MATERIAL_ROUNDED_BOX: the border color of each side: top,
     * right, bottom and left. Each is red, green, blue and alpha, from 0 to
     * 255, not premultiplied.
     */
    uint8_t border_colors[4][4];
    /** @brief RKUI_MATERIAL_SHADOW: the standard deviation of the blur in px. */
    float blur;
    /** @brief A combination of RKUI_MATERIAL_FLAG_INSET and the other flags. */
    rkui_material_flags flags;
    /**
     * @brief RKUI_MATERIAL_GRADIENT: the gradient line or the ending shape.
     * RKUI_MATERIAL_TEXTURED: the rectangle of one copy of the image.
     */
    float geometry[4];
    /**
     * @brief RKUI_MATERIAL_NINE_SLICE: the insets of the sides of the image in
     * texture coordinates: top, right, bottom and left.
     */
    float slice[4];
    /**
     * @brief RKUI_MATERIAL_NINE_SLICE: the size of the sides of the image on
     * the screen in px: top, right, bottom and left.
     */
    float slice_widths[4];
    /** @brief RKUI_MATERIAL_GRADIENT: the index of the first stop. */
    uint32_t first_stop;
    /** @brief RKUI_MATERIAL_GRADIENT: the number of stops, 2 or more. */
    uint32_t stop_count;
} rkui_material_data;

/** @brief The kind of the clip of a draw command, in rkui_command_clip.kind. */
typedef uint32_t rkui_clip_kind;
enum {
    /** @brief No clip other than the scissor rectangle. */
    RKUI_CLIP_NONE = 0,
    /**
     * @brief A rectangle with round corners, which can turn with a
     * transform: the command draws only inside it.
     */
    RKUI_CLIP_ROUNDED_RECT = 1
};

/**
 * @brief The clip of a draw command that a scissor rectangle cannot give:
 * the padding box of an element with overflow other than visible, when it
 * has round corners or a transform that turns it.
 *
 * A reference shader moves the position of the pixel in the draw list
 * (px, not device px) into the space of `shape` with `to_shape`, and
 * multiplies the alpha by the coverage of the shape there, as for the shape
 * of RKUI_MATERIAL_ROUNDED_BOX. The scissor rectangle of the command holds
 * the clip, so a host that does not read the clips gets square corners. When
 * clips nest, the command gets the nearest one, and the others only give the
 * scissor rectangle.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_command_clip {
    /** @brief RKUI_CLIP_NONE or RKUI_CLIP_ROUNDED_RECT. */
    rkui_clip_kind kind;
    /** @brief The clip shape, in its own space. */
    rkui_rounded_rect shape;
    /**
     * @brief The 2D matrix from draw list px to the space of the shape: x' =
     * m[0] x + m[2] y + m[4] and y' = m[1] x + m[3] y + m[5].
     */
    float to_shape[6];
} rkui_command_clip;

/**
 * @brief An opacity group: commands that a renderer draws into a picture of
 * their own, so that they fade as one.
 *
 * Before the renderer draws the draw list, it draws the picture of each group,
 * in the order of the array: a group comes after the groups in it. The picture
 * starts with all pixels 0 and has the size of `bounds` in device pixels. The
 * content of the group is `command_count` commands after `command`. Then the
 * command `command` (RKUI_MATERIAL_GROUP) draws the picture. After it, the
 * renderer skips the content: it goes on with the command
 * `command` + 1 + `command_count`. This is also true in the picture of a
 * group that has other groups in it.
 *
 * With `changed` 0, the pictures are the same as in the last frame.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_draw_group {
    /**
     * @brief The rectangle of the picture in px. Its edges are on whole device
     * pixels, and it is in the viewport.
     */
    rkui_rect bounds;
    /** @brief The index of the command that draws the picture. */
    uint32_t command;
    /** @brief The number of commands of the content, with the groups in it. */
    uint32_t command_count;
} rkui_draw_group;

/**
 * @brief The draw list of a frame: flat arrays that a host can copy to GPU
 * buffers with no change.
 *
 * Set all fields to zero first, then set struct_size to
 * sizeof(rkui_draw_list). The arrays belong to the context. They stay valid
 * until the next call to rkui_update, rkui_document_load,
 * rkui_document_unload or rkui_context_destroy.
 */
typedef struct rkui_draw_list {
    /** @brief The size of this struct in the header of the host. */
    uint32_t struct_size;
    /**
     * @brief 1 when the library made a new draw list after the last call to
     * rkui_render, else 0. With 0, the draw list is the same as the last one,
     * and a host can skip the upload.
     */
    uint32_t changed;
    /** @brief The vertices. */
    const rkui_vertex* vertices;
    /** @brief The number of vertices. */
    uint32_t vertex_count;
    /** @brief The size of each index: 2 (uint16_t) or 4 (uint32_t). */
    uint32_t index_size;
    /** @brief The indices: triangles, 3 indices each. */
    const void* indices;
    /** @brief The number of indices. */
    uint32_t index_count;
    /** @brief The draw commands, in the order to draw them. */
    const rkui_draw_command* commands;
    /** @brief The number of draw commands. */
    uint32_t command_count;
    /**
     * @brief The material data of the commands: command_count items, one for
     * each command, in the same order.
     */
    const rkui_material_data* material_data;
    /** @brief The stops of the gradients of RKUI_MATERIAL_GRADIENT commands. */
    const rkui_gradient_stop* gradient_stops;
    /** @brief The number of gradient stops. */
    uint32_t gradient_stop_count;
    /**
     * @brief The clips of the commands: command_count items, one for each
     * command, in the same order. Most are RKUI_CLIP_NONE.
     */
    const rkui_command_clip* clips;
    /**
     * @brief The opacity groups. None when rkui_context_desc.group_memory_limit
     * is 0.
     */
    const rkui_draw_group* groups;
    /** @brief The number of opacity groups. */
    uint32_t group_count;
} rkui_draw_list;

/**
 * @brief Moves the frame forward: applies the changes to the documents and
 * makes the next draw list.
 *
 * The library has no clock. The host gives the time of the frame, so that it
 * controls game time and pause. The CSS animations of a new document start in
 * its first update, at their time 0.
 *
 * @param context The context.
 * @param delta_time The time since the last update in seconds: finite and
 * not negative.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT, RKUI_ERROR_OUT_OF_MEMORY or
 * RKUI_ERROR_BUSY. After RKUI_ERROR_OUT_OF_MEMORY, the draw list is empty
 * until an update works: the next update tries again.
 */
RKUI_API rkui_result rkui_update(rkui_context* context, float delta_time);

/**
 * @brief Gives the draw list that the last rkui_update made.
 *
 * @param context The context.
 * @param out_draw_list Gets the draw list. The host sets its struct_size
 * first.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or
 * RKUI_ERROR_INVALID_STRUCT_SIZE.
 */
RKUI_API rkui_result rkui_render(rkui_context* context, rkui_draw_list* out_draw_list);

/* ------------------------------------------------------------------------
 * Input
 * ------------------------------------------------------------------------ */

/** @brief A button of the pointer, for example a mouse button. */
typedef uint32_t rkui_pointer_button_id;
enum {
    /** @brief The main button, for example the left mouse button. Only it clicks. */
    RKUI_POINTER_BUTTON_PRIMARY = 0,
    /** @brief The second button, for example the right mouse button. */
    RKUI_POINTER_BUTTON_SECONDARY = 1,
    /** @brief The middle button, for example a press on the mouse wheel. */
    RKUI_POINTER_BUTTON_MIDDLE = 2
};

/**
 * @brief Tells the context that the pointer moved.
 *
 * The library finds the element under the pointer with the boxes of the last
 * rkui_update. It tries the document that was loaded last first, because it
 * is drawn over the others. The element and its parents get the :hover style
 * at the next rkui_update.
 *
 * @param context The context.
 * @param x The horizontal position in CSS px, from the left edge of the
 * viewport. It must be finite.
 * @param y The vertical position in CSS px, from the top edge of the
 * viewport. It must be finite.
 * @param out_used Gets 1 when the UI used the event, else 0. The UI uses it
 * when the pointer is over an element that is not html or body, or when a
 * press started on such an element. Then the host does not give the event to
 * the game. It can be null.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_pointer_move(rkui_context* context, float x, float y, uint32_t* out_used);

/**
 * @brief Tells the context that a button of the pointer was pressed or
 * released, at the place of the last rkui_pointer_move.
 *
 * As in a browser, a press of each button gives the :active style to the
 * element under the pointer and its parents, also when the pointer moves
 * away, and a release takes it away. A press and a release of
 * RKUI_POINTER_BUTTON_PRIMARY make a click (see rkui_register_function),
 * but not when another button is pressed between them. A second press of a
 * button that is held already does nothing.
 *
 * The press of RKUI_POINTER_BUTTON_PRIMARY gives RKUI_EVENT_PRESS, and its
 * release gives RKUI_EVENT_RELEASE to the same element, then the click. The
 * library knows only the releases that the host sends: when the window loses
 * the input while a button is held, send the release of that button.
 *
 * @param context The context.
 * @param button The button, for example RKUI_POINTER_BUTTON_PRIMARY.
 * @param pressed 1 for a press, 0 for a release.
 * @param out_used Gets 1 when the UI used the event, else 0 (see
 * rkui_pointer_move). It can be null.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_pointer_button(rkui_context* context, rkui_pointer_button_id button,
                                         uint32_t pressed, uint32_t* out_used);

/**
 * @brief Tells the context that the pointer left the viewport, for example
 * when the mouse left the window. No element has the :hover style after the
 * next rkui_update.
 *
 * @param context The context.
 * @param out_used Gets 1 when the pointer was over an element that the UI
 * used before it left, or when a press that started on such an element is
 * held (see rkui_pointer_move), else 0. It can be null.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_pointer_leave(rkui_context* context, uint32_t* out_used);

/**
 * @brief Gives the library a turn of the mouse wheel, or a move of a stick or
 * a touch pad that scrolls.
 *
 * The scroll container under the pointer, or the nearest one around it that
 * can still move in the direction of the deltas, scrolls by the deltas, as in
 * Chrome. When the pointer is not in the viewport (after rkui_pointer_leave),
 * the scroll containers around the focused element scroll. Only an axis with
 * overflow scroll or auto scrolls: overflow hidden clips but does not scroll.
 * The new offset shows at the next rkui_update.
 *
 * @param context The context.
 * @param x_delta How far the content moves to the left, in CSS px. A
 * negative value moves it to the right.
 * @param y_delta How far the content moves up, in CSS px. A host gives a
 * positive value when the player turns the wheel toward them.
 * @param out_used Gets 1 when a scroll container scrolled, else 0.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for a delta that is
 * not finite) or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_pointer_wheel(rkui_context* context, float x_delta, float y_delta,
                                        uint32_t* out_used);

/** @brief A direction of keyboard and gamepad navigation. */
typedef uint32_t rkui_nav_direction;
enum {
    /** @brief Up, for example the up arrow key or up on the d-pad. */
    RKUI_NAV_UP = 0,
    /** @brief Down. */
    RKUI_NAV_DOWN = 1,
    /** @brief Left. */
    RKUI_NAV_LEFT = 2,
    /** @brief Right. */
    RKUI_NAV_RIGHT = 3,
    /** @brief The next element in focus order, for example the Tab key. */
    RKUI_NAV_NEXT = 4,
    /** @brief The previous element in focus order, for example Shift+Tab. */
    RKUI_NAV_PREVIOUS = 5
};

/**
 * @brief Moves the focus, for example when the player pushes the d-pad.
 *
 * Only one element of the context has the focus. It gets the :focus style
 * at the next rkui_update. An enabled button and an element with a tabindex
 * attribute can get the focus. Navigation skips an element with
 * tabindex="-1", a disabled button and an element with no box. Spatial
 * navigation also skips html and body, as Chrome does.
 *
 * RKUI_NAV_UP, RKUI_NAV_DOWN, RKUI_NAV_LEFT and RKUI_NAV_RIGHT use spatial
 * navigation, as Chrome does with spatial navigation on: the focus moves to
 * the nearest element in that direction in the document of the focused
 * element, with the boxes of the last rkui_update. The properties
 * -rk-nav-up, -rk-nav-down, -rk-nav-left and -rk-nav-right of the focused
 * element can name the element with `#id`; the focus then moves to that
 * element when it can get the focus. When no element has the focus, the
 * focus goes to the first element from the other edge of the viewport, in
 * the document that was loaded last first. When no element is in the
 * direction, the focus does not move.
 *
 * RKUI_NAV_NEXT and RKUI_NAV_PREVIOUS use the focus order of a browser:
 * first the elements with a positive tabindex from the smallest value, then
 * the other elements in document order. After the last element, the first
 * element comes again.
 *
 * @param context The context.
 * @param direction The direction, for example RKUI_NAV_DOWN.
 * @param out_used Gets 1 when the focus moved, else 0. When the UI did not
 * use the event, the game can use it. It can be null.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_navigate(rkui_context* context, rkui_nav_direction direction,
                                   uint32_t* out_used);

/**
 * @brief Tells the context that the accept button was pressed or released,
 * for example A on a gamepad, or Enter or Space on a keyboard.
 *
 * A press gives the :active style to the focused element only, as Space
 * does in a browser. A release takes it away and clicks the element, as a
 * click with the pointer does (see rkui_register_function). A focus move or
 * a press of a pointer button before the release stops the click: then
 * :active goes away at once, and the release does not click.
 *
 * The press gives RKUI_EVENT_PRESS to the focused element, and the release
 * gives RKUI_EVENT_RELEASE to the same element, also when the click was
 * stopped, then the click. A second press with no release between them, for
 * example a key repeat, does nothing. A press on a text input gives none of
 * these events, because Space is text there.
 *
 * @param context The context.
 * @param pressed 1 for a press, 0 for a release.
 * @param out_used Gets 1 when an element had the focus at the press, for
 * the press and for its release, else 0. It can be null.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_accept(rkui_context* context, uint32_t pressed, uint32_t* out_used);

/**
 * @brief Tells the context that the back button was pressed, for example B
 * on a gamepad or Escape on a keyboard.
 *
 * The library calls the function of the `data-on-back` attribute of the
 * focused element, or of its nearest parent with the attribute. With no
 * focus, it starts at the body of the document that was loaded last, or,
 * when the document has no body, at its top-level elements in order. The
 * attribute has the same form as `data-on-click`.
 *
 * @param context The context.
 * @param out_used Gets 1 when an element with `data-on-back` or a back
 * listener (see rkui_element_add_listener) got the event, else 0. With 0,
 * the game can do its own back action, for example open the pause menu. It
 * can be null.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_back(rkui_context* context, uint32_t* out_used);

/** @brief A key that edits the text of a focused text input. */
typedef uint32_t rkui_key_id;
enum {
    /** @brief Removes the character before the caret. */
    RKUI_KEY_BACKSPACE = 0,
    /** @brief Removes the character after the caret. */
    RKUI_KEY_DELETE = 1,
    /** @brief Moves the caret one character to the left. */
    RKUI_KEY_LEFT = 2,
    /** @brief Moves the caret one character to the right. */
    RKUI_KEY_RIGHT = 3,
    /** @brief Moves the caret to the start of the text. */
    RKUI_KEY_HOME = 4,
    /** @brief Moves the caret to the end of the text. */
    RKUI_KEY_END = 5,
    /**
     * @brief Ends the change of the text: gives change when the text changed
     * after the last change event, as Enter does in a browser.
     */
    RKUI_KEY_ENTER = 6
};

/**
 * @brief Tells the context that a key that edits text was pressed, for
 * example Backspace on a keyboard. Send each press, also a key repeat.
 *
 * Only a focused text input uses the keys. Send a key to this function
 * first, and send it to rkui_navigate or rkui_accept only when the UI did
 * not use it, so that the arrow keys move the caret in a text input and the
 * focus elsewhere.
 *
 * @param context The context.
 * @param key The key, for example RKUI_KEY_BACKSPACE.
 * @param out_used Gets 1 when a focused text input used the key, else 0. It
 * can be null.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_key(rkui_context* context, rkui_key_id key, uint32_t* out_used);

/**
 * @brief Gives typed text to the focused text input, for example the text
 * of a text input event of SDL.
 *
 * The text goes in at the caret. A new line or another control character
 * in the text does not go in. A password input (`type="password"`) shows a
 * bullet for each character, or `*` when its font has no bullet.
 *
 * @param context The context.
 * @param text The text (UTF-8). It can be null when `text_length` is 0.
 * @param text_length The length of `text` in bytes.
 * @param out_used Gets 1 when a focused text input got the text, else 0. It
 * can be null.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for text that is not
 * valid UTF-8) or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_text_input(rkui_context* context, const char* text, size_t text_length,
                                     uint32_t* out_used);

/**
 * @brief Gives the element that has the focus.
 *
 * @param context The context.
 * @param out_element Gets the element, or 0 when no element has the focus.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT.
 */
RKUI_API rkui_result rkui_get_focus(rkui_context* context, rkui_element* out_element);

/**
 * @brief Gives the focus to an element, for example to the first button of
 * a screen that opens.
 *
 * The element must be able to get the focus: an enabled button or an
 * element with a tabindex attribute (also tabindex="-1"), with a box in the
 * last rkui_update.
 *
 * @param context The context.
 * @param element The element, or 0 to take the focus away from all
 * elements.
 * @return RKUI_OK, RKUI_ERROR_INVALID_ARGUMENT when the element cannot get the
 * focus (the focus does not change), or RKUI_ERROR_INVALID_HANDLE when the
 * handle is not an element of a loaded document, or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_set_focus(rkui_context* context, rkui_element element);

/* ------------------------------------------------------------------------
 * Functions
 * ------------------------------------------------------------------------ */

/** @brief The type of a value. */
typedef uint32_t rkui_value_type;
enum {
    /** @brief A number, in the field `number`. */
    RKUI_VALUE_NUMBER = 0,
    /** @brief A text, in the fields `string` and `string_length`. */
    RKUI_VALUE_STRING = 1,
    /** @brief true or false, in the field `boolean`. */
    RKUI_VALUE_BOOLEAN = 2
};

/**
 * @brief A value that the UI gives to the host, for example an argument of a
 * function. Only the field of its type has a meaning; the other fields are
 * zero.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_value {
    /** @brief The type of the value, for example RKUI_VALUE_NUMBER. */
    rkui_value_type type;
    /** @brief For RKUI_VALUE_BOOLEAN: 1 for true, 0 for false. */
    uint32_t boolean;
    /** @brief For RKUI_VALUE_NUMBER: the number. */
    double number;
    /** @brief For RKUI_VALUE_STRING: the text (UTF-8, no zero). */
    const char* string;
    /** @brief For RKUI_VALUE_STRING: the length of `string` in bytes. */
    size_t string_length;
} rkui_value;

/**
 * @brief A call of a host function from the UI, for example from the
 * `data-on-click` attribute of an element.
 *
 * The library makes this struct and sets struct_size. A host reads only the
 * fields that struct_size covers. The text and the arguments are valid only
 * during the call to the function.
 */
typedef struct rkui_call {
    /** @brief The size of this struct in the library. */
    uint32_t struct_size;
    /** @brief The number of items in `arguments`. */
    uint32_t argument_count;
    /** @brief The name of the function (UTF-8, no zero). */
    const char* name;
    /** @brief The length of `name` in bytes. */
    size_t name_length;
    /** @brief The arguments, in the order of the call. */
    const rkui_value* arguments;
    /** @brief The document of the element. */
    rkui_document document;
    /**
     * @brief The element with the attribute or the text that called the
     * function. For a call in a binding of a data-for copy, it is 0, because
     * the library makes the copy during the update.
     */
    rkui_element element;
    /**
     * @brief The result of the function, for a call in a binding expression,
     * for example `{{format_time(seconds)}}`. The library sets it to false
     * before the call, and the function can write another value. The library
     * copies a text result right after the function returns, so the text
     * must stay valid after the return, until the next call of the function:
     * for example memory of the host, not a local array of the function.
     */
    rkui_value* result;
} rkui_call;

/**
 * @brief A host function that the UI can call by its name.
 *
 * For an event, for example a click, the library calls it during the input
 * call that causes it, for example rkui_pointer_button, after the library has
 * applied all other effects of the event. Then the function can call each
 * function of the library with the same context, also rkui_document_unload,
 * but not rkui_context_destroy.
 *
 * For a call in a binding expression, the library calls it during
 * rkui_update (and rkui_document_load) at each update, because the library
 * cannot know when its result changes. For a call in an argument of a
 * `data-on-EVENT` attribute, the library calls it during the input
 * call, before the function of the attribute. Then the function can only
 * read: the functions that change the context return RKUI_ERROR_BUSY.
 *
 * @param user_data The value from rkui_register_function.
 * @param call The name, the arguments and the element of the call.
 */
typedef void (*rkui_function)(void* user_data, const rkui_call* call);

/**
 * @brief Registers a host function by its name, for all documents of the
 * context.
 *
 * An element with `data-on-click="name(arguments)"` calls the function with
 * that name when the player clicks it or an element in it. Each argument is
 * an expression, as in a binding (see rkui_model_create), that the library
 * reads at the click, with the values of the last update. When no function
 * has the name, the click gives an error to the diagnostic callback. On html
 * and body, the attribute gives a warning at load and does nothing, because
 * the UI does not use the pointer there. `data-on-press` and
 * `data-on-release` have the same rules, for the press and the release of
 * the button (see RKUI_EVENT_PRESS and RKUI_EVENT_RELEASE): use
 * `data-on-press` for an action that must not wait for the release.
 * `data-on-input` and `data-on-change` work in the same way for the changes
 * of form controls (see RKUI_EVENT_INPUT and RKUI_EVENT_CHANGE),
 * `data-on-back` for the back button (see rkui_back), and
 * `data-on-animationend` for the end of a CSS animation (see
 * RKUI_EVENT_ANIMATION_END). A `data-on-` attribute with another name gives
 * a warning at load and does nothing.
 *
 * A click, a press or a release in a disabled form control calls no
 * function. One release still comes: the one of a press from before the
 * control was disabled.
 *
 * @param context The context.
 * @param name The name (UTF-8). The comparison depends on case.
 * @param name_length The length of `name` in bytes. It is not 0.
 * @param function The function. A function with the same name before is
 * replaced. Null removes the function with the name.
 * @param user_data A value that the library gives back to the function.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT, RKUI_ERROR_OUT_OF_MEMORY
 * or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_register_function(rkui_context* context, const char* name,
                                            size_t name_length, rkui_function function,
                                            void* user_data);

/* ------------------------------------------------------------------------
 * Event listeners
 * ------------------------------------------------------------------------ */

/** @brief The kind of an event for a listener. */
typedef uint32_t rkui_event_type;
enum {
    /**
     * @brief A click with the pointer or the accept button, on the element
     * that `data-on-click` gets.
     */
    RKUI_EVENT_CLICK = 0,
    /** @brief The back button, on the element that `data-on-back` gets. */
    RKUI_EVENT_BACK = 1,
    /** @brief The element got the focus. */
    RKUI_EVENT_FOCUS = 2,
    /** @brief The element lost the focus. */
    RKUI_EVENT_BLUR = 3,
    /**
     * @brief The player changed the value of a form control, on the element
     * that `data-on-input` gets: each toggle, each step of a range, each
     * change of a text. A bound value has the new value already.
     */
    RKUI_EVENT_INPUT = 4,
    /**
     * @brief The player ended a change of the value of a form control, on
     * the element that `data-on-change` gets, as in a browser: a toggle, the
     * release of a range, a key step of a range, and Enter or the loss of
     * the focus after a change of a text input.
     */
    RKUI_EVENT_CHANGE = 5,
    /**
     * @brief A CSS transition of the element came to its end, as
     * transitionend in a browser. rkui_event.property_name and
     * rkui_event.elapsed_time tell which one. A transition that stops before
     * its end gives no event.
     */
    RKUI_EVENT_TRANSITION_END = 6,
    /**
     * @brief A CSS animation of the element came to its end, as animationend
     * in a browser. `data-on-animationend` gets the same event.
     * rkui_event.animation_name and rkui_event.elapsed_time tell which one.
     * An animation that stops before its end, and an endless one, give no
     * event.
     */
    RKUI_EVENT_ANIMATION_END = 7,
    /**
     * @brief The player pressed the primary pointer button or the accept
     * button on the element, as pointerdown in a browser. `data-on-press`
     * gets the same event. Only a new press gives it, not a key repeat. A
     * press in a disabled form control gives no press and no release event.
     */
    RKUI_EVENT_PRESS = 8,
    /**
     * @brief The player released the button of an RKUI_EVENT_PRESS, before
     * the click of the same release. `data-on-release` gets the same event.
     * The target is always the pressed element, also when the pointer or the
     * focus left it, unlike pointerup in a browser. An element that is gone
     * gets no release (see rkui_element_add_listener).
     */
    RKUI_EVENT_RELEASE = 9
};

/**
 * @brief A listener of an element: a function that the library calls for
 * events of the element and of the elements in it.
 *
 * A handle with a generation count, as rkui_document. Zero is never a valid
 * handle. A listener goes with its element: when its document unloads, or
 * when rkui_element_set_text removes the element.
 */
typedef uint64_t rkui_listener;

/**
 * @brief An event that the library gives to a listener.
 *
 * The library makes this struct and sets struct_size. A host reads only the
 * fields that struct_size covers. The struct is valid only during the call
 * to the listener.
 */
typedef struct rkui_event {
    /** @brief The size of this struct in the library. */
    uint32_t struct_size;
    /** @brief The kind of the event, for example RKUI_EVENT_CLICK. */
    rkui_event_type type;
    /** @brief The document of the elements. */
    rkui_document document;
    /**
     * @brief The element of the event, for example the clicked element. It
     * can be an element in the listener's element, also in a data-for copy.
     */
    rkui_element target;
    /** @brief The element of the listener. */
    rkui_element current_element;
    /**
     * @brief For RKUI_EVENT_TRANSITION_END: the name of the property of the
     * transition (UTF-8), for example "background-color". Null for the
     * other events.
     */
    const char* property_name;
    /** @brief The length of `property_name` in bytes. */
    size_t property_name_length;
    /**
     * @brief For RKUI_EVENT_TRANSITION_END: the duration of the transition
     * in seconds, as transitionend.elapsedTime. For RKUI_EVENT_ANIMATION_END:
     * the duration of all iterations of the animation in seconds, as
     * animationend.elapsedTime. 0 for the other events.
     */
    float elapsed_time;
    /**
     * @brief For RKUI_EVENT_ANIMATION_END: the name of the `@keyframes` rule
     * of the animation (UTF-8). Null for the other events.
     */
    const char* animation_name;
    /** @brief The length of `animation_name` in bytes. */
    size_t animation_name_length;
} rkui_event;

/**
 * @brief A host function for events of an element.
 *
 * @param user_data The value from rkui_element_add_listener.
 * @param event The event.
 */
typedef void (*rkui_listener_function)(void* user_data, const rkui_event* event);

/**
 * @brief Adds a listener to an element, as addEventListener does in a
 * browser.
 *
 * All events go up from their target to the root: the library calls the
 * listeners of the target, then of its parent, and so on, each in the order
 * of their adds. Click, press, release, back, input, change and animation end
 * listeners run before the function of the `data-on-EVENT` attribute of the
 * event. The library calls a listener during the call that causes the event,
 * after it has applied all other effects of the call: rkui_pointer_button and
 * rkui_accept (press, release and click), rkui_back (back), rkui_navigate,
 * rkui_pointer_button and rkui_set_focus (focus and blur), rkui_update, when
 * the focused element cannot keep the focus (blur) and when a transition or
 * an animation comes to its end (transition end and animation end), and the
 * input calls that change form controls (input and change). A toggle of a
 * checkbox gives click, then input, then change. Then the listener can call
 * each function of the library with the same context, but not
 * rkui_context_destroy. A listener that another listener adds during an event
 * gets only the next events. When the host allocator has no memory for a
 * focus or blur event, the listeners do not get that event. When it has no
 * memory for a transition end or animation end event, rkui_update gives
 * RKUI_ERROR_OUT_OF_MEMORY and the next update gives the event. The animation
 * end events come before the update shows the changes of the data models: a
 * change of a model in the listener shows in the same update.
 *
 * Each press event gets one release event, when the player releases the
 * button: also when the pointer or the focus left the element, when the
 * control was disabled during the press, and when the click was stopped. The
 * release comes before the click. A range gives input before the press, and
 * change before the release. When the pressed element is gone at the release,
 * there is no release and no click. An element in a data-for copy is gone
 * when a list around it changed its number of items during the press (items
 * that data-if hides count too), because its place can show another item
 * then. An unload and a reload of the document also take the element away. A
 * change of a data model counts from the next rkui_update.
 *
 * When click, press, release or back listeners change the elements and call
 * rkui_update, the function of the `data-on-EVENT` attribute of the same
 * element still runs. When the element is gone, the function of its nearest
 * parent that is still there runs. An element in a data-for copy is gone when
 * a list around it changes its number of items, because its place can show
 * another item then; when a copy had the function, no function runs.
 * `data-on-animationend` runs only while the element of the event is still
 * there.
 *
 * @param context The context of the element.
 * @param element The element. It is not in a data-for copy: add the
 * listener to a parent of the list.
 * @param type The kind of event, for example RKUI_EVENT_FOCUS.
 * @param function The function. It is not null.
 * @param user_data A value that the library gives back to the function.
 * @param out_listener Gets the new listener on success, and zero on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for an element in a
 * data-for copy), RKUI_ERROR_INVALID_HANDLE, RKUI_ERROR_OUT_OF_MEMORY (also
 * when the context has 65535 listeners) or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_element_add_listener(rkui_context* context, rkui_element element,
                                               rkui_event_type type,
                                               rkui_listener_function function, void* user_data,
                                               rkui_listener* out_listener);

/**
 * @brief Removes a listener. It gets no more events, also when another
 * listener of the same event removes it.
 *
 * @param context The context of the listener.
 * @param listener The listener, or zero. Zero does nothing.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT, RKUI_ERROR_INVALID_HANDLE
 * (also after its element went) or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_listener_remove(rkui_context* context, rkui_listener listener);

/* ------------------------------------------------------------------------
 * Data models
 * ------------------------------------------------------------------------ */

/**
 * @brief A data model of a context: named values of the host that documents
 * show with bindings.
 *
 * An element with `data-model="name"` and the elements in it read the values
 * of the model with that name: `{{name}}` in text and attribute values,
 * `data-if`, `data-for` and `data-class-NAME`. A handle with a generation
 * count, as rkui_document. Zero is never a valid handle.
 */
typedef uint64_t rkui_model;

/** @brief The type of the host value of a binding. */
typedef uint32_t rkui_binding_type;
enum {
    /** @brief An int32_t. */
    RKUI_BINDING_INT32 = 0,
    /** @brief A float. */
    RKUI_BINDING_FLOAT = 1,
    /** @brief A double. */
    RKUI_BINDING_DOUBLE = 2,
    /**
     * @brief One byte, for example a C or C++ bool: 0 is false, all other
     * values are true.
     */
    RKUI_BINDING_BOOLEAN = 3,
    /** @brief UTF-8 text with a zero at the end. */
    RKUI_BINDING_STRING = 4,
    /** @brief A list for `data-for`, with the functions in `list`. */
    RKUI_BINDING_LIST = 5
};

/** @brief Flags of a binding. */
enum {
    /**
     * @brief The library does not read the value at each update. It reads it
     * only at the next update after rkui_model_mark_dirty. Use it for values
     * that change seldom.
     */
    RKUI_BINDING_MANUAL = 1,
    /**
     * @brief The library can write the value: a form control with
     * `data-value` that names it writes the new value when the player
     * changes the control (see rkui_model_bind). Without this flag, the
     * control shows the value, but the player cannot change it.
     */
    RKUI_BINDING_WRITABLE = 2
};

/** @brief The items of a list, during a call to `bind_item`. */
typedef struct rkui_item rkui_item;

/**
 * @brief The functions of a list binding.
 *
 * The library calls them during rkui_update (and rkui_document_load) when it
 * reads the list: first `count`, then `bind_item` once for each item in
 * order. The host gives the values of each item with rkui_item_bind.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_list {
    /** @brief A value that the library gives back to each function. */
    void* user_data;
    /** @brief Gives the number of items now. */
    uint32_t (*count)(void* user_data);
    /**
     * @brief Binds the values of the item at `index` (from 0) with
     * rkui_item_bind. `item` is valid only during the call.
     */
    void (*bind_item)(void* user_data, uint32_t index, rkui_item* item);
} rkui_list;

/**
 * @brief A host value that a model shows.
 *
 * Set all fields to zero first, then set struct_size to sizeof(rkui_binding).
 */
typedef struct rkui_binding {
    /** @brief The size of this struct in the header of the host. */
    uint32_t struct_size;
    /** @brief The type of the value, for example RKUI_BINDING_FLOAT. */
    rkui_binding_type type;
    /** @brief 0, or RKUI_BINDING_MANUAL. */
    uint32_t flags;
    /**
     * @brief The host value, for all types but RKUI_BINDING_LIST. The library
     * reads it during rkui_update. It must stay valid until the binding is
     * removed or replaced, or its model is destroyed.
     */
    const void* data;
    /** @brief The functions of a RKUI_BINDING_LIST. */
    rkui_list list;
    /**
     * @brief The size in bytes of the memory at `data` of a RKUI_BINDING_STRING
     * that has RKUI_BINDING_WRITABLE, with the zero at the end: a text input
     * writes at most capacity - 1 bytes and a zero. A text input that is
     * full takes no more characters. Other bindings do not use it.
     */
    size_t capacity;
} rkui_binding;

/**
 * @brief Makes a data model with a name, for all documents of the context.
 *
 * Bindings in a document read the model of the nearest element with
 * `data-model="name"` around them:
 *
 * - `{{expression}}` in text and in attribute values gives the value of the
 *   expression as text. Numbers have the form of JavaScript, for example "1"
 *   and "0.5", and booleans give "true" and "false".
 * - `disabled="{{expression}}"`, with no other text in the value, disables
 *   the element only while the value is true. With other text, `disabled`
 *   always disables, as in HTML.
 * - `data-if="expression"` keeps the element only when the value is true.
 * - `data-for="item in list"` repeats the element for each item of a list
 *   binding. In it, `item` gives the item itself and `item.name` gives a
 *   value of the item.
 * - `data-class-NAME="expression"` adds the class NAME (in lower case) when
 *   the value is true.
 * - `data-value="name"` on an input element shows the value with the name
 *   in the control: a checkbox is checked when the value is true. When the
 *   player changes the control, the library writes the new value at once,
 *   if the binding has RKUI_BINDING_WRITABLE. The name is not a value of a
 *   data-for item: the library cannot write such a value.
 *
 * In text, write `<` as `&lt;`, as in HTML, for example `{{hp &lt; 10}}`.
 *
 * An expression has names of values (also with dots, for example
 * `audio.volume`), numbers, texts in single or double quotes, true, false,
 * `==`, `!=`, `<`, `<=`, `>`, `>=`, `&&`, `||`, `!`, parentheses and calls of
 * host functions (see rkui_register_function). As in JavaScript, false, 0,
 * NaN and an empty text are false. `==` is true only for values of the same
 * type. `<`, `<=`, `>` and `>=` with a value that is not a number give false
 * and an error.
 *
 * The documents find the model by its name at each update, so a model can
 * come before or after the documents that use it. A name that a binding
 * cannot find gives one error to the diagnostic callback at the update, and
 * the binding gives an empty text, removes its element, makes no copies or
 * adds no class. The error comes again only after the name was found and was
 * then lost again.
 *
 * @param context The context.
 * @param name The name (UTF-8) for `data-model`. The comparison depends on
 * case.
 * @param name_length The length of `name` in bytes. It is not 0.
 * @param out_model Gets the new model on success, and zero on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also when a model has the
 * name already), RKUI_ERROR_OUT_OF_MEMORY or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_model_create(rkui_context* context, const char* name, size_t name_length,
                                       rkui_model* out_model);

/**
 * @brief Destroys a model and its bindings. The elements that use it show no
 * values after the next update.
 *
 * @param context The context of the model.
 * @param model The model, or zero. Zero does nothing.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT, RKUI_ERROR_INVALID_HANDLE
 * or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_model_destroy(rkui_context* context, rkui_model model);

/**
 * @brief Binds a host value to a name of a model, or removes the binding of
 * the name.
 *
 * The library reads the value at each update (or, with RKUI_BINDING_MANUAL,
 * only after rkui_model_mark_dirty). When a value changes, the documents
 * that show it get new text, elements and styles in that update.
 *
 * @param context The context of the model.
 * @param model The model.
 * @param name The name (UTF-8), for example "score" or "audio.volume". The
 * comparison depends on case.
 * @param name_length The length of `name` in bytes. It is not 0.
 * @param binding The binding. A binding with the same name before is
 * replaced. Null removes the binding of the name.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for an unknown type
 * or flag, a null `data`, or a list with a null function),
 * RKUI_ERROR_INVALID_STRUCT_SIZE, RKUI_ERROR_INVALID_HANDLE,
 * RKUI_ERROR_OUT_OF_MEMORY or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_model_bind(rkui_context* context, rkui_model model, const char* name,
                                     size_t name_length, const rkui_binding* binding);

/**
 * @brief Tells the library that a value changed, so that the next update
 * reads it. Use it for bindings with RKUI_BINDING_MANUAL. For other
 * bindings, it does nothing, because the library reads them at each update.
 *
 * @param context The context of the model.
 * @param model The model.
 * @param name The name of the binding (UTF-8). It can be null when
 * `name_length` is 0.
 * @param name_length The length of `name` in bytes. 0 marks all bindings of
 * the model.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for a name with no
 * binding), RKUI_ERROR_INVALID_HANDLE or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_model_mark_dirty(rkui_context* context, rkui_model model,
                                           const char* name, size_t name_length);

/**
 * @brief Binds a value of an item of a list, during the `bind_item` function
 * of the list.
 *
 * @param item The item from `bind_item`.
 * @param name The name of the value in the item (UTF-8), for example "name"
 * for `{{slot.name}}`. An empty name binds the item itself, for example a
 * list of texts for `{{slot}}`.
 * @param name_length The length of `name` in bytes.
 * @param binding The binding. Its type is not RKUI_BINDING_LIST: a list item
 * cannot have a list. The flags have no effect: the library reads all values
 * of a list at each update of the list.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT,
 * RKUI_ERROR_INVALID_STRUCT_SIZE or RKUI_ERROR_OUT_OF_MEMORY.
 */
RKUI_API rkui_result rkui_item_bind(rkui_item* item, const char* name, size_t name_length,
                                    const rkui_binding* binding);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_H */
