#pragma once

#if !defined(CPUEAXH_PLATFORM_KERNEL) && !defined(_KERNEL_MODE)

#ifndef ZYDIS_STATIC_BUILD
#define ZYDIS_STATIC_BUILD
#endif
#ifndef ZYCORE_STATIC_BUILD
#define ZYCORE_STATIC_BUILD
#endif

#include <Zydis/Zydis.h>

#if defined(_MSC_VER)
#if defined(_DEBUG)
#pragma comment(lib, "../third_party/zydis/build/Debug/Zydis.lib")
#pragma comment(lib, "../third_party/zydis/build/zycore/Debug/Zycore.lib")
#else
#pragma comment(lib, "../third_party/zydis/build/Release/Zydis.lib")
#pragma comment(lib, "../third_party/zydis/build/zycore/Release/Zycore.lib")
#endif
#endif

#include "def.h"
#include "decoded.hpp"

inline void cpu_decode_instruction(CPU_CONTEXT* ctx, const uint8_t* buf, int fetched, DecodedInst* dec);

inline bool zydis_disassemble_at(uint64_t address, const uint8_t* bytes, size_t length, bool is_64bit,
                                 char* out_text, size_t max_text_len, size_t* out_inst_len = nullptr) {
    if (!bytes || length == 0 || !out_text || max_text_len == 0) {
        return false;
    }

    ZydisDisassembledInstruction instruction;
    const ZydisMachineMode mode = is_64bit ? ZYDIS_MACHINE_MODE_LONG_64 : ZYDIS_MACHINE_MODE_LEGACY_32;

    if (ZYAN_SUCCESS(ZydisDisassembleIntel(mode, (ZyanU64)address, bytes, (ZyanUSize)length, &instruction))) {
        if (out_inst_len) {
            *out_inst_len = (size_t)instruction.info.length;
        }
        size_t copy_len = 0;
        while (instruction.text[copy_len] != '\0' && copy_len + 1 < max_text_len) {
            out_text[copy_len] = instruction.text[copy_len];
            copy_len++;
        }
        out_text[copy_len] = '\0';
        return true;
    }
    return false;
}

// Decode using Zydis for verification or primary decoding
inline bool zydis_decode_full(const uint8_t* buf, size_t length, bool is_64bit, ZydisDisassembledInstruction* out_inst) {
    if (!buf || length == 0 || !out_inst) {
        return false;
    }
    const ZydisMachineMode mode = is_64bit ? ZYDIS_MACHINE_MODE_LONG_64 : ZYDIS_MACHINE_MODE_LEGACY_32;
    return ZYAN_SUCCESS(ZydisDisassembleIntel(mode, 0, buf, (ZyanUSize)length, out_inst));
}

// Validates the handwritten decoder against Zydis
inline void cpu_validate_with_zydis(CPU_CONTEXT* ctx, const uint8_t* buf, int fetched, DecodedInst* dec) {
    if (!buf || fetched <= 0 || !dec) {
        return;
    }

    const bool is_64bit = ctx->long_mode_active;
    ZydisDisassembledInstruction zydis_inst;
    bool zydis_ok = zydis_decode_full(buf, (size_t)fetched, is_64bit, &zydis_inst);

    if (!zydis_ok) {
        // Zydis proved this is an illegal opcode
        dec->flags |= DECODED_FLAG_UD;
        dec->handler = NULL;
        return;
    }

    // If native decoder failed to classify an instruction but Zydis decoded it
    if ((dec->flags & DECODED_FLAG_UD) && zydis_ok) {
        // Keep length stamp from Zydis
        dec->length = (uint8_t)zydis_inst.info.length;
    }

    // Set branch flag if Zydis detects a branch
    if (zydis_inst.info.meta.branch_type != ZYDIS_BRANCH_TYPE_NONE) {
        dec->flags |= DECODED_FLAG_BRANCH;
    }

    // Check if vector registers are accessed
    for (ZyanU8 i = 0; i < zydis_inst.info.operand_count; ++i) {
        const auto& op = zydis_inst.operands[i];
        if (op.type == ZYDIS_OPERAND_TYPE_REGISTER) {
            if (op.reg.value >= ZYDIS_REGISTER_XMM0 && op.reg.value <= ZYDIS_REGISTER_ZMM31) {
                dec->flags |= DECODED_FLAG_TOUCHES_VECTOR;
                break;
            }
        }
    }
}

#endif // !CPUEAXH_PLATFORM_KERNEL
