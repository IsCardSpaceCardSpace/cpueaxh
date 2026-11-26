#define NOMINMAX

#include <windows.h>
#include <iostream>
#include <iomanip>
#include <cstring>
#include "demo/framework.hpp"
#include "new_features_test.hpp"

#pragma comment(lib, "cpueaxh.lib")

static void run_benchmarks() {
    std::cout << "\n================================================================" << std::endl;
    std::cout << " CPUEAXH PERFORMANCE & THROUGHPUT BENCHMARK (INTERPRETER)" << std::endl;
    std::cout << "================================================================" << std::endl;
    std::cout << std::left << std::setw(32) << "Benchmark Scenario"
              << " | " << std::setw(11) << "Time (ms)"
              << " | " << std::setw(13) << "Throughput"
              << std::endl;
    std::cout << "----------------------------------------------------------------" << std::endl;

    auto bench_fn = [](const char* name, const uint8_t* code, size_t code_size, uint64_t expected_insns) {
        cpueaxh_engine* engine = nullptr;
        cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &engine);

        const uint64_t code_addr = 0x400000;
        const uint64_t stack_addr = 0x700000;
        cpueaxh_mem_map(engine, code_addr, 0x10000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE | CPUEAXH_PROT_EXEC);
        cpueaxh_mem_map(engine, stack_addr, 0x10000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE);
        cpueaxh_mem_write(engine, code_addr, code, code_size);

        uint64_t rsp_val = stack_addr + 0x8000;
        cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RSP, &rsp_val);

        LARGE_INTEGER freq, t1, t2;
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&t1);

        cpueaxh_emu_start_function(engine, code_addr, 0, 50000000);

        QueryPerformanceCounter(&t2);
        double elapsed_ms = (t2.QuadPart - t1.QuadPart) * 1000.0 / freq.QuadPart;
        double mips = (expected_insns / (elapsed_ms / 1000.0)) / 1000000.0;

        uint64_t rax_val = 0;
        cpueaxh_reg_read(engine, CPUEAXH_X86_REG_RAX, &rax_val);

        std::cout << std::left << std::setw(32) << name
                  << " | " << std::right << std::setw(8) << std::fixed << std::setprecision(2) << elapsed_ms << " ms"
                  << " | " << std::setw(8) << std::fixed << std::setprecision(1) << mips << " MIPS"
                  << " (RAX=" << rax_val << ")"
                  << std::endl;

        cpueaxh_close(engine);
    };

    // 1. Tight ALU Loop: 1,000,000 iterations of (add rax, 1; sub rbx, 1; dec rcx; jnz) = 4,000,004 insns
    const uint8_t alu_loop[] = {
        0x48, 0xC7, 0xC0, 0x00, 0x00, 0x00, 0x00,             // mov rax, 0 (0..6)
        0x48, 0xC7, 0xC3, 0x00, 0x00, 0x00, 0x00,             // mov rbx, 0 (7..13)
        0x48, 0xC7, 0xC1, 0x40, 0x42, 0x0F, 0x00,             // mov rcx, 1000000 (14..20)
        // loop: offset 21
        0x48, 0x83, 0xC0, 0x01,                               // add rax, 1 (21..24)
        0x48, 0x83, 0xEB, 0x01,                               // sub rbx, 1 (25..28)
        0x48, 0xFF, 0xC9,                                     // dec rcx (29..31)
        0x75, 0xF3,                                           // jnz -13 -> offset 21 (32..33)
        0xC3                                                  // ret
    };
    bench_fn("Tight ALU Loop (1M iters, 4M ops)", alu_loop, sizeof(alu_loop), 4000004);

    // 2. Memory Load/Store Loop: 250,000 iterations of (mov [rsp], rax; mov rbx, [rsp]; dec rcx; jnz) = 1,000,004 insns
    const uint8_t mem_loop[] = {
        0x48, 0xC7, 0xC0, 0x78, 0x56, 0x34, 0x12,             // mov rax, 0x12345678 (0..6)
        0x48, 0xC7, 0xC1, 0x20, 0xD1, 0x03, 0x00,             // mov rcx, 250000 (7..13)
        // loop: offset 14
        0x48, 0x89, 0x04, 0x24,                               // mov [rsp], rax (14..17)
        0x48, 0x8B, 0x1C, 0x24,                               // mov rbx, [rsp] (18..21)
        0x48, 0xFF, 0xC9,                                     // dec rcx (22..24)
        0x75, 0xF3,                                           // jnz -13 -> offset 14 (25..26)
        0xC3                                                  // ret
    };
    bench_fn("Memory Read/Write (250k iters)", mem_loop, sizeof(mem_loop), 1000004);

    // 3. Inlined JMP & Jcc Loop: 500,000 iterations of (jmp short; jmp near; dec rcx; jnz) = 2,000,002 insns
    const uint8_t jmp_loop[] = {
        0x48, 0xC7, 0xC1, 0x20, 0xA1, 0x07, 0x00,             // mov rcx, 500000 (0..6)
        // loop: offset 7
        0xEB, 0x00,                                           // jmp +0 (7..8)
        0xE9, 0x00, 0x00, 0x00, 0x00,                         // jmp +0 (9..13)
        0x48, 0xFF, 0xC9,                                     // dec rcx (14..16)
        0x75, 0xF4,                                           // jnz -12 -> offset 7 (17..18)
        0xC3                                                  // ret
    };
    bench_fn("Inlined JMP & Jcc (500k iters)", jmp_loop, sizeof(jmp_loop), 2000002);

    std::cout << "================================================================\n" << std::endl;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--bench") == 0) {
        run_benchmarks();
        return 0;
    }

    if (!cpueaxh_new_features_test::run_all_new_tests()) {
        std::cerr << "[FAIL] New features test suite failed!" << std::endl;
        return 1;
    }
    if (!cpueaxh_test::run_all_tests()) {
        std::cerr << "[FAIL] Original test suite failed!" << std::endl;
        return 1;
    }
    std::cout << "[SUCCESS] ALL 58,752 BASELINE TESTS + ALL NEW UPGRADE TESTS PASSED!" << std::endl;

    run_benchmarks();
    return 0;
}
