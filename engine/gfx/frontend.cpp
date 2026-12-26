#include "frontend.h"

#include "runtime.h"
#include "scene.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {
// --- transfer channels: a list of memory ranges described by tags in memory ---
struct Channel { u32 chcr = 0, madr = 0, qwc = 0, tadr = 0, asr[2]{}, sadr = 0; };
std::map<u32, Channel> g_channels;
constexpr u32 kVif0 = 0x10008000, kVif1 = 0x10009000, kGif = 0x1000a000, kFromSpr = 0x1000d000, kToSpr = 0x1000d400;

u8* at(u32 a, u32 bytes) {
    if (a & 0x80000000u) a = 0x70000000u | (a & 0x3ff0);
    a &= 0x7ffffff0u;
    if (a <= RAM_SIZE - bytes) return g_ram + a;
    u8* p = rt_slow_ptr(a, bytes);
    if (!p) rt_stop("graphics transfer outside memory", a, bytes);
    return p;
}

template <class Sink> void walk(Channel& ch, Sink sink) {
    if (ch.qwc) {
        sink(at(ch.madr, ch.qwc * 16), ch.qwc * 16, false);
        ch.madr += ch.qwc * 16;
        ch.qwc = 0;
    }
    if ((ch.chcr >> 2 & 3) != 1) return;
    u32 stack[2], depth = 0;
    for (int guard = 0; guard < 100000; guard++) {
        u8* tag = at(ch.tadr, 16);
        u32 w0, w1;
        memcpy(&w0, tag, 4); memcpy(&w1, tag + 4, 4);
        u32 qwc = w0 & 0xffff, id = w0 >> 28 & 7, addr = w1, data;
        bool last = false;
        if (ch.chcr & 0x40) sink(tag + 8, 8, true);
        switch (id) {
        case 0: data = addr; ch.tadr += 16; last = true; break;
        case 1: data = ch.tadr + 16; ch.tadr = data + qwc * 16; break;
        case 2: data = ch.tadr + 16; ch.tadr = addr; break;
        case 3: case 4: data = addr; ch.tadr += 16; break;
        case 5:
            data = ch.tadr + 16;
            if (depth == 2) rt_stop("graphics list nested too deeply", ch.tadr, 0);
            stack[depth++] = data + qwc * 16;
            ch.tadr = addr;
            break;
        case 6: data = ch.tadr + 16; if (depth) ch.tadr = stack[--depth]; else last = true; break;
        default: data = ch.tadr + 16; last = true;
        }
        if (qwc) sink(at(data, qwc * 16), qwc * 16, false);
        if (last || ((w0 >> 31) && (ch.chcr & 0x80))) return;
    }
    rt_stop("graphics list never ends", ch.tadr, 0);
}

// --- vertex packets: unpacks vertex data for the translated vertex programs ----
struct Unit {
    VuState vu;
    std::vector<u8> mem, micro;
    u32 cl = 1, wl = 1, base = 0, offset = 0, tops = 0, itops = 0, mode = 0, mask = 0;
    bool dbf = false, dirty = true;
    u32 row[4]{}, col[4]{};
    std::vector<u8> pending;        // bytes of an incomplete command
    u64 hash = 0;
    const VuEntry* cached = nullptr;
    Unit(u32 bytes) : mem(bytes), micro(bytes) {
        vu.mem = mem.data();
        vu.mask = bytes / 16 - 1;
        vu.vf[0].f[3] = 1.0f;
    }
};
Unit g_vu0(4096), g_vu1(16384);
struct Missing { std::vector<u8> micro; std::set<u32> entries; int unit; };
std::map<u64, Missing> g_missing;
std::map<u32, u64> g_calls;
u64 g_kicks, g_packets;

u64 fnv(const u8* p, size_t n) {
    u64 h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

// Programs are recognised by the code they start in, so one upload can hold several.
const VuEntry* find(Unit& u, u32 entry) {
    if (!u.dirty && u.cached && entry >= u.cached->first && entry < u.cached->first + u.cached->count) return u.cached;
    u.dirty = false;
    u.cached = nullptr;
    for (u32 i = 0; i < g_vu_program_count; i++) {
        const VuEntry& e = g_vu_programs[i];
        if (entry < e.first || entry >= e.first + e.count || (e.first + e.count) * 8 > u.micro.size()) continue;
        if (fnv(&u.micro[e.first * 8], e.count * 8) == e.hash) { u.cached = &e; break; }
    }
    return u.cached;
}

void run(Unit& u, int unit, u32 entry, bool resume) {
    if (unit == 1) {
        u.vu.top = u.tops; u.vu.itop = u.itops;
        u.dbf = !u.dbf;
        u.tops = u.base + (u.dbf ? u.offset : 0);
        g_calls[resume ? 0xffff : entry]++;
    }
    if (resume) entry = u.vu.resume;
    const VuEntry* e = find(u, entry);
    if (!e) {
        u64 h = fnv(u.micro.data(), u.micro.size());
        auto& m = g_missing[h];
        if (m.micro.empty()) m.micro = u.micro;
        m.unit = unit;
        m.entries.insert(entry);
        return;
    }
    e->run(u.vu, entry);
}

void unpack(Unit& u, u32 code, const u8* d) {
    u32 vl = code >> 24 & 3, vn = code >> 26 & 3, num = code >> 16 & 0xff, imm = code & 0xffff;
    bool masked = code >> 28 & 1, zero = imm & 0x4000;
    if (!num) num = 256;
    u32 addr = (imm & 0x3ff) + (imm & 0x8000 ? u.tops : 0), cl = u.cl, wl = u.wl ? u.wl : 256;
    u32 bytes = vl == 3 ? 2 : (4u >> vl) * (vn + 1), cycle = 0;
    for (u32 n = 0; n < num; n++) {
        u32 v[4]{};
        bool filling = wl > cl && cycle >= cl;
        if (!filling) {
            if (vl == 3) {
                u16 p; memcpy(&p, d, 2);
                v[0] = (p & 31) << 3; v[1] = (p >> 5 & 31) << 3; v[2] = (p >> 10 & 31) << 3; v[3] = p >> 15 << 7;
            } else {
                for (u32 i = 0; i <= vn; i++) {
                    if (vl == 0) memcpy(&v[i], d + i * 4, 4);
                    else if (vl == 1) { u16 x; memcpy(&x, d + i * 2, 2); v[i] = zero ? x : (u32)(s32)(s16)x; }
                    else v[i] = zero ? d[i] : (u32)(s32)(s8)d[i];
                }
                if (vn == 0) v[1] = v[2] = v[3] = v[0];
                else if (vn == 1) { v[2] = v[0]; v[3] = v[1]; }
                else if (vn == 2) v[3] = 0;
            }
            d += bytes;
        }
        u8* out = &u.mem[(addr & u.vu.mask) * 16];
        u32 mc = std::min(cycle, 3u);
        for (u32 i = 0; i < 4; i++) {
            u32 m = masked ? u.mask >> (mc * 8 + i * 2) & 3 : 0;
            if (m == 3) continue;
            u32 x = m == 1 ? u.row[i] : m == 2 ? u.col[mc] : v[i];
            if (m == 0 && vl != 3 && u.mode) { x += u.row[i]; if (u.mode == 2) u.row[i] = x; }
            memcpy(out + i * 4, &x, 4);
        }
        addr++;
        if (++cycle >= wl) { cycle = 0; if (cl > wl) addr += cl - wl; }
    }
}

u32 unpack_bytes(const Unit& u, u32 code) {
    u32 vl = code >> 24 & 3, vn = code >> 26 & 3, num = code >> 16 & 0xff, wl = u.wl ? u.wl : 256;
    if (!num) num = 256;
    if (wl > u.cl) num = u.cl * (num / wl) + std::min(num % wl, u.cl);
    return ((vl == 3 ? 2 : (4u >> vl) * (vn + 1)) * num + 3) & ~3u;
}

void vif(Unit& u, int unit, const u8* p, u32 n) {
    if (!u.pending.empty()) { u.pending.insert(u.pending.end(), p, p + n); }
    std::vector<u8> joined;
    if (!u.pending.empty()) { joined.swap(u.pending); p = joined.data(); n = (u32)joined.size(); }
    while (n >= 4) {
        u32 code; memcpy(&code, p, 4);
        u32 cmd = code >> 24 & 0x7f, imm = code & 0xffff, num = code >> 16 & 0xff, need = 0;
        if (cmd == 0x20) need = 4;
        else if (cmd == 0x30 || cmd == 0x31) need = 16;
        else if (cmd == 0x4a) need = (num ? num : 256) * 8;
        else if (cmd == 0x50 || cmd == 0x51) need = (imm ? imm : 65536) * 16;
        else if (cmd >= 0x60) need = unpack_bytes(u, code);
        if (n - 4 < need) break;
        const u8* d = p + 4;
        switch (cmd) {
        case 0x00: case 0x06: case 0x07: case 0x10: case 0x11: case 0x13: break;
        case 0x01: u.cl = imm & 0xff; u.wl = imm >> 8; break;
        case 0x02: u.offset = imm & 0x3ff; u.dbf = false; u.tops = u.base; break;
        case 0x03: u.base = imm & 0x3ff; break;
        case 0x04: u.itops = imm & 0x3ff; break;
        case 0x05: u.mode = imm & 3; break;
        case 0x14: case 0x15: run(u, unit, imm & (unit ? 0x7ff : 0x1ff), false); break;
        case 0x17: run(u, unit, 0, true); break;
        case 0x20: memcpy(&u.mask, d, 4); break;
        case 0x30: memcpy(u.row, d, 16); break;
        case 0x31: memcpy(u.col, d, 16); break;
        case 0x4a:
            for (u32 i = 0; i < need; i++) u.micro[(imm * 8 + i) % u.micro.size()] = d[i];
            u.dirty = true;
            break;
        case 0x50: case 0x51: scene_packet(d, need); g_packets++; break;
        default:
            if (cmd < 0x60) rt_stop("unknown vertex packet command", code, unit);
            unpack(u, code, d);
        }
        p += 4 + need;
        n -= 4 + need;
    }
    if (n) u.pending.assign(p, p + n);
}

void start(u32 base) {
    Channel& ch = g_channels[base];
    if (base == kVif1) walk(ch, [](const u8* p, u32 n, bool) { vif(g_vu1, 1, p, n); });
    else if (base == kVif0) walk(ch, [](const u8* p, u32 n, bool) { vif(g_vu0, 0, p, n); });
    else if (base == kGif) walk(ch, [](const u8* p, u32 n, bool tag) { if (!tag) scene_packet(p, n); });
    else if (base == kToSpr) walk(ch, [&](const u8* p, u32 n, bool tag) {
        if (tag) return;
        for (u32 i = 0; i < n; i += 16) memcpy(at(0x70000000u | ((ch.sadr + i) & 0x3ff0), 16), p + i, 16);
        ch.sadr += n;
    });
    else if (base == kFromSpr) {
        for (; ch.qwc; ch.qwc--, ch.madr += 16, ch.sadr += 16)
            memcpy(at(ch.madr, 16), at(0x70000000u | (ch.sadr & 0x3ff0), 16), 16);
    }
    else rt_stop("transfer channel not implemented", base, ch.chcr);
    ch.chcr &= ~0x100u;
    kernel_dma_done(base);
}
} // namespace

void gfx_dma_write(u32 addr, u32 v) {
    u32 base = addr & ~0xf0u & 0xffffff00u;
    Channel& ch = g_channels[base];
    switch (addr & 0xff) {
    case 0x00: ch.chcr = v; if (v & 0x100) start(base); break;
    case 0x10: ch.madr = v; break;
    case 0x20: ch.qwc = v & 0xffff; break;
    case 0x30: ch.tadr = v; break;
    case 0x40: ch.asr[0] = v; break;
    case 0x50: ch.asr[1] = v; break;
    case 0x80: ch.sadr = v; break;
    }
}
u32 gfx_dma_read(u32 addr) {
    Channel& ch = g_channels[addr & 0xffffff00u];
    switch (addr & 0xff) {
    case 0x00: return ch.chcr;
    case 0x10: return ch.madr;
    case 0x20: return ch.qwc;
    case 0x30: return ch.tadr;
    }
    return 0;
}

void vu_xgkick(VuState& s, u32 qword) {
    g_kicks++;
    scene_packet_ring(s.mem, (s.mask + 1) * 16, (qword & s.mask) * 16);
}

static void vu0_step(Ctx& c, u32 addr, bool resume) {
    VuState& s = g_vu0.vu;
    memcpy(s.vf, c.vf, sizeof s.vf);
    memcpy(s.vi, c.vi, sizeof s.vi);
    s.acc = c.vacc; s.q = c.vq;
    run(g_vu0, 0, addr / 8, resume);
    if (!g_vu0.cached) { gfx_dump_programs("temp/vu"); rt_stop("vertex program not translated yet", addr, c.r[31].uw[0]); }
    memcpy(c.vf, s.vf, sizeof s.vf);
    memcpy(c.vi, s.vi, sizeof s.vi);
    c.vacc = s.acc; c.vq = s.q;
}
void gfx_run_vu0(Ctx& c, u32 addr) { g_vu0.vu.waiting = false; vu0_step(c, addr, false); }
void gfx_signal_vu0(Ctx& c) { if (g_vu0.vu.waiting) vu0_step(c, 0, true); }
u8* gfx_vu0_memory() { return g_vu0.mem.data(); }
u8* gfx_vu1_memory() { return g_vu1.mem.data(); }

void gfx_report() {
    printf("graphics: %llu vertex program outputs, %llu direct packets, untranslated programs %zu\n",
           (unsigned long long)g_kicks, (unsigned long long)g_packets, g_missing.size());
    printf("  program starts:");
    for (auto& [a, n] : g_calls) printf(" %x x%llu", a, (unsigned long long)n);
    printf("\n");
    scene_report();
}
void gfx_dump_programs(const char* folder) {
    for (auto& [h, m] : g_missing) {
        std::string name = std::string(folder) + "/vu" + std::to_string(m.unit) + "_";
        char hex[20]; snprintf(hex, sizeof hex, "%016llx", (unsigned long long)h);
        if (FILE* f = fopen((name + hex + ".bin").c_str(), "wb")) { fwrite(m.micro.data(), 1, m.micro.size(), f); fclose(f); }
        if (FILE* f = fopen((name + hex + ".txt").c_str(), "w")) { for (u32 e : m.entries) fprintf(f, "%x\n", e); fclose(f); }
    }
}
