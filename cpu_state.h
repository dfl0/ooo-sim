#ifndef CPU_STATE_H
#define CPU_STATE_H

#include <stdbool.h>
#include <stdint.h>

#include "cpu.h"
#include "instruction.h"

enum { UPRF_SIZE = 128, ROB_SIZE = 64, INT_RS_SIZE = 4 };

typedef struct PhysicalRegister
{
    int value;
    bool value_valid;
} PhysicalRegister;

typedef struct RegisterMapping
{
    bool valid;
    int physical;
} RegisterMapping;

typedef struct ValueFreeList
{
    int entries[UPRF_SIZE];
    int head;
    int tail;
    int count;
} ValueFreeList;

typedef struct FrontendLatch
{
    bool occupied;
    uint64_t id;
    int pc;
    Instruction instruction;
} FrontendLatch;

typedef struct ROBEntry
{
    uint64_t id;
    int pc;
    Instruction instruction;
    bool has_destination;
    int physical_destination;
    bool complete;
} ROBEntry;

typedef struct IntRSEntry
{
    bool occupied;
    uint64_t id;
    int opcode;
    int literal;
    int physical_destination;
    int rob_index;
    bool ready;
} IntRSEntry;

typedef struct IntFUStage
{
    bool occupied;
    uint64_t id;
    int literal;
    int physical_destination;
    int rob_index;
} IntFUStage;

typedef struct PendingResult
{
    bool valid;
    uint64_t id;
    int value;
    int physical_destination;
    int rob_index;
} PendingResult;

typedef struct CPUState
{
    int pc;
    int clock;
    uint64_t next_instruction_id;
    bool fetch_stopped;
    bool halted;
    FrontendLatch decode;
    FrontendLatch dispatch;
    PhysicalRegister uprf[UPRF_SIZE];
    RegisterMapping front_map[REG_FILE_SIZE];
    RegisterMapping back_map[REG_FILE_SIZE];
    ValueFreeList value_free;
    ROBEntry rob[ROB_SIZE];
    int rob_head;
    int rob_tail;
    int rob_count;
    IntRSEntry int_rs[INT_RS_SIZE];
    IntFUStage int_fu;
    PendingResult int_result;
    uint64_t retired;
} CPUState;

// display history, not scheduling or forwarding state
typedef struct FrontendEvents
{
    uint64_t committed_id;
    uint64_t issued_id;
    uint64_t executed_id;
    uint64_t written_id;
    int written_physical;
    int written_value;
    uint64_t fetched_id;
    uint64_t decoded_id;
    uint64_t dispatched_id;
    bool renamed;
    int architectural_destination;
    int physical_destination;
    const char *dispatch_stall;
    bool stopped_fetch;
} FrontendEvents;

struct CPU
{
    // loaded once and not copied with the per-cycle state
    Instruction *code_memory;
    int code_memory_size;
    CPUState current;
    CPUState next;
    FrontendEvents last_events;
};

#endif
