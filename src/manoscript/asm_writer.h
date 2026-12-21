#pragma once

#include <stdio.h>

#include "common/vector.h"

#ifdef __cplusplus
extern "C" {
#endif

void write_asm(Vector instructions, FILE *stream);

#ifdef __cplusplus
}
#endif
