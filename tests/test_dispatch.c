#include <assert.h>
#include <string.h>

#include "cpu_state.h"

static void
prepare_dispatch(CPU *cpu, int opcode)
{
    cpu_reset(cpu);
    cpu->current.fetch_stopped = true;
    cpu->current.dispatch = (FrontendLatch){
        .occupied = true, .id = 1, .pc = 4000,
        .instruction = cpu->code_memory[opcode == OPCODE_HALT ? 2 : 0]
    };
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

int
main(int argc, char **argv)
{
    assert(argc == 2);
    CPU *cpu = cpu_init(argv[1]);
    assert(cpu != NULL);
    for (int i = 0; i < UPRF_SIZE; ++i)
    {
        assert(cpu->current.value_free.entries[i] == i);
        assert(!cpu->current.uprf[i].value_valid);
    }
    for (int i = 0; i < REG_FILE_SIZE; ++i)
    {
        assert(!cpu->current.front_map[i].valid && !cpu->current.back_map[i].valid);
    }
    assert(cpu->current.value_free.count == UPRF_SIZE);
    assert(cpu_step(cpu) == 0 && cpu_step(cpu) == 0);
    assert(cpu->current.rob_count == 0);
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.rob_count == 1 && !cpu->current.rob[0].complete);
    assert(cpu->current.front_map[1].physical == 0 && cpu->current.front_map[1].valid);
    assert(!cpu->current.back_map[1].valid);
    assert(cpu->current.int_rs[0].occupied && cpu->current.int_rs[0].ready);
    assert(cpu->current.int_rs[0].literal == 3 && cpu->current.int_rs[0].rob_index == 0);
    assert(!cpu->current.uprf[0].value_valid);
    assert(cpu->last_events.renamed && cpu->last_events.physical_destination == 0);
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.front_map[1].physical == 1);
    assert(cpu->current.value_free.count == UPRF_SIZE - 2);
    assert(cpu->current.rob[0].physical_destination == 0);
    assert(cpu->current.rob[1].physical_destination == 1);
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.rob_count == 3 && cpu->current.rob[2].complete);
    assert(!cpu->current.rob[2].has_destination && !cpu->current.halted);
    assert(cpu->current.value_free.count == UPRF_SIZE - 2);

    prepare_dispatch(cpu, OPCODE_MOVC);
    cpu->current.rob_count = ROB_SIZE;
    expect_resource_stall(cpu, "ROB full");
    prepare_dispatch(cpu, OPCODE_MOVC);
    for (int i = 0; i < INT_RS_SIZE; ++i) cpu->current.int_rs[i].occupied = true;
    expect_resource_stall(cpu, "Int RS full");
    prepare_dispatch(cpu, OPCODE_MOVC);
    cpu->current.value_free.count = 0;
    expect_resource_stall(cpu, "no free value register");

    prepare_dispatch(cpu, OPCODE_HALT);
    cpu->current.value_free.count = 0;
    for (int i = 0; i < INT_RS_SIZE; ++i) cpu->current.int_rs[i].occupied = true;
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.rob_count == 1 && cpu->current.rob[0].complete);
    assert(cpu->current.value_free.count == 0 && !cpu->current.halted);
    prepare_dispatch(cpu, OPCODE_HALT);
    cpu->current.rob_count = ROB_SIZE;
    expect_resource_stall(cpu, "ROB full");

    prepare_dispatch(cpu, OPCODE_MOVC);
    cpu->current.rob_head = cpu->current.rob_tail = ROB_SIZE - 1;
    cpu->current.value_free.head = UPRF_SIZE - 1;
    cpu->current.value_free.count = 1;
    cpu->current.front_map[1] = (RegisterMapping){ .valid = true, .physical = 3 };
    cpu->current.back_map[1] = cpu->current.front_map[1];
    cpu->current.uprf[3] = (PhysicalRegister){ .value = 7, .value_valid = true };
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.rob_tail == 0 && cpu->current.rob_count == 1);
    assert(cpu->current.value_free.head == 0 && cpu->current.value_free.count == 0);
    assert(cpu->current.front_map[1].physical == 127);
    assert(cpu->current.back_map[1].physical == 3 && cpu->current.uprf[3].value == 7);
    assert(cpu->current.int_rs[0].rob_index == ROB_SIZE - 1);

    prepare_dispatch(cpu, OPCODE_MOVC);
    cpu->current.dispatch.instruction.opcode = OPCODE_ADD;
    strcpy(cpu->current.dispatch.instruction.opcode_str, "ADD");
    CPUState before = cpu->current;
    assert(cpu_step(cpu) == -1);
    assert(memcmp(&before, &cpu->current, sizeof(before)) == 0);
    cpu_reset(cpu);
    assert(cpu->current.rob_count == 0 && !cpu->current.int_rs[0].occupied);
    assert(cpu->current.value_free.count == UPRF_SIZE);
    assert(!cpu->current.front_map[1].valid);
    cpu_stop(cpu);
    return 0;
}
