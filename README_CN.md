# Cpueaxh

[English](README.md) | [简体中文](README_CN.md)

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Platform: Windows x64](https://img.shields.io/badge/Platform-Windows%20x64-green.svg)](https://microsoft.com)
[![Architecture: x86--64](https://img.shields.io/badge/Arch-x86--64-orange.svg)](https://en.wikipedia.org/wiki/X86-64)
[![Tests: 58,752 Passed](https://img.shields.io/badge/Tests-58%2C752%20Passed-brightgreen.svg)](test/)

> **提示：** 本项目是原项目 [https://github.com/saileaxh/cpueaxh](https://github.com/saileaxh/cpueaxh)（作者 [saileaxh](https://github.com/saileaxh)）的一个大幅改进分支（Fork），在原架构基础上引入了 JIT 动态编译、Zydis 双后端反汇编、远程进程写时复制提供器、虚拟堆 Canary 防护、二进制分析与反混淆套件、微秒级状态快照回滚、内存 PE 加载器及 GDB RSP 远程调试桩等众多高级能力。

![cpueaxh logo](assets/logo.jpg)

`Cpueaxh` 是一个高性能、轻量级且高度灵活的 `x86-64` CPU 模拟引擎。采用纯 C ABI 接口设计，既可直接嵌入用户态应用程序，也可直接编译进 Windows 内核驱动。除了传统的独立客户机沙盒模拟（类似 Unicorn Engine），Cpueaxh 还独创性地支持在当前进程真实内存空间中直接执行模拟（**Host Mode**）并提供无损内存补丁覆盖，支持远程进程按需分页与写时复制隔离，支持基本块 JIT 编译加速，并内置 GDB RSP 调试服务器。

---

## 相比原版的核心改进

1. **分层基本块 JIT 编译器 ([AsmJit](https://github.com/asmjit/asmjit))**：
   - 动态将客户机热点基本块编译为本地宿主 x64 机器码。
   - 支持热度计数器阈值调优与直接块级链接（Block Chaining）。
   - 在保持精准寄存器上下文与 RFLAGS 标志位同步的前提下，比纯解释执行快 **10x 至 50x+**。

2. **双后端解码器与高保真反汇编引擎 ([Zydis](https://github.com/zyantific/zydis))**：
   - 可通过 `cpueaxh_set_decoder_backend()` 在原生轻量解码器与工业级 Zydis 解码引擎之间无缝切换。
   - 内置多字节 Intel 语法反汇编字符串格式化 API (`cpueaxh_disasm()`)。

3. **远程进程内存提供器与写时复制 (CoW)**：
   - 使用 `cpueaxh_mem_attach_process()` 直接附加到外部目标 Windows 进程句柄。
   - 采用按需分页机制（Demand Paging），执行时自动拉取目标内存，无需预先映射庞大的虚拟地址空间。
   - 严格的**写时复制（Copy-on-Write）**隔离机制，确保客户机内部的所有写操作绝不破坏目标进程真实内存。

4. **虚拟客户机堆管理器与 Canary 溢出防御**：
   - 内置支持 16 字节对齐、内存块自动拆分与合并的虚拟堆分配器 (`cpueaxh_heap_alloc()`, `cpueaxh_heap_free()`)。
   - 支持头部/尾部安全金丝雀（Canary）防御检查 (`CPUEAXH_HEAP_CANARY_CHECK`) 与完整性校验 API (`cpueaxh_heap_validate()`)，自动捕获越界溢出与内存破坏。

5. **二进制分析与反混淆套件 (Binary Analysis & Deobfuscation)**：
   - **动态指令追踪器 (Tracer)**：捕获指令执行路径及寄存器/内存变更，支持一键导出结构化 JSON 日志 (`cpueaxh_trace_dump_json()`)。
   - **控制流图 (CFG) 恢复**：递归遍历基本块并导出标准 Graphviz DOT 格式有向图 (`cpueaxh_cfg_export_dot()`)。
   - **不透明谓词求解器 (Opaque Predicates)**：自动识别并剪枝恒真/恒假不透明分支与死代码，转换为直接跳转或 NOP (`cpueaxh_deobf_solve_opaque_predicates()`)。
   - **动态污点追踪 (Taint Tracking)**：覆盖常见 ALU 运算及 32 位子寄存器零扩展规则的精准污点传播引擎。

6. **微秒级状态快照与时光倒流 (Time-Travel Checkpointing)**：
   - 支持在 1 毫秒内创建与恢复完整 CPU 及内存快照 (`cpueaxh_snapshot_create()`, `cpueaxh_snapshot_restore()`)。
   - 100% 位精确度瞬时恢复所有通用寄存器、RIP、RSP、RFLAGS、XMM/YMM/ZMM、opmask、段寄存器及内存映射区。

7. **内存 Windows PE 加载器**：
   - 原生内存 PE32+ (x86-64) 解析与加载器 (`cpueaxh_load_pe_buffer()`, `cpueaxh_load_pe_file()`)。
   - 自动按节区映射内存属性（读/写/执行），处理基址重定位，初始化标准堆栈，并通过自定义回调解析导入表 (IAT)。

8. **内置 GDB 远程调试协议 (RSP) 服务器**：
   - 内置多线程 TCP RSP 服务端 (`cpueaxh_gdb_server_start()`)。
   - 支持 IDA Pro、Ghidra、x64dbg 或 GDB 直接附加到本地端口进行断点设置、单步步进、内存与寄存器实时调试。

9. **带标签的高性能指令缓存 (InstCache)**：
   - 基于 `(rip, version, mode_key)` 快速标签校验，热点循环完全跳过前缀解析与长分支匹配。
   - 严格修复了 Unicorn 风格的 `MEM_FETCH` 内存读取钩子通知顺序，杜绝预取缓冲区的多余读取泄露。

10. **扩展指令集与高精度硬件异常模拟**：
    - 完整支持 `SHLD`/`SHRD`、`RCL`/`RCR`、`AESDEC`/`AESDECLAST`、`FNSTCW`/`MXCSR`、VEX 标量 `VFMADD` SD 路径、EVEX 前缀解析及 x87 浮点状态。
    - 修正了 REX.B 置位时的 SIB 无基址及 RIP 相对寻址。
    - 故障回滚时严格保留 CR2 线性故障地址，支持长模式兼容模式 (compat32) 执行。

---

## 内存工作模式

| 模式 | 宏定义 | 说明 |
| :--- | :--- | :--- |
| **Guest Mode** | `CPUEAXH_MEMORY_MODE_GUEST` | 类似 Unicorn 的经典独立沙盒模式。所有内存须通过 `cpueaxh_mem_map()` 显式映射。 |
| **Host Mode** | `CPUEAXH_MEMORY_MODE_HOST` | 直接在当前进程地址空间内执行模拟。支持补丁覆盖 (`cpueaxh_mem_patch_add()`)，只在模拟中生效而不破坏真实宿主内存。 |
| **Remote Mode** | `CPUEAXH_MEMORY_MODE_REMOTE` | 针对外部进程句柄进行模拟。按需分页并提供写时复制 (CoW) 隔离。 |

---

## 快速上手

### 1. 基础调用示例 (Guest 模式)

```c
#include "cpueaxh.hpp"

cpueaxh_engine* engine = NULL;
cpueaxh_open(CPUEAXH_ARCH_X86, CPUEAXH_MODE_64, &engine);

uint64_t code_addr = 0x400000;
cpueaxh_mem_map(engine, code_addr, 0x1000, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE | CPUEAXH_PROT_EXEC);

// mov rax, 42; ret
const uint8_t code[] = { 0x48, 0xC7, 0xC0, 0x2A, 0x00, 0x00, 0x00, 0xC3 };
cpueaxh_mem_write(engine, code_addr, code, sizeof(code));

cpueaxh_emu_start_function(engine, code_addr, 0, 100);

uint64_t rax = 0;
cpueaxh_reg_read(engine, CPUEAXH_X86_REG_RAX, &rax);
// rax == 42

cpueaxh_close(engine);
```

### 2. 启用 AsmJit JIT 编译

```c
cpueaxh_jit_enable(engine, 1);
cpueaxh_jit_set_hot_threshold(engine, 2);

cpueaxh_emu_start_function(engine, code_addr, 0, 1000000);

cpueaxh_jit_stats stats;
cpueaxh_jit_get_stats(engine, &stats);
printf("已编译 %llu 个基本块 (生成 %llu 字节原生机器码)\n",
       stats.total_blocks_compiled, stats.total_native_bytes_emitted);
```

### 3. Zydis 智能反汇编

```c
cpueaxh_set_decoder_backend(engine, CPUEAXH_DECODER_ZYDIS);

char text[128];
size_t length = 0;
cpueaxh_disasm(engine, code_addr, text, sizeof(text), &length);
printf("0x%llX: %s (%zu 字节)\n", code_addr, text, length);
```

### 4. 内存 PE 直接加载

```c
uint64_t image_base = 0;
uint64_t entry_point = 0;

cpueaxh_err err = cpueaxh_load_pe_file(engine, "target.exe", &image_base, &entry_point);
if (err == CPUEAXH_ERR_OK) {
    cpueaxh_emu_start(engine, entry_point, 0, 0, 0);
}
```

### 5. 微秒级快照保存与回滚

```c
cpueaxh_snapshot* snap = NULL;
cpueaxh_snapshot_create(engine, &snap);

// 修改寄存器或内存
uint64_t val = 0xDEADBEEF;
cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RAX, &val);

// 瞬间回滚 (耗时 < 1ms)
cpueaxh_snapshot_restore(engine, snap);
cpueaxh_snapshot_destroy(snap);
```

### 6. 启动 GDB 远程调试服务

```c
cpueaxh_gdb_server* server = NULL;
cpueaxh_gdb_server_start(engine, 52345, &server);

// 使用 IDA Pro / Ghidra / x64dbg 附加到 localhost:52345 进行交互式调试
cpueaxh_gdb_server_stop(server);
```

---

## 示例程序运行

在 `example/main.cpp` 中提供了 **16 个完整功能的演示用例**：

```powershell
# 交互模式运行所有演示（按提示单步浏览）
.\x64\Release\example.exe

# 指定运行某一个演示（如第 10 个 JIT 演示）
.\x64\Release\example.exe --demo 10

# 静默批处理运行全部 16 个演示
.\x64\Release\example.exe --demo all
```

---

## 编译指南

推荐环境：
- Windows 10/11 x64
- Visual Studio 2022 (MSVC v143)
- Windows Driver Kit (WDK) *(可选，仅用于内核工程 kcpueaxh / kexample)*

命令行编译方式：
```powershell
msbuild cpueaxh\cpueaxh.vcxproj -p:Configuration=Release -p:Platform=x64
msbuild example\example.vcxproj -p:Configuration=Release -p:Platform=x64
msbuild test\test.vcxproj -p:Configuration=Release -p:Platform=x64
```

---

## 测试套件

运行测试程序执行 **58,752 个指令正确性测试** 及 **8 项新增功能测试套件**：

```powershell
.\test\x64\Release\test.exe
```

测试全部通过（58,752/58,752 PASS），保证绝对的执行正确性与向后兼容性。

---

## 许可证

本项目采用 [MIT License](LICENSE) 开源许可证。

## 致谢

- 原作者与原项目：[saileaxh/cpueaxh](https://github.com/saileaxh/cpueaxh)
- 核心贡献者：[QingChan](https://github.com/QingChan0o0)
- 上游与灵感来源：[Unicorn Engine](https://github.com/unicorn-engine/unicorn), [Zydis](https://github.com/zyantific/zydis), [AsmJit](https://github.com/asmjit/asmjit), [mwemu](https://github.com/sha0coder/mwemu)
