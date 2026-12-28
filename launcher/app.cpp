#include "app.h"

#include "italian.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cstring>
#include <shellapi.h>

// --- words ------------------------------------------------------------------------------
static bool match(const char* p, const std::string& s, std::vector<std::string>& parts) {
    const char* star = strchr(p, '*');
    if (!star) return s == p;
    const size_t n = size_t(star - p);
    if (s.compare(0, n, p, n)) return false;
    for (size_t end = n; end <= s.size(); end++) {
        std::vector<std::string> rest;
        if (match(star + 1, s.substr(end), rest)) { parts.push_back(s.substr(n, end - n)); parts.insert(parts.end(), rest.begin(), rest.end()); return true; }
    }
    return false;
}
std::string App::local(const std::string& m) const {
    if (!italian) return m;
    for (auto& [en, it] : kItalian) {
        std::vector<std::string> parts;
        if (!match(en, m, parts)) continue;
        std::string out;
        size_t k = 0;
        for (const char* p = it; *p; p++) if (*p == '*' && k < parts.size()) out += parts[k++]; else out += *p;
        return out;
    }
    return m;
}
void App::choose_language() {
    italian = pk::italian(draft.get("language"));
}
float App::head(const std::string& t, float x, float y, float size, Color c, Align a, float limit) { ui.said += t + "\n"; return ui.c.title(t, x, y, size, c, a, limit); }
float App::body(const std::string& t, Rect r, float size, Color c, Align a, bool bold, bool one) { ui.said += t + "\n"; return ui.c.text(t, r, size, c, a, bold, one); }

// --- messages -----------------------------------------------------------------------------
void App::tell(const std::string& t, bool bad) { note = t; if (!note.empty() && note[0] >= 'a' && note[0] <= 'z') note[0] = (char)(note[0] - 32); note_left = bad ? 9.0f : 5.0f; note_bad = bad; transcript += t + "\n"; }
void App::ask(Dialog d) {
    transcript += d.title + ": " + d.text + "\n";
    dialogs.push_back(std::move(d));
    ui.focus = "dialog" + std::to_string(dialogs.back().buttons.size() - 1);       // the harmless choice
}
void App::complain(const std::string& title, const std::string& text) { ask({title, text, {{"OK", [] {}}}}); }

// --- slow work ------------------------------------------------------------------------------
void App::work(const std::string& what, std::function<std::function<void()>()> job) {
    if (working) return;
    if (worker.joinable()) worker.join();
    working = true;
    finished = false;
    step = what; done = 0;
    worker = std::thread([this, job = std::move(job)] {
        auto f = job();
        std::lock_guard g(lock);
        after = std::move(f);
        finished = true;
    });
}
void App::picked(Pick what, const std::string& path) { std::lock_guard g(lock); chosen.emplace_back(what, path); }
struct Request { App* app; Pick what; };
static void SDLCALL on_pick(void* data, const char* const* files, int) {
    Request* r = (Request*)data;
    if (files && files[0]) r->app->picked(r->what, files[0]);
    delete r;
}
void App::choose(Pick what) {
    static const SDL_DialogFileFilter zip[] = {{"ZIP", "zip"}}, chd[] = {{"CHD", "chd"}};
    if (!window) return;                            // tests give the file themselves
    auto* r = new Request{this, what};
    if (what == Pick::ModFolder) SDL_ShowOpenFolderDialog(on_pick, r, window, nullptr, false);
    else if (what == Pick::SaveOut) SDL_ShowSaveFileDialog(on_pick, r, window, zip, 1, "PK.zip");
    else SDL_ShowOpenFileDialog(on_pick, r, window, what == Pick::Disc ? chd : zip, 1, nullptr, false);
}
void App::dropped(const std::string& path) {
    if (busy() || !dialogs.empty()) return;
    const std::string x = path.size() > 4 ? path.substr(path.size() - 4) : "";
    if (!installed.ready && !_stricmp(x.c_str(), ".chd")) picked(Pick::Disc, path);
    else if (page == Page::Mods) picked(Pick::ModZip, path);
    else if (page == Page::Saves) picked(Pick::SaveIn, path);
}
void App::open_folder(const fs::path& p) {
    std::error_code e;
    fs::create_directories(p, e);
    if (window) ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// --- start and every picture ------------------------------------------------------------------
void App::open(const fs::path& r) {
    root = r;
    saved.load(root / "config/game.ini");
    draft = saved;
    choose_language();
    installed = pk::check_installation(root);
    discs = pk::find_disc_images(root);
    mods.load(root);
    mods_changed();
    read_saves();
    look_at_devices();
    read_achievements();
    make_art();
    fact = (int)(GetTickCount64() / 1000 % 10);
}
void App::update() {
    page_age += ui.dt; fact_age += ui.dt; note_left -= ui.dt;
    if (finished) {
        worker.join();
        finished = false;
        working = false;
        std::function<void()> f;
        { std::lock_guard g(lock); f.swap(after); }
        if (f) f();
    }
    std::vector<std::pair<Pick, std::string>> files;
    if (!working) { std::lock_guard g(lock); files.swap(chosen); }
    for (auto& [what, name] : files) {
        std::error_code gone;
        const fs::path p = fs::absolute(pk::path_of(name), gone);
        if (what == Pick::ModZip || what == Pick::ModFolder) install_mod(p, false);
        else if (what == Pick::Disc) install(p);
        else if (what == Pick::SaveIn) import_save(p);
        else {
            fs::path to = p;
            if (_stricmp(pk::utf8(to.extension()).c_str(), ".zip")) {
                to += ".zip";                       // the file dialog has not asked about this name
                std::error_code e;
                if (fs::exists(to, e)) { complain(tr("Not exported", "Non esportato"), tr("There is already a file with this name. Choose another.", "Esiste già un file con questo nome. Scegline un altro.")); continue; }
            }
            work(tr("Exporting", "Esportazione"), [this, to, id = card_shown] {
                std::string m;
                const bool ok = pk::Saves(root).export_to(id, to, m);
                return [this, ok, m] { tell(local(m), !ok); };
            });
        }
    }
    synchronised();
    art_made();
    if (!game) return;
    if (stopping > 0 && (stopping += ui.dt) > 8) {
        stopping = 0;
        ask({tr("The game does not answer", "Il gioco non risponde"), tr("It was asked to close and is still there. Closing it by force loses what has not been saved; the files on the memory card stay whole.", "Ha ricevuto la richiesta di chiudersi ma è ancora aperto. Chiuderlo con la forza fa perdere ciò che non è stato salvato; i file della memory card restano integri."),
             {{tr("Close by force", "Chiudi con la forza"), [this] { if (game) { SDL_KillProcess(game, true); pk::write_status(root, {"closed", "", ""}); } }, look::red}, {tr("Wait", "Attendi"), [] {}, look::blue}}});
    }
    if ((poll += ui.dt) < 0.25f) return;
    poll = 0;
    playing = pk::ra::read_state(root);
    std::error_code gone;                           // the game keeps the list up to date
    if (const auto t = fs::last_write_time(root / "cache/achievements/list.json", gone); !gone && t != known_time) { known_time = t; read_achievements(); }
    if (const auto t = fs::last_write_time(root / "config/achievements.json", gone); !gone && t != here_time) { here_time = t; read_here(); }
    status = pk::read_status(root);
    int code = 0;
    if (!SDL_WaitProcess(game, false, &code)) return;
    SDL_DestroyProcess(game);
    game = nullptr;
    stopping = 0;
    status = pk::read_status(root);                 // what it wrote last
    read_saves();
    playing = {};
    read_here();
    if (account_known) synchronise();
    if (status.state == "closed") tell(tr("Welcome back. Your game is safe.", "Bentornato: la partita è al sicuro."));
    else {
        char hex[60];
        snprintf(hex, sizeof hex, tr("The game ended unexpectedly (code %08X).", "Il gioco si è chiuso in modo imprevisto (codice %08X)."), (unsigned)code);
        ask({tr("The game stopped", "Il gioco si è fermato"), (status.message.empty() ? std::string(hex) : local(status.message)) + "\n\n" + tr("The log can help to find out why.", "Il registro può aiutare a capire perché."),
             {{tr("Open the logs", "Apri i registri"), [this] { open_folder(root / "logs"); }}, {"OK", [] {}}}});
    }
}
void App::go(Page p) {
    if (p == page) return;
    leave([this, p] {
        page = p;
        page_age = 0;
        capture.clear();
        if (p == Page::Saves) read_saves();
        if (p == Page::Mods) { mods.load(root); mods_changed(); }
        if (p == Page::Settings) look_at_devices();
        if (p == Page::Achievements) { read_here(); get_pictures(); }
        if (p == Page::Achievements && account_known && (double)SDL_GetTicks() / 1000 - ra_last > 300) synchronise();
    });
}
void App::back() {
    if (busy()) return;
    if (!capture.empty()) { capture.clear(); return; }
    if (!dialogs.empty()) { ui.force = "dialog" + std::to_string(dialogs.back().buttons.size() - 1); return; }
    if (page != Page::Home) go(Page::Home);
}
void App::ask_quit() {
    if (busy()) { tell(tr("Please wait until this is finished.", "Attendi la fine dell'operazione."), true); return; }
    leave([this] { quit = true; });
}

// --- settings -----------------------------------------------------------------------------------
void App::look_at_devices() {
    monitors.clear(); sounds.clear(); sizes.clear();
    int n = 0, most_w = 0, most_h = 0;
    if (SDL_DisplayID* list = SDL_GetDisplays(&n)) {
        for (int i = 0; i < n; i++) {
            const char* name = SDL_GetDisplayName(list[i]);
            monitors.push_back(std::to_string(i + 1) + ": " + (name ? name : "?"));
            if (const SDL_DisplayMode* m = SDL_GetDesktopDisplayMode(list[i])) { most_w = std::max(most_w, m->w); most_h = std::max(most_h, m->h); }
        }
        SDL_free(list);
    }
    if (SDL_AudioDeviceID* list = SDL_GetAudioPlaybackDevices(&n)) {
        for (int i = 0; i < n; i++) if (const char* name = SDL_GetAudioDeviceName(list[i])) sounds.push_back(name);
        SDL_free(list);
    }
    pads.clear();
    if (SDL_JoystickID* list = SDL_GetGamepads(&n)) {
        for (int i = 0; i < n; i++) if (const char* name = SDL_GetGamepadNameForID(list[i]); name && std::find(pads.begin(), pads.end(), name) == pads.end()) pads.push_back(name);
        SDL_free(list);
    }
    static const std::pair<int, int> usual[] = {{640, 480}, {960, 720}, {1280, 720}, {1280, 800}, {1280, 960}, {1600, 900}, {1680, 1050}, {1920, 1080}, {1920, 1200}, {2560, 1080}, {2560, 1440}, {3440, 1440}, {3840, 2160}};
    for (auto& s : usual) if (!most_w || (s.first <= most_w && s.second <= most_h)) sizes.push_back(s);
}
bool App::apply() {
    pk::Settings before = saved;
    if (!draft.save(root / "config/game.ini")) { complain(tr("Not saved", "Non salvato"), tr("config/game.ini could not be written.", "Non è stato possibile scrivere config/game.ini.")); return false; }
    saved.load(root / "config/game.ini");
    draft = saved;
    choose_language();
    pk::Settings only_language = before;            // everything else is read by the game when it starts
    only_language.set("language", saved.get("language"));
    tell(running() && !(only_language == saved) ? tr("Saved. The changes apply the next time the game starts.", "Salvato. Le modifiche valgono dal prossimo avvio del gioco.") : tr("Settings saved.", "Impostazioni salvate."));
    return true;
}
void App::leave(std::function<void()> then) {
    if (!changed()) { then(); return; }
    ask({tr("Keep the changes?", "Conservare le modifiche?"), tr("Some settings were changed but not applied.", "Alcune impostazioni sono state cambiate ma non applicate."),
         {{tr("Apply", "Applica"), [this, then] { if (apply()) then(); }},
          {tr("Discard", "Scarta"), [this, then] { draft = saved; choose_language(); then(); }, look::red},
          {tr("Stay here", "Resta qui"), [] {}, look::blue}}});
}
void App::captured(const std::string& name, bool pad) {
    if (capture.empty() || capture.starts_with("pad_") != pad || name.empty()) return;
    const std::string old = draft.get(capture);
    for (auto& i : pk::Settings::all()) {           // one key does one thing: the two change places
        const std::string k = i.key;
        if (k != capture && k.starts_with(pad ? "pad_" : "key_") && draft.get(k) == name) {
            draft.set(k, old);
            static const char* const idle[] = {"l1", "l3", "r3", "select"};      // the game has no use for these, and the page does not show them
            const bool shown = std::none_of(std::begin(idle), std::end(idle), [&](const char* s) { return k == std::string(pad ? "pad_" : "key_") + s; });
            if (shown) tell(tr("That one was already used: the two changed places.", "Era già in uso: i due comandi si sono scambiati."));
        }
    }
    draft.set(capture, name);
    capture.clear();
}

// --- mods ------------------------------------------------------------------------------------------
void App::mods_changed() {
    overlaps = mods.overlaps();
    bool there = false;
    for (auto& m : mods.list) there = there || m.id == mod_shown;
    if (!there) mod_shown = mods.list.empty() ? "" : mods.list[0].id;
}
void App::install_mod(const fs::path& p, bool replace) {
    if (running()) { complain(tr("The game is running", "Il gioco è in corso"), tr("Close the game before changing its mods.", "Chiudi il gioco prima di cambiare i suoi mod.")); return; }
    work(tr("Installing the mod", "Installazione del mod"), [this, p, replace] {
        pk::Mods copy = mods;
        std::string m;
        const auto r = copy.install(p, replace, m);
        return [this, copy, r, m, p] {
            if (r == pk::Mods::Install::Exists)
                ask({tr("Already installed", "Già installato"), local(m), {{tr("Replace", "Sostituisci"), [this, p] { install_mod(p, true); }}, {tr("Cancel", "Annulla"), [] {}, look::blue}}});
            else if (r == pk::Mods::Install::Failed) complain(tr("The mod was not installed", "Il mod non è stato installato"), local(m));
            else {
                std::map<std::string, bool> known;
                for (auto& x : mods.list) known[x.id] = true;
                mods = copy;
                mods.save();
                for (auto& x : mods.list) if (!known.count(x.id)) mod_shown = x.id;
                mods_changed();
                tell(local(m) + (mods.list.size() > known.size() ? tr(". Switch it on to use it.", ". Accendilo per usarlo.") : "."));
            }
        };
    });
}

// --- saves -----------------------------------------------------------------------------------------
void App::read_saves() {
    pk::Saves s(root);
    cards = s.cards();
    bool there = false;
    for (auto& c : cards) there = there || c.id == card_shown;
    if (!there) {
        card_shown = cards.empty() ? "" : cards[0].id;
        for (auto& c : cards) if (c.id == saved.get("save_card")) card_shown = c.id;
    }
    backups = card_shown.empty() ? std::vector<pk::Backup>{} : s.backups(card_shown);
}
bool App::in_use(const std::string& id) {
    if (!running() || id != saved.get("save_card")) return false;
    complain(tr("The game is running", "Il gioco è in corso"), tr("This card is in use. Close the game first.", "Questa scheda è in uso. Prima chiudi il gioco."));
    return true;
}
void App::import_save(const fs::path& p) {
    work(tr("Importing", "Importazione"), [this, p] {
        std::string id, m;
        const bool ok = pk::Saves(root).import_from(p, id, m);
        return [this, ok, id, m] {
            if (!ok) { complain(tr("The save was not imported", "Il salvataggio non è stato importato"), local(m)); return; }
            card_shown = id;
            read_saves();
            tell(local(m) + ".");
        };
    });
}

// --- the game ---------------------------------------------------------------------------------------
fs::path App::game_program() const {
    std::error_code e;
    for (const wchar_t* n : {L"PKGame.exe", L"pk_game_dev.exe"}) if (fs::exists(program.parent_path() / n, e)) return program.parent_path() / n;
    return {};
}
void App::install(const fs::path& chd) {
    if (running()) return;
    work(tr("Checking the disc image", "Controllo dell'immagine del disco"), [this, chd] {
        std::string m;
        const bool ok = pk::install_game(root, chd, [this](const char* s, float d) {
            const std::string k = s;
            std::lock_guard g(lock);
            done = d;
            step = k == "verify" ? tr("Checking the disc image", "Controllo dell'immagine del disco") : k == "extract" ? tr("Copying the game data", "Copia dei dati del gioco")
                 : k == "check" ? tr("Checking the version", "Controllo della versione") : tr("Almost done", "Quasi finito");
        }, m);
        return [this, ok, m] {
            installed = pk::check_installation(root);
            make_art();
            if (ok) tell(tr("The game is ready.", "Il gioco è pronto."));
            else complain(tr("The game was not installed", "Il gioco non è stato installato"), local(m));
        };
    });
}
void App::play(bool mods_accepted) {
    if (running() || busy()) return;
    if (changed()) { leave([this] { play(); }); return; }
    if (!mods_accepted) {
        std::string out;
        mods.load(root);
        mods_changed();
        for (auto& m : mods.list) if (m.enabled && !m.problems.empty()) out += "\n" + m.name + ": " + local(m.problems[0]);
        if (!out.empty()) {
            ask({tr("Some mods will be left out", "Alcuni mod saranno esclusi"), out.substr(1),
                 {{tr("Play", "Gioca"), [this] { play(true); }}, {tr("Show the mods", "Mostra i mod"), [this] { go(Page::Mods); }, look::blue}, {tr("Cancel", "Annulla"), [] {}, look::blue}}});
            return;
        }
    }
    work(tr("Checking the game", "Controllo del gioco"), [this] {
        const pk::Installation i = pk::check_installation(root);
        return [this, i] {
            installed = i;
            if (!i.ready) { page = Page::Home; page_age = 0; complain(tr("The game cannot start", "Il gioco non può partire"), local(i.problem)); }
            else launch();
        };
    });
}
HWND App::game_window() const {
    if (!game) return nullptr;
    const DWORD id = (DWORD)SDL_GetNumberProperty(SDL_GetProcessProperties(game), SDL_PROP_PROCESS_PID_NUMBER, 0);
    for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, nullptr, L"PK: Out of the Shadows"));) {
        DWORD owner = 0;
        GetWindowThreadProcessId(w, &owner);
        if (owner == id) return w;
    }
    return nullptr;
}
void App::ask_stop() {
    if (!running() || stopping > 0) return;
    ask({tr("Stop the game?", "Fermare il gioco?"), tr("It closes cleanly. What you did since the last save is lost: the game saves by itself at the end of each level.", "Si chiude in modo pulito. Ciò che hai fatto dopo l'ultimo salvataggio va perso: il gioco salva da solo alla fine di ogni livello."),
         {{tr("Stop the game", "Ferma il gioco"), [this] { stop(); }, look::red}, {tr("Keep playing", "Continua a giocare"), [this] { if (HWND w = game_window(); w && window) SetForegroundWindow(w); }, look::blue}}});
}
void App::stop() {
    const HWND w = game_window();
    if (!game) return;
    if (!w || !PostMessageW(w, WM_CLOSE, 0, 0)) { tell(tr("The game is still starting. Try again in a moment.", "Il gioco sta ancora partendo. Riprova tra un attimo."), true); return; }
    stopping = 0.01f;
}
void App::launch() {
    const char* title = tr("The game cannot start", "Il gioco non può partire");
    std::error_code e;
    const fs::path exe = game_program();
    if (exe.empty()) { complain(title, tr("The game's program is missing beside the launcher. Build or copy it again.", "Manca il programma del gioco accanto al launcher. Ricrealo o copialo di nuovo.")); return; }
    if (window && FindWindowW(nullptr, L"PK: Out of the Shadows")) { complain(title, tr("The game is already open.", "Il gioco è già aperto.")); return; }
    pk::Settings now;
    now.load(root / "config/game.ini");
    std::string bad;
    for (auto& p : now.problems) bad += "\n" + p;
    if (!bad.empty()) tell(tr("config/game.ini has mistakes; the usual values are used:", "config/game.ini contiene errori; si usano i valori normali:") + bad, true);
    if (!fs::is_directory(root / "saves" / now.get("save_card"), e)) {     // the card was deleted by hand
        fs::create_directories(root / "saves" / now.get("save_card"), e);
        if (e) { complain(title, tr("The saves folder cannot be written.", "Non si può scrivere nella cartella dei salvataggi.")); return; }
    }
    if (!pk::write_text(root / "logs/status.json", "{\"state\": \"starting\"}\n")) { complain(title, tr("The logs folder cannot be written.", "Non si può scrivere nella cartella dei registri.")); return; }
    const std::string a = pk::utf8(exe), b = pk::utf8(root);
    const char* args[] = {a.c_str(), b.c_str(), nullptr};
    game = SDL_CreateProcess(args, false);
    if (!game) { complain(title, SDL_GetError()); return; }
    status = {"starting", "", ""};
    poll = 0;
}
