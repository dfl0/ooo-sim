#include "cpu_state.h"

void
ras_push(Ras *ras, int addr)
{
    // a full stack overwrites its oldest entry
    ras->addr[ras->tos] = addr;
    ras->tos = (ras->tos + 1) % RAS_SIZE;
    if (ras->count < RAS_SIZE)
    {
        ras->count++;
    }
}

int
ras_pop(Ras *ras)
{
    if (ras->count == 0)
    {
        return NONE;
    }
    ras->tos = (ras->tos + RAS_SIZE - 1) % RAS_SIZE;
    ras->count--;
    return ras->addr[ras->tos];
}

int
btb_find(const BtbEntry *btb, int pc)
{
    for (int i = 0; i < BTB_SIZE; ++i)
    {
        if (btb[i].valid && btb[i].pc == pc)
        {
            return i;
        }
    }
    return NONE;
}

void
btb_update(CPUState *state, int pc, int target, bool taken)
{
    BtbEntry *btb = state->btb;
    int i = btb_find(btb, pc);
    if (i == NONE)
    {
        i = 0;
        for (int j = 1; j < BTB_SIZE; ++j)
        {
            if (btb[i].valid && (!btb[j].valid || btb[j].last_use < btb[i].last_use))
            {
                i = j;
            }
        }
        // initial values from the spec
        btb[i] = (BtbEntry){
            .valid = true, .pc = pc, .target = target, .counter = taken ? 2 : 3
        };
    }
    else if (taken && btb[i].counter < 3)
    {
        btb[i].counter++;
    }
    else if (!taken && btb[i].counter > 0)
    {
        btb[i].counter--;
    }
    btb[i].last_use = (uint64_t)state->clock;
}
