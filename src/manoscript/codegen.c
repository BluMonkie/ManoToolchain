#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>

#include "codegen.h"
#include "common/arena.h"
#include "ast.h"
#include "defs.h"
#include "intrinsics.h"
#include "symbol_map.h"
#include "common/vector.h"
#include "intrinsics.inc"

typedef struct {
    const char *start;
    const char *end;
} LoopLabel;

static void emit_stmt_inst(CodegenState *state, Stmt *stmt);
static void emit_var_decl_inst(CodegenState *state, VarDeclStmt *stmt);
static void emit_asm_inst(CodegenState *state, AsmStmt *stmt);
static void emit_block_inst(CodegenState *state, BlockStmt *stmt);
static void emit_if_inst(CodegenState *state, IfStmt *stmt);
static void emit_while_inst(CodegenState *state, WhileStmt *stmt);
static void emit_repeat_inst(CodegenState *state, RepeatStmt *stmt);
static void emit_break_inst(CodegenState *state);
static void emit_continue_inst(CodegenState *state);
static void emit_return_inst(CodegenState *state);

static void emit_expr_inst(CodegenState *state, Expr *expr);
static void emit_expr_into(CodegenState *state, Expr *expr, ManoType *target_type, const char *dest_direct, const char *dest_addr);
static void emit_assignment_expr(CodegenState *state, AssignmentExpr *expr);
static void emit_binary_expr(CodegenState *state, BinaryExpr *expr);
static void emit_binary_add_expr(CodegenState *state, const char *temp);
static bool emit_try_binary_fast_add_expr(CodegenState *state, BinaryExpr *expr);
static void emit_binary_sub_expr(CodegenState *state, const char *temp, bool indirect);
static bool emit_try_binary_fast_sub_expr(CodegenState *state, BinaryExpr *expr);
static void emit_binary_and_expr(CodegenState *state, const char *temp);
static bool emit_try_binary_fast_and_expr(CodegenState *state, BinaryExpr *expr);
static void emit_binary_comp_expr(CodegenState *state, BinaryExpr *expr);
static void emit_binary_arg_intr_expr(CodegenState *state, BinaryExpr *expr, const char *temp);
static void emit_binary_logical_or(CodegenState *state, BinaryExpr *expr);
static void emit_binary_logical_and(CodegenState *state, BinaryExpr *expr);
static void emit_unary_expr(CodegenState *state, UnaryExpr *expr);
static void emit_identifier_expr(CodegenState *state, IdentifierExpr *expr);
static void emit_literal_expr(CodegenState *state, LiteralExpr *expr);
static void emit_call_expr(CodegenState *state, CallExpr *expr);
static void emit_slice_expr(CodegenState *state, IndexExpr *expr, const char *dest);
static void emit_index_expr(CodegenState *state, IndexExpr *expr);
static void emit_property_expr(CodegenState *state, PropertyExpr *expr);
static void emit_construct_expr_into(CodegenState *state, ConstructExpr *expr, const char *dest);
static void emit_cast_expr(CodegenState *state, CastExpr *expr);
static void emit_arr_to_slice(CodegenState *state, const char *src, uint16_t size, const char *dest);

static void emit_data_section(CodegenState *state);
static void emit_static_initializers(CodegenState *state);
static void emit_var_data_section(CodegenState *state);
static void emit_const_data_section(CodegenState *state);
static void emit_temp_data_section(CodegenState *state);
static void emit_address_data_section(CodegenState *state);
static void emit_function_section(CodegenState *state);

static void set_pending_label(CodegenState *state, const char *label);
static void emit(CodegenState *state, ManoInst inst);
static bool get_address_of_expr(CodegenState *state, Expr *expr, const char **out);
static void emit_memcpy_from_address(CodegenState *state, const char *src, const char *dest, size_t N);

static const char *get_next_temporary(CodegenState *state);
static const char *pop_temporary(CodegenState *state);
static const char *get_next_label(CodegenState *state);
static const char *get_next_label_immediate(CodegenState *state);

static char get_base36_char(unsigned int i);
static char *char_to_num_str(char c);
static inline bool log2_if_pow2(size_t n, uint16_t *out_log2);
static const char *debug_message(CodegenState *state, const char *format, ...);

CodegenState codegen_new(Program *program, SymbolMap *symbols) {
    return (CodegenState) {
        .program = program,
        .instructions = vector_new(sizeof(ManoInst)),
        .symbols = symbols,
        .temporaries = vector_new_with_capacity(sizeof(char) * 4, 4096),
        .arena = arena_new(),
        .loop_labels = vector_new(sizeof(LoopLabel)),
    };
}

void codegen_free(CodegenState *state) {
    vector_free(&state->temporaries);
    vector_free(&state->loop_labels);
    arena_drop(&state->arena);
} 

void emit_instructions(CodegenState *state) {
    emit(state, (ManoInst) {
        .type = INST_PSI_ORG,
        .argument = "2"
    });

    emit_static_initializers(state);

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

    state->temp_depth = state->temporaries.size;
    emit_function_section(state);
    emit_intrinsics(state);
    emit_data_section(state);
    emit(state, (ManoInst) { .type = INST_PSI_END });
}

static void emit_stmt_inst(CodegenState *state, Stmt *stmt) {
    switch (stmt->type) {
        case STMT_VARDECL:
            if (stmt->var_decl.is_static) return;
            emit_var_decl_inst(state, &stmt->var_decl);
            break;
        case STMT_FUNDECL:
        case STMT_STRUCTDECL:
        case STMT_ENUMDECL:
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
        case STMT_REPEAT:
            emit_repeat_inst(state, &stmt->repeat);
            break;
        case STMT_BREAK:
            emit_break_inst(state);
            break;
        case STMT_CONTINUE:
            emit_continue_inst(state);
            break;
        case STMT_RETURN:
            emit_return_inst(state);
            break;
        case STMT_PSEUDO_EN_BUILTIN:
        case STMT_PSEUDO_DIS_BUILTIN:
          break;
        }
}

static void emit_var_decl_inst(CodegenState *state, VarDeclStmt *stmt) {
    if (stmt->initializer != nullptr) {
        Symbol *sym = stmt->sym;
        int type_size = get_type_size(sym->var.type);

        // For top levels variables with constant scalar values we can just put the value in the variable storage itself.
        if (type_size == 1 && stmt->initializer->type == EXPR_LITERAL && (sym->var.is_top_level || sym->var.stmt->is_static)) {
            LiteralExpr *lit = &stmt->initializer->literal;
            if (lit->type == LIT_SIGNED_NUMBER || lit->type == LIT_UNSIGNED_NUMBER) {
                sym->var.value = lit->num;
            } else {
                sym->var.value = lit->bool_val;
            }

            return;
        }

        const char *dest_addr = type_size == 1 ? nullptr : symbol_get_map_address(state->symbols, sym->mangled);
        emit_expr_into(state, stmt->initializer, &sym->var.type, sym->mangled, dest_addr);
    }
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
    set_pending_label(state, then_l);
    emit_stmt_inst(state, stmt->then_arm);

    const char *end_l = get_next_label_immediate(state);
    ((ManoInst *) vector_at(&state->instructions, bun_idx))->argument = end_l;
    set_pending_label(state, end_l);
}

static void emit_while_inst(CodegenState *state, WhileStmt *stmt) {
    const char *start_l = get_next_label_immediate(state);
    const char *loop_l = get_next_label(state);
    const char *endl_l = get_next_label(state);

    set_pending_label(state, start_l);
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
    
    vector_push(&state->loop_labels, &(LoopLabel) {
        .start = start_l,
        .end = endl_l,
    });
    
    set_pending_label(state, loop_l);
    emit_stmt_inst(state, stmt->body);

    state->loop_labels.size--;

    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = start_l,
        .comment = debug_message(state, "repeat while loop"),
    });

    set_pending_label(state, endl_l);
}

static void emit_repeat_inst(CodegenState *state, RepeatStmt *stmt) {
    const char *counter = get_next_temporary(state);
    const char *cont_l = get_next_label_immediate(state);
    const char *loop_l = get_next_label(state);
    const char *endl_l = get_next_label(state);

    emit_expr_inst(state, stmt->count);
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = counter,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = cont_l,
        .comment = debug_message(state, "check initial count"),
    });
    
    vector_push(&state->loop_labels, &(LoopLabel) {
        .start = cont_l,
        .end = endl_l,
    });
    
    set_pending_label(state, loop_l);
    emit_stmt_inst(state, stmt->body);

    state->loop_labels.size--;

    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = counter,
        .label = cont_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = loop_l,
        .comment = debug_message(state, "repeat -> loop body"),
    });
    set_pending_label(state, endl_l);
    pop_temporary(state);
}

static void emit_break_inst(CodegenState *state) {
    LoopLabel *ll = vector_at(&state->loop_labels, state->loop_labels.size - 1);

    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = ll->end,
        .comment = debug_message(state, "break; go to %s", ll->end),
    });
}

static void emit_continue_inst(CodegenState *state) {
    LoopLabel *ll = vector_at(&state->loop_labels, state->loop_labels.size - 1);

    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = ll->start,
        .comment = debug_message(state, "continue; go to %s", ll->start),
    });
}

static void emit_return_inst(CodegenState *state) {
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = state->fun_label,
        .comment = debug_message(state, "return; go to %s (indirect)", state->fun_label),
    });
}

static void emit_asm_inst(CodegenState *state, AsmStmt *stmt) {
    char *label = nullptr;
    size_t len = strlen(stmt->substituted);
    // Check if the first line has a label
    for (size_t i = 0; i < len; i++) {
        char c = stmt->substituted[i];
        if (c == '\n') break;
        if (c == ',') {
            label = arena_alloc(&state->arena, i + 1);
            memcpy(label, stmt->substituted, i);
            label[i] = 0;
            break;
        }
    }

    if (label != nullptr && state->pending_label != nullptr) {
        const char *temp = state->pending_label;
        state->pending_label = nullptr;
        emit(state, (ManoInst) {
            .type = INST_MEM_BUN,
            .argument = label,
            .label = temp,
        });
    }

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
        case EXPR_INDEX:
            emit_index_expr(state, &expr->index);
            break;
        case EXPR_PROPERTY:
            emit_property_expr(state, &expr->property);
            break;
        case EXPR_CAST:
            emit_cast_expr(state, &expr->cast);
            break;
        case EXPR_CONSTRUCT:
        case EXPR_RANGE:
            assert(0 && "Unreachable code!");
        }
}

static bool should_coerce_array_to_slice(Expr *expr, ManoType *target_type) {
    if (target_type->kind != TYPE_ARRAY || !target_type->array.is_slice) {
        return false;
    }

    // Peel off a slice bitcast if present (e.g. "Hello" as u16[])
    Expr *inner = expr;
    if (expr->type == EXPR_CAST && expr->type_info.kind == TYPE_ARRAY && expr->type_info.array.is_slice) {
        inner = expr->cast.lhs;
    }

    return inner->type_info.kind == TYPE_ARRAY && !inner->type_info.array.is_slice;
}


static void emit_expr_into(CodegenState *state, Expr *expr, ManoType *target_type, const char *dest_direct, const char *dest_addr) {
    // if rhs is a constructor initialize it in place
    if (expr->type == EXPR_CONSTRUCT) {
        emit_construct_expr_into(state, &expr->construct, dest_addr);
        return;
    }

    // If rhs is array with range
    if (expr->type_info.kind == TYPE_ARRAY && expr->type == EXPR_INDEX && expr->index.idx->type == EXPR_RANGE) {
        emit_slice_expr(state, &expr->index, dest_addr);
        return;
    }
    
    // Array to slice coercion or casting
    if (should_coerce_array_to_slice(expr, target_type)) {
        const char *src;
        bool needs_cleanup = get_address_of_expr(state, expr, &src);
        if (expr->type == EXPR_CALL || expr->type == EXPR_ASSIGNMENT) emit_expr_inst(state, expr);
        int size = expr->type == EXPR_CAST ? expr->cast.lhs->type_info.array.size : expr->type_info.array.size;

        emit_arr_to_slice(state, src, size, dest_addr);
        if (needs_cleanup) pop_temporary(state);
        return;
    }

    int type_size = get_type_size(*target_type);

    // Store directly using AC
    if (type_size == 1) {
        emit_expr_inst(state, expr);
        emit(state, (ManoInst) {
            .type = INST_MEM_STA,
            .argument = dest_direct ? dest_direct : dest_addr,
            .indirect = dest_direct == nullptr,
            // .comment = debug_message(state, "expr -> %.*s", stmt->identifier->lexeme.len, stmt->identifier->lexeme.start),
        });

        return;
    }
    
    // memcpy
    if (expr->type == EXPR_CALL || expr->type == EXPR_ASSIGNMENT) {
        emit_expr_inst(state, expr);
    }

    const char *r_address;
    bool r_is_temporary = get_address_of_expr(state, expr, &r_address);
    emit_memcpy_from_address(state, r_address, dest_addr, type_size);

    if (r_is_temporary) pop_temporary(state);
}

static void emit_offset_address(CodegenState *state, const char *addr, size_t offset, const char *temp) {
    const char *offset_c = symbol_get_map_const_number(state->symbols, offset);

    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = addr,
    });

    if (offset != 0) {
        emit(state, (ManoInst) {
            .type = INST_MEM_ADD,
            .argument = offset_c,
        });
    }
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
    });
}

static void emit_scale_ac(CodegenState *state, uint16_t amt) {
    if (amt == 0) {
        emit(state, (ManoInst) {
            .type = INST_REG_CLA,
        });
        return;
    }

    uint16_t exp;
    if (log2_if_pow2(amt, &exp)) {
        for (size_t i = 0; i < exp; i++) {
            emit(state, (ManoInst) {
                .type = INST_REG_CLE,
            });
            emit(state, (ManoInst) {
                .type = INST_REG_CIL,
            });
        }
        return;
    }

    if (amt >= 10) {
        // use __mul intrinsic
        const char *label = enable_intrinsic(state, INT_ARTH_MUL);
        const char *slot = get_intrinsic_arg1(state, INT_ARTH_MUL);

        emit(state, (ManoInst) {
            .type = INST_MEM_STA,
            .argument = slot,
        });
        emit(state, (ManoInst) {
            .type = INST_MEM_LDA,
            .argument = symbol_get_map_const_number(state->symbols, amt),
        });
        emit(state, (ManoInst) {
            .type = INST_MEM_BSA,
            .argument = label,
        });
        return;
    }

    const char *t0 = get_next_temporary(state);
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = t0,
    });

    bool seen = false;
    for (uint16_t mask = 1u << 15; mask != 0; mask >>= 1) {
        bool bit_set = (amt & mask) != 0;

        if (!seen) {
            if (bit_set) {
                seen = true; // First '1' bit: AC already holds 1 * original_AC
            }
            continue;
        }

        // For every subsequent bit: double AC
        emit(state, (ManoInst) {
            .type = INST_REG_CLE,
        });
        emit(state, (ManoInst) {
            .type = INST_REG_CIL,
        });

        // If this bit is 1, add original_AC
        if (bit_set) {
            emit(state, (ManoInst) {
                .type = INST_MEM_ADD,
                .argument = t0,
            });
        }
    }

    pop_temporary(state);
}

static void emit_index_base_address(CodegenState *state, IndexExpr *expr, const char *temp) {
    Expr *lhs = expr->lhs;

    if (lhs->type == EXPR_CALL || lhs->type == EXPR_ASSIGNMENT) {
        emit_expr_inst(state, lhs);
    }

    if (lhs->type == EXPR_UNARY) {
        // case (*p)[]
        emit_expr_inst(state, lhs->unary.operand);
        
        if (expr->lhs->type_info.array.is_slice) {
            const char *t1 = get_next_temporary(state);
            emit(state, (ManoInst) {
                .type = INST_MEM_STA,
                .argument = t1,
            });
            emit(state, (ManoInst) {
                .type = INST_MEM_LDA,
                .argument = t1,
                .indirect = true,
            });
            pop_temporary(state);
        }
    } else {
        // case p[]
        const char *addr;
        bool needs_cleanup = get_address_of_expr(state, lhs, &addr);

        emit(state, (ManoInst) {
            .type = INST_MEM_LDA,
            .argument = addr,
            .indirect = lhs->type_info.array.is_slice,
        });
        if (needs_cleanup) pop_temporary(state);
    }
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
    });
}

static void emit_index_address(CodegenState *state, IndexExpr *expr, const char *temp) {
    emit_index_base_address(state, expr, temp);

    emit_expr_inst(state, expr->idx);
    emit_scale_ac(state, get_type_size(*expr->lhs->type_info.array.type));

    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = temp,
    });

    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
    });
}

static void emit_assignment_expr(CodegenState *state, AssignmentExpr *expr) {
    Expr *lhs = expr->lhs;
    Expr *rhs = expr->value;
    int type_size = get_type_size(lhs->type_info);    

    const char *direct = nullptr;
    const char *addr = nullptr;
    bool needs_cleanup = false;

    if (lhs->type == EXPR_IDENTIFIER) {
        if (type_size == 1) {
            direct = lhs->identifier.sym->mangled;
        } else {
            addr = symbol_get_map_address(state->symbols, lhs->identifier.sym->mangled);
        }
    } else {
        needs_cleanup = get_address_of_expr(state, lhs, &addr);
    }

    emit_expr_into(state, rhs, &lhs->type_info, direct, addr);
    
    if (needs_cleanup && addr != nullptr) {
        pop_temporary(state);
    }
}

static void emit_binary_expr(CodegenState *state, BinaryExpr *expr) {
    switch (expr->op->type) {
        case TOKEN_AMP_AMP:
            emit_binary_logical_and(state, expr);
            return;    
        case TOKEN_PIPE_PIPE:
            emit_binary_logical_or(state, expr);
            return;
        case TOKEN_PLUS:
            if (emit_try_binary_fast_add_expr(state, expr)) return;
            else break;
        case TOKEN_MINUS:
            if (emit_try_binary_fast_sub_expr(state, expr)) return;
            else break;
        case TOKEN_AMP:
            if (emit_try_binary_fast_and_expr(state, expr)) return;
            else break;
        case TOKEN_LESS:
        case TOKEN_LESS_EQUAL:
        case TOKEN_GREATER:
        case TOKEN_GREATER_EQUAL:
        case TOKEN_EQUAL_EQUAL:
        case TOKEN_BANG_EQUAL:
            emit_binary_comp_expr(state, expr);
            return;
        default:
            break;
    }

    emit_expr_inst(state, expr->left);
    
    const char *temp = get_next_temporary(state);
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
    });

    emit_expr_inst(state, expr->right);


    switch (expr->op->type) {
        case TOKEN_PLUS:
            emit_binary_add_expr(state, temp);
            break;
        case TOKEN_MINUS:
            emit_binary_sub_expr(state, temp, false);
            break;
        case TOKEN_AMP:
            emit_binary_and_expr(state, temp);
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

static void emit_binary_add_expr(CodegenState *state, const char *temp) {
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = temp,
    });
}

static bool can_use_mem_operand(CodegenState *state, Expr *expr, const char **to_add, bool *indirect) {
    Expr *unpacked = expr;
    if (expr->type == EXPR_UNARY && expr->unary.op->type == TOKEN_STAR) {
        unpacked = expr->unary.operand;
        *indirect = true;
    } else {
        *indirect = false;
    }

    if (unpacked->type == EXPR_LITERAL) {
        LiteralExpr *lit = &unpacked->literal;
        assert(lit->type != LIT_STRING);
        
        if (lit->type == LIT_SIGNED_NUMBER || lit->type == LIT_UNSIGNED_NUMBER) {
            *to_add = symbol_get_map_const_number(state->symbols, lit->num);
        } else {
            *to_add = symbol_get_map_const_number(state->symbols, lit->bool_val);
        }

        return true;
    } else if (unpacked->type == EXPR_IDENTIFIER) {
        *to_add = unpacked->identifier.sym->mangled;
        return true;
    }

    return false;
}

static bool emit_try_binary_fast_add_expr(CodegenState *state, BinaryExpr *expr) {
    Expr *lhs = expr->left;
    Expr *rhs = expr->right;

    Expr *to_eval;
    const char *to_add;
    bool indirect = false;
    
    // If expr is simple (literal, level 1 pointer or identifier), eval other first and add directly
    if (can_use_mem_operand(state, lhs, &to_add, &indirect)) {
        to_eval = rhs;
    } else if (can_use_mem_operand(state, rhs, &to_add, &indirect)) {
        to_eval = lhs;
    } else {
        return false;
    }

    emit_expr_inst(state, to_eval);
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = to_add,
        .indirect = indirect,
    });

    return true;
}

static void emit_binary_sub_expr(CodegenState *state, const char *temp, bool indirect) {
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = temp,
        .indirect = indirect,
    });
}

static bool emit_try_binary_fast_sub_expr(CodegenState *state, BinaryExpr *expr) {
    Expr *lhs = expr->left;
    Expr *rhs = expr->right;

    const char *to_add;
    bool indirect = false;
    
    // If lhs is simple (literal, level 1 pointer or identifier), eval rhs first and add directly
    if (can_use_mem_operand(state, lhs, &to_add, &indirect)) {
        emit_expr_inst(state, rhs);
        emit_binary_sub_expr(state, to_add, indirect);

        return true;
    } else if (rhs->type == EXPR_LITERAL) {
        assert(rhs->literal.type != LIT_STRING);
        int num = rhs->literal.type == LIT_BOOL ? rhs->literal.bool_val : rhs->literal.num;
        const char *neg_lit = symbol_get_map_const_number(state->symbols, (uint16_t) -num);

        emit_expr_inst(state, lhs);
        emit(state, (ManoInst) {
            .type = INST_MEM_ADD,
            .argument = neg_lit,
        });

        return true;
    }

    return false;
}

static void emit_binary_and_expr(CodegenState *state, const char *temp) {
    emit(state, (ManoInst) {
        .type = INST_MEM_AND,
        .argument = temp,
    });
}

static bool emit_try_binary_fast_and_expr(CodegenState *state, BinaryExpr *expr) {
    Expr *lhs = expr->left;
    Expr *rhs = expr->right;

    Expr *to_eval;
    const char *to_and;
    bool indirect = false;
    
    // If expr is simple (literal, level 1 pointer or identifier), eval other first and and directly
    if (can_use_mem_operand(state, lhs, &to_and, &indirect)) {
        to_eval = rhs;
    } else if (can_use_mem_operand(state, rhs, &to_and, &indirect)) {
        to_eval = lhs;
    } else {
        return false;
    }

    emit_expr_inst(state, to_eval);
    emit(state, (ManoInst) {
        .type = INST_MEM_AND,
        .argument = to_and,
        .indirect = indirect,
    });

    return true;
}

static void emit_binary_comp_expr(CodegenState *state, BinaryExpr *expr) {
    bool is_signed = expr->left->type_info.kind == TYPE_PRIMITIVE && expr->left->type_info.primitive == PRIMITIVE_I16;
    bool needs_shift = is_signed && expr->op->type != TOKEN_EQUAL_EQUAL && expr->op->type != TOKEN_BANG_EQUAL;
    const char *jmp_label;
    const char *msb_c = needs_shift ? symbol_get_map_const_number(state->symbols, 1u << 15) : nullptr;
    const char *temp = get_next_temporary(state);

    emit_expr_inst(state, expr->left);
    if (needs_shift) {
        emit(state, (ManoInst) {
            .type = INST_MEM_ADD,
            .argument = msb_c
        });
    }
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp
    });
    emit_expr_inst(state, expr->right);
    if (needs_shift) {
        emit(state, (ManoInst) {
            .type = INST_MEM_ADD,
            .argument = msb_c
        });
    }   
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CLE,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = temp,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });

    pop_temporary(state);

    switch (expr->op->type) {
        case TOKEN_LESS:
            jmp_label = enable_intrinsic(state, INT_CMP_UGN_LS);
            break;
        case TOKEN_GREATER:
            jmp_label = enable_intrinsic(state, INT_CMP_UGN_GR);
            break;
        case TOKEN_LESS_EQUAL:
            jmp_label = enable_intrinsic(state, INT_CMP_UGN_LS_EQ);
            break;
        case TOKEN_GREATER_EQUAL:
            jmp_label = enable_intrinsic(state, INT_CMP_UGN_GR_EQ);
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
    bool is_signed = expr->left->type_info.kind == TYPE_PRIMITIVE && expr->left->type_info.primitive == PRIMITIVE_I16;
    Intrinsic intr;
    switch (expr->op->type) {
        case TOKEN_STAR:
            intr = INT_ARTH_MUL;
            break;
        case TOKEN_SLASH:
            intr = is_signed ? INT_ARTH_DIV : INT_ARTH_UGN_DIV;
            break;
        case TOKEN_PERCENT:
            intr = is_signed ? INT_ARTH_REM : INT_ARTH_UGN_REM;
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

    const char *slot = get_intrinsic_arg1(state, intr);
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

static void emit_binary_logical_or(CodegenState *state, BinaryExpr *expr) {
    const char *end_l = get_next_label(state);

    emit_expr_inst(state, expr->left);

    emit(state, (ManoInst) {
        .type = INST_REG_SZA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = end_l,
    });
    emit_expr_inst(state, expr->right);
    set_pending_label(state, end_l);
}

static void emit_binary_logical_and(CodegenState *state, BinaryExpr *expr) {
    const char *true_l = get_next_label(state);
    const char *end_l = get_next_label(state);

    emit_expr_inst(state, expr->left);

    emit(state, (ManoInst) {
        .type = INST_REG_SZA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = true_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = end_l,
    });
    
    set_pending_label(state, true_l);
    emit_expr_inst(state, expr->right);
    set_pending_label(state, end_l);
}

static void emit_unary_expr(CodegenState *state, UnaryExpr *expr) {
    if (expr->op->type == TOKEN_AMP) {
        Expr *inner = expr->operand;

        if (inner->type == EXPR_UNARY) {
            // case &(*p)
            emit_expr_inst(state, inner->unary.operand);
        } else if (inner->type == EXPR_INDEX) {
            const char *temp = get_next_temporary(state);
            emit_index_address(state, &inner->index, temp);
            pop_temporary(state);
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
        case TOKEN_BANG: {
            const char *true_c = symbol_get_map_const_number(state->symbols, 1);

            emit(state, (ManoInst) {
                .type = INST_REG_CMA,
            });
            emit(state, (ManoInst) {
                .type = INST_MEM_AND,
                .argument = true_c,
            });
            break;
        }
        default:
            assert(0 && "Unreachable code\n");
    }
}

static void emit_identifier_expr(CodegenState *state, IdentifierExpr *expr) {
    const char *label;
    if (expr->sym->kind == SYMBOL_FUN) {
        label = symbol_get_map_address(state->symbols, expr->sym->mangled);
    } else {
        label = expr->sym->mangled;
    }

    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = label,
        .comment = debug_message(state, "load %.*s", expr->id->lexeme.len, expr->id->lexeme.start),
    });
}

static void emit_literal_expr(CodegenState *state, LiteralExpr *expr) {
    switch (expr->type) {
        case LIT_BOOL: {
            const char *label = symbol_get_map_const_number(state->symbols, expr->bool_val);
            emit(state, (ManoInst) {
                .type = INST_MEM_LDA,
                .argument = label,
            }); 
            break;
        }
        case LIT_SIGNED_NUMBER:
        case LIT_UNSIGNED_NUMBER: {
            const char *label = symbol_get_map_const_number(state->symbols, expr->num);
            emit(state, (ManoInst) {
                .type = INST_MEM_LDA,
                .argument = label,
            });
            break;
        }
        case LIT_STRING:
            // Can't load an entire array into memory, this uses the memcpy path anyway
            break;
    }
}

static void emit_len_call_expr(CodegenState *state, CallExpr *expr) {
    Expr *slice = vector_at(&expr->arguments, 0);

    if (slice->type == EXPR_CALL || slice->type == EXPR_ASSIGNMENT) {
        emit_expr_inst(state, slice);
    }

    if (slice->type == EXPR_UNARY) {
        // case (*p)[]
        emit_expr_inst(state, slice->unary.operand);
        emit(state, (ManoInst) {
            .type = INST_REG_INC,
        });
        
        const char *t0 = get_next_temporary(state);
        emit(state, (ManoInst) {
            .type = INST_MEM_STA,
            .argument = t0,
        });
        emit(state, (ManoInst) {
            .type = INST_MEM_LDA,
            .argument = t0,
            .indirect = true,
        });
        pop_temporary(state);
    } else {
        // case p[]
        const char *addr;
        bool needs_cleanup = get_address_of_expr(state, slice, &addr);
        const char *t0 = needs_cleanup ? addr : get_next_temporary(state);

        emit(state, (ManoInst) {
            .type = INST_MEM_LDA,
            .argument = addr,
        });
        emit(state, (ManoInst) {
            .type = INST_REG_INC,
        });        
        emit(state, (ManoInst) {
            .type = INST_MEM_STA,
            .argument = t0,
        });
        emit(state, (ManoInst) {
            .type = INST_MEM_LDA,
            .argument = t0,
            .indirect = true,
        });
        pop_temporary(state);
    }
}

static bool has_call_expr(Expr *expr) {
    switch (expr->type) {
        case EXPR_BINARY:
            return has_call_expr(expr->binary.left) || has_call_expr(expr->binary.right);
        case EXPR_UNARY:
            return has_call_expr(expr->unary.operand);
        case EXPR_GROUPING:
            return has_call_expr(expr->grouping.expr);
        case EXPR_ASSIGNMENT:
            return has_call_expr(expr->assignment.lhs) || has_call_expr(expr->assignment.value);
        case EXPR_INDEX:
            return has_call_expr(expr->index.lhs) || has_call_expr(expr->index.idx);
        case EXPR_PROPERTY:
            return has_call_expr(expr->property.lhs);
        case EXPR_CONSTRUCT: {
            for (size_t i = 0; i < expr->construct.parameters.size; i++) {
                if (has_call_expr(((ConstructParameter *) vector_at(&expr->construct.parameters, i))->value)) return true;
            }
            return false;
        }
        case EXPR_CAST:
            return has_call_expr(expr->cast.lhs);
        case EXPR_RANGE:
            return has_call_expr(expr->range.lhs) || has_call_expr(expr->range.rhs);
        case EXPR_IDENTIFIER:
        case EXPR_LITERAL:
            return false;
        case EXPR_CALL:
            return true;
        default:
            return false;
    }
}

static void emit_call_expr_indirect(CodegenState *state, CallExpr *expr) {
    Expr *callee = expr->callee;
    FunType funtype = expr->funtype;
    const char *fun_address = get_next_temporary(state);
    const char *param_address = get_next_temporary(state);

    emit_expr_inst(state, callee);
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = fun_address,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = symbol_get_map_const_number(state->symbols, 2),
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = param_address,
    });

    Vector temps = vector_new(sizeof(char *));
    for (size_t i = 0; i < expr->arguments.size; i++) {
        Expr *arg = vector_at(&expr->arguments, i);

        if (!has_call_expr(arg)) continue;

        ManoType param_type = *((ManoType *) vector_at(&funtype.parameter_types, i));
        int type_size = get_type_size(param_type);

        const char *temp = get_next_temporary(state);
        for (int j = 1; j < type_size; j++) {
            get_next_temporary(state);
        }

        vector_push(&temps, &temp);
        emit_expr_into(state, arg, &param_type, temp, type_size == 1 ? nullptr : symbol_get_map_address(state->symbols, temp));
    }

    for (size_t i = funtype.parameter_types.size; i > 0; i--) {
        Expr *arg = vector_at(&expr->arguments, i - 1);
        ManoType param_type = *((ManoType *) vector_at(&funtype.parameter_types, i - 1));
        int type_size = get_type_size(param_type);

        if (!has_call_expr(arg)) {
            emit_expr_into(state, arg, &param_type, nullptr, param_address);
        } else {
            const char *temp;
            vector_pop(&temps, &temp);
    
            if (type_size == 1) {
                emit(state, (ManoInst) {
                    .type = INST_MEM_LDA,
                    .argument = temp,
                });
                emit(state, (ManoInst) {
                    .type = INST_MEM_STA,
                    .argument = param_address,
                    .indirect = true,
                });
    
                pop_temporary(state);
            } else {
                const char *temp_addr = symbol_get_map_address(state->symbols, temp);
        
                emit_memcpy_from_address(state, temp_addr, param_address, type_size);
        
                for (int j = 0; j < type_size; j++) {
                    pop_temporary(state);
                }
            }
        }

        emit(state, (ManoInst) {
            .type = INST_MEM_LDA,
            .argument = param_address,
        });
        emit(state, (ManoInst) {
            .type = INST_MEM_ADD,
            .argument = symbol_get_map_const_number(state->symbols, type_size),
        });
        emit(state, (ManoInst) {
            .type = INST_MEM_STA,
            .argument = param_address,
        });
    }

    vector_free(&temps);
    
    emit(state, (ManoInst) {
        .type = INST_MEM_BSA,
        .argument = fun_address,
        .indirect = true,
    });
    // param address now points to the return storage
    if (funtype.return_type != nullptr && get_type_size(*funtype.return_type) > 1) {
        emit(state, (ManoInst) {
            .type = INST_MEM_LDA,
            .argument = param_address,
        });
    }

    pop_temporary(state);
    pop_temporary(state);
}

static void emit_call_expr(CodegenState *state, CallExpr *expr) {
    if (expr->callee->type == EXPR_IDENTIFIER && expr->callee->identifier.builtin && expr->callee->identifier.id->lexeme.len == 3 && strncmp(expr->callee->identifier.id->lexeme.start, "len", 3) == 0) {
        emit_len_call_expr(state, expr);
        return;
    }

    if (expr->sym == nullptr) {
        emit_call_expr_indirect(state, expr);
        return;
    }


    Symbol *sym = expr->sym;
    SymbolFun *sym_fun = &sym->fun;
    Vector temps = vector_new(sizeof(char *));

    for (size_t i = 0; i < expr->arguments.size; i++) {
        Expr *arg = vector_at(&expr->arguments, i);

        if (!has_call_expr(arg)) continue;

        Symbol *param_sym = *((Symbol **) vector_at(&sym_fun->params, i));
        int type_size = get_type_size(param_sym->var.type);

        const char *temp = get_next_temporary(state);
        for (int j = 1; j < type_size; j++) {
            get_next_temporary(state);
        }

        vector_push(&temps, &temp);
        emit_expr_into(state, arg, &param_sym->var.type, temp, type_size == 1 ? nullptr : symbol_get_map_address(state->symbols, temp));
    }

    for (size_t i = sym_fun->params.size; i > 0; i--) {
        Expr *arg = vector_at(&expr->arguments, i - 1);
        Symbol *param_sym = *((Symbol **) vector_at(&sym_fun->params, i - 1));
        int type_size = get_type_size(param_sym->var.type);

        if (!has_call_expr(arg)) {
            emit_expr_into(state, arg, &param_sym->var.type, param_sym->mangled, type_size == 1 ? nullptr : symbol_get_map_address(state->symbols, param_sym->mangled));
            continue;
        }

        const char *temp;
        vector_pop(&temps, &temp);

        if (type_size == 1) {
            emit(state, (ManoInst) {
                .type = INST_MEM_LDA,
                .argument = temp,
            });
            emit(state, (ManoInst) {
                .type = INST_MEM_STA,
                .argument = param_sym->mangled,
            });

            pop_temporary(state);
            continue;
        }

        const char *temp_addr = symbol_get_map_address(state->symbols, temp);
        const char *dest_addr = symbol_get_map_address(state->symbols, param_sym->mangled);

        emit_memcpy_from_address(state, temp_addr, dest_addr, type_size);

        for (int j = 0; j < type_size; j++) {
            pop_temporary(state);
        }
    }

    vector_free(&temps);

    emit(state, (ManoInst) {
        .type = INST_MEM_BSA,
        .argument = sym->mangled,
        .comment = debug_message(state, "call %.*s", expr->callee->lexeme.len, expr->callee->lexeme.start),
    });
}

static void emit_slice_expr(CodegenState *state, IndexExpr *expr, const char *dest) {
    const char *base_addr = get_next_temporary(state);
    const char *temp1 = get_next_temporary(state);
    const char *temp2 = get_next_temporary(state);
    const char *temp3 = get_next_temporary(state);

    // Move dest to a temp slot cuz we modify it later
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = dest,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp1,
    });
    emit_index_base_address(state, expr, base_addr);

    // Store lhs and -lhs
    emit_expr_inst(state, expr->idx->range.lhs);
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp2,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp3,
    });

    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = temp2,
    });
    emit_scale_ac(state, get_type_size(*expr->lhs->type_info.array.type));
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = base_addr,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp1,
        .indirect = true,
    });

    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = temp1,
    });

    emit_expr_inst(state, expr->idx->range.rhs);
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = temp3,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp1,
        .indirect = true,
    });

    pop_temporary(state);
    pop_temporary(state);
    pop_temporary(state);
    pop_temporary(state);
}

static void emit_index_expr(CodegenState *state, IndexExpr *expr) {
    const char *temp = get_next_temporary(state);

    emit_index_address(state, expr, temp);

    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = temp,
        .indirect = true,
    });

    pop_temporary(state);
}

static void emit_property_expr(CodegenState *state, PropertyExpr *expr) {
    // Check if its an enum type
    if (expr->variant != nullptr) {
        assert(expr->field == nullptr);

        const char *index_c = symbol_get_map_const_number(state->symbols, expr->variant->index);
        emit(state, (ManoInst) {
            .type = INST_MEM_LDA,
            .argument = index_c,
        });   

        return;
    }

    const char *temp = get_next_temporary(state);

    if (expr->lhs->type == EXPR_CALL || expr->lhs->type == EXPR_ASSIGNMENT) {
        emit_expr_inst(state, expr->lhs);
    }

    const char *addr;
    bool needs_cleanup = get_address_of_expr(state, expr->lhs, &addr);

    emit_offset_address(state, addr, expr->field->offset, temp);

    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = temp,
        .indirect = true,
    });    

    pop_temporary(state);
    if (needs_cleanup) pop_temporary(state);
}

static void emit_cast_expr(CodegenState *state, CastExpr *expr) {
    emit_expr_inst(state, expr->lhs);

    if (expr->resolved_cast_to.kind == TYPE_PRIMITIVE && expr->resolved_cast_to.primitive == PRIMITIVE_BOOL) {
        if (expr->lhs->type_info.kind == TYPE_PRIMITIVE && expr->lhs->type_info.primitive == PRIMITIVE_BOOL) {
            return;
        }

        const char *true_c = symbol_get_map_const_number(state->symbols, 1);
        const char *true_l = get_next_label_immediate(state);
        const char *end_l = get_next_label(state);

        emit(state, (ManoInst) {
            .type = INST_REG_SZA
        });
        emit(state, (ManoInst) {
            .type = INST_MEM_BUN,
            .argument = true_l,
        });
        emit(state, (ManoInst) {
            .type = INST_MEM_BUN,
            .argument = end_l,
        });
        emit(state, (ManoInst) {
            .type = INST_MEM_LDA,
            .argument = true_c,
            .label = true_l,
        });
        set_pending_label(state, end_l);
    }
}

static void emit_arr_to_slice(CodegenState *state, const char *src, uint16_t size, const char *dest) {
    const char *temp = get_next_temporary(state);

    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = dest,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = src,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = temp,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = symbol_get_map_const_number(state->symbols, size),
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
        .indirect = true,
    });

    pop_temporary(state);
}

static void emit_construct_expr_into(CodegenState *state, ConstructExpr *expr, const char *dest) {
    for (size_t i = 0; i < expr->parameters.size; i++) {
        ConstructParameter *param = vector_at(&expr->parameters, i);
        Expr *rhs = param->value;

        const char *temp = get_next_temporary(state);
        emit_offset_address(state, dest, param->field->offset, temp);
        int type_size = get_type_size(rhs->type_info);

        if (type_size == 1) {
            emit_expr_inst(state, rhs);
            emit(state, (ManoInst) {
                .type = INST_MEM_STA,
                .argument = temp,
                .indirect = true,
            });
        } else {
            if (rhs->type == EXPR_CONSTRUCT) {
                // Multi-word types
                // If its a construct, put it directly in temp
                emit_construct_expr_into(state, &rhs->construct, temp);
            } else {
                // Otherwise memcpy it
                const char *r_address;
                bool r_is_temporary = get_address_of_expr(state, rhs, &r_address);
                
                if (rhs->type == EXPR_CALL || rhs->type == EXPR_ASSIGNMENT) {
                    emit_expr_inst(state, rhs);
                }
                emit_memcpy_from_address(state, r_address, temp, type_size);
                if (r_is_temporary) pop_temporary(state);
            }
        }

        pop_temporary(state);
    }
}

static void emit_static_initializers(CodegenState *state) {
    for (size_t i = 0; i < state->symbols->symbol_map.size; i++) {
        Symbol *sym = *((Symbol **) vector_at(&state->symbols->symbol_map, i));
        if (sym->kind != SYMBOL_VAR) continue;
        if (sym->var.owner != nullptr && !sym->var.owner->is_called) continue;

        if (sym->var.stmt->is_static) {
            emit_var_decl_inst(state, sym->var.stmt);
        }
    }
}

static void emit_data_section(CodegenState *state) {
    emit_var_data_section(state);
    emit_const_data_section(state);
    emit_temp_data_section(state);
    emit_address_data_section(state);
}


static void emit_var(CodegenState *state, Symbol *sym) {
        SymbolVar *var = &sym->var;

        // if var has already been emitted do nothing
        if (var->emitted) return;

        // For scalar literals
        int num = (int16_t) var->value;
        size_t str_size = snprintf(NULL, 0, "%d", num) + 1;
        char *buf = num == 0 ? nullptr : arena_alloc(&state->arena, str_size);
        if (buf != nullptr) {
            snprintf(buf, str_size, "%d", num);
        }

        size_t type_size = get_type_size(var->type);
        emit(state, (ManoInst) {
            .type = INST_PSI_DEC,
            .label = sym->mangled,
            .argument = buf == nullptr ? "0" : buf,
            .comment = debug_message(state, "var %.*s", sym->sym_name.len, sym->sym_name.start),
        });
        for (size_t i = 1; i < type_size; i++) {
            emit(state, (ManoInst) {
                .type = INST_PSI_DEC,
                .argument = "0",
            });
        }

        var->emitted = true;
}

static void emit_var_data_section(CodegenState *state) {
    for (size_t i = 0; i < state->symbols->symbol_map.size; i++) {
        Symbol *sym = *((Symbol **) vector_at(&state->symbols->symbol_map, i));
        if (sym->kind != SYMBOL_VAR) continue;
        if (sym->var.owner != nullptr && !sym->var.owner->is_called) continue;

        emit_var(state, sym);
    }
}


static void emit_const_data_section(CodegenState *state) {
    for (size_t i = 0; i < state->symbols->const_map.size; i++) {
        Constant *constant = vector_at(&state->symbols->const_map, i);

        if (constant->type == CONST_NUM) {
            int num = (int16_t) constant->data.number;
            
            size_t size = snprintf(NULL, 0, "%d", num) + 1;
            char *buf = arena_alloc(&state->arena, size);
            snprintf(buf, size, "%d", num);
            emit(state, (ManoInst) {
                .type = INST_PSI_DEC,
                .label = constant->mangled,
                .argument = buf,
                .comment = debug_message(state, "constant %s", buf),
            });
        } else {
            Vector str = constant->data.string.value;
            bool first = true;
            
            // Empty string
            if (str.size == 0) {
                emit(state, (ManoInst) {
                    .type = INST_PSI_DEC,
                    .label = constant->mangled,
                    .argument = "0",
                    .comment = "",
                });

                continue;
            }

            for (size_t i = 0; i < str.size; i++) {
                const char *c = char_to_num_str(*((char *) vector_at(&str, i)));
                emit(state, (ManoInst) {
                    .type = INST_PSI_DEC,
                    .label = first ? constant->mangled : nullptr,
                    .argument = c,
                    .comment = first ? debug_message(state, "constant %.*s", constant->data.string.lexeme.len, constant->data.string.lexeme.start) : nullptr,
                });

                first = false;
            }
        }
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

        if (!fun_sym->is_called) continue;

        FunDeclStmt *stmt = fun_sym->stmt;
        const char *label = sym->mangled;
        const char *fun_body_l = get_next_label(state);
        const char *fun_end_l = get_next_label(state);
        bool should_load = stmt->output != nullptr && get_type_size(fun_sym->return_sym->var.type) == 1;

        emit(state, (ManoInst) {
            .type = INST_PSI_HEX,
            .label = label,
            .argument = "0",
            .comment = debug_message(state, "fun %s%.*s", sym->is_builtin ? "@" : "", stmt->identifier->lexeme.len, stmt->identifier->lexeme.start),
        });
        emit(state, (ManoInst) {
            .type = INST_MEM_BUN,
            .argument = fun_body_l,
            .comment = debug_message(state, "fun %s%.*s", sym->is_builtin ? "@" : "", stmt->identifier->lexeme.len, stmt->identifier->lexeme.start),
        });

        // Emit parameter storage in reverse order + return storage
        Vector params = fun_sym->params;
        for (size_t j = params.size; j > 0; j--) {
            Symbol *param_sym = *((Symbol **) vector_at(&params, j - 1));

            emit_var(state, param_sym);
        }
        if (fun_sym->return_sym != nullptr) {
            emit_var(state, fun_sym->return_sym);
        }

        state->fun_label = fun_end_l;
        set_pending_label(state, fun_body_l);
        emit_block_inst(state, stmt->body);

        if (should_load) {
            emit(state, (ManoInst) {
                .type = INST_MEM_LDA,
                .argument = fun_sym->return_sym->mangled,
                .label = fun_end_l,
            });
        }
        emit(state, (ManoInst) {
            .type = INST_MEM_BUN,
            .argument = label,
            .indirect = true,
            .label = should_load ? nullptr : fun_end_l,
            .comment = debug_message(state, "return %.*s", stmt->identifier->lexeme.len, stmt->identifier->lexeme.start),
        });

        state->temp_depth = state->temporaries.size;
    }
}

static bool get_address_of_expr(CodegenState *state, Expr *expr, const char **out) {
    switch (expr->type) {
        case EXPR_GROUPING: {
            return get_address_of_expr(state, expr->grouping.expr, out);
        }
        case EXPR_IDENTIFIER:
            *out = symbol_get_map_address(state->symbols, expr->identifier.sym->mangled);
            return false;
        case EXPR_ASSIGNMENT: {
            return get_address_of_expr(state, expr->assignment.lhs, out);
        }
        case EXPR_CALL: {
            if (expr->call.sym == nullptr) {
                *out = get_next_temporary(state);
                emit(state, (ManoInst) {
                    .type = INST_MEM_STA,
                    .argument = *out,
                });
                return true;
            }
            *out = symbol_get_map_address(state->symbols, expr->call.sym->fun.return_sym->mangled);
            return false;
        }
        case EXPR_INDEX: {
            *out = get_next_temporary(state);
            
            emit_index_address(state, &expr->index, *out);
            return true;
        }
        case EXPR_UNARY: {
            if (expr->unary.op->type == TOKEN_STAR) {
                emit_expr_inst(state, expr->unary.operand);

                *out = get_next_temporary(state);
                emit(state, (ManoInst) {
                    .type = INST_MEM_STA,
                    .argument = *out,
                });
                return true;
            }

            assert(0 && "Unreachable code!");
        }
        case EXPR_PROPERTY: {
            *out = get_next_temporary(state);

            const char *addr;
            bool needs_cleanup = get_address_of_expr(state, expr->property.lhs, &addr);

            emit_offset_address(state, addr, expr->property.field->offset, *out);

            if (needs_cleanup) pop_temporary(state);
            return true;
        }
        case EXPR_LITERAL: {
            // Used for strings
            assert(expr->literal.type == LIT_STRING);
            const char *arr = symbol_get_map_const_string(state->symbols, expr->literal.string, expr->lexeme);

            *out = symbol_get_map_address(state->symbols, arr);
            return false;
        }
        case EXPR_CAST:
            return get_address_of_expr(state, expr->cast.lhs, out);
        case EXPR_CONSTRUCT:
        case EXPR_BINARY:
        case EXPR_RANGE:
            assert(0 && "Unreachable code!");
        }

    return false;
}

static void emit_memcpy_from_address(CodegenState *state, const char *src, const char *dest, size_t N) {
    const char *count = symbol_get_map_const_number(state->symbols, N);

    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = src,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = get_intrinsic_arg1(state, INT_MEM_CPY),
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = dest,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = get_intrinsic_arg2(state, INT_MEM_CPY),
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = count,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BSA,
        .argument = enable_intrinsic(state, INT_MEM_CPY),
    });
}

static const char *get_next_temporary(CodegenState *state) {
    size_t slot = state->temp_depth++;
    if (slot < state->temporaries.size) {
        return vector_at(&state->temporaries, slot);
    }
    
    char label[4];
    label[0] = 'q';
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

static void set_pending_label(CodegenState *state, const char *label) {
    if (state->pending_label != nullptr) {
        emit(state, (ManoInst) {
            .type = INST_MEM_BUN ,
            .argument = label,
        }); // Flushes previous pending_label
    }
    state->pending_label = label;
}

static void emit(CodegenState *state, ManoInst inst) {
    if (state->pending_label != nullptr) {
        if (inst.label != nullptr) {
            const char *temp = state->pending_label;
            state->pending_label = nullptr;
            emit(state, (ManoInst) {
                .type = INST_MEM_BUN,
                .argument = inst.label,
                .label = temp,
            });    
        } else {
            inst.label = state->pending_label;
            state->pending_label = nullptr;
        }
    }
    vector_push(&state->instructions, &inst);
}

static char get_base36_char(unsigned int i) {
    static const char alphanum[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    
    return alphanum[i % 36];
}

static char *char_to_num_str(char c) {
    static char lut[256][4];
    static bool initialized = false;

    if (!initialized) {
        for (int i = 0; i < 256; i++) {
            snprintf(lut[i], sizeof(lut[i]), "%d", i);
        }
        initialized = true;
    }

    return lut[(unsigned char)c];
}

static inline bool log2_if_pow2(size_t n, uint16_t *out_log2) {
    if (n == 0 || (n & (n - 1)) != 0) return false;
    size_t exp = 0;
    while (n >>= 1) exp++;
    *out_log2 = exp;
    return true;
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