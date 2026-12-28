#include "core.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace pk {
std::string utf8(const fs::path& p) { auto u = p.u8string(); return {u.begin(), u.end()}; }
fs::path path_of(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

static std::string narrow(const wchar_t* w) {
    std::string s((size_t)std::max(1, WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), (int)s.size(), nullptr, nullptr);
    s.pop_back();
    return s;
}
std::vector<std::string> arguments() {
    std::vector<std::string> out;
    int n = 0;
    if (wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n)) {
        for (int i = 0; i < n; i++) out.push_back(narrow(w[i]));
        LocalFree(w);
    }
    if (out.empty()) out.push_back("");
    return out;
}
fs::path program_file() {
    std::wstring w(32768, 0);
    w.resize(GetModuleFileNameW(nullptr, w.data(), (DWORD)w.size()));
    return w;
}

bool read_text(const fs::path& p, std::string& out) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return false;
    out.clear();
    char b[65536];
    for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) out.append(b, n);
    bool ok = !ferror(f);
    fclose(f);
    if (out.starts_with("\xEF\xBB\xBF")) out.erase(0, 3);
    return ok;
}
bool write_text(const fs::path& p, const std::string& text) {
    std::error_code e;
    fs::create_directories(p.parent_path(), e);
    fs::path t = p;
    t += ".new";
    FILE* f = _wfopen(t.c_str(), L"wb");
    if (!f) return false;
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = !fclose(f) && ok;
    return ok && MoveFileExW(t.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

std::string sha256(const fs::path& p) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return "";
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    std::string out;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 && BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) >= 0) {
        std::vector<unsigned char> b(1 << 20);
        for (size_t n; (n = fread(b.data(), 1, b.size(), f)) > 0;) BCryptHashData(h, b.data(), (ULONG)n, 0);
        unsigned char d[32];
        if (!ferror(f) && BCryptFinishHash(h, d, 32, 0) >= 0) for (unsigned char c : d) { char t[3]; snprintf(t, 3, "%02x", c); out += t; }
    }
    if (h) BCryptDestroyHash(h);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    fclose(f);
    return out;
}

std::string local_time(fs::file_time_type t) {
    time_t c = (time_t)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::file_clock::to_sys(t).time_since_epoch()).count();
    tm d{};
    if (localtime_s(&d, &c)) return "";
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%d %H:%M", &d);
    return b;
}

int run_hidden(const std::vector<std::string>& command, const fs::path& folder, std::string* output) {
    std::wstring line;
    for (auto& a : command) {                       // quoting rules of the C runtime
        std::wstring w = path_of(a).native();
        if (!line.empty()) line += L' ';
        line += L'"';
        size_t slashes = 0;
        for (wchar_t c : w) {
            if (c == L'\\') { slashes++; continue; }
            line.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
            slashes = 0;
            line += c;
        }
        line.append(slashes * 2, L'\\');
        line += L'"';
    }
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE r = nullptr, w = nullptr;
    if (!CreatePipe(&r, &w, &sa, 0)) return -1;
    SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = w;
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, folder.empty() ? nullptr : folder.c_str(), &si, &pi);
    CloseHandle(w);
    DWORD code = (DWORD)-1;
    if (ok) {
        char b[4096];
        for (DWORD n; ReadFile(r, b, sizeof b, &n, nullptr) && n;) if (output) output->append(b, n);
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    CloseHandle(r);
    return (int)code;
}

bool italian(const std::string& l) {
    return l == "it" || (l != "en" && (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ITALIAN || PRIMARYLANGID(GetUserDefaultLangID()) == LANG_ITALIAN));
}

fs::path find_root(const fs::path& program) {
    std::error_code e;
    fs::path at = fs::absolute(program, e).parent_path();
    for (fs::path p = at; p.has_relative_path(); p = p.parent_path())
        if (fs::is_directory(p / "config", e) && fs::is_directory(p / "mods", e) && fs::is_directory(p / "saves", e)) return p;
    return at;
}

// --- JSON ----------------------------------------------------------------------
const Json& Json::operator[](const std::string& key) const {
    static const Json none;
    for (auto& [k, v] : o) if (k == key) return v;
    return none;
}
void Json::set(const std::string& key, Json v) {
    type = Object;
    for (auto& [k, old] : o) if (k == key) { old = std::move(v); return; }
    o.emplace_back(key, std::move(v));
}
namespace {
struct Reader {
    const char *p, *end, *start;
    std::string error;
    bool fail(const char* what) {
        if (error.empty()) error = "line " + std::to_string(1 + std::count(start, std::min(p, end), '\n')) + ": " + what;
        return false;
    }
    void space() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++; }
    bool word(const char* w) { size_t n = strlen(w); if ((size_t)(end - p) < n || memcmp(p, w, n)) return fail("unexpected text"); p += n; return true; }
    static void put(std::string& s, unsigned c) {
        if (c < 0x80) s += (char)c;
        else if (c < 0x800) { s += (char)(0xc0 | c >> 6); s += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { s += (char)(0xe0 | c >> 12); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
        else { s += (char)(0xf0 | c >> 18); s += (char)(0x80 | (c >> 12 & 63)); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
    }
    bool hex(unsigned& v) {
        v = 0;
        for (int i = 0; i < 4; i++, p++) {
            if (p >= end || !isxdigit((unsigned char)*p)) return fail("bad \\u sequence");
            v = v * 16 + (unsigned)(*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10);
        }
        return true;
    }
    bool string(std::string& s) {
        for (p++; p < end && *p != '"';) {
            if ((unsigned char)*p < 32) return fail("line break inside a text");
            if (*p != '\\') { s += *p++; continue; }
            if (++p >= end) break;
            char c = *p++;
            switch (c) {
            case 'n': s += '\n'; break;
            case 't': s += '\t'; break;
            case 'r': case 'b': case 'f': break;
            case '"': case '\\': case '/': s += c; break;
            case 'u': {
                unsigned v, low;
                if (!hex(v)) return false;
                if (v >= 0xd800 && v < 0xdc00 && end - p > 6 && p[0] == '\\' && p[1] == 'u') { p += 2; if (!hex(low)) return false; v = 0x10000 + ((v & 0x3ff) << 10) + (low & 0x3ff); }
                put(s, v);
                break;
            }
            default: return fail("unknown \\ sequence");
            }
        }
        if (p >= end) return fail("text without a closing quote");
        p++;
        return true;
    }
    bool value(Json& v, int depth) {
        if (depth > 40) return fail("nested too deeply");
        space();
        if (p >= end) return fail("the file ends too early");
        if (*p == '"') { v.type = Json::String; return string(v.s); }
        if (*p == '{' || *p == '[') {
            const bool object = *p++ == '{';
            const char close = object ? '}' : ']';
            v.type = object ? Json::Object : Json::Array;
            for (space(); p < end && *p != close;) {
                std::string key;
                if (object) {
                    if (*p != '"') return fail("a name in quotes was expected");
                    if (!string(key)) return false;
                    space();
                    if (p >= end || *p++ != ':') return fail("':' was expected");
                }
                Json item;
                if (!value(item, depth + 1)) return false;
                if (object) v.set(key, std::move(item)); else v.a.push_back(std::move(item));
                space();
                if (p < end && *p == ',') { p++; space(); if (p < end && *p == close) return fail("nothing follows the last comma"); }
                else if (p >= end || *p != close) return fail("',' was expected");
            }
            if (p >= end) return fail("the file ends too early");
            p++;
            return true;
        }
        if (*p == 't') { v = Json(true); return word("true"); }
        if (*p == 'f') { v = Json(false); return word("false"); }
        if (*p == 'n') return word("null");
        std::string t;
        while (p < end && (isdigit((unsigned char)*p) || strchr("+-.eE", *p))) t += *p++;
        char* stop;
        v = Json(strtod(t.c_str(), &stop));
        return (!t.empty() && !*stop) || fail("unexpected text");
    }
};
void quote(std::string& o, const std::string& s) {
    o += '"';
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else if ((unsigned char)c < 32) { char t[8]; snprintf(t, sizeof t, "\\u%04x", c); o += t; }
        else o += c;
    }
    o += '"';
}
}
bool Json::parse(const std::string& text, Json& out, std::string& error) {
    Reader r{text.data(), text.data() + text.size(), text.data(), {}};
    out = {};
    bool ok = r.value(out, 0);
    r.space();
    if (ok && r.p != r.end) ok = r.fail("text after the end");
    error = r.error;
    return ok;
}
std::string Json::dump(int in) const {
    std::string s, pad(size_t(in) * 2 + 2, ' ');
    switch (type) {
    case Null: return "null";
    case Bool: return b ? "true" : "false";
    case Number: { char t[40]; snprintf(t, sizeof t, n == std::floor(n) && std::fabs(n) < 1e15 ? "%.0f" : "%.10g", n); return t; }
    case String: quote(s, this->s); return s;
    case Array:
        if (a.empty()) return "[]";
        for (auto& v : a) s += (s.empty() ? "[\n" : ",\n") + pad + v.dump(in + 1);
        return s + "\n" + std::string(size_t(in) * 2, ' ') + "]";
    case Object:
        if (o.empty()) return "{}";
        for (auto& [k, v] : o) { s += (s.empty() ? "{\n" : ",\n") + pad; quote(s, k); s += ": " + v.dump(in + 1); }
        return s + "\n" + std::string(size_t(in) * 2, ' ') + "}";
    }
    return s;
}

// --- status ----------------------------------------------------------------------
void write_status(const fs::path& root, const Status& s) {
    Json j = Json::object();
    j.set("state", s.state); j.set("message", s.message); j.set("map", s.map);
    write_text(root / "logs/status.json", j.dump() + "\n");
}
Status read_status(const fs::path& root) {
    std::string t, e;
    Json j;
    if (!read_text(root / "logs/status.json", t) || !Json::parse(t, j, e)) return {};
    return {j["state"].str(), j["message"].str(), j["map"].str()};
}

// --- settings ----------------------------------------------------------------------
const std::vector<SettingInfo>& Settings::all() {
    static const std::vector<SettingInfo> v = {
        {"aspect_ratio", "auto", "auto follows the window; or 4:3, 16:9, 16:10, up to 32:15"},
        {"frame_rate", "auto", "auto follows the screen; or 60 (as on the console, least delay), 120, 144... up to 1000"},
        {"vsync", "1", ""},
        {"render_scale", "auto", "auto matches the window; or 0.5 to 8 times the console's 640x448 (above the window's size it smooths edges)"},
        {"texture_filter", "original", "original, sharp (clearer at a distance and at an angle) or pixel"},
        {"view_distance", "4", "how far away coins and other things are drawn and keep moving, in times the console's distance; 0 is no limit"},
        {"tv_softness", "0", "1 mixes each line with the next one, as the console does for televisions"},
        {"window_width", "1280", ""}, {"window_height", "720", ""},
        {"fullscreen", "0", "1 fills the screen without a border"},
        {"monitor", "0", "0 is the main screen, then 1, 2..."},
        {"videos", "1", ""},
        {"volume_master", "1", ""}, {"volume_music", "1", ""}, {"volume_effects", "1", ""},
        {"audio_device", "auto", "auto or the name Windows gives the device"},
        {"stick_dead_zone", "0.15", ""}, {"rumble", "1", ""},
        {"controller", "auto", "auto takes the first one; or its name"},
        {"mouse", "1", "1 uses the mouse, to aim while R1 is held and for the free camera: click in the window to use it, Esc frees it"},
        {"mouse_speed", "1", "0.1 to 3"}, {"mouse_invert", "0", "1 turns up and down round"},
        {"mouse_left", "square", "buttons of the mouse: a console button (cross, square, r1...) or none"}, {"mouse_right", "r1", ""}, {"mouse_middle", "circle", ""},
        {"camera", "original", "original follows the level as on the console; free turns with the right stick or the mouse"},
        {"camera_speed", "1", "0.1 to 3, for the free camera"}, {"camera_invert", "0", "1 turns up and down round, for the free camera and the stick"},
        {"button_prompts", "auto", "buttons shown in the game: auto follows what you are using; or xbox, keyboard, console"},
        {"save_card", "memcard1", "folder under saves used as the memory card"},
        {"dump_assets", "0", "1 writes textures and sounds to cache/dump while playing, for making mods"},
        {"achievements", "1", "1 connects to RetroAchievements while playing, if you have logged in from the launcher"},
        {"language", "auto", "language of the launcher: auto, en or it (the game asks for its own)"},
        {"key_up", "Up", "keys"}, {"key_down", "Down", ""}, {"key_left", "Left", ""}, {"key_right", "Right", ""},
        {"key_cross", "Space", ""}, {"key_square", "F", ""}, {"key_circle", "E", ""}, {"key_triangle", "Q", ""},
        {"key_start", "Return", ""}, {"key_select", "Tab", ""}, {"key_l1", "1", ""}, {"key_r1", "Left Shift", ""},
        {"key_l2", "2", ""}, {"key_r2", "3", ""}, {"key_l3", "Z", ""}, {"key_r3", "X", ""},
        {"key_stick_up", "W", ""}, {"key_stick_down", "S", ""}, {"key_stick_left", "A", ""}, {"key_stick_right", "D", ""},
        {"key_look_up", "I", ""}, {"key_look_down", "K", ""}, {"key_look_left", "J", ""}, {"key_look_right", "L", ""},
        {"pad_cross", "a", "controller buttons, by their name on an Xbox controller"}, {"pad_circle", "b", ""}, {"pad_square", "x", ""}, {"pad_triangle", "y", ""},
        {"pad_start", "start", ""}, {"pad_select", "back", ""}, {"pad_l1", "leftshoulder", ""}, {"pad_r1", "rightshoulder", ""},
        {"pad_l2", "lefttrigger", ""}, {"pad_r2", "righttrigger", ""}, {"pad_l3", "leftstick", ""}, {"pad_r3", "rightstick", ""},
        {"pad_up", "dpup", ""}, {"pad_down", "dpdown", ""}, {"pad_left", "dpleft", ""}, {"pad_right", "dpright", ""}};
    return v;
}
namespace {
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
bool split(const std::string& line, std::string& k, std::string& v) {
    std::string t = line.substr(0, line.find('#'));
    size_t eq = t.find('=');
    if (eq == std::string::npos) return false;
    k = trim(t.substr(0, eq)); v = trim(t.substr(eq + 1));
    return !k.empty();
}
}
static const char* const kGone = "sharp_signs";      // a setting of 0.20 only: no complaint about it, and save takes it out
void Settings::reset() { values.clear(); for (auto& i : all()) values[i.key] = i.standard; }
std::string Settings::get(const std::string& key) const { auto it = values.find(key); return it == values.end() ? "" : it->second; }
bool Settings::operator==(const Settings& o) const { return values == o.values; }
bool Settings::load(const fs::path& file) {
    reset();
    problems.clear();
    text.clear();
    if (!read_text(file, text)) return false;
    std::map<std::string, int> seen;
    for (size_t at = 0; at < text.size();) {
        size_t end = std::min(text.find('\n', at), text.size());
        std::string k, v;
        if (split(text.substr(at, end - at), k, v)) {
            if (k == kGone) {}
            else if (!values.count(k)) problems.push_back("unknown entry '" + k + "'");
            else if (!v.empty()) { values[k] = v; seen[k]++; }
        }
        at = end + 1;
    }
    // Files from before there was a wide picture hold the old defaults: 1280x960 at twice the console's size.
    if (!seen.count("aspect_ratio") && get("window_width") == "1280" && get("window_height") == "960" && get("render_scale") == "2") {
        values["window_height"] = "720"; values["render_scale"] = "auto";
    }
    return true;
}
bool Settings::save(const fs::path& file) const {
    std::string out, old = text;
    if (old.empty()) read_text(file, old);
    if (old.empty()) old = "# PK settings. Changes apply the next time the game starts.\n";
    std::map<std::string, int> seen;
    for (size_t at = 0; at < old.size();) {
        size_t end = std::min(old.find('\n', at), old.size());
        std::string line = old.substr(at, end - at), k, v;
        if (split(line, k, v) && k == kGone) {
            const size_t above = out.rfind('\n', out.size() < 2 ? 0 : out.size() - 2), start = above == std::string::npos ? 0 : above + 1;
            if (out.compare(start, 9, "# 1 gives") == 0) out.erase(start);      // its explanation
            at = end + 1;
            continue;
        }
        if (split(line, k, v) && values.count(k)) {
            if (seen[k]++) { at = end + 1; continue; }          // written twice: one is enough
            if (v != values.at(k)) line = k + " = " + values.at(k);
        }
        out += line + "\n";
        at = end + 1;
    }
    for (auto& i : all()) if (!seen.count(i.key)) out += (*i.help ? std::string("# ") + i.help + "\n" : "") + i.key + " = " + values.at(i.key) + "\n";
    std::string now;
    return (read_text(file, now) && now == out) || write_text(file, out);
}
float aspect_of(const std::string& v) {
    float a = 0, b = 0;
    float r = sscanf(v.c_str(), "%f:%f", &a, &b) == 2 && a > 0 && b > 0 ? a / b : (float)atof(v.c_str());
    return r <= 0 ? 0 : std::clamp(r, 4 / 3.0f, 32 / 15.0f);
}
} // namespace pk
