#pragma once 

#include "ast.h"
#include "symbol_map.h"
#include "common/vector.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    Program program;
    SymbolMap *symbols;
    Arena arena;
    bool is_builtin;
    bool had_error;
    int loop_depth;
    int asm_label_count;
    bool in_static_context;
    SymbolFun *current_fun;
    Vector root_callees;
} AnalyzerState;

AnalyzerState analyzer_new(Program program, SymbolMap *symbols);
void analyzer_free(AnalyzerState *state);

void analyze_program(AnalyzerState *state);

#ifdef __cplusplus
}
#endif
