// Native replacements for the device services the game reaches through RPC.
#include "render.h"
#include "runtime.h"
#include "scene.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <map>
#include <string>
#include <vector>

static bool g_flat_map = true;                   // menu and credits are composed for a 4:3 screen
static void (*g_on_text)(const std::string&);
void services_on_text(void (*fn)(const std::string&)) { g_on_text = fn; }
namespace {
FILE* g_disc;
u64 g_last_read;
constexpr u32 kRaw = 2352, kHeader = 24, kUser = 2048;

bool read_sectors(u32 lba, u32 count, u8* out) {
    std::vector<u8> raw(size_t(count) * kRaw);
    if (_fseeki64(g_disc, s64(lba) * kRaw, SEEK_SET)) return false;
    if (fread(raw.data(), kRaw, count, g_disc) != count) return false;
    for (u32 i = 0; i < count; i++) memcpy(out + size_t(i) * kUser, &raw[size_t(i) * kRaw + kHeader], kUser);
    return true;
}
u32 le32(const u8* p) { u32 v; memcpy(&v, p, 4); return v; }

struct Entry { u32 lba, size; std::string name; };
bool find_file(std::string path, Entry& out) {
    if (auto p = path.find(':'); p != std::string::npos) path.erase(0, p + 1);
    if (auto p = path.find(';'); p != std::string::npos) path.erase(p);
    std::vector<std::string> parts(1);
    for (char ch : path) {
        if (ch == '\\' || ch == '/') { if (!parts.back().empty()) parts.emplace_back(); }
        else parts.back() += (char)toupper((u8)ch);
    }
    if (parts.back().empty()) return false;
    u8 pvd[kUser];
    if (!read_sectors(16, 1, pvd)) return false;
    u32 lba = le32(pvd + 156 + 2), size = le32(pvd + 156 + 10);
    for (size_t i = 0; i < parts.size(); i++) {
        std::vector<u8> dir((size + kUser - 1) / kUser * size_t(kUser));
        if (dir.empty() || !read_sectors(lba, (u32)(dir.size() / kUser), dir.data())) return false;
        bool hit = false;
        for (size_t o = 0; o + 33 < dir.size() && !hit;) {
            u8 n = dir[o];
            if (!n) { o = (o / kUser + 1) * kUser; continue; }
            if (n < 34 || o + n > dir.size() || 33u + dir[o + 32] > n) return false;
            std::string id((char*)&dir[o + 33], dir[o + 32]), bare = id.substr(0, id.find(';'));
            if (bare == parts[i] && !!(dir[o + 25] & 2) == (i + 1 < parts.size())) {
                lba = le32(&dir[o + 2]); size = le32(&dir[o + 10]); out.name = id; hit = true;
            }
            o += n;
        }
        if (!hit) return false;
    }
    out.lba = lba; out.size = size;
    return true;
}

constexpr auto guest_str = [](u32 a, size_t limit = 512) { return rt_guest_string(a, limit); };
void ret(Ctx& c, s64 v) { c.r[2].sd[0] = v; }
u32 arg(Ctx& c, int i) { return c.r[4 + i].uw[0]; }

// Runs the completion callback the way the original library does, on the caller's stack.
void complete(Ctx& c, u32 fn, u32 param) {
    if (!fn) return;
    Ctx saved = c;
    c.r[29].uw[0] -= 0x200;
    c.r[4].sd[0] = (s32)param;
    rt_dispatch(c, fn);
    c = saved;
}

bool serve_disc(u32 sid, u32 fno, u32 send, u32 recv, u32 rsize) {
    if (sid == 0x80000592) { for (u32 i = 0; i + 4 <= rsize; i += 4) wr<u32>(recv + i, 0x200); return true; }
    if (sid == 0x8000059a || sid == 0x8000059c) { if (rsize) wr<u32>(recv, 2); return true; }
    if (sid == 0x80000597) {
        std::string path = guest_str(send + 0x24, 256);
        u32 dest = rd<u32>(send + 0x124);
        Entry e{};
        bool ok = find_file(path, e);
        printf("disc: find '%s' -> %s lba %u size %u\n", path.c_str(), ok ? "ok" : "MISSING", e.lba, e.size);
        if (ok) {
            wr<u32>(dest, e.lba); wr<u32>(dest + 4, e.size);
            for (u32 i = 0; i < 16; i++) wr<u8>(dest + 8 + i, i < e.name.size() && i < 15 ? (u8)e.name[i] : 0);
        }
        wr<u32>(recv, ok);
        return true;
    }
    if (sid == 0x80000595 && fno == 1) {
        u32 lba = rd<u32>(send), n = rd<u32>(send + 4), buf = rd<u32>(send + 8) & 0x1fffffff;
        if (n > RAM_SIZE / kUser || buf > RAM_SIZE - n * kUser) rt_stop("disc read outside memory", buf, n);
        if (!read_sectors(lba, n, g_ram + buf)) rt_stop("disc read failed", lba, n);
        g_last_read = kernel_vblanks() + 1;
        return true;
    }
    if (sid == 0x80000595 && fno == 0xe) { wr<u32>(recv, 2); return true; } // drive ready
    if (sid == 0x80000593) {
        // Tray and disc-type queries. Only the ones observed so far are answered.
        if (fno == 3) { wr<u32>(recv, 0x12); return true; }     // PlayStation 2 CD
        if (fno == 4) { wr<u32>(recv, 0); return true; }        // last error: failed reads stop the program instead
        if (fno == 0xc) { wr<u32>(recv, 0xa); return true; }    // drive status: idle, disc spinning
        if (fno == 0x22) { wr<u32>(recv, 1); return true; }     // media mode accepted
    }
    return false;
}
} // namespace

bool services_find_file(const std::string& path, u32& lba, u32& size) {
    Entry e{};
    if (!find_file(path, e)) return false;
    lba = e.lba; size = e.size;
    return true;
}
bool services_read_bytes(u32 lba, u32 offset, u8* out, u32 size) {
    u32 first = offset / kUser, count = (offset % kUser + size + kUser - 1) / kUser;
    std::vector<u8> t(size_t(count) * kUser);
    if (!read_sectors(lba + first, count, t.data())) return false;
    memcpy(out, t.data() + offset % kUser, size);
    return true;
}

// --- services provided by the game itself ------------------------------------
namespace {
struct Server { u32 fn, buffer, queue; };
struct Call { u32 service, fno; std::vector<u32> args; std::function<void(u32)> done; };
std::map<u32, Server> g_servers;
std::map<u32, std::deque<Call>> g_calls;        // per queue
std::map<u32, u32> g_loops;                     // queue -> thread
}
void rpc_to_game(u32 service, u32 fno, std::initializer_list<u32> args, std::function<void(u32)> done) {
    auto it = g_servers.find(service);
    if (it == g_servers.end()) rt_stop("the game has not registered this service", service, fno);
    g_calls[it->second.queue].push_back({service, fno, args, std::move(done)});
    if (auto t = g_loops.find(it->second.queue); t != g_loops.end()) kernel_wake(t->second);
}
void hle_rpc_register(Ctx& c) {                 // (data, id, function, buffer, cancel, buffer, queue)
    g_servers[arg(c, 1)] = {arg(c, 2), arg(c, 3), arg(c, 6)};
    ret(c, 0);
}
void hle_rpc_loop(Ctx& c) {
    u32 queue = arg(c, 0);
    g_loops[queue] = kernel_current_thread();
    for (;;) {
        auto& calls = g_calls[queue];
        while (!calls.empty()) {
            Call call = std::move(calls.front());
            calls.pop_front();
            Server s = g_servers.at(call.service);
            for (size_t i = 0; i < call.args.size(); i++) wr<u32>(s.buffer + (u32)i * 4, call.args[i]);
            c.r[4].sd[0] = (s32)call.fno;
            c.r[5].sd[0] = (s32)s.buffer;
            c.r[6].sd[0] = (s32)(call.args.size() * 4);
            rt_dispatch(c, s.fn);
            if (call.done) call.done(c.r[2].uw[0]);
        }
        kernel_sleep();
    }
}

bool services_loading(u64 now) { return g_last_read && now < g_last_read + 6; }

bool services_open_disc(const char* path) { return (g_disc = fopen(path, "rb")) != nullptr; }

void hle_ok(Ctx& c) { ret(c, 0); }
void hle_one(Ctx& c) { ret(c, 1); }
void hle_load_module(Ctx& c) {
    printf("module: '%s' is provided natively\n", guest_str(arg(c, 0)).c_str());
    static s32 id = 10;
    ret(c, ++id);
}
// Plain file access, used for a few system and sound files. Read-only.
namespace {
struct OpenFile { u32 lba, size, at; std::string text; };
std::map<u32, OpenFile> g_open_files;
}
void hle_file_open(Ctx& c) {
    std::string name = guest_str(arg(c, 0));
    OpenFile f{};
    Entry e{};
    bool ok = arg(c, 1) == 1;                   // reading only
    if (ok && name.starts_with("cdrom0:")) { ok = find_file(name, e); f.lba = e.lba; f.size = e.size; }
    else ok = false;
    printf("file: open '%s' flags 0x%x -> %s\n", name.c_str(), arg(c, 1), ok ? "ok" : "refused");
    u32 fd = 3;
    while (g_open_files.count(fd)) fd++;
    if (ok) g_open_files[fd] = f;
    ret(c, ok ? (s64)fd : -1);
}
void hle_file_close(Ctx& c) { ret(c, g_open_files.erase(arg(c, 0)) ? 0 : -1); }
void hle_file_seek(Ctx& c) {
    auto it = g_open_files.find(arg(c, 0));
    if (it == g_open_files.end()) return ret(c, -1);
    OpenFile& f = it->second;
    s64 base = arg(c, 2) == 1 ? f.at : arg(c, 2) == 2 ? f.size : 0, at = base + (s32)arg(c, 1);
    if (at < 0) return ret(c, -1);
    f.at = (u32)at;
    ret(c, at);
}
void hle_file_read(Ctx& c) {
    auto it = g_open_files.find(arg(c, 0));
    if (it == g_open_files.end()) return ret(c, -1);
    OpenFile& f = it->second;
    u32 n = f.at >= f.size ? 0 : std::min(arg(c, 2), f.size - f.at);
    std::vector<u8> t(n);
    if (n && !services_read_bytes(f.lba, f.at, t.data(), n)) return ret(c, -1);
    for (u32 i = 0; i < n; i++) wr<u8>(arg(c, 1) + i, t[i]);
    f.at += n;
    ret(c, n);
}
void hle_file_write(Ctx& c) { ret(c, arg(c, 0) < 3 ? (s64)arg(c, 2) : -1); } // the disc is read-only
void hle_printf(Ctx& c) {
    std::string f = guest_str(arg(c, 0)), o;
    int a = 1;
    for (size_t i = 0; i < f.size(); i++) {
        if (f[i] != '%') { o += f[i]; continue; }
        std::string spec = "%";
        while (++i < f.size() && strchr("-+ #0123456789.l", f[i])) if (f[i] != 'l') spec += f[i];
        if (i >= f.size()) break;
        char b[600];
        if (f[i] == '%') { o += '%'; continue; }
        u32 v = a < 8 ? arg(c, a) : 0;
        if (f[i] == 's') { spec += 's'; snprintf(b, sizeof b, spec.c_str(), v ? guest_str(v).c_str() : "(null)"); }
        else if (strchr("dixXuc", f[i])) { spec += f[i]; snprintf(b, sizeof b, spec.c_str(), v); }
        else { snprintf(b, sizeof b, "<%c>", f[i]); }
        o += b;
        a++;
    }
    if (size_t at = o.find("load area : GAMEBIN\\"); at != std::string::npos && !o.ends_with("fix\n") && !o.ends_with("fix")) {
        std::string map = o.substr(o.find_last_of('\\') + 1);
        for (char& ch : map) ch = (char)toupper((u8)ch);
        g_flat_map = map.starts_with("MAP1") || map.starts_with("CREDITS");
    }
    if (g_on_text) g_on_text(o);
    printf("game: %s%s", o.c_str(), o.empty() || o.back() != '\n' ? "\n" : "");
    ret(c, (s64)o.size());
}
void hle_rpc_bind(Ctx& c) {
    wr<u32>(arg(c, 0) + 36, arg(c, 1));         // the server field doubles as our service id
    ret(c, 0);
}
void hle_rpc_call(Ctx& c) {
    u32 sid = rd<u32>(arg(c, 0) + 36), fno = arg(c, 1), send = arg(c, 3), ssize = arg(c, 4);
    u32 recv = arg(c, 5), rsize = arg(c, 6), fn = arg(c, 7), param = rd<u32>(c.r[29].uw[0]);
    bool done = sid == 0x80000400   ? memcard_serve(fno, send, recv, rsize)
                : sid == 0x80000100 ? pad_serve(send, recv, rsize)
                : sid < 0x1000      ? sound_serve(sid, fno, send, recv, rsize)
                                    : serve_disc(sid, fno, send, recv, rsize);
    if (!done) {
        printf("rpc: service 0x%x function 0x%x send %u bytes, expects %u\n", sid, fno, ssize, rsize);
        rt_stop("device service not implemented", sid, fno);
    }
    complete(c, fn, param);
    ret(c, 0);
}

// Before the engine sets its perspective: left, right, bottom, top are widened here, so that its own
// tests of what is in view follow.
void hle_frustum(Ctx& c) {
    const float wide = g_flat_map ? 1 : render_widening(), margin = render_margin();
    c.f[12].f *= wide * (1 + margin); c.f[13].f *= wide * (1 + margin);
    c.f[14].f *= 1 + margin; c.f[15].f *= 1 + margin;
    scene_view(wide, margin);
}
