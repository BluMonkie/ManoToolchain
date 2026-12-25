#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "executor.h"
#include "decoder.h"
#include "io_ctrl.h"
#include "defs.h"
#include "common/io_utils.h"

const uint64_t TICKS_PER_SECOND = 100ULL;
const uint64_t US_PER_TICK = 1000000ULL / TICKS_PER_SECOND;
const uint64_t INP_POLL_FREQ_UNBOUND = 512;

static void execute_instruction(System *sys, Instruction inst);
static void check_io(System *sys);
static void run_cycle(System *sys);
static void handle_interrupt(System *sys);
static void execute_mr_instruction(System *sys, Instruction inst);
static void execute_rr_instruction(System *sys, Instruction inst);
static void execute_io_instruction(System *sys, Instruction inst);

static void wait_until_us(uint64_t deadline);

void execute_instructions(System *sys) {
    uint64_t inst_per_tick = 0;
    sys->cpu.FGO = true;

    if (sys->freq > 0) {
        inst_per_tick = sys->freq / TICKS_PER_SECOND;
        if (inst_per_tick == 0) inst_per_tick = 1;
    } else {
        uint64_t inst_count = 0;
        while (!sys->halted) {
            run_cycle(sys);
            
            if (inst_count++ >= INP_POLL_FREQ_UNBOUND) {
                check_io(sys);

                inst_count = 0;
            }
        }
        check_io(sys);
        return;
    }

    uint64_t next = now_us();
    while (!sys->halted) {
        uint64_t inst_counter = 0;
        
        check_io(sys);

        while (!sys->halted && inst_counter < inst_per_tick) {
            inst_counter++;
            run_cycle(sys);
        }
        if (sys->halted) break;

        next = next + US_PER_TICK;
        uint64_t current = now_us();

        // Reset clock if fell wayy too behind
        if (current > next + 50000ULL) {
            next = now_us();
        }

        wait_until_us(next);
    }
    check_io(sys);
}

static void check_io(System *sys) {
    if (!sys->cpu.FGI && is_in_avbl(&sys->io)) {
        sys->cpu.INPR = process_in(&sys->io);
        sys->cpu.FGI = true;
    }
    if (sys->cpu.IEN || sys->cpu.in_interrupt) {
        if (!sys->cpu.FGO) {
            process_out(&sys->io, (char) sys->cpu.OUTR);
            sys->cpu.FGO = true;
        }
    }
    io_ctrl_flush(&sys->io);
}

static void run_cycle(System *sys) {
    if (sys->cpu.in_interrupt && sys->cpu.PC == sys->cpu.isr_return_address) {
        sys->cpu.in_interrupt = false;
    }
    
    if (!sys->cpu.FGO && !sys->cpu.IEN && !sys->cpu.in_interrupt) {
        process_out(&sys->io, (char) sys->cpu.OUTR);
        sys->cpu.FGO = true;
    }

    if (sys->cpu.IEN && (sys->cpu.FGI || sys->cpu.FGO)) {
        handle_interrupt(sys);
    }

    bool promote_ien = sys->cpu.IEN_pending;
    sys->cpu.IEN_pending = false;

    Word inst_word = sys->mem.data[sys->cpu.PC];
    
    Instruction inst = decode_instruction(inst_word);
    if (inst.opcode == INST_INVALID) {
        fprintf(stderr, "Error: Invalid instruction %x at %x.\n", inst_word, sys->cpu.PC);
        exit(EXIT_FAILURE);
    }
    sys->cpu.PC = address_inc(sys->cpu.PC);

    execute_instruction(sys, inst);

    if (promote_ien) {
        sys->cpu.IEN = true;
        sys->cpu.in_interrupt = false;
    }
}

static void handle_interrupt(System *sys) {
    sys->cpu.isr_return_address = sys->cpu.PC;
    sys->mem.data[INTERRUPT_ADDRESS] = sys->cpu.PC;
    sys->cpu.PC = ISR_ADDRESS;
    sys->cpu.IEN = false;
    sys->cpu.in_interrupt = true;
}

static void execute_instruction(System *sys, Instruction inst) {
    InstOpcode opcode = inst.opcode;
    if (opcode <= INST_ISZ) {
        execute_mr_instruction(sys, inst);
    } else if (opcode <= INST_HLT) {
        execute_rr_instruction(sys, inst);
    } else if (opcode <= INST_IOF) {
        execute_io_instruction(sys, inst);
    } else {
        fprintf(stderr, "Error: Invalid instruction\n");
        exit(EXIT_FAILURE);
    }
}

static void execute_mr_instruction(System *sys, Instruction inst) {
    Address effective_address = inst.operand;
    if (inst.is_indirect) {
        effective_address = address_from_word(sys->mem.data[effective_address]);
    }

    switch (inst.opcode) {
        case INST_AND:
            sys->cpu.AC &= sys->mem.data[effective_address];
            break;
        case INST_ADD: {
            Word ac = sys->cpu.AC;
            Word mem = sys->mem.data[effective_address];

            uint32_t sum = (uint32_t) ac + (uint32_t) mem;
            sys->cpu.AC = (Word) sum;
            sys->cpu.E = (sum >> 16) & 1;
            break;
        }
        case INST_LDA:
            sys->cpu.AC = sys->mem.data[effective_address];
            break;
        case INST_STA:
            sys->mem.data[effective_address] = sys->cpu.AC;
            break;
        case INST_BUN:
            sys->cpu.PC = effective_address;
            break;
        case INST_BSA:
            sys->mem.data[effective_address] = sys->cpu.PC;
            sys->cpu.PC = address_inc(effective_address);
            break;
        case INST_ISZ:
            sys->mem.data[effective_address]++;

            if (sys->mem.data[effective_address] == 0) {
                sys->cpu.PC = address_inc(sys->cpu.PC);
            }
            break;
        default:
            break;
    }
}

static void execute_rr_instruction(System *sys, Instruction inst) {
    switch (inst.opcode) {
        case INST_CLA:
            sys->cpu.AC = 0;
            break;
        case INST_CLE:
            sys->cpu.E = 0;
            break;
        case INST_CMA:
            sys->cpu.AC = ~sys->cpu.AC;
            break;
        case INST_CME:
            sys->cpu.E = !sys->cpu.E;
            break;
        case INST_CIR: {
            bool old_e = sys->cpu.E;

            sys->cpu.E = sys->cpu.AC & 1u;
            sys->cpu.AC = (sys->cpu.AC >> 1)
                        | ((Word) old_e << 15);
            break;
        }
        case INST_CIL: {
            bool old_e = sys->cpu.E;

            sys->cpu.E = (sys->cpu.AC >> 15) & 1u;
            sys->cpu.AC = (sys->cpu.AC << 1) | old_e;
            break;
        }
        case INST_INC:
            sys->cpu.AC++;
            break;
        case INST_SPA:
            if ((int16_t) sys->cpu.AC > 0) {
                sys->cpu.PC = address_inc(sys->cpu.PC);
            } 
            break;
        case INST_SNA:
            if ((int16_t) sys->cpu.AC < 0) {
                sys->cpu.PC = address_inc(sys->cpu.PC);
            } 
            break;
        case INST_SZA:
            if (sys->cpu.AC == 0) {
                sys->cpu.PC = address_inc(sys->cpu.PC);
            } 
            break;
        case INST_SZE:
            if (!sys->cpu.E) {
                sys->cpu.PC = address_inc(sys->cpu.PC);
            } 
            break;
        case INST_HLT:
            sys->halted = true;
            break;
        default:
            break;
    }
}

// TODO: Implement interrupts
static void execute_io_instruction(System *sys, Instruction inst) {
    switch(inst.opcode) {
        case INST_INP:
            sys->cpu.AC = (sys->cpu.AC & 0xFF00u) | sys->cpu.INPR;
            sys->cpu.FGI = false;
            if (!sys->cpu.IEN) {
                check_io(sys);
            }
            break;
        case INST_OUT:
            sys->cpu.OUTR = sys->cpu.AC;
            sys->cpu.FGO = false;
            break;
        case INST_SKI:
            if (sys->cpu.FGI) {
                sys->cpu.PC = address_inc(sys->cpu.PC);
            }
            break;
        case INST_SKO:
            if (sys->cpu.FGO) {
                sys->cpu.PC = address_inc(sys->cpu.PC);
            }
            break;
        case INST_ION:
            sys->cpu.IEN_pending = true;
            break;
        case INST_IOF:
            sys->cpu.IEN = false;
            sys->cpu.IEN_pending = false;
            sys->cpu.in_interrupt = false;
            break;
        default:
            break;
    }
}

static void wait_until_us(uint64_t deadline) {
    uint64_t current;
    while ((current = now_us()) < deadline) {
        if ((deadline - current) > 2000ULL) {
            sleep_ms(1);
        }
    }
}
