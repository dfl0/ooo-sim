#include <assert.h>
#include <stddef.h>
#include <string.h>

#include "cpu_state.h"

static void
test_bis_limit(const char *program)
{
    CPU *cpu = cpu_init(program);
    assert(cpu != NULL);
    const CPUState *state = &cpu->current;
    int stalls = 0;
    while (cpu_step(cpu) == 0)
    {
        assert(state->bis.count <= BIS_SIZE && state->clock < 100);
        const char *stall = cpu->last_events.dispatch_stall;
        if (stall != NULL && strcmp(stall, "BIS full") == 0)
        {
            assert(state->dispatch.pc == CODE_BASE + 32);
            ++stalls;
        }
    }
    // the fifth branch waits for the first one to resolve
    assert(state->halted && stalls > 0 && state->bis.count == 0);
    assert(state->uprf[state->back_map[3].physical].value == 1);
    cpu_stop(cpu);
}

static int
count_ret_flushes(CPU *cpu)
{
    const CPUState *state = &cpu->current;
    int flushes = 0;
    while (cpu_step(cpu) == 0)
    {
        assert(state->clock < 300 && state->ras.count <= RAS_SIZE);
        if (state->redirect.valid)
        {
            int index = state->rob.tail;
            const ROBEntry *entry = &state->rob.entry[(index + ROB_SIZE - 1) % ROB_SIZE];
            flushes += entry->instruction.opcode == OPCODE_RET;
        }
    }
    assert(state->halted);
    return flushes;
}

static void
test_returns(const char *calls, const char *deep_calls)
{
    // two calls, and a wrong-path RET that must not lose a return address
    CPU *cpu = cpu_init(calls);
    assert(cpu != NULL);
    assert(count_ret_flushes(cpu) == 0);
    assert(cpu->current.uprf[cpu->current.back_map[5].physical].value == 2);
    cpu_stop(cpu);

    // five nested calls overflow the stack, so the last return waits for its target
    cpu = cpu_init(deep_calls);
    assert(cpu != NULL);
    assert(count_ret_flushes(cpu) == 1);
    assert(cpu->current.uprf[cpu->current.back_map[6].physical].value == 5);
    cpu_stop(cpu);
}

static void
test_btb(const char *loop)
{
    CPU *cpu = cpu_init(loop);
    assert(cpu != NULL);
    CPUState *state = &cpu->current;
    int flushes = 0;
    while (cpu_step(cpu) == 0)
    {
        assert(state->clock < 300);
        flushes += state->redirect.valid;
    }
    // ten iterations: wrong on the first branch and on the loop exit only
    assert(state->halted && flushes == 2);
    assert(state->uprf[state->back_map[2].physical].value == 55);
    int i = btb_find(state->btb, CODE_BASE + 16);
    assert(i != NONE && state->btb[i].counter == 2 && state->btb[i].target == CODE_BASE + 8);

    cpu_reset(cpu);
    for (int pc = 0; pc < BTB_SIZE; ++pc)
    {
        state->clock++;
        btb_update(state, pc, 100, true);
    }
    for (int n = 0; n < 5; ++n)
    {
        state->clock++;
        btb_update(state, 0, 100, n < 2);
        assert(state->btb[0].counter == (n < 2 ? 3 : 4 - n));
    }
    // a full BTB replaces the least recently used branch, which is now pc 1
    btb_update(state, 50, 100, false);
    assert(btb_find(state->btb, 1) == NONE && btb_find(state->btb, 0) != NONE);
    assert(state->btb[btb_find(state->btb, 50)].counter == 3);
    cpu_stop(cpu);
}

int
main(int argc, char **argv)
{
    assert(argc == 5);
    test_bis_limit(argv[1]);
    test_returns(argv[2], argv[3]);
    test_btb(argv[4]);
    return 0;
}
