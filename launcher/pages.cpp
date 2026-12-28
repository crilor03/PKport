// What the pages look like.
#include "app.h"
#include "facts.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <iterator>

using namespace look;

void App::draw() {
    Canvas& c = ui.c;
    const float w = c.width(), h = c.height();
    ui.dialog = !dialogs.empty() || busy() || capturing();
    ui.begin();
    // the game's dark blue, with its city far behind
    c.fade({0, 0, w, h}, night, deep, true);
    const float home_ness = ui.ease("backdrop", page == Page::Home ? 1.0f : 0.0f, 5);
    c.cover("title", {0, 0, w, h}, 0.1f + 0.12f * home_ness);
    c.fade({0, h * 0.55f, w, h * 0.45f}, deep.fade(0), deep.fade(0.9f), true);
    const float t = ui.time;
    for (int i = 0; i < 3; i++) {                   // wire spheres, as around the game's menu
        const float size = 150.0f + 70 * (float)i, x = w * (0.52f + 0.2f * (float)i) + std::sin(t * 0.11f + (float)i * 2) * 50, y = h * (0.75f - 0.24f * (float)i) + std::cos(t * 0.13f + (float)i) * 30;
        c.picture("sphere", {x - size / 2, y - size / 2, size, size}, 0.16f);
    }
    switch (page) {
        case Page::Home: home(); break;
        case Page::Mods: mods_page(); break;
        case Page::Saves: saves_page(); break;
        case Page::Achievements: achievements(); break;
        case Page::Settings: settings(); break;
    }
    const float in = std::min(1.0f, page_age * 6);  // a page appears softly
    if (in < 1) c.box({0, 78, w, h - 78}, deep.fade((1 - in) * 0.8f));
    bar();
    play_corner();
    overlay();
    ui.end();
}

static std::string capital(std::string s) { if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = (char)(s[0] - 32); return s; }
static std::string pad_name(const std::string& s) {
    static const std::pair<const char*, const char*> names[] = {{"a", "A"}, {"b", "B"}, {"x", "X"}, {"y", "Y"}, {"back", "View"}, {"start", "Menu"}, {"guide", "Xbox"}, {"leftshoulder", "LB"}, {"rightshoulder", "RB"},
        {"lefttrigger", "LT"}, {"righttrigger", "RT"}, {"leftstick", "LS"}, {"rightstick", "RS"}, {"dpup", "D-pad \u2191"}, {"dpdown", "D-pad \u2193"}, {"dpleft", "D-pad \u2190"}, {"dpright", "D-pad \u2192"}};
    for (auto& [from, to] : names) if (s == from) return to;
    return s;
}

// --- the line at the top --------------------------------------------------------------------
void App::bar() {
    Canvas& c = ui.c;
    const float w = c.width();
    c.fade({0, 0, w, 78}, Color{0, 0.2f, 0.12f, 0.75f}, Color{0, 0.08f, 0.1f, 0.75f}, true);
    c.line(0, 78, w, 78, edge, 1.5f);
    auto split = [&](float x) { c.line(x, 14, x, 64, bright.fade(0.85f), 3); };
    auto entry = [&](const char* id, Rect r, Page p) {
        if (ui.active(id, r)) go(p);
        const float k = ui.ease(std::string(id) + "#lit", page == p ? 1.0f : ui.hovered(id) ? 0.6f : 0.0f);
        if (k > 0) c.fade({r.x, 8, r.w, 70}, edge.fade(0), edge.fade(0.4f * k), true);
        if (page == p) c.box({r.x + 10, 74, r.w - 20, 4}, yellow, 2);
        return mix(p == Page::Home ? white : white, yellow, k);
    };
    entry("nav:home", {14, 0, 124, 78}, Page::Home);
    // the game's own medallion
    const float big = 72 + 6 * ui.ease("logo", ui.hovered("nav:home") ? 1.0f : 0.0f);
    if (!c.picture("medal", {76 - big / 2, 39 - big / 2, big, big})) c.title("PK", 76, 22, 36, Color{1, 0.6f, 0.1f}, Align::Center);
    ui.said += "PK\n";
    // a word and its icon, one place after the other
    float x = 150;
    auto named = [&](const char* id, const char* word, Icon icon, Page p) {
        split(x);
        const float tw = c.title(word, 0, -100, 22, Color{0, 0, 0, 0}), wide = 16 + tw + 12 + 36 + 14;
        const Color ink = entry(id, {x + 14, 0, wide, 78}, p);
        head(word, x + 30, 29, 22, ink);
        c.icon(icon, x + 30 + tw + 12 + 18, 40, 34, ink, 2.4f);
        x += wide + 28;
    };
    named("nav:mods", "MODS", Icon::Puzzle, Page::Mods);
    named("nav:saves", tr("SAVES", "SALVATAGGI"), Icon::Floppy, Page::Saves);
    named("nav:achievements", tr("ACHIEVEMENTS", "OBIETTIVI"), Icon::Trophy, Page::Achievements);
    const Color q = entry("nav:settings", {w - 106, 0, 86, 78}, Page::Settings);
    c.icon(Icon::Gear, w - 63, 40, 38, q, 2.4f);
    // what the icon without a word means
    if (const float k = ui.ease("nav:settings#tip", ui.hovered("nav:settings") ? 1.0f : 0.0f); k > 0) {
        const Rect tip = {w - 140, 84, 120, 28};
        c.box(tip, deep.fade(0.95f * k), 8);
        c.frame(tip, edge.fade(k), 1, 8);
        c.text(tr("Settings", "Impostazioni"), tip, 14, white.fade(k), Align::Center, false, true);
    }
}
// --- PLAY -----------------------------------------------------------------------------------------
void App::play_corner() {
    Canvas& c = ui.c;
    const float w = c.width(), h = c.height(), bw = 360, bh = 104;
    Rect r = {w - bw, h - bh, bw, bh};
    const bool can = installed.ready && !running(), halt = running() && !(stopping > 0);
    if (running()) { if (ui.active("stop", r, halt)) ask_stop(); }
    else if (ui.active("play", r, can)) play();
    const bool over = running() ? halt && ui.hovered("stop") : can && ui.hovered("play");
    const float k = ui.ease("play", over ? 1.0f : 0.0f), pulse = can ? 0.5f + 0.5f * std::sin(ui.time * 2.2f) : 0;
    r = {r.x - 8 * k, r.y - 6 * k, r.w + 8 * k + 4, r.h + 6 * k + 4};
    for (int i = 3; i > 0; i--) c.corner({r.x - (float)i * 3, r.y - (float)i * 3, r.w + 20, r.h + 20}, Color{0, 0, 0, 0}, (running() ? red : bright).fade((0.05f + 0.07f * pulse + 0.12f * k) * (can || halt ? 1.0f : 0.3f)), 38, 5);
    if (running()) c.corner(r, mix(Color{0.26f, 0.03f, 0.07f, 0.95f}, Color{0.5f, 0.05f, 0.11f, 0.98f}, k), halt ? red : edge.fade(0.5f), 34, 4);
    else c.corner(r, mix(Color{0, 0.24f, 0.13f, 0.95f}, Color{0, 0.42f, 0.2f, 0.98f}, k), can ? bright : edge.fade(0.5f), 34, 4);
    const Color ink = !can && !halt ? soft.fade(0.6f) : mix(white, yellow, std::max(k, 0.0f));
    std::string word = tr("PLAY", "GIOCA");
    if (running()) word = tr("STOP", "FERMA");
    const float tw = head(word, r.x + bw / 2 + 22, r.y + bh / 2 - (running() ? 28.0f : 21.0f), running() ? 38.0f : 42.0f, ink, Align::Center, 260);
    if (running()) {                                // turning dots
        const char* state = stopping > 0 ? tr("The game is closing", "Il gioco si sta chiudendo") : status.state == "running" ? tr("The game is running", "Il gioco è in corso") : tr("The game is starting", "Il gioco si sta avviando");
        body(state, {r.x + 84, r.y + bh / 2 + 18, bw - 100, 22}, 15, soft, Align::Center, true, true);
        for (int i = 0; i < 8; i++) { const float a = 6.2832f * (float)i / 8, on = std::fmod((float)i / 8 + 1 - std::fmod(ui.time * 0.8f, 1.0f), 1.0f); c.box({r.x + 52 + std::cos(a) * 16 - 3, r.y + bh / 2 + std::sin(a) * 16 - 3, 6, 6}, bright.fade(0.2f + 0.8f * on), 3); }
    } else c.icon(Icon::Play, r.x + bw / 2 + 22 - tw / 2 - 34, r.y + bh / 2, 34 + 4 * k, ink);

    // what will be played
    std::string line = installed.ready ? std::string("PK: Out of the Shadows  \u00b7  ") + pk::kGameVersion : tr("The game is not installed yet", "Il gioco non è ancora installato"), more;
    if (installed.ready) {
        size_t on = 0;
        for (auto& m : mods.list) on += m.enabled && m.problems.empty();
        std::string card = saved.get("save_card");
        if (card == "memcard1") card = "PK";      // the name it gets when it is made
        for (auto& x : cards) if (x.id == saved.get("save_card")) card = x.title;
        more = std::string(tr("Memory card: ", "Memory card: ")) + card + "  \u00b7  " + (on == 0 ? std::string(tr("No mods in use", "Nessun mod in uso")) : on == 1 ? std::string(tr("1 mod in use", "1 mod in uso")) : std::to_string(on) + tr(" mods in use", " mod in uso"));
    }
    if (const std::string p = art_progress(); !p.empty()) more = p;
    if (note_left > 0) {
        const float a = std::min(1.0f, note_left * 2), nh = c.text_height(note, w - bw - 130, 16, true);
        Rect n = {40, h - 30 - nh - 24, w - bw - 80, nh + 24};
        c.box(n, (note_bad ? Color{0.3f, 0.03f, 0.08f, 0.95f} : Color{0, 0.2f, 0.12f, 0.95f}).fade(a), 10);
        c.frame(n, (note_bad ? red : bright).fade(a), 1.5f, 10);
        c.text(note, {n.x + 16, n.y + 12, n.w - 32, nh + 4}, 16, white.fade(a), Align::Left, true);
    } else {
        body(line, {48, h - 72, w - bw - 80, 24}, 17, white, Align::Left, true, true);
        if (!more.empty()) body(more, {48, h - 46, w - bw - 80, 22}, 15, soft, Align::Left, false, true);
    }
}

// --- first page --------------------------------------------------------------------------------------
void App::home() {
    Canvas& c = ui.c;
    const float w = c.width(), h = c.height();
    const float ring = std::min(500.0f, h - 230), sway = std::sin(ui.time * 0.7f) * 5, ry = 92 + (h - 210 - ring) / 2 + sway;
    c.picture("ring", {26, ry, ring, ring});
    const Rect area = {500, 100, w - 548, h - 230};
    if (!installed.ready) { installer(area); return; }

    const int n = (int)std::size(kFacts);
    if (fact_age > 16 && !ui.dialog && !ui.hovered("fact<") && !ui.hovered("fact>")) { fact = (fact + 1) % n; fact_age = 0; }
    const Fact& f = kFacts[fact];
    const float a = std::min(1.0f, fact_age * 2.5f), slide = (1 - a) * 24, ph = area.h - 190;
    const Rect pic = {area.x, area.y, area.w, ph};
    c.box(pic, deep, 14);
    const float aspect = pic.w / pic.h, part_h = std::min(0.62f, 0.8f * 1707 / 896 / aspect), part_w = part_h * aspect * 896 / 1707, drift = 0.012f * std::sin(ui.time * 0.25f);
    c.picture(f.picture, pic, a, {std::min((1 - part_w) / 2 + 0.04f, 1 - part_w - 0.013f) + drift, 0.15f, part_w, part_h}, 14);
    c.frame(pic, edge, 2, 14);

    // the bar of the game's menu: what it is on the left, the chosen thing in yellow
    const Rect band = {40, area.y + ph + 16, w - 40, 50};
    c.fade(band, Color{0, 0.45f, 0.2f, 0.62f}, Color{0, 0.2f, 0.15f, 0.0f}, false);
    c.line(band.x, band.y, w, band.y, edge.fade(0.8f), 1.5f);
    c.line(band.x, band.y + band.h, w, band.y + band.h, edge.fade(0.8f), 1.5f);
    head(tr("DID YOU KNOW?", "LO SAPEVI?"), 60, band.y + 17, 17, bright);
    head(italian ? f.title_it : f.title_en, area.x + 4 + slide, band.y + 13, 25, yellow.fade(a), Align::Left, area.w - 20);
    body(italian ? f.text_it : f.text_en, {area.x + 4 + slide, band.y + band.h + 14, area.w - 8, 0}, 17.5f, white.fade(a));

    const float y = area.y + area.h - 18, dots = (float)n * 18, x = area.x + area.w - dots - 76;
    if (ui.small("fact<", {x, y - 4, 30, 30}, Icon::Left)) { fact = (fact + n - 1) % n; fact_age = 0; }
    if (ui.small("fact>", {x + dots + 40, y - 4, 30, 30}, Icon::Right)) { fact = (fact + 1) % n; fact_age = 0; }
    for (int i = 0; i < n; i++) {
        const float k = ui.ease("dot" + std::to_string(i), i == fact ? 1.0f : 0.0f), s = 6 + 4 * k;
        c.box({x + 44 + (float)i * 18 - s / 2, y + 11 - s / 2, s, s}, mix(edge.fade(0.6f), yellow, k), s / 2);
    }
}
void App::installer(Rect r) {
    Canvas& c = ui.c;
    ui.panel(r);
    float y = r.y + 30;
    head(tr("INSTALL THE GAME", "INSTALLA IL GIOCO"), r.x + 32, y, 28, yellow, Align::Left, r.w - 64);
    y += 52;
    y += body(tr("The game's data comes from your own disc image of PK: Out of the Shadows for the American PlayStation 2 (SLUS-20478), in CHD format. It is checked and copied inside this folder; the image itself is only read.",
                 "I dati del gioco vengono dalla tua immagine del disco di PK: Out of the Shadows per PlayStation 2 americana (SLUS-20478), in formato CHD. Viene controllata e copiata in questa cartella; l'immagine viene solo letta."), {r.x + 32, y, r.w - 64, 0}, 17.5f) + 18;
    if (installed.problem.find("not been installed") == std::string::npos) y += body(local(installed.problem), {r.x + 32, y, r.w - 64, 0}, 16, red, Align::Left, true) + 14;
    for (size_t i = 0; i < discs.size() && i < 2; i++) {
        const std::string name = pk::utf8(discs[i].filename());
        const Rect q = {r.x + 32, y, r.w - 64, 58};
        c.box(q, Color{0, 0.2f, 0.12f, 0.6f}, 10);
        c.frame(q, edge.fade(0.6f), 1, 10);
        body(name, {q.x + 16, q.y, q.w - 210, q.h}, 16, white, Align::Left, true, true);
        if (ui.button("install" + std::to_string(i), {q.x + q.w - 178, q.y + 9, 166, 40}, tr("INSTALL", "INSTALLA"))) install(discs[i]);
        y += 68;
    }
    if (ui.button("install:choose", {r.x + 32, y + 4, 300, 44}, tr("CHOOSE A CHD FILE", "SCEGLI UN FILE CHD"), true, discs.empty() ? edge : blue)) choose(Pick::Disc);
}

// --- mods -------------------------------------------------------------------------------------------------
void App::mods_page() {
    Canvas& c = ui.c;
    const Rect r = content();
    head("MODS", r.x, r.y + 6, 28, yellow);
    const float right = r.x + r.w;
    if (ui.button("mods:folder", {right - 190, r.y, 190, 40}, tr("OPEN FOLDER", "APRI CARTELLA"), true, blue)) open_folder(root / "mods");
    if (ui.button("mods:install-folder", {right - 402, r.y, 200, 40}, tr("ADD A FOLDER", "DA CARTELLA"), !running())) choose(Pick::ModFolder);
    if (ui.button("mods:install", {right - 614, r.y, 200, 40}, tr("ADD A ZIP", "DA FILE ZIP"), !running())) choose(Pick::ModZip);
    const Rect in = {r.x, r.y + 58, r.w, r.h - 58};
    if (mods.list.empty()) {
        ui.panel(in, 0.8f);
        c.icon(Icon::Puzzle, in.x + in.w / 2, in.y + in.h * 0.26f, 100, edge, 3.5f);
        head(tr("NO MODS YET", "ANCORA NESSUN MOD"), in.x + in.w / 2, in.y + in.h * 0.47f, 28, white, Align::Center);
        body(tr("A mod can change the game's pictures, sounds, music and level files, while your copy of the disc stays as it is. Add a .zip file or a folder, or drop it on this window.",
                "Un mod può cambiare immagini, suoni, musica e file dei livelli del gioco, mentre la tua copia del disco resta intatta. Aggiungi un file .zip o una cartella, oppure trascinali su questa finestra."),
             {in.x + in.w / 2 - 330, in.y + in.h * 0.58f, 660, 0}, 17.5f, soft, Align::Center);
        body(tr("How to make one: docs/MODDING_GUIDE.md", "Come crearne uno: docs/MODDING_GUIDE.md"), {in.x + in.w / 2 - 330, in.y + in.h * 0.83f, 660, 0}, 15, bright, Align::Center);
        return;
    }
    const float lw = in.w * 0.47f;
    body(tr("The mod higher in the list wins when two change the same thing.", "Se due mod cambiano la stessa cosa, vince quello più in alto."), {in.x, in.y, lw, 24}, 14.5f, soft, Align::Left, false, true);
    const Rect view = {in.x, in.y + 30, lw - 14, in.h - 30};
    const Rect list = ui.scroll("mod:", view, (float)mods.list.size() * 78 - 8);
    int act = -1, up = -1, down = -1;
    for (size_t i = 0; i < mods.list.size(); i++) {
        const pk::Mod& m = mods.list[i];
        const Rect row = {list.x, list.y + (float)i * 78, list.w, 70};
        const std::string id = "mod:" + m.id;
        if (ui.active(id, row)) mod_shown = m.id;
        const bool shown = m.id == mod_shown, bad = !m.broken.empty() || (m.enabled && !m.problems.empty());
        const float k = ui.ease(id, shown ? 1.0f : ui.hovered(id) ? 0.5f : 0.0f);
        c.box(row, mix(Color{0, 0.14f, 0.12f, 0.6f}, Color{0, 0.42f, 0.2f, 0.7f}, k), 10);
        c.frame(row, mix(edge.fade(0.4f), ui.by_keys && ui.focus == id ? yellow : bright, k), 1.5f, 10);
        body(std::to_string(i + 1), {row.x + 8, row.y, 28, row.h}, 17, soft, Align::Center, true, true);
        body(m.name.empty() ? pk::utf8(m.folder.filename()) : m.name, {row.x + 44, row.y + 11, row.w - 214, 26}, 18, m.enabled ? yellow : white, Align::Left, true, true);
        const std::string state = !m.broken.empty() ? tr("Cannot be read", "Non leggibile") : m.enabled && !m.problems.empty() ? tr("Left out: see why", "Escluso: vedi perché") : m.version + (m.author.empty() ? "" : "  \u00b7  " + m.author);
        if (bad) c.icon(Icon::Warning, row.x + 53, row.y + 49, 16, red, 1.6f);
        body(state, {row.x + (bad ? 68.0f : 44.0f), row.y + 38, row.w - 230, 22}, 14.5f, bad ? red : soft, Align::Left, false, true);
        if (ui.small("mod:" + m.id + ":up", {row.x + row.w - 152, row.y + 18, 34, 34}, Icon::Up, i > 0 && !running())) up = (int)i;
        if (ui.small("mod:" + m.id + ":down", {row.x + row.w - 118, row.y + 18, 34, 34}, Icon::Down, i + 1 < mods.list.size() && !running())) down = (int)i;
        if (ui.toggle("mod:" + m.id + ":on", {row.x + row.w - 72, row.y + 20, 58, 30}, m.enabled, m.broken.empty() && !running())) act = (int)i;
    }
    ui.unscroll("mod:");
    if (act >= 0) mods.enable((size_t)act, !mods.list[(size_t)act].enabled);
    if (up > 0) mods.move((size_t)up, (size_t)up - 1);
    if (down >= 0) mods.move((size_t)down, (size_t)down + 1);
    if (act >= 0 || up > 0 || down >= 0) { if (!mods.save()) tell(tr("config/mods.json could not be written.", "Non è stato possibile scrivere config/mods.json."), true); mods_changed(); }
    for (size_t i = 0; i < mods.list.size(); i++) if (mods.list[i].id == mod_shown) { mod_details({in.x + lw + 8, in.y, in.w - lw - 8, in.h}, i); break; }
}
void App::mod_details(Rect r, size_t i) {
    Canvas& c = ui.c;
    const pk::Mod m = mods.list[i];
    ui.panel(r);
    const float x = r.x + 24, w = r.w - 48;
    float bottom = r.y + r.h - 58;
    if (ui.button("mod:remove", {x, bottom, 160, 40}, tr("REMOVE", "RIMUOVI"), !running(), red)) {
        ask({tr("Remove this mod?", "Rimuovere questo mod?"), (m.name.empty() ? m.id : m.name) + "\n" + tr("Its folder will be deleted.", "La sua cartella verrà eliminata."),
             {{tr("Remove", "Rimuovi"), [this, id = m.id] {
                   for (size_t k = 0; k < mods.list.size(); k++) if (mods.list[k].id == id) { std::string t; const bool ok = mods.remove(k, t); mods_changed(); tell(local(t) + ".", !ok); break; }
               }, red}, {tr("Cancel", "Annulla"), [] {}, blue}}});
    }
    if (ui.button("mod:open", {x + 172, bottom, 190, 40}, tr("OPEN FOLDER", "APRI CARTELLA"), true, blue)) open_folder(m.folder);

    static float tall = 0;
    const Rect view = {x, r.y + 18, w, bottom - r.y - 30};
    const Rect in = ui.scroll("details", view, tall);
    float y = in.y;
    head(m.name.empty() ? m.id : m.name, x, y + 4, 24, yellow, Align::Left, w);
    y += 40;
    if (!m.broken.empty()) y += body(local(m.broken), {x, y, w, 0}, 16, red, Align::Left, true) + 10;
    else {
        y += body(std::string(tr("Version ", "Versione ")) + m.version + (m.author.empty() ? "" : std::string(tr(" by ", " di ")) + m.author), {x, y, w, 0}, 15, soft) + 8;
        if (!m.description.empty()) y += body(m.description, {x, y, w, 0}, 16.5f) + 12;
        for (auto& p : m.problems) if (m.enabled || p.find("another version") != std::string::npos || p.find("not installed") != std::string::npos) y += body(capital(local(p)), {x, y, w, 0}, 15.5f, m.enabled ? red : soft, Align::Left, true) + 6;
        for (auto& o : m.options) {
            body(o.name, {x, y, w * 0.45f, 36}, 16, white, Align::Left, true, true);
            const std::string now = m.option(o);
            size_t k = 0;
            for (size_t q = 0; q < o.choices.size(); q++) if (o.choices[q].id == now) k = q;
            if (int d = ui.stepper("option:" + o.id, {x + w * 0.47f, y, w * 0.53f, 36}, o.choices[k].name, !running())) {
                mods.list[i].chosen[o.id] = o.choices[(k + o.choices.size() + (size_t)(d + (int)o.choices.size())) % o.choices.size()].id;
                mods.save();
                mods_changed();
            }
            y += 46;
        }
        auto fact_line = [&](const char* what, const std::string& value) { y += std::max(body(what, {x, y, 150, 0}, 14.5f, bright, Align::Left, true), body(value, {x + 154, y, w - 154, 0}, 14.5f, soft)) + 5; };
        fact_line(tr("Made for", "Creato per"), (m.game.empty() ? std::string(tr("any version of the game", "qualsiasi versione del gioco")) : m.game) + (m.engine.empty() ? "" : std::string(tr(", port ", ", port ")) + m.engine + "+"));
        std::string s;
        for (auto& n : m.needs) s += (s.empty() ? "" : ", ") + n.id + (n.version.empty() ? "" : " " + n.version + "+");
        fact_line(tr("Needs", "Richiede"), s.empty() ? tr("nothing else", "nient'altro") : s);
        if (!m.clashes.empty()) { s.clear(); for (auto& n : m.clashes) s += (s.empty() ? "" : ", ") + n; fact_line(tr("Conflicts with", "In conflitto con"), s); }
        if (m.enabled) {
            size_t wins = 0, loses = 0;
            std::string by;
            for (auto& [t, who] : overlaps) for (size_t q = 0; q < who.size(); q++) if (who[q] == m.name) { if (q) { loses++; if (by.find(who[0]) == std::string::npos) by += (by.empty() ? "" : ", ") + who[0]; } else wins++; }
            if (wins) y += body(std::to_string(wins) + (wins == 1 ? tr(" file also comes from a mod below: this one wins.", " file è fornito anche da un mod più in basso: vince questo.") : tr(" files also come from mods below: this one wins.", " file sono forniti anche da mod più in basso: vince questo.")), {x, y + 4, w, 0}, 14.5f, olive, Align::Left, true) + 8;
            if (loses) y += body(std::to_string(loses) + (loses == 1 ? tr(" file is replaced by: ", " file è sostituito da: ") : tr(" files are replaced by: ", " file sono sostituiti da: ")) + by, {x, y + 4, w, 0}, 14.5f, pink, Align::Left, true) + 8;
        }
    }
    tall = y - in.y;
    ui.unscroll("details");
    (void)c;
}

// --- saves ---------------------------------------------------------------------------------------------------
void App::saves_page() {
    Canvas& c = ui.c;
    const Rect r = content();
    head(tr("SAVES", "SALVATAGGI"), r.x, r.y + 6, 28, yellow);
    const float right = r.x + r.w;
    if (ui.button("saves:import", {right - 180, r.y, 180, 40}, tr("IMPORT", "IMPORTA"), true, blue)) choose(Pick::SaveIn);
    if (ui.button("saves:new", {right - 392, r.y, 200, 40}, tr("NEW CARD", "NUOVA SCHEDA"))) {
        entry = "PK " + std::to_string(cards.size() + 1);
        ask({tr("New memory card", "Nuova memory card"), tr("Give it a name. Each card holds up to eight games.", "Dalle un nome. Ogni scheda contiene fino a otto partite."),
             {{tr("Create", "Crea"), [this] {
                   std::string id, m;
                   if (!pk::Saves(root).create(entry, id, m)) { complain(tr("Not created", "Non creata"), local(m)); return; }
                   card_shown = id;
                   read_saves();
                   tell(tr("The card was created. Choose \"Use this card\" to play with it.", "Scheda creata. Scegli \"Usa questa scheda\" per giocarci."));
               }}, {tr("Cancel", "Annulla"), [] {}, blue}}, true});
    }
    const Rect in = {r.x, r.y + 58, r.w, r.h - 58};
    if (cards.empty()) {
        ui.panel(in, 0.8f);
        head(tr("NO MEMORY CARD YET", "ANCORA NESSUNA MEMORY CARD"), in.x + in.w / 2, in.y + in.h * 0.4f, 26, white, Align::Center);
        body(tr("One is made for you the first time you play. You can also create or import one now.", "Ne viene creata una al primo avvio del gioco. Puoi anche crearne o importarne una adesso."), {in.x + in.w / 2 - 300, in.y + in.h * 0.52f, 600, 0}, 17, soft, Align::Center);
        return;
    }
    const float lw = in.w * 0.38f;
    const Rect list = ui.scroll("card:", {in.x, in.y, lw - 14, in.h}, (float)cards.size() * 84 - 8);
    std::string next;
    for (size_t i = 0; i < cards.size(); i++) {
        const pk::Card& x = cards[i];
        const Rect row = {list.x, list.y + (float)i * 84, list.w, 76};
        const std::string id = "card:" + x.id;
        if (ui.active(id, row)) next = x.id;
        const float k = ui.ease(id, x.id == card_shown ? 1.0f : ui.hovered(id) ? 0.5f : 0.0f);
        c.box(row, mix(Color{0, 0.14f, 0.12f, 0.6f}, Color{0, 0.42f, 0.2f, 0.7f}, k), 10);
        c.frame(row, mix(edge.fade(0.4f), ui.by_keys && ui.focus == id ? yellow : bright, k), 1.5f, 10);
        const bool used = x.id == saved.get("save_card");
        body(x.title, {row.x + 18, row.y + 12, row.w - (used ? 130.0f : 36.0f), 28}, 19, used ? yellow : white, Align::Left, true, true);
        if (used) { c.icon(Icon::Check, row.x + row.w - 88, row.y + 26, 18, bright, 2.6f); body(tr("in use", "in uso"), {row.x + row.w - 74, row.y + 12, 64, 28}, 14.5f, bright, Align::Left, true, true); }
        const std::string s = !x.problem.empty() ? tr("Damaged save", "Salvataggio danneggiato") : !x.used ? tr("Empty", "Vuota")
                            : std::to_string(x.games.size()) + (x.games.size() == 1 ? tr(" game", " partita") : tr(" games", " partite")) + "  \u00b7  " + x.time;
        body(s, {row.x + 18, row.y + 42, row.w - 36, 22}, 14.5f, x.problem.empty() ? soft : red, Align::Left, false, true);
    }
    ui.unscroll("card:");
    if (!next.empty() && next != card_shown) { card_shown = next; read_saves(); }
    for (auto& x : cards) if (x.id == card_shown) { card_details({in.x + lw + 8, in.y, in.w - lw - 8, in.h}, pk::Card(x)); break; }
}
void App::card_details(Rect r, const pk::Card& x) {
    Canvas& c = ui.c;
    ui.panel(r);
    const float left = r.x + 22, w = r.w - 44;
    const bool used = x.id == saved.get("save_card");
    head(x.title, left, r.y + 20, 24, yellow, Align::Left, w - 230);
    if (ui.button("card:use", {left + w - 210, r.y + 12, 210, 38}, used ? tr("IN USE", "IN USO") : tr("USE THIS CARD", "USA QUESTA SCHEDA"), !used && !running())) {
        draft = saved;
        draft.set("save_card", x.id);
        if (apply()) tell(tr("The next game starts with this card.", "La prossima partita userà questa scheda."));
    }
    float y = r.y + 62;
    const float half = (r.h - 170) * 0.55f;
    // games on it
    if (!x.problem.empty()) body(local(x.problem) + ". " + tr("Restore a backup to use it again.", "Ripristina una copia per usarlo di nuovo."), {left, y, w, 0}, 16, red, Align::Left, true);
    else if (x.games.empty()) body(tr("Nothing has been saved on this card yet.", "Su questa scheda non c'è ancora nessun salvataggio."), {left, y, w, 0}, 16, soft);
    else {
        const float rw = (w - 12) / 2, rh = 46;
        const Rect in = ui.scroll("games", {left, y, w, half}, (float)((x.games.size() + 1) / 2) * (rh + 6));
        for (size_t i = 0; i < x.games.size(); i++) {
            const pk::SavedGame& g = x.games[i];
            const Rect q = {in.x + (float)(i % 2) * (rw + 12), in.y + (float)(i / 2) * (rh + 6), rw, rh};
            c.box(q, Color{0, 0.2f, 0.14f, 0.6f}, 8);
            if ((int)i == x.last) c.frame(q, bright.fade(0.8f), 1.2f, 8);
            head(g.name, q.x + 14, q.y + 15, 17, (int)i == x.last ? yellow : white, Align::Left, 70);
            body(g.levels >= 13 ? std::string(tr("Finished", "Finita")) : std::string(tr("Level ", "Livello ")) + pk::level_name(g.levels), {q.x + 90, q.y, 120, q.h}, 15, white, Align::Left, false, true);
            c.picture("pink", {q.x + q.w - 82, q.y + 12, 22, 22});
            body(std::to_string(g.items) + "/60", {q.x + q.w - 56, q.y, 54, q.h}, 15, pink, Align::Left, true, true);
        }
        ui.unscroll("games");
    }
    // backups
    y += half + 12;
    c.line(left, y, left + w, y, edge.fade(0.5f), 1);
    body(tr("Backups", "Copie di sicurezza"), {left, y + 6, w, 24}, 16, bright, Align::Left, true, true);
    const float by = y + 34, bh = r.y + r.h - 62 - by;
    if (backups.empty()) body(tr("None yet. One is made by itself before every session.", "Ancora nessuna. Ne viene fatta una da sola prima di ogni sessione."), {left, by, w, 0}, 15, soft);
    else {
        const Rect in = ui.scroll("backup:", {left, by, w, bh}, (float)backups.size() * 38);
        for (size_t i = 0; i < backups.size(); i++) {
            const pk::Backup b = backups[i];
            const float ry = in.y + (float)i * 38;
            const std::string id = "backup:" + std::to_string(i);
            body(b.time + "  \u00b7  " + (b.content.games.size() == 1 ? tr("1 game", "1 partita") : std::to_string(b.content.games.size()) + tr(" games", " partite")) + (b.automatic ? tr("  \u00b7  automatic", "  \u00b7  automatica") : ""), {left, ry, w - 270, 34}, 15, white, Align::Left, false, true);
            if (ui.button(id + ":restore", {left + w - 262, ry + 2, 142, 30}, tr("RESTORE", "RIPRISTINA")) && !in_use(x.id))
                ask({tr("Restore this backup?", "Ripristinare questa copia?"), b.time + "\n" + tr("It takes the place of what is on the card now. A backup of that is kept.", "Prende il posto di ciò che è ora sulla scheda, di cui resta una copia di sicurezza."),
                     {{tr("Restore", "Ripristina"), [this, id = x.id, b] { std::string m; const bool ok = pk::Saves(root).restore(id, b, m); read_saves(); tell(local(m) + ".", !ok); }}, {tr("Cancel", "Annulla"), [] {}, blue}}});
            if (ui.button(id + ":delete", {left + w - 112, ry + 2, 108, 30}, tr("DELETE", "ELIMINA"), true, red))
                ask({tr("Delete this backup?", "Eliminare questa copia?"), b.time + "\n" + tr("This cannot be undone.", "Non si può annullare."),
                     {{tr("Delete", "Elimina"), [this, b] { std::string m; const bool ok = pk::Saves(root).remove_backup(b, m); read_saves(); tell(local(m) + ".", !ok); }, red}, {tr("Cancel", "Annulla"), [] {}, blue}}});
        }
        ui.unscroll("backup:");
    }
    // what can be done with it
    const float bw = (w - 36) / 4, yy = r.y + r.h - 52;
    if (ui.button("card:backup", {left, yy, bw, 38}, tr("BACK UP", "COPIA ORA"), x.used)) { std::string m; const bool ok = pk::Saves(root).backup(x.id, false, m); read_saves(); tell(local(m) + ".", !ok); }
    if (ui.button("card:export", {left + (bw + 12), yy, bw, 38}, tr("EXPORT", "ESPORTA"), x.used, blue)) choose(Pick::SaveOut);
    if (ui.button("card:rename", {left + (bw + 12) * 2, yy, bw, 38}, tr("RENAME", "RINOMINA"), true, blue)) {
        entry = x.title;
        ask({tr("New name", "Nuovo nome"), tr("Only the name shown here changes.", "Cambia solo il nome mostrato qui."),
             {{tr("Rename", "Rinomina"), [this, id = x.id] { if (!pk::Saves(root).rename(id, entry)) tell(tr("The name was not changed.", "Il nome non è stato cambiato."), true); read_saves(); }}, {tr("Cancel", "Annulla"), [] {}, blue}}, true});
    }
    if (ui.button("card:delete", {left + (bw + 12) * 3, yy, bw, 38}, tr("DELETE", "ELIMINA"), true, red) && !in_use(x.id))
        ask({tr("Delete this card?", "Eliminare questa scheda?"), x.title + "\n" + (x.used ? tr("Its games leave this list. A backup stays in saves/backups.", "Le sue partite spariscono da questo elenco. Una copia resta in saves/backups.") : tr("It is empty.", "È vuota.")),
             {{tr("Delete", "Elimina"), [this, id = x.id] {
                   std::string m;
                   const bool ok = pk::Saves(root).remove(id, m);
                   read_saves();
                   if (ok && saved.get("save_card") == id) {       // the game needs one: the first that is left, or a new one
                       draft = saved;
                       draft.set("save_card", cards.empty() ? "memcard1" : cards[0].id);
                       apply();
                   }
                   tell(local(m) + ".", !ok);
               }, red}, {tr("Cancel", "Annulla"), [] {}, blue}}});
}

// --- settings ------------------------------------------------------------------------------------------------------
void App::settings() {
    const Rect r = content();
    head(tr("SETTINGS", "IMPOSTAZIONI"), r.x, r.y + 6, 28, yellow);
    const char* names[] = {tr("DISPLAY", "SCHERMO"), tr("GRAPHICS", "GRAFICA"), tr("SOUND", "AUDIO"), tr("KEYBOARD", "TASTIERA"), "MOUSE", "CONTROLLER", tr("GENERAL", "GENERALE"), tr("CAMERA", "TELECAMERA")};
    float y = r.y + 58;
    for (int i : {0, 1, 7, 2, 3, 4, 5, 6}) {
        const std::string id = "tab:" + std::to_string(i);
        const Rect q = {r.x, y, 200, 46};
        if (ui.active(id, q)) { tab = i; }
        const float k = ui.ease(id, tab == i ? 1.0f : ui.hovered(id) ? 0.5f : 0.0f);
        ui.c.fade(q, edge.fade(0.55f * k + 0.08f), edge.fade(0.05f), false, 8);
        if (tab == i) ui.c.box({q.x, q.y + 8, 4, q.h - 16}, yellow, 2);
        head(names[i], q.x + 18, q.y + 15, 16, mix(soft, yellow, k), Align::Left, 172);
        y += 52;
    }
    const Rect in = {r.x + 220, r.y + 58, r.w - 220, r.h - 58 - 54};
    ui.panel(in);
    setting_rows(in);
    const float by = r.y + r.h - 42, right = r.x + r.w;
    if (ui.button("settings:reset", {right - 640, by, 230, 42}, tr("RESTORE DEFAULTS", "VALORI INIZIALI"), true, red))
        ask({tr("Restore the defaults?", "Ripristinare i valori iniziali?"), tr("All settings and controls go back to their first values. Your saves and mods are not touched.", "Tutte le impostazioni e i comandi tornano ai valori iniziali. Salvataggi e mod non vengono toccati."),
             {{tr("Restore", "Ripristina"), [this] { const std::string card = saved.get("save_card"); draft.reset(); draft.set("save_card", card); apply(); }, red}, {tr("Cancel", "Annulla"), [] {}, blue}}});
    if (ui.button("settings:cancel", {right - 398, by, 190, 42}, tr("CANCEL", "ANNULLA"), changed(), blue)) { draft = saved; choose_language(); }
    if (ui.button("settings:apply", {right - 196, by, 196, 42}, tr("APPLY", "APPLICA"), changed())) apply();
    if (changed()) body(tr("Changes not applied yet", "Modifiche non ancora applicate"), {r.x, by, r.w - 660, 42}, 15, yellow, Align::Left, true, true);
}
void App::setting_rows(Rect r) {
    struct Choice { std::string value, name; };
    const Rect view = r.in(20);
    static float tall[8] = {};
    const Rect in = ui.scroll("set" + std::to_string(tab) + ":", view, tall[tab]);
    float y = in.y;
    const float x = in.x, w = in.w, cx = x + w * 0.5f, cw = w * 0.5f - 4;
    const std::string pre = "set" + std::to_string(tab) + ":";
    const float row = tab == 0 ? 49.0f : 60.0f;                 // the first page shows all of its rows at once
    auto label = [&](const char* name, const char* help) {
        body(name, {x, y + (help ? 0.0f : 7.0f), w * 0.48f, 24}, 17, white, Align::Left, true, true);
        if (help) body(help, {x, y + 23, w * 0.48f, 0}, 13.5f, soft);
    };
    auto pick = [&](const char* key, const char* name, const char* help, std::vector<Choice> list) {
        label(name, help);
        const std::string now = draft.get(key);
        size_t k = list.size();
        for (size_t i = 0; i < list.size(); i++) if (list[i].value == now) k = i;
        if (k == list.size()) list.push_back({now, now});       // a value written by hand in the file
        if (int d = ui.stepper(pre + key, {cx, y, cw, 38}, list[k].name)) draft.set(key, list[(k + list.size() + (size_t)(d + (int)list.size())) % list.size()].value);
        y += row;
    };
    auto flag = [&](const char* key, const char* name, const char* help) {
        label(name, help);
        if (ui.toggle(pre + key, {cx, y + 3, 62, 32}, draft.on(key))) draft.set(key, draft.on(key) ? "0" : "1");
        body(draft.on(key) ? tr("On", "Sì") : tr("Off", "No"), {cx + 76, y + 3, 60, 32}, 16, draft.on(key) ? yellow : soft, Align::Left, true, true);
        y += row;
    };
    auto slide = [&](const char* key, const char* name, const char* help, float most) {
        label(name, help);
        float v = std::clamp((float)draft.number(key) / most, 0.0f, 1.0f);
        if (ui.slider(pre + key, {cx, y + 2, cw - 70, 34}, v, (int)std::lround(most * 20))) { char t[16]; snprintf(t, sizeof t, "%g", std::round(v * most * 1000) / 1000); draft.set(key, t); }
        body(std::to_string((int)std::lround(draft.number(key) * 100)) + "%", {cx + cw - 58, y + 2, 58, 34}, 16, yellow, Align::Right, true, true);
        y += row;
    };
    if (tab == 0) {
        label(tr("Window", "Finestra"), tr("Alt+Enter or F11 changes it while playing", "Alt+Invio o F11 la cambia mentre giochi"));
        const bool full = draft.on("fullscreen");
        if (ui.stepper(pre + "fullscreen", {cx, y, cw, 38}, full ? tr("Full screen, borderless", "Schermo intero senza bordi") : tr("Window", "Finestra"))) draft.set("fullscreen", full ? "0" : "1");
        y += row;
        label(tr("Window size", "Dimensione della finestra"), full ? tr("Full screen uses the screen's own size", "A schermo intero si usa quella dello schermo") : nullptr);
        std::vector<std::pair<int, int>> list = sizes;
        const std::pair<int, int> now{(int)draft.number("window_width"), (int)draft.number("window_height")};
        if (std::find(list.begin(), list.end(), now) == list.end()) list.push_back(now);
        std::sort(list.begin(), list.end());
        const size_t k = size_t(std::find(list.begin(), list.end(), now) - list.begin());
        if (int d = ui.stepper(pre + "size", {cx, y, cw, 38}, std::to_string(now.first) + " \u00d7 " + std::to_string(now.second), !full)) {
            const auto& s = list[(k + list.size() + (size_t)(d + (int)list.size())) % list.size()];
            draft.set("window_width", std::to_string(s.first));
            draft.set("window_height", std::to_string(s.second));
        }
        y += row;
        std::vector<Choice> screens = {{"0", tr("Main screen", "Schermo principale")}};
        for (size_t i = 0; i < monitors.size(); i++) screens.push_back({std::to_string(i + 1), monitors[i]});
        pick("monitor", tr("Screen", "Schermo"), nullptr, screens);
        pick("aspect_ratio", tr("Shape of the picture", "Proporzioni dell'immagine"), tr("Wider shapes show more of the world", "Quelle più larghe mostrano più mondo"), {{"auto", tr("As the window", "Come la finestra")}, {"4:3", "4:3"}, {"16:10", "16:10"}, {"16:9", "16:9"}, {"32:15", "32:15"}});
        pick("frame_rate", tr("Pictures per second", "Fotogrammi al secondo"), tr("The game itself always runs at 60 steps", "Il gioco avanza sempre a 60 passi"), {{"auto", tr("As the screen", "Come lo schermo")}, {"60", "60"}, {"75", "75"}, {"90", "90"}, {"120", "120"}, {"144", "144"}, {"165", "165"}, {"240", "240"}, {"1000", tr("No limit (1000)", "Senza limite (1000)")}});
        flag("vsync", "V-Sync", tr("No torn pictures", "Evita immagini spezzate"));
        pick("button_prompts", tr("Buttons shown in the game", "Pulsanti mostrati nel gioco"), tr("Automatic changes the moment you switch", "Automatici: cambiano appena cambi dispositivo"), {{"auto", tr("Automatic", "Automatici")}, {"xbox", tr("Xbox controller", "Controller Xbox")}, {"keyboard", tr("Keyboard and mouse", "Tastiera e mouse")}, {"console", tr("As on the console", "Come sulla console")}});
    } else if (tab == 1) {
        pick("render_scale", tr("Detail", "Dettaglio"), tr("Times the console's 640 × 448", "Volte la risoluzione della console, 640 × 448"), {{"auto", tr("As the window", "Come la finestra")}, {"1", tr("1× (as the console)", "1× (come la console)")}, {"2", "2×"}, {"3", "3×"}, {"4", "4×"}, {"6", "6×"}, {"8", "8×"}});
        pick("texture_filter", tr("Textures", "Texture"), tr("Clearer keeps distant surfaces sharp", "Più nitide anche in lontananza"), {{"original", tr("As the console", "Come la console")}, {"sharp", tr("Clearer", "Più nitide")}, {"pixel", tr("Visible pixels", "Pixel visibili")}});
        pick("view_distance", tr("Render distance", "Distanza di rendering"), tr("How far away coins and objects keep moving", "Fin dove monete e oggetti continuano a muoversi"), {{"1", tr("As the console", "Come la console")}, {"2", tr("2× farther", "2× più lontano")}, {"4", tr("4× farther", "4× più lontano")}, {"0", tr("No limit", "Senza limite")}});
        flag("sharp_signs", tr("Sharper signs and text", "Scritte e pannelli più nitidi"), tr("Panels, numbers and letters with clean edges", "Pannelli, numeri e lettere dai bordi puliti"));
        flag("tv_softness", tr("Television softness", "Morbidezza da televisore"), tr("The console mixes each line with the next", "La console mescola ogni riga con la successiva"));
        flag("videos", tr("Films", "Filmati"), tr("Off skips the opening and closing films", "No salta i filmati iniziali e finali"));
    } else if (tab == 7) {
        const bool open = draft.get("camera") == "free";
        label(tr("Free camera", "Telecamera libera"), tr("Turn it as you like. The game may break", "Girala come vuoi. Il gioco potrebbe rompersi"));
        if (ui.toggle(pre + "camera", {cx, y + 3, 62, 32}, open)) draft.set("camera", open ? "original" : "free");
        body(open ? tr("On", "Sì") : tr("Off", "No"), {cx + 76, y + 3, 60, 32}, 16, open ? yellow : soft, Align::Left, true, true);
        y += 60;
        slide("camera_speed", tr("Speed with the stick", "Velocità con la levetta"), nullptr, 3);
        flag("camera_invert", tr("Stick up and down swapped", "Levetta: su e giù invertiti"), nullptr);
        body(tr("Right stick, or the mouse after a click in the game's window. Forward is always away from the camera. It stays inside walls. While you lock on a target, look around or watch a scene the game has it, and the stick or the mouse changes target; afterwards it is yours again. Off, the camera follows the level as on the console. The speed of the mouse is in its own page.",
                "Levetta destra, oppure mouse dopo un clic nella finestra del gioco. Avanti è sempre lontano dalla telecamera. Resta dentro i muri. Mentre agganci un bersaglio, ti guardi intorno o guardi una scena la tiene il gioco, e levetta o mouse cambiano bersaglio; poi torna tua. Se è spenta, segue il livello come sulla console. La velocità del mouse è nella sua pagina."), {x, y, w, 0}, 14.5f, soft);
        y += 90;
    } else if (tab == 2) {
        slide("volume_master", tr("Volume", "Volume"), nullptr, 1);
        slide("volume_music", tr("Music", "Musica"), nullptr, 1);
        slide("volume_effects", tr("Effects and voices", "Effetti e voci"), nullptr, 1);
        std::vector<Choice> list = {{"auto", tr("Chosen by Windows", "Scelta da Windows")}};
        for (auto& s : sounds) list.push_back({s, s});
        pick("audio_device", tr("Sound device", "Uscita audio"), nullptr, list);
    } else if (tab == 4) {
        flag("mouse", tr("Use the mouse", "Usa il mouse"), tr("Turns the free camera, looks around, changes target", "Gira la telecamera libera, guarda intorno, cambia bersaglio"));
        slide("mouse_speed", tr("Speed", "Velocità"), nullptr, 3);
        flag("mouse_invert", tr("Up and down swapped", "Su e giù invertiti"), nullptr);
        const std::vector<Choice> what = {{"none", tr("Nothing", "Niente")}, {"square", tr("Fire, action", "Spara, azione")}, {"cross", tr("Jump", "Salta")}, {"r2", tr("Lock on a target", "Aggancia un bersaglio")}, {"l2", tr("Next target", "Bersaglio successivo")}, {"r1", tr("Look around", "Guardati intorno")}, {"circle", tr("Change outfit", "Cambia costume")}, {"triangle", tr("Back, cancel", "Indietro, annulla")}};
        pick("mouse_left", tr("Left button", "Tasto sinistro"), nullptr, what);
        pick("mouse_right", tr("Right button", "Tasto destro"), nullptr, what);
        pick("mouse_middle", tr("Wheel button", "Tasto della rotella"), nullptr, what);
        body(tr("Click once in the game's window to use the mouse; Esc gives it back. While you lock on a target, a swipe to the left or right picks the next one.", "Fai clic nella finestra del gioco per usare il mouse; Esc lo libera. Mentre agganci un bersaglio, un colpo a sinistra o a destra sceglie il successivo."), {x, y, w, 0}, 14.5f, soft);
        y += 48;
    } else if (tab == 3 || tab == 5) {
        const bool pad = tab == 5;
        if (pad) {
            std::vector<Choice> which = {{"auto", tr("The first one", "Il primo collegato")}};
            for (auto& p : pads) which.push_back({p, p});
            pick("controller", "Controller", pads.empty() ? tr("None is connected now", "Ora non ce n'è nessuno collegato") : nullptr, which);
            slide("stick_dead_zone", tr("Stick dead zone", "Zona morta delle levette"), tr("Raise it if the hero moves by itself", "Alzala se l'eroe si muove da solo"), 0.9f);
            flag("rumble", tr("Vibration", "Vibrazione"), nullptr);
        }
        struct Row { const char *key, *en, *it; };
        static const Row rows[] = {{"cross", "Jump, confirm, skip", "Salta, conferma, salta scene"}, {"square", "Fire, action", "Spara, azione"}, {"r2", "Lock on a target", "Aggancia bersaglio"}, {"l2", "Next target", "Bersaglio successivo"}, {"r1", "Look around", "Guardati intorno"}, {"circle", "Change outfit", "Cambia costume"}, {"triangle", "Back, cancel", "Indietro, annulla"},
            {"start", "Pause, start", "Pausa, start"}, {"up", "Menus: up", "Menu: su"}, {"down", "Menus: down", "Menu: giù"}, {"left", "Menus: left", "Menu: sinistra"}, {"right", "Menus: right", "Menu: destra"},
            {"stick_up", "Move: forward", "Movimento: avanti"}, {"stick_down", "Move: back", "Movimento: indietro"}, {"stick_left", "Move: left", "Movimento: sinistra"}, {"stick_right", "Move: right", "Movimento: destra"},
            {"look_up", "Camera, target: up", "Visuale, bersaglio: su"}, {"look_down", "Camera, target: down", "Visuale, bersaglio: giù"}, {"look_left", "Camera, target: left", "Visuale, bersaglio: sinistra"}, {"look_right", "Camera, target: right", "Visuale, bersaglio: destra"}};
        body(pad ? tr("Choose an action, then press the button on the controller. Names are those of an Xbox controller; the sticks are always the sticks. LB, View and pressing a stick are free: the game does not use them.", "Scegli un'azione, poi premi il tasto sul controller. I nomi sono quelli di un controller Xbox; le levette restano le levette. LB, View e la pressione delle levette sono liberi: il gioco non li usa.")
                 : tr("Choose an action, then press the key for it.", "Scegli un'azione, poi premi il tasto da usare."), {x, y, w, 0}, 14.5f, soft);
        y += 46;
        const float cw2 = (w - 16) / 2;
        const int count = pad ? 12 : 20;
        for (int i = 0; i < count; i++) {
            const std::string key = std::string(pad ? "pad_" : "key_") + rows[i].key, id = pre + key;
            const Rect q = {x + (float)(i % 2) * (cw2 + 16), y + (float)(i / 2) * 44, cw2, 38};
            if (ui.active(id, q)) capture = key;
            const float k = ui.ease(id, ui.hovered(id) || capture == key ? 1.0f : 0.0f);
            ui.c.box(q, mix(Color{0, 0.14f, 0.1f, 0.6f}, Color{0, 0.4f, 0.2f, 0.7f}, k), 8);
            ui.c.frame(q, mix(edge.fade(0.35f), yellow, k), 1, 8);
            body(italian ? rows[i].it : rows[i].en, {q.x + 12, q.y, q.w * 0.56f, q.h}, 15.5f, white, Align::Left, false, true);
            body(capture == key ? "..." : pad ? pad_name(draft.get(key)) : draft.get(key), {q.x + q.w * 0.55f, q.y, q.w * 0.45f - 12, q.h}, 15.5f, yellow, Align::Right, true, true);
        }
        y += (float)((count + 1) / 2) * 44;
    } else {
        pick("language", tr("Language of the launcher", "Lingua del launcher"), tr("The game has its own language menu", "Il gioco ha il suo menu delle lingue"), {{"auto", tr("As Windows", "Come Windows")}, {"en", "English"}, {"it", "Italiano"}});
        choose_language();
        flag("achievements", tr("Achievements", "Obiettivi"), tr("They unlock while you play. No account needed", "Si sbloccano mentre giochi. Non serve un account"));
        {
            const int n = known.items.empty() ? own.unlocked() : known.unlocked();
            bool some = !here.own.empty() || !here.site.empty();
            for (auto& i : known.items) some |= i.unlocked || !i.progress.empty();
            const std::string have = running() ? tr("Close the game first", "Prima chiudi il gioco") : n == 1 ? tr("1 unlocked", "1 sbloccato") : std::to_string(n) + tr(" unlocked", " sbloccati");
            label(tr("Achievement data", "Dati degli obiettivi"), have.c_str());
            if (ui.button(pre + "erase", {cx, y, 220, 40}, tr("ERASE ALL", "CANCELLA TUTTO"), !running() && some, red)) ask_erase();
            y += row;
        }
        flag("dump_assets", tr("Copy textures and sounds", "Copia texture e suoni"), tr("For making mods: while playing, they go to cache/dump", "Per creare mod: mentre giochi vanno in cache/dump"));
        y += 10;
        body(std::string("PK Port ") + pk::kEngineVersion + tr(", unofficial. It runs the original game's code, translated for Windows, with your own copy of the data.", ", non ufficiale. Esegue il codice originale del gioco, tradotto per Windows, con la tua copia dei dati."), {x, y, w, 0}, 14.5f, soft);
        y += 50;
        if (ui.button(pre + "logs", {x, y, 240, 40}, tr("OPEN THE LOGS", "APRI I REGISTRI"), true, blue)) open_folder(root / "logs");
        y += 50;
    }
    tall[tab < 0 ? 0 : tab] = y - in.y;
    ui.unscroll("");
}

// --- above everything ------------------------------------------------------------------------------------------------
void App::overlay() {
    Canvas& c = ui.c;
    const float w = c.width(), h = c.height();
    static float waited = 0;
    waited = busy() ? waited + ui.dt : 0;
    const float dark = ui.ease("dark", !dialogs.empty() || waited > 0.3f || capturing() ? 1.0f : 0.0f, 14);
    if (dark > 0) c.box({0, 0, w, h}, deep.fade(0.72f * dark));
    ui.layer = 1;
    if (busy()) {
        if (waited <= 0.3f) return;
        std::string what; float d;
        { std::lock_guard g(lock); what = step; d = done; }
        const Rect r = {w / 2 - 270, h / 2 - 95, 540, 190};
        c.box(r, Color{0, 0.07f, 0.12f, 0.98f}, 16);
        c.frame(r, edge, 2, 16);
        c.picture("sphere", {w / 2 - 36, r.y + 16, 72, 72}, 0.6f + 0.4f * std::sin(ui.time * 4));
        head(what, w / 2, r.y + 104, 18, white, Align::Center, 500);
        const float shown = ui.ease("done", d, 2);
        c.box({r.x + 40, r.y + 146, r.w - 80, 10}, Color{0, 0.2f, 0.1f, 0.9f}, 5);
        if (d > 0) c.box({r.x + 40, r.y + 146, (r.w - 80) * shown, 10}, bright, 5);
        const float at = std::fmod(ui.time * 0.6f, 1.2f) - 0.2f, from = std::clamp(at, 0.0f, 1.0f), to = std::clamp(at + 0.2f, 0.0f, 1.0f);   // still alive
        if (to > from) c.box({r.x + 40 + (r.w - 80) * from, r.y + 146, (r.w - 80) * (to - from), 10}, white.fade(0.35f), 5);
        return;
    }
    if (capturing()) {
        const Rect r = {w / 2 - 260, h / 2 - 70, 520, 140};
        c.box(r, Color{0, 0.07f, 0.12f, 0.98f}, 16);
        c.frame(r, yellow, 2, 16);
        const bool pad = capture.starts_with("pad_");
        head(pad ? tr("PRESS A BUTTON", "PREMI UN PULSANTE") : tr("PRESS A KEY", "PREMI UN TASTO"), w / 2, r.y + 34, 24, yellow, Align::Center);
        body(tr("Esc leaves it as it is", "Esc lascia tutto com'è"), {r.x, r.y + 84, r.w, 30}, 16, soft, Align::Center);
        return;
    }
    if (dialogs.empty()) return;
    const Dialog d = dialogs.back();
    float bw = 0;
    for (auto& b : d.buttons) bw = std::max(bw, c.title(b.text, 0, -100, 15, Color{0, 0, 0, 0}) + 48);
    bw = std::max(bw, 130.0f);
    const float width = std::min(w - 80, std::max(600.0f, (bw + 14) * (float)d.buttons.size() + 60)), th = c.text_height(d.text, width - 72, 17), height = 78 + th + (d.entry ? 58.0f : 0.0f) + 90;
    const Rect r = {w / 2 - width / 2, h / 2 - height / 2, width, height};
    c.box(r, Color{0, 0.07f, 0.12f, 0.98f}, 16);
    c.frame(r, edge, 2, 16);
    head(d.title, r.x + 36, r.y + 28, 22, yellow, Align::Left, width - 72);
    body(d.text, {r.x + 36, r.y + 68, width - 72, 0}, 17);
    bool ok = false;
    if (d.entry) {
        entry += ui.in.typed;
        if (ui.in.erase) { while (!entry.empty() && (entry.back() & 0xc0) == 0x80) entry.pop_back(); if (!entry.empty()) entry.pop_back(); }
        size_t letters = 0;
        for (size_t i = 0; i < entry.size(); i++) if ((entry[i] & 0xc0) != 0x80 && ++letters > 40) { entry.resize(i); break; }
        const Rect q = {r.x + 36, r.y + 78 + th, width - 72, 44};
        c.box(q, Color{0, 0.02f, 0.06f, 1}, 8);
        c.frame(q, bright, 1.5f, 8);
        body(entry, {q.x + 14, q.y, q.w - 28, q.h}, 18, white, Align::Left, true, true);
        if (std::fmod(ui.time, 1.0f) < 0.6f) c.box({q.x + 16 + std::min(q.w - 34, c.text_width(entry, 18, true)), q.y + 10, 2, 24}, yellow);
        ok = ui.in.key == Key::Ok && ui.focus.starts_with("dialog") && ui.focus != "dialog0";
        if (ok) { ui.in.key = Key::None; }          // Enter after typing means yes
    }
    float x = r.x + r.w - 36 - (bw + 14) * (float)d.buttons.size() + 14;
    int hit = ok ? 0 : -1;
    for (size_t i = 0; i < d.buttons.size(); i++, x += bw + 14)
        if (ui.button("dialog" + std::to_string(i), {x, r.y + r.h - 66, bw, 42}, d.buttons[i].text, true, d.buttons[i].tint)) hit = (int)i;
    if (hit < 0) return;
    dialogs.pop_back();
    ui.focus.clear();
    if (d.buttons[(size_t)hit].act) d.buttons[(size_t)hit].act();
}
