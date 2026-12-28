// The page ACHIEVEMENTS: what there is to unlock and what is unlocked. It needs nobody: this computer has a list of its own
// and keeps the unlocks. Connecting to RetroAchievements is a choice; then the site's list and pictures are shown, and they
// stay when the connection or the account goes.
#include "app.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <ctime>

using namespace look;
using pk::ra::Result;

void App::read_achievements() {
    account_known = pk::ra::load_account(root, account);
    account.token.clear();
    known = {};
    // The site's list: heard after a login, or taken from its page if the player has saved that.
    if (!pk::ra::load_known(root, known) || known.items.empty()) { if (pk::ra::import_page(root)) pk::ra::load_known(root, known); }
    if (account_known && known.user != account.user) for (auto& i : known.items) { i.unlocked = false; i.when = 0; i.progress.clear(); }
    read_here();
}
// Both pictures of each, grey and coloured, are asked for once and kept; nothing waits for them.
void App::get_pictures() {
    if (known.items.empty() || (pictures && !*pictures)) return;
    std::error_code e;
    bool missing = false;
    for (auto& i : known.items) for (auto* url : {&i.badge, &i.badge_locked}) missing |= !url->empty() && !fs::exists(pk::ra::badge_file(root, *url), e);
    if (!missing) return;
    pictures = std::make_shared<std::atomic<bool>>(false);
    std::thread([done = pictures, r = root, k = known] { pk::ra::fetch_pictures(r, k, [] { return false; }); *done = true; }).detach();
}
void App::read_here() {
    here = pk::ra::load_here(root);
    pk::ra::add_here(known, here);
    own = pk::ra::own_list(here, italian);
}
// The list, then the pictures that are not here yet. Nothing waits for it.
void App::synchronise() {
    if (running() || (sync && sync->stage < 1)) return;
    if (sync) sync->stop = true;
    sync_new = true;
    ra_last = (double)SDL_GetTicks() / 1000;
    ra_note.clear();
    ra_note_bad = false;
    sync = std::make_shared<Sync>();
    std::thread([s = sync, r = root] {
        s->result = pk::ra::synchronise(r, s->known, s->message);
        s->stage = 1;
        if (s->result == Result::Ok) for (auto& i : s->known.items) {
            if (s->stop) break;
            pk::ra::fetch_badge(r, i.unlocked || i.badge_locked.empty() ? i.badge : i.badge_locked);
        }
        s->stage = 2;
    }).detach();
}
void App::synchronised() {
    if (!sync_new || !sync || sync->stage < 1) return;
    sync_new = false;
    ra_note_bad = sync->result != Result::Ok;
    switch (sync->result) {
        case Result::Ok: known = sync->known; pk::ra::add_here(known, here); break;
        case Result::NoConnection:
            ra_note = tr("RetroAchievements cannot be reached now.", "Ora RetroAchievements non è raggiungibile.");
            if (!known.time.empty()) ra_note += std::string(tr(" This is the list of ", " Questo è l'elenco del ")) + known.time + ".";
            break;
        case Result::LoginNeeded: account_known = false; ra_form = page == Page::Achievements; ra_user = account.user; ra_note = tr("Please log in again.", "Accedi di nuovo."); break;
        case Result::NotSupported: ra_note = tr("The site does not know this disc: achievements cannot work with it.", "Il sito non conosce questo disco: gli obiettivi non possono funzionare."); break;
        default: ra_note = local(sync->message);
    }
    transcript += ra_note + "\n";
}
// Everything goes back to locked. It cannot be undone, so it is asked for once more.
void App::ask_erase() {
    std::string text = tr("Every achievement goes back to locked, and its date and progress are lost. This cannot be undone. The list, its pictures and your saved games stay.\n\nA saved game that has earned some of them unlocks those again when you load it. For a clean beginning, start a new game.",
                          "Tutti gli obiettivi tornano bloccati, e date e progressi vanno persi. Non si può annullare. L'elenco, le immagini e i tuoi salvataggi restano.\n\nUna partita salvata che ne ha già ottenuti li sblocca di nuovo appena la carichi. Per ripartire da zero, inizia una nuova partita.");
    if (account_known) text += tr("\n\nYour RetroAchievements profile is not touched: what is unlocked there comes back here with the next refresh.", "\n\nIl tuo profilo RetroAchievements non viene toccato: ciò che è sbloccato lì torna qui al prossimo aggiornamento.");
    ask({tr("Erase all achievement data?", "Cancellare tutti i dati degli obiettivi?"), text,
         {{tr("Erase", "Cancella"), [this] {
               if (running()) return;
               if (sync) sync->stop = true;
               sync_new = false;
               const bool ok = pk::ra::erase_unlocks(root);
               read_achievements();
               tell(ok ? tr("All achievements are locked again.", "Tutti gli obiettivi sono di nuovo bloccati.") : tr("The achievement data could not be erased.", "Non è stato possibile cancellare i dati degli obiettivi."), !ok);
           }, red}, {tr("Cancel", "Annulla"), [] {}, blue}}});
}
void App::log_in() {
    if (ra_user.empty() || ra_password.empty()) return;
    auto secret = std::make_shared<std::string>(ra_password);
    SecureZeroMemory(ra_password.data(), ra_password.size());
    ra_password.clear();
    ra_note.clear();
    work(tr("Logging in", "Accesso"), [this, secret, user = ra_user] {
        std::string m;
        const Result r = pk::ra::login(root, user, *secret, m);
        return [this, r, m] {
            if (r == Result::Ok) { read_achievements(); ra_user.clear(); ui.focus.clear(); ra_form = false; synchronise(); return; }
            ra_note_bad = true;
            ra_note = r == Result::NoConnection ? tr("RetroAchievements cannot be reached now. Check the connection and try again.", "Ora RetroAchievements non è raggiungibile. Controlla la connessione e riprova.") : m;
            transcript += ra_note + "\n";
            ui.focus = "ra:password";
        };
    });
}

void App::achievements() {
    Canvas& c = ui.c;
    const Rect r = content();
    head(tr("ACHIEVEMENTS", "OBIETTIVI"), r.x, r.y + 6, 28, yellow);
    const Rect in = {r.x, r.y + 58, r.w, r.h - 58};
    const float right = r.x + r.w;
    if (ra_form && !account_known) {
        if (ui.button("ra:back", {right - 230, r.y, 230, 40}, tr("BACK TO THE LIST", "TORNA ALL'ELENCO"), true, blue)) { ra_form = false; ui.focus.clear(); ra_password.clear(); return; }
        login_form(in);
        return;
    }
    const bool site = !known.items.empty();
    const pk::ra::Known& shown = site ? known : own;
    const bool asking = sync && sync->stage < 1;
    float x = right;
    if (account_known) {
        if (ui.button("ra:logout", {x -= 120, r.y, 120, 40}, tr("LOG OUT", "ESCI"), !running(), red))
            ask({tr("Log out?", "Uscire?"), account.user + "\n" + tr("Your account is forgotten on this computer. Nothing changes on the site, and the list stays here.", "Il tuo account viene dimenticato su questo computer. Sul sito non cambia nulla e l'elenco resta qui."),
                 {{tr("Log out", "Esci"), [this] { if (sync) sync->stop = true; sync_new = false; pk::ra::forget_account(root); read_achievements(); ra_note.clear(); ra_last = -1e9; }, red}, {tr("Cancel", "Annulla"), [] {}, blue}}});
        if (ui.button("ra:refresh", {x -= 138, r.y, 128, 40}, tr("REFRESH", "AGGIORNA"), !running() && !asking, blue)) synchronise();
    } else if (ui.button("ra:connect", {x -= 150, r.y, 150, 40}, tr("CONNECT", "COLLEGA"), !running(), blue)) { ra_form = true; ra_note.clear(); return; }
    const char* filters[] = {tr("All", "Tutti"), tr("Locked", "Da sbloccare"), tr("Unlocked", "Sbloccati")};
    if (int d = ui.stepper("ra:filter", {x -= 200, r.y, 190, 40}, filters[ra_filter])) ra_filter = (ra_filter + d + 3) % 3;
    if (account_known) body(account.user, {r.x + 240, r.y, x - 16 - r.x - 240, 40}, 17, bright, Align::Right, true, true);
    // how far
    const int n = (int)shown.items.size(), got = shown.unlocked();
    const Rect sum = {in.x, in.y, in.w, 62};
    ui.panel(sum);
    const float part = ui.ease("ra:part", n ? (float)got / (float)n : 0.0f, 4);
    body(site ? known.game.empty() ? "RetroAchievements" : known.game : tr("Unlocked on this computer", "Sbloccati su questo computer"), {sum.x + 18, sum.y + 6, sum.w * 0.45f, 26}, 17, white, Align::Left, true, true);
    if (n) body(std::to_string(got) + tr(" of ", " di ") + std::to_string(n) + "  \u00b7  " + std::to_string(shown.points_unlocked()) + "/" + std::to_string(shown.points()) + tr(" points", " punti") + "  \u00b7  " + std::to_string(100 * got / n) + "%",
                {sum.x + sum.w * 0.45f, sum.y + 6, sum.w * 0.55f - 18, 26}, 17, yellow, Align::Right, true, true);
    c.box({sum.x + 18, sum.y + 42, sum.w - 36, 8}, Color{0, 0.2f, 0.1f, 0.9f}, 4);
    if (part > 0) c.box({sum.x + 18, sum.y + 42, (sum.w - 36) * part, 8}, bright, 4);

    // the state of the connection
    std::string line = ra_note;
    bool bad = ra_note_bad && !line.empty();
    if (!site || !account_known) {
        bad = running() && !saved.on("achievements");
        line = bad ? tr("Achievements are switched off in the settings.", "Gli obiettivi sono spenti nelle impostazioni.")
             : running() ? tr("The game is running: achievements unlock by themselves while you play.", "Il gioco è in esecuzione: gli obiettivi si sbloccano da soli mentre giochi.")
             : site ? tr("The list of RetroAchievements, judged and kept on this computer. CONNECT is only for having them on your profile there.", "L'elenco di RetroAchievements, valutato e conservato su questo computer. COLLEGA serve solo per averli anche sul tuo profilo.")
             : tr("No account needed. With CONNECT, once, the site's own list and pictures are shown here instead.", "Non serve un account. Con COLLEGA, una volta sola, qui appaiono l'elenco e le immagini del sito.");
    } else if (running()) {
        const std::string& s = playing.state;
        bad = s == "offline" || s == "login" || s == "unsupported";
        line = s == "active" ? tr("Connected: the game unlocks achievements by itself while you play.", "Connesso: il gioco sblocca gli obiettivi da solo mentre giochi.")
             : s == "connecting" ? tr("The game is connecting...", "Il gioco si sta collegando...")
             : s == "offline" ? tr("The game has no connection. It keeps trying, and unlocks are not lost.", "Il gioco non ha connessione. Continua a riprovare e gli sblocchi non vanno persi.")
             : s == "login" ? tr("The site asks for a new login: close the game, log out and log in again.", "Il sito chiede un nuovo accesso: chiudi il gioco, esci e accedi di nuovo.")
             : s == "unsupported" ? tr("The site does not know this disc.", "Il sito non conosce questo disco.")
             : saved.on("achievements") ? tr("The game is starting...", "Il gioco si sta avviando...")
             : tr("Achievements are switched off in the settings.", "Gli obiettivi sono spenti nelle impostazioni.");
    } else if (asking) line = tr("Asking RetroAchievements...", "Richiesta a RetroAchievements...");
    else if (line.empty()) line = std::string(tr("Casual mode. Last updated ", "Modalità casual. Ultimo aggiornamento ")) + known.time;
    body(line, {in.x + 4, in.y + 68, in.w - 8, 24}, 14.5f, bad ? red : soft, Align::Left, bad, true);

    float y = in.y + 96;
    if (site && !known.notice.empty()) {                    // the server's own words about this program
        c.icon(Icon::Warning, in.x + 14, y + 11, 18, yellow, 1.8f);
        body(known.notice.substr(0, known.notice.find('\n')) + ". " + tr("What this means: docs/RETROACHIEVEMENTS.md", "Che cosa significa: docs/RETROACHIEVEMENTS.md"), {in.x + 32, y, in.w - 40, 22}, 14, yellow, Align::Left, false, true);
        y += 26;
    }
    std::vector<const pk::ra::Item*> list;
    for (auto& i : shown.items) if (ra_filter == 0 || i.unlocked == (ra_filter == 2)) list.push_back(&i);
    const Rect view = {in.x, y, in.w - 14, in.y + in.h - y};
    if (list.empty()) {
        if (!asking) body(n ? tr("Nothing here.", "Qui non c'è niente.") : tr("The list appears here as soon as the site has answered.", "L'elenco appare qui appena il sito risponde."), {view.x, view.y + 50, view.w, 0}, 17, soft, Align::Center);
        return;
    }
    const float rw = (view.w - 12) / 2, rh = 88;
    const Rect all = ui.scroll("ach:", view, (float)((list.size() + 1) / 2) * (rh + 10) - 10);
    for (size_t i = 0; i < list.size(); i++) {
        const Rect q = {all.x + (float)(i % 2) * (rw + 12), all.y + (float)(i / 2) * (rh + 10), rw, rh};
        ui.active("ach:" + std::to_string(list[i]->id), q);     // so that keys can walk through the list
        if (q.y + q.h > view.y && q.y < view.y + view.h) achievement_row(q, *list[i]);
        else ui.said += list[i]->title + "\n";
    }
    ui.unscroll("ach:");
}

void App::achievement_row(Rect q, const pk::ra::Item& i) {
    Canvas& c = ui.c;
    const std::string id = "ach:" + std::to_string(i.id);
    const float k = ui.ease(id, ui.hovered(id) ? 1.0f : 0.0f);
    c.box(q, mix(i.unlocked ? Color{0, 0.3f, 0.16f, 0.7f} : Color{0, 0.1f, 0.12f, 0.6f}, Color{0, 0.4f, 0.2f, 0.75f}, k), 10);
    c.frame(q, mix(edge.fade(i.unlocked ? 0.9f : 0.35f), yellow, k), 1.2f, 10);
    const Rect b = {q.x + 11, q.y + 12, 64, 64};
    std::string name;
    float part[4];
    std::error_code e;
    fs::path f;
    const bool ours = pk::ra::own_picture(i.badge, name, part);
    if (!ours) f = pk::ra::badge_file(root, i.unlocked || i.badge_locked.empty() ? i.badge : i.badge_locked);
    const bool there = !f.empty() && fs::exists(f, e);
    if (there) f = fs::absolute(f, e).replace_extension();
    if (ours && c.picture(name, b, i.unlocked ? 1.0f : 0.25f, {part[0], part[1], part[2], part[3]}, 6)) {
        if (!i.unlocked) c.icon(Icon::Lock, b.x + 32, b.y + 32, 30, soft, 2.2f);
    } else if (!there || !c.picture(pk::utf8(f), b, 1, {0, 0, 1, 1}, 6)) c.icon(i.unlocked ? Icon::Trophy : Icon::Lock, b.x + 32, b.y + 32, 36, i.unlocked ? bright : edge.fade(0.6f), 2.2f);
    const float x = b.x + 78, w = q.x + q.w - x - 62;
    body(i.title, {x, q.y + 8, w, 24}, 16.5f, i.unlocked ? yellow : white, Align::Left, true, true);
    ui.said += i.text + "\n";
    c.text(i.text, {x, q.y + 32, w, 34}, 13.5f, soft);
    if (!i.unlocked && !i.progress.empty()) {
        c.box({x, q.y + 74, w - 110, 5}, Color{0, 0.2f, 0.1f, 0.9f}, 2.5f);
        if (i.percent > 0) c.box({x, q.y + 74, (w - 110) * std::min(1.0f, i.percent / 100), 5}, bright, 2.5f);
        body(i.progress, {x + w - 104, q.y + 66, 104, 20}, 13, bright, Align::Right, true, true);
    } else if (i.unlocked) {
        char t[40] = "";
        const time_t when = (time_t)i.when;
        tm d{};
        if (when > 0 && !localtime_s(&d, &when)) strftime(t, sizeof t, "%Y-%m-%d", &d);
        body(std::string(tr("Unlocked", "Sbloccato")) + (*t ? std::string("  \u00b7  ") + t : ""), {x, q.y + 67, w, 18}, 12.5f, bright, Align::Left, true, true);
    }
    head(std::to_string(i.points), q.x + q.w - 32, q.y + 26, 20, i.unlocked ? yellow : white, Align::Center);
    c.text(tr("points", "punti"), {q.x + q.w - 62, q.y + 50, 60, 18}, 12, soft, Align::Center);
}

void App::login_form(Rect r) {
    Canvas& c = ui.c;
    ui.panel(r, 0.8f);
    const float half = r.w * 0.46f, x = r.x + 40, fx = r.x + half + 40, fw = r.w - half - 80;
    c.icon(Icon::Trophy, x + 34, r.y + 74, 70, edge, 3);
    head("RETROACHIEVEMENTS", x + 88, r.y + 62, 21, white, Align::Left, half - 110);
    body(tr("Log in with your RetroAchievements account and the game unlocks the site's own achievements by itself while you play.\n\nThis is a port, so it works in casual mode only: no hardcore unlocks and no leaderboards.\n\nYour password goes only to the site and is never kept. What stays on this computer is an access key, encrypted for your Windows account.",
            "Accedi con il tuo account RetroAchievements e il gioco sbloccherà da solo, mentre giochi, gli obiettivi ufficiali del sito.\n\nEssendo un port funziona solo in modalità casual: niente sblocchi hardcore e niente classifiche.\n\nLa password va solo al sito e non viene mai conservata. Su questo computer resta una chiave di accesso, cifrata per il tuo account Windows."),
         {x, r.y + 126, half - 40, 0}, 16, soft);
    c.line(r.x + half + 8, r.y + 30, r.x + half + 8, r.y + r.h - 30, edge.fade(0.5f), 1);
    float y = r.y + 34;
    body(tr("User name", "Nome utente"), {fx, y, fw, 22}, 15, bright, Align::Left, true, true);
    bool go_on = ui.field("ra:user", {fx, y + 26, fw, 46}, ra_user, tr("Your name on the site", "Il tuo nome sul sito"));
    if (go_on && ra_password.empty()) { ui.focus = "ra:password"; go_on = false; ui.in.key = Key::None; }
    y += 88;
    body("Password", {fx, y, fw, 22}, 15, bright, Align::Left, true, true);
    go_on = ui.field("ra:password", {fx, y + 26, fw, 46}, ra_password, tr("Never kept", "Mai conservata"), true) || go_on;
    y += 94;
    const bool ready = !ra_user.empty() && !ra_password.empty();
    if (ui.button("ra:login", {fx, y, 190, 46}, tr("LOG IN", "ACCEDI"), ready) || (go_on && ready)) { log_in(); return; }
    if (ui.button("ra:site", {fx + 204, y, fw - 204, 46}, tr("OPEN THE SITE", "APRI IL SITO"), true, blue) && window) SDL_OpenURL("https://retroachievements.org");
    if (!ra_note.empty()) body(ra_note, {fx, y + 60, fw, 0}, 15.5f, ra_note_bad ? red : soft, Align::Left, true);
}
