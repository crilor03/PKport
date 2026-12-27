#include "mod_layer.h"

#include "core.h"
#include "image.h"

#include <cstdio>
#include <mutex>
#include <set>

namespace fs = std::filesystem;
namespace {
std::map<std::string, pk::ModFile> g_files;
fs::path g_dump;
std::set<std::string> g_used, g_dumped;
std::mutex g_lock;                              // textures arrive from the drawing thread

std::string name(const char* kind, u64 key) { char t[60]; snprintf(t, sizeof t, "%s/%016llx", kind, (unsigned long long)key); return t; }
const pk::ModFile* find(const std::string& target) {
    std::lock_guard l(g_lock);
    auto it = g_files.find(target);
    if (it == g_files.end()) return nullptr;
    if (g_used.insert(target).second) printf("mod: %s from '%s'\n", target.c_str(), it->second.mod.c_str());
    return &it->second;
}
bool first_dump(const std::string& target) { std::lock_guard l(g_lock); return !g_dump.empty() && g_dumped.insert(target).second; }
}

void mods_open(const fs::path& root, bool dump) {
    pk::Mods mods;
    mods.load(root);
    g_files = mods.resolve();
    for (auto& m : mods.list) {
        if (!m.broken.empty()) printf("mod: '%s' cannot be read: %s\n", m.id.c_str(), m.broken.c_str());
        else if (m.enabled && m.problems.empty()) printf("mod: '%s' %s is on\n", m.id.c_str(), m.version.c_str());
        else if (m.enabled) for (auto& p : m.problems) printf("mod: '%s' is left out: %s\n", m.id.c_str(), p.c_str());
    }
    printf("mods: %zu replacements\n", g_files.size());
    if (!dump) return;
    std::error_code e;
    g_dump = root / "cache/dump";
    for (const char* k : {"textures", "sounds", "music"}) fs::create_directories(g_dump / k, e);
}
const fs::path* mods_file(const std::string& path) { auto f = g_files.empty() ? nullptr : find("files/" + path); return f ? &f->from : nullptr; }
std::vector<std::string> mods_files() {
    std::vector<std::string> out;
    for (auto& [t, f] : g_files) if (t.starts_with("files/")) out.push_back(t.substr(6));
    return out;
}
u64 mods_key(const void* data, size_t n) {
    u64 h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ ((const u8*)data)[i]) * 0x100000001b3ull;
    return h;
}
bool mods_texture(u64 key, u32& w, u32& h, std::vector<u32>& px) {
    if (g_files.empty() && g_dump.empty()) return false;
    const std::string t = name("textures", key);
    if (first_dump(t)) {
        std::vector<u32> out(px.begin(), px.begin() + (long long)w * h);
        bool clear = true;                          // pictures without transparency carry none at all
        for (u32 v : out) clear = clear && v < 0x1000000;
        for (u32& v : out) v = (v & 0xffffff) | (clear ? 255u : std::min(255u, (v >> 24) * 255 / 128)) << 24;
        pk::save_image(g_dump / (t + ".png"), w, h, out.data());
    }
    const pk::ModFile* f = find(t);
    if (!f) return false;
    std::vector<u32> in;
    u32 nw, nh;
    if (!pk::load_image(f->from, nw, nh, in)) { printf("mod: %s cannot be read\n", pk::utf8(f->from).c_str()); return false; }
    for (u32& v : in) v = (v & 0xffffff) | ((v >> 24) * 128 + 127) / 255 << 24;
    w = nw; h = nh; px = std::move(in);
    return true;
}
bool mods_sound(const char* kind, u64 key, u32& rate, std::vector<s16>& stereo) {
    const pk::ModFile* f = g_files.empty() ? nullptr : find(name(kind, key));
    if (!f) return false;
    u32 r;
    std::vector<s16> in;
    if (!pk::load_wav(f->from, r, in)) { printf("mod: %s cannot be read; a WAV file with 8 or 16 bits is needed\n", pk::utf8(f->from).c_str()); return false; }
    rate = r; stereo = std::move(in);
    return true;
}
bool mods_dumping() { return !g_dump.empty(); }
void mods_dump_sound(const char* kind, u64 key, u32 rate, const std::vector<s16>& s) {
    const std::string t = name(kind, key);
    if (first_dump(t)) pk::save_wav(g_dump / (t + ".wav"), rate, s.data(), s.size() / 2);
}
void mods_report() { if (!g_files.empty()) printf("mods: %zu of %zu replacements were used\n", g_used.size(), g_files.size()); }