#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"

static void
cpu_commit(CPU *cpu)
{
    (void)cpu;
}

static void
cpu_deliver_results(CPU *cpu)
{
    (void)cpu;
}

static void
cpu_select_and_issue(CPU *cpu)
{
    (void)cpu;
}

static void
cpu_execute(CPU *cpu)
{
    (void)cpu;
}

static int
cpu_dispatch(CPU *cpu)
{
    if (cpu->current.dispatch.occupied)
    {
        fprintf(stderr, "Dispatch is not implemented; state is unchanged.\n");
        return -1;
    }
    return 0;
}

static void
cpu_decode(CPU *cpu)
{
    if (!cpu->current.decode.occupied || cpu->next.dispatch.occupied)
    {
        return;
    }
    // parsing already decoded operands; renaming/resource checks are not implemented
    cpu->next.dispatch = cpu->current.decode;
    cpu->next.decode.occupied = false;
    if (cpu->current.decode.instruction.opcode == OPCODE_HALT)
    {
        cpu->next.fetch_stopped = true;
    }
}

static int
cpu_fetch(CPU *cpu)
{
    if (cpu->next.fetch_stopped || cpu->next.decode.occupied)
    {
        return 0;
    }
    int pc = cpu->current.pc;
    if (pc < 4000 || pc % 4 != 0 || pc > INT_MAX - 4)
    {
        fprintf(stderr, "Invalid instruction address: %d\n", pc);
        return -1;
    }
    int index = (pc - 4000) / 4;
    // reaching the end of the file is not equivalent to committing HALT
    if (index == cpu->code_memory_size)
    {
        return 0;
    }
    if (index > cpu->code_memory_size)
    {
        fprintf(stderr, "Instruction address outside loaded program: %d\n", pc);
        return -1;
    }
    cpu->next.decode = (FrontendLatch){
        .occupied = true,
        .id = cpu->current.next_instruction_id,
        .pc = pc,
        .instruction = cpu->code_memory[index]
    };
    cpu->next.pc = pc + 4;
    cpu->next.next_instruction_id++;
    return 0;
}

static void
cpu_update_operand_readiness(CPU *cpu)
{
    (void)cpu;
}

int
cpu_step(CPU *cpu)
{
    if (cpu->current.halted)
    {
        return 1;
    }
    if (cpu->current.clock == INT_MAX)
    {
        fprintf(stderr, "Cycle counter limit reached.\n");
        return -1;
    }
    cpu->next = cpu->current;
    cpu_commit(cpu);
    if (!cpu->next.halted)
    {
        cpu_deliver_results(cpu);
        cpu_select_and_issue(cpu);
        cpu_execute(cpu);
        if (cpu_dispatch(cpu) != 0)
        {
            cpu->next = cpu->current;
            return -1;
        }
        cpu_decode(cpu);
        if (cpu_fetch(cpu) != 0)
        {
            cpu->next = cpu->current;
            return -1;
        }
        cpu_update_operand_readiness(cpu);
    }
    cpu->next.clock = cpu->current.clock + 1;
    cpu->current = cpu->next;
    return cpu->current.halted ? 1 : 0;
}

static int
parse_nonnegative_int(const char *text, int *value)
{
    char *end;
    errno = 0;
    long number = strtol(text, &end, 10);
    if (errno == ERANGE || end == text || *end != '\0'
        || number < 0 || number > INT_MAX)
    {
        return 0;
    }
    *value = (int)number;
    return 1;
}

void
cpu_run(CPU *cpu)
{
    char line[256];

    puts("Commands: Initialize, SetMem <file>, ShowMem <address>,");
    puts("Simulate <cycles>, Single_step (or Enter), Display, q/Q");

    for (;;)
    {
        char command[32], argument[128], extra[2];
        printf("> ");
        fflush(stdout);
        if (fgets(line, sizeof(line), stdin) == NULL)
        {
            return;
        }
        if (strchr(line, '\n') == NULL && !feof(stdin))
        {
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF)
            {
                // discard the rest of an oversized command
            }
            puts("Command is too long.");
            continue;
        }

        int count = sscanf(line, "%31s %127s %1s", command, argument, extra);
        if (count <= 0)
        {
            cpu_step(cpu);
        }
        else if (count == 1 && (strcmp(command, "q") == 0 || strcmp(command, "Q") == 0))
        {
            return;
        }
        else if (count == 1 && strcmp(command, "Initialize") == 0)
        {
            cpu_reset(cpu);
        }
        else if (count == 1 && strcmp(command, "Display") == 0)
        {
            cpu_display(cpu);
        }
        else if (count == 1 && strcmp(command, "Single_step") == 0)
        {
            cpu_step(cpu);
        }
        else if (count == 2 && strcmp(command, "SetMem") == 0)
        {
            cpu_set_mem(cpu, argument);
        }
        else if (count == 2 && strcmp(command, "ShowMem") == 0)
        {
            int address;
            if (!parse_nonnegative_int(argument, &address))
            {
                puts("Invalid memory address.");
                continue;
            }
            cpu_show_mem(cpu, address);
        }
        else if (count == 2 && strcmp(command, "Simulate") == 0)
        {
            int cycles;
            if (!parse_nonnegative_int(argument, &cycles))
            {
                puts("Invalid cycle count.");
                continue;
            }
            for (int i = 0; i < cycles; ++i)
            {
                if (cpu_step(cpu) != 0)
                {
                    break;
                }
            }
        }
        else
        {
            puts("Unknown command or invalid arguments.");
        }
    }
}
