#include "assembler.h"
#include "isa.h"
#include "memory.h"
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
static bool loadBinHelper(const char *path, uint32_t **outCode, size_t *outCount)
{
    FILE *fp = fopen(path, "rb");
    if (fp == NULL)
    {
        return false;
    }
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz <= 0 || (sz % 4) != 0)
    {
        fclose(fp);
        return false;
    }
    rewind(fp);

    size_t count = (size_t)sz / 4U;
    uint32_t *code = malloc(count * sizeof(uint32_t));
    if (code == NULL)
    {
        fclose(fp);
        return false;
    }
    uint8_t buf[4];
    for (size_t i = 0; i < count; i++)
    {
        if (fread(buf, 1, 4, fp) != 4)
        {
            free(code);
            fclose(fp);
            return false;
        }
        code[i] = ((uint32_t)buf[0]) |
                  ((uint32_t)buf[1] << 8) |
                  ((uint32_t)buf[2] << 16) |
                  ((uint32_t)buf[3] << 24);
    }
    fclose(fp);
    *outCode = code;
    *outCount = count;
    return true;
}

static bool assembleLoadRun(const char *asmPath, const char *binPath, vm_t *vm, bool trace)
{
    char err[256] = {0};
    if (!asm_assemble_file(asmPath, binPath, err, sizeof(err)))
    {
        fprintf(stderr, "Assemble failed for %s: %s\n", asmPath, err);
        return false;
    }
    uint32_t *code = NULL;
    size_t count = 0;
    if (!loadBinHelper(binPath, &code, &count))
    {
        return false;
    }
    vm_init(vm);
    vm->trace = trace;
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

#pragma region Integration Tests
static bool testDemoProgramsEndToEnd(void)
{
    vm_t vm;

    ASSERT_TRUE(assembleLoadRun("programs/arithmetic.gns", "/tmp/mvm_arith.bin", &vm, false),
                "arithmetic.gns should run");
    ASSERT_EQ_U32(30U, vm.regs[2], "arith R2=30");
    ASSERT_EQ_U32(20U, vm.regs[3], "arith R3=20");
    ASSERT_EQ_U32(200U, vm.regs[4], "arith R4=200");
    ASSERT_EQ_U32(20U, vm.regs[5], "arith R5=20");
    vm_destroy(&vm);

    ASSERT_TRUE(assembleLoadRun("programs/fibonacci.gns", "/tmp/mvm_fib.bin", &vm, false),
                "fibonacci.gns should run");
    ASSERT_EQ_U32(55U, vm.regs[0], "fib R0=55 after 10th output (34)");
    ASSERT_EQ_U32(89U, vm.regs[1], "fib R1=89");
    ASSERT_EQ_U32(0U, vm.regs[2], "fib counter R2=0");
    vm_destroy(&vm);

    ASSERT_TRUE(assembleLoadRun("programs/memory.gns", "/tmp/mvm_mem.bin", &vm, false),
                "memory.gns should run");
    ASSERT_EQ_INT(-250, (int32_t)vm.regs[5], "memory R5=-250");
    ASSERT_EQ_U32(100U, vm.regs[6], "memory R6=100");
    ASSERT_EQ_U32(VM_STACK_TOP, vm.sp, "memory SP restored to 4096");
    vm_destroy(&vm);

    ASSERT_TRUE(assembleLoadRun("programs/allocator.gns", "/tmp/mvm_alloc.bin", &vm, false),
                "allocator.gns should run");
    ASSERT_EQ_U32(516U, vm.regs[1], "alloc R1=516");
    ASSERT_EQ_U32(111U, vm.regs[4], "alloc R4=111");
    ASSERT_EQ_U32(222U, vm.regs[5], "alloc R5=222");
    ASSERT_EQ_U32(516U, vm.regs[6], "alloc R6=516 (reused)");
    vm_destroy(&vm);

    ASSERT_TRUE(assembleLoadRun("programs/coalescing.gns", "/tmp/mvm_coal.bin", &vm, false),
                "coalescing.gns should run");
    ASSERT_EQ_U32(516U, vm.regs[5], "coalesced 1500B block D at 516");
    ASSERT_EQ_U32(999U, vm.regs[7], "coalesced block D stored/loaded 999");
    ASSERT_EQ_U32(516U, vm.regs[6], "full-heap 3000B block E at 516");

    uint32_t freeB = 0, usedB = 0, freeBytes = 0;
    memory_heap_stats(&vm, &freeB, &usedB, &freeBytes);
    ASSERT_EQ_U32(1U, freeB, "heap coalesced back to 1 free block");
    ASSERT_EQ_U32(0U, usedB, "0 used blocks remaining");
    ASSERT_EQ_U32(VM_HEAP_SIZE - MEM_BLOCK_OVERHEAD, freeBytes, "all 3064 payload bytes free");
    vm_destroy(&vm);

    return true;
}

static bool testTracePreservesSemantics(void)
{
    vm_t vmNormal, vmTraced;

    ASSERT_TRUE(assembleLoadRun("programs/fibonacci.gns", "/tmp/mvm_fib_n.bin", &vmNormal, false),
                "normal fibonacci run");
    ASSERT_TRUE(assembleLoadRun("programs/fibonacci.gns", "/tmp/mvm_fib_t.bin", &vmTraced, true),
                "traced fibonacci run");

    for (size_t i = 0; i < ISA_NUM_REGISTERS; i++)
    {
        ASSERT_EQ_U32(vmNormal.regs[i], vmTraced.regs[i], "register matches between normal & trace");
    }
    ASSERT_EQ_U32(vmNormal.pc, vmTraced.pc, "PC matches");
    ASSERT_EQ_U32(vmNormal.sp, vmTraced.sp, "SP matches");
    ASSERT_EQ_INT(vmNormal.flags.zero, vmTraced.flags.zero, "Z flag matches");
    ASSERT_EQ_INT(vmNormal.flags.negative, vmTraced.flags.negative, "N flag matches");

    vm_destroy(&vmNormal);
    vm_destroy(&vmTraced);
    return true;
}

static bool testStepModeExactExecution(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,   0, 0, 0, 7),
        isa_encode(OP_LI,   1, 0, 0, 8),
        isa_encode(OP_ADD,  2, 0, 1, 0),
        isa_encode(OP_HALT, 0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, 4);

    ASSERT_TRUE(vm_step(&vm), "step 1 (LI R0, 7)");
    ASSERT_EQ_U32(1U, vm.pc, "PC == 1");
    ASSERT_EQ_U32(7U, vm.regs[0], "R0 == 7");
    ASSERT_EQ_U32(0U, vm.regs[1], "R1 still 0");

    ASSERT_TRUE(vm_step(&vm), "step 2 (LI R1, 8)");
    ASSERT_EQ_U32(2U, vm.pc, "PC == 2");
    ASSERT_EQ_U32(8U, vm.regs[1], "R1 == 8");

    ASSERT_TRUE(vm_step(&vm), "step 3 (ADD R2, R0, R1)");
    ASSERT_EQ_U32(3U, vm.pc, "PC == 3");
    ASSERT_EQ_U32(15U, vm.regs[2], "R2 == 15");

    ASSERT_TRUE(!vm_step(&vm), "step 4 (HALT) returns false");
    ASSERT_TRUE(vm.halted, "VM halted");
    ASSERT_EQ_INT(VM_OK, vm.error, "VM_OK after HALT");
    ASSERT_TRUE(!vm_step(&vm), "step after HALT remains false");

    vm_destroy(&vm);
    return true;
}

static bool testMalformedBinaryHandling(void)
{
    FILE *fp = fopen("/tmp/mvm_bad.bin", "wb");
    ASSERT_TRUE(fp != NULL, "create /tmp/mvm_bad.bin");
    fwrite("ABC", 1, 3, fp);
    fclose(fp);

    uint32_t *code = NULL;
    size_t count = 0;
    ASSERT_TRUE(!loadBinHelper("/tmp/mvm_bad.bin", &code, &count),
                "non-multiple-of-4 binary must be rejected");

    return true;
}
#pragma endregion

int main(void)
{
    RUN_TEST(testDemoProgramsEndToEnd);
    RUN_TEST(testTracePreservesSemantics);
    RUN_TEST(testStepModeExactExecution);
    RUN_TEST(testMalformedBinaryHandling);

    printf("\nIntegration tests run: %d, Passed: %d, Failed: %d\n",
           testsRun, testsRun - testsFailed, testsFailed);
    return testsFailed == 0 ? 0 : 1;
}
