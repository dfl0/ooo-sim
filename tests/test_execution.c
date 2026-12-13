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
test_addl_dependency(const char *program, bool stall_dispatch)
{
    CPU *cpu = cpu_init(program);
    assert(cpu != NULL);
    for (int cycle = 1; cycle <= 3; ++cycle)
    {
        assert(cpu_step(cpu) == 0);
    }
    assert(cpu->current.dispatch.src[0].phys == cpu->current.front_map[1].physical);
    assert(cpu->current.front_map[1].valid && !cpu->current.back_map[1].valid);

    if (stall_dispatch)
    {
        // miss the early tag by holding dispatch until the data arrives
        cpu->current.ucprf_free.count = 0;
        for (int cycle = 4; cycle <= 5; ++cycle)
        {
            assert(cpu_step(cpu) == 0);
            assert(strcmp(cpu->last_events.dispatch_stall, "no free CC register") == 0);
            assert(!cpu->current.front_map[2].valid && !cpu->current.front_map[RAT_CC].valid);
            assert(cpu->current.uprf_free.count == UPRF_SIZE - 1);
        }
        cpu->current.ucprf_free.count = UCPRF_SIZE;
    }
    assert(cpu_step(cpu) == 0);
    assert(cpu->last_events.dispatched_id == 2 && cpu->last_events.issued_id[FU_INT] != 2);
    RegisterMapping cc = cpu->current.front_map[RAT_CC];
    assert(cc.valid && !cpu->current.ucprf[cc.physical].valid);
    assert(!cpu->current.back_map[RAT_CC].valid);
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.clock == (stall_dispatch ? 7 : 5));
    assert(cpu->last_events.issued_id[FU_INT] == 2);
    if (!stall_dispatch)
    {
        // the early tag lets ADDL issue while MOVC executes
        assert(cpu->current.bus[BUS_INT].id == 1);
        assert(!cpu->current.uprf[cpu->current.front_map[1].physical].value_valid);
    }
    assert(cpu_step(cpu) == 0 && cpu->current.bus[BUS_INT].id == 2);
    assert(cpu->current.bus[BUS_INT].value == 7);
    assert(!cpu->current.ucprf[cc.physical].valid);
    assert(cpu_step(cpu) == 0 && cpu->last_events.writeback[BUS_INT].id == 2);
    assert(cpu->current.ucprf[cc.physical].valid);
    assert(!cpu->current.back_map[2].valid && !cpu->current.back_map[RAT_CC].valid);
    assert(cpu_step(cpu) == 0 && cpu->last_events.committed_id == 2);
    assert(cpu->current.back_map[RAT_CC].physical == cc.physical);
    assert(cpu->current.ucprf[cc.physical].flags == FLAG_P);
    RegisterMapping result = cpu->current.back_map[2];
    assert(result.valid && cpu->current.uprf[result.physical].value == 7);
    assert(cpu_step(cpu) == 1 && cpu->last_events.committed_id == 3);
    assert(cpu->current.clock == (stall_dispatch ? 11 : 9));
    cpu_stop(cpu);
}

static void
test_int_dependencies(const char *program)
{
    CPU *cpu = cpu_init(program);
    assert(cpu != NULL);
    uint8_t compare_flags = 0;
    for (int i = 0; i < 40 && !cpu->current.halted; ++i)
    {
        assert(cpu_step(cpu) >= 0);
        if (cpu->last_events.committed_id == 9)
        {
            int cc = cpu->current.back_map[RAT_CC].physical;
            compare_flags = cpu->current.ucprf[cc].flags;
        }
    }
    assert(cpu->current.halted && cpu->current.retired == 11);
    const int values[] = {6, 3, 9, 6, 2, 3, 5, -1};
    for (int i = 0; i < 8; ++i)
    {
        RegisterMapping mapping = cpu->current.back_map[i + 1];
        assert(mapping.valid && cpu->current.uprf[mapping.physical].value_valid);
        assert(cpu->current.uprf[mapping.physical].value == values[i]);
    }
    assert(cpu->current.uprf_free.count == UPRF_SIZE - 8);
    assert(cpu->current.ucprf_free.count == UCPRF_SIZE - 1);
    int cc = cpu->current.back_map[RAT_CC].physical;
    assert(compare_flags == FLAG_N && cpu->current.ucprf[cc].flags == FLAG_Z);
    cpu_stop(cpu);
}

static void
test_mul_dependencies(const char *program)
{
    CPU *cpu = cpu_init(program);
    assert(cpu != NULL);
    const CPUState *state = &cpu->current;
    for (int cycle = 1; cycle <= 7; ++cycle)
    {
        assert(cpu_step(cpu) == 0);
    }
    assert(state->fu_mul[0].valid && state->fu_mul[0].id == 4);
    assert(state->fu_mul[1].valid && state->fu_mul[1].id == 3);
    assert(!state->bus[BUS_MUL].valid);

    assert(cpu_step(cpu) == 0);
    const Bus *bus = &state->bus[BUS_MUL];
    assert(bus->valid && bus->id == 3 && bus->value == -12 && bus->flags == FLAG_N);
    int product = bus->dest_phys;
    assert(!state->uprf[product].value_valid);
    assert(cpu_step(cpu) == 0);
    assert(state->uprf[product].value_valid && state->uprf[product].value == -12);
    assert(bus->valid && bus->id == 4 && bus->value == 16);
    // the early tag from M1 lets the ADD issue while the MUL is in M2
    assert(state->fu_int.valid && state->fu_int.id == 5);
    assert(cpu_step(cpu) == 0);
    assert(state->bus[BUS_INT].id == 5 && state->bus[BUS_INT].value == 4);

    for (int cycle = 11; cycle <= 13; ++cycle)
    {
        assert(cpu_step(cpu) == (cycle == 13 ? 1 : 0));
    }
    assert(state->halted && state->retired == 6);
    RegisterMapping sum = state->back_map[5];
    assert(sum.valid && state->uprf[sum.physical].value == 4);
    cpu_stop(cpu);
}

int
main(int argc, char **argv)
{
    assert(argc == 5);
    CPU *cpu = cpu_init(argv[1]);
    assert(cpu != NULL);
    // MOVC R1,#3; MOVC R1,#5; HALT
    for (int cycle = 1; cycle <= 9; ++cycle)
    {
        assert(cpu_step(cpu) == (cycle == 9 ? 1 : 0));
        assert(cpu->current.clock == cycle);
        assert(cpu->last_events.issued_id[FU_INT] == (cycle == 4 ? 1 : cycle == 5 ? 2 : 0));
        assert(cpu->current.bus[BUS_INT].id == (cycle == 5 ? 1 : cycle == 6 ? 2 : 0));
        assert(cpu->last_events.writeback[BUS_INT].id == (cycle == 6 ? 1 : cycle == 7 ? 2 : 0));
        assert(cpu->last_events.committed_id == (cycle >= 7 ? cycle - 6u : 0));
        if (cycle == 5)
        {
            assert(!cpu->current.uprf[0].value_valid);
            assert(!cpu->current.rob.entry[0].complete);
            assert(cpu->current.bus[BUS_INT].valid && cpu->current.bus[BUS_INT].value == 3);
        }
        if (cycle == 6)
        {
            assert(cpu->current.rob.entry[0].complete);
            assert(cpu->current.uprf[0].value_valid && cpu->current.uprf[0].value == 3);
            assert(!cpu->current.back_map[1].valid);
        }
        if (cycle == 7)
        {
            assert(cpu->current.back_map[1].physical == 0);
            assert(cpu->current.front_map[1].physical == 1);
            assert(cpu->current.uprf_free.count == 126);
        }
    }
    assert(cpu->current.halted && cpu->current.retired == 3);
    assert(cpu->current.rob.count == 0);
    assert(cpu->current.back_map[1].physical == 1);
    assert(cpu->current.uprf[1].value_valid && cpu->current.uprf[1].value == 5);
    assert(!cpu->current.uprf[0].value_valid);
    assert(cpu->current.uprf_free.count == 127);
    assert(cpu->current.uprf_free.entries[0] == 0 && cpu->current.uprf_free.tail == 1);
    CPUState stopped = cpu->current;
    assert(cpu_step(cpu) == 1);
    assert(memcmp(&stopped, &cpu->current, sizeof(stopped)) == 0);

    // a full RS cannot reuse the slot being issued in the same cycle
    cpu_reset(cpu);
    cpu->current.fetch_stopped = true;
    cpu->current.dispatch = latch(5, CODE_BASE, cpu->code_memory[0]);
    for (int i = 0; i < INT_RS_SIZE; ++i)
    {
        cpu->current.rs[FU_INT][i] = latch(4 - i, CODE_BASE, cpu->code_memory[0]);
        cpu->current.rs[FU_INT][i].rob_index = i;
    }
    assert(cpu_step(cpu) == 0);
    assert(cpu->last_events.issued_id[FU_INT] == 1);
    assert(cpu->current.dispatch.valid && !cpu->current.rs[FU_INT][3].valid);
    assert(strcmp(cpu->last_events.dispatch_stall, "Int RS full") == 0);
    assert(cpu_step(cpu) == 0);
    assert(cpu->last_events.issued_id[FU_INT] == 2 && cpu->last_events.dispatched_id == 5);
    assert(cpu->current.rs[FU_INT][3].id == 5);

    // a physical register released at commit is allocatable only next cycle
    cpu_reset(cpu);
    cpu->current.fetch_stopped = true;
    cpu->current.uprf_free.count = 0;
    cpu->current.rob.count = 1;
    cpu->current.rob.tail = 1;
    cpu->current.rob.entry[0] = (ROBEntry){
        .valid = true, .id = 1, .instruction = cpu->code_memory[0],
        .complete = true, .arch_dest = 1, .dest_phys = 1, .dest_cc = NONE,
        .lsq_index = NONE, .checkpoint = NONE
    };
    cpu->current.back_map[1] = (RegisterMapping){ .valid = true, .physical = 0 };
    cpu->current.uprf[1] = (PhysicalRegister){ .value = 3, .value_valid = true };
    cpu->current.dispatch = latch(2, CODE_BASE, cpu->code_memory[1]);
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.uprf_free.count == 1 && cpu->current.dispatch.valid);
    assert(strcmp(cpu->last_events.dispatch_stall, "no free value register") == 0);
    assert(cpu_step(cpu) == 0);
    assert(cpu->last_events.dispatched_id == 2 && cpu->last_events.physical_destination == 0);
    // committing a flag-setting instruction frees the previous CC register
    cpu_reset(cpu);
    cpu->current.fetch_stopped = true;
    int old_cc = freelist_alloc(&cpu->current.ucprf_free);
    int new_cc = freelist_alloc(&cpu->current.ucprf_free);
    cpu->current.back_map[RAT_CC] = (RegisterMapping){ .valid = true, .physical = old_cc };
    cpu->current.ucprf[old_cc] = (CCRegister){ .flags = FLAG_Z, .valid = true };
    cpu->current.ucprf[new_cc] = (CCRegister){ .flags = FLAG_P, .valid = true };
    cpu->current.rob.count = 1;
    cpu->current.rob.tail = 1;
    cpu->current.rob.entry[0] = (ROBEntry){
        .valid = true, .id = 1, .instruction = cpu->code_memory[0], .complete = true,
        .arch_dest = NONE, .dest_phys = NONE, .dest_cc = new_cc,
        .lsq_index = NONE, .checkpoint = NONE
    };
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.back_map[RAT_CC].valid);
    assert(cpu->current.back_map[RAT_CC].physical == new_cc);
    assert(!cpu->current.ucprf[old_cc].valid && cpu->current.ucprf[new_cc].valid);
    assert(cpu->current.ucprf_free.count == UCPRF_SIZE - 1);
    assert(cpu->current.ucprf_free.entries[0] == old_cc);

    cpu->current.memory[5] = 42;
    cpu_reset(cpu);
    assert(!cpu->current.fu_int.valid && !cpu->current.bus[BUS_INT].valid);
    assert(cpu->current.retired == 0 && !cpu->current.halted);
    assert(cpu->current.memory[5] == 42); // Initialize keeps data memory
    cpu_stop(cpu);
    test_addl_dependency(argv[2], false);
    test_addl_dependency(argv[2], true);
    test_int_dependencies(argv[3]);
    test_mul_dependencies(argv[4]);
    return 0;
}
