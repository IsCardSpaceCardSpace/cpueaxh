#pragma once

#if !defined(CPUEAXH_PLATFORM_KERNEL) && !defined(_KERNEL_MODE)
#include <unordered_map>
#include "../cpueaxh.hpp"
#include "../cpu/decoder_zydis.hpp"

struct CPUEAXH_TAINT_ENGINE {
    uint8_t gpr_taint[16];
    std::unordered_map<uint64_t, uint8_t> mem_taint;
    bool active;
};

inline void taint_init(CPUEAXH_TAINT_ENGINE* taint) {
    if (!taint) return;
    memset(taint->gpr_taint, 0, sizeof(taint->gpr_taint));
    taint->mem_taint.clear();
    taint->active = false;
}

inline int zydis_reg_to_gpr_index(ZydisRegister reg) {
    ZydisRegister root = ZydisRegisterGetLargestEnclosing(ZYDIS_MACHINE_MODE_LONG_64, reg);
    if (root >= ZYDIS_REGISTER_RAX && root <= ZYDIS_REGISTER_R15) {
        return (int)(root - ZYDIS_REGISTER_RAX);
    }
    return -1;
}

inline void taint_set_reg(CPUEAXH_TAINT_ENGINE* taint, int regid, int tainted) {
    if (!taint || regid < 0 || regid >= 16) return;
    taint->gpr_taint[regid] = tainted ? 1 : 0;
    if (tainted) taint->active = true;
}

inline int taint_get_reg(const CPUEAXH_TAINT_ENGINE* taint, int regid) {
    if (!taint || regid < 0 || regid >= 16) return 0;
    return taint->gpr_taint[regid];
}

inline void taint_set_mem(CPUEAXH_TAINT_ENGINE* taint, uint64_t address, size_t size, int tainted) {
    if (!taint || size == 0) return;
    for (size_t i = 0; i < size; ++i) {
        if (tainted) {
            taint->mem_taint[address + i] = 1;
            taint->active = true;
        } else {
            taint->mem_taint.erase(address + i);
        }
    }
}

inline int taint_get_mem(const CPUEAXH_TAINT_ENGINE* taint, uint64_t address) {
    if (!taint) return 0;
    auto it = taint->mem_taint.find(address);
    return (it != taint->mem_taint.end()) ? it->second : 0;
}

// Propagates taint across an executed instruction
inline void taint_propagate_instruction(CPUEAXH_TAINT_ENGINE* taint, const uint8_t* bytes, size_t len) {
    if (!taint || !taint->active || !bytes || len == 0) return;

    ZydisDisassembledInstruction inst;
    if (!zydis_decode_full(bytes, len, true, &inst)) return;

    if (inst.info.operand_count >= 2) {
        const auto& dst = inst.operands[0];
        const auto& src = inst.operands[1];

        int src_gpr = -1;
        if (src.type == ZYDIS_OPERAND_TYPE_REGISTER) {
            src_gpr = zydis_reg_to_gpr_index(src.reg.value);
        }
        int dst_gpr = -1;
        if (dst.type == ZYDIS_OPERAND_TYPE_REGISTER) {
            dst_gpr = zydis_reg_to_gpr_index(dst.reg.value);
        }

        int src_tainted = (src_gpr >= 0) ? taint->gpr_taint[src_gpr] : 0;

        if (dst_gpr >= 0) {
            if (inst.info.mnemonic == ZYDIS_MNEMONIC_MOV || 
                inst.info.mnemonic == ZYDIS_MNEMONIC_MOVZX || 
                inst.info.mnemonic == ZYDIS_MNEMONIC_MOVSX ||
                inst.info.mnemonic == ZYDIS_MNEMONIC_MOVSXD) {
                taint->gpr_taint[dst_gpr] = src_tainted;
            } else if (inst.info.mnemonic == ZYDIS_MNEMONIC_XOR) {
                // If xor reg, reg -> clears taint!
                if (src.type == ZYDIS_OPERAND_TYPE_REGISTER && src.reg.value == dst.reg.value) {
                    taint->gpr_taint[dst_gpr] = 0;
                } else {
                    taint->gpr_taint[dst_gpr] |= src_tainted;
                }
            } else if (inst.info.mnemonic == ZYDIS_MNEMONIC_ADD || 
                       inst.info.mnemonic == ZYDIS_MNEMONIC_SUB || 
                       inst.info.mnemonic == ZYDIS_MNEMONIC_AND ||
                       inst.info.mnemonic == ZYDIS_MNEMONIC_OR) {
                if (src.type == ZYDIS_OPERAND_TYPE_REGISTER && src.reg.value == dst.reg.value && 
                    inst.info.mnemonic == ZYDIS_MNEMONIC_SUB) {
                    taint->gpr_taint[dst_gpr] = 0;
                } else {
                    taint->gpr_taint[dst_gpr] |= src_tainted;
                }
            }
        }
    }
}

#endif // !CPUEAXH_PLATFORM_KERNEL
