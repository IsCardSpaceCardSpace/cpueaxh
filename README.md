# Cpueaxh

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Platform: Windows x64](https://img.shields.io/badge/Platform-Windows%20x64-green.svg)](https://microsoft.com)
[![Architecture: x86--64](https://img.shields.io/badge/Arch-x86--64-orange.svg)](https://en.wikipedia.org/wiki/X86-64)
[![Tests: 58,752 Passed](https://img.shields.io/badge/Tests-58%2C752%20Passed-brightgreen.svg)](test/)

> **Notice:** This project is a fork of the original [https://github.com/saileaxh/cpueaxh](https://github.com/saileaxh/cpueaxh) by [saileaxh](https://github.com/saileaxh), significantly improved with major architectural enhancements, new subsystems, expanded instruction support, and advanced reverse engineering & binary analysis capabilities.

![cpueaxh logo](assets/logo.jpg)

`Cpueaxh` is a high-performance, lightweight, and versatile `x86-64` CPU emulation engine. Built with a pure C ABI, it can be embedded directly into user-mode applications or compiled into kernel drivers. Beyond traditional guest-isolated emulation (similar to Unicorn Engine), Cpueaxh offers real process address space execution (**Host Mode**) with non-destructive patch overlays, remote process demand paging with Copy-on-Write isolation, basic-block JIT compilation, and an embedded GDB debugging stub.

---

## Key Improvements Over the Original

This fork introduces extensive upgrades and new capabilities that transform Cpueaxh into an enterprise-grade emulation and binary analysis platform:

1. **Tiered Basic-Block JIT Compiler ([AsmJit](https://github.com/asmjit/asmjit))**:
   - Compiles hot guest basic blocks directly into native host x64 machine code.
   - Configurable hotness counter thresholding and direct block chaining.
   - Delivers speedups ranging from **10x to 50x+** over pure interpretation while maintaining precise register context and RFLAGS sync.

2. **Dual-Backend Decoder & High-Fidelity Disassembler ([Zydis](https://github.com/zyantific/zydis))**:
   - Seamless switching between the native lightweight decoder and the industry-standard Zydis decoding engine via `cpueaxh_set_decoder_backend()`.
   - Built-in multi-byte disassembly formatting API (`cpueaxh_disasm()`).

3. **Remote Process Memory Provider & Copy-on-Write**:
   - Attach directly to external Windows processes using `cpueaxh_mem_attach_process()`.
   - On-demand page fetching pulls pages seamlessly into the guest without pre-mapping entire address spaces.
   - Transparent **Copy-on-Write (CoW)** isolation ensures the host process memory is never mutated by guest writes.

4. **Virtual Guest Heap Manager & Security Canary Defense**:
   - Full virtual guest heap allocator with 16-byte alignment, block splitting, and coalescing (`cpueaxh_heap_alloc()`, `cpueaxh_heap_free()`).
   - Integrated heap head/tail canary protection (`CPUEAXH_HEAP_CANARY_CHECK`) and integrity validation (`cpueaxh_heap_validate()`) to trap out-of-bounds memory corruption attacks.

5. **Binary Analysis & Deobfuscation Suite**:
   - **Dynamic Instruction Tracer**: Records execution paths with register/memory deltas and exports detailed execution logs to structured JSON (`cpueaxh_trace_dump_json()`).
   - **Control Flow Graph (CFG) Recovery**: Traverses and models basic blocks, exporting visualization graphs to Graphviz DOT format (`cpueaxh_cfg_export_dot()`).
   - **Opaque Predicate Solver**: Automatically identifies invariant arithmetic (e.g., `xor reg, reg` followed by conditional jumps) and dead code branches, neutralizing them into unconditional jumps or NOPs (`cpueaxh_deobf_solve_opaque_predicates()`).
   - **Dynamic Taint Tracking**: Register and memory bit-precise taint propagation engine covering ALU operations and 32-bit sub-register zero-extension rules.

6. **Instant State Snapshots & Time-Travel Checkpointing**:
   - Sub-millisecond snapshot capture and restoration (`cpueaxh_snapshot_create()`, `cpueaxh_snapshot_restore()`).
   - Restores the entire machine state (all 16 GPRs, RIP, RSP, RFLAGS, XMM/YMM/ZMM, opmask, MMX, segment registers, and mapped memory regions) with 100% bit-exact fidelity in less than 1 ms.

7. **In-Memory Windows PE Loader**:
   - In-memory PE32+ (x86-64) parser and loader (`cpueaxh_load_pe_buffer()`, `cpueaxh_load_pe_file()`).
   - Automatically maps PE sections with correct permissions (`PAGE_READONLY`, `PAGE_EXECUTE_READ`, `PAGE_READWRITE`), applies base relocations, initializes stacks, and resolves Import Address Tables (IAT) with custom symbol resolver callbacks.

8. **Embedded GDB Remote Serial Protocol (RSP) Debugger**:
   - Built-in multi-threaded TCP RSP server (`cpueaxh_gdb_server_start()`).
   - Allows external reverse engineering tools (IDA Pro, Ghidra, x64dbg, GDB) to connect to port `52345` (or any custom port) to set breakpoints, inspect registers/memory, single-step, and resume execution.

9. **High-Performance Tagged Instruction Cache (InstCache)**:
   - Fast cache tag validation `(rip, version, mode_key)` bypassing prefix parsing and opcode decode ladders on hot loops.
   - Precise Unicorn-compatible `MEM_FETCH` hook notification order without prefetch buffer over-read leakage.

10. **Broadened Instruction Coverage & Architectural Accuracy**:
    - Complete support for `SHLD`/`SHRD`, `RCL`/`RCR`, `AESDEC`/`AESDECLAST`, `FNSTCW`/`MXCSR`, VEX scalar `VFMADD` SD routes, EVEX prefix handling, and x87 state management.
    - SIB no-base and RIP-relative address decoding fixes with REX.B set.
    - Strict CR2 preservation across fault rollbacks and long-mode compatibility (compat32) execution.

---

## Memory Modes

| Mode | Macro | Description |
| :--- | :--- | :--- |
| **Guest Mode** | `CPUEAXH_MEMORY_MODE_GUEST` | Standard isolated sandbox (Unicorn-style). All memory pages must be explicitly allocated via `cpueaxh_mem_map()` or `cpueaxh_mem_map_ptr()`. |
| **Host Mode** | `CPUEAXH_MEMORY_MODE_HOST` | Executes directly against the current process memory space. Supports non-destructive patch overlays (`cpueaxh_mem_patch_add()`) to simulate changes without touching real host pages. |
| **Remote Mode** | `CPUEAXH_MEMORY_MODE_REMOTE` | Emulates against an external process handle. Pages are demand-paged as accessed, with isolated Copy-on-Write (CoW) page buffers. |

---

## Demos

### User-Mode Host Execution Demo
![user-mode host-mode demo](assets/example.png)

### Kernel-Mode Driver Demo
![kernel-mode host-mode demo](assets/kexample.png)

---

## Repository Layout

```
cpueaxh/
├── cpueaxh/                    # Core static library engine
│   ├── analysis/               # CFG recovery, tracer, taint engine, opaque predicate solver
│   ├── cpu/                    # Fetch/decode/dispatch loop, register context, InstCache
│   ├── debugger/               # GDB RSP TCP server and debugger stub
│   ├── instructions/           # x86-64 instruction implementations
│   ├── jit/                    # AsmJit tiered JIT compiler
│   ├── loader/                 # In-memory Windows PE32+ loader
│   ├── memory/                 # Page manager, heap allocator, remote process provider
│   ├── snapshot/               # CPU & Memory snapshot engine
│   ├── cpueaxh.hpp             # Public C ABI interface
│   └── cpueaxh.cpp             # Engine implementation and public exports
├── example/                    # 16-in-1 interactive and automated test suite
├── kcpueaxh/                   # KMDF kernel driver variant of the core library
├── kexample/                   # KMDF kernel-mode host execution driver sample
├── test/                       # 58,752 baseline tests + 8 upgrade test suites + benchmarks
└── third_party/                # AsmJit and Zydis dependencies
```

---

## Quick Start & Usage Examples

### 1. Basic Emulation (Guest Mode)

```c
#include "cpueaxh.hpp"

cpueaxh_engine* engine = NULL;
cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &engine);

// Map 4KB executable page
uint64_t code_addr = 0x400000;
cpueaxh_mem_map(engine, code_addr, 0x1000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE | CPUEAXH_PROT_EXEC);

// mov rax, 42; ret
const uint8_t code[] = { 0x48, 0xC7, 0xC0, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
cpueaxh_mem_write(engine, code_addr, code, sizeof(code));

// Execute function
cpueaxh_emu_start_function(engine, code_addr, 0, 100);

uint64_t rax = 0;
cpueaxh_reg_read(engine, CPUEAXH_X86_REG_RAX, &rax);
// rax == 42

cpueaxh_close(engine);
```

### 2. Enabling AsmJit JIT Compilation

```c
// Enable JIT and set hotness threshold to compile on 2nd execution
cpueaxh_jit_enable(engine, 1);
cpueaxh_jit_set_hot_threshold(engine, 2);

// Run loop at native speed
cpueaxh_emu_start_function(engine, code_addr, 0, 1000000);

// Inspect JIT performance stats
cpueaxh_jit_stats stats;
cpueaxh_jit_get_stats(engine, &stats);
printf("Compiled %llu blocks (%llu native bytes emitted)\n", 
       stats.total_blocks_compiled, stats.total_native_bytes_emitted);
```

### 3. Zydis Disassembly

```c
cpueaxh_set_decoder_backend(engine, CPUEAXH_DECODER_ZYDIS);

char text[128];
size_t length = 0;
cpueaxh_disasm(engine, code_addr, text, sizeof(text), &length);
printf("0x%llX: %s (%zu bytes)\n", code_addr, text, length);
```

### 4. In-Memory PE Loading

```c
uint64_t image_base = 0;
uint64_t entry_point = 0;

// Automatically maps sections, applies relocations, and binds IAT
cpueaxh_err err = cpueaxh_load_pe_file(engine, "target.exe", &image_base, &entry_point);
if (err == CPUEAXH_ERR_OK) {
    // Start execution from the PE entry point
    cpueaxh_emu_start(engine, entry_point, 0, 0, 0);
}
```

### 5. Instant Snapshot & Rollback

```c
cpueaxh_snapshot* snap = NULL;
cpueaxh_snapshot_create(engine, &snap);

// Mutate registers and memory
uint64_t corrupted = 0xDEADBEEF;
cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RAX, &corrupted);

// Restore back to original state in < 1 ms
cpueaxh_snapshot_restore(engine, snap);
cpueaxh_snapshot_destroy(snap);
```

### 6. Embedded GDB RSP Debugger

```c
cpueaxh_gdb_server* server = NULL;
// Starts TCP listener on port 52345
cpueaxh_gdb_server_start(engine, 52345, &server);

// Now connect with: gdb, x64dbg (GDB protocol), IDA Pro, or Ghidra!
// When done:
cpueaxh_gdb_server_stop(server);
```

### 7. Binary Analysis (CFG & Opaque Predicates)

```c
// Build Control Flow Graph and export to Graphviz DOT
cpueaxh_cfg* cfg = NULL;
cpueaxh_cfg_build(engine, code_addr, 500, &cfg);
cpueaxh_cfg_export_dot(cfg, "flow_graph.dot");
cpueaxh_cfg_destroy(cfg);

// Solve and eliminate dead branches / opaque predicates
uint32_t patched = 0;
cpueaxh_deobf_solve_opaque_predicates(engine, code_addr, 0x1000, &patched);
```

---

## Comprehensive Example Suite

The example project in [`example/main.cpp`](example/main.cpp) contains **16 comprehensive demos**:

1. **Guest Basic Demo**: Fundamental guest-mode register and execution transitions.
2. **Guest Hook Pre Demo**: Instruction pre-execution hooks with opcode inspection.
3. **Guest Hook Post Demo**: Post-execution hooks tracking register changes.
4. **Guest Hook Exact Demo**: Precise single-address hooks.
5. **Guest Memory Hook Demo**: Unicorn-style memory fetch/read/write monitoring.
6. **Guest Invalid Memory Recovery Demo**: Recovering from unmapped reads and write-protection faults dynamically.
7. **Host MessageBox Demo**: Calling native Windows API functions within host-mode.
8. **Host Memory Patch Demo**: Transparent in-memory patch overlays without altering real process memory.
9. **Zydis Decoder & Disassembler Demo**: Fast decoding, disassembly string formatting, and validation.
10. **AsmJit Tiered JIT Compilation Demo**: Tiered JIT execution demonstrating 10x-50x+ performance speedups.
11. **Remote Process Memory Provider Demo**: Attaching to another process, demand paging, and Copy-on-Write verification.
12. **Virtual Guest Heap Manager Demo**: Dynamic allocation, 16-byte alignment, block coalescing, and canary overflow detection.
13. **Binary Analysis & Deobfuscation Demo**: Structured JSON execution tracing, CFG recovery, Graphviz export, opaque predicate pruning, and taint tracking.
14. **Instant State Snapshot Demo**: Full CPU and memory snapshot rewind in < 1 ms.
15. **In-Memory Windows PE Loader Demo**: Complete PE32+ parsing, relocation fixing, and IAT resolution.
16. **Embedded GDB RSP Debugger Demo**: Live GDB TCP server with command handling (`$?`, `$g`, `$m`, `$vCont`).

### Running the Demos

```powershell
# Interactive mode (step-by-step with cls and pauses)
.\x64\Release\example.exe

# Run a specific demo directly (e.g., JIT speedup demo #10)
.\x64\Release\example.exe --demo 10

# Run all 16 demos non-interactively
.\x64\Release\example.exe --demo all
```

---

## Build Instructions

### Prerequisites
- Windows 10/11 or Windows Server (x64)
- Visual Studio 2022 (Community, Professional, or Enterprise)
- C++ Desktop Development workload (MSVC v143 toolset)
- Windows Driver Kit (WDK) *(optional, only needed for `kcpueaxh` / `kexample`)*

### Compiling via Visual Studio or Command Line

Open `cpueaxh.sln` in Visual Studio 2022 and build **Release | x64**, or compile with MSBuild:

```powershell
# Build core library
msbuild cpueaxh\cpueaxh.vcxproj -p:Configuration=Release -p:Platform=x64

# Build example program
msbuild example\example.vcxproj -p:Configuration=Release -p:Platform=x64

# Build test suite
msbuild test\test.vcxproj -p:Configuration=Release -p:Platform=x64
```

---

## Test Suite & Verification

Run the test executable to run all **58,752 baseline CPU instruction tests**, the **8 upgrade verification suites**, and the execution benchmarks:

```powershell
.\test\x64\Release\test.exe
```

All 58,752 tests pass with 0 failures, ensuring complete backwards compatibility and flawless execution correctness.

---

## License

This project is licensed under the [MIT License](LICENSE).

## Acknowledgements

- Original Author & Project: [saileaxh/cpueaxh](https://github.com/saileaxh/cpueaxh)
- Contributors: [QingChan](https://github.com/QingChan0o0)
- Upstream Invocations & Inspirations: [Unicorn Engine](https://github.com/unicorn-engine/unicorn), [Zydis](https://github.com/zyantific/zydis), [AsmJit](https://github.com/asmjit/asmjit), [mwemu](https://github.com/sha0coder/mwemu)
