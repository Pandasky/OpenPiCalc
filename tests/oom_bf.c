/* Host fault injection confined to the same C adapter as the production build. */
#include <stdlib.h>

int reject_bf_allocation;
static void *test_realloc(void *ptr, size_t size) {
    if (reject_bf_allocation) {
        reject_bf_allocation = 0;
        return NULL;
    }
    return realloc(ptr, size);
}

#define realloc test_realloc
#include "../ports/esp32p4/bf_runtime.c"
