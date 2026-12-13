#include <assert.h>
#include <stddef.h>

#include "cpu_state.h"

static int
run(CPU *cpu)
{
    int result = 0;
    for (int i = 0; i < 300 && result == 0; ++i)
    {
        result = cpu_step(cpu);
    }
    return result;
}

static bool
resolve(CPU *cpu, int opcode, int flags, int base)
{
    CPUState *state = &cpu->current;
    cpu_reset(cpu);
    state->fetch_stopped = true;
    Uop uop = uop_empty();
    uop.valid = true;
    uop.id = 1;
    uop.pc = CODE_BASE;
    uop.pred_next_pc = CODE_BASE + 4;
    uop.instruction = (Instruction){ .opcode = opcode, .imm = 8 };
    uop.src[0].value = base;
    uop.cc_src.value = flags;
    uop.rob_index = 0;
    uop.checkpoint = state_checkpoint_save(state, uop.id);
    state->rob.entry[0] = (ROBEntry){ .valid = true, .id = uop.id };
    state->rob.tail = state->rob.count = 1;
    state->fu_br = uop;
    assert(cpu_step(cpu) == 0);
    return state->redirect.valid;
}

static void
test_conditions(CPU *cpu)
{
    const struct { int opcode, taken; } branches[] = {
        {OPCODE_BZ, FLAG_Z}, {OPCODE_BNZ, FLAG_N | FLAG_P},
        {OPCODE_BN, FLAG_N}, {OPCODE_BNN, FLAG_Z | FLAG_P},
        {OPCODE_BP, FLAG_P}, {OPCODE_BNP, FLAG_Z | FLAG_N},
        {OPCODE_BLE, FLAG_Z | FLAG_P}
    };
    const int flags[] = {FLAG_Z, FLAG_N, FLAG_P};
    for (int i = 0; i < 7; ++i)
    {
        for (int j = 0; j < 3; ++j)
        {
            bool taken = resolve(cpu, branches[i].opcode, flags[j], 0);
            assert(taken == !!(branches[i].taken & flags[j]));
            assert(!taken || cpu->current.pc == CODE_BASE + 8);
        }
    }
    // jumps and calls flush even when the target is the next instruction
    assert(resolve(cpu, OPCODE_JUMP, 0, CODE_BASE + 4) && cpu->current.pc == CODE_BASE + 12);
    assert(resolve(cpu, OPCODE_JUMP, 0, CODE_BASE - 4) && cpu->current.pc == CODE_BASE + 4);
    assert(resolve(cpu, OPCODE_JALR, 0, CODE_BASE - 4) && cpu->current.pc == CODE_BASE + 4);
}

int
main(int argc, char **argv)
{
    assert(argc == 2);
    CPU *cpu = cpu_init(argv[1]);
    assert(cpu != NULL);
    const CPUState *state = &cpu->current;

    // a loop, a call and a return; the wrong paths read the unmapped R5,
    // load from a bad address and reach a DIV, and none may stop the program
    assert(run(cpu) == 1);
    assert(state->retired == 19);
    const int values[] = {0, 6, 4044, 4028, 7, 13};
    for (int i = 0; i < 6; ++i)
    {
        RegisterMapping mapping = state->back_map[i + 1];
        assert(mapping.valid && state->uprf[mapping.physical].value == values[i]);
    }
    assert(!state->back_map[9].valid);
    assert(state->uprf_free.count == UPRF_SIZE - 6);
    assert(state->ucprf_free.count == UCPRF_SIZE - 1);
    assert(state->rob.count == 0 && state->lsq.count == 0);
    for (int i = 0; i < CHECKPOINT_SIZE; ++i)
    {
        assert(!state->checkpoint[i].valid);
    }

    // a register that was never written reads 0: R6 = 0 + 6, so BLE falls
    // through and the load from address 7 stops the program at commit
    Instruction add = cpu->code_memory[7];
    cpu->code_memory[7].rs1 = 20;
    cpu_reset(cpu);
    assert(run(cpu) == -1 && state->uprf[state->back_map[6].physical].value == 6);
    cpu->code_memory[7] = add;

    cpu->code_memory[6].imm = 2;
    cpu_reset(cpu);
    assert(run(cpu) == -1 && state->retired == 12);
    assert(state->rob.entry[state->rob.head].exception == EXC_BRANCH_TARGET);
    test_conditions(cpu);
    cpu_stop(cpu);
    return 0;
}
