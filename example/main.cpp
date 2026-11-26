#define NOMINMAX

#include <windows.h>
#include <intrin.h>
#include <stddef.h>
#include <stdint.h>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>

#include "cpueaxh.hpp"
#pragma comment(lib, "cpueaxh.lib")

#include "demo/escape/escape.hpp"
#include "demo/utils.hpp"
#include "demo/examples/guest.hpp"
#include "demo/examples/guest_hook/guest_hook_common.hpp"
#include "demo/examples/guest_hook/guest_hook_mem.hpp"
#include "demo/examples/guest_hook/guest_hook_mem_invalid.hpp"
#include "demo/examples/guest_hook/guest_hook_pre.hpp"
#include "demo/examples/guest_hook/guest_hook_post.hpp"
#include "demo/examples/guest_hook/guest_hook_exact.hpp"
#include "demo/examples/host.hpp"
#include "demo/examples/new_features.hpp"

// Interactive vs non-interactive presentation of a single demo. In non-
// interactive mode (selected via --demo N or --demo all on the command line)
// we skip the cls/pause so the output can be diffed and grepped without a
// human in the loop -- e.g. when verifying MEM_FETCH hook semantics in CI or
// from the agent.
static bool g_interactive = true;

static void present_demo(const char* title, const char* description, const char* success_hint) {
    if (g_interactive) {
        std::system("cls");
    }
    std::cout << "\n----------------------------------------\n";
    std::cout << title << "\n";
    std::cout << "Description: " << description << "\n";
    std::cout << "Success looks like: " << success_hint << "\n";
    if (g_interactive) {
        std::cout << "Press any key to start this demo..." << std::endl;
        std::system("pause");
    }
    else {
        std::cout << std::endl;
    }
}

static void finish_demo() {
    if (!g_interactive) {
        return;
    }
    std::cout << "\nPress any key to continue to the next demo..." << std::endl;
    std::system("pause");
}

struct DemoEntry {
    const char* title;
    const char* description;
    const char* success_hint;
    void (*run)();
};

static const DemoEntry kDemos[] = {
    {
        "[1/16] guest basic demo",
        "Demonstrates basic guest-mode execution and register changes.",
        "The demo ends with CPUEAXH_ERR_OK and the after-state registers differ from the before-state as expected.",
        run_simple_function_demo,
    },
    {
        "[2/16] guest hook pre demo",
        "Demonstrates a pre-execution hook that prints the current address and the next 16 bytes.",
        "You should see multiple lines starting with 'hook @', followed by CPUEAXH_ERR_OK.",
        run_guest_hook_pre_demo,
    },
    {
        "[3/16] guest hook post demo",
        "Demonstrates a post-execution hook that prints RIP after the instruction finishes.",
        "You should see multiple lines starting with 'post @' showing RIP changes, followed by CPUEAXH_ERR_OK.",
        run_guest_hook_post_demo,
    },
    {
        "[4/16] guest hook exact demo",
        "Demonstrates an exact-address hook that triggers only at one specific address.",
        "You should see exactly one 'exact hook hit @' line for the target address, followed by CPUEAXH_ERR_OK.",
        run_guest_hook_exact_demo,
    },
    {
        "[5/16] guest memory hook demo",
        "Demonstrates Unicorn-like memory access hooks for successful accesses plus a recoverable unmapped read callback.",
        "You should first see 'mem-fetch', 'mem-read', and 'mem-write', then a second run with 'mem-read-unmapped -> recovering' and a final CPUEAXH_ERR_OK.",
        run_guest_hook_mem_demo,
    },
    {
        "[6/16] guest invalid memory recovery demo",
        "Demonstrates Unicorn-style invalid memory hooks recovering both an unmapped read and a write-protection fault in one execution.",
        "You should see one 'mem-read-unmapped' hit, one 'mem-write-prot' hit, and a final 'invalid memory recovery test: PASS'.",
        run_guest_hook_mem_invalid_demo,
    },
    {
        "[7/16] host message box demo",
        "Demonstrates host-mode execution that calls the host-side MessageBox logic.",
        "A MessageBox should appear and the demo should complete without an error.",
        run_message_box_demo,
    },
    {
        "[8/16] host memory patch demo",
        "Demonstrates host-mode memory patches that override reads and writes for specific host addresses during emulation.",
        "The MessageBox should show the patched text and caption, and the printed host-side strings should remain original after deleting the patches.",
        run_message_box_patch_demo,
    },
    {
        "[9/16] zydis decoder & disassembler demo",
        "Demonstrates industry-standard Zydis decoding, formatting disassembly text, and instruction validation.",
        "Formatted assembly strings appear for multi-byte x86-64 instructions and validation correctly identifies valid and invalid instructions.",
        run_zydis_decoder_demo,
    },
    {
        "[10/16] asmjit tiered jit compilation demo",
        "Demonstrates tiered basic-block JIT compilation with AsmJit vs pure interpretation.",
        "Shows massive speedup factor (e.g. 10x-50x+ faster) on loop execution with JIT statistics.",
        run_jit_speedup_demo,
    },
    {
        "[11/16] remote process memory provider demo",
        "Demonstrates attaching to a process, demand-paging memory, and Copy-on-Write isolation.",
        "Guest reads original memory, guest writes mutate only the guest view, and host memory remains untouched.",
        run_remote_provider_demo,
    },
    {
        "[12/16] virtual guest heap manager demo",
        "Demonstrates guest virtual heap allocation, 16-byte alignment, coalescing, and canary defense.",
        "Heap allocation succeeds aligned to 16 bytes, and memory overflow attacks are trapped by canary verification.",
        run_virtual_heap_demo,
    },
    {
        "[13/16] binary analysis & deobfuscation suite demo",
        "Demonstrates instruction tracing (JSON), CFG recovery (DOT), opaque predicate solving, and taint tracking.",
        "Trace dumped to JSON, CFG exported to DOT, opaque predicates simplified, and taint correctly propagated.",
        run_binary_analysis_demo,
    },
    {
        "[14/16] instant state snapshot & time-travel demo",
        "Demonstrates capturing a full CPU and memory snapshot and restoring it in < 1 ms.",
        "Registers and memory are mutated, then snapshot restoration rewinds state with 100% fidelity.",
        run_snapshot_demo,
    },
    {
        "[15/16] in-memory windows pe loader demo",
        "Demonstrates parsing, mapping sections, applying base relocations, and resolving IAT for a real 64-bit PE.",
        "Shows mapped ImageBase, EntryPoint, and opcodes ready for immediate execution.",
        run_pe_loader_demo,
    },
    {
        "[16/16] embedded gdb remote serial protocol (rsp) debugger demo",
        "Demonstrates embedded GDB TCP server allowing IDA Pro, Ghidra, x64dbg, or GDB to attach live.",
        "Starts server on localhost, accepts client query for registers and halt status, and stops cleanly.",
        run_gdb_server_demo,
    },
};

constexpr int kDemoCount = (int)(sizeof(kDemos) / sizeof(kDemos[0]));

static void run_demo_at(int index) {
    const DemoEntry& demo = kDemos[index];
    present_demo(demo.title, demo.description, demo.success_hint);
    demo.run();
    finish_demo();
}

static void print_usage(const char* argv0) {
    std::cout << "usage: " << argv0 << " [--demo N|all]\n"
              << "  no args : interactive mode (cls + pause around every demo)\n"
              << "  --demo N: run only demo N (1.." << kDemoCount << "), no cls/pause\n"
              << "  --demo all: run every demo, no cls/pause\n"
              << std::endl;
}

int main(int argc, char** argv) {
    int single_demo = -1;
    bool run_all_noninteractive = false;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--demo") == 0 && i + 1 < argc) {
            const char* val = argv[i + 1];
            if (std::strcmp(val, "all") == 0) {
                run_all_noninteractive = true;
            }
            else {
                char* end = nullptr;
                long parsed = std::strtol(val, &end, 10);
                if (end == val || *end != '\0' || parsed < 1 || parsed > kDemoCount) {
                    std::cerr << "invalid demo index: " << val << std::endl;
                    print_usage(argv[0]);
                    return 1;
                }
                single_demo = (int)parsed - 1;
            }
            i++;
        }
        else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        else {
            std::cerr << "unknown arg: " << argv[i] << std::endl;
            print_usage(argv[0]);
            return 1;
        }
    }

    if (single_demo >= 0) {
        g_interactive = false;
        run_demo_at(single_demo);
        return 0;
    }
    if (run_all_noninteractive) {
        g_interactive = false;
        for (int i = 0; i < kDemoCount; i++) {
            run_demo_at(i);
        }
        return 0;
    }

    for (int i = 0; i < kDemoCount; i++) {
        run_demo_at(i);
    }
    return 0;
}
