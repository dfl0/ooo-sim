#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"


static void
commit_mapping(CPUState *next, const CPUState *current, int arch, int phys)
{
    RegisterMapping old = current->back_map[arch];
    if (old.valid)
    {
        if (arch == RAT_CC)
        {
            next->ucprf[old.physical].valid = false;
            freelist_free(&next->ucprf_free, old.physical);
        }
        else
        {
            next->uprf[old.physical].value_valid = false;
            freelist_free(&next->uprf_free, old.physical);
        }
    }
    next->back_map[arch] = (RegisterMapping){ .valid = true, .physical = phys };
}

static void
report_exception(const ROBEntry *entry)
{
    const char *op = entry->instruction.opcode_str;
    switch (entry->exception)
    {
        case EXC_UNSUPPORTED:
            fprintf(stderr, "%s at PC %d is not supported.\n", op, entry->pc);
            break;
        case EXC_DATA_ADDRESS:
            fprintf(stderr, "%s at PC %d has invalid data address %" PRId64 ".\n",
                    op, entry->pc, entry->exception_value);
            break;
        default:
            fprintf(stderr, "%s at PC %d has invalid target %" PRId64 ".\n",
                    op, entry->pc, entry->exception_value);
            break;
    }
}

static int
cpu_commit(CPU *cpu)
{
    const CPUState *current = &cpu->current;
    CPUState *next = &cpu->next;
    const ROBEntry *entry = &current->rob.entry[current->rob.head];
    if (current->rob.count && entry->exception != EXC_NONE)
    {
        report_exception(entry);
        return -1;
    }
    if (!current->rob.count || !entry->complete)
    {
        return 0;
    }
    const LsqEntry *mem = &current->mem_op;
    if (mem->valid && mem->state == LSQ_DONE && mem->id == entry->id)
    {
        next->memory[mem->addr / 4] = mem->data.value;
        next->mem_op = (LsqEntry){0};
    }
    if (entry->arch_dest != NONE)
    {
        commit_mapping(next, current, entry->arch_dest, entry->dest_phys);
    }
    if (entry->dest_cc != NONE)
    {
        commit_mapping(next, current, RAT_CC, entry->dest_cc);
    }
    if (entry->checkpoint != NONE)
    {
        state_checkpoint_release(next, entry->checkpoint);
    }
    next->halted = entry->instruction.opcode == OPCODE_HALT;
    next->rob.entry[current->rob.head] = (ROBEntry){0};
    next->rob.head = (next->rob.head + 1) % ROB_SIZE;
    next->rob.count--;
    next->retired++;
    return 0;
}

static void
cpu_deliver_results(CPU *cpu)
{
    for (int b = 0; b < NUM_BUSES; ++b)
    {
        const Bus *bus = &cpu->current.bus[b];
        if (!bus->valid)
        {
            continue;
        }
        if (bus->dest_phys != NONE)
        {
            cpu->next.uprf[bus->dest_phys] = (PhysicalRegister){
                .value = bus->value, .value_valid = true
            };
        }
        if (bus->dest_cc != NONE)
        {
            cpu->next.ucprf[bus->dest_cc] = (CCRegister){
                .flags = bus->flags, .valid = true
            };
        }
        cpu->next.rob.entry[bus->rob_index].complete = true;
    }
}

static Uop *
fu_input(CPUState *state, FuKind fu)
{
    switch (fu)
    {
        case FU_INT:
            return &state->fu_int;
        case FU_MUL:
            return &state->fu_mul[0];
        case FU_LSU:
            return &state->fu_lsu;
        default:
            return &state->fu_br;
    }
}

static int
operand_value(const CPUState *state, const Src *src, uint64_t consumer_id, int operand,
              FrontendEvents *events)
{
    bool is_cc = src->arch == RAT_CC;
    if (is_cc ? state->ucprf[src->phys].valid : state->uprf[src->phys].value_valid)
    {
        return is_cc ? state->ucprf[src->phys].flags : state->uprf[src->phys].value;
    }
    for (int b = 0; b < NUM_BUSES; ++b)
    {
        const Bus *bus = &state->bus[b];
        if (bus->valid && (is_cc ? bus->dest_cc : bus->dest_phys) == src->phys)
        {
            events->forwarded[events->forwarded_count++] = (ForwardedOperand){
                .consumer_id = consumer_id, .bus = b, .operand = operand
            };
            return is_cc ? bus->flags : bus->value;
        }
    }
    return src->value;
}

// an instruction woken by an early tag issues before its operand exists and
// takes it from the forwarding bus as it starts executing
static Uop
with_operands(const CPUState *state, const Uop *uop, FrontendEvents *events)
{
    Uop result = *uop;
    if (!uop->valid)
    {
        return result;
    }
    for (int i = 0; i < 3; ++i)
    {
        if (result.src[i].phys != NONE)
        {
            result.src[i].value = operand_value(state, &result.src[i], uop->id, i + 1, events);
        }
    }
    if (result.cc_src.phys != NONE)
    {
        result.cc_src.value = operand_value(state, &result.cc_src, uop->id, NONE, events);
    }
    return result;
}

static void
cpu_select_and_issue(CPU *cpu)
{
    for (int fu = 0; fu < NUM_FUS; ++fu)
    {
        const Uop *rs = cpu->current.rs[fu];
        int oldest = -1;
        for (int i = 0; i < rs_capacity(fu); ++i)
        {
            if (rs[i].valid && uop_ready(&rs[i])
                && (oldest < 0 || rs[i].id < rs[oldest].id))
            {
                oldest = i;
            }
        }
        if (oldest < 0)
        {
            continue;
        }
        Uop *issued = fu_input(&cpu->next, fu);
        *issued = rs[oldest];
        for (int i = 0; i < 3; ++i)
        {
            Src *src = &issued->src[i];
            if (src->phys != NONE)
            {
                // next PRF includes the results delivered earlier this cycle
                src->value = cpu->next.uprf[src->phys].value;
            }
        }
        if (issued->cc_src.phys != NONE)
        {
            issued->cc_src.value = cpu->next.ucprf[issued->cc_src.phys].flags;
        }
        cpu->next.rs[fu][oldest].valid = false;
    }
}

static uint8_t
result_flags(int value)
{
    return value == 0 ? FLAG_Z : value < 0 ? FLAG_N : FLAG_P;
}

static void
cpu_execute(CPU *cpu, FrontendEvents *events)
{
    cpu->next.fu_mul[1] = with_operands(&cpu->current, &cpu->current.fu_mul[0], events);
    const Uop *mul = &cpu->current.fu_mul[1];
    if (mul->valid)
    {
        int value = (int)((int64_t)mul->src[0].value * mul->src[1].value);
        cpu->next.bus[BUS_MUL] = (Bus){
            .valid = true, .id = mul->id, .rob_index = mul->rob_index,
            .dest_phys = mul->dest_phys, .dest_cc = mul->dest_cc,
            .value = value, .flags = result_flags(value)
        };
    }

    Uop int_uop = with_operands(&cpu->current, &cpu->current.fu_int, events);
    const Uop *uop = &int_uop;
    if (!uop->valid)
    {
        return;
    }
    int opcode = uop->instruction.opcode;
    int left = uop->src[0].value;
    int right = uop->src[1].value;
    int imm = uop->instruction.imm;
    int value;
    switch (opcode)
    {
        case OPCODE_MOVC: value = imm; break;
        case OPCODE_ADD:  value = (int)((int64_t)left + right); break;
        case OPCODE_ADDL: value = (int)((int64_t)left + imm); break;
        case OPCODE_SUB:  value = (int)((int64_t)left - right); break;
        case OPCODE_SUBL: value = (int)((int64_t)left - imm); break;
        case OPCODE_AND:  value = left & right; break;
        case OPCODE_OR:   value = left | right; break;
        case OPCODE_XOR:  value = left ^ right; break;
        case OPCODE_CMP:  value = (left > right) - (left < right); break;
        case OPCODE_CML:  value = (left > imm) - (left < imm); break;
        default: return;
    }
    uint8_t flags = 0;
    if (isa_sets_cc(opcode))
    {
        flags = result_flags(value);
    }
    cpu->next.bus[BUS_INT] = (Bus){
        .valid = true, .id = uop->id, .rob_index = uop->rob_index,
        .dest_phys = uop->dest_phys, .dest_cc = uop->dest_cc,
        .value = value, .flags = flags
    };
}

static bool
branch_taken(int opcode, int flags)
{
    switch (opcode)
    {
        case OPCODE_BZ:
            return flags & FLAG_Z;
        case OPCODE_BNZ:
            return !(flags & FLAG_Z);
        case OPCODE_BLE:
            return flags & (FLAG_P | FLAG_Z);
        case OPCODE_BN:
            return flags & FLAG_N;
        case OPCODE_BNN:
            return !(flags & FLAG_N);
        case OPCODE_BP:
            return flags & FLAG_P;
        case OPCODE_BNP:
            return !(flags & FLAG_P);
        default:
            return true;
    }
}

static bool
valid_target(const CPU *cpu, int64_t target)
{
    int64_t code_end = CODE_BASE + 4 * (int64_t)cpu->code_memory_size;
    return target >= CODE_BASE && target <= code_end && target % 4 == 0;
}

static bool
cpu_resolve_branch(CPU *cpu, FrontendEvents *events)
{
    Uop br_uop = with_operands(&cpu->current, &cpu->current.fu_br, events);
    const Uop *uop = &br_uop;
    if (!uop->valid)
    {
        return false;
    }
    CPUState *next = &cpu->next;
    int opcode = uop->instruction.opcode;
    // only JALR has a destination; its result is the return address
    next->bus[BUS_BR] = (Bus){
        .valid = true, .id = uop->id, .rob_index = uop->rob_index,
        .dest_phys = uop->dest_phys, .dest_cc = uop->dest_cc,
        .value = uop->pc + 4
    };

    bool conditional = isa_is_cond_branch(opcode);
    bool taken = branch_taken(opcode, uop->cc_src.value);
    int base = conditional ? uop->pc : uop->src[0].value;
    int64_t target = (int64_t)base + uop->instruction.imm;
    if (conditional)
    {
        bis_resolve(&next->bis, uop->id);
        // a bad target must never be predicted
        if (valid_target(cpu, target))
        {
            btb_update(next, uop->pc, (int)target, taken);
        }
    }
    if (!taken)
    {
        target = (int64_t)uop->pc + 4;
    }
    // jumps and calls always flush
    if (target == uop->pred_next_pc && opcode != OPCODE_JUMP && opcode != OPCODE_JALR)
    {
        return taken;
    }
    if (!valid_target(cpu, target))
    {
        next->rob.entry[uop->rob_index].exception = EXC_BRANCH_TARGET;
        next->rob.entry[uop->rob_index].exception_value = target;
        target = NONE;
    }
    next->redirect = (Redirect){
        .valid = true, .target_pc = (int)target, .flush_after_id = uop->id,
        .checkpoint = uop->checkpoint,
        .push_ras = opcode == OPCODE_JALR ? uop->pc + 4 : NONE
    };
    return taken;
}

static void
cpu_recover(CPU *cpu)
{
    CPUState *next = &cpu->next;
    const Redirect *redirect = &next->redirect;
    if (!redirect->valid)
    {
        return;
    }
    state_flush_after(next, redirect->flush_after_id);
    state_checkpoint_restore(next, redirect->checkpoint);
    if (redirect->push_ras != NONE)
    {
        ras_push(&next->ras, redirect->push_ras);
    }
    // a wrong-path HALT may have stopped fetch
    next->fetch_stopped = redirect->target_pc == NONE;
    if (!next->fetch_stopped)
    {
        next->pc = redirect->target_pc;
    }
}

static void
cpu_generate_address(CPU *cpu, FrontendEvents *events)
{
    Uop lsu_uop = with_operands(&cpu->current, &cpu->current.fu_lsu, events);
    const Uop *uop = &lsu_uop;
    if (!uop->valid)
    {
        return;
    }
    LsqEntry *entry = &cpu->next.lsq.entry[uop->lsq_index];
    int opcode = uop->instruction.opcode;
    int base = entry->is_load ? 0 : 1;
    int offset = (opcode == OPCODE_LDR || opcode == OPCODE_STR)
               ? uop->src[base + 1].value : uop->instruction.imm;
    int64_t address = (int64_t)uop->src[base].value + offset;
    if (address < 0 || address >= 4 * DATA_MEMORY_SIZE || address % 4 != 0)
    {
        cpu->next.rob.entry[uop->rob_index].exception = EXC_DATA_ADDRESS;
        cpu->next.rob.entry[uop->rob_index].exception_value = address;
        return;
    }
    entry->addr = (int)address;
    entry->addr_valid = true;
    entry->state = LSQ_READY;
}

static void
cpu_access_memory(CPU *cpu)
{
    const CPUState *current = &cpu->current;
    CPUState *next = &cpu->next;
    LsqEntry *access = &next->mem_op;
    if (!current->mem_op.valid)
    {
        const LsqEntry *head = &current->lsq.entry[current->lsq.head];
        if (!current->lsq.count || !current->rob.count
            || !head->valid || head->state != LSQ_READY || head->rob_index != current->rob.head)
        {
            return;
        }
        if (!head->is_load && head->data.phys != NONE
            && !next->uprf[head->data.phys].value_valid)
        {
            return;
        }
        *access = *head;
        if (!access->is_load && head->data.phys != NONE)
        {
            access->data.ready = true;
            access->data.value = next->uprf[head->data.phys].value;
        }
        access->state = LSQ_IN_MEMORY;
        access->cycles_left = MEM_LATENCY;
        next->lsq.entry[current->lsq.head] = (LsqEntry){0};
        next->lsq.head = (current->lsq.head + 1) % LSQ_SIZE;
        next->lsq.count--;
        next->rob.entry[head->rob_index].lsq_index = NONE;
    }
    if (access->state != LSQ_IN_MEMORY || --access->cycles_left != 0)
    {
        return;
    }

    if (access->is_load)
    {
        next->bus[BUS_MEM] = (Bus){
            .valid = true, .id = access->id, .rob_index = access->rob_index,
            .dest_phys = access->dest_phys, .dest_cc = NONE,
            .value = current->memory[access->addr / 4]
        };
        *access = (LsqEntry){0};
    }
    else
    {
        next->rob.entry[access->rob_index].complete = true;
        access->state = LSQ_DONE;
    }
}

static int
free_rs_slot(const CPUState *state, FuKind fu)
{
    for (int i = 0; i < rs_capacity(fu); ++i)
    {
        if (!state->rs[fu][i].valid)
        {
            return i;
        }
    }
    return -1;
}

static const char *const RS_FULL[NUM_FUS] = {
    "Int RS full", "MUL RS full", "LD/ST RS full", "Branch RS full"
};

static bool
dispatch_supported(int opcode)
{
    return isa_fu(opcode) != FU_NONE || opcode == OPCODE_HALT || opcode == OPCODE_NOP;
}

const char *
cpu_dispatch_block_reason(const CPU *cpu)
{
    const CPUState *state = &cpu->current;
    if (!state->dispatch.valid)
    {
        return NULL;
    }
    int opcode = state->dispatch.instruction.opcode;
    if (state->rob.count == ROB_SIZE)
    {
        return "ROB full";
    }
    int fu = isa_fu(opcode);
    if (fu != FU_NONE && free_rs_slot(state, fu) < 0)
    {
        return RS_FULL[fu];
    }
    if (fu == FU_LSU && state->lsq.count == LSQ_SIZE)
    {
        return "LSQ full";
    }
    if (isa_is_cond_branch(opcode) && state->bis.count == BIS_SIZE)
    {
        return "BIS full";
    }
    if (isa_has_dest(opcode) && state->uprf_free.count == 0)
    {
        return "no free value register";
    }
    if (isa_sets_cc(opcode) && state->ucprf_free.count == 0)
    {
        return "no free CC register";
    }
    return NULL;
}

static int
reserve_lsq(Lsq *lsq, Uop *uop)
{
    int slot = lsq->tail;
    bool is_load = uop->dest_phys != NONE;
    Src data = { .arch = NONE, .phys = NONE };
    if (!is_load)
    {
        data = uop->src[0];
        uop->src[0] = (Src){ .arch = NONE, .phys = NONE };
    }
    lsq->entry[slot] = (LsqEntry){
        .valid = true, .id = uop->id, .is_load = is_load,
        .rob_index = uop->rob_index, .data = data,
        .dest_phys = uop->dest_phys, .state = LSQ_WAIT_ADDR
    };
    lsq->tail = (slot + 1) % LSQ_SIZE;
    lsq->count++;
    return slot;
}

static void
cpu_dispatch(CPU *cpu)
{
    const Uop *input = &cpu->current.dispatch;
    if (!input->valid || cpu_dispatch_block_reason(cpu) != NULL)
    {
        return;
    }
    int opcode = input->instruction.opcode;

    CPUState *next = &cpu->next;
    int fu = isa_fu(opcode);
    Uop uop = *input;
    uop.rob_index = next->rob.tail;
    ROBEntry entry = {
        .valid = true,
        .id = uop.id,
        .pc = uop.pc,
        .instruction = uop.instruction,
        .arch_dest = NONE, .dest_phys = NONE, .dest_cc = NONE,
        .lsq_index = NONE, .checkpoint = NONE,
        .complete = fu == FU_NONE // HALT and NOP need no FU
    };
    if (!dispatch_supported(opcode))
    {
        entry.exception = EXC_UNSUPPORTED;
    }
    if (isa_has_dest(opcode))
    {
        uop.dest_phys = freelist_alloc(&next->uprf_free);
        next->uprf[uop.dest_phys].value_valid = false;
        next->front_map[uop.instruction.rd] = (RegisterMapping){
            .valid = true, .physical = uop.dest_phys
        };
        entry.arch_dest = uop.instruction.rd;
        entry.dest_phys = uop.dest_phys;
    }
    if (isa_sets_cc(opcode))
    {
        uop.dest_cc = freelist_alloc(&next->ucprf_free);
        next->ucprf[uop.dest_cc].valid = false;
        next->front_map[RAT_CC] = (RegisterMapping){
            .valid = true, .physical = uop.dest_cc
        };
        entry.dest_cc = uop.dest_cc;
    }
    if (fu == FU_LSU)
    {
        uop.lsq_index = reserve_lsq(&next->lsq, &uop);
        entry.lsq_index = uop.lsq_index;
    }
    if (fu == FU_BR)
    {
        // after JALR's own destination is renamed, so a restore keeps it
        uop.checkpoint = state_checkpoint_save(next, uop.id);
        entry.checkpoint = uop.checkpoint;
        next->checkpoint[uop.checkpoint].ras = uop.ras;
    }
    if (isa_is_cond_branch(opcode))
    {
        bis_push(&next->bis, &uop);
    }
    if (fu != FU_NONE)
    {
        // a slot freed by issue this cycle is reusable only next cycle
        next->rs[fu][free_rs_slot(&cpu->current, fu)] = uop;
    }
    next->rob.entry[uop.rob_index] = entry;
    next->rob.tail = (next->rob.tail + 1) % ROB_SIZE;
    next->rob.count++;
    next->dispatch.valid = false;
}

static int
value_source_count(int opcode)
{
    switch (opcode)
    {
        case OPCODE_STR:
            return 3;
        case OPCODE_ADD:
        case OPCODE_SUB:
        case OPCODE_MUL:
        case OPCODE_AND:
        case OPCODE_OR:
        case OPCODE_XOR:
        case OPCODE_CMP:
        case OPCODE_LDR:
        case OPCODE_STORE:
            return 2;
        case OPCODE_ADDL:
        case OPCODE_SUBL:
        case OPCODE_CML:
        case OPCODE_LOAD:
        case OPCODE_JUMP:
        case OPCODE_JALR:
        case OPCODE_RET:
            return 1;
        default:
            return 0;
    }
}

static Src
rename_source(const CPUState *state, int arch)
{
    RegisterMapping mapping = state->front_map[arch];
    if (!mapping.valid)
    {
        // never written: reads 0, and the flags read clear, as in Project 1
        return (Src){ .arch = arch, .phys = NONE, .ready = true, .value = 0 };
    }
    return (Src){ .arch = arch, .phys = mapping.physical };
}

static void
cpu_decode(CPU *cpu)
{
    if (!cpu->current.decode.valid || cpu->next.dispatch.valid)
    {
        return;
    }
    Uop uop = cpu->current.decode;
    const Instruction *ins = &uop.instruction;
    int arch_sources[] = {ins->rs1, ins->rs2, ins->rs3};
    int sources = value_source_count(uop.instruction.opcode);
    for (int i = 0; i < sources; ++i)
    {
        // an older dispatch can update the front map in this cycle
        uop.src[i] = rename_source(&cpu->next, arch_sources[i]);
    }
    if (isa_is_cond_branch(uop.instruction.opcode))
    {
        uop.cc_src = rename_source(&cpu->next, RAT_CC);
    }
    cpu->next.dispatch = uop;
    cpu->next.decode.valid = false;
    if (cpu->current.decode.instruction.opcode == OPCODE_HALT)
    {
        cpu->next.fetch_stopped = true;
    }
}

static int
predict_next_pc(CPU *cpu, const Uop *uop)
{
    if (uop->instruction.opcode == OPCODE_RET)
    {
        return ras_pop(&cpu->next.ras);
    }
    // only conditional branches have BTB entries
    const BtbEntry *btb = cpu->current.btb;
    int i = btb_find(btb, uop->pc);
    if (i != NONE && btb[i].counter >= 2)
    {
        return btb[i].target;
    }
    return uop->pc + 4;
}

static int
cpu_fetch(CPU *cpu)
{
    if (cpu->next.fetch_stopped || cpu->next.decode.valid)
    {
        return 0;
    }
    int pc = cpu->current.pc;
    if (pc < CODE_BASE || pc % 4 != 0 || pc > INT_MAX - 4)
    {
        fprintf(stderr, "Invalid instruction address: %d\n", pc);
        return -1;
    }
    int index = (pc - CODE_BASE) / 4;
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
    Uop uop = uop_empty();
    uop.valid = true;
    uop.id = cpu->current.next_instruction_id;
    uop.pc = pc;
    uop.instruction = cpu->code_memory[index];
    uop.pred_next_pc = predict_next_pc(cpu, &uop);
    uop.ras = cpu->next.ras;
    cpu->next.decode = uop;
    cpu->next.pc = uop.pred_next_pc;
    if (uop.pred_next_pc == NONE)
    {
        cpu->next.pc = pc + 4;
        cpu->next.fetch_stopped = true;
    }
    cpu->next.next_instruction_id++;
    return 0;
}

static bool
announces(const Uop *uop, const Src *src)
{
    int dest = src->arch == RAT_CC ? uop->dest_cc : uop->dest_phys;
    return uop->valid && dest == src->phys;
}

static bool
source_ready(const CPUState *state, const Src *src)
{
    bool is_cc = src->arch == RAT_CC;
    if (is_cc ? state->ucprf[src->phys].valid : state->uprf[src->phys].value_valid)
    {
        return true;
    }
    // early tags: these finish next cycle, so a consumer can issue now
    if (announces(&state->fu_int, src) || announces(&state->fu_mul[1], src)
        || announces(&state->fu_br, src))
    {
        return true;
    }
    const LsqEntry *load = &state->mem_op;
    if (!is_cc && load->valid && load->is_load && load->state == LSQ_IN_MEMORY
        && load->cycles_left == 1 && load->dest_phys == src->phys)
    {
        return true;
    }
    for (int b = 0; b < NUM_BUSES; ++b)
    {
        const Bus *bus = &state->bus[b];
        if (bus->valid && (is_cc ? bus->dest_cc : bus->dest_phys) == src->phys)
        {
            return true;
        }
    }
    return false;
}

static void
cpu_update_operand_readiness(CPU *cpu)
{
    CPUState *next = &cpu->next;
    // include new dispatches and data delivered this cycle
    for (int fu = 0; fu < NUM_FUS; ++fu)
    {
        for (int i = 0; i < rs_capacity(fu); ++i)
        {
            Uop *uop = &next->rs[fu][i];
            if (!uop->valid)
            {
                continue;
            }
            for (int j = 0; j < 3; ++j)
            {
                Src *src = &uop->src[j];
                if (src->phys != NONE)
                {
                    src->ready = source_ready(next, src);
                }
            }
            if (uop->cc_src.phys != NONE)
            {
                uop->cc_src.ready = source_ready(next, &uop->cc_src);
            }
        }
    }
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
    // consume old FU latches and buses without erasing replacements produced this cycle
    cpu->next.fu_int = cpu->next.fu_lsu = cpu->next.fu_br = (Uop){0};
    cpu->next.fu_mul[0] = cpu->next.fu_mul[1] = (Uop){0};
    memset(cpu->next.bus, 0, sizeof(cpu->next.bus));
    cpu->next.redirect.valid = false;
    if (cpu_commit(cpu) != 0)
    {
        cpu->next = cpu->current;
        return -1;
    }
    FrontendEvents cycle_events = {0};
    FrontendEvents *events = &cycle_events;
    bool branch_was_taken = false;
    if (!cpu->next.halted)
    {
        cpu_deliver_results(cpu);
        cpu_select_and_issue(cpu);
        cpu_execute(cpu, events);
        branch_was_taken = cpu_resolve_branch(cpu, events);
        cpu_generate_address(cpu, events);
        cpu_access_memory(cpu);
        cpu_dispatch(cpu);
        cpu_decode(cpu);
        if (cpu_fetch(cpu) != 0)
        {
            cpu->next = cpu->current;
            return -1;
        }
        cpu_update_operand_readiness(cpu);
    }
    // record completed transitions only; failed steps retain the last cycle's events
    const CPUState *current = &cpu->current;
    const CPUState *next = &cpu->next;
    if (next->retired != current->retired)
    {
        events->committed_id = current->rob.entry[current->rob.head].id;
    }
    if (!next->halted)
    {
        events->issued_id[FU_INT] = next->fu_int.valid ? next->fu_int.id : 0;
        events->issued_id[FU_MUL] = next->fu_mul[0].valid ? next->fu_mul[0].id : 0;
        events->issued_id[FU_LSU] = next->fu_lsu.valid ? next->fu_lsu.id : 0;
        events->issued_id[FU_BR] = next->fu_br.valid ? next->fu_br.id : 0;
        memcpy(events->writeback, current->bus, sizeof(events->writeback));
        if (current->fu_br.valid && isa_is_cond_branch(current->fu_br.instruction.opcode))
        {
            events->resolved_branch_id = current->fu_br.id;
            events->branch_taken = branch_was_taken;
        }
    }
    if (next->rob.tail != current->rob.tail)
    {
        const ROBEntry *entry = &next->rob.entry[current->rob.tail];
        events->dispatched_id = entry->id;
        events->renamed = entry->arch_dest != NONE;
        events->architectural_destination = entry->arch_dest;
        events->physical_destination = entry->dest_phys;
    }
    else
    {
        events->dispatch_stall = cpu_dispatch_block_reason(cpu);
    }
    if (current->decode.valid && next->dispatch.valid
        && next->dispatch.id == current->decode.id)
    {
        events->decoded_id = current->decode.id;
    }
    if (next->next_instruction_id != current->next_instruction_id)
    {
        events->fetched = next->decode;
        if (isa_is_cond_branch(events->fetched.instruction.opcode))
        {
            int slot = btb_find(current->btb, events->fetched.pc);
            if (slot != NONE)
            {
                events->fetched_btb_slot = slot;
                events->fetched_btb = current->btb[slot];
            }
        }
    }
    events->stopped_fetch = events->decoded_id
                            && current->decode.instruction.opcode == OPCODE_HALT;
    cpu->last_events = cycle_events;
    // flush last, so the events still show what the wrong path did this cycle
    cpu_record_timeline(cpu);
    cpu_recover(cpu);
    cpu->next.clock = current->clock + 1;
    cpu->current = cpu->next;
    return cpu->current.halted ? 1 : 0;
}

typedef enum TraceMode { TRACE_OFF, TRACE_COMPACT, TRACE_DETAIL } TraceMode;

static int
step_with_trace(CPU *cpu, TraceMode trace)
{
    int previous_clock = cpu->current.clock;
    int result = cpu_step(cpu);
    if (cpu->current.clock != previous_clock)
    {
        cpu_chart_record(cpu);
        if (trace == TRACE_DETAIL)
        {
            cpu_pipeline_detail(cpu);
        }
        else if (trace == TRACE_COMPACT)
        {
            cpu_pipeline(cpu);
        }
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
    TraceMode trace = TRACE_OFF;

    puts("Commands: Initialize, SetMem <file>, ShowMem <address>,");
    puts("Simulate <cycles>, Single_step (or Enter), Display, q/Q");
    puts("Pipeline [detail], Trace on/detail/off (initially off), Show <name>");
    printf("Timeline (last %d cycles)\n", TIMELINE_CYCLES);
    puts("Export [name]: write the run so far as a pipeline trace, name.kanata (default trace.kanata)");
    puts("Show names: occupancy, free, rat, regs, lsq, btb, ras, bis");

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
            step_with_trace(cpu, trace);
        }
        else if (count == 1 && (strcmp(command, "q") == 0 || strcmp(command, "Q") == 0))
        {
            return;
        }
        else if (count == 1 && strcmp(command, "Initialize") == 0)
        {
            cpu_reset(cpu);
            cpu_chart_reset();
        }
        else if (count == 1 && strcmp(command, "Display") == 0)
        {
            cpu_display(cpu);
        }
        else if (count == 1 && strcmp(command, "Pipeline") == 0)
        {
            cpu_pipeline(cpu);
        }
        else if (count == 2 && strcmp(command, "Pipeline") == 0 && strcmp(argument, "detail") == 0)
        {
            cpu_pipeline_detail(cpu);
        }
        else if (count == 1 && strcmp(command, "Timeline") == 0)
        {
            cpu_timeline(cpu);
        }
        else if ((count == 1 || count == 2) && strcmp(command, "Export") == 0)
        {
            // no name means trace.kanata, and a name without an extension gets .kanata
            char path[160];
            if (count == 1)
            {
                strcpy(path, "trace.kanata");
            }
            else
            {
                const char *base = strrchr(argument, '/');
                base = base ? base + 1 : argument;
                if (strchr(base, '.') == NULL)
                {
                    snprintf(path, sizeof(path), "%s.kanata", argument);
                }
                else
                {
                    snprintf(path, sizeof(path), "%s", argument);
                }
            }

            if (cpu->current.clock == 0)
            {
                puts("Nothing has run yet.");
            }
            else if (cpu_kanata(cpu, path))
            {
                printf("Wrote %s.\n", path);
            }
            else
            {
                printf("Cannot write %s.\n", path);
            }
        }
        else if (count == 2 && strcmp(command, "Show") == 0)
        {
            cpu_show(cpu, argument);
        }
        else if (count == 2 && strcmp(command, "Trace") == 0)
        {
            if (strcmp(argument, "on") == 0 || strcmp(argument, "off") == 0)
            {
                trace = strcmp(argument, "on") == 0 ? TRACE_COMPACT : TRACE_OFF;
                printf("Trace %s.\n", argument);
            }
            else if (strcmp(argument, "detail") == 0)
            {
                trace = TRACE_DETAIL;
                printf("Trace %s.\n", argument);
            }
            else
            {
                puts("Use Trace on, Trace detail, or Trace off.");
            }
        }
        else if (count == 1 && strcmp(command, "Single_step") == 0)
        {
            step_with_trace(cpu, trace);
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
            int start = cpu->current.clock;
            int result = 0;
            for (int i = 0; i < cycles; ++i)
            {
                result = step_with_trace(cpu, trace);
                if (result != 0)
                {
                    break;
                }
            }
            int elapsed = cpu->current.clock - start;
            const char *status = cpu->current.halted ? " (halted)" : result < 0 ? " (error)" : "";
            printf("Advanced %d cycle%s; total %d%s.\n",
                   elapsed, elapsed == 1 ? "" : "s", cpu->current.clock, status);
        }
        else
        {
            puts("Unknown command or invalid arguments.");
        }
    }
}
