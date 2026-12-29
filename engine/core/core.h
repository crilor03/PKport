// Shared by the game and the launcher: settings, mods, saves and the installed game data.
// No drawing, no console knowledge beyond the save file, nothing that needs a window.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace pk {
namespace fs = std::filesystem;
inline constexpr const char* kEngineVersion = "1.0.0";
inline constexpr const char* kGameVersion = "SLUS-20478 1.00";

// --- text and files (all text is UTF-8) ---------------------------------------
std::string utf8(const fs::path& p);
fs::path path_of(const std::string& utf8);
std::vector<std::string> arguments();                                // of this program; main's own lose accents
fs::path program_file();
bool read_text(const fs::path& p, std::string& out);
bool write_text(const fs::path& p, const std::string& text);        // through a second file: never half written
std::string sha256(const fs::path& p);                              // empty when it cannot be read
std::string local_time(fs::file_time_type t);                       // 2026-12-27 14:03
int run_hidden(const std::vector<std::string>& command, const fs::path& folder, std::string* output = nullptr);
fs::path find_root(const fs::path& program);                        // the folder that holds config, mods, saves...

struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> a;
    std::vector<std::pair<std::string, Json>> o;
    Json() = default;
    Json(bool v) : type(Bool), b(v) {}
    Json(double v) : type(Number), n(v) {}
    Json(int v) : type(Number), n(v) {}
    Json(const char* v) : type(String), s(v) {}
    Json(std::string v) : type(String), s(std::move(v)) {}
    static Json array() { Json j; j.type = Array; return j; }
    static Json object() { Json j; j.type = Object; return j; }
    const Json& operator[](const std::string& key) const;           // null when missing
    void set(const std::string& key, Json v);
    std::string str(const std::string& other = "") const { return type == String ? s : other; }
    static bool parse(const std::string& text, Json& out, std::string& error);
    std::string dump(int indent = 0) const;
};

// --- settings: config/game.ini --------------------------------------------------
// "name = value" lines. Unknown lines and comments of the user are kept.
struct SettingInfo { const char* key; const char* standard; const char* help; };
class Settings {
public:
    static const std::vector<SettingInfo>& all();
    bool load(const fs::path& file);            // false when the file did not exist; standards are used
    bool save(const fs::path& file) const;      // adds what is missing, changes only what differs
    std::string get(const std::string& key) const;
    double number(const std::string& key) const { return atof(get(key).c_str()); }   // "auto" counts as 0
    bool on(const std::string& key) const { return number(key) != 0; }
    void set(const std::string& key, const std::string& value) { values[key] = value; }
    void reset();
    bool operator==(const Settings& o) const;
    std::vector<std::string> problems;          // found while loading
private:
    std::map<std::string, std::string> values;
    std::string text;
};
bool italian(const std::string& language);     // auto, en or it
float aspect_of(const std::string& text);       // "16:9" -> 1.78, 0 for auto

// --- mods ------------------------------------------------------------------------
struct ModChoice { std::string id, name, folder; };
struct ModOption { std::string id, name, standard; std::vector<ModChoice> choices; };
struct ModNeed { std::string id, version; };
struct Mod {
    fs::path folder;
    std::string id, name, version, author, description, engine, game;
    std::vector<ModNeed> needs;
    std::vector<std::string> clashes;
    std::vector<ModOption> options;
    bool enabled = false;
    std::map<std::string, std::string> chosen;  // option -> choice
    std::string broken;                         // why it cannot be read at all
    std::vector<std::string> problems;          // why it is left out although enabled
    std::string option(const ModOption& o) const;
};
struct ModFile { std::string target; fs::path from; std::string mod; };
int compare_versions(const std::string& a, const std::string& b);
bool read_mod(const fs::path& folder, Mod& out);        // false: `broken` says why
class Mods {
public:
    std::vector<Mod> list;                      // the first one wins over those after it
    void load(const fs::path& root);
    bool save() const;                          // order, enabled, options: config/mods.json
    void check();                               // fills `problems`
    void move(size_t from, size_t to);
    void enable(size_t index, bool on);         // also puts it above what it needs
    std::map<std::string, ModFile> resolve() const;                     // target -> winning file
    std::map<std::string, std::vector<std::string>> overlaps() const;   // target -> mods that supply it, winner first
    enum class Install { Done, Exists, Failed };
    Install install(const fs::path& source, bool replace, std::string& message);    // folder or .zip
    bool remove(size_t index, std::string& message);
private:
    fs::path root;
};

// --- saves -----------------------------------------------------------------------
struct SavedGame { std::string name; int levels = 0, items = 0, language = 0; };
struct Card {
    std::string id, title;                      // folder name under saves, name given by the player
    fs::path folder;
    bool used = false;                          // holds a save of this game
    std::string problem;                        // not empty: the save cannot be read
    std::string time;
    std::vector<SavedGame> games;
    int last = 0;                               // which one was played last
};
struct Backup { fs::path folder; std::string time; bool automatic = false; Card content; };
bool parse_save(const fs::path& file, Card& out);
std::string level_name(int index);              // map that a game with so many finished levels continues in
class Saves {
public:
    explicit Saves(fs::path root) : root(std::move(root)) {}
    std::vector<Card> cards() const;
    bool create(const std::string& title, std::string& id, std::string& message);
    bool rename(const std::string& id, const std::string& title);
    bool remove(const std::string& id, std::string& message);           // keeps a backup
    bool backup(const std::string& id, bool automatic, std::string& message);
    std::vector<Backup> backups(const std::string& id) const;
    bool restore(const std::string& id, const Backup& b, std::string& message);  // keeps a backup of what it replaces
    bool remove_backup(const Backup& b, std::string& message);
    bool export_to(const std::string& id, const fs::path& zip, std::string& message);
    bool import_from(const fs::path& source, std::string& id, std::string& message);     // always a new card
private:
    fs::path root;
    fs::path folder(const std::string& id) const { return root / "saves" / path_of(id); }
};

// --- installed game data -----------------------------------------------------------
struct Installation { bool ready = false; std::string problem; };
Installation check_installation(const fs::path& root);
std::vector<fs::path> find_disc_images(const fs::path& root);
bool install_game(const fs::path& root, const fs::path& chd, const std::function<void(const char* step, float done)>& progress, std::string& message);

// --- the running game ---------------------------------------------------------------
// The game writes logs/status.json; the launcher reads it.
struct Status { std::string state, message, map; };    // starting, running, closed, error
void write_status(const fs::path& root, const Status& s);
Status read_status(const fs::path& root);
} // namespace pk
