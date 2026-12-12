#ifndef ISA_H
#define ISA_H

#include <stdbool.h>

#include "instruction.h"

typedef enum FuKind { FU_INT, FU_MUL, FU_LSU, FU_BR, NUM_FUS } FuKind;

#define FU_NONE (-1) // HALT and NOP complete at dispatch

int isa_fu(int opcode);
bool isa_has_dest(int opcode);
bool isa_sets_cc(int opcode);
bool isa_is_cond_branch(int opcode);

#endif
