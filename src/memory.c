#include "memory.h"

#define TAG_FREE_BIT      0x01U
#define TAG_PREV_FREE_BIT 0x02U
#define TAG_SIZE_MASK     (~0x03U)

#pragma region Helper Functions
static inline uint32_t heapReadU32(const vm_t *vm, uint32_t addr)
{
    return ((uint32_t)vm->ram[addr]) |
           ((uint32_t)vm->ram[addr + 1U] << 8) |
           ((uint32_t)vm->ram[addr + 2U] << 16) |
           ((uint32_t)vm->ram[addr + 3U] << 24);
}

static inline void heapWriteU32(vm_t *vm, uint32_t addr, uint32_t value)
{
    vm->ram[addr]      = (uint8_t)(value & 0xFFU);
    vm->ram[addr + 1U] = (uint8_t)((value >> 8) & 0xFFU);
    vm->ram[addr + 2U] = (uint8_t)((value >> 16) & 0xFFU);
    vm->ram[addr + 3U] = (uint8_t)((value >> 24) & 0xFFU);
}

static inline uint32_t blockPayloadSize(uint32_t tag)
{
    return tag & TAG_SIZE_MASK;
}

static inline bool blockIsFree(uint32_t tag)
{
    return (tag & TAG_FREE_BIT) != 0U;
}

static inline bool blockPrevFree(uint32_t tag)
{
    return (tag & TAG_PREV_FREE_BIT) != 0U;
}

static inline uint32_t makeTag(uint32_t payloadSize, bool isFree, bool prevFree)
{
    uint32_t tag = payloadSize & TAG_SIZE_MASK;
    if (isFree)
    {
        tag |= TAG_FREE_BIT;
    }
    if (prevFree)
    {
        tag |= TAG_PREV_FREE_BIT;
    }
    return tag;
}

static inline void writeBlockTags(vm_t *vm, uint32_t blockAddr,
                                  uint32_t payloadSize, bool isFree, bool prevFree)
{
    uint32_t tag = makeTag(payloadSize, isFree, prevFree);
    heapWriteU32(vm, blockAddr, tag);
    uint32_t footerAddr = blockAddr + MEM_BLOCK_HEADER_SIZE + payloadSize;
    heapWriteU32(vm, footerAddr, makeTag(payloadSize, isFree, false));
}

static bool validBlockAt(const vm_t *vm, uint32_t blockAddr, uint32_t *outSize)
{
    if (blockAddr < VM_HEAP_START ||
        blockAddr + MEM_BLOCK_OVERHEAD > MEM_HEAP_END ||
        (blockAddr & 3U) != 0U)
    {
        return false;
    }
    uint32_t hdr = heapReadU32(vm, blockAddr);
    uint32_t payloadSize = blockPayloadSize(hdr);
    if (payloadSize < MEM_MIN_PAYLOAD_SIZE ||
        payloadSize > VM_HEAP_SIZE - MEM_BLOCK_OVERHEAD ||
        blockAddr + MEM_BLOCK_OVERHEAD + payloadSize > MEM_HEAP_END)
    {
        return false;
    }
    *outSize = payloadSize;
    return true;
}

static void setNextPrevFree(vm_t *vm, uint32_t blockAddr, uint32_t payloadSize, bool prevFree)
{
    uint32_t nextAddr = blockAddr + MEM_BLOCK_OVERHEAD + payloadSize;
    if (nextAddr >= MEM_HEAP_END)
    {
        return;
    }
    uint32_t nextHdr = heapReadU32(vm, nextAddr);
    uint32_t updated = (nextHdr & ~TAG_PREV_FREE_BIT) | (prevFree ? TAG_PREV_FREE_BIT : 0U);
    heapWriteU32(vm, nextAddr, updated);
}

static uint32_t tryCoalesceBackward(vm_t *vm, uint32_t blockAddr, uint32_t *ioSize)
{
    uint32_t prevFooter = heapReadU32(vm, blockAddr - MEM_BLOCK_FOOTER_SIZE);
    uint32_t prevSize = blockPayloadSize(prevFooter);
    if (prevSize < MEM_MIN_PAYLOAD_SIZE ||
        blockAddr < VM_HEAP_START + MEM_BLOCK_OVERHEAD + prevSize)
    {
        return blockAddr;
    }

    uint32_t prevAddr = blockAddr - MEM_BLOCK_OVERHEAD - prevSize;
    uint32_t prevHdr = heapReadU32(vm, prevAddr);
    if (!blockIsFree(prevHdr))
    {
        return blockAddr;
    }

    uint32_t mergedSize = prevSize + MEM_BLOCK_OVERHEAD + *ioSize;
    bool prevPrevFree = blockPrevFree(prevHdr);
    writeBlockTags(vm, prevAddr, mergedSize, true, prevPrevFree);

    *ioSize = mergedSize;
    return prevAddr;
}

static void tryCoalesceForward(vm_t *vm, uint32_t blockAddr, uint32_t *ioSize)
{
    uint32_t nextAddr = blockAddr + MEM_BLOCK_OVERHEAD + *ioSize;
    if (nextAddr >= MEM_HEAP_END)
    {
        return;
    }

    uint32_t nextSize = 0;
    if (!validBlockAt(vm, nextAddr, &nextSize))
    {
        return;
    }
    uint32_t nextHdr = heapReadU32(vm, nextAddr);
    if (!blockIsFree(nextHdr))
    {
        return;
    }

    uint32_t currHdr = heapReadU32(vm, blockAddr);
    bool currPrevFree = blockPrevFree(currHdr);
    uint32_t mergedSize = *ioSize + MEM_BLOCK_OVERHEAD + nextSize;
    writeBlockTags(vm, blockAddr, mergedSize, true, currPrevFree);
    *ioSize = mergedSize;
}
#pragma endregion

#pragma region Core Functions
void memory_init(vm_t *vm)
{
    uint32_t initialPayload = VM_HEAP_SIZE - MEM_BLOCK_OVERHEAD;
    writeBlockTags(vm, VM_HEAP_START, initialPayload, true, false);
}

uint32_t memory_alloc(vm_t *vm, uint32_t size)
{
    if (size == 0U || size > VM_HEAP_SIZE - MEM_BLOCK_OVERHEAD)
    {
        return 0U;
    }

    // Align payload to 4 bytes so LD/ST word accesses stay aligned
    uint32_t req = (size + 3U) & ~3U;
    if (req < MEM_MIN_PAYLOAD_SIZE)
    {
        req = MEM_MIN_PAYLOAD_SIZE;
    }

    uint32_t curr = VM_HEAP_START;
    while (curr < MEM_HEAP_END)
    {
        uint32_t bSize = 0;
        if (!validBlockAt(vm, curr, &bSize))
        {
            return 0U;
        }
        uint32_t hdr = heapReadU32(vm, curr);
        bool isFree = blockIsFree(hdr);
        bool prevFree = blockPrevFree(hdr);

        if (isFree && bSize >= req)
        {
            if (bSize >= req + MEM_MIN_BLOCK_SIZE)
            {
                // Split block into allocated prefix and free remainder
                writeBlockTags(vm, curr, req, false, prevFree);

                uint32_t remAddr = curr + MEM_BLOCK_OVERHEAD + req;
                uint32_t remSize = bSize - req - MEM_BLOCK_OVERHEAD;
                writeBlockTags(vm, remAddr, remSize, true, false);
                setNextPrevFree(vm, remAddr, remSize, true);
            }
            else
            {
                writeBlockTags(vm, curr, bSize, false, prevFree);
                setNextPrevFree(vm, curr, bSize, false);
            }
            return curr + MEM_BLOCK_HEADER_SIZE;
        }

        curr += MEM_BLOCK_OVERHEAD + bSize;
    }

    return 0U;
}

mem_free_status_t memory_free(vm_t *vm, uint32_t guest_addr)
{
    if (guest_addr < VM_HEAP_START + MEM_BLOCK_HEADER_SIZE ||
        guest_addr >= MEM_HEAP_END - MEM_BLOCK_FOOTER_SIZE ||
        (guest_addr & 3U) != 0U)
    {
        return MEM_FREE_INVALID_ADDR;
    }

    uint32_t targetBlock = guest_addr - MEM_BLOCK_HEADER_SIZE;

    // Walk block headers to ensure guest_addr is a genuine allocation start
    uint32_t curr = VM_HEAP_START;
    bool found = false;
    uint32_t currSize = 0;
    while (curr < MEM_HEAP_END)
    {
        uint32_t bSize = 0;
        if (!validBlockAt(vm, curr, &bSize))
        {
            return MEM_FREE_CORRUPT_HEAP;
        }
        if (curr == targetBlock)
        {
            found = true;
            currSize = bSize;
            break;
        }
        if (curr > targetBlock)
        {
            return MEM_FREE_INVALID_ADDR;
        }
        curr += MEM_BLOCK_OVERHEAD + bSize;
    }

    if (!found)
    {
        return MEM_FREE_INVALID_ADDR;
    }

    uint32_t hdr = heapReadU32(vm, targetBlock);
    if (blockIsFree(hdr))
    {
        return MEM_FREE_DOUBLE_FREE;
    }

    bool prevFree = blockPrevFree(hdr);
    writeBlockTags(vm, targetBlock, currSize, true, prevFree);

    if (targetBlock > VM_HEAP_START && prevFree)
    {
        targetBlock = tryCoalesceBackward(vm, targetBlock, &currSize);
    }
    tryCoalesceForward(vm, targetBlock, &currSize);
    setNextPrevFree(vm, targetBlock, currSize, true);

    return MEM_FREE_OK;
}
#pragma endregion

#pragma region Diagnostics
void memory_heap_stats(const vm_t *vm,
                       uint32_t *out_free_blocks,
                       uint32_t *out_used_blocks,
                       uint32_t *out_free_bytes)
{
    uint32_t freeBlocks = 0;
    uint32_t usedBlocks = 0;
    uint32_t freeBytes = 0;

    uint32_t curr = VM_HEAP_START;
    while (curr < MEM_HEAP_END)
    {
        uint32_t bSize = 0;
        if (!validBlockAt(vm, curr, &bSize))
        {
            break;
        }
        uint32_t hdr = heapReadU32(vm, curr);
        if (blockIsFree(hdr))
        {
            freeBlocks++;
            freeBytes += bSize;
        }
        else
        {
            usedBlocks++;
        }
        curr += MEM_BLOCK_OVERHEAD + bSize;
    }

    if (out_free_blocks)
    {
        *out_free_blocks = freeBlocks;
    }
    if (out_used_blocks)
    {
        *out_used_blocks = usedBlocks;
    }
    if (out_free_bytes)
    {
        *out_free_bytes = freeBytes;
    }
}
#pragma endregion
