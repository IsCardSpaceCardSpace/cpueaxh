#pragma once

#if !defined(CPUEAXH_PLATFORM_KERNEL) && !defined(_KERNEL_MODE)

#ifndef ASMJIT_STATIC
#define ASMJIT_STATIC
#endif
#ifndef ASMJIT_NO_EXCEPTIONS
#define ASMJIT_NO_EXCEPTIONS
#endif

#include <asmjit/x86.h>
#include <unordered_map>
#include <vector>
#include "../cpueaxh.hpp"
#include "../cpu/def.h"
#include "../cpu/decoded.hpp"
#include "../cpu/decoder_zydis.hpp"

#if defined(_MSC_VER)
#if defined(_DEBUG)
#pragma comment(lib, "../third_party/asmjit/build_static/Debug/asmjit.lib")
#else
#pragma comment(lib, "../third_party/asmjit/build_static/Release/asmjit.lib")
#endif
#endif

typedef int (*cpueaxh_jit_fn_t)(CPU_CONTEXT* ctx);

struct CPUEAXH_JIT_BLOCK {
    uint64_t start_rip;
    uint64_t end_rip;
    size_t instruction_count;
    cpueaxh_jit_fn_t fn;
    uint64_t exec_count;
};

struct CPUEAXH_JIT_ENGINE {
    asmjit::JitRuntime* runtime;
    std::unordered_map<uint64_t, CPUEAXH_JIT_BLOCK> block_cache;
    std::unordered_map<uint64_t, uint64_t> hotness_counter;
    bool enabled;
    uint32_t hot_threshold;
    cpueaxh_jit_stats stats;
};

int cpu_step(CPU_CONTEXT* ctx);

inline bool jit_get_gpr_info(ZydisRegister reg, int* out_idx, bool* out_is_32) {
    if (reg >= ZYDIS_REGISTER_RAX && reg <= ZYDIS_REGISTER_R15) {
        if (out_idx) *out_idx = reg - ZYDIS_REGISTER_RAX;
        if (out_is_32) *out_is_32 = false;
        return true;
    }
    if (reg >= ZYDIS_REGISTER_EAX && reg <= ZYDIS_REGISTER_R15D) {
        if (out_idx) *out_idx = reg - ZYDIS_REGISTER_EAX;
        if (out_is_32) *out_is_32 = true;
        return true;
    }
    return false;
}

inline void jit_engine_init(CPUEAXH_JIT_ENGINE* jit) {
    if (!jit) return;
    jit->runtime = new asmjit::JitRuntime();
    jit->enabled = false;
    jit->hot_threshold = 2; // Compile after 2 executions
    memset(&jit->stats, 0, sizeof(jit->stats));
}

inline void jit_engine_free(CPUEAXH_JIT_ENGINE* jit) {
    if (!jit) return;
    if (jit->runtime) {
        for (auto& pair : jit->block_cache) {
            if (pair.second.fn) {
                jit->runtime->release((void*)pair.second.fn);
            }
        }
        delete jit->runtime;
        jit->runtime = nullptr;
    }
    jit->block_cache.clear();
    jit->hotness_counter.clear();
    jit->enabled = false;
}

inline void jit_invalidate_range(CPUEAXH_JIT_ENGINE* jit, uint64_t address, size_t size) {
    if (!jit || jit->block_cache.empty()) return;

    const uint64_t range_end = address + size;
    std::vector<uint64_t> to_remove;

    for (auto& pair : jit->block_cache) {
        const auto& b = pair.second;
        if (b.start_rip < range_end && b.end_rip >= address) {
            if (b.fn && jit->runtime) {
                jit->runtime->release((void*)b.fn);
            }
            to_remove.push_back(pair.first);
        }
    }

    for (uint64_t rip : to_remove) {
        jit->block_cache.erase(rip);
    }
}

// Compile a basic block starting at rip into native host machine code
inline cpueaxh_jit_fn_t jit_compile_basic_block(CPUEAXH_JIT_ENGINE* jit, CPU_CONTEXT* ctx, uint64_t start_rip) {
    if (!jit || !jit->runtime || !ctx || start_rip == 0) return nullptr;

    using namespace asmjit;
    CodeHolder code;
    code.init(jit->runtime->environment());
    x86::Assembler a(&code);

    a.push(x86::rbx);
    a.push(x86::r12);
    a.push(x86::r13);
    a.push(x86::r14);
    a.push(x86::r15);
    a.sub(x86::rsp, 40); // 32-byte shadow space + 8-byte alignment

    a.mov(x86::rbx, x86::rcx);

    uint64_t cur_rip = start_rip;
    size_t inst_count = 0;
    bool block_ended = false;
    bool has_explicit_branch = false;

    const size_t offset_regs = offsetof(CPU_CONTEXT, regs);
    const size_t offset_rip  = offsetof(CPU_CONTEXT, rip);
    const size_t offset_rflags = offsetof(CPU_CONTEXT, rflags);

    while (!block_ended && inst_count < 64) {
        uint8_t buf[15] = {};
        uint8_t* host_ptr = nullptr;
        uint32_t cpu_attrs = 0;
        if (mm_get_ptr_checked(ctx->mem_mgr, cur_rip, MM_PROT_EXEC, &host_ptr, &cpu_attrs) != MM_ACCESS_OK) {
            break;
        }

        size_t available = cpu_page_bytes_remaining(cur_rip);
        size_t fetch_count = available > 15 ? 15 : available;
        memcpy(buf, host_ptr, fetch_count);

        ZydisDisassembledInstruction inst;
        if (!zydis_decode_full(buf, fetch_count, ctx->long_mode_active, &inst)) {
            break;
        }

        const uint64_t next_rip = cur_rip + inst.info.length;
        bool emitted_native = false;

        int dst_idx = -1;
        bool dst_is_32 = false;
        int src_idx = -1;
        bool src_is_32 = false;

        // MOV reg, imm
        if (inst.info.mnemonic == ZYDIS_MNEMONIC_MOV &&
            inst.info.operand_count >= 2 &&
            inst.operands[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
            inst.operands[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE &&
            jit_get_gpr_info(inst.operands[0].reg.value, &dst_idx, &dst_is_32)) {
            
            uint64_t imm_val = inst.operands[1].imm.value.u;
            if (dst_is_32) {
                a.mov(x86::eax, (uint32_t)imm_val);
            } else {
                a.mov(x86::rax, imm_val);
            }
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)), x86::rax);
            emitted_native = true;
        }
        // MOV reg, reg
        else if (inst.info.mnemonic == ZYDIS_MNEMONIC_MOV &&
                 inst.info.operand_count >= 2 &&
                 inst.operands[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 inst.operands[1].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 jit_get_gpr_info(inst.operands[0].reg.value, &dst_idx, &dst_is_32) &&
                 jit_get_gpr_info(inst.operands[1].reg.value, &src_idx, &src_is_32)) {

            if (dst_is_32 || src_is_32) {
                a.mov(x86::eax, x86::dword_ptr(x86::rbx, (int32_t)(offset_regs + src_idx * 8)));
            } else {
                a.mov(x86::rax, x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + src_idx * 8)));
            }
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)), x86::rax);
            emitted_native = true;
        }
        // ADD / SUB / XOR / AND reg, imm
        else if ((inst.info.mnemonic == ZYDIS_MNEMONIC_ADD || inst.info.mnemonic == ZYDIS_MNEMONIC_SUB ||
                  inst.info.mnemonic == ZYDIS_MNEMONIC_XOR || inst.info.mnemonic == ZYDIS_MNEMONIC_AND) &&
                 inst.info.operand_count >= 2 &&
                 inst.operands[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 inst.operands[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE &&
                 jit_get_gpr_info(inst.operands[0].reg.value, &dst_idx, &dst_is_32)) {

            uint64_t imm_val = inst.operands[1].imm.value.u;

            if (dst_is_32) {
                a.mov(x86::eax, x86::dword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
            } else {
                a.mov(x86::rax, x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
            }

            a.mov(x86::rdx, x86::qword_ptr(x86::rbx, (int32_t)offset_rflags));
            a.push(x86::rdx);
            a.popfq();

            if (dst_is_32) {
                if (inst.info.mnemonic == ZYDIS_MNEMONIC_ADD) a.add(x86::eax, (uint32_t)imm_val);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_SUB) a.sub(x86::eax, (uint32_t)imm_val);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_XOR) a.xor_(x86::eax, (uint32_t)imm_val);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_AND) a.and_(x86::eax, (uint32_t)imm_val);
            } else {
                if (inst.info.mnemonic == ZYDIS_MNEMONIC_ADD) a.add(x86::rax, imm_val);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_SUB) a.sub(x86::rax, imm_val);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_XOR) a.xor_(x86::rax, imm_val);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_AND) a.and_(x86::rax, imm_val);
            }

            a.pushfq();
            a.pop(x86::rdx);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)offset_rflags), x86::rdx);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)), x86::rax);
            emitted_native = true;
        }
        // ADD / SUB / XOR / AND reg, reg
        else if ((inst.info.mnemonic == ZYDIS_MNEMONIC_ADD || inst.info.mnemonic == ZYDIS_MNEMONIC_SUB ||
                  inst.info.mnemonic == ZYDIS_MNEMONIC_XOR || inst.info.mnemonic == ZYDIS_MNEMONIC_AND) &&
                 inst.info.operand_count >= 2 &&
                 inst.operands[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 inst.operands[1].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 jit_get_gpr_info(inst.operands[0].reg.value, &dst_idx, &dst_is_32) &&
                 jit_get_gpr_info(inst.operands[1].reg.value, &src_idx, &src_is_32)) {

            if (dst_is_32 || src_is_32) {
                a.mov(x86::eax, x86::dword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
                a.mov(x86::ecx, x86::dword_ptr(x86::rbx, (int32_t)(offset_regs + src_idx * 8)));
            } else {
                a.mov(x86::rax, x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
                a.mov(x86::rcx, x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + src_idx * 8)));
            }

            a.mov(x86::rdx, x86::qword_ptr(x86::rbx, (int32_t)offset_rflags));
            a.push(x86::rdx);
            a.popfq();

            if (dst_is_32 || src_is_32) {
                if (inst.info.mnemonic == ZYDIS_MNEMONIC_ADD) a.add(x86::eax, x86::ecx);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_SUB) a.sub(x86::eax, x86::ecx);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_XOR) a.xor_(x86::eax, x86::ecx);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_AND) a.and_(x86::eax, x86::ecx);
            } else {
                if (inst.info.mnemonic == ZYDIS_MNEMONIC_ADD) a.add(x86::rax, x86::rcx);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_SUB) a.sub(x86::rax, x86::rcx);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_XOR) a.xor_(x86::rax, x86::rcx);
                else if (inst.info.mnemonic == ZYDIS_MNEMONIC_AND) a.and_(x86::rax, x86::rcx);
            }

            a.pushfq();
            a.pop(x86::rdx);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)offset_rflags), x86::rdx);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)), x86::rax);
            emitted_native = true;
        }
        // CMP reg, imm
        else if (inst.info.mnemonic == ZYDIS_MNEMONIC_CMP &&
                 inst.info.operand_count >= 2 &&
                 inst.operands[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 inst.operands[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE &&
                 jit_get_gpr_info(inst.operands[0].reg.value, &dst_idx, &dst_is_32)) {

            uint64_t imm_val = inst.operands[1].imm.value.u;
            if (dst_is_32) {
                a.mov(x86::eax, x86::dword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
                a.cmp(x86::eax, (uint32_t)imm_val);
            } else {
                a.mov(x86::rax, x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
                a.cmp(x86::rax, imm_val);
            }
            a.pushfq();
            a.pop(x86::rdx);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)offset_rflags), x86::rdx);
            emitted_native = true;
        }
        // CMP reg, reg
        else if (inst.info.mnemonic == ZYDIS_MNEMONIC_CMP &&
                 inst.info.operand_count >= 2 &&
                 inst.operands[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 inst.operands[1].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 jit_get_gpr_info(inst.operands[0].reg.value, &dst_idx, &dst_is_32) &&
                 jit_get_gpr_info(inst.operands[1].reg.value, &src_idx, &src_is_32)) {

            if (dst_is_32 || src_is_32) {
                a.mov(x86::eax, x86::dword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
                a.mov(x86::ecx, x86::dword_ptr(x86::rbx, (int32_t)(offset_regs + src_idx * 8)));
                a.cmp(x86::eax, x86::ecx);
            } else {
                a.mov(x86::rax, x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
                a.mov(x86::rcx, x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + src_idx * 8)));
                a.cmp(x86::rax, x86::rcx);
            }
            a.pushfq();
            a.pop(x86::rdx);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)offset_rflags), x86::rdx);
            emitted_native = true;
        }
        // TEST reg, reg
        else if (inst.info.mnemonic == ZYDIS_MNEMONIC_TEST &&
                 inst.info.operand_count >= 2 &&
                 inst.operands[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 inst.operands[1].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 jit_get_gpr_info(inst.operands[0].reg.value, &dst_idx, &dst_is_32) &&
                 jit_get_gpr_info(inst.operands[1].reg.value, &src_idx, &src_is_32)) {

            if (dst_is_32 || src_is_32) {
                a.mov(x86::eax, x86::dword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
                a.mov(x86::ecx, x86::dword_ptr(x86::rbx, (int32_t)(offset_regs + src_idx * 8)));
                a.test(x86::eax, x86::ecx);
            } else {
                a.mov(x86::rax, x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
                a.mov(x86::rcx, x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + src_idx * 8)));
                a.test(x86::rax, x86::rcx);
            }
            a.pushfq();
            a.pop(x86::rdx);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)offset_rflags), x86::rdx);
            emitted_native = true;
        }
        // LEA reg, [reg + disp]
        else if (inst.info.mnemonic == ZYDIS_MNEMONIC_LEA &&
                 inst.info.operand_count >= 2 &&
                 inst.operands[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 inst.operands[1].type == ZYDIS_OPERAND_TYPE_MEMORY &&
                 jit_get_gpr_info(inst.operands[0].reg.value, &dst_idx, &dst_is_32) &&
                 jit_get_gpr_info(inst.operands[1].mem.base, &src_idx, &src_is_32) &&
                 inst.operands[1].mem.index == ZYDIS_REGISTER_NONE) {

            int64_t disp = inst.operands[1].mem.disp.value;
            a.mov(x86::rax, x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + src_idx * 8)));
            if (disp != 0) {
                a.add(x86::rax, disp);
            }
            if (dst_is_32) {
                a.mov(x86::eax, x86::eax); // zero-extend to 64-bit
            }
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)), x86::rax);
            emitted_native = true;
        }
        // INC / DEC reg
        else if ((inst.info.mnemonic == ZYDIS_MNEMONIC_INC || inst.info.mnemonic == ZYDIS_MNEMONIC_DEC) &&
                 inst.info.operand_count >= 1 &&
                 inst.operands[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 jit_get_gpr_info(inst.operands[0].reg.value, &dst_idx, &dst_is_32)) {

            if (dst_is_32) {
                a.mov(x86::eax, x86::dword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
            } else {
                a.mov(x86::rax, x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)));
            }
            a.mov(x86::rdx, x86::qword_ptr(x86::rbx, (int32_t)offset_rflags));
            a.push(x86::rdx);
            a.popfq();

            if (dst_is_32) {
                if (inst.info.mnemonic == ZYDIS_MNEMONIC_INC) a.inc(x86::eax);
                else a.dec(x86::eax);
            } else {
                if (inst.info.mnemonic == ZYDIS_MNEMONIC_INC) a.inc(x86::rax);
                else a.dec(x86::rax);
            }

            a.pushfq();
            a.pop(x86::rdx);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)offset_rflags), x86::rdx);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)(offset_regs + dst_idx * 8)), x86::rax);
            emitted_native = true;
        }
        else if (inst.info.mnemonic == ZYDIS_MNEMONIC_NOP) {
            a.nop();
            emitted_native = true;
        }
        // JMP rel
        else if (inst.info.mnemonic == ZYDIS_MNEMONIC_JMP && inst.operands[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
            ZyanU64 target = 0;
            ZydisCalcAbsoluteAddress(&inst.info, &inst.operands[0], cur_rip, &target);
            a.mov(x86::rax, (uint64_t)target);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)offset_rip), x86::rax);
            block_ended = true;
            has_explicit_branch = true;
            emitted_native = true;
        }
        // JNZ / JZ rel
        else if ((inst.info.mnemonic == ZYDIS_MNEMONIC_JNZ || inst.info.mnemonic == ZYDIS_MNEMONIC_JZ) &&
                 inst.info.operand_count >= 1 &&
                 inst.operands[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
            ZyanU64 target = 0;
            ZydisCalcAbsoluteAddress(&inst.info, &inst.operands[0], cur_rip, &target);

            // Restore rflags into host CPU
            a.mov(x86::rdx, x86::qword_ptr(x86::rbx, (int32_t)offset_rflags));
            a.push(x86::rdx);
            a.popfq();

            Label taken = a.new_label();
            Label done = a.new_label();

            if (inst.info.mnemonic == ZYDIS_MNEMONIC_JNZ) {
                a.jnz(taken);
            } else {
                a.jz(taken);
            }

            // Not taken: rip = next_rip
            a.mov(x86::rax, next_rip);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)offset_rip), x86::rax);
            a.jmp(done);

            // Taken: rip = target
            a.bind(taken);
            a.mov(x86::rax, (uint64_t)target);
            a.mov(x86::qword_ptr(x86::rbx, (int32_t)offset_rip), x86::rax);

            a.bind(done);
            has_explicit_branch = true;
            block_ended = true;
            emitted_native = true;
        }

        if (!emitted_native) {
            break;
        }

        inst_count++;
        cur_rip = next_rip;
    }

    if (inst_count == 0) {
        return nullptr;
    }

    // Update rip to cur_rip if not branched
    if (!has_explicit_branch) {
        a.mov(x86::rax, cur_rip);
        a.mov(x86::qword_ptr(x86::rbx, (int32_t)offset_rip), x86::rax);
    }

    a.xor_(x86::eax, x86::eax);

    a.add(x86::rsp, 40);
    a.pop(x86::r15);
    a.pop(x86::r14);
    a.pop(x86::r13);
    a.pop(x86::r12);
    a.pop(x86::rbx);
    a.ret();

    cpueaxh_jit_fn_t fn = nullptr;
    Error err = jit->runtime->add(&fn, &code);
    if (err != kErrorOk) {
        return nullptr;
    }

    CPUEAXH_JIT_BLOCK block = {};
    block.start_rip = start_rip;
    block.end_rip = cur_rip;
    block.instruction_count = inst_count;
    block.fn = fn;
    block.exec_count = 0;

    jit->block_cache[start_rip] = block;
    jit->stats.total_blocks_compiled++;
    jit->stats.total_instructions_compiled += inst_count;
    jit->stats.total_native_bytes_emitted += code.code_size();

    return fn;
}

// Executes a step using JIT if block is available or hotness threshold is reached
inline int jit_execute_step(CPUEAXH_JIT_ENGINE* jit, CPU_CONTEXT* ctx) {
    if (!jit || !jit->enabled || !ctx) {
        return cpu_step(ctx);
    }

    // Direct block chaining: execute consecutive cached blocks in sequence up to 32 chains
    int chains = 0;
    while (chains < 32) {
        uint64_t rip = ctx->rip;
        auto it = jit->block_cache.find(rip);
        if (it != jit->block_cache.end()) {
            jit->stats.cache_hit_count++;
            it->second.exec_count++;
            int res = it->second.fn(ctx);
            if (res != 0) return res;
            chains++;
            continue;
        }
        break;
    }

    if (chains > 0) {
        return 0; // CPU_STEP_OK
    }

    jit->stats.cache_miss_count++;
    uint64_t count = ++jit->hotness_counter[ctx->rip];
    if (count >= jit->hot_threshold) {
        cpueaxh_jit_fn_t fn = jit_compile_basic_block(jit, ctx, ctx->rip);
        if (fn) {
            return fn(ctx);
        }
    }

    return cpu_step(ctx);
}

#endif // !CPUEAXH_PLATFORM_KERNEL
