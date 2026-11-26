#pragma once

#if !defined(CPUEAXH_PLATFORM_KERNEL) && !defined(_KERNEL_MODE)
#include <stdio.h>
#include <string.h>
#include "../cpueaxh.hpp"
#include "../cpu/decoder_zydis.hpp"

struct CPUEAXH_TRACE_ENTRY {
    uint64_t rip;
    uint8_t  bytes[15];
    uint8_t  length;
    char     disasm[96];
    uint64_t regs_before[16];
    uint64_t regs_after[16];
    uint64_t mem_addr;
    uint64_t mem_val;
    uint8_t  mem_size;
    uint8_t  mem_is_write;
    uint8_t  has_mem_access;
};

typedef void (*cpueaxh_trace_cb_t)(const CPUEAXH_TRACE_ENTRY* entry, void* user_data);

struct CPUEAXH_TRACER {
    bool active;
    cpueaxh_trace_cb_t callback;
    void* user_data;
    CPUEAXH_TRACE_ENTRY* ring_buffer;
    size_t capacity;
    size_t count;
    size_t head;
};

inline void tracer_init(CPUEAXH_TRACER* tracer, size_t capacity = 8192) {
    if (!tracer) return;
    tracer->active = false;
    tracer->callback = nullptr;
    tracer->user_data = nullptr;
    tracer->capacity = capacity;
    tracer->count = 0;
    tracer->head = 0;
    tracer->ring_buffer = capacity > 0 ? new CPUEAXH_TRACE_ENTRY[capacity] : nullptr;
}

inline void tracer_free(CPUEAXH_TRACER* tracer) {
    if (!tracer) return;
    if (tracer->ring_buffer) {
        delete[] tracer->ring_buffer;
        tracer->ring_buffer = nullptr;
    }
    tracer->capacity = 0;
    tracer->count = 0;
    tracer->active = false;
}

inline void tracer_record(CPUEAXH_TRACER* tracer, const CPUEAXH_TRACE_ENTRY* entry) {
    if (!tracer || !tracer->active || !entry) return;

    if (tracer->callback) {
        tracer->callback(entry, tracer->user_data);
    }

    if (tracer->ring_buffer && tracer->capacity > 0) {
        tracer->ring_buffer[tracer->head] = *entry;
        tracer->head = (tracer->head + 1) % tracer->capacity;
        if (tracer->count < tracer->capacity) {
            tracer->count++;
        }
    }
}

inline bool tracer_dump_json(const CPUEAXH_TRACER* tracer, const char* filepath) {
    if (!tracer || !tracer->ring_buffer || !filepath) return false;

    FILE* fp = nullptr;
    fopen_s(&fp, filepath, "w");
    if (!fp) return false;

    fprintf(fp, "[\n");
    size_t start = (tracer->count == tracer->capacity) ? tracer->head : 0;
    for (size_t i = 0; i < tracer->count; ++i) {
        size_t idx = (start + i) % tracer->capacity;
        const auto& e = tracer->ring_buffer[idx];

        fprintf(fp, "  {\n");
        fprintf(fp, "    \"rip\": \"0x%llX\",\n", (unsigned long long)e.rip);
        fprintf(fp, "    \"length\": %u,\n", e.length);
        fprintf(fp, "    \"disasm\": \"%s\",\n", e.disasm);

        fprintf(fp, "    \"bytes\": \"");
        for (uint8_t b = 0; b < e.length; ++b) {
            fprintf(fp, "%02X", e.bytes[b]);
        }
        fprintf(fp, "\",\n");

        fprintf(fp, "    \"regs\": {\n");
        fprintf(fp, "      \"rax\": \"0x%llX\", \"rbx\": \"0x%llX\", \"rcx\": \"0x%llX\", \"rdx\": \"0x%llX\",\n",
                (unsigned long long)e.regs_after[0], (unsigned long long)e.regs_after[3],
                (unsigned long long)e.regs_after[1], (unsigned long long)e.regs_after[2]);
        fprintf(fp, "      \"rsp\": \"0x%llX\", \"rbp\": \"0x%llX\", \"rsi\": \"0x%llX\", \"rdi\": \"0x%llX\"\n",
                (unsigned long long)e.regs_after[4], (unsigned long long)e.regs_after[5],
                (unsigned long long)e.regs_after[6], (unsigned long long)e.regs_after[7]);
        fprintf(fp, "    }");

        if (e.has_mem_access) {
            fprintf(fp, ",\n    \"mem\": {\n");
            fprintf(fp, "      \"addr\": \"0x%llX\", \"size\": %u, \"val\": \"0x%llX\", \"is_write\": %s\n",
                    (unsigned long long)e.mem_addr, e.mem_size, (unsigned long long)e.mem_val,
                    e.mem_is_write ? "true" : "false");
            fprintf(fp, "    }\n");
        } else {
            fprintf(fp, "\n");
        }

        fprintf(fp, "  }%s\n", (i + 1 < tracer->count) ? "," : "");
    }
    fprintf(fp, "]\n");
    fclose(fp);
    return true;
}

#endif // !CPUEAXH_PLATFORM_KERNEL
