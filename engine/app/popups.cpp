#include "popups.h"

#include "render.h"            // before the Windows headers, which use the name DrawState
#include "canvas.h"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

using pk::ra::Popup;
namespace {
std::mutex g_lock;
std::condition_variable g_signal;
std::deque<Popup> g_show, g_fetch;
std::filesystem::path g_root;
bool g_italian;

const char* tr(const char* en, const char* it) { return g_italian ? it : en; }
std::string words(const std::string& t) {
    if (t == "offline") return tr("No connection. Achievements will start as soon as it is back.", "Nessuna connessione. Gli obiettivi partiranno appena torna.");
    if (t == "login") return tr("Please log in again from the launcher.", "Accedi di nuovo dal launcher.");
    if (t == "unsupported") return tr("This disc is not in the list of the site: no achievements.", "Questo disco non è nell'elenco del sito: niente obiettivi.");
    if (t == "completed") return tr("You have unlocked every achievement!", "Hai sbloccato tutti gli obiettivi!");
    if (t == "lost") return tr("Connection lost. Your unlocks are kept and will be sent later.", "Connessione persa. I tuoi sblocchi sono conservati e saranno inviati dopo.");
    if (t == "back") return tr("Connected again: your unlocks have been sent.", "Di nuovo connesso: i tuoi sblocchi sono stati inviati.");
    int a = 0, b = 0;
    if (sscanf(t.c_str(), "earlier %d", &a) == 1) return std::to_string(a) + tr(" achievements from your saved game. The list is in the launcher.", " obiettivi dalla tua partita salvata. L'elenco \u00e8 nel launcher.");
    if (sscanf(t.c_str(), "loaded %d %d", &a, &b) == 2)
        return b ? std::to_string(a) + tr(" of ", " di ") + std::to_string(b) + tr(" achievements unlocked. Casual mode.", " obiettivi sbloccati. Modalità casual.") : std::string(tr("The set has no achievements yet.", "Non ci sono ancora obiettivi."));
    return t;
}

void draw(Canvas& c, const Popup& p) {
    const bool unlock = p.kind == Popup::Unlock;
    const Color bright{0.16f, 1.0f, 0.5f}, yellow{1, 0.93f, 0}, white{0.94f, 0.97f, 1}, soft{0.72f, 0.8f, 0.92f}, red{1, 0.33f, 0.4f}, edge = p.kind == Popup::Warning ? red : bright;
    const std::string text = words(p.text);
    const float w = 440, h = 108, pic = 76;
    u32 pw, ph;
    render_window(pw, ph);
    const float k = std::max(0.6f, std::min((float)pw / 1280, (float)ph / 720));
    c.scaled((int)(w * k), (int)(h * k), k);
    if (!c.begin()) return;
    c.clear();
    const Rect r = {1, 1, w - 2, h - 2};
    c.box(r, Color{0, 0.055f, 0.1f, 0.94f}, 16);
    c.fade({r.x, r.y, r.w, r.h}, Color{0, 0.45f, 0.2f, 0.45f}, Color{0, 0.2f, 0.15f, 0.05f}, false, 16);
    c.frame(r, edge, 2, 16);
    std::string own;
    float part[4];
    const bool ours = pk::ra::own_picture(p.badge, own, part);
    const std::filesystem::path f = p.badge.empty() || ours ? std::filesystem::path() : pk::ra::badge_file(g_root, p.badge);
    std::error_code e;
    const Rect b = {16, (h - pic) / 2, pic, pic};
    std::filesystem::path name = f;
    if (ours && c.picture(own, b, 1, {part[0], part[1], part[2], part[3]}, 8)) c.frame(b, unlock ? yellow : edge, 1.5f, 8);
    else if (f.empty() || !std::filesystem::exists(f, e) || !c.picture(pk::utf8(name.replace_extension()), b, 1, {0, 0, 1, 1}, 8))
        c.icon(p.kind == Popup::Warning ? Icon::Warning : Icon::Trophy, b.x + pic / 2, b.y + pic / 2, 50, edge, 3);
    else c.frame(b, unlock ? yellow : edge, 1.5f, 8);
    const float x = b.x + pic + 16, right = unlock && p.points ? 66.0f : 14.0f, tw = w - x - right;
    float y = 15;
    if (unlock) { c.title(tr("ACHIEVEMENT UNLOCKED", "OBIETTIVO SBLOCCATO"), x, y, 12, bright, Align::Left, tw); y += 19; }
    else y += 6;
    c.text(p.title, {x, y, tw, 24}, 18, yellow, Align::Left, true, true);
    y += 25;
    c.text(text, {x, y, tw, 34}, 14, unlock ? soft : white);
    if (unlock && p.points) {
        c.title(std::to_string(p.points), w - 38, h / 2 - 20, 24, white, Align::Center);
        c.text(tr("points", "punti"), {w - 68, h / 2 + 10, 60, 20}, 13, soft, Align::Center);
    }
    c.end();
}

void run() {
    Canvas c;
    if (!c.open(nullptr, g_root / "assets/processed/launcher")) { printf("notifications: cannot be drawn\n"); return; }
    for (;;) {
        Popup p;
        bool show = false;
        {
            std::unique_lock l(g_lock);
            g_signal.wait(l, [] { return !g_show.empty() || !g_fetch.empty(); });
            auto& q = g_show.empty() ? g_fetch : g_show;
            show = &q == &g_show;
            p = q.front();
            q.pop_front();
        }
        if (!p.badge.empty() && !p.badge.starts_with("art:")) pk::ra::fetch_badge(g_root, p.badge);     // kept on this computer afterwards
        if (!show) continue;
        while (render_overlay_busy()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        draw(c, p);
        u32 w, h;
        std::vector<u32> px;
        if (c.pixels(w, h, px)) render_overlay(w, h, px.data(), p.kind == Popup::Unlock ? 6.0f : 4.5f);
        printf("notification: %s\n", p.title.c_str());
        static const char* photographs = getenv("PK_PHOTOGRAPHS");      // tests: the window as it is with each card
        static int n = 0;
        if (!photographs) continue;
        for (int ms : {150, 1350}) {
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
            render_photograph((std::string(photographs) + std::to_string(n) + (ms < 1000 ? "_in.png" : ".png")).c_str());
        }
        n++;
    }
}
}

void popups_open(const std::filesystem::path& root, bool italian) {
    g_root = root;
    g_italian = italian;
    std::thread(run).detach();
}
void popups_add(const Popup& p) {
    std::lock_guard g(g_lock);
    (p.title.empty() ? g_fetch : g_show).push_back(p);
    g_signal.notify_one();
}
