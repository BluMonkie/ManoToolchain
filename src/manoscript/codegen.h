#pragma once

#include "common/arena.h"
#include "ast.h"
#include "common/vector.h"
#include "symbol_map.h"
#include "intrinsics.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    Vector instructions;
    Program *program;
    SymbolMap *symbols;
    Vector temporaries;
    Arena arena;
    IntrinsicEntry intrinsics[INT_COUNT];
    Vector loop_labels;
    const char *fun_label;
    int temp_depth;
    int label_count;
    const char *pending_label;
    bool is_builtin;
    bool debug;
} CodegenState;

CodegenState codegen_new(Program *program, SymbolMap *symbols);
void codegen_free(CodegenState *state);

void emit_instructions(CodegenState *state);

#ifdef __cplusplus
}
#endif
