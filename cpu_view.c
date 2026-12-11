#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "cpu_state.h"

enum { VIEW_WIDTH = 96, FRONT_WIDTH = 16, PATH_WIDTH = 40 };

static void
print_instruction(const Uop *latch)
{
    if (!latch->valid)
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
        case OPCODE_STR:
            printf(" R%d,R%d,R%d", ins->rs1, ins->rs2, ins->rs3);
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
        case OPCODE_BNN:
        case OPCODE_BP:
        case OPCODE_BNP:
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
latch_label(char *buffer, size_t size, const Uop *latch)
{
    if (latch->valid)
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
    if (events->committed_id)
    {
        printf("#%" PRIu64 " commits", events->committed_id);
        printed = 1;
    }
    if (events->written_id)
    {
        printf("%s#%" PRIu64 " writes back (P%d=%d)", printed ? ", " : "",
               events->written_id, events->written_physical, events->written_value);
        printed = 1;
    }
    if (events->issued_id)
    {
        printf("%s#%" PRIu64 " issues", printed ? ", " : "", events->issued_id);
        printed = 1;
    }
    if (events->executed_id)
    {
        printf("%s#%" PRIu64 " executes (tag P%d)", printed ? ", " : "",
               events->executed_id, state->bus[BUS_INT].dest_phys);
        printed = 1;
    }
    if (events->dispatched_id)
    {
        printf("%s#%" PRIu64 " dispatches", printed ? ", " : "", events->dispatched_id);
        printed = 1;
        if (events->renamed)
        {
            printf(" (R%d->P%d)", events->architectural_destination,
                   events->physical_destination);
        }
    }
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
    printf("retired: %" PRIu64 " | halted: %s\n\n", state->retired, state->halted ? "yes" : "no");

    if (state->halted || state->fetch_stopped)
    {
        snprintf(fetch, sizeof(fetch), "stopped");
    }
    else if (block_reason && state->decode.valid)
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

    const Uop *int_rs = state->rs[FU_INT];
    int occupied = 0, ready = 0;
    for (int i = 0; i < INT_RS_SIZE; ++i)
    {
        occupied += int_rs[i].valid;
        ready += int_rs[i].valid && uop_ready(&int_rs[i]);
    }
    char rs_summary[32];
    snprintf(rs_summary, sizeof(rs_summary), "%d/%d R:%d", occupied, INT_RS_SIZE, ready);
    char fu[32], stages[48], tag[32], data[32], bus[80];
    if (state->fu_int.valid)
    {
        snprintf(fu, sizeof(fu), "#%" PRIu64, state->fu_int.id);
    }
    else
    {
        snprintf(fu, sizeof(fu), "-");
    }
    snprintf(stages, sizeof(stages), "FU [%-5.5s] ", fu);
    snprintf(tag, sizeof(tag), "-");
    snprintf(data, sizeof(data), "-");
    if (events->executed_id)
    {
        snprintf(tag, sizeof(tag), "#%" PRIu64, events->executed_id);
    }
    if (events->written_id)
    {
        snprintf(data, sizeof(data), "#%" PRIu64, events->written_id);
    }
    snprintf(bus, sizeof(bus), "T:%s D:%s", tag, data);
    print_path("INT", rs_summary, stages, bus);
    print_path("MUL", "n/a", "M1 [n/a  ] > M2 [n/a  ] ", "n/a");
    print_path("MEM", "n/a", "AGU[n/a  ] > LSQ[n/a  ] > MEM[n/a  ] ", "n/a");
    print_path("BR",  "n/a", "FU [n/a  ] ", "n/a");
    printf("INT RS entries:");
    for (int i = 0; i < INT_RS_SIZE; ++i)
    {
        if (int_rs[i].valid)
        {
            printf(" #%" PRIu64 ":%c", int_rs[i].id,
                   uop_ready(&int_rs[i]) ? 'R' : 'W');
        }
    }
    puts(occupied ? "" : " -");

    printf("\nROB  %d/%d\n", state->rob.count, ROB_SIZE);
    printf("     %-7s %-5s %-25s %-21s %s\n", "id", "pc", "instruction",
           "destinations", "status");
    for (int i = 0; i < state->rob.count; ++i)
    {
        const ROBEntry *entry = &state->rob.entry[(state->rob.head + i) % ROB_SIZE];
        char instruction[64], destination[32], id[32];
        snprintf(id, sizeof(id), "#%" PRIu64, entry->id);
        if (entry->arch_dest != NONE)
        {
            const Instruction *ins = &entry->instruction;
            if (ins->opcode == OPCODE_ADDL)
            {
                snprintf(instruction, sizeof(instruction), "ADDL R%d,R%d,#%d",
                         ins->rd, ins->rs1, ins->imm);
                snprintf(destination, sizeof(destination), "R%d->P%d CC->C%d",
                         entry->arch_dest, entry->dest_phys, entry->dest_cc);
            }
            else
            {
                snprintf(instruction, sizeof(instruction), "MOVC R%d,#%d", ins->rd, ins->imm);
                snprintf(destination, sizeof(destination), "R%d->P%d",
                         entry->arch_dest, entry->dest_phys);
            }
        }
        else
        {
            snprintf(instruction, sizeof(instruction), "%s", entry->instruction.opcode_str);
            snprintf(destination, sizeof(destination), "-");
        }
        const char *status = entry->complete ? "done" : "waiting";
        if (state->fu_int.valid && state->fu_int.id == entry->id)
        {
            status = "issued";
        }
        if (state->bus[BUS_INT].valid && state->bus[BUS_INT].id == entry->id)
        {
            status = "data pending";
        }
        printf("     %-7s %-5d %-25s %-21s %-12s%s\n", id, entry->pc,
               instruction, destination, status,
               i == 0 ? " <- head" : "");
    }
    if (state->rob.count == 0)
    {
        puts("     -");
    }
    puts("\nFront-end instructions (not ROB entries):");
    if (!state->dispatch.valid && !state->decode.valid)
    {
        puts("     -");
    }
    print_instruction(&state->dispatch);
    print_instruction(&state->decode);
    puts("\nBoxes: next-cycle occupants; events/BUS: traffic during the completed cycle.");
    puts("BUS T=tag, D=data; RS R=ready, W=waiting; -=empty; n/a=unimplemented.");
    puts("MOVC, ADDL, and HALT are implemented; other opcodes are unimplemented.");
}
