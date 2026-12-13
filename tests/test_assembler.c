#include "assembler.h"
#include "isa.h"
#include "vm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int testsRun = 0;
static int testsFailed = 0;

#define ASSERT_TRUE(cond, msg) do { \
    if (!(cond)) \
    { \
        fprintf(stderr, "FAIL: %s\n", (msg)); \
        return false; \
    } \
} while (0)

#define ASSERT_EQ_U32(expected, actual, msg) do { \
    uint32_t _exp = (expected); \
    uint32_t _act = (actual); \
    if (_exp != _act) \
    { \
        fprintf(stderr, "FAIL: %s (expected=%u, actual=%u)\n", (msg), _exp, _act); \
        return false; \
    } \
} while (0)

#define ASSERT_EQ_INT(expected, actual, msg) do { \
    int _exp = (expected); \
    int _act = (actual); \
    if (_exp != _act) \
    { \
        fprintf(stderr, "FAIL: %s (expected=%d, actual=%d)\n", (msg), _exp, _act); \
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

#pragma region Helper Functions
static bool assembleAndRun(const char *src, vm_t *vm)
{
    uint32_t *code = NULL;
    size_t count = 0;
    char err[256] = {0};

    if (!asm_assemble_string(src, &code, &count, err, sizeof(err)))
    {
        fprintf(stderr, "Unexpected assembly error: %s\n", err);
        return false;
    }

    vm_init(vm);
    if (!vm_load_program(vm, code, count))
    {
        free(code);
        vm_destroy(vm);
        return false;
    }
    free(code);

    return vm_run(vm) == VM_OK;
}
#pragma endregion

#pragma region Assembler Tests
static bool testBasicArithmeticAndRegisters(void)
{
    const char *src =
        "; Basic arithmetic test\n"
        "LI R0, 10\n"
        "li r1, 20\n"
        "ADD R2, R0, R1\n"
        "SUB R3, R2, R0\n"
        "MUL R4, R0, R1\n"
        "DIV R5, R4, R0\n"
        "HALT\n";

    vm_t vm;
    ASSERT_TRUE(assembleAndRun(src, &vm), "arithmetic should assemble and run");
    ASSERT_EQ_U32(30U, vm.regs[2], "R2 = 10 + 20");
    ASSERT_EQ_U32(20U, vm.regs[3], "R3 = 30 - 10");
    ASSERT_EQ_U32(200U, vm.regs[4], "R4 = 10 * 20");
    ASSERT_EQ_U32(20U, vm.regs[5], "R5 = 200 / 10");
    vm_destroy(&vm);
    return true;
}

static bool testNegativeAndHexImmediates(void)
{
    const char *src =
        "LI R0, -15\n"
        "LI R1, 0x1A\n"
        "ADDI R2, R1, -0x0A\n"
        "ADDI R3, R0, 5\n"
        "HALT\n";

    vm_t vm;
    ASSERT_TRUE(assembleAndRun(src, &vm), "neg/hex immediates should run");
    ASSERT_EQ_INT(-15, (int32_t)vm.regs[0], "R0 = -15");
    ASSERT_EQ_U32(0x1AU, vm.regs[1], "R1 = 0x1A");
    ASSERT_EQ_U32(16U, vm.regs[2], "R2 = 26 - 10 = 16");
    ASSERT_EQ_INT(-10, (int32_t)vm.regs[3], "R3 = -15 + 5 = -10");
    vm_destroy(&vm);
    return true;
}

static bool testForwardAndBackwardLabels(void)
{
    const char *src =
        "    LI R0, 5\n"
        "    LI R1, 0\n"
        "    LI R2, 0\n"
        "    JMP check\n"
        "loop:\n"
        "    ADD R1, R1, R0\n"
        "    ADDI R0, R0, -1\n"
        "check:\n"
        "    BNE R0, R2, loop\n"
        "    HALT\n";

    vm_t vm;
    ASSERT_TRUE(assembleAndRun(src, &vm), "forward/backward labels should run");
    ASSERT_EQ_U32(15U, vm.regs[1], "R1 = 5+4+3+2+1 = 15");
    vm_destroy(&vm);
    return true;
}

static bool testMemoryOperandsAndAlloc(void)
{
    const char *src =
        "LI R0, 16\n"
        "ALLOC R1, R0\n"
        "LI R2, 42\n"
        "ST R2, [R1+4]\n"
        "LD R3, [R1+4]\n"
        "LI R4, 8\n"
        "ADD R4, R1, R4\n"
        "ST R2, [R4-4]\n"
        "LD R5, [R4-4]\n"
        "ST R2, [R1]\n"
        "LD R6, [R1]\n"
        "FREE R1\n"
        "HALT\n";

    vm_t vm;
    ASSERT_TRUE(assembleAndRun(src, &vm), "memory/alloc operands should run");
    ASSERT_EQ_U32(42U, vm.regs[3], "[R1+4] == 42");
    ASSERT_EQ_U32(42U, vm.regs[5], "[R4-4] == 42");
    ASSERT_EQ_U32(42U, vm.regs[6], "[R1] == 42");
    vm_destroy(&vm);
    return true;
}

static bool testErrorCases(void)
{
    uint32_t *code = NULL;
    size_t count = 0;
    char err[256] = {0};

    ASSERT_TRUE(!asm_assemble_string("FOO R0, 1\n", &code, &count, err, sizeof(err)),
                "unknown instruction must fail");
    ASSERT_TRUE(strstr(err, "Line 1:") != NULL, "error should include line number");

    ASSERT_TRUE(!asm_assemble_string("LI R0, 1\nLI R8, 2\n", &code, &count, err, sizeof(err)),
                "R8 must fail");
    ASSERT_TRUE(strstr(err, "Line 2:") != NULL, "error should report Line 2");

    ASSERT_TRUE(!asm_assemble_string("ADD R0, R1\n", &code, &count, err, sizeof(err)),
                "ADD with 2 operands must fail");

    ASSERT_TRUE(!asm_assemble_string("lbl:\nNOP\nlbl:\nHALT\n", &code, &count, err, sizeof(err)),
                "duplicate label must fail");
    ASSERT_TRUE(strstr(err, "Line 3:") != NULL, "duplicate label error should report Line 3");

    ASSERT_TRUE(!asm_assemble_string("LI R0, 200000\n", &code, &count, err, sizeof(err)),
                "200000 exceeds 18-bit signed max");
    ASSERT_TRUE(!asm_assemble_string("SHL R0, R1, 32\n", &code, &count, err, sizeof(err)),
                "shift 32 out of [0,31]");

    ASSERT_TRUE(!asm_assemble_string("JMP nowhere\n", &code, &count, err, sizeof(err)),
                "undefined label must fail");

    ASSERT_TRUE(!asm_assemble_string("", &code, &count, err, sizeof(err)),
                "empty source must fail");
    ASSERT_TRUE(!asm_assemble_string("; comment only\n   \n# hash comment\n", &code, &count, err, sizeof(err)),
                "comments-only source must fail");

    ASSERT_TRUE(!asm_assemble_string("ADD R0, R1, R2, R3\n", &code, &count, err, sizeof(err)),
                "excess operands must fail");

    ASSERT_TRUE(!asm_assemble_string("LD R0, [R1++4]\n", &code, &count, err, sizeof(err)),
                "double sign in memory operand must fail");
    ASSERT_TRUE(!asm_assemble_string("LD R0, [R1+abc]\n", &code, &count, err, sizeof(err)),
                "non-numeric memory offset must fail");
    ASSERT_TRUE(!asm_assemble_string("LI R0, --5\n", &code, &count, err, sizeof(err)),
                "double negative immediate must fail");

    return true;
}
#pragma endregion

int main(void)
{
    RUN_TEST(testBasicArithmeticAndRegisters);
    RUN_TEST(testNegativeAndHexImmediates);
    RUN_TEST(testForwardAndBackwardLabels);
    RUN_TEST(testMemoryOperandsAndAlloc);
    RUN_TEST(testErrorCases);

    printf("\nAssembler tests run: %d, Passed: %d, Failed: %d\n",
           testsRun, testsRun - testsFailed, testsFailed);
    return testsFailed == 0 ? 0 : 1;
}
