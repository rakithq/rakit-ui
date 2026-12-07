/*
 * The base module of FreeType (src/base/ftbase.c of the release), with two
 * fixes for the hash functions that the auto-hinter uses:
 *
 * - ft_hash_num_lookup gives NULL for a hash that does not exist. The
 *   auto-hinter of FreeType 2.14.3 (src/autofit/aflatin.c) looks up the
 *   reverse character map of a style with no check. The map is NULL when
 *   FreeType could not make it, for example when the host allocator fails
 *   during the first hinted glyph of a style.
 * - ft_hash_str_free (and ft_hash_num_free, which is the same function)
 *   does nothing for a hash with no table. When the table of a new hash
 *   cannot be allocated, the hash keeps its size, and the release would
 *   read each entry of the missing table.
 *
 * With no fix, an out-of-memory failure during light hinting reads a null
 * pointer. cmake/RakitTextDependencies.cmake builds this file in place of
 * src/base/ftbase.c.
 */
#define ft_hash_num_lookup rakit_ft_hash_num_lookup_unchecked
#define ft_hash_str_free rakit_ft_hash_str_free_unchecked
#include "base/ftbase.c"
#undef ft_hash_num_lookup
#undef ft_hash_str_free

/* The same declarations as in freetype/internal/fthash.h. */
size_t* ft_hash_num_lookup(FT_Int num, FT_Hash hash);

void ft_hash_str_free(FT_Hash hash, FT_Memory memory);

size_t* ft_hash_num_lookup(FT_Int num, FT_Hash hash) {
    return hash == NULL ? NULL : rakit_ft_hash_num_lookup_unchecked(num, hash);
}

void ft_hash_str_free(FT_Hash hash, FT_Memory memory) {
    if (hash != NULL && hash->table != NULL)
        rakit_ft_hash_str_free_unchecked(hash, memory);
}
