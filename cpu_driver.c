#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu.h"

// signatures are placeholders until current/next state and buses are defined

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

static void
cpu_dispatch(CPU *cpu)
{
    (void)cpu;
}

static void
cpu_decode(CPU *cpu)
{
    (void)cpu;
}

static void
cpu_fetch(CPU *cpu)
{
    (void)cpu;
}

static void
cpu_update_operand_readiness(CPU *cpu)
{
    (void)cpu;
}

int
cpu_step(CPU *cpu)
{
    // TODO: check halt status and prepare current/next state and cycle events
    cpu_commit(cpu);
    cpu_deliver_results(cpu);
    cpu_select_and_issue(cpu);
    cpu_execute(cpu);
    cpu_dispatch(cpu);
    cpu_decode(cpu);
    cpu_fetch(cpu);
    cpu_update_operand_readiness(cpu);
    // TODO: make next state current and count this completed cycle once

    fprintf(stderr, "Simulation stepping is not implemented.\n");
    return -1;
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
