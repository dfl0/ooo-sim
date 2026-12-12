#include <assert.h>
#include <string.h>

#include "cpu_state.h"

static Uop
latch(uint64_t id, int pc, Instruction instruction)
{
    Uop uop = uop_empty();
    uop.valid = true;
    uop.id = id;
    uop.pc = pc;
    uop.instruction = instruction;
    return uop;
}

static void
prepare_dispatch(CPU *cpu, int opcode)
{
    cpu_reset(cpu);
    cpu->current.fetch_stopped = true;
    cpu->current.dispatch = latch(1, 4000, cpu->code_memory[opcode == OPCODE_HALT ? 2 : 0]);
}

static void
expect_resource_stall(CPU *cpu, const char *reason)
{
    CPUState expected = cpu->current;
    expected.clock++;
    assert(cpu_step(cpu) == 0);
    assert(memcmp(&expected, &cpu->current, sizeof(expected)) == 0);
    assert(strcmp(cpu->last_events.dispatch_stall, reason) == 0);
    assert(cpu->last_events.dispatched_id == 0);
}

static void
test_memory_handoff(const char *program)
{
    CPU *cpu = cpu_init(program);
    assert(cpu != NULL);
    CPUState *state = &cpu->current;
    for (int cycle = 1; cycle <= 8; ++cycle)
    {
        assert(cpu_step(cpu) == 0);
    }
    assert(state->fu_lsu.valid && state->fu_lsu.id == 5);
    assert(!state->lsq.entry[0].addr_valid && state->lsq.entry[0].state == LSQ_WAIT_ADDR);
    assert(cpu_step(cpu) == 0);
    const LsqEntry *store = &state->lsq.entry[0];
    assert(store->addr_valid && store->addr == 0 && store->state == LSQ_READY);
    assert(store->data.arch == 4 && store->data.phys == state->front_map[4].physical);
    assert(!state->uprf[store->data.phys].value_valid);
    assert(state->memory[0] == 0 && !state->rob.entry[store->rob_index].complete);

    const int addresses[] = {12, 20, 16};
    for (int slot = 1; slot <= 3; ++slot)
    {
        assert(cpu_step(cpu) == 0);
        const LsqEntry *entry = &state->lsq.entry[slot];
        assert(entry->valid && entry->id == (uint64_t)(slot + 5));
        assert(entry->addr_valid && entry->addr == addresses[slot - 1]);
        assert(state->rob.entry[entry->rob_index].lsq_index == slot);
        assert(entry->is_load == (slot != 2));
        if (entry->is_load)
        {
            int rd = entry->id == 6 ? 5 : 6;
            assert(entry->dest_phys == state->front_map[rd].physical);
            assert(!state->uprf[entry->dest_phys].value_valid);
        }
        else
        {
            assert(entry->dest_phys == NONE && entry->data.phys == store->data.phys);
        }
    }

    cpu_reset(cpu);
    state->fetch_stopped = true;
    state->dispatch = latch(6, CODE_BASE + 20, cpu->code_memory[5]);
    state->lsq.count = LSQ_SIZE;
    expect_resource_stall(cpu, "LSQ full");
    cpu_stop(cpu);
}

int
main(int argc, char **argv)
{
    assert(argc == 3);
    CPU *cpu = cpu_init(argv[1]);
    assert(cpu != NULL);
    for (int i = 0; i < UPRF_SIZE; ++i)
    {
        assert(cpu->current.uprf_free.entries[i] == i);
        assert(!cpu->current.uprf[i].value_valid);
    }
    for (int i = 0; i < UCPRF_SIZE; ++i)
    {
        assert(cpu->current.ucprf_free.entries[i] == i);
        assert(!cpu->current.ucprf[i].valid);
    }
    for (int i = 0; i < RAT_SIZE; ++i)
    {
        assert(!cpu->current.front_map[i].valid && !cpu->current.back_map[i].valid);
    }
    assert(cpu->current.uprf_free.count == UPRF_SIZE);
    assert(cpu->current.ucprf_free.count == UCPRF_SIZE);
    assert(cpu_step(cpu) == 0 && cpu_step(cpu) == 0);
    assert(cpu->current.rob.count == 0);
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.rob.count == 1 && !cpu->current.rob.entry[0].complete);
    assert(cpu->current.front_map[1].physical == 0 && cpu->current.front_map[1].valid);
    assert(!cpu->current.back_map[1].valid);
    assert(cpu->current.rs[FU_INT][0].valid && uop_ready(&cpu->current.rs[FU_INT][0]));
    assert(cpu->current.rs[FU_INT][0].instruction.imm == 3 && cpu->current.rs[FU_INT][0].rob_index == 0);
    assert(!cpu->current.uprf[0].value_valid);
    assert(cpu->last_events.renamed && cpu->last_events.physical_destination == 0);
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.front_map[1].physical == 1);
    assert(cpu->current.uprf_free.count == UPRF_SIZE - 2);
    assert(cpu->current.rob.entry[0].dest_phys == 0);
    assert(cpu->current.rob.entry[1].dest_phys == 1);
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.rob.count == 3 && cpu->current.rob.entry[2].complete);
    assert(cpu->current.rob.entry[2].arch_dest == NONE && !cpu->current.halted);
    assert(cpu->current.uprf_free.count == UPRF_SIZE - 2);

    prepare_dispatch(cpu, OPCODE_MOVC);
    cpu->current.rob.count = ROB_SIZE;
    expect_resource_stall(cpu, "ROB full");
    prepare_dispatch(cpu, OPCODE_MOVC);
    for (int i = 0; i < INT_RS_SIZE; ++i) cpu->current.rs[FU_INT][i].valid = true;
    expect_resource_stall(cpu, "Int RS full");
    prepare_dispatch(cpu, OPCODE_MOVC);
    cpu->current.uprf_free.count = 0;
    expect_resource_stall(cpu, "no free value register");

    prepare_dispatch(cpu, OPCODE_HALT);
    cpu->current.uprf_free.count = 0;
    for (int i = 0; i < INT_RS_SIZE; ++i) cpu->current.rs[FU_INT][i].valid = true;
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.rob.count == 1 && cpu->current.rob.entry[0].complete);
    assert(cpu->current.uprf_free.count == 0 && !cpu->current.halted);
    prepare_dispatch(cpu, OPCODE_HALT);
    cpu->current.rob.count = ROB_SIZE;
    expect_resource_stall(cpu, "ROB full");

    prepare_dispatch(cpu, OPCODE_MOVC);
    cpu->current.rob.head = cpu->current.rob.tail = ROB_SIZE - 1;
    cpu->current.uprf_free.head = UPRF_SIZE - 1;
    cpu->current.uprf_free.count = 1;
    cpu->current.front_map[1] = (RegisterMapping){ .valid = true, .physical = 3 };
    cpu->current.back_map[1] = cpu->current.front_map[1];
    cpu->current.uprf[3] = (PhysicalRegister){ .value = 7, .value_valid = true };
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.rob.tail == 0 && cpu->current.rob.count == 1);
    assert(cpu->current.uprf_free.head == 0 && cpu->current.uprf_free.count == 0);
    assert(cpu->current.front_map[1].physical == 127);
    assert(cpu->current.back_map[1].physical == 3 && cpu->current.uprf[3].value == 7);
    assert(cpu->current.rs[FU_INT][0].rob_index == ROB_SIZE - 1);

    prepare_dispatch(cpu, OPCODE_MOVC);
    cpu->current.dispatch.instruction.opcode = OPCODE_NOP;
    assert(cpu_step(cpu) == 0 && cpu->current.rob.entry[0].complete);
    assert(cpu_step(cpu) == 0 && cpu->current.retired == 1);

    // an unsupported instruction stops the program only when it reaches commit
    prepare_dispatch(cpu, OPCODE_MOVC);
    cpu->current.dispatch.instruction.opcode = OPCODE_DIV;
    strcpy(cpu->current.dispatch.instruction.opcode_str, "DIV");
    assert(cpu_step(cpu) == 0);
    CPUState before = cpu->current;
    assert(cpu_step(cpu) == -1);
    assert(memcmp(&before, &cpu->current, sizeof(before)) == 0);
    cpu_reset(cpu);
    assert(cpu->current.rob.count == 0 && !cpu->current.rs[FU_INT][0].valid);
    assert(cpu->current.uprf_free.count == UPRF_SIZE);
    assert(!cpu->current.front_map[1].valid);
    cpu_stop(cpu);
    test_memory_handoff(argv[2]);
    return 0;
}
