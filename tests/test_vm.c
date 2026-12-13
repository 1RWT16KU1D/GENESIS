#include "isa.h"
#include "vm.h"

#include <stdio.h>
#include <stdlib.h>

static int testsRun = 0;
static int testsFailed = 0;

#define ASSERT_EQ_INT(expected, actual, msg) do { \
    int _exp = (expected); \
    int _act = (actual); \
    if (_exp != _act) \
    { \
        fprintf(stderr, "FAIL: %s (expected=%d, actual=%d)\n", (msg), _exp, _act); \
        return false; \
    } \
} while (0)

#define ASSERT_EQ_U32(expected, actual, msg) do { \
    uint32_t _exp = (expected); \
    uint32_t _act = (actual); \
    if (_exp != _act) \
    { \
        fprintf(stderr, "FAIL: %s (expected=0x%08X, actual=0x%08X)\n", (msg), _exp, _act); \
        return false; \
    } \
} while (0)

#define RUN_TEST(fn) do { \
    testsRun++; \
    if ((fn)()) \
    { \
        printf("PASS: %s\n", #fn); \
    } \
    else \
    { \
        testsFailed++; \
    } \
} while (0)

#pragma region ISA and Arithmetic Tests
static bool testIsaEncodeDecode(void)
{
    uint32_t raw = isa_encode(OP_LI, 3, 0, 0, -131072);
    isa_instruction_t inst;
    isa_decode(raw, &inst);

    ASSERT_EQ_INT(OP_LI, inst.opcode, "opcode should be OP_LI");
    ASSERT_EQ_INT(3, inst.rd, "rd should be 3");
    ASSERT_EQ_INT(0, inst.rs1, "rs1 should be 0");
    ASSERT_EQ_INT(0, inst.rs2, "rs2 should be 0");
    ASSERT_EQ_INT(-131072, inst.imm, "imm should sign-extend -131072");

    raw = isa_encode(OP_ADD, 7, 5, 6, 0);
    isa_decode(raw, &inst);
    ASSERT_EQ_INT(OP_ADD, inst.opcode, "opcode should be OP_ADD");
    ASSERT_EQ_INT(7, inst.rd, "rd should be 7");
    ASSERT_EQ_INT(5, inst.rs1, "rs1 should be 5");
    ASSERT_EQ_INT(6, inst.rs2, "rs2 should be 6");
    ASSERT_EQ_INT(0, inst.imm, "imm should be 0");

    return true;
}

static bool testPhase1AddProgram(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 10),
        isa_encode(OP_LI,   1, 0, 0, 20),
        isa_encode(OP_ADD,  2, 0, 1, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    vm_error_t err = vm_run(&vm);

    ASSERT_EQ_INT(VM_OK, err, "program should finish with VM_OK");
    ASSERT_EQ_U32(30U, vm.regs[2], "R2 should equal 30");
    ASSERT_EQ_INT(0, vm.flags.zero ? 1 : 0, "Z flag should be 0");
    ASSERT_EQ_INT(0, vm.flags.negative ? 1 : 0, "N flag should be 0");
    ASSERT_EQ_INT(1, vm.halted ? 1 : 0, "VM should be halted");

    vm_destroy(&vm);
    return true;
}

static bool testAddFlagsZeroAndNegative(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 5),
        isa_encode(OP_LI,   1, 0, 0, -5),
        isa_encode(OP_ADD,  2, 0, 1, 0),
        isa_encode(OP_LI,   3, 0, 0, -10),
        isa_encode(OP_ADD,  4, 0, 3, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));

    vm_step(&vm);
    vm_step(&vm);
    vm_step(&vm);
    ASSERT_EQ_U32(0U, vm.regs[2], "5 + (-5) == 0");
    ASSERT_EQ_INT(1, vm.flags.zero ? 1 : 0, "Z flag should be 1");
    ASSERT_EQ_INT(0, vm.flags.negative ? 1 : 0, "N flag should be 0");

    vm_error_t err = vm_run(&vm);
    ASSERT_EQ_INT(VM_OK, err, "program should finish with VM_OK");
    ASSERT_EQ_INT(-5, (int32_t)vm.regs[4], "5 + (-10) == -5");
    ASSERT_EQ_INT(0, vm.flags.zero ? 1 : 0, "Z flag should be 0");
    ASSERT_EQ_INT(1, vm.flags.negative ? 1 : 0, "N flag should be 1");

    vm_destroy(&vm);
    return true;
}

static bool testInvalidOpcodeAndNoHalt(void)
{
    uint32_t badOp[] =
    {
        isa_encode(0x1F, 0, 0, 0, 0)
    };
    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, badOp, 1);
    vm_error_t err = vm_run(&vm);
    ASSERT_EQ_INT(VM_ERR_INVALID_OPCODE, err, "0x1F should produce VM_ERR_INVALID_OPCODE");
    vm_destroy(&vm);

    uint32_t noHalt[] =
    {
        isa_encode(OP_NOP, 0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, noHalt, 1);
    err = vm_run(&vm);
    ASSERT_EQ_INT(VM_ERR_NO_HALT, err, "program without HALT should produce VM_ERR_NO_HALT");
    vm_destroy(&vm);

    return true;
}

static bool testMovAndFlagsPreservation(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, -42),
        isa_encode(OP_ADD,  1, 0, 1, 0),
        isa_encode(OP_LI,   2, 0, 0, 77),
        isa_encode(OP_MOV,  3, 2, 0, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    vm_error_t err = vm_run(&vm);

    ASSERT_EQ_INT(VM_OK, err, "MOV program should finish with VM_OK");
    ASSERT_EQ_U32(77U, vm.regs[3], "R3 should equal 77");
    ASSERT_EQ_INT(0, vm.flags.zero ? 1 : 0, "Z flag should remain 0 after MOV");
    ASSERT_EQ_INT(1, vm.flags.negative ? 1 : 0, "N flag should remain 1 after MOV");

    vm_destroy(&vm);
    return true;
}

static bool testArithmeticAddiSubMul(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 100),
        isa_encode(OP_ADDI, 1, 0, 0, -25),
        isa_encode(OP_SUB,  2, 1, 0, 0),
        isa_encode(OP_LI,   3, 0, 0, 100000),
        isa_encode(OP_MUL,  4, 3, 3, 0),
        isa_encode(OP_LI,   5, 0, 0, -1),
        isa_encode(OP_ADDI, 6, 5, 0, 1),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    vm_error_t err = vm_run(&vm);

    ASSERT_EQ_INT(VM_OK, err, "arithmetic program should finish with VM_OK");
    ASSERT_EQ_INT(75, (int32_t)vm.regs[1], "ADDI: 100 + (-25) == 75");
    ASSERT_EQ_INT(-25, (int32_t)vm.regs[2], "SUB: 75 - 100 == -25");
    ASSERT_EQ_U32(1410065408U, vm.regs[4], "MUL: 100000 * 100000 mod 2^32");
    ASSERT_EQ_U32(0U, vm.regs[6], "ADDI wrap: -1 + 1 == 0");
    ASSERT_EQ_INT(1, vm.flags.zero ? 1 : 0, "Z flag should be 1");
    ASSERT_EQ_INT(0, vm.flags.negative ? 1 : 0, "N flag should be 0");

    vm_destroy(&vm);
    return true;
}

static bool testDivAndDivByZero(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, -23),
        isa_encode(OP_LI,   1, 0, 0, 5),
        isa_encode(OP_DIV,  2, 0, 1, 0),
        isa_encode(OP_LI,   3, 0, 0, -4),
        isa_encode(OP_DIV,  4, 0, 3, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    vm_error_t err = vm_run(&vm);

    ASSERT_EQ_INT(VM_OK, err, "DIV program should finish with VM_OK");
    ASSERT_EQ_INT(-4, (int32_t)vm.regs[2], "DIV: -23 / 5 == -4");
    ASSERT_EQ_INT(5, (int32_t)vm.regs[4], "DIV: -23 / -4 == 5");
    ASSERT_EQ_INT(0, vm.flags.zero ? 1 : 0, "Z flag should be 0");
    ASSERT_EQ_INT(0, vm.flags.negative ? 1 : 0, "N flag should be 0");
    vm_destroy(&vm);

    uint32_t divZero[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 10),
        isa_encode(OP_LI,   1, 0, 0, 0),
        isa_encode(OP_DIV,  2, 0, 1, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, divZero, sizeof(divZero) / sizeof(divZero[0]));
    err = vm_run(&vm);
    ASSERT_EQ_INT(VM_ERR_DIV_BY_ZERO, err, "DIV by 0 should produce VM_ERR_DIV_BY_ZERO");
    vm_destroy(&vm);

    return true;
}

static bool testLogicalAndOrXorNot(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 0x0F0F),
        isa_encode(OP_LI,   1, 0, 0, 0x00FF),
        isa_encode(OP_AND,  2, 0, 1, 0),
        isa_encode(OP_OR,   3, 0, 1, 0),
        isa_encode(OP_XOR,  4, 0, 1, 0),
        isa_encode(OP_NOT,  5, 2, 0, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    vm_error_t err = vm_run(&vm);

    ASSERT_EQ_INT(VM_OK, err, "logical program should finish with VM_OK");
    ASSERT_EQ_U32(0x0000000FU, vm.regs[2], "AND result");
    ASSERT_EQ_U32(0x00000FFFU, vm.regs[3], "OR result");
    ASSERT_EQ_U32(0x00000FF0U, vm.regs[4], "XOR result");
    ASSERT_EQ_U32(0xFFFFFFF0U, vm.regs[5], "NOT result");
    ASSERT_EQ_INT(0, vm.flags.zero ? 1 : 0, "Z flag should be 0");
    ASSERT_EQ_INT(1, vm.flags.negative ? 1 : 0, "N flag should be 1");

    vm_destroy(&vm);
    return true;
}

static bool testShiftsAndValidation(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 1),
        isa_encode(OP_SHL,  1, 0, 0, 31),
        isa_encode(OP_SHR,  2, 1, 0, 4),
        isa_encode(OP_SHR,  3, 0, 0, 1),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    vm_error_t err = vm_run(&vm);

    ASSERT_EQ_INT(VM_OK, err, "shift program should finish with VM_OK");
    ASSERT_EQ_U32(0x80000000U, vm.regs[1], "SHL 1 << 31");
    ASSERT_EQ_U32(0x08000000U, vm.regs[2], "SHR logical 0x80000000 >> 4");
    ASSERT_EQ_U32(0U, vm.regs[3], "SHR 1 >> 1 == 0");
    ASSERT_EQ_INT(1, vm.flags.zero ? 1 : 0, "Z flag should be 1");
    ASSERT_EQ_INT(0, vm.flags.negative ? 1 : 0, "N flag should be 0");
    vm_destroy(&vm);

    uint32_t badShiftHi[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 1),
        isa_encode(OP_SHL,  1, 0, 0, 32),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, badShiftHi, 3);
    err = vm_run(&vm);
    ASSERT_EQ_INT(VM_ERR_INVALID_SHIFT, err, "SHL 32 should produce VM_ERR_INVALID_SHIFT");
    vm_destroy(&vm);

    uint32_t badShiftNeg[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 1),
        isa_encode(OP_SHR,  1, 0, 0, -1),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, badShiftNeg, 3);
    err = vm_run(&vm);
    ASSERT_EQ_INT(VM_ERR_INVALID_SHIFT, err, "SHR -1 should produce VM_ERR_INVALID_SHIFT");
    vm_destroy(&vm);

    uint32_t malformed[] =
    {
        isa_encode(OP_ADD, 1, 2, 3, 5)
    };
    vm_init(&vm);
    vm_load_program(&vm, malformed, 1);
    err = vm_run(&vm);
    ASSERT_EQ_INT(VM_ERR_INVALID_INSTRUCTION, err, "ADD with imm!=0 should fail validation");
    vm_destroy(&vm);

    return true;
}
#pragma endregion

#pragma region Memory Stack and Branch Tests
static bool testMemoryLoadStoreAndLittleEndian(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 0),
        isa_encode(OP_LI,   1, 0, 0, 0x1234),
        isa_encode(OP_SHL,  1, 1, 0, 16),
        isa_encode(OP_LI,   2, 0, 0, 0x5678),
        isa_encode(OP_OR,   1, 1, 2, 0),
        isa_encode(OP_ST,   0, 0, 1, 4),
        isa_encode(OP_LD,   3, 0, 0, 4),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    vm_error_t err = vm_run(&vm);

    ASSERT_EQ_INT(VM_OK, err, "memory load/store should finish with VM_OK");
    ASSERT_EQ_U32(0x12345678U, vm.regs[3], "LD should read 0x12345678");
    ASSERT_EQ_INT(0x78, vm.ram[4], "little-endian byte 0");
    ASSERT_EQ_INT(0x56, vm.ram[5], "little-endian byte 1");
    ASSERT_EQ_INT(0x34, vm.ram[6], "little-endian byte 2");
    ASSERT_EQ_INT(0x12, vm.ram[7], "little-endian byte 3");

    vm_destroy(&vm);
    return true;
}

static bool testMemoryUnalignedAndOutOfBounds(void)
{
    vm_t vm;

    uint32_t unaligned[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 0),
        isa_encode(OP_LD,   1, 0, 0, 2),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, unaligned, 3);
    ASSERT_EQ_INT(VM_ERR_MEM_UNALIGNED, vm_run(&vm), "unaligned LD should fail");
    vm_destroy(&vm);

    uint32_t oobNeg[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 0),
        isa_encode(OP_ST,   0, 0, 0, -4),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, oobNeg, 3);
    ASSERT_EQ_INT(VM_ERR_MEM_OUT_OF_BOUNDS, vm_run(&vm), "negative addr ST should fail");
    vm_destroy(&vm);

    uint32_t oobHi[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 4096),
        isa_encode(OP_LD,   1, 0, 0, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, oobHi, 3);
    ASSERT_EQ_INT(VM_ERR_MEM_OUT_OF_BOUNDS, vm_run(&vm), "addr=4096 LD should fail");
    vm_destroy(&vm);

    return true;
}

static bool testStackPushPopAndNested(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 11),
        isa_encode(OP_LI,   1, 0, 0, 22),
        isa_encode(OP_LI,   2, 0, 0, 33),
        isa_encode(OP_PUSH, 0, 0, 0, 0),
        isa_encode(OP_PUSH, 0, 1, 0, 0),
        isa_encode(OP_PUSH, 0, 2, 0, 0),
        isa_encode(OP_POP,  3, 0, 0, 0),
        isa_encode(OP_POP,  4, 0, 0, 0),
        isa_encode(OP_POP,  5, 0, 0, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    ASSERT_EQ_U32(4096U, vm.sp, "initial SP should be 4096");
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    ASSERT_EQ_INT(VM_OK, vm_run(&vm), "nested stack push/pop should succeed");

    ASSERT_EQ_U32(33U, vm.regs[3], "first POP == 33");
    ASSERT_EQ_U32(22U, vm.regs[4], "second POP == 22");
    ASSERT_EQ_U32(11U, vm.regs[5], "third POP == 11");
    ASSERT_EQ_U32(4096U, vm.sp, "SP should return to 4096");

    vm_destroy(&vm);
    return true;
}

static bool testStackOverflowAndUnderflow(void)
{
    vm_t vm;

    uint32_t underflow[] =
    {
        isa_encode(OP_POP,  0, 0, 0, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, underflow, 2);
    ASSERT_EQ_INT(VM_ERR_STACK_UNDERFLOW, vm_run(&vm), "POP on empty stack should underflow");
    vm_destroy(&vm);

    uint32_t overflow[131];
    overflow[0] = isa_encode(OP_LI, 0, 0, 0, 1);
    for (int i = 1; i <= 129; i++)
    {
        overflow[i] = isa_encode(OP_PUSH, 0, 0, 0, 0);
    }
    overflow[130] = isa_encode(OP_HALT, 0, 0, 0, 0);

    vm_init(&vm);
    vm_load_program(&vm, overflow, 131);
    ASSERT_EQ_INT(VM_ERR_STACK_OVERFLOW, vm_run(&vm), "129th PUSH should overflow");
    ASSERT_EQ_U32(VM_STACK_START, vm.sp, "SP should be at VM_STACK_START (3584) on overflow");
    vm_destroy(&vm);

    return true;
}

static bool testBranchesAndSignedComparisons(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, -5),
        isa_encode(OP_LI,   1, 0, 0, 2),
        isa_encode(OP_LI,   2, 0, 0, 2),
        isa_encode(OP_BEQ,  0, 0, 1, 99),
        isa_encode(OP_BEQ,  0, 1, 2, 1),
        isa_encode(OP_LI,   7, 0, 0, 999),
        isa_encode(OP_BNE,  0, 0, 1, 1),
        isa_encode(OP_LI,   7, 0, 0, 999),
        isa_encode(OP_BLT,  0, 0, 1, 1),
        isa_encode(OP_LI,   7, 0, 0, 999),
        isa_encode(OP_BGT,  0, 1, 0, 1),
        isa_encode(OP_LI,   7, 0, 0, 999),
        isa_encode(OP_JMP,  0, 0, 0, 1),
        isa_encode(OP_LI,   7, 0, 0, 999),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    ASSERT_EQ_INT(VM_OK, vm_run(&vm), "branch tests should finish with VM_OK");
    ASSERT_EQ_U32(0U, vm.regs[7], "R7 should remain 0 (all skipped instructions bypassed)");
    ASSERT_EQ_INT(-5, (int32_t)vm.regs[0], "R0 unmodified by branches");
    ASSERT_EQ_INT(2, (int32_t)vm.regs[1], "R1 unmodified by branches");

    vm_destroy(&vm);
    return true;
}

static bool testNegativeBranchOffsetLoop(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 5),
        isa_encode(OP_LI,   1, 0, 0, 0),
        isa_encode(OP_LI,   2, 0, 0, 0),
        isa_encode(OP_ADD,  1, 1, 0, 0),
        isa_encode(OP_ADDI, 0, 0, 0, -1),
        isa_encode(OP_BNE,  0, 0, 2, -3),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    ASSERT_EQ_INT(VM_OK, vm_run(&vm), "backward loop should finish with VM_OK");
    ASSERT_EQ_U32(15U, vm.regs[1], "sum 5..1 should equal 15");
    ASSERT_EQ_U32(0U, vm.regs[0], "counter should reach 0");

    vm_destroy(&vm);
    return true;
}

static bool testInvalidBranchDestinations(void)
{
    vm_t vm;

    uint32_t negOob[] =
    {
        isa_encode(OP_JMP, 0, 0, 0, -2),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, negOob, 2);
    ASSERT_EQ_INT(VM_ERR_PC_OUT_OF_BOUNDS, vm_run(&vm), "JMP to -1 should fail");
    vm_destroy(&vm);

    uint32_t posOob[] =
    {
        isa_encode(OP_JMP, 0, 0, 0, 5),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, posOob, 2);
    ASSERT_EQ_INT(VM_ERR_PC_OUT_OF_BOUNDS, vm_run(&vm), "JMP past program_size should fail");
    vm_destroy(&vm);

    return true;
}

static bool testDivInt32MinAndBoundaryWords(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 1),
        isa_encode(OP_SHL,  0, 0, 0, 31),
        isa_encode(OP_LI,   1, 0, 0, -1),
        isa_encode(OP_DIV,  2, 0, 1, 0),
        isa_encode(OP_LI,   3, 0, 0, 0),
        isa_encode(OP_LI,   4, 0, 0, 123),
        isa_encode(OP_ST,   0, 3, 4, 0),
        isa_encode(OP_LD,   5, 3, 0, 0),
        isa_encode(OP_LI,   6, 0, 0, 4092),
        isa_encode(OP_ST,   0, 6, 4, 0),
        isa_encode(OP_LD,   7, 6, 0, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    ASSERT_EQ_INT(VM_OK, vm_run(&vm), "INT32_MIN / -1 and boundary words should succeed");
    ASSERT_EQ_U32(0x80000000U, vm.regs[2], "INT32_MIN / -1 wraps to 0x80000000");
    ASSERT_EQ_U32(123U, vm.regs[5], "first word addr 0 == 123");
    ASSERT_EQ_U32(123U, vm.regs[7], "last word addr 4092 == 123");
    vm_destroy(&vm);
    return true;
}
#pragma endregion

int main(void)
{
    RUN_TEST(testIsaEncodeDecode);
    RUN_TEST(testPhase1AddProgram);
    RUN_TEST(testAddFlagsZeroAndNegative);
    RUN_TEST(testInvalidOpcodeAndNoHalt);
    RUN_TEST(testMovAndFlagsPreservation);
    RUN_TEST(testArithmeticAddiSubMul);
    RUN_TEST(testDivAndDivByZero);
    RUN_TEST(testLogicalAndOrXorNot);
    RUN_TEST(testShiftsAndValidation);
    RUN_TEST(testMemoryLoadStoreAndLittleEndian);
    RUN_TEST(testMemoryUnalignedAndOutOfBounds);
    RUN_TEST(testStackPushPopAndNested);
    RUN_TEST(testStackOverflowAndUnderflow);
    RUN_TEST(testBranchesAndSignedComparisons);
    RUN_TEST(testNegativeBranchOffsetLoop);
    RUN_TEST(testInvalidBranchDestinations);
    RUN_TEST(testDivInt32MinAndBoundaryWords);

    printf("\nTests run: %d, Passed: %d, Failed: %d\n",
           testsRun, testsRun - testsFailed, testsFailed);
    return testsFailed == 0 ? 0 : 1;
}
