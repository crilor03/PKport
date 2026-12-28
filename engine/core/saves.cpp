// Memory cards (folders under saves/) and what the game wrote on them.
#include "core.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>

namespace pk {
namespace {
constexpr const char* kSave = "BASLUS-20478pksave";
constexpr size_t kSize = 4116, kAutomatic = 20;     // automatic backups kept per card

bool good_card(const std::string& id) {
    if (id.empty() || id.size() > 40) return false;
    for (char c : id) if (!isalnum((unsigned char)c) && c != '-' && c != '_') return false;
    return true;
}
std::string clean(std::string t) {
    std::erase_if(t, [](char c) { return (unsigned char)c < 32; });
    while (!t.empty() && t.back() == ' ') t.pop_back();
    while (t.size() > 40) { do t.pop_back(); while (!t.empty() && (t.back() & 0xc0) == 0x80); }
    return t;
}
std::string stamp() {
    time_t now = time(nullptr);
    tm d{};
    localtime_s(&d, &now);
    char b[32];
    strftime(b, sizeof b, "%Y%m%d-%H%M%S", &d);
    return b;
}
bool same(const fs::path& a, const fs::path& b) {
    std::string x, y;
    return read_text(a / kSave / kSave, x) && read_text(b / kSave / kSave, y) && x == y;
}
bool copy_card(const fs::path& from, const fs::path& to, std::string& message) {
    std::error_code e;
    fs::create_directories(to, e);
    fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing | fs::copy_options::skip_symlinks, e);
    if (e) message = "the save could not be copied";
    return !e;
}
Card describe(const fs::path& folder) {
    Card c;
    std::error_code e;
    c.folder = folder;
    c.id = utf8(folder.filename());
    const fs::path f = folder / kSave / kSave;
    if (!fs::exists(f, e)) return c;
    c.used = true;
    c.time = local_time(fs::last_write_time(f, e));
    parse_save(f, c);
    return c;
}
}

// The file is a list of named values: length of the name with its end mark, the name, a type ('3' whole
// numbers, '6' texts), how many, then the values.
bool parse_save(const fs::path& file, Card& out) {
    std::string d;
    out.games.clear();
    out.problem = "the save cannot be read";
    if (!read_text(file, d)) return false;
    if (d.size() != kSize) { out.problem = "the save has the wrong size"; return false; }
    auto find = [&](const std::string& name, char type, size_t need) -> const char* {
        std::string key = std::string(1, (char)(name.size() + 1)) + name;
        size_t at = d.find(key + '\0' + type);
        if (at == std::string::npos || at + key.size() + 3 + need > d.size()) return nullptr;
        return d.data() + at + key.size() + 3;      // after the count
    };
    auto number = [](const char* p, int i = 0) { int32_t v; memcpy(&v, p + i * 4, 4); return v; };
    const char *count = find("nbsauvegarde", '3', 4), *current = find("indecepartiecourante", '3', 4),
               *levels = find("e_nbre_de_maps_sauvees", '3', 32), *language = find("te_eactuallanguage", '3', 32);
    if (!count || !current || !levels || number(count) < 0 || number(count) > 8) { out.problem = "the save is damaged"; return false; }
    for (int i = 0; i < number(count); i++) {
        SavedGame g;
        const char *name = find("name" + std::to_string(i + 1), '6', 2), *items = find("tab_hostages_of_levels" + std::to_string(i + 1), '3', 8);
        if (!name || !items || number(levels, i) < 0 || number(levels, i) > 13) { out.games.clear(); out.problem = "the save is damaged"; return false; }
        for (size_t k = 1; k < (unsigned char)name[0] && k < 16 && name[k]; k++) g.name += (char)toupper((unsigned char)name[k]);
        g.levels = number(levels, i);
        for (int b = 1; b <= 60; b++) g.items += (uint32_t)number(items, b / 32) >> (b % 32) & 1;
        if (language) g.language = number(language, i);
        out.games.push_back(g);
    }
    out.last = std::clamp(number(current), 0, std::max(0, number(count) - 1));
    out.problem.clear();
    return true;
}
std::string level_name(int i) {
    static const char* const names[] = {"1-1", "1-2", "1-3", "1-4", "2-1", "2-2", "2-3", "Boss", "3-1", "3-2", "3-3", "4-1", "Final"};
    return i >= 0 && i < 13 ? names[i] : "-";
}

std::vector<Card> Saves::cards() const {
    std::vector<Card> out;
    std::error_code e;
    std::string text, error;
    Json titles;
    if (read_text(root / "saves/cards.json", text)) Json::parse(text, titles, error);
    for (auto& it : fs::directory_iterator(root / "saves", e)) {
        std::string id = utf8(it.path().filename());
        if (!it.is_directory(e) || id == "backups" || !good_card(id)) continue;
        out.push_back(describe(it.path()));
        out.back().title = titles[id].str(id == "memcard1" ? "PK" : id);
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.id.size() != b.id.size() ? a.id.size() < b.id.size() : a.id < b.id; });
    return out;
}
bool Saves::rename(const std::string& id, const std::string& title) {
    std::string text, error, t = clean(title);
    Json j;
    if (t.empty() || !good_card(id)) return false;
    if (read_text(root / "saves/cards.json", text)) Json::parse(text, j, error);
    j.set(id, t);
    return write_text(root / "saves/cards.json", j.dump() + "\n");
}
bool Saves::create(const std::string& title, std::string& id, std::string& message) {
    std::error_code e;
    for (int i = 1; i < 1000; i++) {
        id = "memcard" + std::to_string(i);
        if (fs::exists(folder(id), e) || fs::exists(root / "saves/backups" / id, e)) continue;     // never reuse the backups of another
        if (!fs::create_directories(folder(id), e)) break;
        return rename(id, title.empty() ? "PK " + std::to_string(i) : title) || (message = "the name could not be written", false);
    }
    message = "the saves folder cannot be written";
    return false;
}
std::vector<Backup> Saves::backups(const std::string& id) const {
    std::vector<Backup> out;
    std::error_code e;
    if (!good_card(id)) return out;
    for (auto& it : fs::directory_iterator(root / "saves/backups" / id, e)) {
        std::string n = utf8(it.path().filename());
        if (!it.is_directory(e) || n.size() < 15) continue;
        Backup b{it.path(), n.substr(0, 4) + "-" + n.substr(4, 2) + "-" + n.substr(6, 2) + " " + n.substr(9, 2) + ":" + n.substr(11, 2), n.find("-auto") != std::string::npos, describe(it.path())};
        if (b.content.used) out.push_back(b);
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.folder.filename() > b.folder.filename(); });
    return out;
}
bool Saves::backup(const std::string& id, bool automatic, std::string& message) {
    if (!good_card(id)) { message = "this is not a save of the game"; return false; }
    std::error_code e;
    if (!describe(folder(id)).used) { message = "there is no save to keep yet"; return false; }
    auto old = backups(id);
    if (automatic && !old.empty() && same(old[0].folder, folder(id))) return true;      // nothing new
    const fs::path base = root / "saves/backups" / id;
    std::string n = stamp();
    fs::path to = base / (n + (automatic ? "-auto" : ""));
    for (int i = 2; fs::exists(to, e); i++) to = base / (n + "-" + std::to_string(i) + (automatic ? "-auto" : ""));
    if (!copy_card(folder(id), to, message)) return false;
    size_t kept = 0;
    if (automatic) for (auto& b : backups(id)) if (b.automatic && ++kept > kAutomatic) fs::remove_all(b.folder, e);
    message = "a backup was made";
    return true;
}
bool Saves::restore(const std::string& id, const Backup& b, std::string& message) {
    std::error_code e;
    if (!good_card(id) || !b.content.used || !b.content.problem.empty()) { message = "this backup cannot be read"; return false; }
    if (describe(folder(id)).used && !same(b.folder, folder(id)) && !backup(id, false, message)) return false;
    const fs::path fresh = root / "saves" / (".restore-" + stamp()), aside = fresh.string() + "-old";
    if (!copy_card(b.folder, fresh, message)) { fs::remove_all(fresh, e); return false; }
    if (fs::exists(folder(id), e)) fs::rename(folder(id), aside, e);
    if (!e) fs::rename(fresh, folder(id), e);
    if (e) {
        std::error_code x;
        if (!fs::exists(folder(id), x)) fs::rename(aside, folder(id), x);
        fs::remove_all(fresh, x);
        message = "the save is in use";
        return false;
    }
    fs::remove_all(aside, e);
    message = "the backup of " + b.time + " is back in place";
    return true;
}
bool Saves::remove_backup(const Backup& b, std::string& message) {
    std::error_code e;
    if (b.folder.parent_path().parent_path() != root / "saves/backups") { message = "this is not a backup"; return false; }
    fs::remove_all(b.folder, e);
    message = e ? "the backup is in use" : "the backup was deleted";
    return !e;
}
bool Saves::remove(const std::string& id, std::string& message) {
    std::error_code e;
    if (!good_card(id) || !fs::is_directory(folder(id), e)) { message = "this is not a save of the game"; return false; }
    const bool used = describe(folder(id)).used;
    if (used && !backup(id, false, message)) return false;
    fs::remove_all(folder(id), e);
    message = e ? "the save is in use" : used ? "deleted; a copy stays in saves/backups/" + id : "deleted";
    return !e;
}
bool Saves::export_to(const std::string& id, const fs::path& zip, std::string& message) {
    std::error_code e;
    if (!good_card(id) || !describe(folder(id)).used) { message = "there is no save to export yet"; return false; }
    std::string windows = getenv("SystemRoot") ? getenv("SystemRoot") : "C:\\Windows";
    fs::path part = zip;
    part.replace_extension(".part.zip");
    if (run_hidden({windows + "\\System32\\tar.exe", "-a", "-cf", utf8(part), "-C", utf8(folder(id)), kSave}, root) || !fs::exists(part, e)) {
        fs::remove(part, e);
        message = "the file could not be written";
        return false;
    }
    fs::rename(part, zip, e);                       // the file dialog has asked before replacing
    if (e) { message = "the file could not be written"; fs::remove(part, e); return false; }
    message = "exported to " + utf8(zip.filename());
    return true;
}
bool Saves::import_from(const fs::path& source, std::string& id, std::string& message) {
    std::error_code e;
    const fs::path work = root / "saves" / (".incoming-" + stamp());
    auto fail = [&](const char* why) { fs::remove_all(work, e); message = why; return false; };
    fs::create_directories(work, e);
    if (fs::is_directory(source, e)) fs::copy(source, source.filename() == kSave ? work / kSave : work, fs::copy_options::recursive | fs::copy_options::skip_symlinks, e);
    else {
        std::string windows = getenv("SystemRoot") ? getenv("SystemRoot") : "C:\\Windows";
        if (run_hidden({windows + "\\System32\\tar.exe", "-xf", utf8(source), "-C", utf8(work)}, work)) return fail("the file could not be opened: a .zip exported from here was expected");
    }
    if (e) return fail("the save could not be copied");
    fs::path found;
    for (fs::recursive_directory_iterator it(work, e), end; !e && it != end; it.increment(e))
        if (it->path().filename() == kSave && it->is_directory(e) && fs::is_regular_file(it->path() / kSave, e)) { found = it->path(); break; }
    if (found.empty()) return fail("no save of this game was found in it");
    Card c;
    if (!parse_save(found / kSave, c)) return fail("the save in it is damaged");
    if (!create("", id, message)) { fs::remove_all(work, e); return false; }
    if (!copy_card(found, folder(id) / kSave, message)) { fs::remove_all(work, e); return false; }
    fs::remove_all(work, e);
    message = "imported as a new save";
    return true;
}
} // namespace pk
