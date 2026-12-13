#include "vm.h"
#include "memory.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#pragma region Helper Functions
static inline void updateFlags(vm_t *vm, uint32_t value)
{
    vm->flags.zero = (value == 0U);
    vm->flags.negative = ((value & 0x80000000U) != 0U);
}

static inline uint32_t readU32LE(const vm_t *vm, uint32_t addr)
{
    return ((uint32_t)vm->ram[addr]) |
           ((uint32_t)vm->ram[addr + 1U] << 8) |
           ((uint32_t)vm->ram[addr + 2U] << 16) |
           ((uint32_t)vm->ram[addr + 3U] << 24);
}

static inline void writeU32LE(vm_t *vm, uint32_t addr, uint32_t value)
{
    vm->ram[addr]      = (uint8_t)(value & 0xFFU);
    vm->ram[addr + 1U] = (uint8_t)((value >> 8) & 0xFFU);
    vm->ram[addr + 2U] = (uint8_t)((value >> 16) & 0xFFU);
    vm->ram[addr + 3U] = (uint8_t)((value >> 24) & 0xFFU);
}

static bool validateMemWordAccess(vm_t *vm, int64_t addr, uint32_t instPc)
{
    if (addr < 0 || addr + 4 > (int64_t)VM_RAM_SIZE)
    {
        vm_set_error(vm, VM_ERR_MEM_OUT_OF_BOUNDS,
                     "Memory access out of bounds at addr=%lld (PC=%u)",
                     (long long)addr, instPc);
        return false;
    }
    if ((addr & 3) != 0)
    {
        vm_set_error(vm, VM_ERR_MEM_UNALIGNED,
                     "Unaligned 32-bit memory access at addr=%lld (PC=%u)",
                     (long long)addr, instPc);
        return false;
    }
    return true;
}

static bool branchTo(vm_t *vm, int32_t offset, uint32_t instPc)
{
    int64_t target = (int64_t)vm->pc + (int64_t)offset;
    if (target < 0 || (uint64_t)target >= (uint64_t)vm->program_size)
    {
        vm_set_error(vm, VM_ERR_PC_OUT_OF_BOUNDS,
                     "Branch target %lld out of bounds (program size %zu) at PC=%u",
                     (long long)target, vm->program_size, instPc);
        return false;
    }
    vm->pc = (uint32_t)target;
    return true;
}
#pragma endregion

#pragma region Execution Tracing
static void formatInstruction(const isa_instruction_t *inst, char *buf, size_t size)
{
    const char *name = isa_opcode_name(inst->opcode);
    switch ((isa_opcode_t)inst->opcode)
    {
    case OP_NOP:
    case OP_HALT:
        snprintf(buf, size, "%s", name);
        break;
    case OP_MOV:
    case OP_NOT:
    case OP_ALLOC:
        snprintf(buf, size, "%s R%u, R%u", name, inst->rd, inst->rs1);
        break;
    case OP_LI:
        snprintf(buf, size, "%s R%u, %d", name, inst->rd, inst->imm);
        break;
    case OP_ADD:
    case OP_SUB:
    case OP_MUL:
    case OP_DIV:
    case OP_AND:
    case OP_OR:
    case OP_XOR:
        snprintf(buf, size, "%s R%u, R%u, R%u", name, inst->rd, inst->rs1, inst->rs2);
        break;
    case OP_ADDI:
    case OP_SHL:
    case OP_SHR:
        snprintf(buf, size, "%s R%u, R%u, %d", name, inst->rd, inst->rs1, inst->imm);
        break;
    case OP_LD:
        snprintf(buf, size, "%s R%u, [R%u%+d]", name, inst->rd, inst->rs1, inst->imm);
        break;
    case OP_ST:
        snprintf(buf, size, "%s R%u, [R%u%+d]", name, inst->rs2, inst->rs1, inst->imm);
        break;
    case OP_JMP:
        snprintf(buf, size, "%s %+d", name, inst->imm);
        break;
    case OP_BEQ:
    case OP_BNE:
    case OP_BLT:
    case OP_BGT:
        snprintf(buf, size, "%s R%u, R%u, %+d", name, inst->rs1, inst->rs2, inst->imm);
        break;
    case OP_PUSH:
    case OP_FREE:
    case OP_OUT:
        snprintf(buf, size, "%s R%u", name, inst->rs1);
        break;
    case OP_POP:
        snprintf(buf, size, "%s R%u", name, inst->rd);
        break;
    default:
        snprintf(buf, size, "%s", name);
        break;
    }
}

static void printTrace(const vm_t *vm,
                       uint32_t instPc,
                       const isa_instruction_t *inst,
                       const uint32_t prevRegs[ISA_NUM_REGISTERS],
                       uint32_t prevSp)
{
    char disasm[64];
    formatInstruction(inst, disasm, sizeof(disasm));

    fprintf(stderr, "[TRACE] PC=%04u (0x%08X) %-20s", instPc, vm->ir, disasm);

    for (size_t i = 0; i < ISA_NUM_REGISTERS; i++)
    {
        if (vm->regs[i] != prevRegs[i])
        {
            fprintf(stderr, " | R%zu: %d->%d",
                    i, (int32_t)prevRegs[i], (int32_t)vm->regs[i]);
        }
    }
    if (vm->sp != prevSp)
    {
        fprintf(stderr, " | SP: %u->%u", prevSp, vm->sp);
    }

    if (inst->opcode == OP_LD || inst->opcode == OP_ST)
    {
        int64_t addr = (int64_t)prevRegs[inst->rs1] + (int64_t)inst->imm;
        fprintf(stderr, " | mem=%lld", (long long)addr);
    }

    if (inst->opcode >= OP_JMP && inst->opcode <= OP_BGT)
    {
        bool taken = (vm->pc != instPc + 1U) || (inst->imm == 0 && inst->opcode == OP_JMP);
        fprintf(stderr, " | %s -> PC=%u", taken ? "TAKEN" : "NOT_TAKEN", vm->pc);
    }

    fprintf(stderr, " | Z=%d N=%d\n",
            vm->flags.zero ? 1 : 0, vm->flags.negative ? 1 : 0);
}
#pragma endregion

#pragma region Fetch Decode Execute
bool vm_step(vm_t *vm)
{
    if (vm->halted)
    {
        return false;
    }

    if (vm->pc >= vm->program_size)
    {
        if (vm->pc == vm->program_size)
        {
            vm_set_error(vm, VM_ERR_NO_HALT,
                         "Program reached end (PC=%u) without HALT", vm->pc);
        }
        else
        {
            vm_set_error(vm, VM_ERR_PC_OUT_OF_BOUNDS,
                         "PC out of bounds: %u (program size %zu)",
                         vm->pc, vm->program_size);
        }
        return false;
    }

    // Fetch
    uint32_t instPc = vm->pc;
    vm->ir = vm->program[vm->pc];
    vm->pc += 1U;

    // Decode
    isa_instruction_t inst;
    isa_decode(vm->ir, &inst);

    if (inst.opcode >= OP_COUNT)
    {
        vm_set_error(vm, VM_ERR_INVALID_OPCODE,
                     "Invalid opcode 0x%02X at PC=%u",
                     inst.opcode, instPc);
        return false;
    }

    if (!isa_validate(&inst))
    {
        vm_set_error(vm, VM_ERR_INVALID_INSTRUCTION,
                     "Malformed instruction 0x%08X (%s) at PC=%u",
                     vm->ir, isa_opcode_name(inst.opcode), instPc);
        return false;
    }

    uint32_t prevRegs[ISA_NUM_REGISTERS] = {0};
    uint32_t prevSp = vm->sp;
    if (vm->trace)
    {
        memcpy(prevRegs, vm->regs, sizeof(prevRegs));
    }

    // Execute
    switch ((isa_opcode_t)inst.opcode)
    {
    case OP_NOP:
        break;

    case OP_HALT:
        vm->halted = true;
        if (vm->trace)
        {
            printTrace(vm, instPc, &inst, prevRegs, prevSp);
        }
        return false;

    case OP_MOV:
        vm->regs[inst.rd] = vm->regs[inst.rs1];
        break;

    case OP_LI:
        vm->regs[inst.rd] = (uint32_t)inst.imm;
        break;

    case OP_ADD:
    {
        uint32_t result = vm->regs[inst.rs1] + vm->regs[inst.rs2];
        vm->regs[inst.rd] = result;
        updateFlags(vm, result);
        break;
    }

    case OP_ADDI:
    {
        uint32_t result = vm->regs[inst.rs1] + (uint32_t)inst.imm;
        vm->regs[inst.rd] = result;
        updateFlags(vm, result);
        break;
    }

    case OP_SUB:
    {
        uint32_t result = vm->regs[inst.rs1] - vm->regs[inst.rs2];
        vm->regs[inst.rd] = result;
        updateFlags(vm, result);
        break;
    }

    case OP_MUL:
    {
        uint32_t result = vm->regs[inst.rs1] * vm->regs[inst.rs2];
        vm->regs[inst.rd] = result;
        updateFlags(vm, result);
        break;
    }

    case OP_DIV:
    {
        int32_t divisor = (int32_t)vm->regs[inst.rs2];
        if (divisor == 0)
        {
            vm_set_error(vm, VM_ERR_DIV_BY_ZERO,
                         "Division by zero at PC=%u", instPc);
            return false;
        }
        int32_t dividend = (int32_t)vm->regs[inst.rs1];
        // Guard INT32_MIN / -1 to avoid signed overflow UB in C
        uint32_t result = (dividend == INT32_MIN && divisor == -1)
                              ? (uint32_t)INT32_MIN
                              : (uint32_t)(dividend / divisor);
        vm->regs[inst.rd] = result;
        updateFlags(vm, result);
        break;
    }

    case OP_AND:
    {
        uint32_t result = vm->regs[inst.rs1] & vm->regs[inst.rs2];
        vm->regs[inst.rd] = result;
        updateFlags(vm, result);
        break;
    }

    case OP_OR:
    {
        uint32_t result = vm->regs[inst.rs1] | vm->regs[inst.rs2];
        vm->regs[inst.rd] = result;
        updateFlags(vm, result);
        break;
    }

    case OP_XOR:
    {
        uint32_t result = vm->regs[inst.rs1] ^ vm->regs[inst.rs2];
        vm->regs[inst.rd] = result;
        updateFlags(vm, result);
        break;
    }

    case OP_NOT:
    {
        uint32_t result = ~vm->regs[inst.rs1];
        vm->regs[inst.rd] = result;
        updateFlags(vm, result);
        break;
    }

    case OP_SHL:
    {
        if (inst.imm < 0 || inst.imm > 31)
        {
            vm_set_error(vm, VM_ERR_INVALID_SHIFT,
                         "Invalid SHL shift amount %d at PC=%u (must be 0..31)",
                         inst.imm, instPc);
            return false;
        }
        uint32_t result = vm->regs[inst.rs1] << (uint32_t)inst.imm;
        vm->regs[inst.rd] = result;
        updateFlags(vm, result);
        break;
    }

    case OP_SHR:
    {
        if (inst.imm < 0 || inst.imm > 31)
        {
            vm_set_error(vm, VM_ERR_INVALID_SHIFT,
                         "Invalid SHR shift amount %d at PC=%u (must be 0..31)",
                         inst.imm, instPc);
            return false;
        }
        uint32_t result = vm->regs[inst.rs1] >> (uint32_t)inst.imm;
        vm->regs[inst.rd] = result;
        updateFlags(vm, result);
        break;
    }

    case OP_LD:
    {
        int64_t addr = (int64_t)vm->regs[inst.rs1] + (int64_t)inst.imm;
        if (!validateMemWordAccess(vm, addr, instPc))
        {
            return false;
        }
        vm->regs[inst.rd] = readU32LE(vm, (uint32_t)addr);
        break;
    }

    case OP_ST:
    {
        int64_t addr = (int64_t)vm->regs[inst.rs1] + (int64_t)inst.imm;
        if (!validateMemWordAccess(vm, addr, instPc))
        {
            return false;
        }
        writeU32LE(vm, (uint32_t)addr, vm->regs[inst.rs2]);
        break;
    }

    case OP_JMP:
        if (!branchTo(vm, inst.imm, instPc))
        {
            return false;
        }
        break;

    case OP_BEQ:
        if (vm->regs[inst.rs1] == vm->regs[inst.rs2])
        {
            if (!branchTo(vm, inst.imm, instPc))
            {
                return false;
            }
        }
        break;

    case OP_BNE:
        if (vm->regs[inst.rs1] != vm->regs[inst.rs2])
        {
            if (!branchTo(vm, inst.imm, instPc))
            {
                return false;
            }
        }
        break;

    case OP_BLT:
        if ((int32_t)vm->regs[inst.rs1] < (int32_t)vm->regs[inst.rs2])
        {
            if (!branchTo(vm, inst.imm, instPc))
            {
                return false;
            }
        }
        break;

    case OP_BGT:
        if ((int32_t)vm->regs[inst.rs1] > (int32_t)vm->regs[inst.rs2])
        {
            if (!branchTo(vm, inst.imm, instPc))
            {
                return false;
            }
        }
        break;

    case OP_PUSH:
        if ((vm->sp & 3U) != 0U)
        {
            vm_set_error(vm, VM_ERR_MEM_UNALIGNED,
                         "Unaligned SP=0x%08X during PUSH at PC=%u",
                         vm->sp, instPc);
            return false;
        }
        if (vm->sp < VM_STACK_START + 4U || vm->sp > VM_STACK_TOP)
        {
            vm_set_error(vm, VM_ERR_STACK_OVERFLOW,
                         "Stack overflow (SP=%u) at PC=%u",
                         vm->sp, instPc);
            return false;
        }
        vm->sp -= 4U;
        writeU32LE(vm, vm->sp, vm->regs[inst.rs1]);
        break;

    case OP_POP:
        if ((vm->sp & 3U) != 0U)
        {
            vm_set_error(vm, VM_ERR_MEM_UNALIGNED,
                         "Unaligned SP=0x%08X during POP at PC=%u",
                         vm->sp, instPc);
            return false;
        }
        if (vm->sp + 4U > VM_STACK_TOP || vm->sp < VM_STACK_START)
        {
            vm_set_error(vm, VM_ERR_STACK_UNDERFLOW,
                         "Stack underflow (SP=%u) at PC=%u",
                         vm->sp, instPc);
            return false;
        }
        vm->regs[inst.rd] = readU32LE(vm, vm->sp);
        vm->sp += 4U;
        break;

    case OP_ALLOC:
    {
        uint32_t reqSize = vm->regs[inst.rs1];
        uint32_t addr = memory_alloc(vm, reqSize);
        if (addr == 0U)
        {
            vm_set_error(vm, VM_ERR_ALLOC_FAILED,
                         "Heap allocation of %u bytes failed at PC=%u",
                         reqSize, instPc);
            return false;
        }
        vm->regs[inst.rd] = addr;
        break;
    }

    case OP_FREE:
    {
        uint32_t addr = vm->regs[inst.rs1];
        mem_free_status_t st = memory_free(vm, addr);
        if (st != MEM_FREE_OK)
        {
            const char *reason = (st == MEM_FREE_DOUBLE_FREE)
                                     ? "double free"
                                     : ((st == MEM_FREE_CORRUPT_HEAP)
                                            ? "corrupt heap metadata"
                                            : "invalid guest address");
            vm_set_error(vm, VM_ERR_INVALID_FREE,
                         "FREE failed (%s) for addr=%u at PC=%u",
                         reason, addr, instPc);
            return false;
        }
        break;
    }

    case OP_OUT:
        printf("%d\n", (int32_t)vm->regs[inst.rs1]);
        break;

    default:
        vm_set_error(vm, VM_ERR_UNIMPLEMENTED,
                     "Opcode %s (0x%02X) not yet implemented",
                     isa_opcode_name(inst.opcode), inst.opcode);
        return false;
    }

    if (vm->trace)
    {
        printTrace(vm, instPc, &inst, prevRegs, prevSp);
    }

    return true;
}

vm_error_t vm_run(vm_t *vm)
{
    while (!vm->halted)
    {
        vm_step(vm);
    }
    return vm->error;
}
#pragma endregion
