#include "optimizer.h"
#include "common/vector.h"
#include "defs.h"
#include <string.h>

static bool should_skip(OptimizerState *state);
// static bool is_skip_inst(ManoInstType type);

// Foundation for an additional optimization pass
OptimizerState optimizer_new(Vector instructions) {
    return (OptimizerState) {
        .instructions = instructions,
        .opti_inst = vector_new(sizeof(ManoInst)),
    };
}

void optimize_program(OptimizerState *state) {
    for (state->index = 0; state->index < state->instructions.size; state->index++) {
        if (!should_skip(state)) {
            vector_push(&state->opti_inst, (ManoInst *) vector_at(&state->instructions, state->index));
        }
    }
}

static bool should_skip(OptimizerState *state) {
    ManoInst *curr = vector_at(&state->instructions, state->index);
    // ManoInst *next = nullptr;
    // ManoInst *prev_prev = nullptr;
    ManoInst *prev = nullptr;
    // if (state->index + 1 < state->instructions.size) {
    //     next = vector_at(&state->instructions, state->index + 1);
    // } 

    if (state->index >= 1) {
        prev = vector_at(&state->instructions, state->index - 1);
    } 

    // if (state->index >= 2) {
    //     prev_prev = vector_at(&state->instructions, state->index - 2);
    // } 

    // Eliminates STA X, LDA X Pair
    if (prev != nullptr && prev->type == INST_MEM_STA) {
        if (curr->type == INST_MEM_LDA && curr->label == nullptr && curr->indirect == prev->indirect) {
            if (strcmp(prev->argument, curr->argument) == 0) {
                return true;
            }
        }
    }

    return false;
}

// static bool is_skip_inst(ManoInstType type) {
//     switch (type) {
//         case INST_REG_SPA:
//         case INST_REG_SNA:
//         case INST_REG_SZA:
//         case INST_REG_SZE:
//         case INST_MEM_ISZ:
//         case INST_IO_SKI:
//         case INST_IO_SKO:
//             return true;
//         default: 
//             return false;
//     }

//     return false;
// }