#pragma once

#include "../cpueaxh_platform.hpp"
#include "manager.hpp"

#define HEAP_MAGIC_ALLOC 0x48454150u // "HEAP"
#define HEAP_MAGIC_FREE  0x46524545u // "FREE"
#define HEAP_CANARY_HEAD 0xDEADBEEFu
#define HEAP_CANARY_TAIL 0xFEEDF00Du
#define HEAP_ALIGNMENT   16u

struct cpueaxh_heap_chunk {
    uint32_t magic;
    uint32_t is_free;
    uint64_t payload_size;
    uint64_t total_size;
    uint32_t canary_head;
    uint32_t flags;
};

struct cpueaxh_heap {
    uint64_t base_address;
    size_t current_size;
    size_t max_size;
    uint32_t flags;
    size_t total_allocations;
    size_t active_allocations;
};

#define CPUEAXH_HEAP_FLAG_CANARY 0x01u
#define CPUEAXH_HEAP_FLAG_ZERO   0x02u

inline uint64_t heap_align_up(uint64_t val, uint64_t align) {
    return (val + align - 1) & ~(align - 1);
}

inline bool heap_init(cpueaxh_heap* heap, uint64_t base, size_t initial_size, size_t max_size, uint32_t flags) {
    if (!heap || initial_size == 0 || initial_size > max_size) {
        return false;
    }
    heap->base_address = base;
    heap->current_size = initial_size;
    heap->max_size = max_size;
    heap->flags = flags;
    heap->total_allocations = 0;
    heap->active_allocations = 0;
    return true;
}
