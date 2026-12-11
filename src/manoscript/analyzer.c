#include <assert.h>
#include <stddef.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>

#include "defs.h"
#include "analyzer.h"
#include "ast.h"
#include "common/vector.h"
#include "common/arena.h"
#include "symbol_map.h"

static void verify_cyclicity(AnalyzerState *state);

static void analyze_stmt(AnalyzerState *state, Stmt *stmt);
static void analyze_var_decl(AnalyzerState *state, VarDeclStmt *stmt);
static void analyze_struct_decl(AnalyzerState *state, StructDeclStmt *stmt);
static void analyze_enum_decl(AnalyzerState *state, EnumDeclStmt *stmt);
static void analyze_fun_decl(AnalyzerState *state, FunDeclStmt *stmt);
static void analyze_asm(AnalyzerState *state, AsmStmt *stmt);
static void analyze_if(AnalyzerState *state, IfStmt *stmt);
static void analyze_while(AnalyzerState *state, WhileStmt *stmt);
static void analyze_repeat(AnalyzerState *state, RepeatStmt *stmt);
static void analyze_break(AnalyzerState *state, int line);
static void analyze_continue(AnalyzerState *state, int line);
static void analyze_return(AnalyzerState *state, int line);
static void analyze_block(AnalyzerState *state, BlockStmt *stmt);

static ManoType analyze_expr(AnalyzerState *state, Expr *expr);
static ManoType analyze_literal_expr(AnalyzerState *state, LiteralExpr *expr);
static ManoType analyze_unary_expr(AnalyzerState *state, UnaryExpr *expr);
static ManoType analyze_grouping_expr(AnalyzerState *state, GroupingExpr *expr);
static ManoType analyze_identifier_expr(AnalyzerState *state, IdentifierExpr *expr);
static ManoType analyze_assignment_expr(AnalyzerState *state, AssignmentExpr *expr);
static ManoType analyze_call_expr(AnalyzerState *state, CallExpr *expr, Expr *parent);
static ManoType analyze_index_expr(AnalyzerState *state, IndexExpr *expr);
static ManoType analyze_property_expr(AnalyzerState *state, PropertyExpr *expr);
static ManoType analyze_construct_expr(AnalyzerState *state, ConstructExpr *expr);
static ManoType analyze_cast_expr(AnalyzerState *state, CastExpr *expr);
static ManoType analyze_binary_expr(AnalyzerState *state, BinaryExpr *expr);

static bool coerce_types(ManoType t1, ManoType t2);
static bool match_type(ManoType t1, ManoType t2);
static const char *get_type_name(AnalyzerState *state, ManoType type);
static bool is_alphanumeric(char c);
static Expr *unwrap_grouping(Expr *expr);
static bool is_lvalue(Expr *expr);
static void get_next_asm_label(AnalyzerState *state, char *label);
static void error(AnalyzerState *state, int line, const char *msg, ...);

AnalyzerState analyzer_new(Program program, SymbolMap *symbols) {
    return (AnalyzerState) {
        .program = program,
        .symbols = symbols,
        .arena = arena_new(),
        .had_error = false,
        .is_builtin = false,
        .root_callees = vector_new(sizeof(Symbol *)),
        .current_fun = nullptr,
    };
}

void analyzer_free(AnalyzerState *state) {
    arena_drop(&state->arena);
    vector_free(&state->root_callees);
}

void analyze_program(AnalyzerState *state) {
    Vector statements = state->program.statements;

    for (size_t i = 0; i < statements.size; i++) {
        Stmt *stmt = vector_at(&statements, i);
        if (stmt->type == STMT_PSEUDO_EN_BUILTIN) {
            state->is_builtin = true;
            continue;
        }
        if (stmt->type == STMT_PSEUDO_DIS_BUILTIN) {
            state->is_builtin = false;
            continue;
        }
        
        analyze_stmt(state, stmt);
    }

    verify_cyclicity(state);
}

static void verify_function_cyclicity(AnalyzerState *state, SymbolFun *fun, bool mark_called) {
    fun->visit_state = VISIT_VISITING;
    for (size_t i = 0; i < fun->callees.size; i++) {
        Symbol *sym = *((Symbol **) vector_at(&fun->callees, i));
        SymbolFun *fun_sym = &sym->fun;
        StringSlice name = fun_sym->stmt->identifier->lexeme;
        
        if (fun_sym->visit_state == VISIT_VISITED) continue;

        if (fun_sym->visit_state == VISIT_VISITING) {
            error(state, name.line, "function %.*s is involved in a cycle, recursion not allowed due to stackless architecture", name.len, name.start);
            return;
        }

        verify_function_cyclicity(state, fun_sym, mark_called);
    }
    if (mark_called) fun->is_called = true;
    fun->visit_state = VISIT_VISITED;
}

static void verify_cyclicity(AnalyzerState *state) {
    Vector root_callees = state->root_callees;
    for (size_t i = 0; i < root_callees.size; i++) {
        Symbol *sym = *((Symbol **) vector_at(&state->root_callees, i));
        SymbolFun *fun_sym = &sym->fun;

        if (fun_sym->visit_state == VISIT_VISITED) continue;
        
        verify_function_cyclicity(state, fun_sym, true);
    }

    Vector all_sym = state->symbols->symbol_map;
    for (size_t i = 0; i < all_sym.size; i++) {
        Symbol *sym = *((Symbol **) vector_at(&all_sym, i));
        if (sym->kind != SYMBOL_FUN) continue;

        SymbolFun *fun_sym = &sym->fun;
        if (fun_sym->visit_state != VISIT_UNVISITED) continue;
        verify_function_cyclicity(state, fun_sym, false);
    }

    for (size_t i = 0; i < all_sym.size; i++) {
        Symbol *sym = *((Symbol **) vector_at(&all_sym, i));
        if (sym->kind != SYMBOL_FUN) continue;

        SymbolFun *fun_sym = &sym->fun;
        vector_free(&fun_sym->callees);
    }
}

// void analyze_global_declaration_symbols(AnalyzerState *state) {
//     Vector statements = state->program.statements;

//     for (size_t i = 0; i < statements.size; i++) {
//         Stmt *stmt = vector_at(&statements, i);
//         if (stmt->type == STMT_PSEUDO_EN_BUILTIN) {
//             state->is_builtin = true;
//             continue;
//         }
//         if (stmt->type == STMT_PSEUDO_DIS_BUILTIN) {
//             state->is_builtin = false;
//             continue;
//         }
        
//         if (stmt->type != STMT_VARDECL && stmt->type != STMT_FUNDECL) continue;
//         analyze_stmt(state, stmt);
//     }
// }

static void analyze_stmt(AnalyzerState *state, Stmt *stmt) {
    switch (stmt->type) {
        case STMT_VARDECL:
            analyze_var_decl(state, &stmt->var_decl);
            break;
        case STMT_FUNDECL:
            analyze_fun_decl(state, &stmt->fun_decl);
            break;
        case STMT_STRUCTDECL:
            analyze_struct_decl(state, &stmt->struct_decl);
            break;
        case STMT_ENUMDECL:
            analyze_enum_decl(state, &stmt->enum_decl);
            break;
        case STMT_ASM:
            analyze_asm(state, &stmt->asm);
            break;
        case STMT_BLOCK:
            analyze_block(state, &stmt->block);
            break;
        case STMT_IF:
            analyze_if(state, &stmt->if_stmt);
            break;
        case STMT_WHILE:
            analyze_while(state, &stmt->while_stmt);
            break;
        case STMT_REPEAT:
            analyze_repeat(state, &stmt->repeat);
            break;
        case STMT_EXPRESSION:
            analyze_expr(state, stmt->expr.expr);
            break;
        case STMT_BREAK:
            analyze_break(state, stmt->lexeme.line);
            break;
        case STMT_CONTINUE:
            analyze_continue(state, stmt->lexeme.line);
            break;
        case STMT_RETURN:
            analyze_return(state, stmt->lexeme.line);
            break;        
        case STMT_PSEUDO_EN_BUILTIN:
        case STMT_PSEUDO_DIS_BUILTIN:
            assert(0 && "Unreachable code");
        }
}

static void analyze_var_decl(AnalyzerState *state, VarDeclStmt *stmt) {
    StringSlice name = stmt->identifier->lexeme;

    if (symbol_exists_in_current_scope(state->symbols, name, state->is_builtin)) {
        error(state, stmt->identifier->lexeme.line, "'%.*s' already defined in scope, previous definition at line %d", name.len, name.start, symbol_get_symbol(state->symbols, name, state->is_builtin)->var.stmt->identifier->lexeme.line);
        return;
    }

    if (stmt->type == nullptr && stmt->initializer == nullptr) {
        error(state, stmt->identifier->lexeme.line, "cannot infer type for %.*s, no initializer is provided", name.len, name.start);
        return;
    }

    if (stmt->type == nullptr) {
        // If inference is required
        state->in_static_context = stmt->is_static;
        ManoType expr_type = stmt->initializer->type == EXPR_CONSTRUCT ? analyze_construct_expr(state, &stmt->initializer->construct) :analyze_expr(state, stmt->initializer);
        state->in_static_context = false;
        
        if (stmt->initializer->type == EXPR_CONSTRUCT) {
            stmt->initializer->type_info = expr_type;
        }

        if (expr_type.kind == TYPE_VOID) {
            error(state, stmt->identifier->lexeme.line, "cannot declare variable %.*s of type <void>", name.len, name.start);
            return;
        }

        symbol_define_var_with_type(state->symbols, stmt, state->is_builtin, expr_type);
        Symbol *sym = symbol_get_symbol(state->symbols, name, state->is_builtin);
        sym->var.owner = state->current_fun;
        if (state->current_fun == nullptr && state->loop_depth == 0) {
            sym->var.is_top_level = true;
        }
    } else {
        // Explicit type path
        symbol_define_var(state->symbols, stmt, state->is_builtin);
        Symbol *sym = symbol_get_symbol(state->symbols, stmt->identifier->lexeme, state->is_builtin);
        sym->var.owner = state->current_fun;
        if (state->current_fun == nullptr && state->loop_depth == 0) {
            sym->var.is_top_level = true;
        }
        
        if (stmt->initializer != nullptr) {
            state->in_static_context = stmt->is_static;
            ManoType expr_type = stmt->initializer->type == EXPR_CONSTRUCT ? analyze_construct_expr(state, &stmt->initializer->construct) :analyze_expr(state, stmt->initializer);
            state->in_static_context = false;
            if (stmt->initializer->type == EXPR_CONSTRUCT) {
                stmt->initializer->type_info = expr_type;
            }
    
            if (expr_type.kind != TYPE_INVALID && !coerce_types(symbol_get_symbol(state->symbols, stmt->identifier->lexeme, state->is_builtin)->var.type, expr_type)) {
                error(state, stmt->identifier->lexeme.line, "type mismatch, expected %s, but expression evaluated to %s", get_type_name(state, sym->var.type), get_type_name(state, expr_type));
            }
        }
    }

    stmt->sym = symbol_get_symbol(state->symbols, stmt->identifier->lexeme, state->is_builtin);
}

static void analyze_struct_decl(AnalyzerState *state, StructDeclStmt *stmt) {
    StringSlice name = stmt->identifier->lexeme;

    if (symbol_exists_in_current_scope(state->symbols, name, state->is_builtin)) {
        error(state, stmt->identifier->lexeme.line, "'%.*s' already defined in scope, previous definition at line %d", name.len, name.start, symbol_get_symbol(state->symbols, name, state->is_builtin)->sym_name);
        return;
    }

    symbol_define_struct(state->symbols, stmt, state->is_builtin);
}

static void analyze_enum_decl(AnalyzerState *state, EnumDeclStmt *stmt) {
    StringSlice name = stmt->identifier->lexeme;

    if (symbol_exists_in_current_scope(state->symbols, name, state->is_builtin)) {
        error(state, stmt->identifier->lexeme.line, "'%.*s' already defined in scope, previous definition at line %d", name.len, name.start, symbol_get_symbol(state->symbols, name, state->is_builtin)->sym_name);
        return;
    }

    symbol_define_enum(state->symbols, stmt, state->is_builtin);
}

static void analyze_fun_decl(AnalyzerState *state, FunDeclStmt *stmt) {
    StringSlice name = stmt->identifier->lexeme;

    if (symbol_exists_in_current_scope(state->symbols, name, state->is_builtin)) {
        error(state, stmt->identifier->lexeme.line, "'%.*s' already defined in scope, previous definition at line %d", name.len, name.start, symbol_get_symbol(state->symbols, name, state->is_builtin)->fun.stmt->identifier->lexeme.line);
        return;
    }

    symbol_define_function(state->symbols, stmt, state->is_builtin);
    Symbol *sym = symbol_get_symbol(state->symbols, name, state->is_builtin);

    // Temporarily disable builtin state within the function
    bool builtin = state->is_builtin;
    state->is_builtin = false;

    SymbolFun *prev_fun = state->current_fun;
    state->current_fun = &sym->fun;
    
    analyze_block(state, stmt->body);
    
    state->current_fun = prev_fun;
    
    state->is_builtin = builtin;
    symbol_pop_scope(state->symbols);
}

static void analyze_block(AnalyzerState *state, BlockStmt *stmt) {
    Vector stmts = stmt->stmts;

    symbol_push_scope(state->symbols);
    for (size_t i = 0; i < stmts.size; i++) {
        Stmt *s = vector_at(&stmts, i);
        analyze_stmt(state, s);
    }
    symbol_pop_scope(state->symbols);
}
static void analyze_asm(AnalyzerState *state, AsmStmt *stmt) {
    typedef struct {
        StringSlice label;
        char mangled[4];
    } Label;

    StringSlice asm = stmt->asm->lexeme;
    const char *end = asm.start + asm.len;
    Vector labels = vector_new(sizeof(Label));
    Vector sb = vector_new_with_capacity(sizeof(char), asm.len);

    const char *c = asm.start;
    int line = stmt->asm->lexeme.line;

    // skip leading whitespace
    while (c < end && (*c == ' ' || *c == '\t' || *c == '\r' || *c == '\n')){
        if (*c == '\n') {
            line++;
        }
        c++;
    }

    while (c < end) {
        if (*c == '$') {
            const char *begin = ++c;

            while (c < end && is_alphanumeric(*c)) c++;

            Symbol *sym = symbol_get_symbol(state->symbols, (StringSlice) {
                .start = begin,
                .len = c - begin,
            }, false);

            if (sym == nullptr) {
                error(state, line, "symbol '%.*s' used in asm block does not exist", c - begin, begin);
                continue;
            }

            if (sym->kind != SYMBOL_VAR) {
                error(state, line, "symbol '%.*s' used in asm block is not a variable", c - begin, begin);
                continue;
            } 

            const char *substitute = sym->mangled;
            for (int i = 0; i < 3; i++) {
                vector_push(&sb, &substitute[i]);
            }
        } else if (*c == '%') {
            const char *begin = ++c;
            while (c < end && is_alphanumeric(*c)) c++;

            StringSlice str = {
                .start = begin,
                .len = c - begin,
            };

            char *mangled = nullptr;

            for (size_t i = 0; i < labels.size; i++) {
                Label *label = vector_at(&labels, i);

                if (sl_equal(str, label->label)) {
                    mangled = label->mangled;
                    break;
                }
            }

            if (mangled == nullptr) {
                Label label = {
                    .label = str,
                };

                get_next_asm_label(state, label.mangled);
                vector_push(&labels, &label);
                mangled = ((Label *) vector_at(&labels, labels.size - 1))->mangled;
            }

            for (int i = 0; i < 3; i++) {
                vector_push(&sb, &mangled[i]);
            }            
        } else if (*c == '\r') {
            c++;
        } else if (*c == '\n') {
            vector_push(&sb, c);
            c++;
            while (c < end && (*c == ' ' || *c == '\t' || *c == '\r' || *c == '\n')) c++;
        } else {
            vector_push(&sb, c);
            c++;
        }
    }
    char _;
    if (sb.size > 0 && *((char *) vector_at(&sb, sb.size - 1)) == '\n') vector_pop(&sb, &_);

    char *str = arena_alloc(&state->arena, sb.size + 1);
    for (size_t i = 0; i < sb.size; i++) {
        str[i] = *((char *) vector_at(&sb, i));
    }
    str[sb.size] = '\0';

    stmt->substituted = str;
    vector_free(&sb);
    vector_free(&labels);
}

static void analyze_if(AnalyzerState *state, IfStmt *stmt) {
    ManoType t1 = analyze_expr(state, stmt->condition);
    if ((t1.kind != TYPE_INVALID && t1.kind != TYPE_PRIMITIVE) || (t1.primitive != PRIMITIVE_BOOL && t1.primitive != PRIMITIVE_I16 && t1.primitive != PRIMITIVE_U16)) {
        // TODO: pass the correct line
        error(state, 0, "if statement condition type mismatch, expected bool, i16 or u16, got %s", get_type_name(state, t1));
    }

    analyze_stmt(state, stmt->then_arm);
    if (stmt->else_arm != nullptr) {
        analyze_stmt(state, stmt->else_arm);
    }
}

static void analyze_while(AnalyzerState *state, WhileStmt *stmt) {
    ManoType t1 = analyze_expr(state, stmt->condition);
    if ((t1.kind != TYPE_INVALID && t1.kind != TYPE_PRIMITIVE) || (t1.primitive != PRIMITIVE_BOOL && t1.primitive != PRIMITIVE_I16 && t1.primitive != PRIMITIVE_U16)) {
        error(state, stmt->condition->lexeme.line, "while statement condition type mismatch, expected bool, i16 or u16, got %s", get_type_name(state, t1));
    }

    state->loop_depth++;
    analyze_stmt(state, stmt->body);
    state->loop_depth--;
}

static void analyze_repeat(AnalyzerState *state, RepeatStmt *stmt) {
    ManoType t1 = analyze_expr(state, stmt->count);
    if ((t1.kind != TYPE_INVALID && t1.kind != TYPE_PRIMITIVE) || (t1.primitive != PRIMITIVE_I16 && t1.primitive != PRIMITIVE_U16)) {
        error(state, stmt->count->lexeme.line, "repeat statement count type mismatch, expected i16 or u16, got %s", get_type_name(state, t1));
    }

    state->loop_depth++;
    analyze_stmt(state, stmt->body);
    state->loop_depth--;
}

static void analyze_break(AnalyzerState *state, int line) {
    if (state->loop_depth == 0) {
        error(state, line, "break is not allowed outside loops");
    }
}

static void analyze_continue(AnalyzerState *state, int line) {
    if (state->loop_depth == 0) {
        error(state, line, "continue is not allowed outside loops");
    }
}

static void analyze_return(AnalyzerState *state, int line) {
    if (state->current_fun == nullptr) {
        error(state, line, "return is not allowed outside functions");
    }
}

static ManoType analyze_expr(AnalyzerState *state, Expr *expr) {
    ManoType type = INVALID_TYPE;
    switch (expr->type) {
        case EXPR_LITERAL:
            type = analyze_literal_expr(state, &expr->literal);
            break;
        case EXPR_UNARY:
            type = analyze_unary_expr(state, &expr->unary);
            break;
        case EXPR_GROUPING:
            type = analyze_grouping_expr(state, &expr->grouping);
            break;
        case EXPR_IDENTIFIER:
            type = analyze_identifier_expr(state, &expr->identifier);
            break;
        case EXPR_ASSIGNMENT:
            type = analyze_assignment_expr(state, &expr->assignment);
            break;
        case EXPR_CALL:
            type = analyze_call_expr(state, &expr->call, expr);
            break;
        case EXPR_INDEX:
            type = analyze_index_expr(state, &expr->index);
            break;
        case EXPR_PROPERTY:
            type = analyze_property_expr(state, &expr->property);
            break;
        case EXPR_CONSTRUCT:
            error(state, expr->lexeme.line, "can't construct %.*s, struct literal can only be used in initialization, assignment, or call arguments", expr->construct.id->lexeme.len, expr->construct.id->lexeme.start);
            type = INVALID_TYPE;
            break;
        case EXPR_CAST:
            type = analyze_cast_expr(state, &expr->cast);
            break;
        case EXPR_BINARY:
            type = analyze_binary_expr(state, &expr->binary);
            break;
        case EXPR_RANGE:
            assert(0 && "Unreachable code!");
        }

    expr->type_info = type;
    return type;
}

static ManoType analyze_literal_expr(AnalyzerState *state, LiteralExpr *expr) {
    switch (expr->type) {
        case LIT_SIGNED_NUMBER:
            return (ManoType) {
                .kind = TYPE_PRIMITIVE,
                .primitive = PRIMITIVE_I16,
            };
        case LIT_UNSIGNED_NUMBER:
            return (ManoType) {
                .kind = TYPE_PRIMITIVE,
                .primitive = PRIMITIVE_U16,
            };
        case LIT_BOOL:
            return (ManoType) {
                .kind = TYPE_PRIMITIVE,
                .primitive = PRIMITIVE_BOOL,
            };
        case LIT_STRING:
            return (ManoType) {
                .kind = TYPE_ARRAY,
                .array = {
                    .type = arena_alloc_type(&state->arena, sizeof(ManoType), &(ManoType) {
                        .kind = TYPE_PRIMITIVE,
                        .primitive = PRIMITIVE_U16,
                    }),
                    .size = expr->string.size,
                }
            };
    }

    return INVALID_TYPE;
}

static ManoType analyze_unary_expr(AnalyzerState *state, UnaryExpr *expr) {
    expr->operand = unwrap_grouping(expr->operand);
    ManoType inner_type = analyze_expr(state, expr->operand);
    if (expr->op->type == TOKEN_AMP) {
        if (!is_lvalue(expr->operand)) {
            error(state, expr->op->lexeme.line, "cannot take address of %s, it is not an lvalue", get_type_name(state, inner_type));
            return INVALID_TYPE;
        }

        inner_type = (ManoType) {
            .kind = TYPE_POINTER,
            .pointer = {
                .type = arena_alloc_type(&state->arena, sizeof(inner_type), &inner_type),
            }
        };
    } else if (expr->op->type == TOKEN_STAR) {
        if (inner_type.kind != TYPE_POINTER) {
            error(state, expr->op->lexeme.line, "type %s can't be dereferenced, it is not a pointer", get_type_name(state, inner_type));
            return INVALID_TYPE;
        }
        inner_type = *inner_type.pointer.type;
    } else if (expr->op->type == TOKEN_BANG) {
        if (inner_type.kind != TYPE_PRIMITIVE || inner_type.primitive != PRIMITIVE_BOOL) {
            error(state, expr->op->lexeme.line, "cannot apply logical not (!) operator to %s, it may only be applied to bool", get_type_name(state, inner_type));
            return INVALID_TYPE;
        }
    }

    return inner_type;
}

static ManoType analyze_grouping_expr(AnalyzerState *state, GroupingExpr *expr) {
    return analyze_expr(state, expr->expr);
}

static ManoType analyze_identifier_expr(AnalyzerState *state, IdentifierExpr *expr) {
    StringSlice name = expr->id->lexeme;
    Symbol *sym = symbol_get_symbol(state->symbols, name, expr->builtin);

    if (sym == nullptr) {
        error(state, expr->id->lexeme.line, "identifier %.*s not found in scope", name.len, name.start);
        return INVALID_TYPE;
    }
    if (sym->kind == SYMBOL_VAR) {
        if (state->in_static_context && !sym->var.is_top_level && !sym->var.stmt->is_static) {
            error(state, expr->id->lexeme.line, "static variable initializer cannot reference local variable or parameter '%.*s'", name.len, name.start);
            return INVALID_TYPE;
        }
        
        expr->sym = sym;
        return sym->var.type;
    } else if (sym->kind == SYMBOL_ENUM) {
        expr->sym = sym;
        return (ManoType) {
            .kind = TYPE_ENUM,
            .enum_type = {
                .enum_sym = sym,
            }
        };
    } else if (sym->kind == SYMBOL_FUN) {
        if (state->current_fun) {
            vector_push(&state->current_fun->callees, &sym);
        } else {
            vector_push(&state->root_callees, &sym);
        }
        expr->sym = sym;
        return sym->fun.type;
    } else {
        error(state, expr->id->lexeme.line, "identifier %.*s is not a variable", name.len, name.start);
        return INVALID_TYPE;    
    }
}

static ManoType analyze_assignment_expr(AnalyzerState *state, AssignmentExpr *expr) {
    expr->lhs = unwrap_grouping(expr->lhs);
    expr->value = unwrap_grouping(expr->value);

    if (!is_lvalue(expr->lhs)) {
        error(state, expr->lhs->lexeme.line, "expression %.*s is not assignable, lhs must be an lvalue", expr->lhs->lexeme.len, expr->lhs->lexeme.start);
        return INVALID_TYPE;
    }

    ManoType lhs = analyze_expr(state, expr->lhs);
    ManoType rhs = expr->value->type == EXPR_CONSTRUCT ? analyze_construct_expr(state, &expr->value->construct) : analyze_expr(state, expr->value);
    if (expr->value->type == EXPR_CONSTRUCT) {
        expr->value->type_info = rhs;
    }

    if (!coerce_types(lhs, rhs)) {
        error(state, expr->lhs->lexeme.line, "type mismatch: type of lhs (%s) is not compatible with type of rhs (%s)", get_type_name(state, lhs), get_type_name(state, rhs));
        return INVALID_TYPE;
    }

    return lhs;
}

static ManoType analyze_len_call_expr(AnalyzerState *state, CallExpr *expr, Expr *parent) {
    if (expr->arguments.size != 1) {
        error(state, expr->callee->lexeme.line, "argument mismatch: function len expects 1 arguments, provided %d", expr->arguments.size);
        return INVALID_TYPE;    
    }    

    Expr *arg = vector_at(&expr->arguments, 0);
    analyze_expr(state, arg);
    ManoType type = arg->type_info;

    if (type.kind != TYPE_ARRAY) {
        error(state, expr->callee->lexeme.line, "type mismatch: function len expects array as the argument, provided %s", get_type_name(state, type));
        return INVALID_TYPE;    
    }

    if (!type.array.is_slice) {
        parent->type = EXPR_LITERAL;
        parent->literal = (LiteralExpr) {
            .type = LIT_UNSIGNED_NUMBER,
            .num = type.array.size,
        };
    }
    
    return (ManoType) {
        .kind = TYPE_PRIMITIVE,
        .primitive = PRIMITIVE_U16,
    };
}

// static ManoType analyze_indirect_call_exor(AnalyzerState *state, CallExpr *expr, Expr *parent) {
//     ManoType type;
//     FunType funtype = type.fun;

//     if (expr->arguments.size != funtype.parameter_types.size) {
//         error(state, expr->callee->lexeme.line, "argument mismatch, function expects %d arguments, provided %d", funtype.parameter_types.size, expr->arguments.size);
//         return INVALID_TYPE;    
//     }

//     Vector params = funtype.parameter_types;
//     for (size_t i = 0; i < params.size; i++) {
//         Expr *arg = vector_at(&expr->arguments, i);
        
//         ManoType req_type = *((ManoType *) vector_at(&params, i));
//         ManoType arg_type = arg->type == EXPR_CONSTRUCT ? analyze_construct_expr(state, &arg->construct) : analyze_expr(state, arg);
//         if (arg->type == EXPR_CONSTRUCT) {
//             arg->type_info = arg_type;
//         }

//         if (!coerce_types(req_type, arg_type)) {
//             error(state, expr->callee->lexeme.line, "argument type mismatch, function %.*s expects argument (%.*s) of type %s, provided %s", name.len, name.start, param_sym->sym_name.len, param_sym->sym_name.start, get_type_name(state, req_type), get_type_name(state, arg_type));
//             return INVALID_TYPE;
//         }
//     }

//     return *funtype.return_type;
// }

static ManoType analyze_call_expr(AnalyzerState *state, CallExpr *expr, Expr *parent) {
    if (expr->callee->type == EXPR_IDENTIFIER && expr->callee->identifier.builtin && expr->callee->identifier.id->lexeme.len == 3 && strncmp(expr->callee->identifier.id->lexeme.start, "len", 3) == 0) {
        return analyze_len_call_expr(state, expr, parent);
    }

    ManoType callee_type = analyze_expr(state, expr->callee);

    if (callee_type.kind != TYPE_FUN) {
        error(state, expr->callee->lexeme.line, "lhs %.*s is not a function type", expr->callee->lexeme.len, expr->callee->lexeme.start);
        return INVALID_TYPE;    
    }

    FunType funtype = callee_type.fun;

    if (expr->arguments.size != funtype.parameter_types.size) {
        error(state, expr->callee->lexeme.line, "argument mismatch, function expects %d arguments, provided %d", funtype.parameter_types.size, expr->arguments.size);
        return INVALID_TYPE;    
    }

    Vector params = funtype.parameter_types;
    for (size_t i = 0; i < params.size; i++) {
        Expr *arg = vector_at(&expr->arguments, i);
        
        ManoType req_type = *((ManoType *) vector_at(&params, i));
        ManoType arg_type = arg->type == EXPR_CONSTRUCT ? analyze_construct_expr(state, &arg->construct) : analyze_expr(state, arg);
        if (arg->type == EXPR_CONSTRUCT) {
            arg->type_info = arg_type;
        }

        if (!coerce_types(req_type, arg_type)) {
            error(state, expr->callee->lexeme.line, "argument type mismatch, function expects argument of type %s, provided %s", get_type_name(state, req_type), get_type_name(state, arg_type));
            return INVALID_TYPE;
        }
    }
    
    Symbol *fun_sym = nullptr;
    if (expr->callee->type == EXPR_IDENTIFIER) {
        Symbol *sym = symbol_get_symbol(state->symbols, expr->callee->identifier.id->lexeme, expr->callee->identifier.builtin);
        if (sym->kind == SYMBOL_FUN) {
            fun_sym = sym;
        }
    }

    expr->funtype = funtype;
    expr->sym = fun_sym;
    return funtype.return_type == nullptr ? VOID_TYPE : *funtype.return_type;
}

// static ManoType analyze_call_expr(AnalyzerState *state, CallExpr *expr, Expr *parent) {
//     if (expr->callee->type != EXPR_IDENTIFIER) {
//         error(state, expr->callee->lexeme.line, "expression %.*s is not a function", expr->callee->lexeme.len, expr->callee->lexeme.start);
//         return INVALID_TYPE; 
//     }

//     StringSlice name = expr->callee->identifier.id->lexeme;
//     if (expr->callee->identifier.builtin && name.len == 3 && strncmp(name.start, "len", 3) == 0) {
//         return analyze_len_call_expr(state, expr, parent);
//     }

//     Symbol *sym = symbol_get_symbol(state->symbols, name, expr->callee->identifier.builtin);
//     expr->callee->identifier.sym = sym;

//     if (sym == nullptr) {
//         error(state, expr->callee->lexeme.line, "function %.*s not found in scope", name.len, name.start);
//         return INVALID_TYPE;
//     }

//     ManoType type;

//     if (sym->kind == SYMBOL_FUN) {
//         type = sym->fun.type;
//     } else if (sym->kind == SYMBOL_VAR) {
//         type = sym->var.type;
//         if (type.kind != TYPE_FUN) {
//             error(state, expr->callee->lexeme.line, "identifier %.*s is not a function", name.len, name.start);
//             return INVALID_TYPE;    
//         }
//     } else {
//         error(state, expr->callee->lexeme.line, "identifier %.*s is not a function", name.len, name.start);
//         return INVALID_TYPE;    
//     }

//     SymbolFun sym_fun = sym->fun;
//     FunDeclStmt *decl = sym->fun.stmt;

//     if (expr->arguments.size != decl->parameters.size) {
//         error(state, expr->callee->lexeme.line, "argument mismatch, function %.*s expects %d arguments, provided %d", name.len, name.start, decl->parameters.size, expr->arguments.size);
//         return INVALID_TYPE;    
//     }    
//     // check argument types
//     Vector params = sym->fun.params;
//     for (size_t i = 0; i < params.size; i++) {
//         Expr *arg = vector_at(&expr->arguments, i);
        
//         Symbol *param_sym = *((Symbol **) vector_at(&params, i));
//         ManoType req_type = param_sym->var.type;
//         ManoType arg_type = arg->type == EXPR_CONSTRUCT ? analyze_construct_expr(state, &arg->construct) : analyze_expr(state, arg);
//         if (arg->type == EXPR_CONSTRUCT) {
//             arg->type_info = arg_type;
//         }

//         if (!coerce_types(req_type, arg_type)) {
//             error(state, expr->callee->lexeme.line, "argument type mismatch, function %.*s expects argument (%.*s) of type %s, provided %s", name.len, name.start, param_sym->sym_name.len, param_sym->sym_name.start, get_type_name(state, req_type), get_type_name(state, arg_type));
//             return INVALID_TYPE;
//         }
//     }

//     if (sym->kind == SYMBOL_FUN) {
//         if (state->current_fun) {
//             vector_push(&state->current_fun->callees, &sym);
//         } else {
//             vector_push(&state->root_callees, &sym);
//         }
//     }

//     expr->sym = sym;
//     return sym_fun.return_sym == nullptr ? VOID_TYPE : sym_fun.return_sym->var.type;
// }

static ManoType analyze_index_expr(AnalyzerState *state, IndexExpr *expr) {
    expr->lhs = unwrap_grouping(expr->lhs);
    ManoType lhs = analyze_expr(state ,expr->lhs);

    if (lhs.kind != TYPE_ARRAY) {
        error(state, expr->lhs->lexeme.line, "cannot index %.*s, it is not an array", expr->lhs->lexeme.len, expr->lhs->lexeme.start);
        return INVALID_TYPE;
    }

    if (!is_lvalue(expr->lhs)) {
        error(state, expr->lhs->lexeme.line, "cannot index %.*s, it is not an lvalue", expr->lhs->lexeme.len, expr->lhs->lexeme.start);
        return INVALID_TYPE;
    }

    if (expr->idx->type == EXPR_RANGE) {
        ManoType t1 = analyze_expr(state, expr->idx->range.lhs);
        ManoType t2 = analyze_expr(state, expr->idx->range.rhs);

        if (t1.kind != TYPE_PRIMITIVE || t2.kind != TYPE_PRIMITIVE) {
            error(state, expr->lhs->lexeme.line, "invalid index range %.*s, lhs and rhs must be number but got %s and %s", expr->idx->lexeme.len, expr->idx->lexeme.start, get_type_name(state, t1), get_type_name(state, t2));
            return INVALID_TYPE;
        }

        ManoType slice = lhs;
        slice.array.is_slice = true;
        return slice;
    }

    ManoType idx = analyze_expr(state, expr->idx);
    if (idx.kind != TYPE_PRIMITIVE) {
        error(state, expr->lhs->lexeme.line, "invalid index %.*s, index must be number but got %s", expr->idx->lexeme.len, expr->idx->lexeme.start, get_type_name(state, idx));
        return INVALID_TYPE;
    }
    
    return *lhs.array.type;
}

static ManoType analyze_property_enum_expr(AnalyzerState *state, PropertyExpr *expr, ManoType type) {
    Symbol *sym = type.enum_type.enum_sym;
    EnumDeclStmt *stmt = sym->en.stmt;
    Vector variants = stmt->variants;

    EnumVariant *variant = nullptr;
    for (size_t i = 0; i < variants.size; i++) {
        EnumVariant *v = vector_at(&variants, i);

        if (sl_equal(v->identifier->lexeme, expr->identifier->lexeme)) {
            variant = v;
            break;
        }
    }

    if (variant == nullptr) {
        error(state, expr->identifier->lexeme.line, "enum %.*s has no variant '%.*s'", sym->sym_name.len, sym->sym_name.start, expr->identifier->lexeme.len, expr->identifier->lexeme.start);
        return INVALID_TYPE;
    }

    expr->variant = variant;
    return type;
}

static ManoType analyze_property_struct_expr(AnalyzerState *state, PropertyExpr *expr, ManoType type) {
    Symbol *sym = type.str.struct_sym;
    SymbolStruct *str = &sym->str;
    Vector fields = str->fields;
    StructField *field = nullptr;

    for (size_t i = 0; i < fields.size; i++) {
        StructField *f = vector_at(&fields, i);

        if (sl_equal(f->identifier->lexeme, expr->identifier->lexeme)) {
            field = f;
            break;
        }
    }

    if (field == nullptr) {
        error(state, expr->identifier->lexeme.line, "struct %.*s has no field '%.*s'", sym->sym_name.len, sym->sym_name.start, expr->identifier->lexeme.len, expr->identifier->lexeme.start);
        return INVALID_TYPE;
    }

    expr->field = field;
    return field->resolved_type;
}

static ManoType analyze_property_expr(AnalyzerState *state, PropertyExpr *expr) {
    ManoType lhs = analyze_expr(state, expr->lhs);

    if (lhs.kind == TYPE_STRUCT) {
        return analyze_property_struct_expr(state, expr, lhs);
    } else if (lhs.kind == TYPE_ENUM) {
        return analyze_property_enum_expr(state, expr, lhs);
    } else {
        error(state, expr->lhs->lexeme.line, "cannot access property of %.*s, it is not a struct or enum type", expr->lhs->lexeme.len, expr->lhs->lexeme.start);
        return INVALID_TYPE;
    }
}

static ManoType analyze_construct_expr(AnalyzerState *state, ConstructExpr *expr) {
    StringSlice name = expr->id->lexeme;
    Symbol *sym = symbol_get_symbol(state->symbols, name, expr->builtin);

    if (sym == nullptr) {
        error(state, expr->id->lexeme.line, "identifier %.*s not found in scope", name.len, name.start);
        return INVALID_TYPE;
    }
    if (sym->kind != SYMBOL_STRUCT) {
        error(state, expr->id->lexeme.line, "identifier %.*s is not a variable", name.len, name.start);
        return INVALID_TYPE;    
    }

    SymbolStruct str_sym = sym->str;

    for (size_t i = 0; i < expr->parameters.size; i++) {
        ConstructParameter *param = vector_at(&expr->parameters, i);

        for (size_t j = 0; j < str_sym.fields.size; j++) {
            StructField *field = vector_at(&str_sym.fields, j);

            if (sl_equal(param->id->lexeme, field->identifier->lexeme)) {
                param->field = field;
                break;
            }
        }

        if (param->field == nullptr) {
            error(state, param->id->lexeme.line, "struct %.*s has no field named %.*s", sym->sym_name.len, sym->sym_name.start, param->id->lexeme.len, param->id->lexeme.start);
            return INVALID_TYPE;
        }

        ManoType val_type = analyze_expr(state, param->value);
        if (!match_type(param->field->resolved_type, val_type)) {
            error(state, param->id->lexeme.line, "type mismatch: struct %.*s field named %.*s has type %s, but provided value of type %s", sym->sym_name.len, sym->sym_name.start, param->id->lexeme.len, param->id->lexeme.start, get_type_name(state, param->field->resolved_type), get_type_name(state, val_type));
            return INVALID_TYPE;
        }
    }

    return (ManoType) {
        .kind = TYPE_STRUCT,
        .str = {
            .struct_sym = sym,
        }
    };
}

static ManoType analyze_cast_expr(AnalyzerState *state, CastExpr *expr) {
    ManoType t1 = analyze_expr(state, expr->lhs);
    ManoType t2 = get_type(state->symbols, expr->cast_to->lexeme.line, expr->cast_to);

    if (t1.kind == TYPE_INVALID || t2.kind == TYPE_INVALID) {
        return INVALID_TYPE;
    }

    expr->resolved_cast_to = t2;

    if (t1.kind == TYPE_ARRAY && t2.kind == TYPE_ARRAY) {
        if ((get_type_size(*t1.array.type) == get_type_size(*t2.array.type))) {
            if (!t1.array.is_slice && !t2.array.is_slice && t1.array.size == t2.array.size) return t2;
            if (t2.array.is_slice) return t2;
        }
    }

    if (t1.kind != TYPE_ARRAY && t2.kind != TYPE_ARRAY && get_type_size(t1) == get_type_size(t2)) {
        return t2;
    }

    error(state, expr->cast_to->lexeme.line, "no suitable conversion exists from %s to %s", get_type_name(state, t1), get_type_name(state, t2));
    return INVALID_TYPE;
}

static ManoType analyze_binary_expr(AnalyzerState *state, BinaryExpr *expr) {
    ManoType t1 = analyze_expr(state, expr->left);
    ManoType t2 = analyze_expr(state, expr->right);

    if (t1.kind == TYPE_INVALID || t2.kind == TYPE_INVALID) {
        return INVALID_TYPE;
    }

    if (t1.kind != t2.kind) {
        error(state, expr->op->lexeme.line, "type mismatch, operator '%.*s' not applicable on operands of type '%s' and '%s'", expr->op->lexeme.len, expr->op->lexeme.start, get_type_name(state, t1), get_type_name(state, t2));
        return INVALID_TYPE;
    }
    
    if (t1.kind == TYPE_PRIMITIVE && t1.primitive != t2.primitive) {
        error(state, expr->op->lexeme.line, "type mismatch, operator '%.*s' not applicable on operands of type '%s' and '%s'", expr->op->lexeme.len, expr->op->lexeme.start, get_type_name(state, t1), get_type_name(state, t2));
        return INVALID_TYPE;
    }

    switch (expr->op->type) {
        case TOKEN_PLUS:
        case TOKEN_MINUS:
        case TOKEN_STAR:
        case TOKEN_SLASH:
        case TOKEN_PERCENT:
        case TOKEN_AMP:
        case TOKEN_PIPE:
        case TOKEN_CARET:
        case TOKEN_LESS_LESS:
        case TOKEN_GREATER_GREATER:
            return t1;
        case TOKEN_LESS:
        case TOKEN_GREATER:
        case TOKEN_LESS_EQUAL:
        case TOKEN_GREATER_EQUAL:
        case TOKEN_EQUAL_EQUAL:
        case TOKEN_BANG_EQUAL:
            return (ManoType) {
                .kind = TYPE_PRIMITIVE,
                .primitive = PRIMITIVE_BOOL,
            };
        case TOKEN_AMP_AMP:
        case TOKEN_PIPE_PIPE:
            if (t1.primitive != PRIMITIVE_BOOL) {
                error(state, expr->op->lexeme.line, "type mismatch, operator '%.*s' not applicable on operands of type '%s' and '%s'", expr->op->lexeme.len, expr->op->lexeme.start, get_type_name(state, t1), get_type_name(state, t2));
                return INVALID_TYPE;
            }
            return t1;
        default:
            assert(0 && "Unreachable code");
    }
}

static bool coerce_types(ManoType t1, ManoType t2) {
    if (t1.kind == TYPE_ARRAY && t2.kind == TYPE_ARRAY && t1.array.is_slice) return coerce_types(*t1.array.type, *t2.array.type);
    
    return match_type(t1, t2);
}

static bool match_type(ManoType t1, ManoType t2) {
    if (t1.kind == TYPE_INVALID || t2.kind == TYPE_INVALID) {
        return true;
    }

    if (t1.kind != t2.kind) {
        return false;
    }

    switch (t1.kind) {
        case TYPE_PRIMITIVE:
            return t1.primitive == t2.primitive;
        case TYPE_POINTER:
            return match_type(*t1.pointer.type, *t2.pointer.type);
        case TYPE_ARRAY:
            if (match_type(*t1.array.type, *t2.array.type) && (t1.array.is_slice == t2.array.is_slice)) {
                if (t1.array.is_slice) return true;
                else return (t1.array.size == t2.array.size);
            }
            return false;
        case TYPE_STRUCT:
            return t1.str.struct_sym == t2.str.struct_sym;
        case TYPE_ENUM:
            return t1.enum_type.enum_sym == t2.enum_type.enum_sym;
        case TYPE_FUN: {
            FunType f1 = t1.fun;
            FunType f2 = t2.fun;
            if (f1.parameter_types.size != f2.parameter_types.size) return false;
            if ((f1.return_type == nullptr && f2.return_type != nullptr) || (f1.return_type != nullptr && f2.return_type == nullptr)) return false;

            for (size_t i = 0; i < f1.parameter_types.size; i++) {
                ManoType *p1 = vector_at(&f1.parameter_types, i);
                ManoType *p2 = vector_at(&f2.parameter_types, i);

                if (!match_type(*p1, *p2)) return false;
            }

            if (f1.return_type != nullptr) {
                return match_type(*f1.return_type, *f2.return_type);
            }

            return true;
        }
        case TYPE_INVALID:
            return true;
        case TYPE_VOID:
            return true;
        }

    return false;
}

static const char *get_type_name(AnalyzerState *state, ManoType type) {
    switch (type.kind) {
        case TYPE_PRIMITIVE:
            switch (type.primitive) {
                case PRIMITIVE_I16:
                    return "i16";
                case PRIMITIVE_U16:
                    return "u16";
                case PRIMITIVE_BOOL:
                    return "bool";
            }
            break;
        case TYPE_POINTER: {
            const char *inner = get_type_name(state, *type.pointer.type);
            size_t size = sizeof(char) * (strlen(inner) + 2);
            char *buf = arena_alloc(&state->arena, size);
            snprintf(buf, size, "%s*", inner);
            return buf;
        }
        case TYPE_ARRAY: {
            const char *inner = get_type_name(state, *type.array.type);
            size_t size = type.array.is_slice
                         ? snprintf(NULL, 0, "%s[]", inner) + 1 
                         : snprintf(NULL, 0, "%s[%zu]", inner, type.array.size) + 1;
            char *buf = arena_alloc(&state->arena, size);
            if (type.array.is_slice) {
                snprintf(buf, size,  "%s[]", inner);
            } else {
                snprintf(buf, size,  "%s[%zu]", inner, type.array.size);
            }
            return buf;  
        }
        case TYPE_STRUCT: {
            StringSlice name = type.str.struct_sym->sym_name;

            char *buf = arena_alloc(&state->arena, name.len + 1);
            snprintf(buf, name.len + 1, "%.*s", (int) name.len, name.start);
            return buf;
        }
        case TYPE_ENUM: {
            StringSlice name = type.enum_type.enum_sym->sym_name;

            char *buf = arena_alloc(&state->arena, name.len + 1);
            snprintf(buf, name.len + 1, "%.*s", (int) name.len, name.start);
            return buf;
        }
        case TYPE_VOID:
            return "<void>";
        case TYPE_INVALID:
            return "<invalid>";
        case TYPE_FUN: {
            Vector sb = vector_new(sizeof(char));
            const char *prefix = "fun(";
            for (int i = 0; prefix[i]; i++) vector_push(&sb, &prefix[i]);

            for (size_t i = 0; i < type.fun.parameter_types.size; i++) {
                if (i > 0) {
                    const char *sep = ", ";
                    for (int j = 0; sep[j]; j++) vector_push(&sb, &sep[j]);
                }
                ManoType *param = vector_at(&type.fun.parameter_types, i);
                const char *p_name = get_type_name(state, *param);
                for (int j = 0; p_name[j]; j++) vector_push(&sb, &p_name[j]);
            }

            char close = ')';
            vector_push(&sb, &close);

            if (type.fun.return_type != nullptr && type.fun.return_type->kind != TYPE_VOID) {
                const char *arrow = " -> ";
                for (int j = 0; arrow[j]; j++) vector_push(&sb, &arrow[j]);
                const char *r_name = get_type_name(state, *type.fun.return_type);
                for (int j = 0; r_name[j]; j++) vector_push(&sb, &r_name[j]);
            }

            char nul = '\0';
            vector_push(&sb, &nul);

            char *buf = arena_alloc(&state->arena, sb.size);
            memcpy(buf, sb.buffer, sb.size);
            vector_free(&sb);
            return buf;
        }
    };
    return "<invalid>";
}

static bool is_lvalue(Expr *expr) {
    return (expr->type == EXPR_IDENTIFIER) || (expr->type == EXPR_UNARY && expr->unary.op->type == TOKEN_STAR) || (expr->type == EXPR_INDEX) || (expr->type == EXPR_PROPERTY);
}

static bool is_alphanumeric(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c >= '0' && c <= '9');
}

static Expr *unwrap_grouping(Expr *expr) {
    while (expr->type == EXPR_GROUPING) {
        expr = expr->grouping.expr;
    }

    return expr;
}

static char get_base36_char(unsigned int i) {
    static const char alphanum[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    
    return alphanum[i % 36];
}

static void get_next_asm_label(AnalyzerState *state, char *label) {
    int size = state->asm_label_count++;
    
    label[0] = 'u' + (size / (36 * 36));
    label[1] = get_base36_char(size / 36);
    label[2] = get_base36_char(size % 36);
    label[3] = '\0';
}

static void error(AnalyzerState *state, int line, const char *msg, ...) {
    state->had_error = true;

    va_list args;
    va_start(args, msg);

    fprintf(stderr, "ERROR at [line %d]: ", line);
    vfprintf(stderr, msg, args);
    fprintf(stderr, "\n");

    va_end(args);
}