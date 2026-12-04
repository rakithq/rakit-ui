// Calls the heap on purpose, for the self-test of the heap check
// (rakit_add_heap_check in cmake/RakitBuild.cmake).
#include <cstdlib>
#include <new>

void* rakit_heap_check_fixture_malloc(std::size_t size) {
    return std::malloc(size);
}

int* rakit_heap_check_fixture_new() {
    return new int(0);
}
