#ifndef MVM32_VM_H
#define MVM32_VM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "isa.h"

#define VM_RAM_SIZE       4096U
#define VM_STATIC_START   0U
#define VM_STATIC_SIZE    512U
#define VM_HEAP_START     512U
#define VM_HEAP_SIZE      3072U
#define VM_STACK_START    3584U
#define VM_STACK_SIZE     512U
#define VM_STACK_TOP      VM_RAM_SIZE

typedef enum
{
    VM_OK = 0,
    VM_ERR_INVALID_OPCODE,
    VM_ERR_INVALID_INSTRUCTION,
    VM_ERR_INVALID_REGISTER,
    VM_ERR_PC_OUT_OF_BOUNDS,
    VM_ERR_NO_HALT,
    VM_ERR_DIV_BY_ZERO,
    VM_ERR_INVALID_SHIFT,
    VM_ERR_MEM_OUT_OF_BOUNDS,
    VM_ERR_MEM_UNALIGNED,
    VM_ERR_STACK_OVERFLOW,
    VM_ERR_STACK_UNDERFLOW,
    VM_ERR_ALLOC_FAILED,
    VM_ERR_INVALID_FREE,
    VM_ERR_IO,
    VM_ERR_UNIMPLEMENTED
} vm_error_t;

typedef struct
{
    bool zero;
    bool negative;
} vm_flags_t;

typedef struct
{
    uint32_t regs[ISA_NUM_REGISTERS];
    uint32_t pc;
    uint32_t ir;
    uint32_t sp;
    vm_flags_t flags;

    uint8_t ram[VM_RAM_SIZE];

    uint32_t *program;
    size_t program_size;

    bool halted;
    bool trace;
    vm_error_t error;
    char error_msg[128];
} vm_t;

void vm_init(vm_t *vm);
void vm_destroy(vm_t *vm);
bool vm_load_program(vm_t *vm, const uint32_t *code, size_t count);
bool vm_step(vm_t *vm);
vm_error_t vm_run(vm_t *vm);
void vm_set_error(vm_t *vm, vm_error_t err, const char *fmt, ...);
const char *vm_error_string(vm_error_t err);
void vm_dump_registers(const vm_t *vm);

#endif // MVM32_VM_H
