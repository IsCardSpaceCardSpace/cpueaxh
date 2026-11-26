#pragma once

#include "../cpueaxh_platform.hpp"
#include "../cpu/def.h"
#include "../memory/manager.hpp"
#include <vector>
#include <cstring>

#if !defined(CPUEAXH_PLATFORM_KERNEL) && !defined(_KERNEL_MODE)

struct CPUEAXH_SNAPSHOT_REGION {
    uint64_t base;
    uint64_t size;
    uint32_t perms;
    uint32_t cpu_attrs;
    bool external;
    std::vector<uint8_t> data;
};

struct CPUEAXH_SNAPSHOT_PATCH {
    uint64_t handle;
    uint64_t address;
    uint64_t size;
    std::vector<uint8_t> data;
};

struct cpueaxh_snapshot {
    CPU_CONTEXT context;
    std::vector<CPUEAXH_SNAPSHOT_REGION> regions;
    std::vector<CPUEAXH_SNAPSHOT_PATCH> patches;
    uint64_t next_patch_handle;
};

inline cpueaxh_snapshot* snapshot_create(CPU_CONTEXT* ctx) {
    if (!ctx || !ctx->mem_mgr) {
        return nullptr;
    }

    auto* snap = new cpueaxh_snapshot();
    std::memcpy(&snap->context, ctx, sizeof(CPU_CONTEXT));

    MEMORY_MANAGER* mm = ctx->mem_mgr;
    snap->regions.reserve(mm->region_count);

    for (size_t i = 0; i < mm->region_count; ++i) {
        MEMORY_REGION* r = &mm->regions[i];
        CPUEAXH_SNAPSHOT_REGION sr;
        sr.base = r->base;
        sr.size = r->size;
        sr.perms = r->perms;
        sr.cpu_attrs = r->cpu_attrs;
        sr.external = r->external;
        if (r->data && r->size > 0) {
            sr.data.resize((size_t)r->size);
            std::memcpy(sr.data.data(), r->data, (size_t)r->size);
        }
        snap->regions.push_back(std::move(sr));
    }

    if (mm->patches && mm->patch_count > 0) {
        snap->patches.reserve(mm->patch_count);
        for (size_t i = 0; i < mm->patch_count; ++i) {
            MM_PATCH_ENTRY* p = &mm->patches[i];
            CPUEAXH_SNAPSHOT_PATCH sp;
            sp.handle = p->handle;
            sp.address = p->address;
            sp.size = p->size;
            if (p->data && p->size > 0) {
                sp.data.resize((size_t)p->size);
                std::memcpy(sp.data.data(), p->data, (size_t)p->size);
            }
            snap->patches.push_back(std::move(sp));
        }
    }
    snap->next_patch_handle = mm->next_patch_handle;

    return snap;
}

inline bool snapshot_restore(CPU_CONTEXT* ctx, const cpueaxh_snapshot* snap) {
    if (!ctx || !ctx->mem_mgr || !snap) {
        return false;
    }

    MEMORY_MANAGER* mm = ctx->mem_mgr;

    // 1. Preserve critical internal host-side pointers
    MEMORY_MANAGER* saved_mgr = ctx->mem_mgr;
    cpueaxh_engine* saved_owner = ctx->owner_engine;
    InstCache* saved_cache = ctx->inst_cache;

    // 2. Restore entire register context (GPRs, flags, RIP, RSP, SSE/AVX, x87 FPU)
    std::memcpy(ctx, &snap->context, sizeof(CPU_CONTEXT));
    ctx->mem_mgr = saved_mgr;
    ctx->owner_engine = saved_owner;
    ctx->inst_cache = saved_cache;

    // 3. Restore all memory region contents and permissions
    for (const auto& sr : snap->regions) {
        MEMORY_REGION* target_r = nullptr;
        for (size_t i = 0; i < mm->region_count; ++i) {
            if (mm->regions[i].base == sr.base && mm->regions[i].size == sr.size) {
                target_r = &mm->regions[i];
                break;
            }
        }

        if (target_r && target_r->data && !sr.data.empty()) {
            std::memcpy(target_r->data, sr.data.data(), sr.data.size());
            target_r->perms = sr.perms;
            target_r->cpu_attrs = sr.cpu_attrs;
        } else {
            mm_map_internal(mm, sr.base, sr.size, sr.perms);
            for (size_t i = 0; i < mm->region_count; ++i) {
                if (mm->regions[i].base == sr.base) {
                    if (mm->regions[i].data && !sr.data.empty()) {
                        std::memcpy(mm->regions[i].data, sr.data.data(), sr.data.size());
                    }
                    break;
                }
            }
        }
    }

    // 4. Invalidate translation & page caches
    CPUEAXH_MEMSET(mm->page_cache, 0, sizeof(mm->page_cache));
    mm_bump_code_version(mm);

    return true;
}

inline void snapshot_destroy(cpueaxh_snapshot* snap) {
    delete snap;
}

#endif // !CPUEAXH_PLATFORM_KERNEL
