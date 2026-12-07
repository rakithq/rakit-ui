/*
 * The implementation of the Wuffs PNG decoder and of the modules that it
 * needs (RAKIT_UI_WUFFS_MODULES in cmake/RakitImageDependencies.cmake).
 * src/image/png.cpp uses it through the declarations of the same file.
 */
#include <stdlib.h>

/*
 * Wuffs has helper functions (wuffs_png__decoder__alloc and the others) that
 * get memory from calloc. The library never calls them: it gives Wuffs the
 * memory of the host allocator. The library must not call the C heap, so in
 * the Wuffs code calloc gives null and free does nothing. <stdlib.h> comes
 * first, so that its declarations do not change.
 */
#define calloc(count, size) ((void)(count), (void)(size), (void*)0)
#define free(pointer) ((void)(pointer))

#include "wuffs-v0.3.c"
