#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "cpu_state.h"

enum { VIEW_WIDTH = 96, FRONT_WIDTH = 16, PATH_WIDTH = 40 };

static void
print_instruction(const FrontendLatch *latch)
{
    if (!latch->occupied)
    {
        return;
    }
    const Instruction *ins = &latch->instruction;
    printf("     #%-6" PRIu64 " %-5d %s", latch->id, latch->pc, ins->opcode_str);
    switch (ins->opcode)
    {
        case OPCODE_MOVC:
            printf(" R%d,#%d", ins->rd, ins->imm);
            break;
        case OPCODE_LOAD:
        case OPCODE_ADDL:
        case OPCODE_SUBL:
        case OPCODE_JALR:
            printf(" R%d,R%d,#%d", ins->rd, ins->rs1, ins->imm);
            break;
        case OPCODE_STORE:
            printf(" R%d,R%d,#%d", ins->rs1, ins->rs2, ins->imm);
            break;
        case OPCODE_CMP:
            printf(" R%d,R%d", ins->rs1, ins->rs2);
            break;
        case OPCODE_CML:
        case OPCODE_JUMP:
            printf(" R%d,#%d", ins->rs1, ins->imm);
            break;
        case OPCODE_RET:
            printf(" R%d", ins->rs1);
            break;
        case OPCODE_BZ:
        case OPCODE_BNZ:
        case OPCODE_BLE:
        case OPCODE_BN:
        case OPCODE_BP:
            printf(" #%d", ins->imm);
            break;
        case OPCODE_NOP:
        case OPCODE_HALT:
            break;
        default:
            printf(" R%d,R%d,R%d", ins->rd, ins->rs1, ins->rs2);
            break;
    }
    putchar('\n');
}

static void
latch_label(char *buffer, size_t size, const FrontendLatch *latch)
{
    if (latch->occupied)
    {
        snprintf(buffer, size, "#%" PRIu64, latch->id);
        if (strlen(buffer) > FRONT_WIDTH)
        {
            buffer[FRONT_WIDTH - 1] = '~';
            buffer[FRONT_WIDTH] = '\0';
        }
    }
    else
    {
        snprintf(buffer, size, "-");
    }
}

static void
print_path(const char *name, const char *rs, const char *stages, const char *bus)
{
    // pad the execution path with wires so every bus starts in the same column
    char path[PATH_WIDTH + 1];
    memset(path, '-', PATH_WIDTH);
    size_t length = strlen(stages);
    if (length > PATH_WIDTH)
    {
        length = PATH_WIDTH;
    }
    memcpy(path, stages, length);
    path[PATH_WIDTH] = '\0';
    printf("%-4s RS[%-12.12s] > %s> BUS[%-13.13s]\n", name, rs, path, bus);
}

void
cpu_pipeline(const CPU *cpu)
{
    const CPUState *state = &cpu->current;
    const FrontendEvents *events = &cpu->last_events;
    char fetch[32], decode[32], dispatch[32];

    putchar('\n');
    int width = printf("=== AFTER CYCLE %d ", state->clock);
    for (; width < VIEW_WIDTH; ++width)
    {
        putchar('=');
    }
    putchar('\n');

    printf("events: ");
    int printed = 0;
    if (events->decoded_id)
    {
        printf("%s#%" PRIu64 " decodes", printed ? ", " : "",
               events->decoded_id);
        printed = 1;
    }
    if (events->fetched_id)
    {
        printf("%s#%" PRIu64 " fetches", events->decoded_id || printed ? ", " : "",
               events->fetched_id);
        printed = 1;
    }
    if (events->stopped_fetch)
    {
        printf(", HALT stops fetch");
    }
    if (!printed)
    {
        printf("none");
    }
    putchar('\n');
    if (events->dispatch_stall)
    {
        printf("last-cycle stall: %s\n", events->dispatch_stall);
    }
    const char *block_reason = cpu_dispatch_block_reason(cpu);
    if (block_reason)
    {
        printf("dispatch blocked: %s\n", block_reason);
    }
    printf("commit: n/a | halted: %s\n\n", state->halted ? "yes" : "no");

    if (state->halted || state->fetch_stopped)
    {
        snprintf(fetch, sizeof(fetch), "stopped");
    }
    else if (block_reason && state->decode.occupied)
    {
        snprintf(fetch, sizeof(fetch), "stalled");
    }
    else
    {
        snprintf(fetch, sizeof(fetch), "PC=%d", state->pc);
    }
    latch_label(decode, sizeof(decode), &state->decode);
    latch_label(dispatch, sizeof(dispatch), &state->dispatch);
    printf("     FETCH[%-*.*s] > D/R1[%-*.*s] > R2/D[%-*.*s]\n\n",
           FRONT_WIDTH, FRONT_WIDTH, fetch, FRONT_WIDTH, FRONT_WIDTH, decode,
           FRONT_WIDTH, FRONT_WIDTH, dispatch);

    print_path("INT", "n/a", "FU [n/a  ] ", "n/a");
    print_path("MUL", "n/a", "M1 [n/a  ] > M2 [n/a  ] ", "n/a");
    print_path("MEM", "n/a", "AGU[n/a  ] > LSQ[n/a  ] > MEM[n/a  ] ", "n/a");
    print_path("BR",  "n/a", "FU [n/a  ] ", "n/a");
    puts("\nROB: n/a");
    puts("\nFront-end instructions (not ROB entries):");
    if (!state->dispatch.occupied && !state->decode.occupied)
    {
        puts("     -");
    }
    print_instruction(&state->dispatch);
    print_instruction(&state->decode);
    puts("\nBoxes: next-cycle occupants; events/BUS: traffic during the completed cycle.");
    puts("BUS T=tag, D=data; RS R=ready, W=waiting; -=empty; n/a=unimplemented.");
    puts("D/R1 decodes only; dispatch through commit is unimplemented.");
}
