#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    CPUState *state = &cpu->current;
    int memory[DATA_MEMORY_SIZE];
    memcpy(memory, state->memory, sizeof(memory));
    *state = (CPUState){ .pc = CODE_BASE, .next_instruction_id = 1 };
    memcpy(state->memory, memory, sizeof(memory));
    freelist_init(&state->uprf_free, UPRF_SIZE);
    freelist_init(&state->ucprf_free, UCPRF_SIZE);
    state->redirect.checkpoint = NONE;
    state->redirect.push_ras = NONE;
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
display_latch(const char *name, const Uop *latch)
{
    if (latch->valid)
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
    printf("cycle=%d next PC=%d fetch stopped=%d halted=%d\n",
           cpu->current.clock, cpu->current.pc,
           cpu->current.fetch_stopped, cpu->current.halted);
    display_latch("Decode input", &cpu->current.decode);
    display_latch("Pending dispatch", &cpu->current.dispatch);
    printf("ROB: %d/%d; Int RS: %d/%d; free value registers: %d/%d\n",
           cpu->current.rob.count, ROB_SIZE, rs_count(&cpu->current, FU_INT),
           INT_RS_SIZE, cpu->current.uprf_free.count, UPRF_SIZE);
    for (int i = 0; i < REG_FILE_SIZE; ++i)
    {
        if (cpu->current.front_map[i].valid)
        {
            printf("Front mapping: R%d -> P%d\n", i,
                   cpu->current.front_map[i].physical);
        }
    }
    for (int i = 0; i < REG_FILE_SIZE; ++i)
    {
        if (cpu->current.back_map[i].valid)
        {
            int physical = cpu->current.back_map[i].physical;
            printf("Committed: R%d -> P%d = %d\n", i, physical,
                   cpu->current.uprf[physical].value);
        }
    }
    RegisterMapping cc = cpu->current.back_map[RAT_CC];
    if (cc.valid)
    {
        uint8_t flags = cpu->current.ucprf[cc.physical].flags;
        printf("Committed: CC -> C%d (Z=%d N=%d P=%d)\n", cc.physical,
               !!(flags & FLAG_Z), !!(flags & FLAG_N), !!(flags & FLAG_P));
    }
    printf("LSQ: %d/%d (address generation only)\n", cpu->current.lsq.count, LSQ_SIZE);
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
