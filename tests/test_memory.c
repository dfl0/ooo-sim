#include <assert.h>
#include <limits.h>
#include <stddef.h>

#include "cpu_state.h"

static void
expect_values(const CPU *cpu)
{
    const int values[] = {5, -3, INT_MAX, INT_MIN, 7, 0};
    for (int i = 0; i < 6; ++i)
    {
        assert(cpu->current.memory[i] == values[i]);
    }
    assert(cpu->current.memory[DATA_MEMORY_SIZE - 1] == 0);
}

int
main(int argc, char **argv)
{
    assert(argc == 4);
    CPU *cpu = cpu_init(argv[1]);
    assert(cpu != NULL);
    cpu->current.memory[DATA_MEMORY_SIZE - 1] = 9;
    cpu_set_mem(cpu, argv[2]);
    expect_values(cpu);

    // a bad or missing file leaves memory unchanged
    cpu_set_mem(cpu, argv[3]);
    cpu_set_mem(cpu, "tests/data/missing.csv");
    expect_values(cpu);

    // memory survives Initialize and running a program
    cpu_reset(cpu);
    while (cpu_step(cpu) == 0)
    {
    }
    assert(cpu->current.halted);
    expect_values(cpu);
    cpu_stop(cpu);
    return 0;
}
