/* Giac's BF2GMP backend needs an allocator even during C++ static initialization.
   libbf's bf_context_init zeroes every field except the allocator and opaque data. */
#include <stdlib.h>
#include "libbf.h"

/* Some BF2GMP callers ignore the libbf status. Remember a failed allocation
   until the single-session adapter checks it. Never throw through C frames. */
static int allocation_failed;
int openpicalc_take_bf_failure(void) {
    int failed = allocation_failed;
    allocation_failed = 0;
    return failed;
}

static void *resize(void *opaque, void *ptr, size_t size) {
    (void)opaque;
    if (size == 0) {
        free(ptr);
        return NULL;
    }
    void *next = realloc(ptr, size);
    if (!next) allocation_failed = 1;
    return next;
}

static bf_context_t context = { .realloc_func = resize };
void *bf_ctx_ptr = &context;
