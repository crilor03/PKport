// Helpers used by translated vertex programs. Results become visible with the same
// delays as on the console, because the original code depends on them.
#pragma once
#include "frontend.h"
#include "runtime.h"

#include <cstdio>
#include <emmintrin.h>

template <class... T> inline void vu_wait(u32& c, T... t) { ((c = t > c ? t : c), ...); }
inline float vu_bits(u32 u) { F32 f; f.u = u; return f.f; }
inline u8* vu_at(VuState& s, u32 a) { return s.mem + (a & s.mask) * 16; }
inline u32 vu_word(VuState& s, u32 a, u32 i) { u32 v; memcpy(&v, vu_at(s, a) + i * 4, 4); return v; }
inline void vu_set(VuState& s, u32 a, u32 i, u32 v) { v &= 0xffff; memcpy(vu_at(s, a) + i * 4, &v, 4); }
inline u32 vu_branch_reg(VuState& s, u32 r) { return r && r == s.vi_old_reg ? s.vi_old : s.vi[r]; }
inline void vu_q(VuState& s, u32 c) { if (s.q_at && c >= s.q_at) { s.q = s.next_q; s.q_at = 0; } }
inline void vu_p(VuState& s, u32 c) { if (s.p_at && c >= s.p_at) { s.p = s.next_p; s.p_at = 0; } }

inline void vu_apply(VuState& s, const VuState::Flags& f) {
    if (f.sets_clip) s.clip = ((s.clip << 6) | f.clip) & 0xffffff;
    else { s.mac = f.mac; s.status = (s.status & 0xff0) | f.status | (f.status << 6); }
}
inline void vu_flags(VuState& s, u32 c) {
    while (s.pipe_head != s.pipe_tail && s.pipe[s.pipe_head & 7].at <= c) vu_apply(s, s.pipe[s.pipe_head++ & 7]);
}
inline void vu_push(VuState& s, u32 c, const VuState::Flags& f) {
    vu_flags(s, c);
    if (s.pipe_tail - s.pipe_head == 8) vu_apply(s, s.pipe[s.pipe_head++ & 7]);
    s.pipe[s.pipe_tail++ & 7] = f;
}
inline u32 vu_clip(const V128& v, float w) {
    w = std::fabs(vin(w));
    float x = vin(v.f[0]), y = vin(v.f[1]), z = vin(v.f[2]);
    return (x > w) | (x < -w) << 1 | (y > w) << 2 | (y < -w) << 3 | (z > w) << 4 | (z < -w) << 5;
}
inline void vu_push_clip(VuState& s, u32 c, u32 k) { vu_push(s, c, {c + 4, 0, 0, k, true}); }
inline void vu_push_mac(VuState& s, u32 c, const V128& v, u32 mask) {
    static const u8 reverse[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
    __m128i x = _mm_load_si128((const __m128i*)&v), e = _mm_and_si128(x, _mm_set1_epi32(0x7f800000));
    u32 zero = reverse[_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(e, _mm_setzero_si128())))] & mask;
    u32 sign = reverse[_mm_movemask_ps(_mm_castsi128_ps(x))] & mask, mac = zero | sign << 4;
    vu_push(s, c, {c + 4, mac, (mac & 15 ? 1u : 0u) | (mac & 0xf0 ? 2u : 0u), 0, false});
}
inline void vu_begin(VuState& s) { memset(s.ready, 0, sizeof s.ready); s.vi_old_reg = 0; }
inline void vu_end(VuState& s, u32) { vu_q(s, ~0u); vu_p(s, ~0u); vu_flags(s, ~0u); }
[[noreturn]] inline void vu_stuck(VuState& s, u32 pc) {
    printf("\nvertex program stuck at %x; integers:", pc);
    for (u32 v : s.vi) printf(" %x", v);
    printf("  top %x itop %x\n", s.top, s.itop);
    rt_stop("vertex program never ends", pc, 0);
}
