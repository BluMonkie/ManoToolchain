#pragma once 

#include "ast.h"
#include "symbol_map.h"

typedef struct {
    Program program;
    SymbolMap *symbols;
    Arena arena;
    bool is_builtin;
    bool had_error;
} AnalyzerState;

AnalyzerState analyzer_new(Program program, SymbolMap *symbols);
void analyzer_free(AnalyzerState *state);

void analyze_program(AnalyzerState *state);