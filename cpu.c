#include <stdio.h>
#include <stdlib.h>

#include "cpu_state.h"

CPU *
cpu_init(const char *filename)
{
    CPU *cpu = calloc(1, sizeof(*cpu));
    if (cpu == NULL)
    {
        fprintf(stderr, "Unable to allocate CPU.\n");
        return NULL;
    }
    cpu->code_memory = create_code_memory(filename, &cpu->code_memory_size);
    if (cpu->code_memory == NULL)
    {
        fprintf(stderr, "Unable to load a nonempty program.\n");
        free(cpu);
        return NULL;
    }
    cpu_reset(cpu);
    return cpu;
}

void
cpu_reset(CPU *cpu)
{
    cpu->current = (CPUState){ .pc = 4000, .next_instruction_id = 1 };
    cpu->next = cpu->current;
    cpu->last_events = (FrontendEvents){0};
}

void
cpu_stop(CPU *cpu)
{
    if (cpu != NULL)
    {
        free(cpu->code_memory);
        free(cpu);
    }
}

static void
display_latch(const char *name, const FrontendLatch *latch)
{
    if (latch->occupied)
    {
        printf("%s: PC=%d %s\n", name, latch->pc, latch->instruction.opcode_str);
    }
    else
    {
        printf("%s: empty\n", name);
    }
}

void
cpu_display(const CPU *cpu)
{
    printf("Front end only: cycle=%d next PC=%d fetch stopped=%d halted=%d\n",
           cpu->current.clock, cpu->current.pc,
           cpu->current.fetch_stopped, cpu->current.halted);
    display_latch("Decode input", &cpu->current.decode);
    display_latch("Pending dispatch (not renamed)", &cpu->current.dispatch);
    puts("Dispatch through commit are not implemented.");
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
