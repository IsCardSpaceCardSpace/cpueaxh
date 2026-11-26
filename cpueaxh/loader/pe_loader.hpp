#pragma once

#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include "../cpueaxh.hpp"

#if !defined(CPUEAXH_PLATFORM_KERNEL) && !defined(_KERNEL_MODE)

namespace cpueaxh_loader {

inline uint32_t rva_to_file_offset(const IMAGE_NT_HEADERS64* nt_hdrs, uint32_t rva) {
    if (!nt_hdrs) return 0;
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt_hdrs);
    for (WORD i = 0; i < nt_hdrs->FileHeader.NumberOfSections; ++i) {
        uint32_t sec_va = sec[i].VirtualAddress;
        uint32_t sec_sz = sec[i].Misc.VirtualSize ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
        if (rva >= sec_va && rva < sec_va + sec_sz) {
            return sec[i].PointerToRawData + (rva - sec_va);
        }
    }
    return rva; // Fallback for headers
}

inline cpueaxh_err load_pe_buffer_ex(cpueaxh_engine* engine, const void* pe_data, size_t pe_size,
                                      uint64_t* out_image_base, uint64_t* out_entry_point,
                                      cpueaxh_pe_resolver_t resolver, void* user_data) {
    if (!engine || !pe_data || pe_size < sizeof(IMAGE_DOS_HEADER)) {
        return CPUEAXH_ERR_ARG;
    }

    const auto* dos_hdr = (const IMAGE_DOS_HEADER*)pe_data;
    if (dos_hdr->e_magic != IMAGE_DOS_SIGNATURE || dos_hdr->e_lfanew <= 0 || (size_t)dos_hdr->e_lfanew >= pe_size) {
        return CPUEAXH_ERR_ARG;
    }

    const auto* nt_hdrs = (const IMAGE_NT_HEADERS64*)((const uint8_t*)pe_data + dos_hdr->e_lfanew);
    if (nt_hdrs->Signature != IMAGE_NT_SIGNATURE) {
        return CPUEAXH_ERR_ARG;
    }

    // Verify x86-64 executable
    if (nt_hdrs->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt_hdrs->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        return CPUEAXH_ERR_ARCH;
    }

    uint64_t preferred_base = nt_hdrs->OptionalHeader.ImageBase;
    uint32_t image_size = nt_hdrs->OptionalHeader.SizeOfImage;
    uint32_t aligned_image_size = (image_size + 0xFFF) & ~0xFFFULL;

    uint64_t image_base = preferred_base;
    cpueaxh_err err = cpueaxh_mem_map(engine, image_base, aligned_image_size,
                                      CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE | CPUEAXH_PROT_EXEC);
    if (err != CPUEAXH_ERR_OK) {
        // Fallback to alternative base address if preferred is occupied
        image_base = 0x140000000ULL;
        err = cpueaxh_mem_map(engine, image_base, aligned_image_size,
                              CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE | CPUEAXH_PROT_EXEC);
        if (err != CPUEAXH_ERR_OK) {
            return err;
        }
    }

    uint32_t headers_size = (std::min)(nt_hdrs->OptionalHeader.SizeOfHeaders, (DWORD)pe_size);
    cpueaxh_mem_write(engine, image_base, pe_data, headers_size);

    // Map each section into guest memory
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt_hdrs);
    for (WORD i = 0; i < nt_hdrs->FileHeader.NumberOfSections; ++i) {
        uint64_t sec_va = image_base + sec[i].VirtualAddress;
        uint32_t sec_vsize = sec[i].Misc.VirtualSize;
        uint32_t sec_rsize = sec[i].SizeOfRawData;
        uint32_t copy_size = (std::min)(sec_vsize ? sec_vsize : sec_rsize, sec_rsize);

        if (copy_size > 0 && sec[i].PointerToRawData < pe_size) {
            const void* raw_data = (const uint8_t*)pe_data + sec[i].PointerToRawData;
            cpueaxh_mem_write(engine, sec_va, raw_data, copy_size);
        }
    }

    // Process Base Relocations if image was loaded at a different base
    if (image_base != preferred_base) {
        int64_t delta = (int64_t)image_base - (int64_t)preferred_base;
        const auto& reloc_dir = nt_hdrs->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];

        if (reloc_dir.VirtualAddress != 0 && reloc_dir.Size != 0) {
            uint32_t reloc_offset = 0;
            while (reloc_offset < reloc_dir.Size) {
                uint32_t block_file_off = rva_to_file_offset(nt_hdrs, reloc_dir.VirtualAddress + reloc_offset);
                if (block_file_off + sizeof(IMAGE_BASE_RELOCATION) > pe_size) break;

                const auto* block = (const IMAGE_BASE_RELOCATION*)((const uint8_t*)pe_data + block_file_off);
                if (!block || block->SizeOfBlock <= sizeof(IMAGE_BASE_RELOCATION)) break;

                uint32_t count = (block->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / sizeof(uint16_t);
                const uint16_t* entries = (const uint16_t*)(block + 1);

                for (uint32_t i = 0; i < count; ++i) {
                    uint16_t type = entries[i] >> 12;
                    uint16_t offset = entries[i] & 0x0FFF;

                    if (type == IMAGE_REL_BASED_DIR64) {
                        uint64_t target_va = image_base + block->VirtualAddress + offset;
                        uint64_t val = 0;
                        cpueaxh_mem_read(engine, target_va, &val, sizeof(val));
                        val += delta;
                        cpueaxh_mem_write(engine, target_va, &val, sizeof(val));
                    } else if (type == IMAGE_REL_BASED_HIGHLOW) {
                        uint64_t target_va = image_base + block->VirtualAddress + offset;
                        uint32_t val = 0;
                        cpueaxh_mem_read(engine, target_va, &val, sizeof(val));
                        val += (uint32_t)delta;
                        cpueaxh_mem_write(engine, target_va, &val, sizeof(val));
                    }
                }
                reloc_offset += block->SizeOfBlock;
            }
        }
    }

    // Process Import Address Table (IAT)
    const auto& import_dir = nt_hdrs->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (import_dir.VirtualAddress != 0 && import_dir.Size != 0) {
        uint32_t import_file_off = rva_to_file_offset(nt_hdrs, import_dir.VirtualAddress);
        if (import_file_off < pe_size) {
            const auto* desc = (const IMAGE_IMPORT_DESCRIPTOR*)((const uint8_t*)pe_data + import_file_off);

            while (desc && desc->Name != 0) {
                uint32_t name_file_off = rva_to_file_offset(nt_hdrs, desc->Name);
                if (name_file_off < pe_size) {
                    const char* dll_name = (const char*)pe_data + name_file_off;
                    HMODULE hMod = LoadLibraryA(dll_name);

                    uint32_t thunk_rva = desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk;
                    uint32_t iat_rva = desc->FirstThunk;

                    if (thunk_rva && iat_rva) {
                        uint32_t thunk_off = rva_to_file_offset(nt_hdrs, thunk_rva);
                        const auto* thunk_data = (const uint64_t*)((const uint8_t*)pe_data + thunk_off);
                        uint32_t entry_idx = 0;

                        while (thunk_data && thunk_data[entry_idx] != 0) {
                            uint64_t val = thunk_data[entry_idx];
                            uint64_t fn_ptr = 0;

                            if (IMAGE_SNAP_BY_ORDINAL64(val)) {
                                WORD ordinal = (WORD)IMAGE_ORDINAL64(val);
                                if (resolver) {
                                    fn_ptr = resolver(dll_name, nullptr, ordinal, user_data);
                                }
                                if (fn_ptr == 0 && hMod) {
                                    fn_ptr = (uint64_t)GetProcAddress(hMod, (LPCSTR)ordinal);
                                }
                            } else {
                                uint32_t ibn_rva = (uint32_t)val;
                                uint32_t ibn_off = rva_to_file_offset(nt_hdrs, ibn_rva);
                                if (ibn_off < pe_size) {
                                    const auto* ibn = (const IMAGE_IMPORT_BY_NAME*)((const uint8_t*)pe_data + ibn_off);
                                    if (ibn) {
                                        if (resolver) {
                                            fn_ptr = resolver(dll_name, (const char*)ibn->Name, 0, user_data);
                                        }
                                        if (fn_ptr == 0 && hMod) {
                                            fn_ptr = (uint64_t)GetProcAddress(hMod, ibn->Name);
                                        }
                                    }
                                }
                            }

                            uint64_t iat_entry_va = image_base + iat_rva + entry_idx * sizeof(uint64_t);
                            cpueaxh_mem_write(engine, iat_entry_va, &fn_ptr, sizeof(fn_ptr));
                            entry_idx++;
                        }
                    }
                }
                desc++;
            }
        }
    }

    // Set up standard 2MB stack for execution
    const uint64_t stack_base = 0x70000000000ULL;
    const uint64_t stack_size = 0x200000ULL; // 2 MB
    cpueaxh_mem_map(engine, stack_base, stack_size, CPUEAXH_PROT_READ | CPUEAXH_PROT_WRITE);

    uint64_t rsp_val = stack_base + stack_size - 0x1000;
    uint64_t magic_ret = 0x00007FFFFFFFFFFFULL;
    cpueaxh_mem_write(engine, rsp_val, &magic_ret, sizeof(magic_ret));
    cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RSP, &rsp_val);
    cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RBP, &rsp_val);

    uint64_t entry_point = image_base + nt_hdrs->OptionalHeader.AddressOfEntryPoint;
    cpueaxh_reg_write(engine, CPUEAXH_X86_REG_RIP, &entry_point);

    if (out_image_base) *out_image_base = image_base;
    if (out_entry_point) *out_entry_point = entry_point;

    return CPUEAXH_ERR_OK;
}

inline cpueaxh_err load_pe_buffer(cpueaxh_engine* engine, const void* pe_data, size_t pe_size,
                                  uint64_t* out_image_base, uint64_t* out_entry_point) {
    return load_pe_buffer_ex(engine, pe_data, pe_size, out_image_base, out_entry_point, nullptr, nullptr);
}

inline cpueaxh_err load_pe_file_ex(cpueaxh_engine* engine, const char* pe_path,
                                   uint64_t* out_image_base, uint64_t* out_entry_point,
                                   cpueaxh_pe_resolver_t resolver, void* user_data) {
    if (!engine || !pe_path) {
        return CPUEAXH_ERR_ARG;
    }

    FILE* fp = nullptr;
    fopen_s(&fp, pe_path, "rb");
    if (!fp) {
        return CPUEAXH_ERR_ARG;
    }

    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    if (size <= 0) {
        fclose(fp);
        return CPUEAXH_ERR_ARG;
    }

    std::vector<uint8_t> buffer((size_t)size);
    size_t read_bytes = fread(buffer.data(), 1, (size_t)size, fp);
    fclose(fp);

    if (read_bytes != (size_t)size) {
        return CPUEAXH_ERR_ARG;
    }

    return load_pe_buffer_ex(engine, buffer.data(), buffer.size(), out_image_base, out_entry_point, resolver, user_data);
}

inline cpueaxh_err load_pe_file(cpueaxh_engine* engine, const char* pe_path,
                                uint64_t* out_image_base, uint64_t* out_entry_point) {
    return load_pe_file_ex(engine, pe_path, out_image_base, out_entry_point, nullptr, nullptr);
}

} // namespace cpueaxh_loader

#endif // !CPUEAXH_PLATFORM_KERNEL
