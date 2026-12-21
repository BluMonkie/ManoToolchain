#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "io_ctrl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MANO_MEMORY_SIZE 4096
#define INVALID_ADDRESS 0xFFFF
#define MANO_ADDRESS_MASK 0xFFF 

#define INTERRUPT_ADDRESS 0x0000
#define ISR_ADDRESS 0x0001

#ifdef __cplusplus
extern "C" {
#endif

typedef uint16_t Word;
typedef uint16_t Address;
typedef uint8_t IO;

typedef enum {
    // Memory reference
    INST_AND,
    INST_ADD,
    INST_LDA,
    INST_STA,
    INST_BUN,
    INST_BSA,
    INST_ISZ,

    // Register reference
    INST_CLA,
    INST_CLE,
    INST_CMA,
    INST_CME,
    INST_CIR,
    INST_CIL,
    INST_INC,
    INST_SPA,
    INST_SNA,
    INST_SZA,
    INST_SZE,
    INST_HLT,

    // I/O
    INST_INP,
    INST_OUT,
    INST_SKI,
    INST_SKO,
    INST_ION,
    INST_IOF,

    INST_INVALID
} InstOpcode;

typedef struct {
    InstOpcode opcode;
    Address operand;
    bool is_indirect;
} Instruction;

typedef struct {
    Address PC;

    Word AC;
    
    IO INPR;
    IO OUTR;

    bool FGI;
    bool FGO;
    bool IEN;
    bool IEN_pending;
    bool in_interrupt;
    uint16_t isr_return_address;
    bool E;
} CPU;

typedef struct {
    Word data[MANO_MEMORY_SIZE];
} Memory;

typedef struct System {
    CPU cpu;
    Memory mem;
    bool halted;
    IoCtrl io;

    uint64_t freq;
} System;

static inline Address address_add(Address a, Address b) {
    return (a + b) & MANO_ADDRESS_MASK;
}

static inline Address address_inc(Address a) {
    return address_add(a, 1);
}

static inline Address address_from_word(Word word) {
    return word & MANO_ADDRESS_MASK;
}

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
}
#endif
