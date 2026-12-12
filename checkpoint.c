#include <string.h>

#include "cpu_state.h"

static void
freelist_rewind(FreeList *list, int head, uint64_t allocs)
{
    list->count += (int)(list->allocs - allocs);
    list->head = head;
    list->allocs = allocs;
}

int
state_checkpoint_save(CPUState *state, uint64_t branch_id)
{
    for (int i = 0; i < CHECKPOINT_SIZE; ++i)
    {
        Checkpoint *cp = &state->checkpoint[i];
        if (cp->valid)
        {
            continue;
        }
        cp->valid = true;
        cp->owner_id = branch_id;
        memcpy(cp->front_map, state->front_map, sizeof(cp->front_map));
        memcpy(cp->back_map, state->back_map, sizeof(cp->back_map));
        cp->uprf_free_head = state->uprf_free.head;
        cp->uprf_free_allocs = state->uprf_free.allocs;
        cp->ucprf_free_head = state->ucprf_free.head;
        cp->ucprf_free_allocs = state->ucprf_free.allocs;
        cp->bis_head = state->bis.head;
        cp->bis_tail = state->bis.tail;
        return i;
    }
    return NONE;
}

void
state_checkpoint_restore(CPUState *state, int checkpoint)
{
    const Checkpoint *cp = &state->checkpoint[checkpoint];
    memcpy(state->front_map, cp->front_map, sizeof(state->front_map));
    state->ras = cp->ras;
    freelist_rewind(&state->uprf_free, cp->uprf_free_head, cp->uprf_free_allocs);
    freelist_rewind(&state->ucprf_free, cp->ucprf_free_head, cp->ucprf_free_allocs);
}

void
state_checkpoint_release(CPUState *state, int checkpoint)
{
    state->checkpoint[checkpoint].valid = false;
}

static void
flush_uop(Uop *uop, uint64_t id)
{
    if (uop->valid && uop->id > id)
    {
        uop->valid = false;
    }
}

void
state_flush_after(CPUState *state, uint64_t id)
{
    flush_uop(&state->decode, id);
    flush_uop(&state->dispatch, id);
    for (int fu = 0; fu < NUM_FUS; ++fu)
    {
        for (int i = 0; i < RS_MAX_SIZE; ++i)
        {
            flush_uop(&state->rs[fu][i], id);
        }
    }
    flush_uop(&state->fu_int, id);
    for (int i = 0; i < MUL_STAGES; ++i)
    {
        flush_uop(&state->fu_mul[i], id);
    }
    flush_uop(&state->fu_lsu, id);
    flush_uop(&state->fu_br, id);
    for (int i = 0; i < NUM_BUSES; ++i)
    {
        if (state->bus[i].valid && state->bus[i].id > id)
        {
            state->bus[i].valid = false;
        }
    }
    while (state->rob.count > 0)
    {
        int last = (state->rob.tail + ROB_SIZE - 1) % ROB_SIZE;
        if (state->rob.entry[last].id <= id)
        {
            break;
        }
        state->rob.entry[last].valid = false;
        state->rob.tail = last;
        state->rob.count--;
    }
    while (state->lsq.count > 0)
    {
        int last = (state->lsq.tail + LSQ_SIZE - 1) % LSQ_SIZE;
        if (state->lsq.entry[last].id <= id)
        {
            break;
        }
        state->lsq.entry[last].valid = false;
        state->lsq.tail = last;
        state->lsq.count--;
    }
    while (state->bis.count > 0)
    {
        int last = (state->bis.tail + BIS_SIZE - 1) % BIS_SIZE;
        if (state->bis.entry[last].id <= id)
        {
            break;
        }
        state->bis.entry[last].valid = false;
        state->bis.tail = last;
        state->bis.count--;
    }
    for (int i = 0; i < CHECKPOINT_SIZE; ++i)
    {
        if (state->checkpoint[i].valid && state->checkpoint[i].owner_id > id)
        {
            state->checkpoint[i].valid = false;
        }
    }
}

void
bis_push(Bis *bis, const Uop *uop)
{
    bis->entry[bis->tail] = (BisEntry){
        .valid = true, .id = uop->id,
        .rob_index = uop->rob_index, .checkpoint = uop->checkpoint
    };
    bis->tail = (bis->tail + 1) % BIS_SIZE;
    bis->count++;
}

void
bis_resolve(Bis *bis, uint64_t id)
{
    for (int i = 0; i < BIS_SIZE; ++i)
    {
        if (bis->entry[i].id == id)
        {
            bis->entry[i].valid = false;
        }
    }
    // entries leave in order, once every older branch has resolved
    while (bis->count > 0 && !bis->entry[bis->head].valid)
    {
        bis->head = (bis->head + 1) % BIS_SIZE;
        bis->count--;
    }
}
