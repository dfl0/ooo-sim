#include "isa.h"

int
isa_fu(int opcode)
{
    switch (opcode)
    {
        case OPCODE_ADD:
        case OPCODE_SUB:
        case OPCODE_AND:
        case OPCODE_OR:
        case OPCODE_XOR:
        case OPCODE_MOVC:
        case OPCODE_ADDL:
        case OPCODE_SUBL:
        case OPCODE_CMP:
        case OPCODE_CML:
            return FU_INT;
        case OPCODE_MUL:
            return FU_MUL;
        case OPCODE_LOAD:
        case OPCODE_STORE:
        case OPCODE_LDR:
        case OPCODE_STR:
            return FU_LSU;
        case OPCODE_BZ:
        case OPCODE_BNZ:
        case OPCODE_BLE:
        case OPCODE_BN:
        case OPCODE_BNN:
        case OPCODE_BP:
        case OPCODE_BNP:
        case OPCODE_JUMP:
        case OPCODE_JALR:
        case OPCODE_RET:
            return FU_BR;
        default:
            return FU_NONE;
    }
}

bool
isa_has_dest(int opcode)
{
    switch (opcode)
    {
        case OPCODE_ADD:
        case OPCODE_SUB:
        case OPCODE_MUL:
        case OPCODE_AND:
        case OPCODE_OR:
        case OPCODE_XOR:
        case OPCODE_MOVC:
        case OPCODE_LOAD:
        case OPCODE_LDR:
        case OPCODE_ADDL:
        case OPCODE_SUBL:
        case OPCODE_JALR:
            return true;
        default:
            return false;
    }
}

bool
isa_sets_cc(int opcode)
{
    switch (opcode)
    {
        case OPCODE_ADD:
        case OPCODE_SUB:
        case OPCODE_MUL:
        case OPCODE_AND:
        case OPCODE_OR:
        case OPCODE_XOR:
        case OPCODE_ADDL:
        case OPCODE_SUBL:
        case OPCODE_CMP:
        case OPCODE_CML:
            return true;
        default:
            return false;
    }
}

bool
isa_is_cond_branch(int opcode)
{
    switch (opcode)
    {
        case OPCODE_BZ:
        case OPCODE_BNZ:
        case OPCODE_BLE:
        case OPCODE_BN:
        case OPCODE_BNN:
        case OPCODE_BP:
        case OPCODE_BNP:
            return true;
        default:
            return false;
    }
}
