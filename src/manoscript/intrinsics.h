#pragma once

typedef enum {
    INT_CMP_SGN_LS,
    INT_CMP_SGN_GR,
    INT_CMP_SGN_LS_EQ,
    INT_CMP_SGN_GR_EQ,
    INT_CMP_UGN_LS,
    INT_CMP_UGN_GR,
    INT_CMP_UGN_LS_EQ,
    INT_CMP_UGN_GR_EQ,
    INT_CMP_EQ,
    INT_CMP_NEQ,
    INT_BIT_LSH,
    INT_BIT_RSH,
    INT_BIT_OR,
    INT_BIT_XOR,
    INT_ARTH_MUL,
    INT_ARTH_DIV,
    INT_ARTH_REM,
    INT_ARTH_UGN_DIV,
    INT_ARTH_UGN_REM,
    INT_MEM_CPY,
    INT_COUNT,
} Intrinsic;

typedef struct {
    bool enabled;
    Intrinsic intr;
    const char *label;
    const char *arg_labels[2];
    const char *rem_label; // Used only by / and % operators
} IntrinsicEntry;