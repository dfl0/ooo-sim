#include <assert.h>
#include <string.h>

#include "cpu_state.h"

int
main(int argc, char **argv)
{
    assert(argc == 2);
    CPU *cpu = cpu_init(argv[1]);
    assert(cpu != NULL);
    // MOVC R1,#3; MOVC R1,#5; HALT
    for (int cycle = 1; cycle <= 9; ++cycle)
    {
        assert(cpu_step(cpu) == (cycle == 9 ? 1 : 0));
        assert(cpu->current.clock == cycle);
        assert(cpu->last_events.issued_id == (cycle == 4 ? 1 : cycle == 5 ? 2 : 0));
        assert(cpu->last_events.executed_id == (cycle == 5 ? 1 : cycle == 6 ? 2 : 0));
        assert(cpu->last_events.written_id == (cycle == 6 ? 1 : cycle == 7 ? 2 : 0));
        assert(cpu->last_events.committed_id == (cycle >= 7 ? cycle - 6u : 0));
        if (cycle == 5)
        {
            assert(!cpu->current.uprf[0].value_valid);
            assert(!cpu->current.rob[0].complete);
            assert(cpu->current.int_result.valid && cpu->current.int_result.value == 3);
        }
        if (cycle == 6)
        {
            assert(cpu->current.rob[0].complete);
            assert(cpu->current.uprf[0].value_valid && cpu->current.uprf[0].value == 3);
            assert(!cpu->current.back_map[1].valid);
        }
        if (cycle == 7)
        {
            assert(cpu->current.back_map[1].physical == 0);
            assert(cpu->current.front_map[1].physical == 1);
            assert(cpu->current.value_free.count == 126);
        }
    }
    assert(cpu->current.halted && cpu->current.retired == 3);
    assert(cpu->current.rob_count == 0);
    assert(cpu->current.back_map[1].physical == 1);
    assert(cpu->current.uprf[1].value_valid && cpu->current.uprf[1].value == 5);
    assert(!cpu->current.uprf[0].value_valid);
    assert(cpu->current.value_free.count == 127);
    assert(cpu->current.value_free.entries[0] == 0 && cpu->current.value_free.tail == 1);
    CPUState stopped = cpu->current;
    assert(cpu_step(cpu) == 1);
    assert(memcmp(&stopped, &cpu->current, sizeof(stopped)) == 0);

    // a full RS cannot reuse the slot being issued in the same cycle
    cpu_reset(cpu);
    cpu->current.fetch_stopped = true;
    cpu->current.dispatch = (FrontendLatch){
        .occupied = true, .id = 5, .instruction = cpu->code_memory[0]
    };
    for (int i = 0; i < INT_RS_SIZE; ++i)
    {
        cpu->current.int_rs[i] = (IntRSEntry){
            .occupied = true, .ready = true, .id = 4 - i,
            .opcode = OPCODE_MOVC, .rob_index = i
        };
    }
    assert(cpu_step(cpu) == 0);
    assert(cpu->last_events.issued_id == 1);
    assert(cpu->current.dispatch.occupied && !cpu->current.int_rs[3].occupied);
    assert(strcmp(cpu->last_events.dispatch_stall, "Int RS full") == 0);
    assert(cpu_step(cpu) == 0);
    assert(cpu->last_events.issued_id == 2 && cpu->last_events.dispatched_id == 5);
    assert(cpu->current.int_rs[3].id == 5);

    // a physical register released at commit is allocatable only next cycle
    cpu_reset(cpu);
    cpu->current.fetch_stopped = true;
    cpu->current.value_free.count = 0;
    cpu->current.rob_count = 1;
    cpu->current.rob_tail = 1;
    cpu->current.rob[0] = (ROBEntry){
        .id = 1, .instruction = cpu->code_memory[0],
        .complete = true, .has_destination = true, .physical_destination = 1
    };
    cpu->current.back_map[1] = (RegisterMapping){ .valid = true, .physical = 0 };
    cpu->current.uprf[1] = (PhysicalRegister){ .value = 3, .value_valid = true };
    cpu->current.dispatch = (FrontendLatch){
        .occupied = true, .id = 2, .instruction = cpu->code_memory[1]
    };
    assert(cpu_step(cpu) == 0);
    assert(cpu->current.value_free.count == 1 && cpu->current.dispatch.occupied);
    assert(strcmp(cpu->last_events.dispatch_stall, "no free value register") == 0);
    assert(cpu_step(cpu) == 0);
    assert(cpu->last_events.dispatched_id == 2 && cpu->last_events.physical_destination == 0);
    cpu_reset(cpu);
    assert(!cpu->current.int_fu.occupied && !cpu->current.int_result.valid);
    assert(cpu->current.retired == 0 && !cpu->current.halted);
    cpu_stop(cpu);
    return 0;
}
