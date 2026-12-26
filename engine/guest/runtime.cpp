// Development runtime for translated code: memory, dispatch and boot tracing.
// It reports the first unimplemented service instead of faking a result.
#include "runtime.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#include <xmmintrin.h>

alignas(64) u8 g_ram[RAM_SIZE];
static u8 g_spr[16384];
alignas(16) static V128 g_vu0mem[256];

static const u32 kBudget = 1 << 16;
static u32 g_ring[16], g_ring_pos;
static u64 g_calls, g_polls;
static int g_seconds = 10;
static u32 g_poll_pc, g_poll_ra, g_timer0[4];
static u32 g_status = 0x10000;
static std::map<u32, u64> g_io_reads, g_io_writes, g_sys;
static std::chrono::steady_clock::time_point g_start;

void rt_stop(const char* why, u32 a, u32 b) {
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_start).count();
    printf("\nSTOP: %s (0x%x, 0x%x) after %.1f ms\n", why, a, b, ms);
    printf("indirect dispatches: %llu  loop polls: %llu\n", (unsigned long long)g_calls, (unsigned long long)g_polls);
    printf("last indirect targets:");
    for (u32 i = 0; i < 16; i++) printf(" %x", g_ring[(g_ring_pos + i) & 15]);
    printf("\nthread %u, vertical blanks %llu", kernel_current_thread(), (unsigned long long)kernel_vblanks());
    printf("\nsyscalls:");
    for (auto& [n, k] : g_sys) printf(" %d x%llu", (s32)n, (unsigned long long)k);
    printf("\ndevice reads:");
    for (auto& [n, k] : g_io_reads) printf(" %x x%llu", n, (unsigned long long)k);
    printf("\ndevice writes:");
    for (auto& [n, k] : g_io_writes) printf(" %x x%llu", n, (unsigned long long)k);
    printf("\n");
    sound_report();
    fflush(stdout);
    _Exit(3);
}

u8* rt_slow_ptr(u32 a, u32 size) {
    if ((a >> 28) == 7) { u32 o = a & 0x3fff; return o + size <= sizeof g_spr ? g_spr + o : nullptr; }
    // 0x2/0x3 are uncached views of RAM; 0x8/0xA are the kernel-segment views.
    u32 p = (a >> 29) == 1 ? a & 0x0fffffff : a & 0x1fffffff;
    return p <= RAM_SIZE - size ? g_ram + p : nullptr;
}
u64 rt_io_read(u32 a, u32) {
    if (a < 0x10000000 || a >= 0x20000000) rt_stop("read outside mapped memory", a, 0);
    g_io_reads[a]++;
    if (a >= 0x10000000 && a < 0x10000040) return g_timer0[(a >> 4) & 3];
    return 0;
}
void rt_io_write(u32 a, u64 v, u32) {
    if (a < 0x10000000 || a >= 0x20000000) rt_stop("write outside mapped memory", a, (u32)v);
    g_io_writes[a]++;
    // Interrupt flags in the timer mode are cleared by writing one, so they never stay set here.
    if (a >= 0x10000000 && a < 0x10000040) g_timer0[(a >> 4) & 3] = (u32)v & 0xf3ffu;
}

void rt_dispatch(Ctx& c, u32 t) {
    g_calls++;
    g_ring[g_ring_pos++ & 15] = t;
    const DispatchEntry* e = g_dispatch + g_dispatch_count;
    const DispatchEntry* p = std::lower_bound(g_dispatch, e, t, [](const DispatchEntry& x, u32 v) { return x.addr < v; });
    if (p == e || p->addr != t) rt_stop("call to an address with no translated code", t, c.r[31].uw[0]);
    p->fn(c, t);
}
void rt_tail(Ctx& c, u32 t) { rt_dispatch(c, t); }
void rt_break(Ctx& c, u32 pc) { rt_stop("BREAK instruction", pc, c.r[31].uw[0]); }
void rt_unhandled(Ctx&, u32 pc, u32 w) { rt_stop("untranslated instruction", pc, w); }
void rt_poll(Ctx& c, u32 pc) {
    c.budget = kBudget;
    g_polls++;
    kernel_poll();
    g_poll_pc = pc; g_poll_ra = c.r[31].uw[0];
}

void rt_check_time() {
    if (std::chrono::steady_clock::now() - g_start > std::chrono::seconds(g_seconds))
        rt_stop("time limit reached; last loop seen", g_poll_pc, g_poll_ra);
}
u32 rt_timer0_period() { return (g_timer0[1] & 0x180) == 0x180 ? g_timer0[2] : 0; }

u32 rt_mfc0(Ctx&, int r) {
    if (r == 12) return g_status;
    if (r == 9) return (u32)((std::chrono::steady_clock::now() - g_start).count() * 294912 / 1000000);
    return 0;
}
void rt_mtc0(Ctx&, int r, u32 v) { if (r == 12) g_status = v; }
void rt_int_enable(Ctx&, bool on) { g_status = on ? g_status | 0x10000 : g_status & ~0x10000u; }
bool rt_cpcond0(Ctx&) { return true; }
u32 rt_cfc2(Ctx& c, int r) { F32 q{c.vq}; return r < 16 ? c.vi[r] : r == 22 ? q.u : 0; }
void rt_ctc2(Ctx& c, int r, u32 v) { if (r > 0 && r < 16) c.vi[r] = v & 0xffff; if (r == 22) { F32 q; q.u = v; c.vq = q.f; } }
void rt_vcallms(Ctx& c, u32 a) { rt_stop("VU0 microprogram not reimplemented yet", a, c.r[31].uw[0]); }
V128 rt_vu0_load(u32 q) { return g_vu0mem[q & 255]; }
void rt_vu0_store(u32 q, const V128& v, int dest) {
    for (int i = 0; i < 4; i++) if (dest & (8 >> i)) g_vu0mem[q & 255].u[i] = v.u[i];
}

void rt_count_syscall(s32 n) { g_sys[(u32)n]++; }

std::string rt_guest_string(u32 a, size_t limit) {
    std::string s;
    for (char ch; s.size() < limit && (ch = rd<char>(a++));) s += ch;
    return s;
}

bool rt_load_game(const char* executable, int seconds) {
    FILE* f = fopen(executable, "rb");
    if (!f) { puts("cannot open game executable"); return false; }
    fseek(f, g_image_offset, SEEK_SET);
    size_t got = fread(g_ram + g_image_base, 1, g_image_size, f);
    fclose(f);
    if (got != g_image_size) { puts("game executable is truncated"); return false; }
    _mm_setcsr(_mm_getcsr() | 0x8040 | 0x6000); // flush denormals, round toward zero
    g_seconds = seconds;
    g_start = std::chrono::steady_clock::now();
    return true;
}
