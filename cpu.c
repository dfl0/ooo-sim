#include <stdio.h>

#include "cpu.h"

CPU *
cpu_init(const char *filename)
{
    (void)filename;
    fprintf(stderr, "CPU initialization and program loading are not implemented.\n");
    return NULL;
}

void
cpu_reset(CPU *cpu)
{
    (void)cpu;
    fprintf(stderr, "CPU reset is not implemented.\n");
}

void
cpu_stop(CPU *cpu)
{
    (void)cpu;
}

void
cpu_display(const CPU *cpu)
{
    (void)cpu;
    fprintf(stderr, "State display is not implemented.\n");
}

void
cpu_set_mem(CPU *cpu, const char *filename)
{
    (void)cpu;
    (void)filename;
    fprintf(stderr, "Memory loading is not implemented.\n");
}

void
cpu_show_mem(const CPU *cpu, int address)
{
    (void)cpu;
    (void)address;
    fprintf(stderr, "Memory display is not implemented.\n");
}
