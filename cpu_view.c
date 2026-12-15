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

static void
timeline_add(TimelineCycle *cycle, const Redirect *redirect, uint64_t id, int pc,
             const char *stage)
{
    if (redirect->valid && id > redirect->flush_after_id)
    {
        stage = "X";
    }
    cycle->cells[cycle->count++] = (TimelineCell){ .id = id, .pc = pc, .stage = stage };
}

static const char *
timeline_rob_stage(const CPU *cpu, const ROBEntry *entry)
{
    const CPUState *current = &cpu->current;
    const CPUState *next = &cpu->next;
    const FrontendEvents *events = &cpu->last_events;
    uint64_t id = entry->id;
    if (events->dispatched_id == id)
    {
        return "Q";
    }
    for (int fu = 0; fu < NUM_FUS; ++fu)
    {
        if (events->issued_id[fu] == id)
        {
            return "I";
        }
    }
    const struct { const Uop *uop; const char *stage; } units[] = {
        {&current->fu_int, "EX"},
        {&current->fu_mul[0], "M1"},
        {&current->fu_mul[1], "M2"},
        {&current->fu_lsu, "AG"},
        {&current->fu_br, "BR"}
    };
    for (size_t i = 0; i < sizeof(units) / sizeof(units[0]); ++i)
    {
        if (in_stage(units[i].uop, id))
        {
            return units[i].stage;
        }
    }
    for (int b = 0; b < NUM_BUSES; ++b)
    {
        const Bus *bus = &events->writeback[b];
        if (bus->valid && bus->id == id)
        {
            return "WB";
        }
    }
    if ((current->mem_op.valid && current->mem_op.id == id
         && current->mem_op.state == LSQ_IN_MEMORY)
        || (next->mem_op.valid && next->mem_op.id == id
            && next->mem_op.state == LSQ_IN_MEMORY))
    {
        return "MEM";
    }
    if (entry->complete || entry->exception != EXC_NONE)
    {
        return "ROB";
    }
    if (entry->lsq_index != NONE && next->lsq.entry[entry->lsq_index].addr_valid)
    {
        return "LSQ";
    }
    return "RS";
}

void
cpu_record_timeline(CPU *cpu)
{
    const CPUState *next = &cpu->next;
    const FrontendEvents *events = &cpu->last_events;
    int clock = cpu->current.clock + 1;
    TimelineCycle *cycle = &cpu->timeline[clock % TIMELINE_CYCLES];
    cycle->count = 0;

    if (events->committed_id)
    {
        const Rob *rob = &cpu->current.rob;
        const ROBEntry *entry = &rob->entry[rob->head];
        timeline_add(cycle, &next->redirect, entry->id, entry->pc, "C");
    }
    for (int i = 0; i < next->rob.count; ++i)
    {
        const ROBEntry *entry = &next->rob.entry[(next->rob.head + i) % ROB_SIZE];
        timeline_add(cycle, &next->redirect, entry->id, entry->pc, timeline_rob_stage(cpu, entry));
    }
    if (next->dispatch.valid)
    {
        const Uop *uop = &next->dispatch;
        timeline_add(cycle, &next->redirect, uop->id, uop->pc,
                     events->decoded_id == uop->id ? "D" : "FE");
    }
    if (next->decode.valid)
    {
        const Uop *uop = &next->decode;
        timeline_add(cycle, &next->redirect, uop->id, uop->pc,
                     in_stage(&events->fetched, uop->id) ? "F" : "FE");
    }
}

void
cpu_timeline(const CPU *cpu)
{
    const int last = cpu->current.clock;
    if (last == 0)
    {
        puts("No completed cycles yet.");
        return;
    }
    const int count = last < TIMELINE_CYCLES ? last : TIMELINE_CYCLES;
    const int first = last - count + 1;
    int id_width = snprintf(NULL, 0, "#%" PRIu64, cpu->current.next_instruction_id);
    int cell_width = snprintf(NULL, 0, "%d", last);
    if (id_width < 3)
    {
        id_width = 3;
    }
    if (cell_width < 3)
    {
        cell_width = 3;
    }
    printf("Timeline: cycles %d-%d (activity during each cycle)\n", first, last);
    printf("%-*s %-25s |", id_width, "ID", "Instruction");
    const TimelineCycle *cycles[TIMELINE_CYCLES];
    int cursor[TIMELINE_CYCLES] = {0};
    for (int col = 0; col < count; ++col)
    {
        cycles[col] = &cpu->timeline[(first + col) % TIMELINE_CYCLES];
        printf(" %*d", cell_width, first + col);
    }
    putchar('\n');
    for (;;)
    {
        const TimelineCell *row = NULL;
        for (int col = 0; col < count; ++col)
        {
            if (cursor[col] < cycles[col]->count)
            {
                const TimelineCell *cell = &cycles[col]->cells[cursor[col]];
                if (row == NULL || cell->id < row->id)
                {
                    row = cell;
                }
            }
        }
        if (row == NULL)
        {
            break;
        }
        char instruction[160] = "?", label[32];
        if (row->pc >= CODE_BASE && (row->pc - CODE_BASE) % 4 == 0)
        {
            int index = (row->pc - CODE_BASE) / 4;
            if (index < cpu->code_memory_size)
            {
                format_instruction(instruction, sizeof(instruction), &cpu->code_memory[index]);
            }
        }
        snprintf(label, sizeof(label), "#%" PRIu64, row->id);
        printf("%-*s %-25.25s |", id_width, label, instruction);
        for (int col = 0; col < count; ++col)
        {
            const char *stage = ".";
            if (cursor[col] < cycles[col]->count
                && cycles[col]->cells[cursor[col]].id == row->id)
            {
                stage = cycles[col]->cells[cursor[col]++].stage;
            }
            printf(" %*s", cell_width, stage);
        }
        putchar('\n');
    }
    puts("F fetch, D decode, Q dispatch, I issue, WB writeback, C commit");
    puts("EX integer, M1/M2 multiply, AG address, MEM access, BR branch");
    puts("FE front-end hold, RS waits to issue, LSQ waits for access, ROB waits to retire");
    puts("X squashed, . not present");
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
            const char *action = bus->id != events->resolved_branch_id ? "executes"
                               : events->branch_taken ? "branch taken" : "branch not taken";
            printf("%s#%" PRIu64 " %s", printed ? ", " : "", bus->id, action);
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
    if (events->fetched.valid)
    {
        printf("%s#%" PRIu64 " fetches", events->decoded_id || printed ? ", " : "",
               events->fetched.id);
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
    puts("BUS T=result queued, D=data delivered; RS R=ready, W=waiting; -=empty.");
}

static void
show_btb(const CPUState *state, bool detail)
{
    if (detail)
    {
        int used = 0;
        for (int i = 0; i < BTB_SIZE; ++i)
        {
            used += state->btb[i].valid;
        }
        printf("    BTB: %d/%d%s\n", used, BTB_SIZE, used ? "" : " (empty)");
    }
    else
    {
        puts("BTB:");
    }
    for (int i = 0; i < BTB_SIZE; ++i)
    {
        const BtbEntry *entry = &state->btb[i];
        if (!entry->valid)
        {
            if (!detail)
            {
                printf("  [%d] empty\n", i);
            }
            continue;
        }
        printf("%s  [%d] PC=%d target=%d counter=%d%d (%s)\n",
               detail ? "    " : "", i, entry->pc, entry->target,
               entry->counter >> 1, entry->counter & 1,
               entry->counter >= 2 ? "taken" : "not taken");
    }
}

static void
show_ras(const Ras *ras, bool detail)
{
    if (detail)
    {
        printf("    RAS: %d/%d%s", ras->count, RAS_SIZE, ras->count ? ", top first:" : " (empty)");
    }
    else
    {
        printf("Return stack: %d/%d, top first\n", ras->count, RAS_SIZE);
    }
    for (int i = 1; i <= ras->count; ++i)
    {
        int addr = ras->addr[(ras->tos + RAS_SIZE - i) % RAS_SIZE];
        printf(detail ? " %d" : "  %d\n", addr);
    }
    if (detail)
    {
        putchar('\n');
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

static void
show_free_list(const char *name, char prefix, const FreeList *list)
{
    int shown = list->count < 3 ? list->count : 3;
    printf("%s free: %d/%d  head:", name, list->count, list->size);
    for (int i = 0; i < shown; ++i)
    {
        printf(" %c%d", prefix, list->entries[(list->head + i) % list->size]);
    }
    printf("  tail:");
    for (int i = shown; i > 0; --i)
    {
        printf(" %c%d", prefix, list->entries[(list->tail - i + list->size) % list->size]);
    }
    printf("\n");
}

static void
show_mapping(RegisterMapping mapping, char prefix)
{
    if (mapping.valid)
    {
        printf("  %c%-6d", prefix, mapping.physical);
    }
    else
    {
        printf("  %-7s", "-");
    }
}

static void
show_rat(const CPUState *state, const char *indent)
{
    printf("%sReg    front    back\n", indent);
    for (int i = 0; i <= REG_FILE_SIZE; ++i)
    {
        if (!state->front_map[i].valid && !state->back_map[i].valid)
        {
            continue;
        }
        char prefix = i == RAT_CC ? 'C' : 'P';
        printf("%s", indent);
        if (i == RAT_CC)
        {
            printf("CC   ");
        }
        else
        {
            printf("R%-4d", i);
        }
        show_mapping(state->front_map[i], prefix);
        show_mapping(state->back_map[i], prefix);
        printf("\n");
    }
}

static bool
is_free(const FreeList *list, int reg)
{
    for (int i = 0; i < list->count; ++i)
    {
        if (list->entries[(list->head + i) % list->size] == reg)
        {
            return true;
        }
    }
    return false;
}

static void
show_regs(const CPUState *state, bool detail)
{
    const char *indent = detail ? "    " : "";
    int columns = detail ? 3 : 6;
    int value_width = detail ? 11 : 8;
    printf("%sUPRF (allocated registers, ? = value not ready):%s\n",
           indent, detail && state->uprf_free.count == UPRF_SIZE ? " -" : "");
    int shown = 0;
    for (int i = 0; i < UPRF_SIZE; ++i)
    {
        if (is_free(&state->uprf_free, i))
        {
            continue;
        }
        const PhysicalRegister *reg = &state->uprf[i];
        if (shown % columns == 0)
        {
            printf("%s", indent);
        }
        if (reg->value_valid)
        {
            printf("  P%-3d = %-*d", i, value_width, reg->value);
        }
        else
        {
            printf("  P%-3d = %-*s", i, value_width, "?");
        }
        if (++shown % columns == 0)
        {
            printf("\n");
        }
    }
    if (shown % columns != 0)
    {
        printf("\n");
    }
    printf("%sUCPRF (allocated registers):%s\n", indent,
           detail && state->ucprf_free.count == UCPRF_SIZE ? " -" : "");
    for (int i = 0; i < UCPRF_SIZE; ++i)
    {
        if (is_free(&state->ucprf_free, i))
        {
            continue;
        }
        const CCRegister *reg = &state->ucprf[i];
        if (reg->valid)
        {
            printf("%s  C%d: Z=%d N=%d P=%d\n", indent, i, !!(reg->flags & FLAG_Z),
                   !!(reg->flags & FLAG_N), !!(reg->flags & FLAG_P));
        }
        else
        {
            printf("%s  C%d: not ready\n", indent, i);
        }
    }
}

static const char *
lsq_state_name(LsqState state)
{
    switch (state)
    {
        case LSQ_WAIT_ADDR: return "waiting for address";
        case LSQ_READY:     return "address ready";
        case LSQ_IN_MEMORY: return "in memory";
        case LSQ_DONE:      return "done";
    }
    return "?";
}

static void
show_lsq_entry(const LsqEntry *entry, const char *indent)
{
    printf("%s  #%-4" PRIu64 " %-5s ROB=%-3d", indent, entry->id,
           entry->is_load ? "LOAD" : "STORE", entry->rob_index);
    if (entry->addr_valid)
    {
        printf(" address=%-5d", entry->addr);
    }
    else
    {
        printf(" address=%-5s", "?");
    }
    printf(" %s\n", lsq_state_name(entry->state));
}

static void
show_lsq(const CPUState *state, const char *indent)
{
    printf("%sLSQ: %d/%d, oldest first\n", indent, state->lsq.count, LSQ_SIZE);
    for (int i = 0; i < state->lsq.count; ++i)
    {
        show_lsq_entry(&state->lsq.entry[(state->lsq.head + i) % LSQ_SIZE], indent);
    }
    printf("%sMemory unit:", indent);
    if (state->mem_op.valid)
    {
        printf("\n");
        show_lsq_entry(&state->mem_op, indent);
    }
    else
    {
        printf(" idle\n");
    }
}

static void
show_stage(const char *indent, const char *stage, uint64_t id, int pc, const Instruction *ins)
{
    printf("%s%-20s ", indent, stage);
    if (ins == NULL)
    {
        puts("-");
        return;
    }
    char instruction[160];
    format_instruction(instruction, sizeof(instruction), ins);
    printf("#%" PRIu64 "  PC=%d  %s\n", id, pc, instruction);
}

static void
show_fetch_prediction(const FrontendEvents *events)
{
    const Uop *fetched = &events->fetched;
    if (!fetched->valid)
    {
        return;
    }
    int opcode = fetched->instruction.opcode;
    if (isa_is_cond_branch(opcode))
    {
        const BtbEntry *entry = &events->fetched_btb;
        printf("  %-20s #%" PRIu64 "  BTB ", "Prediction", fetched->id);
        if (entry->valid)
        {
            printf("hit [%d], target=%d, counter=%d%d; ",
                   events->fetched_btb_slot, entry->target, entry->counter >> 1, entry->counter & 1);
        }
        else
        {
            printf("miss; ");
        }
        printf("predict %s -> PC=%d\n", entry->valid && entry->counter >= 2 ? "taken" : "not taken",
               fetched->pred_next_pc);
    }
    else if (opcode == OPCODE_RET)
    {
        printf("  %-20s #%" PRIu64 "  RAS ", "Prediction", fetched->id);
        if (fetched->pred_next_pc == NONE)
        {
            puts("empty; fetch waits for the return target");
        }
        else
        {
            printf("pop -> PC=%d (%d entries left at fetch)\n",
                   fetched->pred_next_pc, fetched->ras.count);
        }
    }
    else if (opcode == OPCODE_JUMP || opcode == OPCODE_JALR)
    {
        printf("  %-20s #%" PRIu64 "  fall through -> PC=%d (no target prediction)\n",
               "Prediction", fetched->id, fetched->pred_next_pc);
    }
}

static void
show_data_movement(const CPUState *state, const FrontendEvents *events)
{
    static const char *const names[NUM_BUSES] = {
        [BUS_INT] = "INT", [BUS_MUL] = "MUL", [BUS_BR] = "BR", [BUS_MEM] = "MEM"
    };
    bool shown = false;
    for (BusKind b = BUS_INT; b < NUM_BUSES; ++b)
    {
        const Bus *bus = &events->writeback[b];
        if (!bus->valid || (bus->dest_phys == NONE && bus->dest_cc == NONE))
        {
            continue;
        }
        if (!shown)
        {
            puts("  Bus deliveries:");
            shown = true;
        }
        printf("    %s #%" PRIu64 " ->", names[b], bus->id);
        if (bus->dest_phys != NONE)
        {
            printf(" P%d=%d", bus->dest_phys, bus->value);
        }
        if (bus->dest_cc != NONE)
        {
            printf(" C%d (Z=%d N=%d P=%d)", bus->dest_cc,
                   !!(bus->flags & FLAG_Z), !!(bus->flags & FLAG_N), !!(bus->flags & FLAG_P));
        }
        putchar('\n');
        for (int i = 0; i < events->forwarded_count; ++i)
        {
            const ForwardedOperand *read = &events->forwarded[i];
            if (read->bus != b)
            {
                continue;
            }
            printf("      forwarded to #%" PRIu64 " ", read->consumer_id);
            if (read->operand == NONE)
            {
                printf("CC (C%d)", bus->dest_cc);
            }
            else
            {
                printf("src%d (P%d)", read->operand, bus->dest_phys);
            }
            puts(state->redirect.valid && read->consumer_id > state->redirect.flush_after_id
                 ? " (squashed)" : "");
        }
    }
    if (!shown)
    {
        printf("  %-20s -\n", "Bus deliveries");
    }
}

void
cpu_pipeline_detail(const CPU *cpu)
{
    cpu_pipeline(cpu);
    const CPUState *state = &cpu->current;
    const FrontendEvents *events = &cpu->last_events;
    const Uop *fetched = &events->fetched;
    bool squashed = fetched->valid && !in_stage(&state->decode, fetched->id);
    puts("\n-- Detailed trace --");
    printf("\nDuring cycle %d\n", state->clock);
    show_stage("  ", squashed ? "Fetch (squashed)" : "Fetched",
               fetched->id, fetched->pc, fetched->valid ? &fetched->instruction : NULL);
    show_fetch_prediction(events);
    show_data_movement(state, events);
    if (state->redirect.valid && state->redirect.push_ras != NONE)
    {
        printf("  %-20s %d\n", "RAS push", state->redirect.push_ras);
    }

    printf("\nEnd of cycle %d\n", state->clock);
    puts("  Stage occupants:");
    const struct { const char *name; const Uop *uop; } stages[] = {
        {"Decode / Rename 1", &state->decode},
        {"Rename 2 / Dispatch", &state->dispatch},
        {"Int FU", &state->fu_int},
        {"MUL M1", &state->fu_mul[0]},
        {"MUL M2", &state->fu_mul[1]},
        {"Address generation", &state->fu_lsu},
        {"Branch FU", &state->fu_br}
    };
    for (size_t i = 0; i < sizeof(stages) / sizeof(stages[0]); ++i)
    {
        const Uop *uop = stages[i].uop;
        show_stage("    ", stages[i].name, uop->id, uop->pc,
                   uop->valid ? &uop->instruction : NULL);
    }
    const LsqEntry *mem = &state->mem_op;
    const ROBEntry *entry = mem->valid ? &state->rob.entry[mem->rob_index] : NULL;
    show_stage("    ", "Memory access", mem->id, entry ? entry->pc : 0,
               entry ? &entry->instruction : NULL);

    puts("  Predictor state:");
    show_btb(state, true);
    show_ras(&state->ras, true);
    if (state->lsq.count || mem->valid)
    {
        puts("  Memory:");
        show_lsq(state, "    ");
    }
    puts("  Registers:");
    show_rat(state, "    ");
    show_regs(state, true);
}

static void
show_occupancy(const CPUState *state)
{
    int checkpoints = 0;
    for (int i = 0; i < CHECKPOINT_SIZE; ++i)
    {
        checkpoints += state->checkpoint[i].valid;
    }
    printf("ROB          %3d/%d\n", state->rob.count, ROB_SIZE);
    printf("Int RS       %3d/%d\n", rs_count(state, FU_INT), rs_capacity(FU_INT));
    printf("MUL RS       %3d/%d\n", rs_count(state, FU_MUL), rs_capacity(FU_MUL));
    printf("LD/ST RS     %3d/%d\n", rs_count(state, FU_LSU), rs_capacity(FU_LSU));
    printf("Branch RS    %3d/%d\n", rs_count(state, FU_BR), rs_capacity(FU_BR));
    printf("LSQ          %3d/%d\n", state->lsq.count, LSQ_SIZE);
    printf("BIS          %3d/%d\n", state->bis.count, BIS_SIZE);
    printf("Return stack %3d/%d\n", state->ras.count, RAS_SIZE);
    printf("Checkpoints  %3d/%d\n", checkpoints, CHECKPOINT_SIZE);
    printf("UPRF in use  %3d/%d\n", UPRF_SIZE - state->uprf_free.count, UPRF_SIZE);
    printf("UCPRF in use %3d/%d\n", UCPRF_SIZE - state->ucprf_free.count, UCPRF_SIZE);
}

void
cpu_show(const CPU *cpu, const char *name)
{
    if (strcmp(name, "free") == 0)
    {
        show_free_list("UPRF", 'P', &cpu->current.uprf_free);
        show_free_list("UCPRF", 'C', &cpu->current.ucprf_free);
    }
    else if (strcmp(name, "rat") == 0)
    {
        show_rat(&cpu->current, "");
    }
    else if (strcmp(name, "regs") == 0)
    {
        show_regs(&cpu->current, false);
    }
    else if (strcmp(name, "lsq") == 0)
    {
        show_lsq(&cpu->current, "");
    }
    else if (strcmp(name, "occupancy") == 0)
    {
        show_occupancy(&cpu->current);
    }
    else if (strcmp(name, "btb") == 0)
    {
        show_btb(&cpu->current, false);
    }
    else if (strcmp(name, "ras") == 0)
    {
        show_ras(&cpu->current.ras, false);
    }
    else if (strcmp(name, "bis") == 0)
    {
        show_bis(&cpu->current);
    }
    else
    {
        puts("Use Show occupancy, free, rat, regs, lsq, btb, ras or bis.");
    }
}

// pipeline history: what each instruction did in each cycle, for Export
enum { CHART_CYCLES = 65536, CHART_CELLS = 24, CHART_IDS = 65536 };

typedef struct ChartCell
{
    uint64_t id;
    char stage;
} ChartCell;

typedef struct ChartRow
{
    uint64_t id;
    int pc;
    Instruction instruction;
    char note[24];
    // the in-flight producers it was still waiting on when it dispatched
    uint64_t waits_on[4];
    int waits;
} ChartRow;

static ChartCell chart_cells[CHART_CYCLES][CHART_CELLS];
static int chart_count[CHART_CYCLES];
static ChartRow chart_rows[CHART_IDS];
static uint64_t chart_agu_id;
static uint64_t chart_br_id;
static uint64_t chart_flushed_after;

void
cpu_chart_reset(void)
{
    memset(chart_count, 0, sizeof(chart_count));
    memset(chart_rows, 0, sizeof(chart_rows));
    chart_agu_id = 0;
    chart_br_id = 0;
    chart_flushed_after = 0;
}

// a later stage in the same cycle wins, so each cell shows one letter
static int
stage_rank(char stage)
{
    switch (stage)
    {
        case 'F': return 1;
        case 'D': return 2;
        case 'R': return 3;
        case 'I': return 4;
        case 'A': return 5;
        case 'E': return 6;
        case 'M': return 6;
        case 'W': return 7;
        case 'C': return 8;
        default:  return 9; // x: flushed
    }
}

static void
chart_mark(int cycle, uint64_t id, char stage)
{
    if (!id)
    {
        return;
    }
    ChartCell *cells = chart_cells[cycle % CHART_CYCLES];
    int *count = &chart_count[cycle % CHART_CYCLES];
    for (int i = 0; i < *count; ++i)
    {
        if (cells[i].id == id)
        {
            if (stage_rank(stage) > stage_rank(cells[i].stage))
            {
                cells[i].stage = stage;
            }
            return;
        }
    }
    if (*count < CHART_CELLS)
    {
        cells[(*count)++] = (ChartCell){ .id = id, .stage = stage };
    }
}

static char
chart_stage(int cycle, uint64_t id)
{
    const ChartCell *cells = chart_cells[cycle % CHART_CYCLES];
    for (int i = 0; i < chart_count[cycle % CHART_CYCLES]; ++i)
    {
        if (cells[i].id == id)
        {
            return cells[i].stage;
        }
    }
    return 0;
}

// the ROB entry that will write this tag
static uint64_t
chart_producer(const CPUState *state, int phys, bool cc)
{
    for (int i = 0; i < ROB_SIZE; ++i)
    {
        const ROBEntry *entry = &state->rob.entry[i];
        if (entry->valid && (cc ? entry->dest_cc : entry->dest_phys) == phys)
        {
            return entry->id;
        }
    }
    return 0;
}

static void
chart_wait_on(const CPUState *state, ChartRow *row, const Src *src, bool cc)
{
    // still on its way: the value is not in the register file yet
    if (src->arch == NONE || src->phys == NONE
        || (cc ? state->ucprf[src->phys].valid : state->uprf[src->phys].value_valid))
    {
        return;
    }
    uint64_t producer = chart_producer(state, src->phys, cc);
    for (int w = 0; w < row->waits; ++w)
    {
        if (row->waits_on[w] == producer)
        {
            return;
        }
    }
    if (producer && row->waits < 4)
    {
        row->waits_on[row->waits++] = producer;
    }
}

static void
chart_waits(const CPUState *state, uint64_t id)
{
    ChartRow *row = &chart_rows[id % CHART_IDS];
    row->waits = 0;
    for (int fu = 0; fu < NUM_FUS; ++fu)
    {
        for (int i = 0; i < RS_MAX_SIZE; ++i)
        {
            const Uop *uop = &state->rs[fu][i];
            if (uop->valid && uop->id == id)
            {
                for (int s = 0; s < 3; ++s)
                {
                    chart_wait_on(state, row, &uop->src[s], false);
                }
                chart_wait_on(state, row, &uop->cc_src, true);
            }
        }
    }
    // store data waits in the LSQ
    for (int i = 0; i < LSQ_SIZE; ++i)
    {
        const LsqEntry *entry = &state->lsq.entry[i];
        if (entry->valid && entry->id == id && !entry->is_load)
        {
            chart_wait_on(state, row, &entry->data, false);
        }
    }
}

// called after every cycle with the state that cycle produced
void
cpu_chart_record(const CPU *cpu)
{
    const CPUState *state = &cpu->current;
    const FrontendEvents *events = &cpu->last_events;
    int cycle = state->clock;
    chart_count[cycle % CHART_CYCLES] = 0;

    if (events->fetched.valid)
    {
        const Uop *fetched = &events->fetched;
        ChartRow *row = &chart_rows[fetched->id % CHART_IDS];
        *row = (ChartRow){ .id = fetched->id, .pc = fetched->pc,
                           .instruction = fetched->instruction };
        chart_mark(cycle, fetched->id, 'F');
    }
    chart_mark(cycle, events->decoded_id, 'D');
    chart_mark(cycle, events->dispatched_id, 'R');
    if (events->dispatched_id)
    {
        chart_waits(state, events->dispatched_id);
    }
    for (int fu = 0; fu < NUM_FUS; ++fu)
    {
        chart_mark(cycle, events->issued_id[fu], 'I');
    }
    chart_mark(cycle, chart_agu_id, 'A');
    chart_agu_id = state->fu_lsu.valid ? state->fu_lsu.id : 0;
    if (state->fu_mul[1].valid)
    {
        chart_mark(cycle, state->fu_mul[1].id, 'E');
    }
    for (int b = 0; b < NUM_BUSES; ++b)
    {
        if (state->bus[b].valid)
        {
            chart_mark(cycle, state->bus[b].id, b == BUS_MEM ? 'M' : 'E');
        }
        if (events->writeback[b].valid)
        {
            chart_mark(cycle, events->writeback[b].id, 'W');
        }
    }
    if (state->mem_op.valid && state->mem_op.state == LSQ_IN_MEMORY)
    {
        chart_mark(cycle, state->mem_op.id, 'M');
    }
    chart_mark(cycle, events->committed_id, 'C');

    // a flush leaves its redirect in the state until the next cycle starts
    const Redirect *redirect = &state->redirect;
    // what entered the branch unit last cycle resolved this cycle
    uint64_t resolved_id = redirect->valid ? redirect->flush_after_id : chart_br_id;
    chart_br_id = state->fu_br.valid ? state->fu_br.id : 0;
    if (resolved_id)
    {
        ChartRow *row = &chart_rows[resolved_id % CHART_IDS];
        int opcode = row->instruction.opcode;
        if (!redirect->valid)
        {
            snprintf(row->note, sizeof(row->note), "guessed right");
        }
        else if (isa_is_cond_branch(opcode) || opcode == OPCODE_RET)
        {
            snprintf(row->note, sizeof(row->note), "MISPREDICT, flush");
        }
        else
        {
            snprintf(row->note, sizeof(row->note), "always flushes");
        }
    }
    if (redirect->valid)
    {
        // everything younger that was fetched is gone
        for (uint64_t id = redirect->flush_after_id + 1; id < state->next_instruction_id; ++id)
        {
            if (id > chart_flushed_after)
            {
                chart_mark(cycle, id, 'x');
                snprintf(chart_rows[id % CHART_IDS].note, sizeof(chart_rows[0].note), "wrong path");
            }
        }
        chart_flushed_after = state->next_instruction_id - 1;
    }
}

// Kanata log (Konata's format): one line per stage change, tab separated
static const char *
kanata_stage(char stage)
{
    switch (stage)
    {
        case 'A': return "XA"; // X marks the stages Konata draws wakeup arrows between
        case 'E': return "X";
        case 'M': return "XM";
        default:  return NULL;
    }
}

static const char *
kanata_wait(char last)
{
    switch (last)
    {
        case 'R': return "rs";
        case 'A': return "lsq";
        case 'F':
        case 'D': return "stall";
        default:  return "rob";
    }
}

int
cpu_kanata(const CPU *cpu, const char *path)
{
    int last = cpu->current.clock;
    int first = last - CHART_CYCLES + 1 < 1 ? 1 : last - CHART_CYCLES + 1;
    FILE *out = fopen(path, "w");
    if (!out)
    {
        return 0;
    }
    static uint64_t file_id[CHART_IDS];
    static char current[CHART_IDS]; // last stage letter, 0: not started or finished
    static bool waiting[CHART_IDS];
    memset(file_id, 0, sizeof(file_id));
    memset(current, 0, sizeof(current));
    memset(waiting, 0, sizeof(waiting));
    uint64_t next_file_id = 1, low = 0, high = 0, retired = 0, retire_now = 0;

    fprintf(out, "Kanata\t0004\nC=\t%d\n", first);
    for (int c = first; c <= last; ++c)
    {
        if (c > first)
        {
            fprintf(out, "C\t1\n");
        }
        if (retire_now)
        {
            fprintf(out, "R\t%" PRIu64 "\t%" PRIu64 "\t0\n", file_id[retire_now % CHART_IDS] - 1, retired++);
            current[retire_now % CHART_IDS] = 0;
            retire_now = 0;
        }
        // ids only grow, so new instructions show up in order
        uint64_t lo = UINT64_MAX, hi = 0;
        for (int i = 0; i < chart_count[c % CHART_CYCLES]; ++i)
        {
            uint64_t id = chart_cells[c % CHART_CYCLES][i].id;
            lo = id < lo ? id : lo;
            hi = id > hi ? id : hi;
        }
        if (!low && hi)
        {
            low = lo;
        }
        high = hi > high ? hi : high;
        for (uint64_t id = low; id && id <= high; ++id)
        {
            int k = id % CHART_IDS;
            char stage = chart_stage(c, id);
            if (stage && !file_id[k])
            {
                const ChartRow *row = &chart_rows[k];
                char text[160];
                format_instruction(text, sizeof(text), &row->instruction);
                file_id[k] = next_file_id++;
                fprintf(out, "I\t%" PRIu64 "\t%" PRIu64 "\t0\n", file_id[k] - 1, id);
                fprintf(out, "L\t%" PRIu64 "\t0\t#%" PRIu64 " %d: %s\n", file_id[k] - 1, id,
                        row->pc, row->id == id ? text : "?");
            }
            if (!file_id[k] || (!current[k] && !stage))
            {
                continue;
            }
            uint64_t fid = file_id[k] - 1;
            if (stage == 'x')
            {
                if (chart_rows[k].id == id && chart_rows[k].note[0])
                {
                    fprintf(out, "L\t%" PRIu64 "\t1\t%s\n", fid, chart_rows[k].note);
                }
                fprintf(out, "R\t%" PRIu64 "\t0\t1\n", fid);
                current[k] = 0;
                file_id[k] = UINT64_MAX; // done, never reopen
                continue;
            }
            if (!stage)
            {
                if (!waiting[k])
                {
                    fprintf(out, "S\t%" PRIu64 "\t0\t%s\n", fid, kanata_wait(current[k]));
                    waiting[k] = true;
                }
                continue;
            }
            if (stage != current[k] || waiting[k])
            {
                const char *name = kanata_stage(stage);
                char letter[2] = { stage, 0 };
                fprintf(out, "S\t%" PRIu64 "\t0\t%s\n", fid, name ? name : letter);
            }
            waiting[k] = false;
            current[k] = stage;
            const ChartRow *row = &chart_rows[k];
            if (stage == 'R' && row->id == id)
            {
                for (int w = 0; w < row->waits; ++w)
                {
                    uint64_t producer = file_id[row->waits_on[w] % CHART_IDS];
                    if (producer && producer != UINT64_MAX)
                    {
                        fprintf(out, "W\t%" PRIu64 "\t%" PRIu64 "\t0\n", fid, producer - 1);
                    }
                }
            }
            if (stage == 'C')
            {
                retire_now = id; // retired next cycle
            }
            if (row->id == id && row->note[0] && stage == 'C')
            {
                fprintf(out, "L\t%" PRIu64 "\t1\t%s\n", fid, row->note);
            }
        }
    }
    if (retire_now)
    {
        fprintf(out, "C\t1\nR\t%" PRIu64 "\t%" PRIu64 "\t0\n", file_id[retire_now % CHART_IDS] - 1, retired);
    }
    fclose(out);
    return 1;
}
