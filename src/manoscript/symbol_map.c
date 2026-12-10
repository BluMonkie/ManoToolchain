#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#include "symbol_map.h"
#include "ast.h"
#include "common/arena.h"
#include "common/vector.h"
#include "defs.h"

static const char *next_var_sym(SymbolMap *map);
static const char *next_const_sym(SymbolMap *map);
static const char *next_fun_label_sym(SymbolMap *map);
static const char *next_addr_label_sym(SymbolMap *map);
static char get_base36_char(unsigned int i);

static bool comp_str_slice(StringSlice slice, const char *str);
static void error(SymbolMap *map, int line, const char *msg, ...);

static Scope *scope_new(SymbolMap *map, Scope *parent);
static void scope_free(Scope *scope);

SymbolMap symbol_map_new() {
    SymbolMap map = {
        .symbol_map = vector_new(sizeof(Symbol *)),
        .const_map = vector_new(sizeof(Constant)),
        .address_map = vector_new(sizeof(AddressEntry)),
        .arena = arena_new(),
    };

    map.scope = scope_new(&map, nullptr);
    return map;
}

void symbol_map_free(SymbolMap *map) {
    scope_free(map->scope);
    vector_free(&map->symbol_map);
    vector_free(&map->const_map);
    vector_free(&map->address_map);
    arena_drop(&map->arena);
}

static Symbol *symbol_define_symbol(SymbolMap *map, StringSlice str, SymbolKind kind, bool is_builtin) {
    if (symbol_get_symbol_in_current_scope(map, str, is_builtin)) return nullptr;
    
    Symbol sym = {
        .sym_name = str,
        .kind = kind,
        .is_builtin = is_builtin,
    };
    Symbol *sym_ptr = arena_alloc_type(&map->arena, sizeof(Symbol), &sym);


    vector_push(&map->symbol_map, &sym_ptr);

    SymbolIndexPair sid = {
        .sym_name = str,
        .index = map->symbol_map.size - 1,
    };
    SymbolIndexPair *sid_ptr = arena_alloc_type(&map->arena, sizeof(SymbolIndexPair), &sid);
    vector_push(&map->scope->symbols, &sid_ptr);

    return sym_ptr;
}

bool symbol_define_var(SymbolMap *map, VarDeclStmt *var, bool is_builtin) {
    Symbol *sym = symbol_define_symbol(map, var->identifier->lexeme, SYMBOL_VAR, is_builtin);
    if (sym == nullptr) {
        return false;
    }

    sym->mangled = next_var_sym(map);
    sym->var.stmt = var;
    sym->var.type = get_type(map, var->type->lexeme.line, var->type);

    return true;
}

bool symbol_define_var_with_type(SymbolMap *map, VarDeclStmt *var, bool is_builtin, ManoType type) {
    Symbol *sym = symbol_define_symbol(map, var->identifier->lexeme, SYMBOL_VAR, is_builtin);
    if (sym == nullptr) {
        return false;
    }

    sym->mangled = next_var_sym(map);
    sym->var.stmt = var;
    sym->var.type = type;

    return true;
}

bool symbol_define_function(SymbolMap *map, FunDeclStmt *fun, bool is_builtin) {
    Symbol *sym = symbol_define_symbol(map, fun->identifier->lexeme, SYMBOL_FUN, is_builtin);
    if (sym == nullptr) {
        return false;
    }
    
    Vector params = vector_new(sizeof(Symbol *));
    sym->mangled = next_fun_label_sym(map);
    sym->fun.stmt = fun;
    sym->fun.return_sym = nullptr;
    sym->fun.callees = vector_new(sizeof(Symbol *));
    
    Vector param_types = vector_new(sizeof(ManoType));
    ManoType *return_type = nullptr;

    symbol_push_scope(map);
    for (size_t i = 0; i < fun->parameters.size; i++) {
        VarDeclStmt *param = vector_at(&fun->parameters, i);
        symbol_define_var(map, param, false);

        Symbol *param_sym = symbol_get_symbol(map, param->identifier->lexeme, false);
        param_sym->var.owner = &sym->fun;
        vector_push(&params, &param_sym);
        vector_push(&param_types, &param_sym->var.type);
    }
    sym->fun.params = params;

    if (fun->output != nullptr) {
        VarDeclStmt *output = fun->output;

        symbol_define_var(map, output, false);
        sym->fun.return_sym = symbol_get_symbol(map, output->identifier->lexeme, false);
        fun->output->sym = sym->fun.return_sym;
        sym->fun.return_sym->var.owner = &sym->fun;
        return_type = arena_alloc_type(&map->arena, sizeof(ManoType), &sym->fun.return_sym->var.type);
    }
    
    sym->fun.type = (ManoType) {
        .kind = TYPE_FUN,
        .fun = {
            .parameter_types = param_types,
            .return_type = return_type,
        }
    };
    map->fun_count++;
    return true;
}

bool symbol_define_struct(SymbolMap *map, StructDeclStmt *str, bool is_builtin) {
    Symbol *sym = symbol_define_symbol(map, str->identifier->lexeme, SYMBOL_STRUCT, is_builtin);
    if (sym == nullptr) {
        return false;
    }

    // TODO: allow self referencing types
    for (size_t i = 0; i < str->fields.size; i++) {
        StructField *field = vector_at(&str->fields, i);

        field->resolved_type = get_type(map, field->identifier->lexeme.line, field->type_ast);

        StructField *prev = (i == 0) ? nullptr : vector_at(&str->fields, i - 1);

        field->offset = prev == nullptr ? 0 : prev->offset + get_type_size(prev->resolved_type);
    }

    sym->str.stmt = str;
    sym->str.fields = str->fields;

    return true;
}

bool symbol_define_enum(SymbolMap *map, EnumDeclStmt *en, bool is_builtin) {
    Symbol *sym = symbol_define_symbol(map, en->identifier->lexeme, SYMBOL_ENUM, is_builtin);
    if (sym == nullptr) {
        return false;
    }

    sym->en.stmt = en;

    return true;
}

bool symbol_exists(SymbolMap *map, StringSlice str, bool is_builtin) {
    return symbol_get_symbol(map, str, is_builtin) != nullptr;
}

bool symbol_exists_in_current_scope(SymbolMap *map, StringSlice str, bool is_builtin) {
    return symbol_get_symbol_in_current_scope(map, str, is_builtin) != nullptr;
}

Symbol *symbol_get_symbol_in_scope(SymbolMap *map, StringSlice str, Scope *scope, bool is_builtin) {
    for (size_t i = 0; i < scope->symbols.size; i++) {
        SymbolIndexPair *vid = *((SymbolIndexPair **) vector_at(&scope->symbols, i));
        StringSlice *name = &vid->sym_name;
        Symbol *sym = *((Symbol **) vector_at(&map->symbol_map, vid->index));

        if (sym->is_builtin == is_builtin && str.len == name->len && memcmp(str.start, name->start, str.len) == 0) {
            return sym;
        }
    }

    return nullptr;
}

Symbol *symbol_get_symbol_in_current_scope(SymbolMap *map, StringSlice str, bool is_builtin) {
    return symbol_get_symbol_in_scope(map, str, map->scope, is_builtin);
}
Symbol *symbol_get_symbol(SymbolMap *map, StringSlice str, bool is_builtin) {
    Scope *scope = map->scope;

    while (scope != nullptr) {
        Symbol *sym = symbol_get_symbol_in_scope(map, str, scope, is_builtin);
        if (sym != nullptr) {
            return sym;
        }
        scope = scope->parent;
    }

    return nullptr;
}

const char *symbol_get_map_const_number(SymbolMap *map, int num) {
    for (size_t i = 0; i < map->const_map.size; i++) {
        Constant *constant = vector_at(&map->const_map, i);

        if (constant->type == CONST_NUM && constant->data.number == num) {
            return constant->mangled;
        }
    }

    const char *mangled = next_const_sym(map);

    Constant constant = {
        .mangled = mangled,
        .type = CONST_NUM,
        .data = {
            .number = num,
        }
    };

    vector_push(&map->const_map, &constant);

    return mangled;
}

const char *symbol_get_map_const_string(SymbolMap *map, Vector sb, StringSlice lexeme) {
    for (size_t i = 0; i < map->const_map.size; i++) {
        Constant *constant = vector_at(&map->const_map, i);

        if (constant->type != CONST_STRING) continue;
        Vector str = constant->data.string.value;

        if (sb.size == str.size && strncmp(str.buffer, sb.buffer, sb.size) == 0) {
            return constant->mangled;
        }
    }

    const char *mangled = next_const_sym(map);

    Constant constant = {
        .mangled = mangled,
        .type = CONST_STRING,
        .data = {
            .string = {
                .value = sb,
                .lexeme = lexeme,
            },
        },
    };

    vector_push(&map->const_map, &constant);

    return mangled;
}

const char *symbol_get_map_address(SymbolMap *map, const char *lvalue) {
    for (size_t i = 0; i < map->address_map.size; i++) {
        AddressEntry *entry = vector_at(&map->address_map, i);
        if (strncmp(lvalue, entry->address, 3) == 0) {
            return entry->label;
        }
    }

    AddressEntry entry = {
        .label = next_addr_label_sym(map),
        .address = lvalue,
    };

    vector_push(&map->address_map, &entry);
    return entry.label;
}

void symbol_push_scope(SymbolMap *map) {
    Scope *scope = scope_new(map, map->scope);

    map->scope = scope;
}

void symbol_pop_scope(SymbolMap *map) {
    Scope *scope = map->scope;
    map->scope = scope->parent;

    scope_free(scope);
}

static const char *next_var_sym(SymbolMap *map) {
    int size = map->symbol_map.size;
    char out[4];

    out[0] = 'w' + (size / (36 * 36));
    out[1] = get_base36_char(size / 36);
    out[2] = get_base36_char(size % 36);
    out[3] = '\0';

    return arena_alloc_type(&map->arena, sizeof(out), out);
}

static const char *next_const_sym(SymbolMap *map) {
    int size = map->const_map.size;
    char out[4];

    out[0] = 'a' + (size / (36 * 36));
    out[1] = get_base36_char(size / 36);
    out[2] = get_base36_char(size % 36);
    out[3] = '\0';

    return arena_alloc_type(&map->arena, sizeof(out), out);
}

static const char *next_fun_label_sym(SymbolMap *map) {
    int size = map->fun_count;
    char out[4];
    
    out[0] = 'e' + (size / (36 * 36));
    out[1] = get_base36_char(size / 36);
    out[2] = get_base36_char(size % 36);
    out[3] = '\0';

    return arena_alloc_type(&map->arena, sizeof(out), out);
}

static const char *next_addr_label_sym(SymbolMap *map) {
    int size = map->address_map.size;
    char out[4];

    out[0] = 'i' + (size / (36 * 36));
    out[1] = get_base36_char(size / 36);
    out[2] = get_base36_char(size % 36);
    out[3] = '\0';

    return arena_alloc_type(&map->arena, sizeof(out), out);
}

static char get_base36_char(unsigned int i) {
    static const char alphanum[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    
    return alphanum[i % 36];
}

static Scope *scope_new(SymbolMap *map, Scope *parent) {
    Scope *scope = arena_alloc(&map->arena, sizeof(Scope));
    scope->parent = parent;
    scope->symbols = vector_new(sizeof(SymbolIndexPair *));

    return scope;
}

static void scope_free(Scope *scope) {
    vector_free(&scope->symbols);
}

ManoType get_type(SymbolMap *map, int line, TypeAst *type) {
    switch (type->kind) {
        case TYPEAST_IDENTIFIER: {
            StringSlice name = type->identifier.id->lexeme;

            if (comp_str_slice(name, "i16")) {
                return (ManoType) {
                    .kind = TYPE_PRIMITIVE,
                    .primitive = PRIMITIVE_I16,
                };
            } else if (comp_str_slice(name, "u16")) {
                return (ManoType) {
                    .kind = TYPE_PRIMITIVE,
                    .primitive = PRIMITIVE_U16,
                };
            } else if (comp_str_slice(name, "bool")) {
                return (ManoType) {
                    .kind = TYPE_PRIMITIVE,
                    .primitive = PRIMITIVE_BOOL,
                };
            } else {
                Symbol *sym = symbol_get_symbol(map, name, type->identifier.builtin);

                if (sym == nullptr || (sym->kind != SYMBOL_STRUCT && sym->kind != SYMBOL_ENUM)) {
                    error(map, type->lexeme.line, "type %.*s not found in scope", type->lexeme.len, type->lexeme.start);
                    return INVALID_TYPE;
                }

                if (sym->kind == SYMBOL_STRUCT) {
                    return (ManoType) {
                        .kind = TYPE_STRUCT,
                        .str = {
                            .struct_sym = sym,
                        },
                    };
                } else {
                    return (ManoType) {
                        .kind = TYPE_ENUM,
                        .enum_type = {
                            .enum_sym = sym,
                        },
                    };
                }
            }
        }
        case TYPEAST_POINTER: {
            ManoType inner = get_type(map, line, type->pointer.inner);
            return (ManoType) {
                .kind = TYPE_POINTER,
                .pointer = {
                    .type = arena_alloc_type(&map->arena, sizeof(inner), &inner),
                }
            };
        }
        case TYPEAST_ARRAY: {
            ManoType inner = get_type(map, line, type->array.inner);

            return (ManoType) {
                .kind = TYPE_ARRAY,
                .array = {
                    .type = arena_alloc_type(&map->arena, sizeof(inner), &inner),
                    .size = type->array.size,
                    .is_slice = type->array.is_slice,
                }
            };
        }
        case TYPEAST_FUN: {
            Vector params = vector_new(sizeof(ManoType));
            for (size_t i = 0; i < type->fun.parameter_types.size; i++) {
                ManoType param_type = get_type(map, line, (TypeAst *) vector_at(&type->fun.parameter_types, i));
                vector_push(&params, &param_type);
            }
            ManoType return_type = type->fun.return_type ? get_type(map, line, type->fun.return_type) : (ManoType){};

            return (ManoType) {
                .kind = TYPE_FUN,
                .fun = {
                    .parameter_types = params,
                    .return_type = type->fun.return_type ? arena_alloc_type(&map->arena, sizeof(return_type), &return_type) : nullptr,
                }
            }; 
        }
    }
    assert(0 && "Unreachable code!");
}

size_t get_type_size(ManoType type) {
    switch (type.kind) {
        case TYPE_PRIMITIVE:
        case TYPE_POINTER:
        case TYPE_ENUM:
        case TYPE_FUN:
            return 1;
        case TYPE_ARRAY:
            return type.array.is_slice ? 2 : type.array.size * get_type_size(*type.array.type);
        case TYPE_STRUCT: {
            Vector fields = type.str.struct_sym->str.fields;
            if (fields.size == 0) return 0;
            StructField *last = vector_at(&fields, fields.size - 1);
            return last->offset + get_type_size(last->resolved_type);
        }
        case TYPE_INVALID:
        case TYPE_VOID:
            assert(0 && "Unreachable code!");
        }
    assert(0 && "Unreachable code!");
}

static bool comp_str_slice(StringSlice slice, const char *str) {
    return strlen(str) == slice.len && memcmp(slice.start, str, slice.len) == 0;
}

static void error(SymbolMap *map, int line, const char *msg, ...) {
    map->had_error = true;

    va_list args;
    va_start(args, msg);

    fprintf(stderr, "ERROR at [line %d]: ", line);
    vfprintf(stderr, msg, args);
    fprintf(stderr, "\n");

    va_end(args);
}