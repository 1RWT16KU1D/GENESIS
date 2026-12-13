#ifndef MVM32_MEMORY_H
#define MVM32_MEMORY_H

#include <stdbool.h>
#include <stdint.h>

#include "vm.h"

#define MEM_BLOCK_HEADER_SIZE 4U
#define MEM_BLOCK_FOOTER_SIZE 4U
#define MEM_BLOCK_OVERHEAD    (MEM_BLOCK_HEADER_SIZE + MEM_BLOCK_FOOTER_SIZE)
#define MEM_MIN_PAYLOAD_SIZE  4U
#define MEM_MIN_BLOCK_SIZE    (MEM_BLOCK_OVERHEAD + MEM_MIN_PAYLOAD_SIZE)
#define MEM_HEAP_END          (VM_HEAP_START + VM_HEAP_SIZE)

typedef enum
{
    MEM_FREE_OK = 0,
    MEM_FREE_INVALID_ADDR,
    MEM_FREE_DOUBLE_FREE,
    MEM_FREE_CORRUPT_HEAP
} mem_free_status_t;

void memory_init(vm_t *vm);
uint32_t memory_alloc(vm_t *vm, uint32_t size);
mem_free_status_t memory_free(vm_t *vm, uint32_t guest_addr);
void memory_heap_stats(const vm_t *vm,
                       uint32_t *out_free_blocks,
                       uint32_t *out_used_blocks,
                       uint32_t *out_free_bytes);

#endif // MVM32_MEMORY_H
