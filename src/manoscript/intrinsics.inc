#include "defs.h"
#include "intrinsics.h"
#include "codegen.h"
#include "symbol_map.h"
#include <stddef.h>

static const char *get_next_label(CodegenState *state); 
static void emit(CodegenState *state, ManoInst inst);
static const char *debug_message(CodegenState *state, const char *format, ...);

static const char *get_intrinsic_arg1(CodegenState *state, Intrinsic intr);
static const char *get_intrinsic_arg2(CodegenState *state, Intrinsic intr);
typedef void (*IntrinsicEmitter)(CodegenState *state, const char*);

const char *enable_intrinsic(CodegenState *state, Intrinsic intr) {
    IntrinsicEntry *entry = &state->intrinsics[intr];
    if (entry->enabled) {
        return entry->label;
    }

    entry->label = get_next_label(state);
    entry->enabled = true;
    entry->intr = intr;

    if (intr == INT_ARTH_REM) {
        enable_intrinsic(state, INT_ARTH_DIV);
    } else if (intr == INT_ARTH_UGN_REM) {
        enable_intrinsic(state, INT_ARTH_UGN_DIV);
    }

    return entry->label;
}

static void emit_cmp_ls(CodegenState *state, const char *label) {
    const char *true_c = symbol_get_map_const_number(state->symbols, 1);
    const char *false_lab = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __cmp_ls (<)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SNA,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = false_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = true_c,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
        .label = false_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
}

static void emit_cmp_ugn_ls(CodegenState *state, const char *label) {
    const char *true_c = symbol_get_map_const_number(state->symbols, 1);
    const char *false_lab = get_next_label(state);
    const char *true_lab = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __cmp_ugn_ls (unsigned <)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZE,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = false_lab,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = true_lab,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
        .label = false_lab,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .label = true_lab,
        .argument = true_c,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
}

static void emit_cmp_gr(CodegenState *state, const char *label) {
    const char *true_c = symbol_get_map_const_number(state->symbols, 1);

    const char *false_lab = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __cmp_gr (>)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SPA,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = false_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = true_c,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
        .label = false_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
}

static void emit_cmp_ugn_gr(CodegenState *state, const char *label) {
    const char *true_c = symbol_get_map_const_number(state->symbols, 1);
    const char *true_lab = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __cmp_ugn_gr (unsigned >)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZE,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = true_lab,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = true_c,
        .label = true_lab,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
}

static void emit_cmp_lseq(CodegenState *state, const char *label) {
    const char *true_c = symbol_get_map_const_number(state->symbols, 1);

    const char *true_lab = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __cmp_lseq (<=)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SPA,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = true_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = true_c,
        .label = true_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
}

static void emit_cmp_ugn_lseq(CodegenState *state, const char *label) {
    const char *true_c = symbol_get_map_const_number(state->symbols, 1);
    const char *false_lab = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __cmp_ugn_lseq (unsigned <=)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZE,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = false_lab,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = true_c,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
        .label = false_lab,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
}

static void emit_cmp_greq(CodegenState *state, const char *label) {
    const char *true_c = symbol_get_map_const_number(state->symbols, 1);

    const char *true_lab = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __cmp_greq (>=)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SNA,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = true_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = true_c,
        .label = true_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
}

static void emit_cmp_ugn_greq(CodegenState *state, const char *label) {
    const char *true_c = symbol_get_map_const_number(state->symbols, 1);
    const char *true_lab = get_next_label(state);
    const char *false_lab = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __cmp_ugn_greq (unsigned >=)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZE,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = true_lab,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = false_lab,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = true_c,
        .label = true_lab,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
        .label = false_lab,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
}

static void emit_cmp_eq(CodegenState *state, const char *label) {
    const char *true_c = symbol_get_map_const_number(state->symbols, 1);

    const char *false_lab = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __cmp_eq (==)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZA,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = false_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = true_c,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
        .label = false_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
}

static void emit_cmp_neq(CodegenState *state, const char *label) {
    const char *true_c = symbol_get_map_const_number(state->symbols, 1);

    const char *true_lab = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __cmp_neq (!=)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZA,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = true_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = true_c,
        .label = true_lab,
    }); 
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    }); 
}

static void emit_bit_lsh(CodegenState *state, const char *label) {
    const char *arg = get_intrinsic_arg1(state, INT_BIT_LSH);
    const char *temp = get_next_label(state);
    const char *llsh = get_next_label(state);
    const char *lloop = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __lsh (<<)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = llsh,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
        .label = llsh,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CLE,
        .label = lloop,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CIL,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = temp,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = lloop,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = temp,
    });
}

static void emit_bit_rsh(CodegenState *state, const char *label) {
    const char *arg = get_intrinsic_arg1(state, INT_BIT_RSH);
    const char *temp = get_next_label(state);
    const char *lrsh = get_next_label(state);
    const char *lloop = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __rsh (>>)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = lrsh,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
        .label = lrsh,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = temp,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CLE,
        .label = lloop,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CIR,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = temp,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = lloop,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = temp,
    });
}

static void emit_bit_xor(CodegenState *state, const char *label) {
    const char *arg = get_intrinsic_arg1(state, INT_BIT_XOR);
    const char *l1 = get_next_label(state);
    const char *l2 = get_next_label(state);

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __xor (^)"),
    });
    // Preserve B
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = l1,
    });

    // Compute ~(A & ~B)
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_AND,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = l2,
    });
    
    // Compute ~(~A & B)
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_AND,
        .argument = l1,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    
    // Compute ~(A & ~B) & ~(~A & B)
    emit(state, (ManoInst) {
        .type = INST_MEM_AND,
        .argument = l2,
    });

    // Compute ~(~(A & ~B) & ~(~A & B)) = A ^ B
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });

    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = l1,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = l2,
    });
}

static void emit_bit_or(CodegenState *state, const char *label) {
    const char *arg = get_intrinsic_arg1(state, INT_BIT_OR);
    const char *l1 = get_next_label(state);
    
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __or (|)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = l1,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_AND,
        .argument = l1,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = l1,
    });
}

static void emit_arth_mul(CodegenState *state, const char *label) {
    const char *count_c = symbol_get_map_const_number(state->symbols, -16);
    const char *arg = get_intrinsic_arg1(state, INT_ARTH_MUL);
    const char *prod_l = get_next_label(state);
    const char *mult_l = get_next_label(state);
    const char *count_l = get_next_label(state);
    const char *add_l = get_next_label(state);
    const char *add_end_l = get_next_label(state);
    const char *loop_l = get_next_label(state);
    
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __mul (*)"),
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = mult_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = count_c,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = count_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = prod_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = mult_l,
        .label = loop_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CIR,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = mult_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZE,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = add_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = add_end_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
        .label = add_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = prod_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = prod_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
        .label = add_end_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CLE,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CIL,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = count_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = loop_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = prod_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = prod_l,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = mult_l,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = count_l,
    });
}

static void emit_arth_div(CodegenState *state, const char *label) {
    const char *arg = get_intrinsic_arg1(state, INT_ARTH_DIV);
    const char *count_c = symbol_get_map_const_number(state->symbols, -16);
    const char *rem_l = get_next_label(state);
    const char *div_l = get_next_label(state);
    const char *count_l = get_next_label(state);
    const char *sign_l = get_next_label(state);
    const char *rem_neg_l = get_next_label(state);
    
    const char *loop_l = get_next_label(state);
    const char *sub_l = get_next_label(state);
    const char *sub_end_l = get_next_label(state);
    const char *arg_neg_end_l = get_next_label(state);
    const char *div_not_neg_l = get_next_label(state);
    const char *div_neg_end_l = get_next_label(state);
    const char *ret_pos_l = get_next_label(state);
    const char *rem_not_neg_l = get_next_label(state);
    
    // save remainder label for remainder intrinsic
    state->intrinsics[INT_ARTH_DIV].rem_label = rem_l;

    // Prologue
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __div (/)"),
    });
    emit(state, (ManoInst) { // Check if divisor is negative
        .type = INST_REG_SNA,
    });
    emit(state, (ManoInst) { 
        .type = INST_MEM_BUN,
        .argument = div_not_neg_l,
    });

    emit(state, (ManoInst) { // Divisor is negative, flip sign flag
        .type = INST_MEM_STA,
        .argument = div_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = sign_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = sign_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = div_neg_end_l,
    });

    emit(state, (ManoInst) { // Divisor is not negative, negate it
        .type = INST_REG_CMA,
        .label = div_not_neg_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = div_l,
    });
    
    emit(state, (ManoInst) { // Check if dividend is negative
        .type = INST_MEM_LDA,
        .argument = arg,
        .label = div_neg_end_l,
    });

    emit(state, (ManoInst) {
        .type = INST_REG_SNA,
    });
    emit(state, (ManoInst) { // Dividend is not negative, skip
        .type = INST_MEM_BUN,
        .argument = arg_neg_end_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = arg,
    });
    emit(state, (ManoInst) { // Dividend is negative, flip sign flag, and set rem neg to 1 (true)
        .type = INST_MEM_LDA,
        .argument = sign_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = sign_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = rem_neg_l,
    });

    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
        .label = arg_neg_end_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = count_c,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = count_l,
    });
    // Loop
    emit(state, (ManoInst) {
        .type = INST_REG_CLE,
        .label = loop_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CIL,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CIL,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = div_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZE,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = sub_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = sub_end_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = rem_l,
        .label = sub_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = arg,
    });
    // Loop condition
    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = count_l,
        .label = sub_end_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = loop_l,
    });
    
    // Epilogue
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = rem_neg_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SPA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = rem_not_neg_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = rem_neg_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = sign_l,
        .label = rem_not_neg_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SNA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = ret_pos_l,
    });

    emit(state, (ManoInst) { // sign negative, reset it
        .type = INST_REG_CLA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = sign_l,
    });
    emit(state, (ManoInst) { // negate the qoutient
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });

    emit(state, (ManoInst) { // return as is
        .type = INST_MEM_LDA,
        .argument = arg,
        .label = ret_pos_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });

    // Data section
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = div_l,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = count_l,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = sign_l,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = rem_neg_l,
    });
}

static void emit_arth_ugn_div(CodegenState *state, const char *label) {
    const char *arg = get_intrinsic_arg1(state, INT_ARTH_UGN_DIV);
    const char *count_c = symbol_get_map_const_number(state->symbols, -16);
    const char *rem_l = get_next_label(state);
    const char *div_l = get_next_label(state);
    const char *count_l = get_next_label(state);

    const char *loop_l = get_next_label(state);
    const char *sub_l = get_next_label(state);
    const char *sub_end_l = get_next_label(state);

    // save remainder label for remainder intrinsic
    state->intrinsics[INT_ARTH_UGN_DIV].rem_label = rem_l;

    // Prologue
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __udiv (unsigned /)"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = div_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CLA,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = count_c,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = count_l,
    });
    // Loop
    emit(state, (ManoInst) {
        .type = INST_REG_CLE,
        .label = loop_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CIL,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CIL,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ADD,
        .argument = div_l,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_SZE,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = sub_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = sub_end_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = rem_l,
        .label = sub_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = arg,
    });
    // Loop condition
    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = count_l,
        .label = sub_end_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = loop_l,
    });

    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });

    // Data section
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = arg,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = div_l,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = count_l,
    });
}

static void emit_arth_ugn_rem(CodegenState *state, const char *label) {
    const char *div_l = enable_intrinsic(state, INT_ARTH_UGN_DIV);
    const char *rem_l = state->intrinsics[INT_ARTH_UGN_DIV].rem_label;

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __urem (unsigned %%)"),
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BSA,
        .argument = div_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
}

static void emit_arth_rem(CodegenState *state, const char *label) {
    const char *div_l = enable_intrinsic(state, INT_ARTH_DIV);
    const char *rem_l = state->intrinsics[INT_ARTH_DIV].rem_label;

    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __rem (%%)"),
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BSA,
        .argument = div_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = rem_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
}

static void emit_mem_cpy(CodegenState *state, const char *label) {
    const char *src = get_intrinsic_arg1(state, INT_MEM_CPY);
    const char *dest = get_intrinsic_arg2(state, INT_MEM_CPY);
    const char *counter = get_next_label(state);
    const char *loop_l = get_next_label(state);
    
    emit(state, (ManoInst) {
        .type = INST_PSI_HEX,
        .argument = "0",
        .label = label,
        .comment = debug_message(state, "intrinsic __memcpy"),
    });
    emit(state, (ManoInst) {
        .type = INST_REG_CMA,
    });
    emit(state, (ManoInst) {
        .type = INST_REG_INC,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = counter,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_LDA,
        .argument = src,
        .indirect = true,
        .label = loop_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_STA,
        .argument = dest,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = src,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = dest,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_ISZ,
        .argument = counter,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = loop_l,
    });
    emit(state, (ManoInst) {
        .type = INST_MEM_BUN,
        .argument = label,
        .indirect = true,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_DEC,
        .argument = "0",
        .label = dest,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_DEC,
        .argument = "0",
        .label = src,
    });
    emit(state, (ManoInst) {
        .type = INST_PSI_DEC,
        .argument = "0",
        .label = counter,
    });
}

const IntrinsicEmitter emitters[] = {
    [INT_CMP_SGN_LS] = emit_cmp_ls,
    [INT_CMP_SGN_GR] = emit_cmp_gr,
    [INT_CMP_SGN_LS_EQ] = emit_cmp_lseq,
    [INT_CMP_SGN_GR_EQ] = emit_cmp_greq,
    [INT_CMP_UGN_LS] = emit_cmp_ugn_ls,
    [INT_CMP_UGN_GR] = emit_cmp_ugn_gr,
    [INT_CMP_UGN_LS_EQ] = emit_cmp_ugn_lseq,
    [INT_CMP_UGN_GR_EQ] = emit_cmp_ugn_greq,
    [INT_CMP_EQ] = emit_cmp_eq,
    [INT_CMP_NEQ] = emit_cmp_neq,
    [INT_BIT_LSH] = emit_bit_lsh,
    [INT_BIT_RSH] = emit_bit_rsh,
    [INT_BIT_OR] = emit_bit_or,
    [INT_BIT_XOR] = emit_bit_xor,
    [INT_ARTH_MUL] = emit_arth_mul,
    [INT_ARTH_DIV] = emit_arth_div,
    [INT_ARTH_REM] = emit_arth_rem,
    [INT_ARTH_UGN_DIV] = emit_arth_ugn_div,
    [INT_ARTH_UGN_REM] = emit_arth_ugn_rem,
    [INT_MEM_CPY] = emit_mem_cpy,
};

static void emit_intrinsics(CodegenState *state) {
    for (size_t i = 0; i < INT_COUNT; i++) {
        IntrinsicEntry *entry = &state->intrinsics[i];
        
        if (!entry->enabled) continue;
        emitters[entry->intr](state, entry->label);
    }
}

static const char *get_intrinsic_arg1(CodegenState *state, Intrinsic intr) {
    if (intr == INT_ARTH_REM) {
        return get_intrinsic_arg1(state, INT_ARTH_DIV); // Share the dividend slot!
    }
    if (intr == INT_ARTH_UGN_REM) {
        return get_intrinsic_arg1(state, INT_ARTH_UGN_DIV);
    }
    const char **label = &state->intrinsics[intr].arg_labels[0];
    if (*label == nullptr) {
        *label = get_next_label(state);
    }
    return *label;
}

static const char *get_intrinsic_arg2(CodegenState *state, Intrinsic intr) {
    const char **label = &state->intrinsics[intr].arg_labels[1];
    if (*label == nullptr) {
        *label = get_next_label(state);
    }
    return *label;
}