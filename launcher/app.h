// The launcher's state and what its pages can do. It knows nothing about how the game works: it reads and
// writes the files described in docs/ARCHITECTURE.md, starts the game's program and watches logs/status.json.
#pragma once
#include "core.h"
#include "ra.h"
#include "ui.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>

struct SDL_Window;
struct SDL_Process;
namespace fs = std::filesystem;
enum class Page { Home, Mods, Saves, Achievements, Settings };
enum class Pick { ModZip, ModFolder, SaveIn, SaveOut, Disc };

struct Dialog {
    struct Button { std::string text; std::function<void()> act; Color tint = look::edge; };
    std::string title, text;
    std::vector<Button> buttons;                    // the last one is also what Escape does
    bool entry = false;                             // asks for a name
};

class App {
public:
    Ui ui;
    SDL_Window* window = nullptr;
    fs::path root, program;                         // the project folder, this program
    bool quit = false;

    void open(const fs::path& root);
    void draw();                                    // one picture
    void update();                                  // the running game, finished work, chosen files
    bool restless() const { return busy() || game != nullptr; }
    bool busy() const { return working; }
    bool capturing() const { return !capture.empty(); }
    void captured(const std::string& name, bool pad);        // a key or controller button for the setting being changed
    void picked(Pick what, const std::string& path);         // from a file dialog, any thread
    void dropped(const std::string& path);
    void ask_quit();
    void back();
    void go(Page p);
    Page page = Page::Home;
    std::string entry;                              // text being typed
    bool typing() const { return dialogs.empty() ? page == Page::Achievements && ra_form && ui.focus.starts_with("ra:") : dialogs.back().entry; }
    std::string transcript;                         // every message shown, for tests

private:
    // words
    bool italian = false;
    const char* tr(const char* en, const char* it) const { return italian ? it : en; }
    std::string local(const std::string& message) const;     // messages of the shared code
    void choose_language();
    // drawing with a record of what was written
    float head(const std::string& t, float x, float y, float size, Color c, Align a = Align::Left, float limit = 0);
    float body(const std::string& t, Rect r, float size, Color c = look::white, Align a = Align::Left, bool bold = false, bool one = false);
    // messages
    std::vector<Dialog> dialogs;
    std::string note; float note_left = 0; bool note_bad = false;
    void tell(const std::string& text, bool bad = false);
    void ask(Dialog d);
    void complain(const std::string& title, const std::string& text);
    // slow work, away from the window
    std::thread worker;
    std::atomic<bool> working{false}, finished{false};
    std::mutex lock;
    std::string step; float done = 0;
    std::function<void()> after;
    void work(const std::string& what, std::function<std::function<void()>()> job);
    std::vector<std::pair<Pick, std::string>> chosen;
    void choose(Pick what);
    // the game
    pk::Installation installed;
    SDL_Process* game = nullptr;
    pk::Status status;
    float poll = 0;
    fs::path game_program() const;
    bool running() const { return game != nullptr; }
    HWND game_window() const;                       // of the game this launcher started
    void play(bool mods_accepted = false);
    void launch();
    void ask_stop(), stop();                        // closes the game as its own window would
    float stopping = 0;                             // seconds since it was asked to close; 0: not asked
    void install(const fs::path& chd);
    std::vector<fs::path> discs;
    // settings
    pk::Settings saved, draft;
    int tab = 0;
    std::string capture;                            // setting waiting for a key or button
    std::vector<std::string> monitors, sounds;
    std::vector<std::pair<int, int>> sizes;
    bool changed() const { return !(saved == draft); }
    bool apply();
    void leave(std::function<void()> then);         // asks about changes that were not applied
    void look_at_devices();
    // mods and saves
    pk::Mods mods;
    std::map<std::string, std::vector<std::string>> overlaps;
    std::string mod_shown;
    void mods_changed();
    void install_mod(const fs::path& p, bool replace);
    std::vector<pk::Card> cards;
    std::vector<pk::Backup> backups;
    std::string card_shown;
    void read_saves();
    bool in_use(const std::string& card);           // by the running game; says so
    void import_save(const fs::path& p);
    // achievements
    bool account_known = false;
    pk::ra::Account account;                        // name only; the key stays in its file
    pk::ra::Known known;                            // the site's list, once it has been heard
    pk::ra::Known own;                              // this computer's
    pk::ra::Here here;
    bool ra_form = false;                           // the login is open
    std::shared_ptr<std::atomic<bool>> pictures;    // being fetched; true when that is over
    fs::file_time_type here_time{};
    pk::ra::State playing;                          // what the running game says
    std::string ra_user, ra_password, ra_note;
    bool ra_note_bad = false, sync_new = false;
    int ra_filter = 0;
    fs::file_time_type known_time{};
    double ra_last = -1e9;                          // when the site was last asked
    struct Sync { std::atomic<int> stage{0}; std::atomic<bool> stop{false}; pk::ra::Result result{}; pk::ra::Known known; std::string message; };     // 1: list here, 2: pictures too
    std::shared_ptr<Sync> sync;
    void read_achievements(), synchronise(), synchronised(), log_in();
    void login_form(Rect r), achievement_row(Rect r, const pk::ra::Item& i), read_here(), get_pictures(), ask_erase();
    // pictures from the player's disc
    struct Art { std::atomic<int> done{0}, made{0}; std::atomic<bool> finished{false}; };
    std::shared_ptr<Art> art;
    bool art_loaded = false;
    bool art_missing() const;
    void make_art(), art_made();
    std::string art_progress() const;
    std::vector<std::string> pads;                  // connected controllers
    // pages
    float page_age = 0, fact_age = 0;
    int fact = 0;
    void bar(), home(), installer(Rect r), mods_page(), saves_page(), achievements(), settings(), play_corner(), overlay();
    void mod_details(Rect r, size_t i), card_details(Rect r, const pk::Card& c);
    void setting_rows(Rect r);
    Rect content() const { return {48, 100, ui.c.width() - 96, ui.c.height() - 100 - 118}; }
    void open_folder(const fs::path& p);
};
