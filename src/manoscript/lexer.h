#pragma once

#include "common/arena.h"
#include "defs.h"
#include "common/vector.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *src;
    size_t begin;
    size_t current;
    Vector tokens;
    bool had_error;
    int line;
} LexerState;

LexerState lexer_new(const char *src);
void scan_tokens(LexerState *state);

#ifdef __cplusplus
}
#endif
