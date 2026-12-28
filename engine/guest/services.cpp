// Native replacements for the device services the game reaches through RPC.
#include "camera.h"
#include "frontend.h"
#include "mod_layer.h"
#include "render.h"
#include "runtime.h"
#include "scene.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

static bool g_flat_map = true;                   // menu and credits are composed for a 4:3 screen
static bool g_menu = true;
bool services_in_menu() { return g_menu; }
static void (*g_on_text)(const std::string&);
void services_on_text(void (*fn)(const std::string&)) { g_on_text = fn; }
namespace {
FILE* g_disc;
u64 g_last_read;
constexpr u32 kRaw = 2352, kHeader = 24, kUser = 2048;

// Files supplied by mods get sector numbers no disc has, so the game reads them like any other.
constexpr u32 kModSectors = 0x01000000;
struct ModDisc { u32 lba, size; std::filesystem::path path; };
std::vector<ModDisc> g_mod_disc;
// The game walks the disc's index by itself, so entries of replaced files are changed as they are read.
struct IndexChange { u32 sector, offset, lba, size; };
std::vector<IndexChange> g_index_changes;
bool mod_entry(const std::string& name, u32& lba, u32& size) {
    const std::filesystem::path* p = mods_file(name);
    if (!p) return false;
    for (auto& m : g_mod_disc) if (m.path == *p) { lba = m.lba; size = m.size; return true; }
    std::error_code e;
    const auto n = std::filesystem::file_size(*p, e);
    if (e || n > 512u << 20) { printf("mod: %s cannot be used\n", name.c_str()); return false; }
    lba = g_mod_disc.empty() ? kModSectors : g_mod_disc.back().lba + g_mod_disc.back().size / kUser + 2;
    size = (u32)n;
    g_mod_disc.push_back({lba, size, *p});
    return true;
}
bool read_sectors(u32 lba, u32 count, u8* out) {
    if (lba >= kModSectors) {
        for (auto& m : g_mod_disc) if (lba >= m.lba && lba - m.lba <= m.size / kUser) {
            memset(out, 0, size_t(count) * kUser);
            FILE* f = _wfopen(m.path.c_str(), L"rb");
            if (!f) return false;
            bool ok = !_fseeki64(f, s64(lba - m.lba) * kUser, SEEK_SET);
            if (ok) { size_t got = fread(out, 1, size_t(count) * kUser, f); (void)got; ok = !ferror(f); }
            fclose(f);
            return ok;
        }
        return false;
    }
    std::vector<u8> raw(size_t(count) * kRaw);
    if (_fseeki64(g_disc, s64(lba) * kRaw, SEEK_SET)) return false;
    if (fread(raw.data(), kRaw, count, g_disc) != count) return false;
    for (u32 i = 0; i < count; i++) memcpy(out + size_t(i) * kUser, &raw[size_t(i) * kRaw + kHeader], kUser);
    for (auto& p : g_index_changes) if (p.sector >= lba && p.sector < lba + count) {
        u8* at = out + size_t(p.sector - lba) * kUser + p.offset;       // an entry of the disc's index
        const u32 v[4] = {p.lba, __builtin_bswap32(p.lba), p.size, __builtin_bswap32(p.size)};
        memcpy(at + 2, v, 16);
    }
    return true;
}
u32 le32(const u8* p) { u32 v; memcpy(&v, p, 4); return v; }

struct Entry { u32 lba, size; std::string name; u32 sector = 0, offset = 0; };    // the last two: where the index has it
bool find_file(std::string path, Entry& out, bool with_mods = true) {
    if (auto p = path.find(':'); p != std::string::npos) path.erase(0, p + 1);
    if (auto p = path.find(';'); p != std::string::npos) path.erase(p);
    std::vector<std::string> parts(1);
    for (char ch : path) {
        if (ch == '\\' || ch == '/') { if (!parts.back().empty()) parts.emplace_back(); }
        else parts.back() += (char)toupper((u8)ch);
    }
    if (parts.back().empty()) return false;
    std::string whole;
    for (auto& p : parts) whole += (whole.empty() ? "" : "/") + p;
    if (with_mods && mod_entry(whole, out.lba, out.size)) { out.name = parts.back() + ";1"; return true; }
    u8 pvd[kUser];
    if (!read_sectors(16, 1, pvd)) return false;
    u32 lba = le32(pvd + 156 + 2), size = le32(pvd + 156 + 10);
    for (size_t i = 0; i < parts.size(); i++) {
        std::vector<u8> dir((size + kUser - 1) / kUser * size_t(kUser));
        const u32 lba_of_dir = lba;
        if (dir.empty() || !read_sectors(lba, (u32)(dir.size() / kUser), dir.data())) return false;
        bool hit = false;
        for (size_t o = 0; o + 33 < dir.size() && !hit;) {
            u8 n = dir[o];
            if (!n) { o = (o / kUser + 1) * kUser; continue; }
            if (n < 34 || o + n > dir.size() || 33u + dir[o + 32] > n) return false;
            std::string id((char*)&dir[o + 33], dir[o + 32]), bare = id.substr(0, id.find(';'));
            if (bare == parts[i] && !!(dir[o + 25] & 2) == (i + 1 < parts.size())) {
                lba = le32(&dir[o + 2]); size = le32(&dir[o + 10]); out.name = id; out.sector = lba_of_dir + (u32)(o / kUser); out.offset = (u32)(o % kUser); hit = true;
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

bool services_open_disc(const std::filesystem::path& path) {
    g_disc = _wfopen(path.c_str(), L"rb");
    if (!g_disc) return false;
    for (auto& name : mods_files()) {
        Entry e{};
        if (!find_file(name, e, false)) { printf("mod: %s is not on the disc; the game only sees it if it asks by name\n", name.c_str()); continue; }
        IndexChange c{e.sector, e.offset, 0, 0};
        if (mod_entry(name, c.lba, c.size)) g_index_changes.push_back(c);
    }
    return true;
}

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
        g_menu = map.starts_with("MAP1");
        g_flat_map = g_menu || map.starts_with("CREDITS");
    }
    if (g_on_text) g_on_text(o);
    printf("game: %s%s", o.c_str(), o.empty() || o.back() != '\n' ? "\n" : "");
    ret(c, (s64)o.size());
}
// The C library takes a kilobyte for its output when it prints for the first time. Nobody reads it here, but without it
// everything the game loads later would lie 0x410 lower than on the console, where RetroAchievements looks for it.
void hle_libc_printf(Ctx& c) {
    constexpr u32 kMalloc = 0x123e00, kState = 0x3303fc;
    static bool first = true;
    if (first) {
        first = false;
        const Ctx keep = c;
        c.r[4].sd[0] = (s32)rd<u32>(kState); c.r[5].sd[0] = 0x400;
        rt_dispatch(c, kMalloc);
        c = keep;
    }
    hle_printf(c);
}
static u64 g_pictures;                          // drawn so far
void hle_list_ready(Ctx&) { g_pictures++; camera_picture(); gfx_list_ready(); }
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
// Scenes ask a figure to get into a pose with the movement that leads to it, also when it holds that pose already: the
// first enemy of the game aims, stands up for a quarter of a second and aims again. There the movement is left out. In a
// fight it stays, since it tells the player that a shot is coming. Only for whoever can fight, and not in the films of
// figures: the script of Zondag's entrance waits for such a movement to end, and without it the film is over at once.
void hle_new_action(Ctx& c) {                   // (object in the scene, state wanted): animation at +50, state that follows by itself at +64
    static const bool tell = getenv("PK_POSES");
    static std::map<u32, u32> left_out;         // figures for whom it was, and the state asked for: scripts ask again in every picture, also after the scene
    const auto good = [](u32 a) { return a >= 0x100000 && a < RAM_SIZE - 256 && !(a & 3); };
    const u32 who = c.r[4].uw[0], wanted = c.r[5].uw[0];
    if (who == 0xCA4A18) return;                // the hero himself: how he runs into a level decides where he stands afterwards
    const auto it = left_out.find(who);
    const bool again = it != left_out.end() && it->second == wanted;
    if (it != left_out.end() && !again) left_out.erase(it);
    static const bool off = getenv("PK_AS_WRITTEN");       // tests: scenes exactly as they are written
    if (off || (!tell && !again && !camera_scene())) return;
    if (c.r[31].uw[0] != 0x2474cc || camera_film()) return;     // asked for by Proc_ChangeAction
    if (!good(who) || rd<u32>(who) != 2 || !good(wanted) || !good(rd<u32>(who + 4)) || !good(rd<u32>(rd<u32>(who + 4))) || !good(rd<u32>(rd<u32>(who + 4) + 4)) || rd<u8>(rd<u32>(rd<u32>(who + 4) + 4) + 0x1d) < 5) return;
    const u32 now = rd<u32>(rd<u32>(rd<u32>(who + 4)) + 4), after = rd<u32>(wanted + 0x64);
    if (!good(now) || !good(after) || now == wanted || after == wanted || rd<u32>(now + 0x50) != rd<u32>(after + 0x50) || rd<u32>(wanted + 0x50) == rd<u32>(after + 0x50)) return;
    if (tell && !again) printf("pose: '%s' asked for '%s' and '%s' at %llu, %s\n", rt_guest_string(now, 40).c_str(), rt_guest_string(wanted, 40).c_str(), rt_guest_string(after, 40).c_str(), (unsigned long long)kernel_vblanks(), camera_scene() ? "in a scene" : "in play");
    if (!again && !camera_scene()) return;
    left_out[who] = wanted;
    c.r[5].sd[0] = (s32)after;
}
// Each object has a distance beyond which the engine stops it, to save time, and many have one beyond which it is not even
// drawn: green coins fade 25 units from the camera and are gone at 30. The setting stretches both, since a coin swells and
// shrinks as it moves, and one kept moving at the edge went in and out of view. The scenery has no such limits. Whatever can
// fight (more hit points than the few every thing has) keeps its distances, or enemies would wake earlier than their level
// intends.
static float g_distance = 1;                    // times the game's own; 0: no limit
struct Beyond { u64 picture; float by; };        // awake although the console would have stopped it: by how much
static std::map<u32, Beyond> g_beyond;          // by standard data
void world_distance(float times) { g_distance = times; }
void hle_far_limit(Ctx& c) {                    // (the object's standard data) -> limit; also asked by scripts, who get their own number
    constexpr u32 kTooFar = 0x1ab978;           // the place that compares it
    const u32 a = c.r[4].uw[0], limit = rd<u8>(a + 0x37);
    const bool mine = c.r[31].uw[0] == kTooFar && rd<u8>(a + 0x1d) < 5;
    c.r[2].sd[0] = !mine ? (s32)limit : g_distance > 0 ? (s32)((float)limit * g_distance) : 1 << 20;
    if (!mine || g_distance == 1) return;
    const u32 sp = c.r[29].uw[0];               // the caller's: how far apart they are along each axis. It asks for each camera or hero in turn
    const float by = rd<float>(sp + 0x64) + rd<float>(sp + 0x68) + rd<float>(sp + 0x6c) - (float)limit;
    Beyond& b = g_beyond[a];
    b = {g_pictures, b.picture == g_pictures ? std::min(b.by, by) : by};
}
static float beyond(u32 object) {               // by how much an object is farther than what the console keeps moving; 0 if it is not
    const auto b = g_beyond.find(rd<u32>(rd<u32>(object + 4) + 4));
    return b != g_beyond.end() && g_pictures - b->second.picture < 3 ? std::max(b->second.by, 0.0f) : 0;
}
static void drawn_until(Ctx& c, u32 at, u32 asked_from) {       // (object) -> distance; scripts get the game's own
    const u32 data = rd<u32>(rd<u32>(c.r[4].uw[0] + 4) + 4), limit = data ? rd<u8>(data + at) : at == 0x2a ? 70 : 80;
    const bool mine = data && c.r[31].uw[0] == asked_from && rd<u8>(data + 0x1d) < 5;
    c.r[2].sd[0] = !mine ? (s32)limit : (s32)((float)limit * (g_distance > 0 ? g_distance : 1000));
}
void hle_shown_until(Ctx& c) { drawn_until(c, 0x2b, 0x135d84); }
void hle_fades_from(Ctx& c) { drawn_until(c, 0x2a, 0x135dbc); }
bool hle_shadow_refused(Ctx& c) { return g_distance != 1 && rd<u32>(c.r[5].uw[0]) == 2 && beyond(c.r[5].uw[0]) > 0; }
// Glows, trails, sparks and shots share 500 places in the engine, and a green coin keeps fifty of them busy. Things that
// are awake only because of the greater distance get theirs last, the nearest first, while few others need any; the rest
// move without them, as those beyond the console's distance never had any.
bool hle_effect_refused(Ctx& c) {
    constexpr u32 kFromScript = 0x2495d4, kMakers = 7;
    static u64 picture;
    static std::map<u32, float> makers;         // who made effects in this picture, and by how much too far away
    static std::set<u32> chosen;
    if (g_distance == 1 || c.r[31].uw[0] != kFromScript) return false;
    if (picture != g_pictures) {
        std::vector<std::pair<float, u32>> away;
        for (auto& [who, by] : makers) if (by > 0) away.push_back({chosen.count(who) ? by * 0.8f : by, who});      // who has them keeps them, unless clearly farther
        const size_t close = makers.size() - away.size(), room = close < kMakers ? kMakers - close : 0;
        std::sort(away.begin(), away.end());
        chosen.clear();
        for (size_t i = 0; i < std::min(room, away.size()); i++) chosen.insert(away[i].second);
        makers.clear();
        picture = g_pictures;
    }
    const u32 who = rd<u32>(c.r[28].uw[0] - 0x71a8);
    const float by = beyond(who);
    makers[who] = by;
    return by > 0 && !chosen.count(who);
}
void hle_frustum(Ctx& c) {
    const float wide = g_flat_map ? 1 : render_widening(), margin = render_margin();
    c.f[12].f *= wide * (1 + margin); c.f[13].f *= wide * (1 + margin);
    c.f[14].f *= 1 + margin; c.f[15].f *= 1 + margin;
    scene_view(wide, margin);
}
