#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <unordered_set>
#include <thread>
#include <atomic>
#include "../cpueaxh.hpp"
#include "../cpueaxh_internal.hpp"

#pragma comment(lib, "ws2_32.lib")

#if !defined(CPUEAXH_PLATFORM_KERNEL) && !defined(_KERNEL_MODE)

namespace cpueaxh_gdb {

inline uint8_t compute_checksum(const char* data, size_t len) {
    uint8_t sum = 0;
    for (size_t i = 0; i < len; ++i) {
        sum += (uint8_t)data[i];
    }
    return sum;
}

inline std::string to_hex_le(uint64_t val, size_t bytes) {
    static const char hex_chars[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes * 2);
    for (size_t b = 0; b < bytes; ++b) {
        uint8_t byte = (uint8_t)((val >> (b * 8)) & 0xFF);
        out.push_back(hex_chars[(byte >> 4) & 0xF]);
        out.push_back(hex_chars[byte & 0xF]);
    }
    return out;
}

inline uint64_t from_hex_le(const char* hex, size_t bytes) {
    uint64_t val = 0;
    for (size_t b = 0; b < bytes; ++b) {
        char h1 = hex[b * 2];
        char h2 = hex[b * 2 + 1];
        uint8_t v1 = (h1 >= 'a') ? (h1 - 'a' + 10) : (h1 >= 'A' ? (h1 - 'A' + 10) : (h1 - '0'));
        uint8_t v2 = (h2 >= 'a') ? (h2 - 'a' + 10) : (h2 >= 'A' ? (h2 - 'A' + 10) : (h2 - '0'));
        uint8_t byte = (v1 << 4) | v2;
        val |= ((uint64_t)byte << (b * 8));
    }
    return val;
}

struct GdbServer {
    cpueaxh_engine* engine = nullptr;
    SOCKET listen_sock = INVALID_SOCKET;
    SOCKET client_sock = INVALID_SOCKET;
    uint16_t port = 0;
    std::atomic<bool> running{false};
    std::thread worker_thread;
    std::unordered_set<uint64_t> breakpoints;
};

inline void send_packet(SOCKET sock, const char* payload) {
    size_t len = strlen(payload);
    uint8_t csum = compute_checksum(payload, len);
    char buf[4096];
    int written = sprintf_s(buf, sizeof(buf), "$%s#%02x", payload, csum);
    if (written > 0) {
        send(sock, buf, written, 0);
    }
}

inline void handle_gdb_client(GdbServer* server) {
    SOCKET s = server->client_sock;
    char recv_buf[4096];

    // Read all GPRs in x86-64 GDB order
    // RAX, RBX, RCX, RDX, RSI, RDI, RBP, RSP, R8..R15, RIP, RFLAGS
    static const int gdb_regs[] = {
        CPUEAXH_X86_REG_RAX, CPUEAXH_X86_REG_RBX, CPUEAXH_X86_REG_RCX, CPUEAXH_X86_REG_RDX,
        CPUEAXH_X86_REG_RSI, CPUEAXH_X86_REG_RDI, CPUEAXH_X86_REG_RBP, CPUEAXH_X86_REG_RSP,
        CPUEAXH_X86_REG_R8,  CPUEAXH_X86_REG_R9,  CPUEAXH_X86_REG_R10, CPUEAXH_X86_REG_R11,
        CPUEAXH_X86_REG_R12, CPUEAXH_X86_REG_R13, CPUEAXH_X86_REG_R14, CPUEAXH_X86_REG_R15,
        CPUEAXH_X86_REG_RIP, CPUEAXH_X86_REG_EFLAGS
    };

    while (server->running) {
        int bytes = recv(s, recv_buf, sizeof(recv_buf) - 1, 0);
        if (bytes <= 0) {
            break;
        }
        recv_buf[bytes] = '\0';

        // GDB sends '+' or '-' ACKs or '$packet#checksum'
        for (int i = 0; i < bytes; ++i) {
            if (recv_buf[i] == '$') {
                const char* pkt_start = &recv_buf[i + 1];
                const char* hash = strchr(pkt_start, '#');
                if (!hash) break;

                std::string pkt(pkt_start, hash - pkt_start);
                // Send immediate ACK '+'
                send(s, "+", 1, 0);

                if (pkt == "?") {
                    // Send stop reason: SIGTRAP (5)
                    send_packet(s, "S05");
                }
                else if (pkt.rfind("qSupported", 0) == 0) {
                    send_packet(s, "PacketSize=1000;hwbreak+;qXfer:features:read+");
                }
                else if (pkt == "g") {
                    std::string hex_reply;
                    for (int reg_id : gdb_regs) {
                        uint64_t val = 0;
                        cpueaxh_reg_read(server->engine, reg_id, &val);
                        size_t sz = (reg_id == CPUEAXH_X86_REG_EFLAGS) ? 4 : 8;
                        hex_reply += to_hex_le(val, sz);
                    }
                    send_packet(s, hex_reply.c_str());
                }
                else if (pkt[0] == 'm') {
                    // Memory read: m<addr>,<length>
                    uint64_t addr = 0;
                    size_t len = 0;
                    if (sscanf_s(pkt.c_str() + 1, "%llx,%zx", &addr, &len) == 2 && len < 2048) {
                        std::vector<uint8_t> mem(len);
                        cpueaxh_err err = cpueaxh_mem_read(server->engine, addr, mem.data(), len);
                        if (err == CPUEAXH_ERR_OK) {
                            std::string hex_str;
                            static const char hex_c[] = "0123456789abcdef";
                            for (size_t b = 0; b < len; ++b) {
                                hex_str.push_back(hex_c[(mem[b] >> 4) & 0xF]);
                                hex_str.push_back(hex_c[mem[b] & 0xF]);
                            }
                            send_packet(s, hex_str.c_str());
                        } else {
                            send_packet(s, "E01");
                        }
                    } else {
                        send_packet(s, "E01");
                    }
                }
                else if (pkt[0] == 's') {
                    uint64_t cur_rip = 0;
                    cpueaxh_reg_read(server->engine, CPUEAXH_X86_REG_RIP, &cur_rip);
                    cpueaxh_emu_start(server->engine, cur_rip, 0, 0, 1);
                    send_packet(s, "S05");
                }
                else if (pkt[0] == 'c') {
                    // Continue until breakpoint or exit
                    uint64_t cur_rip = 0;
                    cpueaxh_reg_read(server->engine, CPUEAXH_X86_REG_RIP, &cur_rip);

                    while (server->running) {
                        cpueaxh_err err = cpueaxh_emu_start(server->engine, cur_rip, 0, 0, 1);
                        if (err != CPUEAXH_ERR_OK) break;
                        cpueaxh_reg_read(server->engine, CPUEAXH_X86_REG_RIP, &cur_rip);
                        if (server->breakpoints.find(cur_rip) != server->breakpoints.end()) {
                            break;
                        }
                    }
                    send_packet(s, "S05");
                }
                else if (pkt.rfind("Z0,", 0) == 0) {
                    // Add software breakpoint: Z0,<addr>,<kind>
                    uint64_t bp_addr = 0;
                    if (sscanf_s(pkt.c_str() + 3, "%llx", &bp_addr) == 1) {
                        server->breakpoints.insert(bp_addr);
                        send_packet(s, "OK");
                    } else {
                        send_packet(s, "E01");
                    }
                }
                else if (pkt.rfind("z0,", 0) == 0) {
                    // Remove software breakpoint: z0,<addr>,<kind>
                    uint64_t bp_addr = 0;
                    if (sscanf_s(pkt.c_str() + 3, "%llx", &bp_addr) == 1) {
                        server->breakpoints.erase(bp_addr);
                        send_packet(s, "OK");
                    } else {
                        send_packet(s, "E01");
                    }
                }
                else if (pkt[0] == 'k') {
                    server->running = false;
                    send_packet(s, "OK");
                    break;
                }
                else if (pkt == "vCont?") {
                    send_packet(s, "vCont;c;s");
                }
                else if (pkt.rfind("vCont;c", 0) == 0) {
                    uint64_t cur_rip = 0;
                    cpueaxh_reg_read(server->engine, CPUEAXH_X86_REG_RIP, &cur_rip);
                    while (server->running) {
                        cpueaxh_err err = cpueaxh_emu_start(server->engine, cur_rip, 0, 0, 1);
                        if (err != CPUEAXH_ERR_OK) break;
                        cpueaxh_reg_read(server->engine, CPUEAXH_X86_REG_RIP, &cur_rip);
                        if (server->breakpoints.find(cur_rip) != server->breakpoints.end()) {
                            break;
                        }
                    }
                    send_packet(s, "S05");
                }
                else if (pkt.rfind("vCont;s", 0) == 0) {
                    uint64_t cur_rip = 0;
                    cpueaxh_reg_read(server->engine, CPUEAXH_X86_REG_RIP, &cur_rip);
                    cpueaxh_emu_start(server->engine, cur_rip, 0, 0, 1);
                    send_packet(s, "S05");
                }
                else if (pkt == "qAttached") {
                    send_packet(s, "1");
                }
                else if (pkt == "qOffsets") {
                    send_packet(s, "Text=0;Data=0;Bss=0");
                }
                else if (pkt[0] == 'p') {
                    int reg_idx = (int)strtol(pkt.c_str() + 1, nullptr, 16);
                    if (reg_idx >= 0 && reg_idx < (int)(sizeof(gdb_regs) / sizeof(gdb_regs[0]))) {
                        uint64_t val = 0;
                        cpueaxh_reg_read(server->engine, gdb_regs[reg_idx], &val);
                        size_t sz = (gdb_regs[reg_idx] == CPUEAXH_X86_REG_EFLAGS) ? 4 : 8;
                        send_packet(s, to_hex_le(val, sz).c_str());
                    } else {
                        send_packet(s, "E01");
                    }
                }
                else if (pkt[0] == 'P') {
                    int reg_idx = 0;
                    char hex_val[32] = {};
                    if (sscanf_s(pkt.c_str() + 1, "%x=%31s", &reg_idx, hex_val, (unsigned)sizeof(hex_val)) == 2) {
                        if (reg_idx >= 0 && reg_idx < (int)(sizeof(gdb_regs) / sizeof(gdb_regs[0]))) {
                            size_t sz = (gdb_regs[reg_idx] == CPUEAXH_X86_REG_EFLAGS) ? 4 : 8;
                            uint64_t val = from_hex_le(hex_val, sz);
                            cpueaxh_reg_write(server->engine, gdb_regs[reg_idx], &val);
                            send_packet(s, "OK");
                        } else {
                            send_packet(s, "E01");
                        }
                    } else {
                        send_packet(s, "E01");
                    }
                }
                else if (pkt[0] == 'D') {
                    server->running = false;
                    send_packet(s, "OK");
                    break;
                }
                else {
                    send_packet(s, "");
                }

                i = (int)(hash - recv_buf) + 2;
            }
        }
    }

    closesocket(s);
    server->client_sock = INVALID_SOCKET;
}

inline cpueaxh_err start_gdb_server(cpueaxh_engine* engine, uint16_t port, GdbServer** out_server) {
    if (!engine || port == 0 || !out_server) {
        return CPUEAXH_ERR_ARG;
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return CPUEAXH_ERR_NOMEM;
    }

    SOCKET lsock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (lsock == INVALID_SOCKET) {
        WSACleanup();
        return CPUEAXH_ERR_NOMEM;
    }

    sockaddr_in sin{};
    sin.sin_family = AF_INET;
    sin.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sin.sin_port = htons(port);

    int opt = 1;
    setsockopt(lsock, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));

    if (bind(lsock, (sockaddr*)&sin, sizeof(sin)) != 0 || listen(lsock, 1) != 0) {
        closesocket(lsock);
        WSACleanup();
        return CPUEAXH_ERR_MAP;
    }

    auto* server = new GdbServer();
    server->engine = engine;
    server->listen_sock = lsock;
    server->port = port;
    server->running = true;

    server->worker_thread = std::thread([server]() {
        sockaddr_in client_addr{};
        int addr_len = sizeof(client_addr);
        SOCKET csock = accept(server->listen_sock, (sockaddr*)&client_addr, &addr_len);
        if (csock != INVALID_SOCKET && server->running) {
            server->client_sock = csock;
            handle_gdb_client(server);
        }
    });

    *out_server = server;
    return CPUEAXH_ERR_OK;
}

inline void stop_gdb_server(GdbServer* server) {
    if (!server) return;
    server->running = false;

    if (server->client_sock != INVALID_SOCKET) {
        closesocket(server->client_sock);
    }
    if (server->listen_sock != INVALID_SOCKET) {
        closesocket(server->listen_sock);
    }

    if (server->worker_thread.joinable()) {
        server->worker_thread.join();
    }

    WSACleanup();
    delete server;
}

} // namespace cpueaxh_gdb

#endif // !CPUEAXH_PLATFORM_KERNEL
