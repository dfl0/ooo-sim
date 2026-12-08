/*
 * file_parser.c
 * Contains functions to parse input file and create code memory, you can edit
 * this file to add new instructions
 *
 * Author:
 * Copyright (c) 2020, Gaurav Kothari (gkothar1@binghamton.edu)
 * State University of New York at Binghamton
 */
#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "instruction.h"

/*
 * This function is related to parsing input file
 *
 * Note : You are not supposed to edit this function
 */
static int
get_num_from_string(const char *buffer)
{
    char str[16];
    int i, j = 0;

    for (i = 1; buffer[i] != '\0'; ++i)
    {
        str[j] = buffer[i];
        j++;
    }
    str[j] = '\0';

    return atoi(str);
}

/*
 * This function sets the numeric opcode to an instruction based on string value
 *
 * Note : you can edit this function to add new instructions
 */
static int
set_opcode_str(const char *opcode_str)
{
    if (strcmp(opcode_str, "ADD") == 0)
    {
        return OPCODE_ADD;
    }

    if (strcmp(opcode_str, "SUB") == 0)
    {
        return OPCODE_SUB;
    }

    if (strcmp(opcode_str, "MUL") == 0)
    {
        return OPCODE_MUL;
    }

    if (strcmp(opcode_str, "DIV") == 0)
    {
        return OPCODE_DIV;
    }

    if (strcmp(opcode_str, "AND") == 0)
    {
        return OPCODE_AND;
    }

    if (strcmp(opcode_str, "OR") == 0)
    {
        return OPCODE_OR;
    }

    if (strcmp(opcode_str, "XOR") == 0)
    {
        return OPCODE_XOR;
    }

    if (strcmp(opcode_str, "MOVC") == 0)
    {
        return OPCODE_MOVC;
    }

    if (strcmp(opcode_str, "LOAD") == 0)
    {
        return OPCODE_LOAD;
    }

    if (strcmp(opcode_str, "STORE") == 0)
    {
        return OPCODE_STORE;
    }

    if (strcmp(opcode_str, "BZ") == 0)
    {
        return OPCODE_BZ;
    }

    if (strcmp(opcode_str, "BNZ") == 0)
    {
        return OPCODE_BNZ;
    }

    if (strcmp(opcode_str, "HALT") == 0)
    {
        return OPCODE_HALT;
    }

    if (strcmp(opcode_str, "ADDL") == 0)
    {
        return OPCODE_ADDL;
    }

    if (strcmp(opcode_str, "SUBL") == 0)
    {
        return OPCODE_SUBL;
    }

    if (strcmp(opcode_str, "CML") == 0)
    {
        return OPCODE_CML;
    }

    if (strcmp(opcode_str, "CMP") == 0)
    {
        return OPCODE_CMP;
    }

    if (strcmp(opcode_str, "BLE") == 0)
    {
        return OPCODE_BLE;
    }

    if (strcmp(opcode_str, "BN") == 0)
    {
        return OPCODE_BN;
    }

    if (strcmp(opcode_str, "BP") == 0)
    {
        return OPCODE_BP;
    }

    if (strcmp(opcode_str, "JUMP") == 0)
    {
        return OPCODE_JUMP;
    }

    if (strcmp(opcode_str, "JALR") == 0)
    {
        return OPCODE_JALR;
    }

    if (strcmp(opcode_str, "NOP") == 0)
    {
        return OPCODE_NOP;
    }

    if (strcmp(opcode_str, "RET") == 0)
    {
        return OPCODE_RET;
    }

    if (strcmp(opcode_str, "BNN") == 0)
    {
        return OPCODE_BNN;
    }

    if (strcmp(opcode_str, "BNP") == 0)
    {
        return OPCODE_BNP;
    }

    if (strcmp(opcode_str, "LDR") == 0)
    {
        return OPCODE_LDR;
    }

    if (strcmp(opcode_str, "STR") == 0)
    {
        return OPCODE_STR;
    }

    fprintf(stderr, "CPU_Error: Unknown opcode: %s\n", opcode_str);
    exit(EXIT_FAILURE);
}

static void
validate_operand(const char *token, char prefix)
{
    const char *digits = token + 1;
    if (prefix == '#' && (*digits == '+' || *digits == '-'))
    {
        digits++;
    }

    char *end;
    errno = 0;
    long value = strtol(token + 1, &end, 10);
    if (token[0] != prefix || *digits < '0' || *digits > '9'
        || *end != '\0' || errno == ERANGE
        || (prefix == 'R' && (value < 0 || value >= REG_FILE_SIZE))
        || (prefix == '#' && (value < INT32_MIN || value > INT32_MAX)))
    {
        fprintf(stderr, "CPU_Error: Invalid %s: %s\n",
                prefix == 'R' ? "register" : "literal", token);
        exit(EXIT_FAILURE);
    }
}

/*
 * This function is related to parsing input file
 *
 * Note : you can edit this function to add new instructions
 */
static void
create_instruction(Instruction *ins, char *buffer)
{
    int token_num = 0;
    char *tokens[3];
    char *opcode = strtok(buffer, " \t\r\n");
    if (!opcode || strlen(opcode) >= sizeof(ins->opcode_str))
    {
        fprintf(stderr, "CPU_Error: Missing or oversized opcode\n");
        exit(EXIT_FAILURE);
    }

    char *token = strtok(NULL, "");
    while (token && *token)
    {
        char *comma = strchr(token, ',');
        if (comma)
        {
            *comma = '\0';
        }
        while (isspace((unsigned char)*token))
        {
            token++;
        }
        char *end = token + strlen(token);
        while (end > token && isspace((unsigned char)end[-1]))
        {
            *--end = '\0';
        }
        if (!*token && !comma && token_num == 0)
        {
            break;
        }
        if (!*token || token_num == 3 || strlen(token) > 16)
        {
            fprintf(stderr, "CPU_Error: Empty, extra, or oversized operand for %s\n", opcode);
            exit(EXIT_FAILURE);
        }
        tokens[token_num++] = token;
        if (!comma)
        {
            break;
        }
        token = comma + 1;
        if (!*token)
        {
            fprintf(stderr, "CPU_Error: Missing operand after comma for %s\n", opcode);
            exit(EXIT_FAILURE);
        }
    }

    *ins = (Instruction){0};
    strcpy(ins->opcode_str, opcode);
    ins->opcode = set_opcode_str(opcode);

    const char *format = "RRR";
    switch (ins->opcode)
    {
        case OPCODE_RET:
            format = "R";
            break;
        case OPCODE_MOVC:
        case OPCODE_CML:
        case OPCODE_JUMP:
            format = "R#";
            break;
        case OPCODE_CMP:
            format = "RR";
            break;
        case OPCODE_LOAD:
        case OPCODE_STORE:
        case OPCODE_ADDL:
        case OPCODE_SUBL:
        case OPCODE_JALR:
            format = "RR#";
            break;
        case OPCODE_BZ:
        case OPCODE_BNZ:
        case OPCODE_BLE:
        case OPCODE_BN:
        case OPCODE_BNN:
        case OPCODE_BP:
        case OPCODE_BNP:
            format = "#";
            break;
        case OPCODE_NOP:
        case OPCODE_HALT:
            format = "";
            break;
    }
    if (token_num != (int)strlen(format))
    {
        fprintf(stderr, "CPU_Error: Wrong operand count for %s\n", opcode);
        exit(EXIT_FAILURE);
    }
    for (int i = 0; i < token_num; ++i)
    {
        validate_operand(tokens[i], format[i]);
    }

    switch (ins->opcode)
    {
        case OPCODE_RET:
        {
            ins->rs1 = get_num_from_string(tokens[0]);
            break;
        }
        case OPCODE_ADD:
        case OPCODE_SUB:
        case OPCODE_MUL:
        case OPCODE_DIV:
        case OPCODE_AND:
        case OPCODE_OR:
        case OPCODE_XOR:
        case OPCODE_LDR:
        {
            ins->rd = get_num_from_string(tokens[0]);
            ins->rs1 = get_num_from_string(tokens[1]);
            ins->rs2 = get_num_from_string(tokens[2]);
            break;
        }

        case OPCODE_MOVC:
        {
            ins->rd = get_num_from_string(tokens[0]);
            ins->imm = get_num_from_string(tokens[1]);
            break;
        }

        case OPCODE_LOAD:
        case OPCODE_ADDL:
        case OPCODE_SUBL:
        case OPCODE_JALR:
        {
            ins->rd = get_num_from_string(tokens[0]);
            ins->rs1 = get_num_from_string(tokens[1]);
            ins->imm = get_num_from_string(tokens[2]);
            break;
        }

        case OPCODE_CML:
        case OPCODE_JUMP:
        {
            ins->rs1 = get_num_from_string(tokens[0]);
            ins->imm = get_num_from_string(tokens[1]);
            break;
        }

        case OPCODE_CMP:
        {
            ins->rs1 = get_num_from_string(tokens[0]);
            ins->rs2 = get_num_from_string(tokens[1]);
            break;
        }

        case OPCODE_STORE:
        {
            ins->rs1 = get_num_from_string(tokens[0]);
            ins->rs2 = get_num_from_string(tokens[1]);
            ins->imm = get_num_from_string(tokens[2]);
            break;
        }

        case OPCODE_STR:
        {
            ins->rs1 = get_num_from_string(tokens[0]);
            ins->rs2 = get_num_from_string(tokens[1]);
            ins->rs3 = get_num_from_string(tokens[2]);
            break;
        }

        case OPCODE_BZ:
        case OPCODE_BNZ:
        case OPCODE_BLE:
        case OPCODE_BN:
        case OPCODE_BNN:
        case OPCODE_BP:
        case OPCODE_BNP:
        {
            ins->imm = get_num_from_string(tokens[0]);
            break;
        }
        case OPCODE_NOP:
        case OPCODE_HALT:
            break;
    }
}

/*
 * This function is related to parsing input file
 *
 * Note : You are not supposed to edit this function
 */
Instruction *
create_code_memory(const char *filename, int *size)
{
    FILE *fp;
    ssize_t nread;
    size_t len = 0;
    char *line = NULL;
    int code_memory_size = 0;
    int current_instruction = 0;
    Instruction *code_memory;

    if (!filename)
    {
        return NULL;
    }

    fp = fopen(filename, "r");
    if (!fp)
    {
        return NULL;
    }

    while ((nread = getline(&line, &len, fp)) != -1)
    {
        code_memory_size++;
    }
    *size = code_memory_size;
    if (!code_memory_size)
    {
        fclose(fp);
        return NULL;
    }

    code_memory = calloc(code_memory_size, sizeof(Instruction));
    if (!code_memory)
    {
        fclose(fp);
        return NULL;
    }

    rewind(fp);
    while ((nread = getline(&line, &len, fp)) != -1)
    {
        create_instruction(&code_memory[current_instruction], line);
        current_instruction++;
    }

    free(line);
    fclose(fp);
    return code_memory;
}
