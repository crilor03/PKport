// Checks the arithmetic helpers against documented R5900 behaviour.
#include "guest.h"

#include <cstdio>

u8 g_ram[RAM_SIZE];
u8* rt_slow_ptr(u32, u32) { return nullptr; }
u64 rt_io_read(u32, u32) { return 0; }
void rt_io_write(u32, u64, u32) {}

static int g_fail, g_run;
static void eq(const char* what, u64 got, u64 want) {
    g_run++;
    if (got != want) { g_fail++; printf("FAIL %s: got %llx want %llx\n", what, (unsigned long long)got, (unsigned long long)want); }
}

int main() {
    static Ctx c{};
    for (int i = 0; i < 32; i++) g_ram[0x100 + i] = (u8)(0x10 + i);

    for (u32 o = 0; o < 4; o++) {               // unaligned word load, every alignment
        u32 want; memcpy(&want, g_ram + 0x100 + o, 4);
        c.r[2].ud[0] = 0; lwl(c, 2, 0x103 + o); lwr(c, 2, 0x100 + o);
        eq("lwl/lwr", c.r[2].uw[0], want);
        c.r[3].uw[0] = 0xa1b2c3d4; swl(c, 3, 0x203 + o); swr(c, 3, 0x200 + o);
        eq("swl/swr", rd<u32>(0x200 + o), 0xa1b2c3d4);
    }
    for (u32 o = 0; o < 8; o++) {
        u64 want; memcpy(&want, g_ram + 0x100 + o, 8);
        c.r[2].ud[0] = ~0ull; ldl(c, 2, 0x107 + o); ldr(c, 2, 0x100 + o);
        eq("ldl/ldr", c.r[2].ud[0], want);
        c.r[3].ud[0] = 0x1122334455667788; sdl(c, 3, 0x307 + o); sdr(c, 3, 0x300 + o);
        eq("sdl/sdr", rd<u64>(0x300 + o), 0x1122334455667788);
    }
    div_s(c, 0, (u32)-7, 2); eq("div quotient", c.lo[0], (u64)-3); eq("div remainder", c.hi[0], (u64)-1);
    div_s(c, 0, 5, 0); eq("div by zero +", c.lo[0], ~0ull); eq("div by zero rem", c.hi[0], 5);
    div_s(c, 0, (u32)-5, 0); eq("div by zero -", c.lo[0], 1);
    div_s(c, 0, 0x80000000u, (u32)-1); eq("div overflow", c.lo[0], 0xffffffff80000000ull); eq("div overflow rem", c.hi[0], 0);
    mul_mult(c, 4, -3, 5); eq("mult rd", c.r[4].ud[0], (u64)-15); eq("mult hi", c.hi[0], ~0ull);
    mul_madd(c, 4, 10, 2); eq("madd", c.r[4].ud[0], 5);

    F32 f;
    f.f = fdiv(1.0f, 0.0f); eq("x/0 saturates", f.u, 0x7f7fffff);
    f.f = fdiv(-1.0f, 0.0f); eq("-x/0 saturates", f.u, 0xff7fffff);
    f.f = ffix(3e38f * 10.0f); eq("overflow saturates", f.u, 0x7f7fffff);
    eq("cvt.w truncates", cvtw(-1.9f), (u32)-1);
    eq("cvt.w saturates", cvtw(1e20f), 0x7fffffff);

    R128 a, b;
    for (int i = 0; i < 16; i++) { a.ub[i] = (u8)(0x20 + i); b.ub[i] = (u8)i; }
    R128 q = qfsrv(a, b, 5);
    eq("qfsrv low", q.ub[0], 5); eq("qfsrv high", q.ub[15], 0x24);
    R128 e = pextlb(a, b); eq("pextlb b", e.ub[0], 0); eq("pextlb a", e.ub[1], 0x20);
    R128 p = pcpyld(a, b); eq("pcpyld", p.ud[0], b.ud[0]); eq("pcpyld hi", p.ud[1], a.ud[0]);
    printf("%d checks, %d failures\n", g_run, g_fail);
    return g_fail != 0;
}
