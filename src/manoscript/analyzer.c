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

static void analyze_stmt(AnalyzerState *state, Stmt *stmt);
static void analyze_var_decl(AnalyzerState *state, VarDeclStmt *stmt);
static void analyze_fun_decl(AnalyzerState *state, FunDeclStmt *stmt);
static void analyze_asm(AnalyzerState *state, AsmStmt *stmt);
static void analyze_if(AnalyzerState *state, IfStmt *stmt);
static void analyze_while(AnalyzerState *state, WhileStmt *stmt);
static void analyze_block(AnalyzerState *state, BlockStmt *stmt);

static ManoType analyze_expr(AnalyzerState *state, Expr *expr);
static ManoType analyze_literal_expr(LiteralExpr *expr);
static ManoType analyze_unary_expr(AnalyzerState *state, UnaryExpr *expr);
static ManoType analyze_grouping_expr(AnalyzerState *state, GroupingExpr *expr);
static ManoType analyze_identifier_expr(AnalyzerState *state, IdentifierExpr *expr);
static ManoType analyze_assignment_expr(AnalyzerState *state, AssignmentExpr *expr);
static ManoType analyze_call_expr(AnalyzerState *state, CallExpr *expr);
static ManoType analyze_binary_expr(AnalyzerState *state, BinaryExpr *expr);

static bool match_type(ManoType t1, ManoType t2);
static const char *get_type_name(ManoType type);
static bool is_alphanumeric(char c);
static void error(AnalyzerState *state, int line, const char *msg, ...);

AnalyzerState analyzer_new(Program program, SymbolMap *symbols) {
    return (AnalyzerState) {
        .program = program,
        .symbols = symbols,
        .arena = arena_new(),
        .had_error = false,
        .is_builtin = false,
    };
}

void analyzer_free(AnalyzerState *state) {
    arena_drop(&state->arena);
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
        case STMT_EXPRESSION:
            analyze_expr(state, stmt->expr.expr);
            break;
        default:
            assert(0 && "Unreachable code");
    }
}

static void analyze_var_decl(AnalyzerState *state, VarDeclStmt *stmt) {
    StringSlice name = stmt->identifier->lexeme;

    if (symbol_exists_in_current_scope(state->symbols, name, state->is_builtin)) {
        error(state, stmt->identifier->line, "variable '%.*s' already defined in scope, previous definition at line %d", name.len, name.start, symbol_get_symbol(state->symbols, name, state->is_builtin)->var.stmt->identifier->line);
        return;
    }
    symbol_define_var(state->symbols, stmt, state->is_builtin);
    if (stmt->initializer != nullptr) {
        ManoType expr_type = analyze_expr(state, stmt->initializer);
        
        if (expr_type.kind == TYPE_INVALID) return;
        if (!match_type(expr_type, symbol_get_symbol(state->symbols, stmt->identifier->lexeme, state->is_builtin)->var.type)) {
            error(state, stmt->identifier->line, "type mismatch, expected %.*s, but expression evaluated to %s", stmt->type_identifier->lexeme.len, stmt->type_identifier->lexeme.start, get_type_name(expr_type));
        }
    }

    stmt->sym = symbol_get_symbol(state->symbols, stmt->identifier->lexeme, state->is_builtin);
}

static void analyze_fun_decl(AnalyzerState *state, FunDeclStmt *stmt) {
    StringSlice name = stmt->identifier->lexeme;

    if (symbol_exists_in_current_scope(state->symbols, name, state->is_builtin)) {
        error(state, stmt->identifier->line, "function '%.*s' already defined in scope, previous definition at line %d", name.len, name.start, symbol_get_symbol(state->symbols, name, state->is_builtin)->fun.stmt->identifier->line);
        return;
    }
    symbol_define_function(state->symbols, stmt, state->is_builtin);
    analyze_block(state, stmt->body);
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
    StringSlice asm = stmt->asm->lexeme;
    const char *end = asm.start + asm.len;
    Vector sb = vector_new_with_capacity(sizeof(char), asm.len);

    const char *c = asm.start;
    int line = stmt->asm->line;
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
}

static void analyze_if(AnalyzerState *state, IfStmt *stmt) {
    ManoType t1 = analyze_expr(state, stmt->condition);
    if (t1.kind != TYPE_PRIMITVE || (t1.primitive != PRIMITIVE_BOOL && t1.primitive != PRIMITIVE_I16 && t1.primitive != PRIMITIVE_U16)) {
        // TODO: pass the correct line
        error(state, 0, "if statement condition type mismatch, expected bool, i16 or u16, got %s", get_type_name(t1));
    }

    analyze_stmt(state, stmt->then_arm);
    if (stmt->else_arm != nullptr) {
        analyze_stmt(state, stmt->else_arm);
    }
}

static void analyze_while(AnalyzerState *state, WhileStmt *stmt) {
    ManoType t1 = analyze_expr(state, stmt->condition);
    if (t1.kind != TYPE_PRIMITVE || (t1.primitive != PRIMITIVE_BOOL && t1.primitive != PRIMITIVE_I16 && t1.primitive != PRIMITIVE_U16)) {
        // TODO: pass the correct line
        error(state, 0, "while statement condition type mismatch, expected bool, i16 or u16, got %s", get_type_name(t1));
    }

    analyze_stmt(state, stmt->body);
}

static ManoType analyze_expr(AnalyzerState *state, Expr *expr) {
    switch (expr->type) {
        case EXPR_LITERAL:
            return analyze_literal_expr(&expr->literal);
        case EXPR_UNARY:
            return analyze_unary_expr(state, &expr->unary);
        case EXPR_GROUPING:
            return analyze_grouping_expr(state, &expr->grouping);
        case EXPR_IDENTIFIER:
            return analyze_identifier_expr(state, &expr->identifier);
        case EXPR_ASSIGNMENT:
            return analyze_assignment_expr(state, &expr->assignment);
        case EXPR_CALL:
            return analyze_call_expr(state, &expr->call);
        case EXPR_BINARY:
            return analyze_binary_expr(state, &expr->binary);
    }
    return INVALID_TYPE;
}

static ManoType analyze_literal_expr(LiteralExpr *expr) {
    switch (expr->type) {
        case LIT_NUMBER:
            return (ManoType) {
                .kind = TYPE_PRIMITVE,
                .primitive = PRIMITIVE_I16,
            };
    }

    return INVALID_TYPE;
}

static ManoType analyze_unary_expr(AnalyzerState *state, UnaryExpr *expr) {
    return analyze_expr(state, expr->operand);
}

static ManoType analyze_grouping_expr(AnalyzerState *state, GroupingExpr *expr) {
    return analyze_expr(state, expr->expr);
}

static ManoType analyze_identifier_expr(AnalyzerState *state, IdentifierExpr *expr) {
    StringSlice name = expr->id->lexeme;
    Symbol *sym = symbol_get_symbol(state->symbols, name, expr->builtin);

    if (sym == nullptr) {
        error(state, expr->id->line, "identifier %.*s not found in scope", name.len, name.start);
        return INVALID_TYPE;
    }
    if (sym->kind != SYMBOL_VAR) {
        error(state, expr->id->line, "identifier %.*s is not a variable", name.len, name.start);
        return INVALID_TYPE;    
    }

    expr->sym = sym;
    return sym->var.type;
}

static ManoType analyze_assignment_expr(AnalyzerState *state, AssignmentExpr *expr) {
    StringSlice name = expr->id->lexeme;
    Symbol *sym = symbol_get_symbol(state->symbols, name, expr->builtin);

    if (sym == nullptr) {
        error(state, expr->id->line, "identifier %.*s not found in scope", name.len, name.start);
        return INVALID_TYPE;
    }
    if (sym->kind != SYMBOL_VAR) {
        error(state, expr->id->line, "identifier %.*s is not a variable", name.len, name.start);
        return INVALID_TYPE;    
    }

    ManoType rhs = analyze_expr(state, expr->value);
    if (!match_type(sym->var.type, rhs)) {
        error(state, expr->id->line, "type mismatch: type of lhs (%s) is not compatible with type of rhs (%s)", get_type_name(sym->var.type), get_type_name(rhs));
        return INVALID_TYPE;
    }

    expr->sym = sym;
    return sym->var.type;
}

static ManoType analyze_call_expr(AnalyzerState *state, CallExpr *expr) {
    StringSlice name = expr->callee->lexeme;
    Symbol *sym = symbol_get_symbol(state->symbols, name, expr->builtin);

    if (sym == nullptr) {
        error(state, expr->callee->line, "function %.*s not found in scope", name.len, name.start);
        return INVALID_TYPE;
    }
    if (sym->kind != SYMBOL_FUN) {
        error(state, expr->callee->line, "identifier %.*s is not a function", name.len, name.start);
        return INVALID_TYPE;    
    }

    SymbolFun sym_fun = sym->fun;
    FunDeclStmt *decl = sym->fun.stmt;

    if (expr->arguments.size != decl->parameters.size) {
        error(state, expr->callee->line, "argument mismatch, function %.*s expects %d arguments, provided %d", name.len, name.start, decl->parameters.size, expr->arguments.size);
        return INVALID_TYPE;    
    }    
    // check argument types
    Vector params = sym->fun.params;
    for (size_t i = 0; i < params.size; i++) {
        Expr *arg = vector_at(&expr->arguments, i);
        
        Symbol *param_sym = *((Symbol **) vector_at(&params, i));
        ManoType req_type = param_sym->var.type;
        ManoType arg_type = analyze_expr(state, arg);

        if (!match_type(req_type, arg_type)) {
            error(state, expr->callee->line, "argument type mismatch, function %.*s expects argument (%.*s) of type %s, provided %s", name.len, name.start, param_sym->sym_name.len, param_sym->sym_name.start, get_type_name(req_type), get_type_name(arg_type));
            return INVALID_TYPE;
        }
    }

    expr->sym = sym;
    return sym_fun.return_sym == nullptr ? VOID_TYPE : sym_fun.return_sym->var.type;
}

static ManoType analyze_binary_expr(AnalyzerState *state, BinaryExpr *expr) {
    ManoType t1 = analyze_expr(state, expr->left);
    ManoType t2 = analyze_expr(state, expr->right);

    if (t1.kind == TYPE_INVALID || t2.kind == TYPE_INVALID) {
        return INVALID_TYPE;
    }

    if (t1.kind != t2.kind) {
        error(state, expr->op->line, "type mismatch, operator '%.*s' not applicable on operands of type '%s' and '%s'", expr->op->lexeme.len, expr->op->lexeme.start, get_type_name(t1), get_type_name(t2));
        return INVALID_TYPE;
    }
    if (t1.kind == TYPE_PRIMITVE && t1.primitive != t2.primitive) {
        error(state, expr->op->line, "type mismatch, operator '%.*s' not applicable on operands of type '%s' and '%s'", expr->op->lexeme.len, expr->op->lexeme.start, get_type_name(t1), get_type_name(t2));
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
                .kind = TYPE_PRIMITVE,
                .primitive = PRIMITIVE_BOOL,
            };
        default:
            assert(0 && "Unreachable code");
    }
}

static bool match_type(ManoType t1, ManoType t2) {
    if (t1.kind == TYPE_INVALID || t2.kind == TYPE_INVALID) {
        return true;
    }

    if (t1.kind != t2.kind) {
        return false;
    }

    switch (t1.kind) {
        case TYPE_PRIMITVE:
            return t1.primitive == t2.primitive;
        case TYPE_INVALID:
            return true;
        case TYPE_VOID:
            return true;
    }

    return false;
}

static const char *get_type_name(ManoType type) {
    switch (type.kind) {
        case TYPE_PRIMITVE:
            switch (type.primitive) {
                case PRIMITIVE_I16:
                    return "i16";
                case PRIMITIVE_U16:
                    return "u16";
                case PRIMITIVE_BOOL:
                    return "bool";
            }
            break;
        case TYPE_VOID:
            return "<void>";
        case TYPE_INVALID:
            return "<invalid>";
    };
    return "<invalid>";
}

static bool is_alphanumeric(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c >= '0' && c <= '9');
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