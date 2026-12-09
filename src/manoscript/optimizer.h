#pragma once

#include "common/vector.h"
#include <stddef.h>

typedef struct {
    Vector instructions;
    Vector opti_inst;
    size_t index;
} OptimizerState;

OptimizerState optimizer_new(Vector instructions);
void optimize_program(OptimizerState *state);