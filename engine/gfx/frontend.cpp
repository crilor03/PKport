#include "frontend.h"

#include "render.h"
#include "runtime.h"
#include "scene.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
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

// --- threads -------------------------------------------------------------------
// On the console the program, the vertex unit and the drawing chip work side by side, and the program waits
// for the signal that a transfer ended. The same happens here with two threads, each strictly in order:
// the first runs the vertex programs, the second decodes their output and talks to Direct3D.
struct Worker {
    std::mutex lock;
    std::condition_variable wake, idle;
    std::deque<std::function<void()>> jobs;
    bool busy = false;
    std::atomic<u64> spent{0};      // nanoseconds at work
    void loop() {
        std::unique_lock l(lock);
        for (;;) {
            wake.wait(l, [&] { return !jobs.empty(); });
            auto job = std::move(jobs.front());
            jobs.pop_front();
            busy = true;
            l.unlock();
            auto from = std::chrono::steady_clock::now();
            job();
            job = nullptr;
            spent += (u64)std::chrono::nanoseconds(std::chrono::steady_clock::now() - from).count();
            l.lock();
            busy = false;
            if (jobs.empty()) idle.notify_all();
        }
    }
    void add(std::function<void()> job) { std::lock_guard l(lock); jobs.push_back(std::move(job)); wake.notify_one(); }
    void finish() { std::unique_lock l(lock); idle.wait(l, [&] { return jobs.empty() && !busy; }); }
} g_vertices, g_drawing;
bool g_threads_on;
std::mutex g_ended_lock;
std::condition_variable g_ended_signal;
std::vector<std::pair<u32, Channel>> g_ended;
std::atomic<bool> g_any_ended{false};
void draw_job(std::function<void()> job) { if (g_threads_on) g_drawing.add(std::move(job)); else job(); }

// Output of the vertex unit on its way to the drawing thread.
struct Batch { std::vector<u8> data; std::vector<std::pair<u32, bool>> packets; std::vector<Placement> places; };  // size, from a vertex program
Batch g_batch;
void send_batch() {
    if (g_batch.packets.empty()) return;
    draw_job([b = std::move(g_batch)] {
        const u8* p = b.data.data();
        const Placement* at = b.places.data();
        for (auto [n, program] : b.packets) { if (program) scene_packet_alone(p, n, *at++); else scene_packet(p, n); p += n; }
    });
    g_batch = {};
}
void add_packet(const u8* p, u32 n) { g_batch.data.insert(g_batch.data.end(), p, p + n); }
void end_packet(u32 n, bool program) {
    g_batch.packets.push_back({n, program});
    if (g_batch.data.size() > 1 << 18) send_batch();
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
u32 g_slow_starts[2048];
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

// The vertex programs cut polygons exactly at the edge of the picture. In a picture between two others everything
// is moved a little, and those cut edges would come into view, most of all on fog right before the eye. So the cut
// is made further outside: the space it happens in (words 0-3 lead there) is shrunk and the step from there to the
// picture (words 8-11) enlarged as much. No point lands anywhere else.
constexpr float kCutOutside = 2;
constexpr u32 kMatrixProgram = 0x79e;                       // multiplies the matrices of an object, from words 0-3 and 8-11
struct { float plain[8], wide[8], object[16]; bool on = false; } g_cut;
void cut_restore(Unit& u) {
    float* w = (float*)u.mem.data();
    if (g_cut.on && !memcmp(w + 32, g_cut.wide, sizeof g_cut.wide)) memcpy(w + 32, g_cut.plain, sizeof g_cut.plain);
    g_cut.on = false;
}
void cut_outside(Unit& u) {
    float* w = (float*)u.mem.data();
    if (w[36 * 4 + 3] == 0 && w[37 * 4 + 3] == 0 && w[38 * 4 + 3] == 0) return;     // drawn on the screen, not in the world
    memcpy(g_cut.plain, w + 32, sizeof g_cut.plain);
    for (u32 i = 0; i < 8; i++) w[32 + i] *= kCutOutside;
    for (u32 i = 0; i < 4; i++) { w[i * 4] /= kCutOutside; w[i * 4 + 1] /= kCutOutside; }
    memcpy(g_cut.wide, w + 32, sizeof g_cut.wide);
    g_cut.on = true;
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
    const bool matrices = unit == 1 && !resume && entry == kMatrixProgram;
    if (matrices) cut_restore(u);
    e->run(u.vu, entry);
    if (matrices && render_margin() > 0) cut_outside(u);
}

void unpack(Unit& u, u32 code, const u8* d) {
    u32 vl = code >> 24 & 3, vn = code >> 26 & 3, num = code >> 16 & 0xff, imm = code & 0xffff;
    bool masked = code >> 28 & 1, zero = imm & 0x4000;
    if (!num) num = 256;
    u32 addr = (imm & 0x3ff) + (imm & 0x8000 ? u.tops : 0), cl = u.cl, wl = u.wl ? u.wl : 256;
    u32 bytes = vl == 3 ? 2 : (4u >> vl) * (vn + 1), cycle = 0;
    if (!masked && !u.mode && cl >= wl && vl != 3 && vn) {  // plain vectors, the usual case
        for (u32 n = 0; n < num; n++, d += bytes) {
            u32 v[4]{};
            if (vl == 0) memcpy(v, d, vn == 3 ? 16 : vn == 2 ? 12 : 8);
            else if (vl == 1) for (u32 i = 0; i <= vn; i++) { u16 x; memcpy(&x, d + i * 2, 2); v[i] = zero ? x : (u32)(s32)(s16)x; }
            else for (u32 i = 0; i <= vn; i++) v[i] = zero ? d[i] : (u32)(s32)(s8)d[i];
            if (vn == 1) { v[2] = v[0]; v[3] = v[1]; }
            memcpy(&u.mem[(addr & u.vu.mask) * 16], v, 16);
            addr++;
            if (++cycle >= wl) { cycle = 0; addr += cl - wl; }
        }
        return;
    }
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
        case 0x50: case 0x51: add_packet(d, need); end_packet(need, false); g_packets++; break;
        default:
            if (cmd < 0x60) rt_stop("unknown vertex packet command", code, unit);
            unpack(u, code, d);
        }
        p += 4 + need;
        n -= 4 + need;
    }
    if (n) u.pending.assign(p, p + n);
}

void ended(u32 base, const Channel& ch) {
    std::lock_guard l(g_ended_lock);
    g_ended.push_back({base, ch});
    g_any_ended = true;
    g_ended_signal.notify_all();
}
// The data is copied at the moment the program starts the transfer. It sometimes reuses the memory at once,
// which is safe on the console because a short transfer is over within a few instructions.
struct Data { std::vector<u8> bytes; std::vector<u32> sizes; };
std::shared_ptr<Data> collect(Channel& ch, bool with_tags) {
    auto d = std::make_shared<Data>();
    walk(ch, [&](const u8* p, u32 n, bool tag) {
        if (tag && !with_tags) return;
        d->bytes.insert(d->bytes.end(), p, p + n);
        d->sizes.push_back(n);
    });
    return d;
}
void run_vertices(const Data& d) {
    const u8* p = d.bytes.data();
    for (u32 n : d.sizes) { vif(g_vu1, 1, p, n); p += n; }
    send_batch();
}
void run_pictures(const Data& d) {
    const u8* p = d.bytes.data();
    for (u32 n : d.sizes) { scene_packet(p, n); p += n; }
}

// The game starts the drawing of a picture and only then brings the matrices of everything that moves up to date. The
// console's transfer comes to them a moment later and finds the new ones. So the picture's list is read when that work
// is done (hle_list_ready), or at the latest when anything else happens to the graphics.
bool g_list_waits = false;
u64 g_lists_ready, g_lists_early;
void start(u32 base);
void start_list() {
    if (!g_list_waits) return;
    g_list_waits = false;
    g_lists_early++;
    start(kVif1);
}
void start(u32 base) {
    Channel& ch = g_channels[base];
    if (g_threads_on && base == kVif1) {
        auto data = collect(ch, true);
        g_vertices.add([ch, data] { run_vertices(*data); ended(kVif1, ch); });
        return;
    }
    if (g_threads_on && base == kGif) {
        auto data = collect(ch, false);
        g_vertices.add([ch, data] { draw_job([ch, data] { run_pictures(*data); ended(kGif, ch); }); });
        return;
    }
    if (base == kVif1) run_vertices(*collect(ch, true));
    else if (base == kGif) run_pictures(*collect(ch, false));    else if (base == kVif0) walk(ch, [](const u8* p, u32 n, bool) { vif(g_vu0, 0, p, n); });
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

void gfx_list_ready() { if (g_list_waits) { g_lists_ready++; g_lists_early--; start_list(); } }
void gfx_submit(std::function<void()> job) {
    start_list();
    if (!g_threads_on) return job();
    g_vertices.add([job = std::move(job)]() mutable { draw_job(std::move(job)); });
}
void gfx_finish() {
    start_list();
    if (!g_threads_on) return;
    g_vertices.finish();
    g_drawing.finish();
}
void gfx_start_threads() {
    if (g_threads_on) return;
    g_threads_on = true;
    std::thread([] { rt_float_mode(); g_vertices.loop(); }).detach();
    std::thread([] { rt_float_mode(); g_drawing.loop(); }).detach();
}
void gfx_poll() {
    if (!g_any_ended) return;
    std::vector<std::pair<u32, Channel>> list;
    { std::lock_guard l(g_ended_lock); list.swap(g_ended); g_any_ended = false; }
    for (auto& [base, ch] : list) {
        ch.chcr &= ~0x100u;
        g_channels[base] = ch;
        kernel_dma_done(base);
    }
}
void gfx_load(double& vertices, double& drawing) { vertices = g_vertices.spent * 1e-6; drawing = g_drawing.spent * 1e-6; }
void gfx_wait(u32 ms) {             // until a transfer ends, at most this long
    start_list();
    std::unique_lock l(g_ended_lock);
    g_ended_signal.wait_for(l, std::chrono::milliseconds(ms), [] { return g_any_ended.load(); });
}
void gfx_dma_write(u32 addr, u32 v) {
    u32 base = addr & ~0xf0u & 0xffffff00u;
    Channel& ch = g_channels[base];
    switch (addr & 0xff) {
    case 0x00:
        start_list();
        ch.chcr = v;
        if (base == kVif1 && v == 0x145) g_list_waits = true;       // a chain of a whole picture
        else if (v & 0x100) start(base);
        break;
    case 0x10: ch.madr = v; break;
    case 0x20: ch.qwc = v & 0xffff; break;
    case 0x30: ch.tadr = v; break;
    case 0x40: ch.asr[0] = v; break;
    case 0x50: ch.asr[1] = v; break;
    case 0x80: ch.sadr = v; break;
    }
}
u32 gfx_dma_read(u32 addr) {
    start_list();
    gfx_poll();
    Channel& ch = g_channels[addr & 0xffffff00u];
    switch (addr & 0xff) {
    case 0x00:
        if (g_threads_on && (ch.chcr & 0x100)) { gfx_wait(1); gfx_poll(); }   // the game asks again and again until it ends
        return ch.chcr;
    case 0x10: return ch.madr;
    case 0x20: return ch.qwc;
    case 0x30: return ch.tadr;
    }
    return 0;
}

void vu_note_start(u32 entry) { g_slow_starts[entry & 2047]++; }
void vu_xgkick(VuState& s, u32 qword) {
    g_kicks++;
    // The packet says how long it is; it may wrap around the unit's memory.
    const u32 size = (s.mask + 1) * 16, start = (qword & s.mask) * 16;
    u32 n = 0;
    for (bool last = false; !last && n < size;) {
        u64 tag; memcpy(&tag, s.mem + ((start + n) & (size - 1)), 8);
        u32 loops = tag & 0x7fff, format = tag >> 58 & 3, regs = tag >> 60 ? (u32)(tag >> 60) : 16;
        last = tag >> 15 & 1;
        n += 16 + 16 * (format == 0 ? loops * regs : format == 1 ? (loops * regs + 1) / 2 : loops);
    }
    n = std::min(n, size);
    u32 first = std::min(n, size - start);
    add_packet(s.mem + start, first);
    if (n > first) add_packet(s.mem, n - first);
    // Which object this is: its texture coordinates do not depend on where it stands.
    Placement at;
    memcpy(at.m, s.mem + 36 * 16, sizeof at.m);
    const u8* in = s.mem + (s.top & s.mask) * 16;
    u32 count; memcpy(&count, in, 4);
    count &= 0x7fff;
    at.look = count;
    if (count && s.top + 121 + count <= s.mask) for (u32 i = 0; i < 6; i++) {
        u64 st; memcpy(&st, in + (121 + i * (count - 1) / 5) * 16, 8);
        at.look = (at.look ^ st) * 0x9E3779B97F4A7C15ull;
        at.look ^= at.look >> 29;
    }
    g_batch.places.push_back(at);
    end_packet(n, true);}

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
    printf("  pictures' lists read with fresh matrices: %llu, others %llu\n", (unsigned long long)g_lists_ready, (unsigned long long)g_lists_early);
    gfx_poll();
    printf("graphics: %llu vertex program outputs, %llu direct packets, untranslated programs %zu\n",
           (unsigned long long)g_kicks, (unsigned long long)g_packets, g_missing.size());
    printf("  program starts:");
    for (auto& [a, n] : g_calls) printf(" %x x%llu", a, (unsigned long long)n);
    printf("\n  starts left to the slow translation:");
    for (u32 i = 0; i < 2048; i++) if (g_slow_starts[i]) printf(" %x x%u", i, g_slow_starts[i]);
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
