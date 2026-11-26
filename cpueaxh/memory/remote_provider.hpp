#pragma once

#if !defined(CPUEAXH_PLATFORM_KERNEL) && !defined(_KERNEL_MODE)
#include <windows.h>
#include "../cpueaxh_platform.hpp"
#include "manager.hpp"

struct CPUEAXH_REMOTE_PROCESS_STATE {
    HANDLE process_handle;
    bool copy_on_write;
    bool active;
};

inline void remote_provider_init(CPUEAXH_REMOTE_PROCESS_STATE* state) {
    if (state) {
        state->process_handle = NULL;
        state->copy_on_write = true;
        state->active = false;
    }
}

// Fetches a page on-demand from the attached remote process into the memory manager
inline bool remote_provider_fetch_page(CPUEAXH_REMOTE_PROCESS_STATE* state, MEMORY_MANAGER* mgr, uint64_t page_addr) {
    if (!state || !state->active || !state->process_handle || !mgr) {
        return false;
    }

    const uint64_t aligned_addr = align_down_page(page_addr);

    // Check if the page is already mapped in our local memory manager
    MM_ACCESS_INFO info = {};
    if (mm_query(mgr, aligned_addr, &info) && info.mapped) {
        return true;
    }

    // Query remote memory attributes
    MEMORY_BASIC_INFORMATION mbi = {};
    if (VirtualQueryEx(state->process_handle, (LPCVOID)aligned_addr, &mbi, sizeof(mbi)) == 0) {
        return false;
    }

    if (mbi.State != MEM_COMMIT) {
        return false;
    }

    uint32_t perms = 0;
    if (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) {
        perms |= MM_PROT_READ;
    }
    if (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) {
        perms |= MM_PROT_WRITE;
    }
    if (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) {
        perms |= MM_PROT_EXEC;
    }

    if (perms == 0) {
        return false;
    }

    if (!mm_map_internal(mgr, aligned_addr, CPUEAXH_PAGE_SIZE, perms)) {
        return false;
    }

    if (mm_query(mgr, aligned_addr, &info) && info.mapped && info.ptr) {
        SIZE_T bytes_read = 0;
        if (ReadProcessMemory(state->process_handle, (LPCVOID)aligned_addr, info.ptr, CPUEAXH_PAGE_SIZE, &bytes_read)) {
            return true;
        }
    }

    return false;
}

inline bool remote_provider_sync_write(CPUEAXH_REMOTE_PROCESS_STATE* state, uint64_t address, const void* buffer, size_t size) {
    if (!state || !state->active || !state->process_handle || state->copy_on_write || !buffer || size == 0) {
        return false;
    }
    SIZE_T bytes_written = 0;
    return WriteProcessMemory(state->process_handle, (LPVOID)address, buffer, size, &bytes_written) != 0;
}

#endif // !CPUEAXH_PLATFORM_KERNEL
