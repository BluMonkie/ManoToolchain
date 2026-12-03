#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#include "codegen.h"
#include "common/arena.h"
#include "ast.h"
#include "defs.h"
#include "intrinsics.h"
#include "symbol_map.h"
#include "common/vector.h"
#include "intrinsics.inc"

static void emit_stmt_inst(CodegenState *state, Stmt *stmt);
static void emit_var_decl_inst(CodegenState *state, VarDeclStmt *stmt);
static void emit_fun_decl_inst(CodegenState *state, FunDeclStmt *stmt);
static void emit_asm_inst(CodegenState *state, AsmStmt *stmt);
static void emit_block_inst(CodegenState *state, BlockStmt *stmt);
static void emit_if_inst(CodegenState *state, IfStmt *stmt);
static void emit_while_inst(CodegenState *state, WhileStmt *stmt);

static void emit_expr_inst(CodegenState *state, Expr *expr);
static void emit_assignment_expr(CodegenState *state, AssignmentExpr *expr);
static void emit_binary_expr(CodegenState *state, BinaryExpr *expr);
static void emit_binary_add_expr(CodegenState *state, BinaryExpr *expr, const char *temp);
static void emit_binary_sub_expr(CodegenState *state, BinaryExpr *expr, const char *temp);
static void emit_binary_and_expr(CodegenState *state, BinaryExpr *expr, const char *temp);
static void emit_binary_comp_expr(CodegenState *state, BinaryExpr *expr, const char *temp);
static void emit_binary_arg_intr_expr(CodegenState *state, BinaryExpr *expr, const char *temp);
static void emit_unary_expr(CodegenState *state, UnaryExpr *expr);
static void emit_identifier_expr(CodegenState *state, IdentifierExpr *expr);
static void emit_literal_expr(CodegenState *state, LiteralExpr *expr);
static void emit_call_expr(CodegenState *state, CallExpr *expr);

static void emit_data_section(CodegenState *state);
static void emit_var_data_section(CodegenState *state);
static void emit_const_data_section(CodegenState *state);
static void emit_temp_data_section(CodegenState *state);
static void emit_address_data_section(CodegenState *state);
static void emit_function_section(CodegenState *state);

static void emit(CodegenState *state, ManoInst inst);

static const char *get_next_temporary(CodegenState *state);
static const char *pop_temporary(CodegenState *state);
static const char *get_next_label(CodegenState *state);
static const char *get_next_label_immediate(CodegenState *state);

static char get_base36_char(unsigned int i);
static const char *debug_message(CodegenState *state, const char *format, ...);

CodegenState codegen_new(Program *program, SymbolMap *symbols) {
    return (CodegenState) {
        .program = program,
        .instructions = vector_new(sizeof(ManoInst)),
        .symbols = symbols,
        .temporaries = vector_new_with_capacity(sizeof(char) * 4, 32),
        .arena = arena_new(),
    };
}

void codegen_free(CodegenState *state) {
    vector_free(&state->instructions);  
    vector_free(&state->temporaries);
    arena_drop(&state->arena);
} 

void emit_instructions(CodegenState *state) {
    emit(state, (ManoInst) {
        .type = INST_PSI_ORG,
        .argument = "100"
    });

    for (size_t i = 0; i < state->program->statements.size; i++) {
        Stmt *stmt = vector_at(&state->program->statements, i);
        if (stmt->type == STMT_PSEUDO_EN_BUILTIN) {
            state->is_builtin = true;
            continue;
        }
        if (stmt->type == STMT_PSEUDO_DIS_BUILTIN) {
            state->is_builtin = false;
            continue;
        }
        emit_stmt_inst(state, stmt);
    }

    emit(state, (ManoInst) {
        .type = INST_REG_HLT,
    });
    emit_function_section(state);
    emit_intrinsics(state);
    emit_data_section(state);
    emit(state, (ManoInst) { .type = INST_PSI_END });
}

static void emit_stmt_inst(CodegenState *state, Stmt *stmt) {
    switch (stmt->type) {
        case STMT_VARDECL:
            emit_var_decl_inst(state, &stmt->var_decl);
            break;
        case STMT_FUNDECL:
            emit_fun_decl_inst(state, &stmt->fun_decl);
            break;
        case STMT_EXPRESSION:
            emit_expr_inst(state, stmt->expr.expr);
            break;
        case STMT_ASM:
            emit_asm_inst(state, &stmt->asm);
            break;
        case STMT_BLOCK:
            emit_block_inst(state, &stmt->block);
            break;
        case STMT_IF:
            emit_if_inst(state, &stmt->if_stmt);
            break;
        case STMT_WHILE:
            emit_while_inst(state, &stmt->while_stmt);
            break;
        default:
            assert(0 && "Unreachable code");
    }
}

static void emit_var_decl_inst(CodegenState *state, VarDeclStmt *stmt) {
    if (stmt->initializer != nullptr) {
        emit_expr_inst(state, stmt->initializer);
        Symbol *sym = stmt->sym;
        emit(state, (ManoInst) {
            .type = INST_MEM_STA,
            .argument = sym->mangled,
            .comment = debug_message(state, "expr -> %.*s", stmt->identifier->lexeme.len, stmt->identifier->lexeme.start),
        });
    }
}

static void emit_fun_decl_inst(CodegenState *state, FunDeclStmt *stmt) {
    // TODO: Check if symbol is available
    // symbol_define_function(&state->symbols, stmt, state->is_builtin);
}

static void emit_block_inst(CodegenState *state, BlockStmt *stmt) {
    for (size_t i = 0; i < stmt->stmts.size; i++) {
        emit_stmt_inst(state, vector_at(&stmt->stmts, i));
    }
}

static void emit_if_inst(CodegenState *state, IfStmt *stmt) {
    emit_expr_inst(state, stmt->condition);
    const char *then_l = get_next_label(state);
    
    emit(state, (ManoInst) {
        .type = INST_REG_SZA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = then_l,
        .comment = debug_message(state, "if true -> then"),
    });
    if (stmt->else_arm != nullptr) {
        emit_stmt_inst(state, stmt->else_arm);
    }

    size_t bun_idx = state->instructions.size;
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .comment = debug_message(state, "end if"),
    });
    state->pending_label = then_l;
    emit_stmt_inst(state, stmt->then_arm);

    const char *end_l = get_next_label_immediate(state);
    ((ManoInst *) vector_at(&state->instructions, bun_idx))->argument = end_l;
    state->pending_label = end_l;
}

static void emit_while_inst(CodegenState *state, WhileStmt *stmt) {
    const char *start_l = get_next_label_immediate(state);
    const char *loop_l = get_next_label(state);
    const char *endl_l = get_next_label(state);

    state->pending_label = start_l;
    emit_expr_inst(state, stmt->condition);
    emit(state, (ManoInst) {
        .type = INST_REG_SZA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = loop_l,
        .comment = debug_message(state, "while true -> loop body"),
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = endl_l,
        .comment = debug_message(state, "while false -> exit loop"),
    });
    state->pending_label = loop_l;
    emit_stmt_inst(state, stmt->body);
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = start_l,
        .comment = debug_message(state, "repeat while loop"),
    });

    state->pending_label = endl_l;
}

static void emit_asm_inst(CodegenState *state, AsmStmt *stmt) {
    emit(state, (ManoInst) {
        .type = INST_ASM,
        .argument = stmt->substituted,
    });
}

static void emit_expr_inst(CodegenState *state, Expr *expr) {
    switch (expr->type) {
        case EXPR_BINARY:
            emit_binary_expr(state, &expr->binary);
            break;
        case EXPR_ASSIGNMENT:
            emit_assignment_expr(state, &expr->assignment);
            break;
        case EXPR_LITERAL:
            emit_literal_expr(state, &expr->literal);
            break;
        case EXPR_GROUPING:
            emit_expr_inst(state, expr->grouping.expr);
            break;
        case EXPR_IDENTIFIER:
            emit_identifier_expr(state, &expr->identifier);
            break;
        case EXPR_UNARY:
            emit_unary_expr(state, &expr->unary);
            break;
        case EXPR_CALL:
            emit_call_expr(state, &expr->call);
            break;
    }
}

static void emit_assignment_expr(CodegenState *state, AssignmentExpr *expr) {
    if (expr->lhs->type == EXPR_IDENTIFIER) {
        emit_expr_inst(state, expr->value);
        emit(state, (ManoInst) {
            .type = INST_MEM_STA,
            .argument = expr->lhs->identifier.sym->mangled,
            .comment = debug_message(state, "%.*s = AC", expr->lhs->lexeme.len, expr->lhs->lexeme.start),
        });
        return;
    }
    
    assert(expr->lhs->type == EXPR_UNARY && expr->lhs->unary.op->type == TOKEN_STAR);

    const char *temp = get_next_temporary(state);
    emit_expr_inst(state, expr->lhs->unary.operand);
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
    });
    
    emit_expr_inst(state, expr->value);
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
        .indirect = true,
        .comment = debug_message(state, "%.*s = AC", expr->lhs->lexeme.len, expr->lhs->lexeme.start),
    });

    pop_temporary(state);
}

static void emit_binary_expr(CodegenState *state, BinaryExpr *expr) {
    emit_expr_inst(state, expr->left);
    
    const char *temp = get_next_temporary(state);
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
    });

    emit_expr_inst(state, expr->right);


    switch (expr->op->type) {
        case TOKEN_PLUS:
            emit_binary_add_expr(state, expr, temp);
            break;
        case TOKEN_MINUS:
            emit_binary_sub_expr(state, expr, temp);
            break;
        case TOKEN_AMP:
            emit_binary_and_expr(state, expr, temp);
            break;
        case TOKEN_LESS:
        case TOKEN_LESS_EQUAL:
        case TOKEN_GREATER:
        case TOKEN_GREATER_EQUAL:
        case TOKEN_EQUAL_EQUAL:
        case TOKEN_BANG_EQUAL:
            emit_binary_comp_expr(state, expr, temp);
            break;
        case TOKEN_STAR:
        case TOKEN_SLASH:
        case TOKEN_PERCENT:
        case TOKEN_LESS_LESS:
        case TOKEN_GREATER_GREATER:
        case TOKEN_CARET:
        case TOKEN_PIPE:
            emit_binary_arg_intr_expr(state, expr, temp);
            break;
        default:
            assert(0 && "unreachable code");
    }

    pop_temporary(state);
}

static void emit_binary_add_expr(CodegenState *state, BinaryExpr *expr, const char *temp) {
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = temp,
    });
}

static void emit_binary_sub_expr(CodegenState *state, BinaryExpr *expr, const char *temp) {
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });

    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = temp,
    });
}

static void emit_binary_and_expr(CodegenState *state, BinaryExpr *expr, const char *temp) {
    emit(state, (ManoInst) {
        .type = INST_MEM_AND,
        .argument = temp,
    });
}

static void emit_binary_comp_expr(CodegenState *state, BinaryExpr *expr, const char *temp) {
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = temp,
    });
    
    const char *jmp_label;

    switch (expr->op->type) {
        case TOKEN_LESS:
            jmp_label = enable_intrinsic(state, INT_CMP_LS);
            break;
        case TOKEN_GREATER:
            jmp_label = enable_intrinsic(state, INT_CMP_GR);
            break;
        case TOKEN_LESS_EQUAL:
            jmp_label = enable_intrinsic(state, INT_CMP_LS_EQ);
            break;
        case TOKEN_GREATER_EQUAL:
            jmp_label = enable_intrinsic(state, INT_CMP_GR_EQ);
            break;
        case TOKEN_EQUAL_EQUAL:
            jmp_label = enable_intrinsic(state, INT_CMP_EQ);
            break;
        case TOKEN_BANG_EQUAL:
            jmp_label = enable_intrinsic(state, INT_CMP_NEQ);
            break;
        default:
            assert(0 && "Unreachable");
    }

    emit(state, (ManoInst) {
        .type = INST_MEM_BSA,
        .argument = jmp_label,
    });
}

static void emit_binary_arg_intr_expr(CodegenState *state, BinaryExpr *expr, const char *temp) {
    Intrinsic intr;
    switch (expr->op->type) {
        case TOKEN_STAR:
            intr = INT_ARTH_MUL;
            break;
        case TOKEN_SLASH:
            intr = INT_ARTH_DIV;
            break;
        case TOKEN_PERCENT:
            intr = INT_ARTH_REM;
            break;
        case TOKEN_LESS_LESS:
            intr = INT_BIT_LSH;
            break;
        case TOKEN_GREATER_GREATER:
            intr = INT_BIT_RSH;
            break;
        case TOKEN_PIPE:
            intr = INT_BIT_OR;
            break;
        case TOKEN_CARET:
            intr = INT_BIT_XOR;
            break;
        default:
            assert(0 && "Unreachable code");
    }

    const char *label = enable_intrinsic(state, intr);

    const char *slot = get_intrinsic_arg(state, intr);
    const char *t1 = get_next_temporary(state);
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = t1,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = temp,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = slot,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = t1,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BSA,
        .argument = label,
    });
    pop_temporary(state);
}

static void emit_unary_expr(CodegenState *state, UnaryExpr *expr) {
    if (expr->op->type == TOKEN_AMP) {
        Expr *inner = expr->operand;

        if (inner->type == EXPR_UNARY) {
            // case &(*p)
            emit_expr_inst(state, inner->unary.operand);
        } else {
            // case &p
            Symbol *sym = inner->identifier.sym;
            const char *addr = symbol_get_map_address(state->symbols, sym->mangled);
    
            emit(state, (ManoInst) {
                .type = INST_MEM_LDA,
                .argument = addr,
            });
        }

        return;
    } 

    emit_expr_inst(state, expr->operand);
    switch (expr->op->type) {
        case TOKEN_PLUS:
            break;
        case TOKEN_MINUS:
            emit(state, (ManoInst) {
                .type = INST_REG_CMA,
            });
            emit(state, (ManoInst) {
                .type = INST_REG_INC,
            });
            break;
        case TOKEN_TILDE:
            emit(state, (ManoInst) {
                .type = INST_REG_CMA,
            });
            break;
        case TOKEN_STAR:
            const char *temp = get_next_temporary(state);
            emit(state, (ManoInst) {
                .type = INST_MEM_STA,
                .argument = temp,
            }); 
            emit(state, (ManoInst) {
                .type = INST_MEM_LDA,
                .argument = temp,
                .indirect = true,
            });
            pop_temporary(state);
            break;
        default:
            assert(0 && "Unreachable code\n");
    }
}

static void emit_identifier_expr(CodegenState *state, IdentifierExpr *expr) {
    // const char *label = symbol_get_map_symbol(&state->symbols, expr->id->lexeme, expr->builtin);
    const char *label = expr->sym->mangled;
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = label,
        .comment = debug_message(state, "load %.*s", expr->id->lexeme.len, expr->id->lexeme.start),
    });
}

static void emit_literal_expr(CodegenState *state, LiteralExpr *expr) {
    const char *label = symbol_get_map_const(state->symbols, expr->num);
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = label,
    });
}

static void emit_call_expr(CodegenState *state, CallExpr *expr) {
    Symbol *sym = expr->sym;
    SymbolFun *sym_fun = &sym->fun;

    for (size_t i = 0; i < expr->arguments.size; i++) {
        Expr *arg = vector_at(&expr->arguments, i);

        emit_expr_inst(state, arg);
        emit(state, (ManoInst) {
            .type = INST_MEM_STA,
            .argument = get_next_temporary(state),
        });
    }

    for (size_t i = sym_fun->params.size; i > 0; i--) {
        Symbol *param_sym = *((Symbol **) vector_at(&sym_fun->params, i - 1));

        emit(state, (ManoInst) {
            .type = INST_MEM_LDA,
            .argument = pop_temporary(state),  
        });
        emit(state, (ManoInst) {
            .type = INST_MEM_STA,
            .argument = param_sym->mangled,
            .comment = debug_message(state, "arg %.*s", param_sym->sym_name.len, param_sym->sym_name.start),
        });
    }

    emit(state, (ManoInst) {
        .type = INST_MEM_BSA,
        .argument = sym->mangled,
        .comment = debug_message(state, "call %.*s", expr->callee->lexeme.len, expr->callee->lexeme.start),
    });
}

static void emit_data_section(CodegenState *state) {
    emit_var_data_section(state);
    emit_const_data_section(state);
    emit_temp_data_section(state);
    emit_address_data_section(state);
}

static void emit_var_data_section(CodegenState *state) {
    for (size_t i = 0; i < state->symbols->symbol_map.size; i++) {
        Symbol *sym = *((Symbol **) vector_at(&state->symbols->symbol_map, i));
        if (sym->kind != SYMBOL_VAR) continue;

        emit(state, (ManoInst) {
            .type = INST_PSI_DEC,
            .label = sym->mangled,
            .argument = "0",
            .comment = debug_message(state, "var %.*s", sym->sym_name.len, sym->sym_name.start),
        });
    }
}


static void emit_const_data_section(CodegenState *state) {
    for (size_t i = 0; i < state->symbols->const_map.size; i++) {
        ConstPair *pair = vector_at(&state->symbols->const_map, i);

        emit(state, (ManoInst) {
            .type = INST_PSI_DEC,
            .label = pair->mangled,
            .argument = pair->value_str,
            .comment = debug_message(state, "constant %s", pair->value_str),
        });
    }
}

static void emit_temp_data_section(CodegenState *state) {
    for (size_t i = 0; i < state->temporaries.size; i++) {
        char *label = vector_at(&state->temporaries, i);

        emit(state, (ManoInst) {
            .type = INST_PSI_DEC,
            .label = label,
            .argument = "0",
            .comment = debug_message(state, "temp %s", label),
        });
    }
}

static void emit_address_data_section(CodegenState *state) {
    for (size_t i = 0; i < state->symbols->address_map.size; i++) {
        AddressEntry *entry = vector_at(&state->symbols->address_map, i);
        const char *label = entry->label;
        const char *address = entry->address;

        emit(state, (ManoInst) {
            .type = INST_MEM_AND,
            .label = label,
            // .argument = address,
            .argument = address,
            .comment = debug_message(state, "address %s", label),
        });
    }
}

static void emit_function_section(CodegenState *state) {
    for (size_t i = 0; i < state->symbols->symbol_map.size; i++) {
        Symbol *sym = *((Symbol **) vector_at(&state->symbols->symbol_map, i));
        if (sym->kind != SYMBOL_FUN) continue;
        SymbolFun *fun_sym = &sym->fun;

        FunDeclStmt *stmt = fun_sym->stmt;
        const char *label = sym->mangled;

        emit(state, (ManoInst) {
            .type = INST_PSI_HEX,
            .label = label,
            .argument = "0",
            .comment = debug_message(state, "fun %s%.*s", sym->is_builtin ? "@" : "", stmt->identifier->lexeme.len, stmt->identifier->lexeme.start),
        });
        emit_block_inst(state, stmt->body);
        if (stmt->output != nullptr) {
            emit(state, (ManoInst) {
                .type = INST_MEM_LDA,
                .argument = fun_sym->return_sym->mangled,
            });
        }
        emit(state, (ManoInst) {
            .type = INST_MEM_BUN,
            .argument = label,
            .indirect = true,
            .comment = debug_message(state, "return %.*s", stmt->identifier->lexeme.len, stmt->identifier->lexeme.start),
        });
    }
}

static const char *get_next_temporary(CodegenState *state) {
    size_t slot = state->temp_depth++;
    if (slot < state->temporaries.size) {
        return vector_at(&state->temporaries, slot);
    }
    
    char label[4];
    label[0] = 't';
    label[1] = get_base36_char(slot / 36);
    label[2] = get_base36_char(slot % 36);
    label[3] = '\0';
    
    vector_push(&state->temporaries, label);
    return vector_at(&state->temporaries, state->temporaries.size - 1);
}

static const char *get_next_label(CodegenState *state) {
    int size = state->label_count++;
    
    char label[4];

    label[0] = 'm' + (size / (36 * 36));
    label[1] = get_base36_char(size / 36);
    label[2] = get_base36_char(size % 36);
    label[3] = '\0';

    return arena_alloc_type(&state->arena, sizeof(char) * 4, label);
}

static const char *get_next_label_immediate(CodegenState *state) {
    if (state->pending_label != nullptr) {
        const char *label = state->pending_label;
        state->pending_label = nullptr;
        return label;
    }
    return get_next_label(state);
}

static const char *pop_temporary(CodegenState *state) {
    if (state->temp_depth == 0) return nullptr;
    return vector_at(&state->temporaries, --state->temp_depth);
}

static void emit(CodegenState *state, ManoInst inst) {
    if (state->pending_label != nullptr) {
        assert(inst.label == nullptr && "Pending label collided with explicit instruction label!");

        inst.label = state->pending_label;
        state->pending_label = nullptr;
    }
    vector_push(&state->instructions, &inst);
}

static char get_base36_char(unsigned int i) {
    static const char alphanum[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    
    return alphanum[i % 36];
}

static const char *debug_message(CodegenState *state, const char *format, ...) {
    if (!state->debug) return nullptr;

    va_list args, args_copy;
    
    va_start(args, format);
    va_copy(args_copy, args);

    int length = vsnprintf(NULL, 0, format, args_copy);
    va_end(args_copy);

    // Check for formatting errors
    if (length < 0) {
        va_end(args);
        return "";
    }

    char *buffer = arena_alloc(&state->arena, (size_t)length + 1);
    vsnprintf(buffer, (size_t)length + 1, format, args);
    va_end(args);

    return buffer;
}