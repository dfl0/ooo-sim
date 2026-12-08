/*
 * Instruction definitions adapted from the Project 1 APEX simulator.
 * Copyright (c) 2020, Gaurav Kothari (gkothar1@binghamton.edu)
 * State University of New York at Binghamton
 */
#ifndef INSTRUCTION_H
#define INSTRUCTION_H

#include <limits.h>

_Static_assert(CHAR_BIT == 8 && sizeof(int) == 4
               && INT_MAX == 2147483647 && INT_MIN == (-2147483647 - 1),
               "CPU requires 32-bit signed int values");

#define REG_FILE_SIZE 32

#define OPCODE_ADD 0x0
#define OPCODE_SUB 0x1
#define OPCODE_MUL 0x2
#define OPCODE_DIV 0x3
#define OPCODE_AND 0x4
#define OPCODE_OR 0x5
#define OPCODE_XOR 0x6
#define OPCODE_MOVC 0x7
#define OPCODE_LOAD 0x8
#define OPCODE_STORE 0x9
#define OPCODE_BZ 0xa
#define OPCODE_BNZ 0xb
#define OPCODE_HALT 0xc
#define OPCODE_ADDL 0xd
#define OPCODE_SUBL 0xe
#define OPCODE_CML 0xf
#define OPCODE_CMP 0x10
#define OPCODE_BLE 0x11
#define OPCODE_BN 0x12
#define OPCODE_BP 0x13
#define OPCODE_JUMP 0x14
#define OPCODE_JALR 0x15
#define OPCODE_NOP 0x16
#define OPCODE_RET 0x17
#define OPCODE_BNN 0x18
#define OPCODE_BNP 0x19
#define OPCODE_LDR 0x1a
#define OPCODE_STR 0x1b

typedef struct Instruction
{
    char opcode_str[128];
    int opcode;
    int rd;
    int rs1;
    int rs2;
    int rs3;
    int imm;
} Instruction;

/* caller owns the returned array; invalid assembly terminates the process */
Instruction *create_code_memory(const char *filename, int *size);

#endif
