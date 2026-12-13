#include "vm.h"
#include "memory.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma region Lifecycle
void vm_init(vm_t *vm)
{
    memset(vm, 0, sizeof(*vm));
    vm->sp = VM_STACK_TOP;
    vm->error = VM_OK;
    memory_init(vm);
}

void vm_destroy(vm_t *vm)
{
    free(vm->program);
    vm->program = NULL;
    vm->program_size = 0;
}

bool vm_load_program(vm_t *vm, const uint32_t *code, size_t count)
{
    if (count == 0 || code == NULL)
    {
        vm_set_error(vm, VM_ERR_IO, "Cannot load empty program");
        return false;
    }

    uint32_t *copy = malloc(count * sizeof(uint32_t));
    if (copy == NULL)
    {
        vm_set_error(vm, VM_ERR_IO, "Host allocation failed for program");
        return false;
    }

    memcpy(copy, code, count * sizeof(uint32_t));
    free(vm->program);
    vm->program = copy;
    vm->program_size = count;
    vm->pc = 0;
    vm->ir = 0;
    vm->sp = VM_STACK_TOP;
    vm->halted = false;
    vm->error = VM_OK;
    vm->error_msg[0] = '\0';
    return true;
}
#pragma endregion

#pragma region Diagnostics and Errors
void vm_set_error(vm_t *vm, vm_error_t err, const char *fmt, ...)
{
    vm->error = err;
    vm->halted = true;

    va_list args;
    va_start(args, fmt);
    vsnprintf(vm->error_msg, sizeof(vm->error_msg), fmt, args);
    va_end(args);
}

const char *vm_error_string(vm_error_t err)
{
    switch (err)
    {
    case VM_OK:                      return "OK";
    case VM_ERR_INVALID_OPCODE:      return "INVALID_OPCODE";
    case VM_ERR_INVALID_INSTRUCTION: return "INVALID_INSTRUCTION";
    case VM_ERR_INVALID_REGISTER:    return "INVALID_REGISTER";
    case VM_ERR_PC_OUT_OF_BOUNDS:    return "PC_OUT_OF_BOUNDS";
    case VM_ERR_NO_HALT:             return "NO_HALT";
    case VM_ERR_DIV_BY_ZERO:         return "DIV_BY_ZERO";
    case VM_ERR_INVALID_SHIFT:       return "INVALID_SHIFT";
    case VM_ERR_MEM_OUT_OF_BOUNDS:   return "MEM_OUT_OF_BOUNDS";
    case VM_ERR_MEM_UNALIGNED:       return "MEM_UNALIGNED";
    case VM_ERR_STACK_OVERFLOW:      return "STACK_OVERFLOW";
    case VM_ERR_STACK_UNDERFLOW:     return "STACK_UNDERFLOW";
    case VM_ERR_ALLOC_FAILED:        return "ALLOC_FAILED";
    case VM_ERR_INVALID_FREE:        return "INVALID_FREE";
    case VM_ERR_IO:                  return "IO_ERROR";
    case VM_ERR_UNIMPLEMENTED:       return "UNIMPLEMENTED_OPCODE";
    default:                         return "UNKNOWN_ERROR";
    }
}

void vm_dump_registers(const vm_t *vm)
{
    printf("=== MVM-32 Register Dump ===\n");
    for (size_t i = 0; i < ISA_NUM_REGISTERS; i++)
    {
        printf("R%zu: 0x%08X (%d)\n", i, vm->regs[i], (int32_t)vm->regs[i]);
    }
    printf("PC: 0x%08X (%u)\n", vm->pc, vm->pc);
    printf("IR: 0x%08X\n", vm->ir);
    printf("SP: 0x%08X (%u)\n", vm->sp, vm->sp);
    printf("Flags: Z=%d N=%d\n", vm->flags.zero ? 1 : 0, vm->flags.negative ? 1 : 0);
    printf("State: %s", vm->halted ? "HALTED" : "RUNNING");
    if (vm->error != VM_OK)
    {
        printf(" (ERROR: %s - %s)", vm_error_string(vm->error), vm->error_msg);
    }
    printf("\n");
}
#pragma endregion
