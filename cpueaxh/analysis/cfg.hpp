#pragma once

#if !defined(CPUEAXH_PLATFORM_KERNEL) && !defined(_KERNEL_MODE)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include <unordered_map>
#include "../cpueaxh.hpp"
#include "../cpu/decoder_zydis.hpp"

struct CFG_BLOCK {
    uint64_t start_rip;
    uint64_t end_rip;
    size_t instruction_count;
    uint64_t branch_target;
    uint64_t fallthrough_target;
    bool is_conditional;
    bool is_unconditional;
    bool is_call;
    bool is_ret;
    std::vector<std::string> instructions;
};

struct cpueaxh_cfg {
    std::vector<CFG_BLOCK> blocks;
    std::unordered_map<uint64_t, size_t> block_map; // start_rip -> index
};

inline cpueaxh_cfg* cfg_create() {
    return new cpueaxh_cfg();
}

inline void cfg_destroy(cpueaxh_cfg* cfg) {
    if (cfg) {
        delete cfg;
    }
}

// Disassemble instruction bytes at memory address and determine control flow characteristics
inline bool cfg_analyze_instruction(cpueaxh_engine* engine, uint64_t rip,
                                    size_t* out_len, bool* out_is_branch,
                                    bool* out_is_cond, bool* out_is_call,
                                    bool* out_is_ret, uint64_t* out_target,
                                    char* out_disasm, size_t disasm_cap) {
    uint8_t bytes[15] = {};
    if (cpueaxh_mem_read(engine, rip, bytes, sizeof(bytes)) != CPUEAXH_ERR_OK) {
        return false;
    }

    ZydisDisassembledInstruction inst;
    if (!zydis_decode_full(bytes, sizeof(bytes), true, &inst)) {
        return false;
    }

    *out_len = (size_t)inst.info.length;
    *out_is_branch = (inst.info.meta.branch_type != ZYDIS_BRANCH_TYPE_NONE);
    *out_is_cond = false;
    *out_is_call = false;
    *out_is_ret = false;
    *out_target = 0;

    if (out_disasm && disasm_cap > 0) {
        strncpy_s(out_disasm, disasm_cap, inst.text, _TRUNCATE);
    }

    switch (inst.info.mnemonic) {
    case ZYDIS_MNEMONIC_RET:
        *out_is_ret = true;
        break;
    case ZYDIS_MNEMONIC_CALL:
        *out_is_call = true;
        if (inst.operands[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
            ZyanU64 target = 0;
            if (ZYAN_SUCCESS(ZydisCalcAbsoluteAddress(&inst.info, &inst.operands[0], rip, &target))) {
                *out_target = (uint64_t)target;
            } else {
                *out_target = inst.operands[0].imm.value.u;
            }
        }
        break;
    case ZYDIS_MNEMONIC_JMP:
        if (inst.operands[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
            ZyanU64 target = 0;
            if (ZYAN_SUCCESS(ZydisCalcAbsoluteAddress(&inst.info, &inst.operands[0], rip, &target))) {
                *out_target = (uint64_t)target;
            } else {
                *out_target = inst.operands[0].imm.value.u;
            }
        }
        break;
    default:
        if (inst.info.meta.branch_type != ZYDIS_BRANCH_TYPE_NONE) {
            *out_is_cond = true;
            if (inst.operands[0].type == ZYDIS_OPERAND_TYPE_IMMEDIATE) {
                ZyanU64 target = 0;
                if (ZYAN_SUCCESS(ZydisCalcAbsoluteAddress(&inst.info, &inst.operands[0], rip, &target))) {
                    *out_target = (uint64_t)target;
                } else {
                    *out_target = inst.operands[0].imm.value.u;
                }
            }
        }
        break;
    }
    return true;
}

// Builds a CFG through recursive traversal starting from entry_point
inline cpueaxh_err cfg_build(cpueaxh_engine* engine, uint64_t entry_point, size_t max_instructions, cpueaxh_cfg** out_cfg) {
    if (!engine || !out_cfg || entry_point == 0) {
        return CPUEAXH_ERR_ARG;
    }

    cpueaxh_cfg* cfg = cfg_create();
    std::vector<uint64_t> worklist;
    worklist.push_back(entry_point);

    size_t total_instructions = 0;

    while (!worklist.empty() && total_instructions < max_instructions) {
        uint64_t cur_rip = worklist.back();
        worklist.pop_back();

        if (cfg->block_map.find(cur_rip) != cfg->block_map.end()) {
            continue; // Already analyzed
        }

        CFG_BLOCK block = {};
        block.start_rip = cur_rip;
        block.instruction_count = 0;

        uint64_t block_rip = cur_rip;
        bool block_ended = false;

        while (!block_ended && total_instructions < max_instructions) {
            size_t inst_len = 0;
            bool is_branch = false, is_cond = false, is_call = false, is_ret = false;
            uint64_t target = 0;
            char disasm_text[96] = {};

            if (!cfg_analyze_instruction(engine, block_rip, &inst_len, &is_branch, &is_cond, &is_call, &is_ret, &target, disasm_text, sizeof(disasm_text))) {
                break;
            }

            char line[128];
            snprintf(line, sizeof(line), "0x%llX: %s", (unsigned long long)block_rip, disasm_text);
            block.instructions.push_back(line);

            block.instruction_count++;
            total_instructions++;

            const uint64_t next_rip = block_rip + inst_len;

            if (is_ret) {
                block.is_ret = true;
                block.end_rip = block_rip;
                block_ended = true;
            } else if (is_cond) {
                block.is_conditional = true;
                block.branch_target = target ? target : (block_rip + inst_len);
                block.fallthrough_target = next_rip;
                block.end_rip = block_rip;
                block_ended = true;
                if (block.branch_target) worklist.push_back(block.branch_target);
                worklist.push_back(block.fallthrough_target);
            } else if (is_branch && !is_call) {
                block.is_unconditional = true;
                block.branch_target = target;
                block.end_rip = block_rip;
                block_ended = true;
                if (block.branch_target) worklist.push_back(block.branch_target);
            } else if (is_call) {
                block.is_call = true;
                block_rip = next_rip;
            } else {
                block_rip = next_rip;
            }
        }

        if (block.instruction_count > 0) {
            if (!block_ended) {
                block.end_rip = block_rip;
                block.fallthrough_target = block_rip;
            }
            cfg->block_map[block.start_rip] = cfg->blocks.size();
            cfg->blocks.push_back(block);
        }
    }

    *out_cfg = cfg;
    return CPUEAXH_ERR_OK;
}

// Exports the CFG to standard Graphviz DOT format
inline bool cfg_export_dot(const cpueaxh_cfg* cfg, const char* filepath) {
    if (!cfg || !filepath) return false;

    FILE* fp = nullptr;
    fopen_s(&fp, filepath, "w");
    if (!fp) return false;

    fprintf(fp, "digraph ControlFlowGraph {\n");
    fprintf(fp, "  graph [fontname=\"Helvetica\", fontsize=10, rankdir=TB];\n");
    fprintf(fp, "  node  [shape=box, fontname=\"Consolas\", fontsize=9, style=\"filled,rounded\", fillcolor=\"#F8F9FA\", color=\"#6C757D\"];\n");
    fprintf(fp, "  edge  [fontname=\"Helvetica\", fontsize=8];\n\n");

    for (size_t i = 0; i < cfg->blocks.size(); ++i) {
        const auto& b = cfg->blocks[i];
        fprintf(fp, "  node_%llX [label=\"", (unsigned long long)b.start_rip);
        for (const auto& line : b.instructions) {
            for (char ch : line) {
                if (ch == '"' || ch == '\\') fprintf(fp, "\\%c", ch);
                else fputc(ch, fp);
            }
            fprintf(fp, "\\l");
        }
        fprintf(fp, "\"];\n");

        if (b.is_conditional) {
            fprintf(fp, "  node_%llX -> node_%llX [label=\"taken\", color=\"#28A745\", fontcolor=\"#28A745\"];\n",
                    (unsigned long long)b.start_rip, (unsigned long long)b.branch_target);
            fprintf(fp, "  node_%llX -> node_%llX [label=\"fallthrough\", color=\"#DC3545\", fontcolor=\"#DC3545\"];\n",
                    (unsigned long long)b.start_rip, (unsigned long long)b.fallthrough_target);
        } else if (b.is_unconditional && b.branch_target) {
            fprintf(fp, "  node_%llX -> node_%llX [color=\"#007BFF\"];\n",
                    (unsigned long long)b.start_rip, (unsigned long long)b.branch_target);
        } else if (b.fallthrough_target && !b.is_ret) {
            fprintf(fp, "  node_%llX -> node_%llX [color=\"#6C757D\"];\n",
                    (unsigned long long)b.start_rip, (unsigned long long)b.fallthrough_target);
        }
    }

    fprintf(fp, "}\n");
    fclose(fp);
    return true;
}

#endif // !CPUEAXH_PLATFORM_KERNEL
