#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "cpu_state.h"

enum { VIEW_WIDTH = 96, FRONT_WIDTH = 16, PATH_WIDTH = 40 };

static void
format_instruction(char *buffer, size_t size, const Instruction *ins)
{
    const char *op = ins->opcode_str;
    switch (ins->opcode)
    {
        case OPCODE_MOVC:
            snprintf(buffer, size, "%s R%d,#%d", op, ins->rd, ins->imm);
            break;
        case OPCODE_LOAD:
        case OPCODE_ADDL:
        case OPCODE_SUBL:
        case OPCODE_JALR:
            snprintf(buffer, size, "%s R%d,R%d,#%d", op, ins->rd, ins->rs1, ins->imm);
            break;
        case OPCODE_STORE:
            snprintf(buffer, size, "%s R%d,R%d,#%d", op, ins->rs1, ins->rs2, ins->imm);
            break;
        case OPCODE_STR:
            snprintf(buffer, size, "%s R%d,R%d,R%d", op, ins->rs1, ins->rs2, ins->rs3);
            break;
        case OPCODE_CMP:
            snprintf(buffer, size, "%s R%d,R%d", op, ins->rs1, ins->rs2);
            break;
        case OPCODE_CML:
        case OPCODE_JUMP:
            snprintf(buffer, size, "%s R%d,#%d", op, ins->rs1, ins->imm);
            break;
        case OPCODE_RET:
            snprintf(buffer, size, "%s R%d", op, ins->rs1);
            break;
        case OPCODE_BZ:
        case OPCODE_BNZ:
        case OPCODE_BLE:
        case OPCODE_BN:
        case OPCODE_BNN:
        case OPCODE_BP:
        case OPCODE_BNP:
            snprintf(buffer, size, "%s #%d", op, ins->imm);
            break;
        case OPCODE_NOP:
        case OPCODE_HALT:
            snprintf(buffer, size, "%s", op);
            break;
        default:
            snprintf(buffer, size, "%s R%d,R%d,R%d", op, ins->rd, ins->rs1, ins->rs2);
            break;
    }
}

static void
print_instruction(const Uop *latch)
{
    if (latch->valid)
    {
        char instruction[160];
        format_instruction(instruction, sizeof(instruction), &latch->instruction);
        printf("     #%-6" PRIu64 " %-5d %s\n", latch->id, latch->pc, instruction);
    }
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

static const char *
fu_name(FuKind fu)
{
    switch (fu)
    {
        case FU_MUL:
            return "MUL";
        case FU_LSU:
            return "MEM";
        case FU_BR:
            return "BR";
        default:
            return "INT";
    }
}

static void
print_execution_path(const CPUState *state, const FrontendEvents *events, FuKind fu)
{
    int capacity = rs_capacity(fu);
    int ready = 0;
    for (int i = 0; i < capacity; ++i)
    {
        const Uop *uop = &state->rs[fu][i];
        ready += uop->valid && uop_ready(uop);
    }
    char rs[32], stages[48], first[32], second[32];
    snprintf(rs, sizeof(rs), "%d/%d R:%d", rs_count(state, fu), capacity, ready);
    BusKind bus;
    switch (fu)
    {
        case FU_MUL:
            bus = BUS_MUL;
            latch_label(first, sizeof(first), &state->fu_mul[0]);
            latch_label(second, sizeof(second), &state->fu_mul[1]);
            snprintf(stages, sizeof(stages), "M1 [%-5.5s] > M2 [%-5.5s] ", first, second);
            break;
        case FU_LSU:
            bus = BUS_MEM;
            latch_label(first, sizeof(first), &state->fu_lsu);
            if (state->mem_op.valid)
            {
                snprintf(second, sizeof(second), "#%" PRIu64, state->mem_op.id);
            }
            else
            {
                snprintf(second, sizeof(second), "-");
            }
            snprintf(stages, sizeof(stages), "AGU[%-5.5s] > LSQ[%-5d] > MEM[%-5.5s] ",
                     first, state->lsq.count, second);
            break;
        case FU_BR:
            bus = BUS_BR;
            latch_label(first, sizeof(first), &state->fu_br);
            snprintf(stages, sizeof(stages), "FU [%-5.5s] ", first);
            break;
        default:
            bus = BUS_INT;
            latch_label(first, sizeof(first), &state->fu_int);
            snprintf(stages, sizeof(stages), "FU [%-5.5s] ", first);
            break;
    }
    char tag[32] = "-", data[32] = "-", traffic[80];
    if (state->bus[bus].valid)
    {
        snprintf(tag, sizeof(tag), "#%" PRIu64, state->bus[bus].id);
    }
    if (events->writeback[bus].valid)
    {
        snprintf(data, sizeof(data), "#%" PRIu64, events->writeback[bus].id);
    }
    snprintf(traffic, sizeof(traffic), "T:%s D:%s", tag, data);
    print_path(fu_name(fu), rs, stages, traffic);
}

static void
print_rs_entries(const CPUState *state, FuKind fu)
{
    printf("%s RS entries:", fu_name(fu));
    for (int i = 0; i < rs_capacity(fu); ++i)
    {
        const Uop *uop = &state->rs[fu][i];
        if (uop->valid)
        {
            printf(" #%" PRIu64 ":%c", uop->id, uop_ready(uop) ? 'R' : 'W');
        }
    }
    puts(rs_count(state, fu) ? "" : " -");
}

static bool
in_stage(const Uop *uop, uint64_t id)
{
    return uop->valid && uop->id == id;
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
    for (int b = 0; b < NUM_BUSES; ++b)
    {
        const Bus *bus = &events->writeback[b];
        if (!bus->valid)
        {
            continue;
        }
        if (bus->dest_phys == NONE && bus->dest_cc == NONE)
        {
            printf("%s#%" PRIu64 " completes", printed ? ", " : "", bus->id);
            printed = 1;
            continue;
        }
        printf("%s#%" PRIu64 " writes back (", printed ? ", " : "", bus->id);
        if (bus->dest_phys != NONE)
        {
            printf("P%d=%d", bus->dest_phys, bus->value);
        }
        if (bus->dest_cc != NONE)
        {
            printf("%sC%d", bus->dest_phys != NONE ? ", " : "", bus->dest_cc);
        }
        putchar(')');
        printed = 1;
    }
    for (int fu = 0; fu < NUM_FUS; ++fu)
    {
        if (events->issued_id[fu])
        {
            const char *stage = fu == FU_MUL ? " to M1" : fu == FU_LSU ? " to AGU" : "";
            printf("%s#%" PRIu64 " issues%s", printed ? ", " : "",
                   events->issued_id[fu], stage);
            printed = 1;
        }
    }
    for (int b = 0; b < NUM_BUSES; ++b)
    {
        const Bus *bus = &state->bus[b];
        if (!bus->valid)
        {
            continue;
        }
        if (bus->dest_phys == NONE && bus->dest_cc == NONE)
        {
            printf("%s#%" PRIu64 " executes", printed ? ", " : "", bus->id);
            printed = 1;
            continue;
        }
        const char *action = b == BUS_MUL ? "finishes M2"
                           : b == BUS_MEM ? "finishes load" : "executes";
        printf("%s#%" PRIu64 " %s (tag ", printed ? ", " : "", bus->id, action);
        if (bus->dest_phys != NONE)
        {
            printf("P%d", bus->dest_phys);
        }
        if (bus->dest_cc != NONE)
        {
            printf("%sC%d", bus->dest_phys != NONE ? ", " : "", bus->dest_cc);
        }
        putchar(')');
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
    if (state->redirect.valid)
    {
        printf("redirect: flush after #%" PRIu64, state->redirect.flush_after_id);
        if (state->redirect.target_pc != NONE)
        {
            printf(", fetch from PC=%d", state->redirect.target_pc);
        }
        putchar('\n');
    }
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

    print_execution_path(state, events, FU_INT);
    print_execution_path(state, events, FU_MUL);
    print_execution_path(state, events, FU_LSU);
    print_execution_path(state, events, FU_BR);
    print_rs_entries(state, FU_INT);
    print_rs_entries(state, FU_MUL);
    print_rs_entries(state, FU_LSU);
    print_rs_entries(state, FU_BR);

    printf("\nROB  %d/%d\n", state->rob.count, ROB_SIZE);
    printf("     %-7s %-5s %-25s %-21s %s\n", "id", "pc", "instruction",
           "destinations", "status");
    for (int i = 0; i < state->rob.count; ++i)
    {
        const ROBEntry *entry = &state->rob.entry[(state->rob.head + i) % ROB_SIZE];
        char instruction[160], destination[32], id[32];
        snprintf(id, sizeof(id), "#%" PRIu64, entry->id);
        format_instruction(instruction, sizeof(instruction), &entry->instruction);
        size_t used = 0;
        if (entry->arch_dest != NONE)
        {
            used = (size_t)snprintf(destination, sizeof(destination), "R%d->P%d",
                                    entry->arch_dest, entry->dest_phys);
        }
        if (entry->dest_cc != NONE)
        {
            snprintf(destination + used, sizeof(destination) - used, "%sCC->C%d",
                     used ? " " : "", entry->dest_cc);
        }
        else if (!used)
        {
            snprintf(destination, sizeof(destination), "-");
        }
        const char *status = entry->complete ? "done" : "waiting";
        if (in_stage(&state->fu_int, entry->id) || in_stage(&state->fu_mul[0], entry->id)
            || in_stage(&state->fu_br, entry->id) || in_stage(&state->fu_lsu, entry->id))
        {
            status = "issued";
        }
        if (in_stage(&state->fu_mul[1], entry->id))
        {
            status = "in M2";
        }
        if (state->mem_op.valid && state->mem_op.id == entry->id
            && state->mem_op.state == LSQ_IN_MEMORY)
        {
            status = "in memory";
        }
        for (int b = 0; b < NUM_BUSES; ++b)
        {
            if (state->bus[b].valid && state->bus[b].id == entry->id)
            {
                status = "data pending";
                break;
            }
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
}

static void
show_btb(const CPUState *state)
{
    puts("BTB:");
    for (int i = 0; i < BTB_SIZE; ++i)
    {
        const BtbEntry *entry = &state->btb[i];
        if (!entry->valid)
        {
            printf("  [%d] empty\n", i);
            continue;
        }
        printf("  [%d] PC=%d target=%d counter=%d%d (%s)\n", i, entry->pc, entry->target,
               entry->counter >> 1, entry->counter & 1,
               entry->counter >= 2 ? "taken" : "not taken");
    }
}

static void
show_ras(const Ras *ras)
{
    printf("Return stack: %d/%d, top first\n", ras->count, RAS_SIZE);
    for (int i = 1; i <= ras->count; ++i)
    {
        printf("  %d\n", ras->addr[(ras->tos + RAS_SIZE - i) % RAS_SIZE]);
    }
}

static void
show_bis(const CPUState *state)
{
    const Bis *bis = &state->bis;
    printf("BIS: %d/%d, oldest first\n", bis->count, BIS_SIZE);
    for (int i = 0; i < bis->count; ++i)
    {
        const BisEntry *entry = &bis->entry[(bis->head + i) % BIS_SIZE];
        printf("  #%" PRIu64 " ROB=%d checkpoint=%d %s\n", entry->id, entry->rob_index,
               entry->checkpoint, entry->valid ? "unresolved" : "resolved");
    }
}

void
cpu_show(const CPU *cpu, const char *name)
{
    if (strcmp(name, "btb") == 0)
    {
        show_btb(&cpu->current);
    }
    else if (strcmp(name, "ras") == 0)
    {
        show_ras(&cpu->current.ras);
    }
    else if (strcmp(name, "bis") == 0)
    {
        show_bis(&cpu->current);
    }
    else
    {
        puts("Use Show btb, Show ras or Show bis.");
    }
}
