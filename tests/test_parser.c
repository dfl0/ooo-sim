#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "instruction.h"

int
main(int argc, char **argv)
{
    assert(argc == 2);
    int size = 0;
    Instruction *code = create_code_memory(argv[1], &size);
    assert(code != NULL && size == 10);

    assert(code[0].opcode == OPCODE_ADD);
    assert(code[0].rd == 1 && code[0].rs1 == 2 && code[0].rs2 == 3);

    // LDR Rd, Rbase, Roffset (register offset, as in Project 1)
    assert(code[1].opcode == OPCODE_LDR);
    assert(code[1].rd == 4 && code[1].rs1 == 5 && code[1].rs2 == 6);

    // STR Rvalue, Rbase, Roffset: three sources, no destination
    assert(code[2].opcode == OPCODE_STR);
    assert(code[2].rs1 == 7 && code[2].rs2 == 8 && code[2].rs3 == 9);
    assert(code[2].rd == 0);

    assert(code[3].opcode == OPCODE_BNN && code[3].imm == -8);
    assert(code[4].opcode == OPCODE_BNP && code[4].imm == 12);

    assert(code[5].opcode == OPCODE_STORE);
    assert(code[5].rs1 == 10 && code[5].rs2 == 11 && code[5].imm == 4);
    assert(code[6].opcode == OPCODE_LOAD);
    assert(code[6].rd == 12 && code[6].rs1 == 13 && code[6].imm == -4);

    assert(code[7].opcode == OPCODE_BZ && code[7].imm == 4);
    assert(code[8].opcode == OPCODE_RET && code[8].rs1 == 14);
    assert(code[9].opcode == OPCODE_HALT);

    for (int i = 0; i < size; ++i)
    {
        assert(i == 2 || code[i].rs3 == 0);
    }
    free(code);
    return 0;
}
