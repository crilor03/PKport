// Native replacements for the device services the game reaches through RPC.
#include "runtime.h"

#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace {
FILE* g_disc;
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
        printf("disc: read lba %u, %u sectors -> 0x%x\n", lba, n, buf);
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

bool services_open_disc(const char* path) { return (g_disc = fopen(path, "rb")) != nullptr; }

void hle_ok(Ctx& c) { ret(c, 0); }
void hle_one(Ctx& c) { ret(c, 1); }
void hle_load_module(Ctx& c) {
    printf("module: '%s' is provided natively\n", guest_str(arg(c, 0)).c_str());
    static s32 id = 10;
    ret(c, ++id);
}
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
                                    : serve_disc(sid, fno, send, recv, rsize);
    if (!done) {
        printf("rpc: service 0x%x function 0x%x send %u bytes, expects %u\n", sid, fno, ssize, rsize);
        rt_stop("device service not implemented", sid, fno);
    }
    complete(c, fn, param);
    ret(c, 0);
}
