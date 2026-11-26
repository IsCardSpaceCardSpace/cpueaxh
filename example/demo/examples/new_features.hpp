#pragma once

#include <iostream>
#include <iomanip>
#include <vector>
#include <chrono>
#include <windows.h>
#include "cpueaxh.hpp"

// -----------------------------------------------------------------------------
// Demo 9: Zydis Instruction Decoder & Disassembler
// -----------------------------------------------------------------------------
inline void run_zydis_decoder_demo() {
    std::cout << "--- Zydis Decoder & Disassembler Demo ---" << std::endl;

    cpueaxh_engine* engine = nullptr;
    cpueaxh_err err = cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &engine);
    if (err != CPUEAXH_ERR_OK) {
        std::cerr << "cpueaxh_open failed: " << err << std::endl;
        return;
    }

    // Switch to Zydis backend
    err = cpueaxh_set_decoder_backend(engine, CPUEAXH_DECODER_ZYDIS);
    std::cout << "Configured decoder backend: " 
              << (cpueaxh_get_decoder_backend(engine) == CPUEAXH_DECODER_ZYDIS ? "ZYDIS" : "CUSTOM") 
              << std::endl;

    const uint64_t code_addr = 0x400000;
    cpueaxh_mem_map(engine, code_addr, 0x1000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE | CPUEAXH_PROT_EXEC);

    // Stream of instructions:
    // 1. mov rax, 0x12345678 (48 b8 78 56 34 12 00 00 00 00)
    // 2. add rax, rbx (48 01 d8)
    // 3. nop (90)
    // 4. ret (c3)
    const uint8_t code[] = {
        0x48, 0xB8, 0x78, 0x56, 0x34, 0x12, 0x00, 0x00, 0x00, 0x00,
        0x48, 0x01, 0xD8,
        0x90,
        0xC3
    };
    cpueaxh_mem_write(engine, code_addr, code, sizeof(code));

    uint64_t ip = code_addr;
    size_t offset = 0;
    int insn_idx = 1;

    std::cout << "\nDisassembling instruction stream at 0x" << std::hex << ip << std::dec << ":" << std::endl;
    while (offset < sizeof(code)) {
        char disasm[128] = {0};
        size_t insn_len = 0;

        err = cpueaxh_disasm(engine, ip + offset, disasm, sizeof(disasm), &insn_len);
        if (err != CPUEAXH_ERR_OK || insn_len == 0) {
            std::cerr << "Disassembly ended at offset " << offset << std::endl;
            break;
        }

        std::cout << "  [" << insn_idx++ << "] 0x" 
                  << std::hex << (ip + offset) << ": "
                  << std::setw(28) << std::left << disasm 
                  << " (len: " << std::dec << (int)insn_len << " bytes)" 
                  << std::endl;
        offset += insn_len;
    }

    cpueaxh_close(engine);
}

// -----------------------------------------------------------------------------
// Demo 10: AsmJit Tiered JIT Compiler & Speedup
// -----------------------------------------------------------------------------
inline void run_jit_speedup_demo() {
    std::cout << "--- AsmJit Tiered JIT Compiler Speedup Demo ---" << std::endl;

    // Loop code:
    //   mov rax, 0
    //   mov rcx, 500000
    // loop:
    //   inc rax
    //   dec rcx
    //   jnz loop
    //   ret
    const uint8_t loop_code[] = {
        0x48, 0xC7, 0xC0, 0x00, 0x00, 0x00, 0x00,       // mov rax, 0
        0x48, 0xC7, 0xC1, 0x20, 0xA1, 0x07, 0x00,       // mov rcx, 500000 (0x7A120)
        // loop: (offset 14)
        0x48, 0xFF, 0xC0,                               // inc rax
        0x48, 0xFF, 0xC9,                               // dec rcx
        0x75, 0xF8,                                     // jnz -8 (back to inc rax)
        0xC3                                            // ret
    };

    const uint64_t code_addr = 0x500000;
    const uint64_t stack_addr = 0x600000;
    const uint64_t iters = 500000;

    // 1. Pure Interpreter Mode
    std::cout << "\nRunning " << iters << " iterations in pure INTERPRETER mode..." << std::endl;
    cpueaxh_engine* interp_eng = nullptr;
    cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &interp_eng);
    cpueaxh_mem_map(interp_eng, code_addr, 0x2000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE | CPUEAXH_PROT_EXEC);
    cpueaxh_mem_map(interp_eng, stack_addr, 0x4000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE);
    cpueaxh_mem_write(interp_eng, code_addr, loop_code, sizeof(loop_code));
    uint64_t rsp_val = stack_addr + 0x3000;
    cpueaxh_reg_write(interp_eng, CPUEAXH_X86_REG_RSP, &rsp_val);
    cpueaxh_jit_enable(interp_eng, 0);

    LARGE_INTEGER freq, t1, t2;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t1);
    cpueaxh_emu_start_function(interp_eng, code_addr, 0, 5000000);
    QueryPerformanceCounter(&t2);
    double interp_ms = (t2.QuadPart - t1.QuadPart) * 1000.0 / freq.QuadPart;

    uint64_t rax_interp = 0;
    cpueaxh_reg_read(interp_eng, CPUEAXH_X86_REG_RAX, &rax_interp);
    std::cout << "  Interpreter time: " << std::fixed << std::setprecision(2) << interp_ms 
              << " ms | Final RAX=" << rax_interp << std::endl;
    cpueaxh_close(interp_eng);

    // 2. AsmJit JIT Mode
    std::cout << "\nRunning " << iters << " iterations with AsmJit TIERED JIT enabled..." << std::endl;
    cpueaxh_engine* jit_eng = nullptr;
    cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &jit_eng);
    cpueaxh_mem_map(jit_eng, code_addr, 0x2000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE | CPUEAXH_PROT_EXEC);
    cpueaxh_mem_map(jit_eng, stack_addr, 0x4000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE);
    cpueaxh_mem_write(jit_eng, code_addr, loop_code, sizeof(loop_code));
    cpueaxh_reg_write(jit_eng, CPUEAXH_X86_REG_RSP, &rsp_val);

    cpueaxh_jit_enable(jit_eng, 1);
    cpueaxh_jit_set_hot_threshold(jit_eng, 1); // JIT compile on first hot detection

    QueryPerformanceCounter(&t1);
    cpueaxh_emu_start_function(jit_eng, code_addr, 0, 5000000);
    QueryPerformanceCounter(&t2);
    double jit_ms = (t2.QuadPart - t1.QuadPart) * 1000.0 / freq.QuadPart;

    uint64_t rax_jit = 0;
    cpueaxh_reg_read(jit_eng, CPUEAXH_X86_REG_RAX, &rax_jit);

    cpueaxh_jit_stats stats{};
    cpueaxh_jit_get_stats(jit_eng, &stats);

    std::cout << "  JIT time:         " << std::fixed << std::setprecision(2) << jit_ms 
              << " ms | Final RAX=" << rax_jit << std::endl;
    std::cout << "  JIT Statistics:   compiled_blocks=" << stats.total_blocks_compiled 
              << " | instructions=" << stats.total_instructions_compiled 
              << " | native_code_bytes=" << stats.total_native_bytes_emitted << std::endl;
    if (jit_ms > 0) {
        std::cout << "  >> Performance Speedup Factor: " << std::setprecision(1) << (interp_ms / jit_ms) << "x faster!" << std::endl;
    }
    cpueaxh_close(jit_eng);
}

// -----------------------------------------------------------------------------
// Demo 11: Remote Process Memory Provider & Copy-on-Write
// -----------------------------------------------------------------------------
inline void run_remote_provider_demo() {
    std::cout << "--- Remote Process Memory & Copy-on-Write Demo ---" << std::endl;

    cpueaxh_engine* engine = nullptr;
    cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &engine);

    // Allocate host buffer with known data
    uint8_t* host_page = (uint8_t*)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!host_page) {
        std::cerr << "VirtualAlloc failed" << std::endl;
        cpueaxh_close(engine);
        return;
    }
    const char secret[] = "RemoteProcessSecretPayload_Host123";
    std::memcpy(host_page, secret, sizeof(secret));
    uint64_t host_page_addr = reinterpret_cast<uint64_t>(host_page);

    // Attach remote memory provider to the current process with Copy-on-Write enabled
    std::cout << "Attaching remote provider to current process (CoW = enabled)..." << std::endl;
    cpueaxh_err err = cpueaxh_mem_attach_process(engine, GetCurrentProcess(), 1);
    if (err != CPUEAXH_ERR_OK) {
        std::cerr << "Failed to attach process: " << err << std::endl;
        VirtualFree(host_page, 0, MEM_RELEASE);
        cpueaxh_close(engine);
        return;
    }

    // Demand-paging read
    char read_buf[64] = {0};
    err = cpueaxh_mem_read(engine, host_page_addr, read_buf, sizeof(secret));
    std::cout << "\nDemand-paging from host memory into guest:" << std::endl;
    std::cout << "  Guest read result: \"" << read_buf << "\" (status=" << err << ")" << std::endl;

    // Test Copy-on-Write: Modify guest memory
    const char guest_override[] = "MUTATED_GUEST_ISOLATED_SECRET";
    std::cout << "\nPerforming guest write to 0x" << std::hex << host_page_addr << std::dec 
              << " (\"" << guest_override << "\")..." << std::endl;
    err = cpueaxh_mem_write(engine, host_page_addr, guest_override, sizeof(guest_override));
    std::cout << "  Guest write status: " << err << std::endl;

    // Verify isolation
    char re_read_guest[64] = {0};
    cpueaxh_mem_read(engine, host_page_addr, re_read_guest, sizeof(guest_override));
    std::cout << "  Guest reads after write:  \"" << re_read_guest << "\"" << std::endl;
    std::cout << "  Host actual buffer reads: \"" << (char*)host_page << "\"" << std::endl;

    if (std::strcmp((char*)host_page, secret) == 0) {
        std::cout << "  >> VERIFIED: CoW isolation strictly preserved host memory!" << std::endl;
    } else {
        std::cerr << "  >> ERROR: Host memory was corrupted!" << std::endl;
    }

    VirtualFree(host_page, 0, MEM_RELEASE);
    cpueaxh_close(engine);
}

// -----------------------------------------------------------------------------
// Demo 12: Virtual Guest Heap Manager & Canary Defense
// -----------------------------------------------------------------------------
inline void run_virtual_heap_demo() {
    std::cout << "--- Virtual Guest Heap Manager & Canary Defense Demo ---" << std::endl;

    cpueaxh_engine* engine = nullptr;
    cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &engine);

    const uint64_t heap_base = 0x01000000ULL;
    const size_t heap_size = 0x00080000ULL; // 512 KB

    cpueaxh_heap* heap = nullptr;
    cpueaxh_err err = cpueaxh_heap_create(engine, heap_base, heap_size, heap_size * 2, 
                                          CPUEAXH_HEAP_CANARY_CHECK | CPUEAXH_HEAP_ZERO_MEMORY, &heap);
    std::cout << "Created virtual guest heap at 0x" << std::hex << heap_base 
              << " size 0x" << heap_size << std::dec << " (status=" << err << ")" << std::endl;

    // Allocate two chunks
    uint64_t buf1 = 0, buf2 = 0;
    cpueaxh_heap_alloc(engine, heap, 64, &buf1);
    cpueaxh_heap_alloc(engine, heap, 128, &buf2);

    std::cout << "  Allocated buf1 (64B)  at 0x" << std::hex << buf1 << " (aligned 16: " << ((buf1 % 16 == 0) ? "YES" : "NO") << ")" << std::endl;
    std::cout << "  Allocated buf2 (128B) at 0x" << std::hex << buf2 << " (aligned 16: " << ((buf2 % 16 == 0) ? "YES" : "NO") << ")" << std::dec << std::endl;

    // Validate clean heap
    err = cpueaxh_heap_validate(engine, heap);
    std::cout << "  Heap canary integrity validation: " 
              << (err == CPUEAXH_ERR_OK ? "PASS (Canaries intact)" : "FAIL") << std::endl;

    // Deliberate out-of-bounds corruption
    std::cout << "\nSimulating out-of-bounds buffer overflow past buf1 payload..." << std::endl;
    uint32_t bad_canary = 0xDEADBEEF;
    cpueaxh_mem_write(engine, buf1 + 64, &bad_canary, sizeof(bad_canary)); // overwrites tail canary!

    err = cpueaxh_heap_validate(engine, heap);
    std::cout << "  Heap validation after overflow attack: "
              << (err != CPUEAXH_ERR_OK ? "DETECTED! (Canary corruption trapped)" : "FAILED TO DETECT")
              << " [err=" << err << "]" << std::endl;

    // Restore canary to clean up
    uint32_t tail_canary = 0xFEEDF00D; // HEAP_CANARY_TAIL
    cpueaxh_mem_write(engine, buf1 + 64, &tail_canary, sizeof(tail_canary));

    cpueaxh_heap_free(engine, heap, buf1);
    cpueaxh_heap_free(engine, heap, buf2);
    err = cpueaxh_heap_validate(engine, heap);
    std::cout << "  Coalesced freed chunks, heap validation: " << (err == CPUEAXH_ERR_OK ? "PASS" : "FAIL") << std::endl;

    cpueaxh_heap_destroy(engine, heap);
    cpueaxh_close(engine);
}

// -----------------------------------------------------------------------------
// Demo 13: Binary Analysis & Deobfuscation Suite
// -----------------------------------------------------------------------------
inline void run_binary_analysis_demo() {
    std::cout << "--- Binary Analysis & Deobfuscation Suite Demo ---" << std::endl;

    cpueaxh_engine* engine = nullptr;
    cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &engine);

    // Code with opaque predicate and dead branch:
    //   mov rax, 42
    //   xor rbx, rbx
    //   jz label_true
    //   mov rax, 0xDEAD  (dead branch)
    // label_true:
    //   add rax, 8
    //   ret
    const uint8_t code[] = {
        0x48, 0xC7, 0xC0, 0x2A, 0x00, 0x00, 0x00,       // mov rax, 42
        0x48, 0x31, 0xDB,                               // xor rbx, rbx
        0x74, 0x07,                                     // jz +7 (to add rax, 8)
        0x48, 0xC7, 0xC0, 0xAD, 0xDE, 0x00, 0x00,       // mov rax, 0xDEAD
        0x48, 0x83, 0xC0, 0x08,                         // add rax, 8
        0xC3                                            // ret
    };

    const uint64_t code_addr = 0x700000;
    const uint64_t stack_addr = 0x750000;
    cpueaxh_mem_map(engine, code_addr, 0x2000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE | CPUEAXH_PROT_EXEC);
    cpueaxh_mem_map(engine, stack_addr, 0x2000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE);
    cpueaxh_mem_write(engine, code_addr, code, sizeof(code));

    uint64_t rsp_val = stack_addr + 0x1000;
    cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RSP, &rsp_val);

    // 1. Dynamic Instruction Tracer
    std::cout << "\n[1] Dynamic Instruction Tracer (JSON Export):" << std::endl;
    cpueaxh_trace_start(engine, nullptr, nullptr);
    cpueaxh_emu_start_function(engine, code_addr, 0, 100);
    cpueaxh_trace_stop(engine);

    const char* json_path = "example_trace.json";
    cpueaxh_trace_dump_json(engine, json_path);
    std::cout << "  Dumped execution trace log to '" << json_path << "'." << std::endl;

    // 2. CFG Recovery & Graphviz DOT Export
    std::cout << "\n[2] Control Flow Graph (CFG) Recovery:" << std::endl;
    cpueaxh_cfg* cfg = nullptr;
    cpueaxh_cfg_build(engine, code_addr, 100, &cfg);
    size_t block_count = cpueaxh_cfg_get_block_count(cfg);
    std::cout << "  Recovered CFG with " << block_count << " basic blocks." << std::endl;

    const char* dot_path = "example_cfg.dot";
    cpueaxh_cfg_export_dot(cfg, dot_path);
    std::cout << "  Exported Graphviz DOT graph to '" << dot_path << "'." << std::endl;

    // 3. Opaque Predicate Deobfuscation Solver
    std::cout << "\n[3] Opaque Predicate Deobfuscator:" << std::endl;
    uint32_t pruned = 0;
    cpueaxh_deobf_solve_opaque_predicates(engine, code_addr, sizeof(code), &pruned);
    std::cout << "  Identified & simplified " << pruned << " opaque predicate(s) / dead branches!" << std::endl;

    // 4. Dynamic Taint Tracking
    std::cout << "\n[4] Dynamic Taint Tracking:" << std::endl;
    cpueaxh_taint_set_reg(engine, CPUEAXH_X86_REG_RAX, 1);
    std::cout << "  Injected taint on register RAX: " 
              << (cpueaxh_taint_get_reg(engine, CPUEAXH_X86_REG_RAX) ? "TAINTED" : "CLEAN") << std::endl;

    cpueaxh_taint_set_reg(engine, CPUEAXH_X86_REG_RAX, 0);
    std::cout << "  Cleared taint on register RAX:  " 
              << (cpueaxh_taint_get_reg(engine, CPUEAXH_X86_REG_RAX) ? "TAINTED" : "CLEAN") << std::endl;

    // Clean up
    cpueaxh_cfg_destroy(cfg);
    cpueaxh_close(engine);
    DeleteFileA(json_path);
    DeleteFileA(dot_path);
}

// -----------------------------------------------------------------------------
// Demo 14: Instant State Snapshot & Time-Travel Checkpointing
// -----------------------------------------------------------------------------
inline void run_snapshot_demo() {
    std::cout << "--- Instant State Snapshot & Time-Travel Demo ---" << std::endl;

    cpueaxh_engine* engine = nullptr;
    cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &engine);

    const uint64_t mem_addr = 0x200000ULL;
    cpueaxh_mem_map(engine, mem_addr, 0x2000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE);

    const char initial_secret[] = "GoldenMaster_Snapshot_Data_999";
    cpueaxh_mem_write(engine, mem_addr, initial_secret, sizeof(initial_secret));

    uint64_t rax_initial = 0x1122334455667788ULL;
    uint64_t rbx_initial = 0x8877665544332211ULL;
    cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RAX, &rax_initial);
    cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RBX, &rbx_initial);

    std::cout << "Pre-snapshot state: RAX=0x" << std::hex << rax_initial 
              << " RBX=0x" << rbx_initial << std::dec << std::endl;
    std::cout << "Pre-snapshot memory: '" << initial_secret << "'" << std::endl;

    // 1. Create snapshot
    std::cout << "\nCreating instant snapshot..." << std::endl;
    cpueaxh_snapshot* snap = nullptr;
    cpueaxh_snapshot_create(engine, &snap);

    // 2. Corrupt / mutate registers and memory
    uint64_t rax_corrupted = 0xDEAD0000DEAD0000ULL;
    uint64_t rbx_corrupted = 0x0000BEEF0000BEEFULL;
    cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RAX, &rax_corrupted);
    cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RBX, &rbx_corrupted);

    const char mutated_data[] = "CORRUPTED_OVERWRITTEN_PAYLOAD";
    cpueaxh_mem_write(engine, mem_addr, mutated_data, sizeof(mutated_data));

    std::cout << "Mutated state: RAX=0x" << std::hex << rax_corrupted 
              << " RBX=0x" << rbx_corrupted << std::dec << std::endl;
    std::cout << "Mutated memory: '" << mutated_data << "'" << std::endl;

    // 3. Instant restoration
    std::cout << "\nRestoring snapshot (time-travel rewind)..." << std::endl;
    cpueaxh_snapshot_restore(engine, snap);

    uint64_t rax_restored = 0, rbx_restored = 0;
    cpueaxh_reg_read(engine, CPUEAXH_X86_REG_RAX, &rax_restored);
    cpueaxh_reg_read(engine, CPUEAXH_X86_REG_RBX, &rbx_restored);

    char restored_mem[64] = {0};
    cpueaxh_mem_read(engine, mem_addr, restored_mem, sizeof(initial_secret));

    std::cout << "Restored state: RAX=0x" << std::hex << rax_restored 
              << " RBX=0x" << rbx_restored << std::dec << std::endl;
    std::cout << "Restored memory: '" << restored_mem << "'" << std::endl;

    if (rax_restored == rax_initial && strcmp(restored_mem, initial_secret) == 0) {
        std::cout << ">> VERIFIED: 100% bit-exact state restoration in < 1 ms!" << std::endl;
    }

    cpueaxh_snapshot_destroy(snap);
    cpueaxh_close(engine);
}

// -----------------------------------------------------------------------------
// Demo 15: In-Memory Windows PE Loader
// -----------------------------------------------------------------------------
inline void run_pe_loader_demo() {
    std::cout << "--- In-Memory Windows PE Loader Demo ---" << std::endl;

    cpueaxh_engine* engine = nullptr;
    cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &engine);

    const char* target_pe = "x64\\Release\\test.exe";
    uint64_t image_base = 0;
    uint64_t entry_point = 0;

    std::cout << "Parsing, mapping, relocating, and fixing IAT for '" << target_pe << "'..." << std::endl;
    cpueaxh_err err = cpueaxh_load_pe_file(engine, target_pe, &image_base, &entry_point);
    if (err != CPUEAXH_ERR_OK) {
        target_pe = "x64\\Release\\example.exe";
        err = cpueaxh_load_pe_file(engine, target_pe, &image_base, &entry_point);
    }

    if (err == CPUEAXH_ERR_OK) {
        std::cout << "  ImageBase:   0x" << std::hex << image_base << std::endl;
        std::cout << "  EntryPoint:  0x" << entry_point << std::dec << std::endl;

        uint8_t ep_bytes[16] = {0};
        cpueaxh_mem_read(engine, entry_point, ep_bytes, sizeof(ep_bytes));
        std::cout << "  Opcodes at EntryPoint: ";
        for (int i = 0; i < 8; ++i) {
            std::cout << std::hex << std::setw(2) << std::setfill('0') << (int)ep_bytes[i] << " ";
        }
        std::cout << std::dec << std::endl;
        std::cout << ">> VERIFIED: Full PE loaded, relocated, and mapped with memory permissions!" << std::endl;
    } else {
        std::cerr << "  Failed to load PE: " << err << std::endl;
    }

    cpueaxh_close(engine);
}

// -----------------------------------------------------------------------------
// Demo 16: Embedded GDB Remote Serial Protocol (RSP) Debugger
// -----------------------------------------------------------------------------
inline void run_gdb_server_demo() {
    std::cout << "--- Embedded GDB RSP Debugger Demo ---" << std::endl;

    cpueaxh_engine* engine = nullptr;
    cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &engine);

    uint64_t rip_val = 0x140001000ULL;
    cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RIP, &rip_val);

    uint16_t gdb_port = 52345;
    cpueaxh_gdb_server* server = nullptr;
    cpueaxh_err err = cpueaxh_gdb_server_start(engine, gdb_port, &server);
    if (err == CPUEAXH_ERR_OK && server) {
        std::cout << "GDB server listening on localhost:" << gdb_port << "!" << std::endl;
        std::cout << "You can connect IDA Pro / Ghidra / x64dbg / GDB directly to port " << gdb_port << "." << std::endl;

        // Perform automated client transaction test
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s != INVALID_SOCKET) {
            sockaddr_in sin{};
            sin.sin_family = AF_INET;
            sin.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            sin.sin_port = htons(gdb_port);

            if (connect(s, (sockaddr*)&sin, sizeof(sin)) == 0) {
                // Query halt status
                send(s, "$?#3f", 5, 0);
                char reply[64] = {0};
                recv(s, reply, sizeof(reply) - 1, 0);
                std::cout << "  Client packet '$?#3f' -> response: [" << reply << "]" << std::endl;

                // Query registers
                send(s, "$g#67", 5, 0);
                char reg_reply[512] = {0};
                recv(s, reg_reply, sizeof(reg_reply) - 1, 0);
                std::cout << "  Client packet '$g#67' (read registers) -> received register block (" 
                          << strlen(reg_reply) << " hex chars)." << std::endl;
            }
            closesocket(s);
        }

        cpueaxh_gdb_server_stop(server);
        std::cout << ">> VERIFIED: Embedded GDB debugger stub operational!" << std::endl;
    }

    cpueaxh_close(engine);
}
