#include "isa.h"

static const char *const OPCODE_NAMES[OP_COUNT] =
{
    [OP_NOP]   = "NOP",
    [OP_HALT]  = "HALT",
    [OP_MOV]   = "MOV",
    [OP_LI]    = "LI",
    [OP_ADD]   = "ADD",
    [OP_ADDI]  = "ADDI",
    [OP_SUB]   = "SUB",
    [OP_MUL]   = "MUL",
    [OP_DIV]   = "DIV",
    [OP_AND]   = "AND",
    [OP_OR]    = "OR",
    [OP_XOR]   = "XOR",
    [OP_NOT]   = "NOT",
    [OP_SHL]   = "SHL",
    [OP_SHR]   = "SHR",
    [OP_LD]    = "LD",
    [OP_ST]    = "ST",
    [OP_JMP]   = "JMP",
    [OP_BEQ]   = "BEQ",
    [OP_BNE]   = "BNE",
    [OP_BLT]   = "BLT",
    [OP_BGT]   = "BGT",
    [OP_PUSH]  = "PUSH",
    [OP_POP]   = "POP",
    [OP_ALLOC] = "ALLOC",
    [OP_FREE]  = "FREE",
    [OP_OUT]   = "OUT"
};

#pragma region Encoding and Decoding
uint32_t isa_encode(uint8_t opcode, uint8_t rd, uint8_t rs1, uint8_t rs2, int32_t imm)
{
    uint32_t uOp  = ((uint32_t)opcode & ISA_OPCODE_MASK) << ISA_OPCODE_SHIFT;
    uint32_t uRd  = ((uint32_t)rd     & ISA_REG_MASK)    << ISA_RD_SHIFT;
    uint32_t uRs1 = ((uint32_t)rs1    & ISA_REG_MASK)    << ISA_RS1_SHIFT;
    uint32_t uRs2 = ((uint32_t)rs2    & ISA_REG_MASK)    << ISA_RS2_SHIFT;
    uint32_t uImm = ((uint32_t)imm    & ISA_IMM_MASK)    << ISA_IMM_SHIFT;

    return uOp | uRd | uRs1 | uRs2 | uImm;
}

void isa_decode(uint32_t raw, isa_instruction_t *out)
{
    out->opcode = (uint8_t)((raw >> ISA_OPCODE_SHIFT) & ISA_OPCODE_MASK);
    out->rd     = (uint8_t)((raw >> ISA_RD_SHIFT)     & ISA_REG_MASK);
    out->rs1    = (uint8_t)((raw >> ISA_RS1_SHIFT)    & ISA_REG_MASK);
    out->rs2    = (uint8_t)((raw >> ISA_RS2_SHIFT)    & ISA_REG_MASK);

    uint32_t rawImm = (raw >> ISA_IMM_SHIFT) & ISA_IMM_MASK;
    // Sign-extend 18-bit immediate from bit 17
    if (rawImm & (1U << 17))
    {
        rawImm |= ~ISA_IMM_MASK;
    }
    out->imm = (int32_t)rawImm;
}
#pragma endregion

#pragma region Validation and Lookup
bool isa_validate(const isa_instruction_t *inst)
{
    if (inst->opcode >= OP_COUNT)
    {
        return false;
    }
    if (inst->rd >= ISA_NUM_REGISTERS ||
        inst->rs1 >= ISA_NUM_REGISTERS ||
        inst->rs2 >= ISA_NUM_REGISTERS)
    {
        return false;
    }

    switch ((isa_opcode_t)inst->opcode)
    {
    case OP_NOP:
    case OP_HALT:
        return inst->rd == 0 && inst->rs1 == 0 && inst->rs2 == 0 && inst->imm == 0;

    case OP_MOV:
    case OP_NOT:
    case OP_ALLOC:
        return inst->rs2 == 0 && inst->imm == 0;

    case OP_LI:
        return inst->rs1 == 0 && inst->rs2 == 0;

    case OP_ADD:
    case OP_SUB:
    case OP_MUL:
    case OP_DIV:
    case OP_AND:
    case OP_OR:
    case OP_XOR:
        return inst->imm == 0;

    case OP_ADDI:
    case OP_SHL:
    case OP_SHR:
    case OP_LD:
        return inst->rs2 == 0;

    case OP_ST:
    case OP_BEQ:
    case OP_BNE:
    case OP_BLT:
    case OP_BGT:
        return inst->rd == 0;

    case OP_JMP:
        return inst->rd == 0 && inst->rs1 == 0 && inst->rs2 == 0;

    case OP_PUSH:
    case OP_FREE:
    case OP_OUT:
        return inst->rd == 0 && inst->rs2 == 0 && inst->imm == 0;

    case OP_POP:
        return inst->rs1 == 0 && inst->rs2 == 0 && inst->imm == 0;

    default:
        return false;
    }
}

const char *isa_opcode_name(uint8_t opcode)
{
    if (opcode >= OP_COUNT)
    {
        return "INVALID";
    }
    return OPCODE_NAMES[opcode];
}
#pragma endregion
