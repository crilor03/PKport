// Mods: folders under mods/ with a mod.json. Format in docs/MODDING_GUIDE.md.
#include "core.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <set>

namespace pk {
namespace {
// What a mod can hold. Everything else in the folder is ignored.
const char* const kKinds[] = {"files", "textures", "sounds", "music"};

bool good_id(const std::string& s) {
    if (s.empty() || s.size() > 40) return false;
    for (char c : s) if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '-' && c != '_') return false;
    return s[0] != '-' && s[0] != '_';
}
bool good_version(const std::string& s) {
    if (s.empty() || s.size() > 24) return false;
    for (char c : s) if (!isdigit((unsigned char)c) && c != '.') return false;
    return isdigit((unsigned char)s[0]) && isdigit((unsigned char)s.back());
}
// A sub-folder inside the mod: plain names only.
bool good_folder(const std::string& s) {
    if (s.empty() || s.size() > 100 || s.find("..") != std::string::npos) return false;
    for (char c : s) if ((unsigned char)c < 32 || strchr("<>:\"\\|?*", c)) return false;
    return s[0] != '/' && s.back() != '/';
}
std::string upper(std::string s) { for (char& c : s) c = (char)toupper((unsigned char)c); return s; }
std::string lower(std::string s) { for (char& c : s) c = (char)tolower((unsigned char)c); return s; }

void collect(const Mod& m, const fs::path& base, std::map<std::string, ModFile>& out) {
    std::error_code e;
    for (const char* kind : kKinds) {
        const fs::path dir = base / kind;
        if (!fs::is_directory(dir, e)) continue;
        for (fs::recursive_directory_iterator it(dir, e), end; !e && it != end; it.increment(e)) {
            if (it->is_symlink(e) || !it->is_regular_file(e)) continue;
            std::string rel = utf8(it->path().lexically_relative(dir)), target;
            std::replace(rel.begin(), rel.end(), '\\', '/');
            if (!strcmp(kind, "files")) target = "files/" + upper(rel);         // as on the disc
            else target = std::string(kind) + "/" + lower(utf8(it->path().stem()));   // sub-folders are free
            out[target] = {target, it->path(), m.id};
        }
    }
}
std::map<std::string, ModFile> contents(const Mod& m) {
    std::map<std::string, ModFile> out;
    collect(m, m.folder, out);
    for (auto& o : m.options) for (auto& c : o.choices) if (c.id == m.option(o) && !c.folder.empty()) collect(m, m.folder / path_of(c.folder), out);
    return out;
}
}

std::string Mod::option(const ModOption& o) const {
    auto it = chosen.find(o.id);
    if (it != chosen.end()) for (auto& c : o.choices) if (c.id == it->second) return c.id;
    return o.standard;
}

int compare_versions(const std::string& a, const std::string& b) {
    const char *p = a.c_str(), *q = b.c_str();
    while (*p || *q) {
        char *pe = const_cast<char*>(p), *qe = const_cast<char*>(q);
        unsigned long x = *p ? strtoul(p, &pe, 10) : 0, y = *q ? strtoul(q, &qe, 10) : 0;
        if (x != y) return x < y ? -1 : 1;
        if (pe == p && *p) pe++;
        if (qe == q && *q) qe++;
        p = *pe == '.' ? pe + 1 : pe; q = *qe == '.' ? qe + 1 : qe;
    }
    return 0;
}

bool read_mod(const fs::path& folder, Mod& m) {
    m = {};
    m.folder = folder;
    m.id = m.name = utf8(folder.filename());
    std::string text, error;
    Json j;
    auto broken = [&](const std::string& why) { m.broken = why; return false; };
    if (!read_text(folder / "mod.json", text)) return broken("mod.json is missing");
    if (!Json::parse(text, j, error)) return broken("mod.json, " + error);
    if (j.type != Json::Object) return broken("mod.json does not hold an object");
    if (!good_id(j["id"].str())) return broken("mod.json: \"id\" must be 1-40 small letters, digits, - or _");
    m.id = j["id"].str();
    m.name = j["name"].str(m.id);
    if (!good_version(j["version"].str())) return broken("mod.json: \"version\" must be numbers with dots, as in \"1.0\"");
    m.version = j["version"].str();
    m.author = j["author"].str(); m.description = j["description"].str();
    m.engine = j["engine"].str(); m.game = j["game"].str();
    if (!m.engine.empty() && !good_version(m.engine)) return broken("mod.json: \"engine\" must be a version");
    for (auto& d : j["dependencies"].a) {
        ModNeed n{d.type == Json::String ? d.s : d["id"].str(), d["version"].str()};
        if (!good_id(n.id) || (!n.version.empty() && !good_version(n.version))) return broken("mod.json: a dependency is not valid");
        m.needs.push_back(n);
    }
    for (auto& c : j["conflicts"].a) if (good_id(c.str())) m.clashes.push_back(c.s); else return broken("mod.json: a conflict is not valid");
    for (auto& o : j["options"].a) {
        ModOption q{o["id"].str(), o["name"].str(o["id"].str()), "", {}};
        if (!good_id(q.id)) return broken("mod.json: an option has no valid \"id\"");
        for (auto& c : o["choices"].a) {
            ModChoice x{c["id"].str(), c["name"].str(c["id"].str()), c["folder"].str()};
            if (!good_id(x.id) || (!x.folder.empty() && !good_folder(x.folder))) return broken("mod.json: option '" + q.id + "' has a choice that is not valid");
            q.choices.push_back(x);
        }
        if (q.choices.size() < 2) return broken("mod.json: option '" + q.id + "' needs at least two choices");
        q.standard = q.choices[0].id;
        for (auto& c : q.choices) if (c.id == o["default"].str()) q.standard = c.id;
        m.options.push_back(q);
    }
    return true;
}

void Mods::load(const fs::path& r) {
    root = r;
    list.clear();
    std::error_code e;
    std::map<std::string, Mod> found;
    std::vector<std::string> names;
    for (auto& it : fs::directory_iterator(root / "mods", e)) {
        std::string n = utf8(it.path().filename());
        if (!it.is_directory(e) || n[0] == '.') continue;
        Mod m;
        read_mod(it.path(), m);
        if (m.broken.empty() && found.count(m.id)) { m.broken = "another folder has the same id: " + utf8(found[m.id].folder.filename()); m.id += "/" + n; }
        names.push_back(m.id);
        found[m.id] = m;
    }
    std::sort(names.begin(), names.end());
    std::string text, error;
    Json j;
    if (read_text(root / "config/mods.json", text)) Json::parse(text, j, error);
    for (auto& s : j["mods"].a) {
        auto it = found.find(s["id"].str());
        if (it == found.end()) continue;
        it->second.enabled = s["enabled"].b && it->second.broken.empty();
        for (auto& [k, v] : s["options"].o) it->second.chosen[k] = v.str();
        list.push_back(it->second);
        found.erase(it);
    }
    for (auto& n : names) if (auto it = found.find(n); it != found.end()) list.push_back(it->second);     // new ones: off, at the end
    check();
}
bool Mods::save() const {
    Json all = Json::array(), j = Json::object();
    for (auto& m : list) {
        Json s = Json::object(), o = Json::object();
        s.set("id", m.id); s.set("enabled", m.enabled);
        for (auto& [k, v] : m.chosen) o.set(k, v);
        if (!m.chosen.empty()) s.set("options", o);
        all.a.push_back(s);
    }
    j.set("mods", all);
    return write_text(root / "config/mods.json", j.dump() + "\n");
}

void Mods::check() {
    auto index = [&](const std::string& id) { for (size_t i = 0; i < list.size(); i++) if (list[i].id == id && list[i].broken.empty()) return (int)i; return -1; };
    for (size_t i = 0; i < list.size(); i++) {
        Mod& m = list[i];
        m.problems.clear();
        if (!m.broken.empty()) continue;
        if (!m.game.empty() && m.game != kGameVersion) m.problems.push_back("made for another version of the game (" + m.game + ")");
        if (!m.engine.empty() && compare_versions(m.engine, kEngineVersion) > 0) m.problems.push_back("needs version " + m.engine + " of this port or later");
        for (auto& n : m.needs) {
            int d = index(n.id);
            if (d < 0) m.problems.push_back("needs the mod '" + n.id + "', which is not installed");
            else if (!list[(size_t)d].enabled) m.problems.push_back("needs the mod '" + list[(size_t)d].name + "', which is off");
            else if (!n.version.empty() && compare_versions(list[(size_t)d].version, n.version) < 0) m.problems.push_back("needs version " + n.version + " of '" + list[(size_t)d].name + "' or later");
            else if ((size_t)d < i) m.problems.push_back("must be above '" + list[(size_t)d].name + "', which it builds on");
        }
        for (size_t k = 0; k < list.size(); k++) {
            if (k == i || !list[k].enabled || !m.enabled) continue;
            auto names = [](const Mod& a, const Mod& b) { return std::find(a.clashes.begin(), a.clashes.end(), b.id) != a.clashes.end(); };
            if (names(m, list[k]) || names(list[k], m)) m.problems.push_back("cannot be used together with '" + list[k].name + "'");
        }
    }
    // A mod built on one that is left out is left out too.
    for (bool again = true; again;) {
        again = false;
        for (Mod& m : list) {
            if (!m.enabled || !m.problems.empty()) continue;
            for (auto& n : m.needs) if (int d = index(n.id); d >= 0 && !list[(size_t)d].problems.empty()) {
                m.problems.push_back("'" + list[(size_t)d].name + "', which it needs, has a problem");
                again = true;
                break;
            }
        }
    }
}
void Mods::move(size_t from, size_t to) {
    if (from >= list.size() || to >= list.size() || from == to) return;
    Mod m = std::move(list[from]);
    list.erase(list.begin() + (long long)from);
    list.insert(list.begin() + (long long)to, std::move(m));
    check();
}
void Mods::enable(size_t i, bool on) {
    if (i >= list.size() || !list[i].broken.empty()) return;
    list[i].enabled = on;
    if (on) {
        size_t top = i;
        for (auto& n : list[i].needs) for (size_t k = 0; k < i; k++) if (list[k].id == n.id) top = std::min(top, k);
        if (top != i) move(i, top);
    }
    check();
}

std::map<std::string, ModFile> Mods::resolve() const {
    std::map<std::string, ModFile> out;
    for (size_t i = list.size(); i-- > 0;)
        if (list[i].enabled && list[i].broken.empty() && list[i].problems.empty())
            for (auto& [t, f] : contents(list[i])) out[t] = f;
    return out;
}
std::map<std::string, std::vector<std::string>> Mods::overlaps() const {
    std::map<std::string, std::vector<std::string>> all;
    for (auto& m : list) if (m.enabled && m.broken.empty()) for (auto& [t, f] : contents(m)) all[t].push_back(m.name);
    std::erase_if(all, [](auto& e) { return e.second.size() < 2; });
    return all;
}

Mods::Install Mods::install(const fs::path& source, bool replace, std::string& message) {
    std::error_code e;
    const fs::path work = root / "mods" / (".incoming-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto finish = [&](Install r, const std::string& text) { fs::remove_all(work, e); message = text; return r; };
    if (!fs::create_directories(work, e)) return finish(Install::Failed, "the mods folder cannot be written");
    if (fs::is_directory(source, e)) {
        fs::copy(source, work, fs::copy_options::recursive | fs::copy_options::skip_symlinks, e);
        if (e) return finish(Install::Failed, "the folder could not be copied");
    } else {
        // Windows' own tar reads zip files; it refuses names that would leave the folder.
        std::string said, windows = getenv("SystemRoot") ? getenv("SystemRoot") : "C:\\Windows";
        if (lower(utf8(source.extension())) != ".zip" || !fs::is_regular_file(source, e)) return finish(Install::Failed, "choose a .zip file or the folder of a mod");
        if (run_hidden({windows + "\\System32\\tar.exe", "-xf", utf8(source), "-C", utf8(work)}, work, &said)) return finish(Install::Failed, "the .zip file could not be opened");
    }
    fs::path base = work;                           // the mod itself, or one folder that holds it
    if (!fs::exists(base / "mod.json", e)) {
        std::vector<fs::path> inside;
        for (auto& it : fs::directory_iterator(work, e)) inside.push_back(it.path());
        if (inside.size() == 1 && fs::exists(inside[0] / "mod.json", e)) base = inside[0];
    }
    for (fs::recursive_directory_iterator it(base, e), end; !e && it != end; it.increment(e))
        if (it->is_symlink(e)) return finish(Install::Failed, "the mod contains links to other places");
    Mod m;
    if (!read_mod(base, m)) return finish(Install::Failed, m.broken);
    m.folder = base;
    std::map<std::string, ModFile> any = contents(m);
    for (auto& o : m.options) for (auto& c : o.choices) if (!c.folder.empty()) collect(m, base / path_of(c.folder), any);
    if (any.empty()) return finish(Install::Failed, "the mod has no files, textures, sounds or music");
    fs::path target = root / "mods" / path_of(m.id);
    std::string old;
    for (auto& x : list) if (x.id == m.id) { target = x.folder; old = x.version; }
    if (fs::exists(target, e)) {
        if (!replace) return finish(Install::Exists, "'" + m.name + "' is already installed (" + (old.empty() ? "?" : old) + "). Replace it with version " + m.version + "?");
        const fs::path aside = work.string() + "-old";
        fs::rename(target, aside, e);
        if (e) return finish(Install::Failed, "the installed version is in use");
        fs::rename(base, target, e);
        if (e) { std::error_code x; fs::rename(aside, target, x); return finish(Install::Failed, "the mod could not be put in place"); }
        fs::remove_all(aside, e);
    } else {
        fs::rename(base, target, e);
        if (e) return finish(Install::Failed, "the mod could not be put in place");
    }
    std::vector<Mod> before = list;
    load(root);
    return finish(Install::Done, "'" + m.name + "' " + m.version + " is installed");
}
bool Mods::remove(size_t i, std::string& message) {
    if (i >= list.size()) return false;
    std::error_code e;
    const fs::path p = list[i].folder;
    if (p.parent_path() != root / "mods") { message = "this folder is not inside mods"; return false; }
    fs::remove_all(p, e);
    message = e ? "some files are in use and stayed" : "'" + list[i].name + "' was removed";
    if (e) return false;
    list.erase(list.begin() + (long long)i);
    check();
    return save();
}
} // namespace pk
