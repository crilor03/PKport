// Drives the game's own translated pad and memory card libraries against the
// native services. Usage: service_test <game executable> <empty scratch folder>
#include "runtime.h"

#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <string>

static int g_run, g_fail;
static void eq(const char* what, s64 got, s64 want) {
    g_run++;
    if (got != want) { g_fail++; printf("FAIL %s: got %lld want %lld\n", what, (long long)got, (long long)want); }
}
static Ctx* C;
static u32 g_text = 0x1800000;
static u32 str(const char* s) {
    u32 a = g_text;
    do wr<u8>(g_text++, (u8)*s); while (*s++);
    g_text = (g_text + 15) & ~15u;
    return a;
}
static s32 call(u32 fn, std::initializer_list<u32> args) {
    int i = 4;
    for (u32 a : args) C->r[i++].sd[0] = (s32)a;
    C->r[29].sd[0] = 0x1f00000;
    rt_dispatch(*C, fn);
    return C->r[2].sw[0];
}
static s32 sync(u32 want_cmd) {                 // sceMcSync, blocking
    wr<u32>(0x1700000, 0); wr<s32>(0x1700004, 12345);
    eq("sceMcSync finished", call(0x118930, {0, 0x1700000, 0x1700004}), 1);
    eq("sceMcSync command", rd<u32>(0x1700000), want_cmd);
    return rd<s32>(0x1700004);
}
// For library calls the game never uses, which therefore have no translated code.
static s32 direct_seek(u32 fd, s32 offset, u32 whence) {
    const u32 m = 0x1700100;
    wr<u32>(m, fd); wr<s32>(m + 16, offset); wr<u32>(m + 20, whence);
    eq("seek is served", memcard_serve(4, m, m + 64, 4), 1);
    return rd<s32>(m + 64);
}
static s32 direct_pressure(u32 mask) {
    const u32 m = 0x1700200;
    wr<u32>(m, 10); wr<u32>(m + 4, 0); wr<u32>(m + 8, 0); wr<u32>(m + 12, mask);
    eq("button mode is served", pad_serve(m, m, 128), 1);
    return rd<s32>(m + 16);
}
static void frames(u64 n) { for (u64 t = kernel_vblanks() + n; kernel_vblanks() < t;) kernel_poll(); }

static PadState g_input;
static int g_small, g_large;

static void card() {
    const u32 buf = 0x1600000, back = 0x1640000, tab = 0x1680000;
    eq("sceMcInit", call(0x117f30, {}), 0);
    call(0x118a68, {0, 0, 0x1700010, 0x1700014, 0x1700018});
    eq("new card is announced once", sync(1), -1);
    eq("card type", rd<u32>(0x1700010), 2);
    eq("free space", rd<u32>(0x1700014), 8000);
    eq("formatted", rd<u32>(0x1700018), 1);
    call(0x118a68, {0, 0, 0x1700010, 0, 0}); eq("card unchanged", sync(1), 0);
    call(0x118a68, {1, 0, 0x1700010, 0, 0}); eq("second slot is empty", sync(1), -10);

    call(0x118290, {0, 0, str("/BASLUS-TEST/data"), 1}); eq("open missing file", sync(2), -4);
    call(0x1183c8, {0, 0, str("/BASLUS-TEST")}); eq("create folder", sync(11), 0);
    call(0x1183c8, {0, 0, str("/BASLUS-TEST")}); eq("create folder twice", sync(11), -4);
    call(0x118290, {0, 0, str("/BASLUS-TEST/data"), 0x202});
    s32 fd = sync(2);
    eq("create file", fd >= 0, 1);
    for (u32 i = 0; i < 5000; i++) wr<u8>(buf + i, (u8)(i * 7 + (i >> 8)));
    call(0x118740, {(u32)fd, buf + 3, 4097}); eq("unaligned write", sync(6), 4097); // split by the library
    call(0x118740, {(u32)fd, buf, 9}); eq("short write", sync(6), 9);
    call(0x118400, {(u32)fd}); eq("close", sync(3), 0);
    call(0x118400, {(u32)fd}); eq("close twice", sync(3), -5);

    call(0x118290, {0, 0, str("/BASLUS-TEST/data"), 1}); fd = sync(2);
    call(0x118620, {(u32)fd, back + 5, 5000}); eq("read to end of file", sync(5), 4106);
    int bad = 0;
    for (u32 i = 0; i < 4106; i++) bad += rd<u8>(back + 5 + i) != rd<u8>(i < 4097 ? buf + 3 + i : buf + i - 4097);
    eq("contents survive a round trip", bad, 0);
    eq("seek", direct_seek((u32)fd, 4097, 0), 4097);
    call(0x118620, {(u32)fd, back, 4}); eq("read after seek", sync(5), 4);
    eq("seek position", rd<u8>(back), rd<u8>(buf));
    call(0x118740, {(u32)fd, buf, 4}); eq("write to read-only file", sync(6), -5);
    call(0x118400, {(u32)fd}); sync(3);

    call(0x118bf0, {0, 0, str("/BASLUS-TEST/*"), 0, 10, tab}); eq("folder listing", sync(13), 3);
    eq("entry name", rt_guest_string(tab + 128 + 32) == "data", 1);
    eq("entry size", rd<u32>(tab + 128 + 16), 4106);
    call(0x118bf0, {0, 0, str("/NOPE/*"), 0, 10, tab}); eq("listing a missing folder", sync(13), -4);
    call(0x118bf0, {0, 0, str("/BASLUS*"), 0, 10, tab}); eq("wildcard", sync(13), 1);
    call(0x118290, {0, 0, str("/../../escape"), 0x202}); fd = sync(2); // clamps to the card root
    call(0x118400, {(u32)fd}); sync(3);
    call(0x118fe8, {0, 0, str("/escape")}); eq("parent folders stay inside the card", sync(15), 0);
    call(0x118290, {0, 0, str("/C:\\escape"), 0x202}); eq("host paths are refused", sync(2), -4);
    call(0x118f20, {0, 0}); eq("format never erases saves", sync(16), -5);
    call(0x118fe8, {0, 0, str("/BASLUS-TEST")}); eq("delete a full folder", sync(15), -6);
    call(0x118fe8, {0, 0, str("/BASLUS-TEST/data")}); eq("delete file", sync(15), 0);
    call(0x118fe8, {0, 0, str("/BASLUS-TEST")}); eq("delete empty folder", sync(15), 0);
}

static void pad() {
    const u32 mem = 0x1500000, data = 0x1500200;
    pad_set_source([](PadState& s) { s = g_input; }, [](u8 a, u8 b) { g_small = a; g_large = b; });
    eq("scePadInit", call(0x115000, {0}), 1);
    eq("state before opening", call(0x115630, {0, 0}), 0x63);
    eq("scePadPortOpen", call(0x115260, {0, 0, mem}), 1);
    eq("open twice is refused", call(0x115260, {0, 0, mem}), 0);
    frames(2);
    eq("stable", call(0x115630, {0, 0}), 6);
    eq("read length", call(0x1155b0, {0, 0, data}), 32);
    eq("starts digital", rd<u8>(data + 1), 0x41);
    eq("nothing pressed", rd<u16>(data + 2), 0xffff);
    eq("mode count", call(0x115a10, {0, 0, 4, (u32)-1}), 2);
    eq("mode 2 is DualShock", call(0x115a10, {0, 0, 4, 1}), 7);

    eq("scePadSetMainMode", call(0x115b48, {0, 0, 1, 3}), 1);
    eq("request pending", call(0x115748, {0, 0}), 2);
    frames(2);
    eq("request complete", call(0x115748, {0, 0}), 0);
    g_input.buttons = PadCross | PadLeft; g_input.lx = 10; g_input.ry = 240;
    frames(2);
    call(0x1155b0, {0, 0, data});
    eq("analog", rd<u8>(data + 1), 0x73);
    eq("buttons are active low", rd<u16>(data + 2), 0xffff & ~(PadCross | PadLeft));
    eq("left stick", rd<u8>(data + 6), 10);
    eq("right stick", rd<u8>(data + 5), 240);

    eq("pressure mode accepted", direct_pressure(0xfff), 1);
    frames(2);
    call(0x1155b0, {0, 0, data});
    eq("pressure mode", rd<u8>(data + 1), 0x79);
    eq("cross pressure", rd<u8>(data + 14), 255);
    eq("circle pressure", rd<u8>(data + 13), 0);

    const u8 align[6] = {0, 1, 255, 255, 255, 255}, drive[6] = {1, 200, 0, 0, 0, 0};
    for (u32 i = 0; i < 6; i++) { wr<u8>(data + 64 + i, align[i]); wr<u8>(data + 80 + i, drive[i]); }
    eq("scePadSetActAlign", call(0x115cb8, {0, 0, data + 64}), 1);
    frames(2);
    eq("scePadSetActDirect", call(0x115c00, {0, 0, data + 80}), 1);
    eq("small motor", g_small, 1);
    eq("large motor", g_large, 200);
    for (int i = 0; i < 5; i++) { g_input.buttons = (u16)(1 << i); frames(2); call(0x1155b0, {0, 0, data});
        eq("newest report wins", rd<u16>(data + 2), 0xffff & ~(1 << i)); }
    eq("second port opens", call(0x115260, {1, 0, mem + 0x400}), 1);
    frames(2);
    eq("second port is empty", call(0x115630, {1, 0}), 0);
    eq("scePadPortClose", call(0x115448, {0, 0}), 1);
}

int main(int argc, char** argv) {
    if (argc < 3) return 1;
    std::error_code e;
    if (std::filesystem::exists(argv[2], e) && !std::filesystem::is_empty(argv[2], e)) { puts("scratch folder is not empty"); return 1; }
    if (!memcard_open_folder(argv[2]) || !rt_load_game(argv[1], 20)) return 1;
    kernel_boot([](Ctx& c) {
        C = &c;
        card();
        pad();
        printf("%d checks, %d failures\n", g_run, g_fail);
        fflush(stdout);
        _Exit(g_fail != 0);
    });
}
