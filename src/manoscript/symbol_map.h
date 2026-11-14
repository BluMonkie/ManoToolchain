#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "ast.h"
#include "common/arena.h"
#include "common/vector.h"
#include "defs.h"

typedef struct Scope {
    struct Scope *parent;
    Vector symbols;
} Scope;

typedef enum {
    SYMBOL_VAR,
    SYMBOL_FUN,
} SymbolType;

typedef struct {
    StringSlice sym_name;
    char *mangled;
    SymbolType type;
    bool is_builtin;
} SymbolPair;

typedef struct {
    StringSlice sym_name;
    size_t index;
} SymbolIndexPair;

typedef struct {
    int value;
    char *value_str;
    char *mangled;
} ConstPair;

typedef struct {
    FunDeclStmt *fun;
    Scope *scope;
} FunScopePair;

typedef struct {
    Scope *scope;
    Vector symbol_map;
    Vector const_map;
    Vector functions;
    Vector fun_scopes;
    Arena arena;
} SymbolMap;

SymbolMap symbol_map_new();
void symbol_map_free(SymbolMap* map);

bool symbol_define_symbol(SymbolMap *map, StringSlice str, bool is_builtin);
bool symbol_define_function(SymbolMap *map, FunDeclStmt *fun, bool is_builtin);
bool symbol_exists(SymbolMap *map, StringSlice str, bool is_builtin);
const char *symbol_get_map_symbol_in_scope(SymbolMap *map, StringSlice str, bool is_builtin);
const char *symbol_get_map_symbol(SymbolMap *map, StringSlice str, bool is_builtin);
const char *symbol_get_map_const(SymbolMap *map, int num);
FunDeclStmt *symbol_get_function(SymbolMap *map, StringSlice str, bool is_builtin);

void symbol_push_scope(SymbolMap *map);
void symbol_pop_scope(SymbolMap *map);
void restore_fun_scope(SymbolMap *map, FunDeclStmt *fun);