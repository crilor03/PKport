// Register context, memory view and arithmetic helpers used by translated code.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

using u8 = uint8_t;   using s8 = int8_t;
using u16 = uint16_t; using s16 = int16_t;
using u32 = uint32_t; using s32 = int32_t;
using u64 = uint64_t; using s64 = int64_t;

union alignas(16) R128 {
    u64 ud[2]; s64 sd[2]; u32 uw[4]; s32 sw[4]; u16 uh[8]; s16 sh[8]; u8 ub[16]; s8 sb[16];
};
union alignas(16) V128 { float f[4]; u32 u[4]; };
union F32 { float f; u32 u; };

struct Ctx {
    R128 r[32];
    u64 hi[2], lo[2];
    F32 f[32];
    V128 vf[32];
    V128 vacc;
    u32 vi[16];
    float acc, vq;
    u32 sa, pc;
    s32 budget;
    bool fcc;
};

using GuestFn = void (*)(Ctx&, u32);
struct DispatchEntry { u32 addr; GuestFn fn; };
extern const DispatchEntry g_dispatch[];
extern const u32 g_dispatch_count;
extern const u32 g_entry, g_image_base, g_image_offset, g_image_size, g_image_end, g_text_lo, g_text_hi;

// The original data layout is preserved so that game structures keep their
// addresses. RetroAchievements will read the same view later.
constexpr u32 RAM_SIZE = 32u << 20;
extern u8 g_ram[RAM_SIZE];

u8* rt_slow_ptr(u32 a, u32 size);             // mirrors and scratchpad, null for device registers
u64 rt_io_read(u32 a, u32 size);
void rt_io_write(u32 a, u64 v, u32 size);
void rt_dispatch(Ctx& c, u32 target);
void rt_tail(Ctx& c, u32 target);
void rt_syscall(Ctx& c);
void rt_break(Ctx& c, u32 pc);
void rt_unhandled(Ctx& c, u32 pc, u32 word);
void rt_poll(Ctx& c, u32 pc);
u32 rt_mfc0(Ctx& c, int reg);
void rt_mtc0(Ctx& c, int reg, u32 v);
void rt_int_enable(Ctx& c, bool on);
bool rt_cpcond0(Ctx& c);
u32 rt_cfc2(Ctx& c, int reg);
void rt_ctc2(Ctx& c, int reg, u32 v);
void rt_vcallms(Ctx& c, u32 addr);
V128 rt_vu0_load(u32 qw);
void rt_vu0_store(u32 qw, const V128& v, int dest);

#define POLL(c, target) do { if (--(c).budget < 0) rt_poll((c), (target)); } while (0)

template <class T> inline T rd(u32 a) {
    T v;
    if (a <= RAM_SIZE - sizeof(T)) [[likely]] { memcpy(&v, g_ram + a, sizeof(T)); return v; }
    if (u8* p = rt_slow_ptr(a, sizeof(T))) { memcpy(&v, p, sizeof(T)); return v; }
    u64 x[2] = {rt_io_read(a, sizeof(T)), 0};
    memcpy(&v, x, sizeof(T));
    return v;
}
template <class T> inline void wr(u32 a, const T& v) {
    if (a <= RAM_SIZE - sizeof(T)) [[likely]] { memcpy(g_ram + a, &v, sizeof(T)); return; }
    if (u8* p = rt_slow_ptr(a, sizeof(T))) { memcpy(p, &v, sizeof(T)); return; }
    u64 x[2] = {0, 0};
    memcpy(x, &v, sizeof(T));
    rt_io_write(a, x[0], sizeof(T));
}

// --- floating point: the console has no infinities, NaNs or denormals --------
inline float ffix(float x) {
    F32 v{x};
    if ((v.u & 0x7f800000u) == 0x7f800000u) v.u = (v.u & 0x80000000u) | 0x7f7fffffu;
    return v.f;
}
inline float fin(float x) { return ffix(x); }
inline float vfix(float x) { return ffix(x); }
inline float vin(float x) { return ffix(x); }
inline float fdiv(float a, float b) {
    F32 x{a}, y{b};
    if ((y.u & 0x7f800000u) == 0) { F32 r; r.u = ((x.u ^ y.u) & 0x80000000u) | 0x7f7fffffu; return r.f; }
    return ffix(a / b);
}
inline float fsqrt(float a) { return std::sqrt(std::fabs(a)); }
inline float fmax_(float a, float b) { return a > b ? a : b; }
inline float fmin_(float a, float b) { return a < b ? a : b; }
inline u32 cvtw(float a) {
    if (a >= 2147483648.0f) return 0x7fffffffu;
    if (a <= -2147483648.0f) return 0x80000000u;
    return (u32)(s32)a;
}

// --- multiply / divide -------------------------------------------------------
inline void set_hilo(Ctx& c, int k, int rd_, u64 v) {
    c.lo[k] = (u64)(s64)(s32)v;
    c.hi[k] = (u64)(s64)(s32)(v >> 32);
    if (rd_) c.r[rd_].ud[0] = c.lo[k];
}
inline void mul_mult(Ctx& c, int d, s32 a, s32 b) { set_hilo(c, 0, d, (u64)((s64)a * b)); }
inline void mul_multu(Ctx& c, int d, u32 a, u32 b) { set_hilo(c, 0, d, (u64)a * b); }
inline void mul_mult1(Ctx& c, int d, s32 a, s32 b) { set_hilo(c, 1, d, (u64)((s64)a * b)); }
inline void mul_madd(Ctx& c, int d, s32 a, s32 b) {
    set_hilo(c, 0, d, ((c.hi[0] << 32) | (u32)c.lo[0]) + (u64)((s64)a * b));
}
inline void div_s(Ctx& c, int k, u32 a, u32 b) {
    s32 x = (s32)a, y = (s32)b;
    if (y == 0) { c.lo[k] = x < 0 ? 1 : ~0ull; c.hi[k] = (u64)(s64)x; }
    else if (a == 0x80000000u && y == -1) { c.lo[k] = (u64)(s64)x; c.hi[k] = 0; }
    else { c.lo[k] = (u64)(s64)(x / y); c.hi[k] = (u64)(s64)(x % y); }
}
inline void div_u(Ctx& c, int k, u32 a, u32 b) {
    if (b == 0) { c.lo[k] = ~0ull; c.hi[k] = (u64)(s64)(s32)a; }
    else { c.lo[k] = (u64)(s64)(s32)(a / b); c.hi[k] = (u64)(s64)(s32)(a % b); }
}

// --- unaligned access (little endian) ----------------------------------------
inline void lwl(Ctx& c, int t, u32 a) {
    u32 m = rd<u32>(a & ~3u), s = (3 - (a & 3)) * 8;
    if (t) c.r[t].sd[0] = (s32)((m << s) | (c.r[t].uw[0] & (u32)((1ull << s) - 1)));
}
inline void lwr(Ctx& c, int t, u32 a) {
    u32 m = rd<u32>(a & ~3u), s = (a & 3) * 8;
    if (!t) return;
    if (s == 0) c.r[t].sd[0] = (s32)m;
    else c.r[t].uw[0] = (c.r[t].uw[0] & (0xffffffffu << (32 - s))) | (m >> s);
}
inline void swl(Ctx& c, int t, u32 a) {
    u32 m = rd<u32>(a & ~3u), s = (3 - (a & 3)) * 8;
    wr<u32>(a & ~3u, (c.r[t].uw[0] >> s) | (m & ~(0xffffffffu >> s)));
}
inline void swr(Ctx& c, int t, u32 a) {
    u32 m = rd<u32>(a & ~3u), s = (a & 3) * 8;
    wr<u32>(a & ~3u, (c.r[t].uw[0] << s) | (m & (u32)((1ull << s) - 1)));
}
inline void ldl(Ctx& c, int t, u32 a) {
    u64 m = rd<u64>(a & ~7u); u32 s = (7 - (a & 7)) * 8;
    if (t) c.r[t].ud[0] = (m << s) | (c.r[t].ud[0] & (s ? (1ull << s) - 1 : 0));
}
inline void ldr(Ctx& c, int t, u32 a) {
    u64 m = rd<u64>(a & ~7u); u32 s = (a & 7) * 8;
    if (t) c.r[t].ud[0] = s ? (c.r[t].ud[0] & (~0ull << (64 - s))) | (m >> s) : m;
}
inline void sdl(Ctx& c, int t, u32 a) {
    u64 m = rd<u64>(a & ~7u); u32 s = (7 - (a & 7)) * 8;
    wr<u64>(a & ~7u, (c.r[t].ud[0] >> s) | (m & ~(~0ull >> s)));
}
inline void sdr(Ctx& c, int t, u32 a) {
    u64 m = rd<u64>(a & ~7u); u32 s = (a & 7) * 8;
    wr<u64>(a & ~7u, (c.r[t].ud[0] << s) | (m & (s ? (1ull << s) - 1 : 0)));
}

// --- 128-bit integer operations ----------------------------------------------
#define LANES(name, n, expr) \
    inline R128 name(const R128& a, const R128& b) { R128 o; for (int i = 0; i < n; i++) expr; return o; }
LANES(paddw, 4, o.uw[i] = a.uw[i] + b.uw[i])
LANES(psubw, 4, o.uw[i] = a.uw[i] - b.uw[i])
LANES(paddh, 8, o.uh[i] = (u16)(a.uh[i] + b.uh[i]))
LANES(psubh, 8, o.uh[i] = (u16)(a.uh[i] - b.uh[i]))
LANES(paddb, 16, o.ub[i] = (u8)(a.ub[i] + b.ub[i]))
LANES(psubb, 16, o.ub[i] = (u8)(a.ub[i] - b.ub[i]))
LANES(pcgth, 8, o.uh[i] = a.sh[i] > b.sh[i] ? 0xffff : 0)
LANES(pmaxh, 8, o.sh[i] = a.sh[i] > b.sh[i] ? a.sh[i] : b.sh[i])
LANES(pminh, 8, o.sh[i] = a.sh[i] < b.sh[i] ? a.sh[i] : b.sh[i])
LANES(paddub, 16, o.ub[i] = (u8)(a.ub[i] + b.ub[i] > 255 ? 255 : a.ub[i] + b.ub[i]))
LANES(pand, 2, o.ud[i] = a.ud[i] & b.ud[i])
LANES(por, 2, o.ud[i] = a.ud[i] | b.ud[i])
LANES(pxor, 2, o.ud[i] = a.ud[i] ^ b.ud[i])
LANES(pnor, 2, o.ud[i] = ~(a.ud[i] | b.ud[i]))
LANES(pextlw, 2, (o.uw[i * 2] = b.uw[i], o.uw[i * 2 + 1] = a.uw[i]))
LANES(pextuw, 2, (o.uw[i * 2] = b.uw[i + 2], o.uw[i * 2 + 1] = a.uw[i + 2]))
LANES(pextlh, 4, (o.uh[i * 2] = b.uh[i], o.uh[i * 2 + 1] = a.uh[i]))
LANES(pextuh, 4, (o.uh[i * 2] = b.uh[i + 4], o.uh[i * 2 + 1] = a.uh[i + 4]))
LANES(pextlb, 8, (o.ub[i * 2] = b.ub[i], o.ub[i * 2 + 1] = a.ub[i]))
LANES(pextub, 8, (o.ub[i * 2] = b.ub[i + 8], o.ub[i * 2 + 1] = a.ub[i + 8]))
LANES(ppacb, 8, (o.ub[i] = b.ub[i * 2], o.ub[i + 8] = a.ub[i * 2]))
#undef LANES
inline R128 pcpyld(const R128& a, const R128& b) { R128 o; o.ud[0] = b.ud[0]; o.ud[1] = a.ud[0]; return o; }
inline R128 pcpyud(const R128& a, const R128& b) { R128 o; o.ud[0] = a.ud[1]; o.ud[1] = b.ud[1]; return o; }
inline R128 pcpyh(const R128& b) { R128 o; for (int i = 0; i < 8; i++) o.uh[i] = b.uh[i & 4]; return o; }
inline R128 psllh(const R128& b, int s) { R128 o; for (int i = 0; i < 8; i++) o.uh[i] = (u16)(b.uh[i] << s); return o; }
inline R128 psrlh(const R128& b, int s) { R128 o; for (int i = 0; i < 8; i++) o.uh[i] = (u16)(b.uh[i] >> s); return o; }
inline R128 psrah(const R128& b, int s) { R128 o; for (int i = 0; i < 8; i++) o.sh[i] = (s16)(b.sh[i] >> s); return o; }
inline R128 qfsrv(const R128& a, const R128& b, u32 sa) {
    u8 t[32]; memcpy(t, &b, 16); memcpy(t + 16, &a, 16);
    R128 o; memcpy(&o, t + (sa & 15), 16); return o;
}
