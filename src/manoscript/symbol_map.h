#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "ast.h"
#include "common/arena.h"
#include "common/vector.h"
#include "defs.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Scope {
    struct Scope *parent;
    Vector symbols;
} Scope;

typedef enum {
    SYMBOL_VAR,
    SYMBOL_FUN,
    SYMBOL_STRUCT,
    SYMBOL_ENUM,
} SymbolKind;

typedef struct {
    FunDeclStmt *stmt;
    Vector params;
    Symbol *return_sym;
    Vector callees;
    VisitState visit_state;
    bool is_called;
    ManoType type;
} SymbolFun;

typedef struct {
    VarDeclStmt *stmt;
    ManoType type;
    SymbolFun *owner;
    int value;
    bool is_top_level;
    bool emitted;
} SymbolVar;

typedef struct {
    StructDeclStmt *stmt;
    Vector fields;
} SymbolStruct;

typedef struct {
    EnumDeclStmt *stmt;
} SymbolEnum;

struct Symbol {
    StringSlice sym_name;
    const char *mangled;
    SymbolKind kind;
    bool is_builtin;
    union {
        SymbolVar var;
        SymbolFun fun;
        SymbolStruct str;
        SymbolEnum en;
    };
};

typedef struct {
    StringSlice sym_name;
    size_t index;
} SymbolIndexPair;

typedef enum {
    CONST_NUM,
    CONST_STRING,
} ConstType;

typedef struct {
    ConstType type;
    const char *mangled;
    union {
        int number;
        struct {
            Vector value;
            StringSlice lexeme;
        } string;
    } data;
} Constant;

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
bool symbol_define_var_with_type(SymbolMap *map, VarDeclStmt *var, bool is_builtin, ManoType type);
bool symbol_define_function(SymbolMap *map, FunDeclStmt *fun, bool is_builtin);
bool symbol_define_struct(SymbolMap *map, StructDeclStmt *str, bool is_builtin);
bool symbol_define_enum(SymbolMap *map, EnumDeclStmt *en, bool is_builtin);
bool symbol_exists(SymbolMap *map, StringSlice str, bool is_builtin);
bool symbol_exists_in_current_scope(SymbolMap *map, StringSlice str, bool is_builtin);
Symbol *symbol_get_symbol_in_current_scope(SymbolMap *map, StringSlice str, bool is_builtin);
Symbol *symbol_get_symbol_in_scope(SymbolMap *map, StringSlice str, Scope *scope, bool is_builtin);
Symbol *symbol_get_symbol(SymbolMap *map, StringSlice str, bool is_builtin);
const char *symbol_get_map_const_number(SymbolMap *map, int num);
const char *symbol_get_map_const_string(SymbolMap *map, Vector sb, StringSlice lexeme);
const char *symbol_get_map_address(SymbolMap *state, const char *lvalue);
const char *symbol_get_map_address(SymbolMap *state, const char *lvalue);

void symbol_push_scope(SymbolMap *map);
void symbol_pop_scope(SymbolMap *map);

ManoType get_type(SymbolMap *map, int line, TypeAst *type);
size_t get_type_size(ManoType type);

#ifdef __cplusplus
}
#endif
