#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void *xmalloc(size_t size);
void *xrealloc(void *ptr, size_t size);
void xfree(void *ptr);

#ifdef __cplusplus
}
#endif
