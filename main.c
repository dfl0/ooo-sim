#include <stdio.h>
#include <stdlib.h>

#include "cpu.h"

int
main(int argc, char const *argv[])
{
    if (argc != 2)
    {
        fprintf(stderr, "Usage: %s <input_file>\n", argv[0]);
        return EXIT_FAILURE;
    }

    CPU *cpu = cpu_init(argv[1]);
    if (cpu == NULL)
    {
        return EXIT_FAILURE;
    }

    cpu_run(cpu);
    cpu_stop(cpu);
    return EXIT_SUCCESS;
}
