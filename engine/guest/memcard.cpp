// Native memory card service (RPC 0x80000400). Card 1 is a normal Windows
// folder; card 2 is reported as absent. Message layouts were read from the
// game's own copy of the card library.
#include "runtime.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace {
enum Result { Ok = 0, Changed = -1, NoEntry = -4, Denied = -5, NotEmpty = -6, TooMany = -7, Full = -3, NoCard = -10 };
constexpr u32 kCardKB = 8000;
constexpr int kFiles = 3;                       // the console also allows only a few open files

fs::path g_root;
std::string g_cwd = "/";
bool g_seen;
struct Open { FILE* f = nullptr; bool read = false, write = false; fs::path fresh, final; };
Open g_open[kFiles];

// Card names go straight to the host file system, so only plain names are accepted.
bool safe_name(const std::string& n) {
    if (n.empty() || n.size() > 31 || n.back() == '.' || n.back() == ' ') return false;
    for (unsigned char ch : n) if (ch < 32 || ch > 126 || strchr("<>:\"/\\|?*", ch)) return false;
    std::string b = n.substr(0, n.find('.'));
    for (char& ch : b) ch = (char)toupper((unsigned char)ch);
    if (b == "CON" || b == "PRN" || b == "AUX" || b == "NUL") return false;
    return !(b.size() == 4 && (b.starts_with("COM") || b.starts_with("LPT")));
}

// Splits a card path into clean components. False when it cannot name anything valid.
bool resolve(const std::string& path, std::vector<std::string>& out, bool pattern_last) {
    std::string full = !path.empty() && path[0] == '/' ? path : g_cwd + "/" + path;
    std::vector<std::string> raw(1);
    for (char ch : full) { if (ch == '/') raw.emplace_back(); else raw.back() += ch; }
    std::erase(raw, "");
    for (size_t i = 0; i < raw.size(); i++) {
        if (raw[i] == ".") continue;
        if (raw[i] == "..") { if (!out.empty()) out.pop_back(); continue; }
        if (!safe_name(raw[i]) && !(pattern_last && i + 1 == raw.size())) return false;
        out.push_back(raw[i]);
    }
    return true;
}
fs::path host(const std::vector<std::string>& parts) {
    fs::path p = g_root;
    for (auto& s : parts) p /= s;
    return p;
}
bool wildcard(const char* p, const char* s) {
    if (!*p) return !*s;
    if (*p == '*') return wildcard(p + 1, s) || (*s && wildcard(p, s + 1));
    return *s && (*p == '?' || *p == *s) && wildcard(p + 1, s + 1);
}
u32 used_kb() {
    u32 n = 0;
    std::error_code e;
    for (fs::recursive_directory_iterator it(g_root, e), end; !e && it != end; it.increment(e))
        n += it->is_regular_file(e) ? (u32)((it->file_size(e) + 1023) / 1024) : 2;
    return n;
}
u32 free_kb() { u32 u = used_kb(); return u < kCardKB ? kCardKB - u : 0; }

void put_time(u32 a, const fs::path& p) {
    std::error_code e;
    auto ft = fs::last_write_time(p, e);
    time_t t = e ? time(nullptr) : (time_t)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::file_clock::to_sys(ft).time_since_epoch()).count();
    tm d{};
    localtime_s(&d, &t);
    u8 v[8] = {0, (u8)d.tm_sec, (u8)d.tm_min, (u8)d.tm_hour, (u8)d.tm_mday, (u8)(d.tm_mon + 1)};
    u16 year = (u16)(d.tm_year + 1900);
    memcpy(v + 6, &year, 2);
    for (int i = 0; i < 8; i++) wr<u8>(a + i, v[i]);
}

s32 open_file(const std::string& path, u32 mode) {
    std::vector<std::string> parts;
    if (!resolve(path, parts, false) || parts.empty()) return NoEntry;
    fs::path p = host(parts);
    std::error_code e;
    if (mode & 0x40) {                          // create a folder
        if (fs::exists(p, e) || !fs::is_directory(p.parent_path(), e)) return NoEntry;
        return fs::create_directory(p, e) ? Ok : Denied;
    }
    int slot = 0;
    while (slot < kFiles && g_open[slot].f) slot++;
    if (slot == kFiles) return TooMany;
    bool exists = fs::is_regular_file(p, e), create = mode & 0x200;
    if (fs::is_directory(p, e) || (!exists && !create) || !fs::is_directory(p.parent_path(), e)) return NoEntry;
    // Changes go to a second file that takes the place of the first when the game closes it. If the game
    // stops half way, the save on the card is still the old, whole one.
    const bool changes = create || (mode & 2);
    fs::path fresh = g_root.parent_path() / (".writing-" + g_root.filename().string() + "-" + std::to_string(slot));
    if (changes && !create && !fs::copy_file(p, fresh, fs::copy_options::overwrite_existing, e)) return Denied;
    FILE* f = _wfopen((changes ? fresh : p).c_str(), create ? L"w+b" : changes ? L"r+b" : L"rb");
    if (!f) return Denied;
    g_open[slot] = {f, !!(mode & 1), !!(mode & 2), changes ? fresh : fs::path(), p};
    return slot;
}

s32 list(u32 msg, const std::string& path) {
    static std::vector<std::pair<std::string, fs::path>> found;
    static size_t next;
    u32 mode = rd<u32>(msg + 8), table = rd<u32>(msg + 16);
    s32 max = rd<s32>(msg + 12);
    std::error_code e;
    if (!mode) {
        found.clear();
        next = 0;
        std::vector<std::string> parts;
        if (!resolve(path, parts, true)) return NoEntry;
        std::string pattern = parts.empty() ? "." : parts.back();
        if (!parts.empty()) parts.pop_back();
        fs::path dir = host(parts);
        if (!fs::is_directory(dir, e)) return NoEntry;
        for (const char* n : {".", ".."}) if (wildcard(pattern.c_str(), n)) found.emplace_back(n, dir);
        std::vector<std::pair<std::string, fs::path>> names;
        for (auto& it : fs::directory_iterator(dir, e)) {
            std::u8string u = it.path().filename().u8string();
            std::string n(u.begin(), u.end());
            if (safe_name(n) && wildcard(pattern.c_str(), n.c_str())) names.emplace_back(n, it.path());
        }
        std::sort(names.begin(), names.end());
        found.insert(found.end(), names.begin(), names.end());
    }
    s32 n = 0;
    for (; n < max && next < found.size(); n++, next++) {
        auto& [name, p] = found[next];
        u32 a = table + n * 64;
        bool dir = fs::is_directory(p, e);
        u32 size = dir ? 2 : (u32)fs::file_size(p, e);
        if (dir && name[0] != '.')
            for (auto& x : fs::directory_iterator(p, e)) { (void)x; size++; }
        for (u32 i = 0; i < 64; i += 4) wr<u32>(a + i, 0);
        put_time(a, p); put_time(a + 8, p);
        wr<u32>(a + 16, size);
        wr<u16>(a + 20, dir ? 0x8427 : 0x8497);
        for (size_t i = 0; i < name.size(); i++) wr<u8>(a + 32 + (u32)i, (u8)name[i]);
    }
    return n;
}

s32 write_file(u32 msg) {
    u32 fd = rd<u32>(msg), rest = rd<u32>(msg + 12), head = rd<u32>(msg + 20), buf = rd<u32>(msg + 24);
    if (fd >= kFiles || !g_open[fd].f || !g_open[fd].write) return Denied;
    if (head > 16 || rest > RAM_SIZE) rt_stop("malformed memory card write", head, rest);
    std::vector<u8> d(head + rest);
    for (u32 i = 0; i < head; i++) d[i] = rd<u8>(msg + 32 + i);
    for (u32 i = 0; i < rest; i++) d[head + i] = rd<u8>(buf + i);
    if (d.size() / 1024 > free_kb()) return Full;
    fseek(g_open[fd].f, 0, SEEK_CUR);           // required by C between a read and a write
    if (fwrite(d.data(), 1, d.size(), g_open[fd].f) != d.size() || fflush(g_open[fd].f)) return Full;
    return (s32)d.size();
}
s32 read_file(u32 msg) {
    u32 fd = rd<u32>(msg), size = rd<u32>(msg + 12), buf = rd<u32>(msg + 24), tail = rd<u32>(msg + 28);
    if (fd >= kFiles || !g_open[fd].f || !g_open[fd].read) return Denied;
    if (size > RAM_SIZE) rt_stop("malformed memory card read", fd, size);
    std::vector<u8> d(size);
    fseek(g_open[fd].f, 0, SEEK_CUR);
    size_t n = fread(d.data(), 1, size, g_open[fd].f);
    for (size_t i = 0; i < n; i++) wr<u8>(buf + (u32)i, d[i]);
    for (u32 i = 0; i < 16; i += 4) wr<u32>(tail + i, 0); // no unaligned remainder for the library to copy
    return (s32)n;
}
} // namespace

bool memcard_writing() { for (auto& o : g_open) if (o.f && o.write) return true; return false; }
bool memcard_open_folder(const fs::path& path) {
    std::error_code e;
    fs::create_directories(path, e);
    g_root = fs::absolute(path, e);
    return fs::is_directory(g_root, e);
}

bool memcard_serve(u32 fno, u32 msg, u32 recv, u32 rsize) {
    s32 r = Ok;
    std::error_code e;
    bool by_name = fno == 2 || fno == 12 || fno == 13 || fno == 15;
    u32 port = by_name ? rd<u32>(msg) : rd<u32>(msg + 4);
    bool absent = (by_name || fno == 1 || fno == 16) && (port != 0 || g_root.empty());
    std::string path = by_name ? rt_guest_string(msg + 20, 1023) : "";
    if (by_name) printf("card: function %u port %u '%s' mode 0x%x", fno, port, path.c_str(), rd<u32>(msg + 8));
    switch (fno) {
    case 0xfe:                                  // initialise: result, then versions the library accepts
        if (rsize < 12) return false;
        wr<u32>(recv + 4, 0x20a); wr<u32>(recv + 8, 0x20e);
        g_seen = false;
        break;
    case 1: {                                   // card type, free space, formatted
        u32 out = rd<u32>(msg + 28);
        wr<u32>(out, absent ? 0 : 2);
        wr<u32>(out + 4, absent ? 0 : free_kb());
        wr<u32>(out + 0x90, !absent);
        r = absent ? NoCard : g_seen ? Ok : Changed;
        if (!absent) g_seen = true;
        break;
    }
    case 2: r = absent ? NoCard : open_file(path, rd<u32>(msg + 8)); break;
    case 3: case 10: {
        u32 fd = rd<u32>(msg);
        if (fd >= kFiles || !g_open[fd].f) { r = Denied; break; }
        if (fno == 10) { r = fflush(g_open[fd].f) ? Full : Ok; break; }
        r = fclose(g_open[fd].f) ? Full : Ok;
        if (!g_open[fd].fresh.empty() && r == Ok) { fs::rename(g_open[fd].fresh, g_open[fd].final, e); if (e) r = Denied; }
        g_open[fd] = {};
        break;
    }
    case 4: {
        u32 fd = rd<u32>(msg), whence = rd<u32>(msg + 20);
        if (fd >= kFiles || !g_open[fd].f || whence > 2) { r = Denied; break; }
        r = fseek(g_open[fd].f, rd<s32>(msg + 16), (int)whence) ? Denied : (s32)ftell(g_open[fd].f);
        break;
    }
    case 5: r = read_file(msg); break;
    case 6: r = write_file(msg); break;
    case 12: {                                  // change folder; the old one is returned to the library
        if (absent) { r = NoCard; break; }
        u32 out = rd<u32>(msg + 16);
        for (size_t i = 0; i <= g_cwd.size(); i++) wr<u8>(out + (u32)i, (u8)g_cwd.c_str()[i]);
        std::vector<std::string> parts;
        if (!resolve(path, parts, false) || !fs::is_directory(host(parts), e)) { r = NoEntry; break; }
        g_cwd.clear();
        for (auto& s : parts) g_cwd += "/" + s;
        if (g_cwd.empty()) g_cwd = "/";
        break;
    }
    case 13: r = absent ? NoCard : list(msg, path); break;
    case 15: {
        std::vector<std::string> parts;
        if (absent) { r = NoCard; break; }
        if (!resolve(path, parts, false) || parts.empty() || !fs::exists(host(parts), e)) { r = NoEntry; break; }
        fs::path p = host(parts);
        if (fs::is_directory(p, e) && !fs::is_empty(p, e)) { r = NotEmpty; break; }
        r = fs::remove(p, e) ? Ok : Denied;     // never recursive
        break;
    }
    case 16:                                    // format: refuses rather than erase existing saves
        r = absent ? NoCard : fs::is_empty(g_root, e) ? Ok : Denied;
        break;
    default: return false;
    }
    if (by_name) printf(" -> %d\n", r);
    wr<s32>(recv, r);
    return true;
}
