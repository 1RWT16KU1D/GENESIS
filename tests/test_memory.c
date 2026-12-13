#include "isa.h"
#include "memory.h"
#include "vm.h"

#include <stdio.h>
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

#pragma region Allocator Tests
static bool testBasicAllocAndAlignment(void)
{
    vm_t vm;
    vm_init(&vm);

    uint32_t freeB = 0, usedB = 0, freeBytes = 0;
    memory_heap_stats(&vm, &freeB, &usedB, &freeBytes);
    ASSERT_EQ_U32(1U, freeB, "initial heap should have 1 free block");
    ASSERT_EQ_U32(0U, usedB, "initial heap should have 0 used blocks");
    ASSERT_EQ_U32(VM_HEAP_SIZE - MEM_BLOCK_OVERHEAD, freeBytes, "initial free bytes");

    ASSERT_EQ_U32(0U, memory_alloc(&vm, 0), "alloc(0) should return 0");

    uint32_t a1 = memory_alloc(&vm, 5);
    ASSERT_TRUE(a1 >= VM_HEAP_START && a1 < MEM_HEAP_END, "a1 within heap");
    ASSERT_EQ_U32(0U, a1 & 3U, "a1 must be 4-byte aligned");
    ASSERT_EQ_U32(VM_HEAP_START + MEM_BLOCK_HEADER_SIZE, a1, "first block starts at 516");

    uint32_t a2 = memory_alloc(&vm, 1);
    ASSERT_TRUE(a2 > a1 && a2 < MEM_HEAP_END, "a2 after a1 within heap");
    ASSERT_EQ_U32(0U, a2 & 3U, "a2 must be 4-byte aligned");
    ASSERT_EQ_U32(a1 + 8U + MEM_BLOCK_OVERHEAD, a2, "a2 immediately follows a1");

    vm_destroy(&vm);
    return true;
}

static bool testFreeAndReuseFirstFit(void)
{
    vm_t vm;
    vm_init(&vm);

    uint32_t a = memory_alloc(&vm, 32);
    uint32_t b = memory_alloc(&vm, 32);
    uint32_t c = memory_alloc(&vm, 32);
    ASSERT_TRUE(a != 0 && b != 0 && c != 0, "all three allocations succeed");

    ASSERT_EQ_INT(MEM_FREE_OK, memory_free(&vm, b), "free(b) succeeds");

    uint32_t d = memory_alloc(&vm, 16);
    ASSERT_EQ_U32(b, d, "first-fit should reuse freed block b");

    vm_destroy(&vm);
    return true;
}

static bool testForwardAndBackwardCoalescing(void)
{
    vm_t vm;
    vm_init(&vm);

    uint32_t a = memory_alloc(&vm, 64);
    uint32_t b = memory_alloc(&vm, 64);
    uint32_t c = memory_alloc(&vm, 64);
    uint32_t d = memory_alloc(&vm, 64);
    ASSERT_TRUE(a && b && c && d, "initial 4 allocations succeed");

    // Forward coalescing: free(b) first, then free(a)
    ASSERT_EQ_INT(MEM_FREE_OK, memory_free(&vm, b), "free(b)");
    ASSERT_EQ_INT(MEM_FREE_OK, memory_free(&vm, a), "free(a) coalesces forward with b");

    uint32_t merged1 = memory_alloc(&vm, 128);
    ASSERT_EQ_U32(a, merged1, "forward-coalesced block should satisfy 128-byte alloc at a");

    // Backward coalescing: free(merged1), then free(c)
    ASSERT_EQ_INT(MEM_FREE_OK, memory_free(&vm, merged1), "free(merged1)");
    ASSERT_EQ_INT(MEM_FREE_OK, memory_free(&vm, c), "free(c) coalesces backward with merged1");

    uint32_t merged2 = memory_alloc(&vm, 200);
    ASSERT_EQ_U32(a, merged2, "backward-coalesced block should satisfy 200-byte alloc at a");

    ASSERT_EQ_INT(MEM_FREE_OK, memory_free(&vm, merged2), "free(merged2)");
    ASSERT_EQ_INT(MEM_FREE_OK, memory_free(&vm, d), "free(d)");

    uint32_t freeB = 0, usedB = 0, freeBytes = 0;
    memory_heap_stats(&vm, &freeB, &usedB, &freeBytes);
    ASSERT_EQ_U32(1U, freeB, "entire heap coalesced back into 1 free block");
    ASSERT_EQ_U32(0U, usedB, "0 used blocks remaining");
    ASSERT_EQ_U32(VM_HEAP_SIZE - MEM_BLOCK_OVERHEAD, freeBytes, "all heap bytes recovered");

    vm_destroy(&vm);
    return true;
}

static bool testHeapExhaustionAndBoundaryProtection(void)
{
    vm_t vm;
    vm_init(&vm);

    memset(vm.ram, 0xAA, VM_STATIC_SIZE);
    memset(vm.ram + VM_STACK_START, 0x55, VM_STACK_SIZE);

    uint32_t big = memory_alloc(&vm, 2000);
    ASSERT_TRUE(big != 0, "2000-byte alloc succeeds");
    ASSERT_EQ_U32(0U, memory_alloc(&vm, 1200), "alloc exceeding remaining heap must return 0");

    for (uint32_t i = 0; i < VM_STATIC_SIZE; i++)
    {
        ASSERT_EQ_INT(0xAA, vm.ram[i], "static region must remain untouched");
    }
    for (uint32_t i = VM_STACK_START; i < VM_RAM_SIZE; i++)
    {
        ASSERT_EQ_INT(0x55, vm.ram[i], "stack region must remain untouched");
    }

    vm_destroy(&vm);
    return true;
}

static bool testDoubleFreeAndInvalidAddresses(void)
{
    vm_t vm;
    vm_init(&vm);

    uint32_t p = memory_alloc(&vm, 32);
    ASSERT_TRUE(p != 0, "alloc(32) succeeds");

    ASSERT_EQ_INT(MEM_FREE_INVALID_ADDR, memory_free(&vm, 0), "free(0) rejected");
    ASSERT_EQ_INT(MEM_FREE_INVALID_ADDR, memory_free(&vm, 100), "static addr rejected");
    ASSERT_EQ_INT(MEM_FREE_INVALID_ADDR, memory_free(&vm, 3600), "stack addr rejected");
    ASSERT_EQ_INT(MEM_FREE_INVALID_ADDR, memory_free(&vm, p + 1U), "unaligned addr rejected");
    ASSERT_EQ_INT(MEM_FREE_INVALID_ADDR, memory_free(&vm, p + 4U), "interior addr rejected");

    ASSERT_EQ_INT(MEM_FREE_OK, memory_free(&vm, p), "first free succeeds");
    ASSERT_EQ_INT(MEM_FREE_DOUBLE_FREE, memory_free(&vm, p), "double free detected");

    vm_destroy(&vm);
    return true;
}

static bool testVmAllocAndFreeInstructions(void)
{
    uint32_t prog[] =
    {
        isa_encode(OP_LI,    0, 0, 0, 16),
        isa_encode(OP_ALLOC, 1, 0, 0, 0),
        isa_encode(OP_LI,    5, 0, 0, 1234),
        isa_encode(OP_LI,    6, 0, 0, 5678),
        isa_encode(OP_ST,    0, 1, 5, 0),
        isa_encode(OP_ST,    0, 1, 6, 4),
        isa_encode(OP_LD,    2, 1, 0, 0),
        isa_encode(OP_LD,    3, 1, 0, 4),
        isa_encode(OP_FREE,  0, 1, 0, 0),
        isa_encode(OP_ALLOC, 4, 0, 0, 0),
        isa_encode(OP_HALT,  0, 0, 0, 0)
    };

    vm_t vm;
    vm_init(&vm);
    vm_load_program(&vm, prog, sizeof(prog) / sizeof(prog[0]));
    ASSERT_EQ_INT(VM_OK, vm_run(&vm), "VM ALLOC/ST/LD/FREE program succeeds");
    ASSERT_EQ_U32(1234U, vm.regs[2], "R2 loaded 1234");
    ASSERT_EQ_U32(5678U, vm.regs[3], "R3 loaded 5678");
    ASSERT_EQ_U32(vm.regs[1], vm.regs[4], "re-allocated block reuses freed address");
    vm_destroy(&vm);

    uint32_t oom[] =
    {
        isa_encode(OP_LI,    0, 0, 0, 4000),
        isa_encode(OP_ALLOC, 1, 0, 0, 0),
        isa_encode(OP_HALT,  0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, oom, 3);
    ASSERT_EQ_INT(VM_ERR_ALLOC_FAILED, vm_run(&vm), "oversized ALLOC returns VM_ERR_ALLOC_FAILED");
    vm_destroy(&vm);

    uint32_t dblFree[] =
    {
        isa_encode(OP_LI,    0, 0, 0, 16),
        isa_encode(OP_ALLOC, 1, 0, 0, 0),
        isa_encode(OP_FREE,  0, 1, 0, 0),
        isa_encode(OP_FREE,  0, 1, 0, 0),
        isa_encode(OP_HALT,  0, 0, 0, 0)
    };
    vm_init(&vm);
    vm_load_program(&vm, dblFree, 5);
    ASSERT_EQ_INT(VM_ERR_INVALID_FREE, vm_run(&vm), "double FREE returns VM_ERR_INVALID_FREE");
    vm_destroy(&vm);

    return true;
}

static bool testFragmentationStressAndMaxBoundary(void)
{
    vm_t vm;
    vm_init(&vm);

    ASSERT_EQ_U32(0U, memory_alloc(&vm, 3065U), "3065 bytes exceeds max payload 3064");
    uint32_t maxP = memory_alloc(&vm, 3064U);
    ASSERT_EQ_U32(516U, maxP, "3064-byte max payload succeeds at 516");
    ASSERT_EQ_INT(MEM_FREE_OK, memory_free(&vm, maxP), "free max payload");

    uint32_t ptrs[20];
    for (int i = 0; i < 20; i++)
    {
        ptrs[i] = memory_alloc(&vm, 64U);
        ASSERT_TRUE(ptrs[i] != 0U, "stress alloc 64B succeeds");
    }
    for (int i = 1; i < 20; i += 2)
    {
        ASSERT_EQ_INT(MEM_FREE_OK, memory_free(&vm, ptrs[i]), "free odd block");
    }
    for (int i = 0; i < 20; i += 2)
    {
        ASSERT_EQ_INT(MEM_FREE_OK, memory_free(&vm, ptrs[i]), "free even block");
    }

    uint32_t freeB = 0, usedB = 0, freeBytes = 0;
    memory_heap_stats(&vm, &freeB, &usedB, &freeBytes);
    ASSERT_EQ_U32(1U, freeB, "all 20 fragmented blocks coalesced into 1");
    ASSERT_EQ_U32(0U, usedB, "0 used blocks");
    ASSERT_EQ_U32(3064U, freeBytes, "all 3064 payload bytes recovered");

    vm_destroy(&vm);
    return true;
}
#pragma endregion

int main(void)
{
    RUN_TEST(testBasicAllocAndAlignment);
    RUN_TEST(testFreeAndReuseFirstFit);
    RUN_TEST(testForwardAndBackwardCoalescing);
    RUN_TEST(testHeapExhaustionAndBoundaryProtection);
    RUN_TEST(testDoubleFreeAndInvalidAddresses);
    RUN_TEST(testVmAllocAndFreeInstructions);
    RUN_TEST(testFragmentationStressAndMaxBoundary);

    printf("\nMemory tests run: %d, Passed: %d, Failed: %d\n",
           testsRun, testsRun - testsFailed, testsFailed);
    return testsFailed == 0 ? 0 : 1;
}
