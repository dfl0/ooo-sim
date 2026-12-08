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
free_int_rs_slot(const CPUState *state)
{
    for (int i = 0; i < INT_RS_SIZE; ++i)
    {
        if (!state->int_rs[i].occupied)
        {
            return i;
        }
    }
    return -1;
}

const char *
cpu_dispatch_block_reason(const CPU *cpu)
{
    const CPUState *state = &cpu->current;
    if (!state->dispatch.occupied)
    {
        return NULL;
    }
    int opcode = state->dispatch.instruction.opcode;
    if (opcode != OPCODE_MOVC && opcode != OPCODE_HALT)
    {
        return "unsupported opcode";
    }
    if (state->rob_count == ROB_SIZE)
    {
        return "ROB full";
    }
    if (opcode == OPCODE_MOVC)
    {
        if (free_int_rs_slot(state) < 0)
        {
            return "Int RS full";
        }
        if (state->value_free.count == 0)
        {
            return "no free value register";
        }
    }
    return NULL;
}

static int
cpu_dispatch(CPU *cpu)
{
    const FrontendLatch *input = &cpu->current.dispatch;
    if (!input->occupied)
    {
        return 0;
    }
    int opcode = input->instruction.opcode;
    if (opcode != OPCODE_MOVC && opcode != OPCODE_HALT)
    {
        fprintf(stderr, "Dispatch is not implemented for %s; state is unchanged.\n",
                input->instruction.opcode_str);
        return -1;
    }
    if (cpu_dispatch_block_reason(cpu) != NULL)
    {
        return 0;
    }

    CPUState *next = &cpu->next;
    int rob_index = next->rob_tail;
    ROBEntry entry = {
        .id = input->id,
        .pc = input->pc,
        .instruction = input->instruction,
        .complete = opcode == OPCODE_HALT
    };
    if (opcode == OPCODE_MOVC)
    {
        int physical = next->value_free.entries[next->value_free.head];
        next->value_free.head = (next->value_free.head + 1) % UPRF_SIZE;
        next->value_free.count--;
        next->uprf[physical].value_valid = false;
        next->front_map[input->instruction.rd] = (RegisterMapping){
            .valid = true, .physical = physical
        };
        entry.has_destination = true;
        entry.physical_destination = physical;
        int slot = free_int_rs_slot(&cpu->current);
        next->int_rs[slot] = (IntRSEntry){
            .occupied = true,
            .id = input->id,
            .opcode = opcode,
            .literal = input->instruction.imm,
            .physical_destination = physical,
            .rob_index = rob_index,
            .ready = true
        };
    }
    next->rob[rob_index] = entry;
    next->rob_tail = (next->rob_tail + 1) % ROB_SIZE;
    next->rob_count++;
    next->dispatch.occupied = false;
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
    // record completed transitions only; failed steps retain the last cycle's events
    cpu->last_events = (FrontendEvents){0};
    if (cpu->next.rob_tail != cpu->current.rob_tail)
    {
        const ROBEntry *entry = &cpu->next.rob[cpu->current.rob_tail];
        cpu->last_events.dispatched_id = entry->id;
        cpu->last_events.renamed = entry->has_destination;
        cpu->last_events.architectural_destination = entry->instruction.rd;
        cpu->last_events.physical_destination = entry->physical_destination;
    }
    else
    {
        cpu->last_events.dispatch_stall = cpu_dispatch_block_reason(cpu);
    }
    if (cpu->current.decode.occupied && cpu->next.dispatch.occupied
        && cpu->next.dispatch.id == cpu->current.decode.id)
    {
        cpu->last_events.decoded_id = cpu->current.decode.id;
    }
    if (cpu->next.next_instruction_id != cpu->current.next_instruction_id)
    {
        cpu->last_events.fetched_id = cpu->next.decode.id;
    }
    cpu->last_events.stopped_fetch = !cpu->current.fetch_stopped
                                  && cpu->next.fetch_stopped;
    cpu->next.clock = cpu->current.clock + 1;
    cpu->current = cpu->next;
    return cpu->current.halted ? 1 : 0;
}

static int
step_with_trace(CPU *cpu, int trace_enabled)
{
    int previous_clock = cpu->current.clock;
    int result = cpu_step(cpu);
    if (trace_enabled && cpu->current.clock != previous_clock)
    {
        cpu_pipeline(cpu);
    }
    return result;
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
    int trace_enabled = 0;

    puts("Commands: Initialize, SetMem <file>, ShowMem <address>,");
    puts("Simulate <cycles>, Single_step (or Enter), Display, q/Q");
    puts("Pipeline, Trace on/off (initially off)");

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
            step_with_trace(cpu, trace_enabled);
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
        else if (count == 1 && strcmp(command, "Pipeline") == 0)
        {
            cpu_pipeline(cpu);
        }
        else if (count == 2 && strcmp(command, "Trace") == 0)
        {
            if (strcmp(argument, "on") == 0 || strcmp(argument, "off") == 0)
            {
                trace_enabled = strcmp(argument, "on") == 0;
                printf("Trace %s.\n", trace_enabled ? "on" : "off");
            }
            else
            {
                puts("Use Trace on or Trace off.");
            }
        }
        else if (count == 1 && strcmp(command, "Single_step") == 0)
        {
            step_with_trace(cpu, trace_enabled);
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
                if (step_with_trace(cpu, trace_enabled) != 0)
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
