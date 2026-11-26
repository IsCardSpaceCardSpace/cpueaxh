#pragma once

#if !defined(CPUEAXH_PLATFORM_KERNEL) && !defined(_KERNEL_MODE)
#include "../cpueaxh.hpp"
#include "../cpu/decoder_zydis.hpp"

struct CPUEAXH_DEOBF_RESULT {
    uint32_t opaque_predicates_found;
    uint32_t dead_branches_nop_patched;
    uint32_t unconditional_jmp_patched;
};

// Solves opaque predicates in a specified code range by detecting invariants
inline cpueaxh_err deobf_solve_opaque_predicates(cpueaxh_engine* engine, uint64_t start_addr, size_t size, CPUEAXH_DEOBF_RESULT* result) {
    if (!engine || start_addr == 0 || size == 0) {
        return CPUEAXH_ERR_ARG;
    }

    CPUEAXH_DEOBF_RESULT res = {};
    uint64_t cur_addr = start_addr;
    const uint64_t end_addr = start_addr + size;

    bool prev_sets_zf = false;

    while (cur_addr < end_addr) {
        uint8_t bytes[15] = {};
        const size_t bytes_left = (size_t)(end_addr - cur_addr);
        const size_t to_read = bytes_left > 15 ? 15 : bytes_left;

        if (cpueaxh_mem_read(engine, cur_addr, bytes, to_read) != CPUEAXH_ERR_OK) {
            break;
        }

        ZydisDisassembledInstruction inst;
        if (!zydis_decode_full(bytes, to_read, true, &inst)) {
            cur_addr++;
            continue;
        }

        // Check for invariant setters like "xor reg, reg", "sub reg, reg", or "cmp reg, reg"
        bool is_self_xor = false;
        if (inst.info.mnemonic == ZYDIS_MNEMONIC_XOR || 
            inst.info.mnemonic == ZYDIS_MNEMONIC_SUB || 
            inst.info.mnemonic == ZYDIS_MNEMONIC_CMP) {
            if (inst.info.operand_count >= 2 &&
                inst.operands[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                inst.operands[1].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                inst.operands[0].reg.value == inst.operands[1].reg.value) {
                is_self_xor = true;
            }
        }

        // Check for conditional branch following invariant
        if (prev_sets_zf && inst.info.meta.branch_type != ZYDIS_BRANCH_TYPE_NONE) {
            if (inst.info.mnemonic == ZYDIS_MNEMONIC_JZ) {
                res.opaque_predicates_found++;
                if (inst.info.length == 2 && bytes[0] == 0x74) {
                    uint8_t patch[2] = { 0xEB, bytes[1] }; // JMP rel8
                    cpueaxh_mem_patch_handle h;
                    cpueaxh_mem_patch_add(engine, &h, cur_addr, patch, sizeof(patch));
                    res.unconditional_jmp_patched++;
                } else if (inst.info.length == 6 && bytes[0] == 0x0F && bytes[1] == 0x84) {
                    // 0F 84 d0 d1 d2 d3: target = cur_addr + 6 + orig_disp
                    // E9 d0 d1 d2 d3: target = cur_addr + 5 + new_disp
                    // new_disp = orig_disp + 1 to preserve exact jump target!
                    int32_t orig_disp = 0;
                    memcpy(&orig_disp, &bytes[2], sizeof(orig_disp));
                    int32_t new_disp = orig_disp + 1;
                    uint8_t patch[6];
                    patch[0] = 0xE9;
                    memcpy(&patch[1], &new_disp, sizeof(new_disp));
                    patch[5] = 0x90; // NOP alignment byte
                    cpueaxh_mem_patch_handle h;
                    cpueaxh_mem_patch_add(engine, &h, cur_addr, patch, sizeof(patch));
                    res.unconditional_jmp_patched++;
                }
            } else if (inst.info.mnemonic == ZYDIS_MNEMONIC_JNZ) {
                res.opaque_predicates_found++;
                uint8_t nops[15];
                memset(nops, 0x90, inst.info.length);
                cpueaxh_mem_patch_handle h;
                cpueaxh_mem_patch_add(engine, &h, cur_addr, nops, inst.info.length);
                res.dead_branches_nop_patched++;
            }
        }

        prev_sets_zf = is_self_xor;
        cur_addr += inst.info.length;
    }

    if (result) {
        *result = res;
    }
    return CPUEAXH_ERR_OK;
}

#endif // !CPUEAXH_PLATFORM_KERNEL
