// The functions of the page that demo.c calls, for emcc --js-library. They
// change the pointers of C into JavaScript values, and call the `demo` object
// that src/drawing.js gives to the module.
addToLibrary({
    // Gives a copy of the file at `path`, which the caller frees, or 0.
    page_copy_file__deps: ["malloc"],
    page_copy_file: (path, pathLength, outSize) => {
        const bytes = Module["demo"].files.get(UTF8ToString(path, pathLength));
        if (!bytes) {
            return 0;
        }
        // An empty file also needs an address that is not 0.
        const copy = _malloc(bytes.length + 1);
        if (copy) {
            HEAPU8.set(bytes, copy);
            HEAPU32[outSize >> 2] = bytes.length;
        }
        return copy;
    },

    page_report: (isError, file, fileLength, line, column, text, textLength) => {
        Module["demo"].report({
            isError: Boolean(isError),
            file: UTF8ToString(file, fileLength),
            line,
            column,
            text: UTF8ToString(text, textLength),
        });
    },

    page_quit: () => Module["demo"].quit(),
});
