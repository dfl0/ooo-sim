#ifndef CPU_STATE_H
#define CPU_STATE_H

#include <stdbool.h>
#include <stdint.h>

#include "cpu.h"
#include "instruction.h"
#include "isa.h"

enum {
    RAT_CC = REG_FILE_SIZE, // RAT index of the CC register
    RAT_SIZE = REG_FILE_SIZE + 1,

    UPRF_SIZE = 128,
    UCPRF_SIZE = 8,
    ROB_SIZE = 64,
    LSQ_SIZE = 8,
    BIS_SIZE = 4,
    BTB_SIZE = 4,
    RAS_SIZE = 4,
    CHECKPOINT_SIZE = ROB_SIZE,

    INT_RS_SIZE = 4,
    MUL_RS_SIZE = 2,
    LSU_RS_SIZE = 6,
    BR_RS_SIZE = 4,
    RS_MAX_SIZE = 6,

    MUL_STAGES = 2,
    MEM_LATENCY = 3, // includes the LSQ dequeue cycle

    CODE_BASE = 4000,
    DATA_MEMORY_SIZE = 1000,
};

#define NONE (-1)

static inline int
rs_capacity(FuKind fu)
{
    switch (fu)
    {
        case FU_INT:
            return INT_RS_SIZE;
        case FU_MUL:
            return MUL_RS_SIZE;
        case FU_LSU:
            return LSU_RS_SIZE;
        default:
            return BR_RS_SIZE;
    }
}

enum { FLAG_Z = 0x1, FLAG_N = 0x2, FLAG_P = 0x4 };

typedef struct Src
{
    int arch;
    int phys; // NONE: no physical mapping
    bool ready;
    int value;
} Src;

typedef struct Ras
{
    int addr[RAS_SIZE];
    int tos; // next free slot
    int count;
} Ras;

typedef struct Uop
{
    bool valid;
    uint64_t id;
    int pc;
    Instruction instruction;

    Src src[3];
    Src cc_src;
    int dest_phys;
    int dest_cc;

    int rob_index;
    int lsq_index;
    int checkpoint;

    int pred_next_pc; // NONE: fetch waits for the target
    Ras ras; // as fetch left it, for the checkpoint

    int result;
    uint8_t flags;
    int mem_addr;
} Uop;

typedef struct PhysicalRegister
{
    int value;
    bool value_valid;
} PhysicalRegister;

typedef struct CCRegister
{
    uint8_t flags;
    bool valid;
} CCRegister;

typedef struct FreeList
{
    int entries[UPRF_SIZE];
    int size;
    int head;
    int tail;
    int count;
    uint64_t allocs; // total ever allocated
} FreeList;

typedef struct RegisterMapping
{
    bool valid;
    int physical;
} RegisterMapping;

typedef enum Exception
{
    EXC_NONE,
    EXC_UNSUPPORTED,
    EXC_DATA_ADDRESS,
    EXC_BRANCH_TARGET
} Exception;

typedef struct ROBEntry
{
    bool valid;
    uint64_t id;
    int pc;
    Instruction instruction;
    int arch_dest;
    int dest_phys;
    int dest_cc;
    int lsq_index;
    int checkpoint;
    bool complete;
    Exception exception; // reported at commit, so wrong-path faults are dropped
    int64_t exception_value;
} ROBEntry;

typedef struct Rob
{
    ROBEntry entry[ROB_SIZE];
    int head;
    int tail;
    int count;
} Rob;

typedef enum LsqState { LSQ_WAIT_ADDR, LSQ_READY, LSQ_IN_MEMORY, LSQ_DONE } LsqState;

typedef struct LsqEntry
{
    bool valid;
    uint64_t id;
    bool is_load;
    int rob_index;
    bool addr_valid;
    int addr;
    Src data;
    int dest_phys;
    LsqState state;
    int cycles_left;
} LsqEntry;

typedef struct Lsq
{
    LsqEntry entry[LSQ_SIZE];
    int head;
    int tail;
    int count;
} Lsq;

typedef enum BusKind { BUS_INT, BUS_MUL, BUS_BR, BUS_MEM, NUM_BUSES } BusKind;

typedef struct Bus
{
    bool valid;
    uint64_t id;
    int rob_index;
    int dest_phys;
    int dest_cc;
    int value;
    uint8_t flags;
} Bus;

typedef struct BtbEntry
{
    bool valid;
    int pc;
    int target;
    int counter; // 0..3, >= 2 predicts taken
    uint64_t last_use; // the least recently resolved branch is replaced
} BtbEntry;

typedef struct BisEntry
{
    bool valid; // false once resolved
    uint64_t id;
    int rob_index;
    int checkpoint;
} BisEntry;

typedef struct Bis
{
    BisEntry entry[BIS_SIZE];
    int head;
    int tail;
    int count;
} Bis;

typedef struct Checkpoint
{
    bool valid;
    uint64_t owner_id;
    RegisterMapping front_map[RAT_SIZE];
    RegisterMapping back_map[RAT_SIZE]; // not restored on rollback
    int uprf_free_head;
    uint64_t uprf_free_allocs;
    int ucprf_free_head;
    uint64_t ucprf_free_allocs;
    int bis_head, bis_tail; // not restored: the flush drops younger entries
    Ras ras;
} Checkpoint;

typedef struct Redirect
{
    bool valid;
    int target_pc; // NONE: bad target, stop fetching
    uint64_t flush_after_id;
    int checkpoint;
    int push_ras;
} Redirect;

typedef struct CPUState
{
    int clock;
    uint64_t next_instruction_id;
    uint64_t retired;
    bool halted;

    int pc;
    bool fetch_stopped;
    Uop decode;
    Uop dispatch;
    BtbEntry btb[BTB_SIZE];
    Ras ras;
    Bis bis;
    Checkpoint checkpoint[CHECKPOINT_SIZE];
    Redirect redirect;

    RegisterMapping front_map[RAT_SIZE];
    RegisterMapping back_map[RAT_SIZE];
    PhysicalRegister uprf[UPRF_SIZE];
    CCRegister ucprf[UCPRF_SIZE];
    FreeList uprf_free;
    FreeList ucprf_free;

    Uop rs[NUM_FUS][RS_MAX_SIZE];
    Uop fu_int;
    Uop fu_mul[MUL_STAGES];
    Uop fu_lsu;
    Uop fu_br;
    Bus bus[NUM_BUSES];
    Rob rob;
    Lsq lsq;
    LsqEntry mem_op;

    int memory[DATA_MEMORY_SIZE];
} CPUState;

typedef struct ForwardedOperand
{
    uint64_t consumer_id;
    BusKind bus;
    int operand;
} ForwardedOperand;

// display history, not scheduling or forwarding state
typedef struct FrontendEvents
{
    uint64_t committed_id;
    uint64_t resolved_branch_id;
    bool branch_taken;
    uint64_t issued_id[NUM_FUS];
    Bus writeback[NUM_BUSES];
    ForwardedOperand forwarded[NUM_FUS * 4];
    int forwarded_count;
    Uop fetched;
    int fetched_btb_slot;
    BtbEntry fetched_btb;
    uint64_t decoded_id;
    uint64_t dispatched_id;
    bool renamed;
    int architectural_destination;
    int physical_destination;
    const char *dispatch_stall;
    bool stopped_fetch;
} FrontendEvents;

enum { TIMELINE_CYCLES = 12, TIMELINE_CELLS = ROB_SIZE + 3 };

typedef struct TimelineCell
{
    uint64_t id;
    int pc;
    const char *stage;
} TimelineCell;

typedef struct TimelineCycle
{
    int count;
    TimelineCell cells[TIMELINE_CELLS];
} TimelineCycle;

struct CPU
{
    // loaded once and not copied with the per-cycle state
    Instruction *code_memory;
    int code_memory_size;
    CPUState current;
    CPUState next;
    FrontendEvents last_events;
    TimelineCycle timeline[TIMELINE_CYCLES];
};

void cpu_record_timeline(CPU *cpu);

static inline void
freelist_init(FreeList *list, int size)
{
    *list = (FreeList){ .size = size, .count = size };
    for (int i = 0; i < size; ++i)
    {
        list->entries[i] = i;
    }
}

static inline int
freelist_alloc(FreeList *list)
{
    if (list->count == 0)
    {
        return NONE;
    }
    int reg = list->entries[list->head];
    list->head = (list->head + 1) % list->size;
    list->count--;
    list->allocs++;
    return reg;
}

static inline void
freelist_free(FreeList *list, int reg)
{
    list->entries[list->tail] = reg;
    list->tail = (list->tail + 1) % list->size;
    list->count++;
}

static inline int
rs_count(const CPUState *state, FuKind fu)
{
    int count = 0;
    for (int i = 0; i < rs_capacity(fu); ++i)
    {
        count += state->rs[fu][i].valid;
    }
    return count;
}

static inline bool
uop_ready(const Uop *uop)
{
    for (int i = 0; i < 3; ++i)
    {
        if (uop->src[i].arch != NONE && !uop->src[i].ready)
        {
            return false;
        }
    }
    return uop->cc_src.arch == NONE || uop->cc_src.ready;
}

static inline Uop
uop_empty(void)
{
    Uop uop = {0};
    for (int i = 0; i < 3; ++i)
    {
        uop.src[i] = (Src){ .arch = NONE, .phys = NONE };
    }
    uop.cc_src = (Src){ .arch = NONE, .phys = NONE };
    uop.dest_phys = uop.dest_cc = NONE;
    uop.rob_index = uop.lsq_index = uop.checkpoint = NONE;
    uop.pred_next_pc = NONE;
    return uop;
}

int state_checkpoint_save(CPUState *state, uint64_t branch_id);
void state_checkpoint_restore(CPUState *state, int checkpoint);
void state_checkpoint_release(CPUState *state, int checkpoint);
void state_flush_after(CPUState *state, uint64_t id);

void ras_push(Ras *ras, int addr);
int ras_pop(Ras *ras);
int btb_find(const BtbEntry *btb, int pc);
void btb_update(CPUState *state, int pc, int target, bool taken);

void bis_push(Bis *bis, const Uop *uop);
void bis_resolve(Bis *bis, uint64_t id);

#endif
