// Runs each program given on the command line and prints one line for it:
//   <file> <last cpu_step result> <retired> <R0> ... <R31> <flags> <first 10 words>
// or, if the bookkeeping goes wrong first:
//   <file> BAD cycle <n>: <problem>
// and at the end:
//   summary <cycles> cycles, <flushes> flushes
#include <stdio.h>

#include "cpu.h"
#include "cpu_state.h"

static const int max_cycles = 20000;

static const char *
check_state(const CPUState *state)
{
    int checkpoints = 0;
    for (int i = 0; i < CHECKPOINT_SIZE; ++i)
    {
        checkpoints += state->checkpoint[i].valid;
    }
    int branches = 0, values = 0, flags = 0;
    for (int i = 0; i < state->rob.count; ++i)
    {
        const ROBEntry *entry = &state->rob.entry[(state->rob.head + i) % ROB_SIZE];
        branches += entry->checkpoint != NONE;
        values += entry->dest_phys != NONE;
        flags += entry->dest_cc != NONE;
    }
    int committed = 0;
    for (int i = 0; i < REG_FILE_SIZE; ++i)
    {
        committed += state->back_map[i].valid;
    }

    if (checkpoints != branches)
    {
        return "a checkpoint leaked";
    }
    if (state->uprf_free.count != UPRF_SIZE - committed - values)
    {
        return "a value register leaked";
    }
    if (state->ucprf_free.count != UCPRF_SIZE - state->back_map[RAT_CC].valid - flags)
    {
        return "a CC register leaked";
    }
    bool listed[UPRF_SIZE] = {false};
    for (int i = 0; i < state->uprf_free.count; ++i)
    {
        int reg = state->uprf_free.entries[(state->uprf_free.head + i) % UPRF_SIZE];
        if (listed[reg])
        {
            return "a value register is free twice";
        }
        listed[reg] = true;
    }
    return NULL;
}

static void
print_result(const char *file, int result, const CPUState *state)
{
    printf("%s %d %lu", file, result, (unsigned long)state->retired);
    for (int i = 0; i < REG_FILE_SIZE; ++i)
    {
        RegisterMapping mapping = state->back_map[i];
        printf(" %d", mapping.valid ? state->uprf[mapping.physical].value : 0);
    }
    RegisterMapping cc = state->back_map[RAT_CC];
    printf(" %d", cc.valid ? state->ucprf[cc.physical].flags : 0);
    for (int i = 0; i < 10; ++i)
    {
        printf(" %d", state->memory[i]);
    }
    printf("\n");
}

int
main(int argc, char **argv)
{
    long cycles = 0, flushes = 0;
    for (int i = 1; i < argc; ++i)
    {
        CPU *cpu = cpu_init(argv[i]);
        if (!cpu)
        {
            printf("%s BAD cycle 0: did not load\n", argv[i]);
            continue;
        }
        const CPUState *state = &cpu->current;
        const char *problem = NULL;
        int result = 0;
        for (int cycle = 0; cycle < max_cycles && result == 0 && !problem; ++cycle)
        {
            result = cpu_step(cpu);
            cycles++;
            flushes += state->redirect.valid;
            problem = check_state(state);
        }
        if (problem)
        {
            printf("%s BAD cycle %d: %s\n", argv[i], state->clock, problem);
        }
        else
        {
            print_result(argv[i], result, state);
        }
        cpu_stop(cpu);
    }
    printf("summary %ld cycles, %ld flushes\n", cycles, flushes);
    return 0;
}
