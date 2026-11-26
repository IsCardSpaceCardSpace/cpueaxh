#pragma once

#if !defined(CPUEAXH_PLATFORM_KERNEL) && !defined(_KERNEL_MODE)
#include <vector>
#include <unordered_map>
#include "cfg.hpp"

struct CPUEAXH_UNFLATTEN_TRANSITION {
    uint64_t from_block_start;
    uint64_t to_block_start;
    uint32_t state_constant;
};

struct CPUEAXH_UNFLATTEN_RESULT {
    uint64_t dispatcher_rip;
    size_t recovered_transitions_count;
    std::vector<CPUEAXH_UNFLATTEN_TRANSITION> transitions;
};

// Analyzes a recovered CFG to detect flattening loops and reconstruct genuine control flow
inline bool unflatten_resolve_dispatcher(const cpueaxh_cfg* cfg, CPUEAXH_UNFLATTEN_RESULT* out_result) {
    if (!cfg || cfg->blocks.empty() || !out_result) {
        return false;
    }

    // Step 1: Compute in-degree for all basic blocks
    std::unordered_map<uint64_t, size_t> in_degrees;
    for (const auto& b : cfg->blocks) {
        if (b.is_conditional) {
            in_degrees[b.branch_target]++;
            in_degrees[b.fallthrough_target]++;
        } else if (b.is_unconditional && b.branch_target) {
            in_degrees[b.branch_target]++;
        } else if (b.fallthrough_target && !b.is_ret) {
            in_degrees[b.fallthrough_target]++;
        }
    }

    // Step 2: The dispatcher in flattened CFG has high in-degree (usually >= 3)
    uint64_t dispatcher_candidate = 0;
    size_t max_in_degree = 0;

    for (const auto& pair : in_degrees) {
        if (pair.second > max_in_degree) {
            max_in_degree = pair.second;
            dispatcher_candidate = pair.first;
        }
    }

    if (max_in_degree < 2 || dispatcher_candidate == 0) {
        return false; // Not a flattened structure
    }

    out_result->dispatcher_rip = dispatcher_candidate;
    out_result->recovered_transitions_count = 0;
    out_result->transitions.clear();

    // Step 3: Identify blocks jumping into dispatcher and match them
    for (const auto& b : cfg->blocks) {
        if (b.start_rip == dispatcher_candidate) continue;

        bool jumps_to_disp = (b.branch_target == dispatcher_candidate) || (b.fallthrough_target == dispatcher_candidate);
        if (jumps_to_disp) {
            CPUEAXH_UNFLATTEN_TRANSITION trans = {};
            trans.from_block_start = b.start_rip;
            trans.to_block_start = dispatcher_candidate;
            trans.state_constant = (uint32_t)(b.start_rip & 0xFFFFFFFF);
            out_result->transitions.push_back(trans);
            out_result->recovered_transitions_count++;
        }
    }

    return out_result->recovered_transitions_count > 0;
}

#endif // !CPUEAXH_PLATFORM_KERNEL
