/* Giac's BF2GMP backend needs an allocator even during C++ static initialization.
   libbf's bf_context_init zeroes every field except the allocator and opaque data. */
#include <stdlib.h>
#include "libbf.h"

static void *resize(void *opaque, void *ptr, size_t size) {
    (void)opaque;
    if (size == 0) {
        free(ptr);
        return NULL;
    }
    return realloc(ptr, size);
}

static bf_context_t context = { .realloc_func = resize };
void *bf_ctx_ptr = &context;
