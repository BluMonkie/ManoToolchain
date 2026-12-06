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
    SYMBOL_STRUCT,
} SymbolKind;

typedef struct {
    VarDeclStmt *stmt;
    ManoType type;
} SymbolVar;

typedef struct {
    FunDeclStmt *stmt;
    Vector params;
    Symbol *return_sym;
} SymbolFun;

typedef struct {
    StructDeclStmt *stmt;
    Vector fields;
} SymbolStruct;

struct Symbol {
    StringSlice sym_name;
    const char *mangled;
    SymbolKind kind;
    bool is_builtin;
    union {
        SymbolVar var;
        SymbolFun fun;
        SymbolStruct str;
    };
};

typedef struct {
    StringSlice sym_name;
    size_t index;
} SymbolIndexPair;

typedef struct {
    int value;
    char *value_str;
    const char *mangled;
} ConstPair;

typedef struct {
    FunDeclStmt *fun;
    Scope *scope;
} FunScopePair;

typedef struct {
    const char *label;
    const char *address;
} AddressEntry;

typedef struct {
    Scope *scope;
    Vector symbol_map;
    Vector const_map;
    Vector address_map;
    Arena arena;
    int fun_count;
    bool had_error;
} SymbolMap;

SymbolMap symbol_map_new();
void symbol_map_free(SymbolMap* map);

bool symbol_define_var(SymbolMap *map, VarDeclStmt *var, bool is_builtin);
bool symbol_define_function(SymbolMap *map, FunDeclStmt *fun, bool is_builtin);
bool symbol_define_struct(SymbolMap *map, StructDeclStmt *str, bool is_builtin);
bool symbol_exists(SymbolMap *map, StringSlice str, bool is_builtin);
bool symbol_exists_in_current_scope(SymbolMap *map, StringSlice str, bool is_builtin);
Symbol *symbol_get_symbol_in_current_scope(SymbolMap *map, StringSlice str, bool is_builtin);
Symbol *symbol_get_symbol_in_scope(SymbolMap *map, StringSlice str, Scope *scope, bool is_builtin);
Symbol *symbol_get_symbol(SymbolMap *map, StringSlice str, bool is_builtin);
const char *symbol_get_map_const(SymbolMap *map, int num);
const char *symbol_get_map_address(SymbolMap *state, const char *lvalue);

void symbol_push_scope(SymbolMap *map);
void symbol_pop_scope(SymbolMap *map);

ManoType get_type(SymbolMap *map, int line, TypeAst *type);