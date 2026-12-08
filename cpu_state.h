#ifndef CPU_STATE_H
#define CPU_STATE_H

#include <stdbool.h>
#include <stdint.h>

#include "cpu.h"
#include "instruction.h"

typedef struct FrontendLatch
{
    bool occupied;
    uint64_t id;
    int pc;
    Instruction instruction;
} FrontendLatch;

typedef struct CPUState
{
    int pc;
    int clock;
    uint64_t next_instruction_id;
    bool fetch_stopped;
    bool halted;
    FrontendLatch decode;
    FrontendLatch dispatch;
} CPUState;

struct CPU
{
    // loaded once and not copied with the per-cycle state
    Instruction *code_memory;
    int code_memory_size;
    CPUState current;
    CPUState next;
};

#endif
