#pragma once

#include "def.h"

// Precomputed 256-entry parity flag table.
// Bit 2 of RFLAGS (0x04) is set if the low byte has an even number of set bits.
alignas(64) static const uint8_t s_parity_flag[256] = {
    4, 0, 0, 4, 0, 4, 4, 0, 0, 4, 4, 0, 4, 0, 0, 4,
    0, 4, 4, 0, 4, 0, 0, 4, 4, 0, 0, 4, 0, 4, 4, 0,
    0, 4, 4, 0, 4, 0, 0, 4, 4, 0, 0, 4, 0, 4, 4, 0,
    4, 0, 0, 4, 0, 4, 4, 0, 0, 4, 4, 0, 4, 0, 0, 4,
    0, 4, 4, 0, 4, 0, 0, 4, 4, 0, 0, 4, 0, 4, 4, 0,
    4, 0, 0, 4, 0, 4, 4, 0, 0, 4, 4, 0, 4, 0, 0, 4,
    4, 0, 0, 4, 0, 4, 4, 0, 0, 4, 4, 0, 4, 0, 0, 4,
    0, 4, 4, 0, 4, 0, 0, 4, 4, 0, 0, 4, 0, 4, 4, 0,
    0, 4, 4, 0, 4, 0, 0, 4, 4, 0, 0, 4, 0, 4, 4, 0,
    4, 0, 0, 4, 0, 4, 4, 0, 0, 4, 4, 0, 4, 0, 0, 4,
    4, 0, 0, 4, 0, 4, 4, 0, 0, 4, 4, 0, 4, 0, 0, 4,
    0, 4, 4, 0, 4, 0, 0, 4, 4, 0, 0, 4, 0, 4, 4, 0,
    4, 0, 0, 4, 0, 4, 4, 0, 0, 4, 4, 0, 4, 0, 0, 4,
    0, 4, 4, 0, 4, 0, 0, 4, 4, 0, 0, 4, 0, 4, 4, 0,
    0, 4, 4, 0, 4, 0, 0, 4, 4, 0, 0, 4, 0, 4, 4, 0,
    4, 0, 0, 4, 0, 4, 4, 0, 0, 4, 4, 0, 4, 0, 0, 4
};

#define FLAGS_ARITH_MASK (RFLAGS_CF | RFLAGS_PF | RFLAGS_AF | RFLAGS_ZF | RFLAGS_SF | RFLAGS_OF)
#define FLAGS_LOGIC_MASK (RFLAGS_CF | RFLAGS_PF | RFLAGS_ZF | RFLAGS_SF | RFLAGS_OF)
#define FLAGS_INCDEC_MASK (RFLAGS_PF | RFLAGS_AF | RFLAGS_ZF | RFLAGS_SF | RFLAGS_OF)

// Compute parity of the lowest byte: true if even number of set bits
inline bool calc_parity(uint8_t val) {
    return s_parity_flag[val] != 0;
}

inline void set_flag(CPU_CONTEXT* ctx, uint64_t flag, bool value) {
    if (cpu_has_exception(ctx)) {
        return;
    }

    if (value) {
        ctx->rflags |= flag;
    }
    else {
        ctx->rflags &= ~flag;
    }
}

inline void update_flags_add8(CPU_CONTEXT* ctx, uint8_t dst, uint8_t src, uint16_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint8_t res8 = (uint8_t)result;
    const uint64_t flags =
        ((result > 0xFF) ? RFLAGS_CF : 0) |
        ((((dst ^ res8) & (src ^ res8) & 0x80) != 0) ? RFLAGS_OF : 0) |
        ((res8 & 0x80) ? RFLAGS_SF : 0) |
        ((res8 == 0) ? RFLAGS_ZF : 0) |
        ((((dst ^ src ^ res8) & 0x10) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[res8];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_add16(CPU_CONTEXT* ctx, uint16_t dst, uint16_t src, uint32_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint16_t res16 = (uint16_t)result;
    const uint64_t flags =
        ((result > 0xFFFF) ? RFLAGS_CF : 0) |
        ((((dst ^ res16) & (src ^ res16) & 0x8000) != 0) ? RFLAGS_OF : 0) |
        ((res16 & 0x8000) ? RFLAGS_SF : 0) |
        ((res16 == 0) ? RFLAGS_ZF : 0) |
        ((((dst ^ src ^ res16) & 0x10) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)res16];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_add32(CPU_CONTEXT* ctx, uint32_t dst, uint32_t src, uint64_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint32_t res32 = (uint32_t)result;
    const uint64_t flags =
        ((result > 0xFFFFFFFFULL) ? RFLAGS_CF : 0) |
        ((((dst ^ res32) & (src ^ res32) & 0x80000000U) != 0) ? RFLAGS_OF : 0) |
        ((res32 & 0x80000000U) ? RFLAGS_SF : 0) |
        ((res32 == 0) ? RFLAGS_ZF : 0) |
        ((((dst ^ src ^ res32) & 0x10) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)res32];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_add64(CPU_CONTEXT* ctx, uint64_t dst, uint64_t src, uint64_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((result < dst) ? RFLAGS_CF : 0) |
        ((((dst ^ result) & (src ^ result) & 0x8000000000000000ULL) != 0) ? RFLAGS_OF : 0) |
        ((result & 0x8000000000000000ULL) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        ((((dst ^ src ^ result) & 0x10) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_sub8(CPU_CONTEXT* ctx, uint8_t dst, uint8_t src, uint16_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint8_t res8 = (uint8_t)result;
    const uint64_t flags =
        ((dst < src) ? RFLAGS_CF : 0) |
        ((((dst ^ src) & (dst ^ res8) & 0x80) != 0) ? RFLAGS_OF : 0) |
        ((res8 & 0x80) ? RFLAGS_SF : 0) |
        ((res8 == 0) ? RFLAGS_ZF : 0) |
        ((((dst ^ src ^ res8) & 0x10) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[res8];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_sub16(CPU_CONTEXT* ctx, uint16_t dst, uint16_t src, uint32_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint16_t res16 = (uint16_t)result;
    const uint64_t flags =
        ((dst < src) ? RFLAGS_CF : 0) |
        ((((dst ^ src) & (dst ^ res16) & 0x8000) != 0) ? RFLAGS_OF : 0) |
        ((res16 & 0x8000) ? RFLAGS_SF : 0) |
        ((res16 == 0) ? RFLAGS_ZF : 0) |
        ((((dst ^ src ^ res16) & 0x10) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)res16];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_sub32(CPU_CONTEXT* ctx, uint32_t dst, uint32_t src, uint64_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint32_t res32 = (uint32_t)result;
    const uint64_t flags =
        ((dst < src) ? RFLAGS_CF : 0) |
        ((((dst ^ src) & (dst ^ res32) & 0x80000000U) != 0) ? RFLAGS_OF : 0) |
        ((res32 & 0x80000000U) ? RFLAGS_SF : 0) |
        ((res32 == 0) ? RFLAGS_ZF : 0) |
        ((((dst ^ src ^ res32) & 0x10) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)res32];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_sub64(CPU_CONTEXT* ctx, uint64_t dst, uint64_t src, uint64_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((dst < src) ? RFLAGS_CF : 0) |
        ((((dst ^ src) & (dst ^ result) & 0x8000000000000000ULL) != 0) ? RFLAGS_OF : 0) |
        ((result & 0x8000000000000000ULL) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        ((((dst ^ src ^ result) & 0x10) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_adc8(CPU_CONTEXT* ctx, uint8_t dst, uint8_t src, uint8_t carry_in, uint16_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint8_t res8 = (uint8_t)result;
    const uint64_t flags =
        ((result > 0xFF) ? RFLAGS_CF : 0) |
        ((((dst ^ res8) & (src ^ res8) & 0x80) != 0) ? RFLAGS_OF : 0) |
        ((res8 & 0x80) ? RFLAGS_SF : 0) |
        ((res8 == 0) ? RFLAGS_ZF : 0) |
        (((((dst & 0x0F) + (src & 0x0F) + carry_in) & 0x10) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[res8];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_adc16(CPU_CONTEXT* ctx, uint16_t dst, uint16_t src, uint8_t carry_in, uint32_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint16_t res16 = (uint16_t)result;
    const uint64_t flags =
        ((result > 0xFFFF) ? RFLAGS_CF : 0) |
        ((((dst ^ res16) & (src ^ res16) & 0x8000) != 0) ? RFLAGS_OF : 0) |
        ((res16 & 0x8000) ? RFLAGS_SF : 0) |
        ((res16 == 0) ? RFLAGS_ZF : 0) |
        (((((dst & 0x0F) + (src & 0x0F) + carry_in) & 0x10) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)res16];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_adc32(CPU_CONTEXT* ctx, uint32_t dst, uint32_t src, uint8_t carry_in, uint64_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint32_t res32 = (uint32_t)result;
    const uint64_t flags =
        ((result > 0xFFFFFFFFULL) ? RFLAGS_CF : 0) |
        ((((dst ^ res32) & (src ^ res32) & 0x80000000U) != 0) ? RFLAGS_OF : 0) |
        ((res32 & 0x80000000U) ? RFLAGS_SF : 0) |
        ((res32 == 0) ? RFLAGS_ZF : 0) |
        (((((dst & 0x0F) + (src & 0x0F) + carry_in) & 0x10) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)res32];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_adc64(CPU_CONTEXT* ctx, uint64_t dst, uint64_t src, uint8_t carry_in, uint64_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((result < dst || (carry_in && result == dst)) ? RFLAGS_CF : 0) |
        ((((dst ^ result) & (src ^ result) & 0x8000000000000000ULL) != 0) ? RFLAGS_OF : 0) |
        ((result & 0x8000000000000000ULL) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        (((((dst & 0x0FULL) + (src & 0x0FULL) + carry_in) & 0x10ULL) != 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_sbb8(CPU_CONTEXT* ctx, uint8_t dst, uint8_t src, uint8_t borrow_in, uint16_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint8_t res8 = (uint8_t)result;
    const uint64_t flags =
        ((dst < src || (borrow_in && dst == src)) ? RFLAGS_CF : 0) |
        ((((dst ^ src) & (dst ^ res8) & 0x80) != 0) ? RFLAGS_OF : 0) |
        ((res8 & 0x80) ? RFLAGS_SF : 0) |
        ((res8 == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0F) < ((src & 0x0F) + borrow_in)) ? RFLAGS_AF : 0) |
        s_parity_flag[res8];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_sbb16(CPU_CONTEXT* ctx, uint16_t dst, uint16_t src, uint8_t borrow_in, uint32_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint16_t res16 = (uint16_t)result;
    const uint64_t flags =
        ((dst < src || (borrow_in && dst == src)) ? RFLAGS_CF : 0) |
        ((((dst ^ src) & (dst ^ res16) & 0x8000) != 0) ? RFLAGS_OF : 0) |
        ((res16 & 0x8000) ? RFLAGS_SF : 0) |
        ((res16 == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0F) < ((src & 0x0F) + borrow_in)) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)res16];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_sbb32(CPU_CONTEXT* ctx, uint32_t dst, uint32_t src, uint8_t borrow_in, uint64_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint32_t res32 = (uint32_t)result;
    const uint64_t flags =
        ((dst < src || (borrow_in && dst == src)) ? RFLAGS_CF : 0) |
        ((((dst ^ src) & (dst ^ res32) & 0x80000000U) != 0) ? RFLAGS_OF : 0) |
        ((res32 & 0x80000000U) ? RFLAGS_SF : 0) |
        ((res32 == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0F) < ((src & 0x0F) + borrow_in)) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)res32];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_sbb64(CPU_CONTEXT* ctx, uint64_t dst, uint64_t src, uint8_t borrow_in, uint64_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((dst < src || (borrow_in && dst == src)) ? RFLAGS_CF : 0) |
        ((((dst ^ src) & (dst ^ result) & 0x8000000000000000ULL) != 0) ? RFLAGS_OF : 0) |
        ((result & 0x8000000000000000ULL) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0FULL) < ((src & 0x0FULL) + borrow_in)) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_ARITH_MASK) | flags;
}

inline void update_flags_test8(CPU_CONTEXT* ctx, uint8_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((result & 0x80) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        s_parity_flag[result];
    ctx->rflags = (ctx->rflags & ~FLAGS_LOGIC_MASK) | flags;
}

inline void update_flags_test16(CPU_CONTEXT* ctx, uint16_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((result & 0x8000) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_LOGIC_MASK) | flags;
}

inline void update_flags_test32(CPU_CONTEXT* ctx, uint32_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((result & 0x80000000U) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_LOGIC_MASK) | flags;
}

inline void update_flags_test64(CPU_CONTEXT* ctx, uint64_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((result & 0x8000000000000000ULL) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_LOGIC_MASK) | flags;
}

inline void update_flags_and8(CPU_CONTEXT* ctx, uint8_t result) {
    update_flags_test8(ctx, result);
}

inline void update_flags_and16(CPU_CONTEXT* ctx, uint16_t result) {
    update_flags_test16(ctx, result);
}

inline void update_flags_and32(CPU_CONTEXT* ctx, uint32_t result) {
    update_flags_test32(ctx, result);
}

inline void update_flags_and64(CPU_CONTEXT* ctx, uint64_t result) {
    update_flags_test64(ctx, result);
}

inline void update_flags_or8(CPU_CONTEXT* ctx, uint8_t result) {
    update_flags_test8(ctx, result);
}

inline void update_flags_or16(CPU_CONTEXT* ctx, uint16_t result) {
    update_flags_test16(ctx, result);
}

inline void update_flags_or32(CPU_CONTEXT* ctx, uint32_t result) {
    update_flags_test32(ctx, result);
}

inline void update_flags_or64(CPU_CONTEXT* ctx, uint64_t result) {
    update_flags_test64(ctx, result);
}

inline void update_flags_xor8(CPU_CONTEXT* ctx, uint8_t result) {
    update_flags_test8(ctx, result);
}

inline void update_flags_xor16(CPU_CONTEXT* ctx, uint16_t result) {
    update_flags_test16(ctx, result);
}

inline void update_flags_xor32(CPU_CONTEXT* ctx, uint32_t result) {
    update_flags_test32(ctx, result);
}

inline void update_flags_xor64(CPU_CONTEXT* ctx, uint64_t result) {
    update_flags_test64(ctx, result);
}

inline void update_flags_inc8(CPU_CONTEXT* ctx, uint8_t dst, uint8_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((dst == 0x7F) ? RFLAGS_OF : 0) |
        ((result & 0x80) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0F) == 0x0F) ? RFLAGS_AF : 0) |
        s_parity_flag[result];
    ctx->rflags = (ctx->rflags & ~FLAGS_INCDEC_MASK) | flags;
}

inline void update_flags_inc16(CPU_CONTEXT* ctx, uint16_t dst, uint16_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((dst == 0x7FFF) ? RFLAGS_OF : 0) |
        ((result & 0x8000) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0F) == 0x0F) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_INCDEC_MASK) | flags;
}

inline void update_flags_inc32(CPU_CONTEXT* ctx, uint32_t dst, uint32_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((dst == 0x7FFFFFFFU) ? RFLAGS_OF : 0) |
        ((result & 0x80000000U) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0F) == 0x0F) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_INCDEC_MASK) | flags;
}

inline void update_flags_inc64(CPU_CONTEXT* ctx, uint64_t dst, uint64_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((dst == 0x7FFFFFFFFFFFFFFFULL) ? RFLAGS_OF : 0) |
        ((result & 0x8000000000000000ULL) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0F) == 0x0F) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_INCDEC_MASK) | flags;
}

inline void update_flags_dec8(CPU_CONTEXT* ctx, uint8_t dst, uint8_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((dst == 0x80) ? RFLAGS_OF : 0) |
        ((result & 0x80) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0F) == 0) ? RFLAGS_AF : 0) |
        s_parity_flag[result];
    ctx->rflags = (ctx->rflags & ~FLAGS_INCDEC_MASK) | flags;
}

inline void update_flags_dec16(CPU_CONTEXT* ctx, uint16_t dst, uint16_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((dst == 0x8000) ? RFLAGS_OF : 0) |
        ((result & 0x8000) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0F) == 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_INCDEC_MASK) | flags;
}

inline void update_flags_dec32(CPU_CONTEXT* ctx, uint32_t dst, uint32_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((dst == 0x80000000U) ? RFLAGS_OF : 0) |
        ((result & 0x80000000U) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0F) == 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_INCDEC_MASK) | flags;
}

inline void update_flags_dec64(CPU_CONTEXT* ctx, uint64_t dst, uint64_t result) {
    if (cpu_has_exception(ctx)) return;
    const uint64_t flags =
        ((dst == 0x8000000000000000ULL) ? RFLAGS_OF : 0) |
        ((result & 0x8000000000000000ULL) ? RFLAGS_SF : 0) |
        ((result == 0) ? RFLAGS_ZF : 0) |
        (((dst & 0x0F) == 0) ? RFLAGS_AF : 0) |
        s_parity_flag[(uint8_t)result];
    ctx->rflags = (ctx->rflags & ~FLAGS_INCDEC_MASK) | flags;
}
