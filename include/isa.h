#ifndef MVM32_ISA_H
#define MVM32_ISA_H

#include <stdbool.h>
#include <stdint.h>

// MVM-32 Fixed 32-bit Instruction Format:
//   Bits 31-27 (5 bits): Opcode
//   Bits 26-24 (3 bits): Rd   (Destination register, R0-R7)
//   Bits 23-21 (3 bits): Rs1  (Source register 1, R0-R7)
//   Bits 20-18 (3 bits): Rs2  (Source register 2, R0-R7)
//   Bits 17-0 (18 bits): Imm  (Signed 18-bit immediate/offset: -131072..131071)

#define ISA_NUM_REGISTERS 8

#define ISA_OPCODE_SHIFT 27U
#define ISA_RD_SHIFT     24U
#define ISA_RS1_SHIFT    21U
#define ISA_RS2_SHIFT    18U
#define ISA_IMM_SHIFT    0U

#define ISA_OPCODE_MASK  0x1FU
#define ISA_REG_MASK     0x07U
#define ISA_IMM_MASK     0x3FFFFU

#define ISA_IMM_MIN      (-131072)
#define ISA_IMM_MAX      131071

typedef enum
{
    // Data movement
    OP_NOP   = 0x00,
    OP_HALT  = 0x01,
    OP_MOV   = 0x02,
    OP_LI    = 0x03,

    // Arithmetic
    OP_ADD   = 0x04,
    OP_ADDI  = 0x05,
    OP_SUB   = 0x06,
    OP_MUL   = 0x07,
    OP_DIV   = 0x08,

    // Logical
    OP_AND   = 0x09,
    OP_OR    = 0x0A,
    OP_XOR   = 0x0B,
    OP_NOT   = 0x0C,
    OP_SHL   = 0x0D,
    OP_SHR   = 0x0E,

    // Memory
    OP_LD    = 0x0F,
    OP_ST    = 0x10,

    // Control flow
    OP_JMP   = 0x11,
    OP_BEQ   = 0x12,
    OP_BNE   = 0x13,
    OP_BLT   = 0x14,
    OP_BGT   = 0x15,

    // Stack
    OP_PUSH  = 0x16,
    OP_POP   = 0x17,

    // Memory allocation
    OP_ALLOC = 0x18,
    OP_FREE  = 0x19,

    // Output
    OP_OUT   = 0x1A,

    OP_COUNT = 0x1B
} isa_opcode_t;

typedef struct
{
    uint8_t opcode;
    uint8_t rd;
    uint8_t rs1;
    uint8_t rs2;
    int32_t imm;
} isa_instruction_t;

uint32_t isa_encode(uint8_t opcode, uint8_t rd, uint8_t rs1, uint8_t rs2, int32_t imm);
void isa_decode(uint32_t raw, isa_instruction_t *out);
bool isa_validate(const isa_instruction_t *inst);
const char *isa_opcode_name(uint8_t opcode);

#endif // MVM32_ISA_H
