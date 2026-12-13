#include <assert.h>
#include <stddef.h>

#include "cpu_state.h"

int
main(int argc, char **argv)
{
    assert(argc == 2);
    CPU *cpu = cpu_init(argv[1]);
    assert(cpu != NULL);
    const CPUState *state = &cpu->current;
    for (int cycle = 1; cycle <= 8; ++cycle)
    {
        assert(cpu_step(cpu) == 0);
        assert(!state->mem_op.valid && state->memory[1] == 0);
    }
    assert(state->lsq.entry[state->lsq.head].id == 3);

    assert(cpu_step(cpu) == 0);
    assert(state->mem_op.id == 3 && state->mem_op.cycles_left == 2);
    assert(state->lsq.entry[state->lsq.head].id == 4);
    assert(cpu_step(cpu) == 0);
    assert(state->mem_op.id == 3 && state->mem_op.cycles_left == 1);
    assert(cpu_step(cpu) == 0);
    assert(state->mem_op.state == LSQ_DONE && state->memory[1] == 0);
    assert(cpu_step(cpu) == 0);
    assert(!state->mem_op.valid && state->memory[1] == 9);
    assert(cpu->last_events.committed_id == 3);

    assert(cpu_step(cpu) == 0);
    assert(state->mem_op.id == 4 && state->mem_op.cycles_left == 2);
    assert(cpu_step(cpu) == 0 && !state->bus[BUS_MEM].valid);
    assert(cpu_step(cpu) == 0);
    const Bus *bus = &state->bus[BUS_MEM];
    assert(bus->valid && bus->id == 4 && bus->value == 9);
    // the early tag lets the ADD issue while the load finishes
    assert(!state->uprf[bus->dest_phys].value_valid);
    assert(state->fu_int.valid && state->fu_int.id == 5);
    assert(cpu_step(cpu) == 0);
    assert(cpu->last_events.writeback[BUS_MEM].id == 4);
    assert(state->bus[BUS_INT].id == 5 && state->bus[BUS_INT].value == 18);
    assert(!state->back_map[3].valid);
    assert(cpu_step(cpu) == 0 && cpu->last_events.committed_id == 4);

    bool wrong_path_address_ready = false, branch_flushed = false;
    for (int cycle = 18; cycle <= 50 && !state->halted; ++cycle)
    {
        assert(cpu_step(cpu) >= 0);
        for (int i = 0; i < LSQ_SIZE; ++i)
        {
            const LsqEntry *entry = &state->lsq.entry[i];
            wrong_path_address_ready |= entry->valid && entry->id == 10 && entry->addr_valid;
        }
        branch_flushed |= state->redirect.valid && state->redirect.flush_after_id == 9;
        assert(!state->mem_op.valid || state->mem_op.id != 10);
    }
    assert(state->halted && state->retired == 10);
    assert(wrong_path_address_ready && branch_flushed);
    assert(state->memory[2] == 18 && state->lsq.count == 0 && !state->mem_op.valid);
    RegisterMapping result = state->back_map[5];
    assert(result.valid && state->uprf[result.physical].value == 18);
    cpu_stop(cpu);
    return 0;
}
