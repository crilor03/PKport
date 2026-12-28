// Achievements on this computer. The own list asks the game's memory simple questions, whose addresses are known from the
// players' public notes and were checked with this port (docs/RETROACHIEVEMENTS.md). The site's conditions, once they
// have been fetched, are judged by the site's own library, here without its server.
#include "ra.h"

#include "rc_runtime.h"

#include <bit>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>

namespace pk::ra {
namespace {
enum Kind { Clear, Bits, AtLeast, Rescued, RescuedAll,
            RescuedIn, AllBits, NoStation, Unhurt };            // only in rules for the site's list
struct Goal {
    uint32_t id, points;
    const char *title, *title_it, *text, *text_it, *picture;
    Kind kind;
    uint32_t at, value;
};
// Where the game keeps its progress (the American disc, as this port loads it).
constexpr uint32_t kLevel = 0xd032d0, kClear = 0x7aa02b, kScientists = 0xd02e50, kSkills = 0xd02e59, kMet = 0xd02e5a, kMore = 0xd02e5b, kArmour = 0xd02e5d, kWeapon = 0xd02dc8, kLast = 0xd02e1c;
constexpr uint32_t kLastLevel = 13, kRescues = 60;       // 1 to 7, Zoster, 9 to 12, Zondag

constexpr Goal kGoals[] = {
    {1, 5, "Out of the Observatory", "Via dall'Osservatorio", "Finish Observatory.", "Completa Osservatorio.", "art:title:0.56:0.36:0.36:0.48", Clear, 1, 0},
    {2, 5, "Lab Work", "Lavoro di laboratorio", "Finish Science Lab.", "Completa il Laboratorio scientifico.", "art:wld1lv2:0.36:0.05:0.28:0.5", Clear, 2, 0},
    {3, 5, "A Spanner in the Works", "Granello di sabbia", "Finish Machinery.", "Completa Macchinari.", "art:wld1lv2:0.4:0.48:0.2:0.38", Clear, 3, 0},
    {4, 10, "Cold Feet", "Zampe gelate", "Finish Frozen Mine.", "Completa la Miniera ghiacciata.", "art:wld1lv2:0:0.3:0.3:0.54", Clear, 4, 0},
    {5, 10, "High Noon", "Mezzogiorno di fuoco", "Finish Canyon.", "Completa il Canyon.", "art:wld2lv1:0.38:0.48:0.24:0.42", Clear, 5, 0},
    {6, 10, "You Were Never Here", "Tu non sei mai stato qui", "Finish Area 52.", "Completa Area 52.", "art:wld2lv2:0.04:0.03:0.32:0.58", Clear, 6, 0},
    {7, 10, "Mind the Drop", "Attento al vuoto", "Finish Underground.", "Completa Sotterranei.", "art:wld2lv2:0.42:0.48:0.2:0.36", Clear, 7, 0},
    {8, 10, "Not a Clean Job", "Un lavoro poco pulito", "Finish Sewers.", "Completa le Fogne.", "art:wld3lv1:0.2:0.05:0.36:0.6", Clear, 9, 0},
    {9, 10, "We Interrupt This Programme", "Interrompiamo le trasmissioni", "Finish Channel 00.", "Completa Canale 00.", "art:wld3lv1:0.55:0.48:0.2:0.36", Clear, 10, 0},
    {10, 10, "No Autographs, Please", "Niente autografi", "Finish Backstage.", "Completa Dietro le quinte.", "art:wld4lv1:0.3:0.2:0.42:0.62", Clear, 11, 0},
    {11, 25, "Unexpected Passenger", "Passeggero inatteso", "Cross the Mothership and reach Zondag.", "Attraversa l'Astronave madre e arriva da Zondag.", "art:wld4lv1:0.41:0.5:0.18:0.32", Bits, kLast, 0x02},
    {12, 25, "Zoster Goes Down", "Zoster al tappeto", "Defeat Zoster.", "Sconfiggi Zoster.", "art:boss6:0.3:0.05:0.4:0.72", Bits, kMore, 0x80},
    {13, 50, "The Shadow Lifts", "L'ombra si dirada", "Defeat Zondag and free Duckburg.", "Sconfiggi Zondag e libera Paperopoli.", "art:zonmap:0.4:0.42:0.2:0.38", Bits, kLast, 0x08},
    {14, 5, "Soft Landing", "Atterraggio morbido", "Get the Propulsor.", "Ottieni il Propulsore.", "art:title:0.66:0.34:0.14:0.24", Bits, kSkills, 0x10},
    {15, 5, "Hard Knuckles", "Nocche dure", "Get the Iron Fist.", "Ottieni il Pugno di ferro.", "art:wld2lv1:0.38:0.52:0.1:0.18", Bits, kSkills, 0x20},
    {16, 5, "Full Power", "Piena potenza", "Get the Supercharge.", "Ottieni la Supercarica.", "art:boss6:0.62:0.3:0.14:0.24", Bits, kSkills, 0x40},
    {17, 5, "Remote Friend", "Amico a distanza", "Get REX, the remote X-Transformer.", "Ottieni REX, l'X-Transformer telecomandato.", "art:wld2lv2:0.5:0.5:0.1:0.2", Bits, kSkills, 0x80},
    {18, 5, "Swing State", "Colpo d'altalena", "Learn to use the Swingports.", "Impara a usare gli Swingport.", "art:wld3lv1:0.5:0.02:0.24:0.42", Bits, kMet, 0x01},
    {19, 10, "Dressed for the Enemy", "Vestito da nemico", "Find the Evronian outfit.", "Trova la tenuta evroniana.", "art:zonmap:0.43:0.44:0.12:0.22", Bits, kMet, 0x02},
    {20, 5, "Cold Welcome", "Fredda accoglienza", "Meet your first Coolflames.", "Incontra le prime Coolflame.", "art:wld1lv2:0.45:0.1:0.14:0.24", Bits, kMet, 0x10},
    {21, 5, "Real Soldiers", "Soldati veri", "Meet your first Evronian soldier.", "Incontra il primo soldato evroniano.", "art:boss6:0.02:0.48:0.36:0.5", Bits, kMet, 0x04},
    {22, 5, "Heads Down", "Gi\u00f9 la testa", "Meet the Evronian Surfers.", "Incontra i Surfer evroniani.", "art:wld2lv1:0.02:0.1:0.36:0.5", Bits, kMore, 0x04},
    {23, 10, "Thicker Skin", "Pelle pi\u00f9 dura", "Find the first reinforcement for the X-Transformer.", "Trova il primo rinforzo per l'X-Transformer.", "art:title:0.3:0.26:0.38:0.5", Bits, kArmour, 0x08},
    {24, 10, "Hard Shell", "Corazza", "Find the second reinforcement for the X-Transformer.", "Trova il secondo rinforzo per l'X-Transformer.", "art:title:0.36:0.34:0.24:0.32", Bits, kArmour, 0x10},
    {25, 5, "Upgrade", "Potenziamento", "Strengthen your weapon for the first time.", "Potenzia l'arma per la prima volta.", "art:wld2lv2:0.34:0.02:0.12:0.44", AtLeast, kWeapon, 1},
    {26, 10, "Heavier Upgrade", "Potenziamento serio", "Strengthen your weapon twice in the same level.", "Potenzia l'arma due volte nello stesso livello.", "art:wld2lv2:0.56:0.08:0.24:0.42", AtLeast, kWeapon, 2},
    {27, 10, "Everything It Has", "Tutto quello che ha", "Bring your weapon to its strongest.", "Porta l'arma al massimo.", "art:wld4lv1:0.44:0.32:0.14:0.24", AtLeast, kWeapon, 3},
    {28, 5, "First Rescue", "Primo salvataggio", "Free a scientist.", "Libera uno scienziato.", "art:wld1lv2:0.8:0.78:0.17:0.2", Rescued, 0, 1},
    {29, 5, "Search Party", "Squadra di soccorso", "Free 10 scientists.", "Libera 10 scienziati.", "art:wld2lv1:0.8:0.78:0.17:0.2", Rescued, 0, 10},
    {30, 10, "Nobody Left Behind", "Nessuno resta indietro", "Free all six scientists of one level.", "Libera tutti e sei gli scienziati di un livello.", "art:wld2lv2:0.8:0.78:0.17:0.2", RescuedAll, 0, 6},
    {31, 10, "Half the Faculty", "Mezza facolt\u00e0", "Free 30 scientists.", "Libera 30 scienziati.", "art:wld3lv1:0.8:0.78:0.17:0.2", Rescued, 0, 30},
    {32, 25, "The Way Up", "La via per salire", "Free 40 scientists, as many as the way to the Mothership takes.", "Libera 40 scienziati, quanti ne servono per l'Astronave madre.", "art:boss6:0.87:0.8:0.1:0.18", Rescued, 0, 40},
    {33, 50, "Full House", "Tutti a casa", "Free all 60 scientists.", "Libera tutti e 60 gli scienziati.", "art:title:0.34:0.3:0.6:0.6", Rescued, 0, 60},
};
// The site's achievements, by their numbers there, and what this project looks at to judge them. Names and descriptions
// are not here: they come from the page the player saved. Two are about a whole level without a teleport station and
// before the stolen outfit, one is about the last fight without a scratch.
struct Rule { uint32_t id; Kind kind; uint32_t at, value; };
constexpr Rule kRules[] = {
    {504188, Clear, 1, 0}, {504189, Clear, 2, 0}, {504190, Clear, 3, 0}, {504191, Clear, 4, 0}, {504192, Clear, 5, 0}, {504193, Clear, 6, 0}, {504194, Clear, 7, 0},
    {504195, Bits, kMore, 0x80}, {504196, Clear, 9, 0}, {504197, Clear, 10, 0}, {504198, Clear, 11, 0}, {504199, Bits, kLast, 0x02}, {504200, Bits, kLast, 0x08},
    {504201, Rescued, 0, 40}, {504202, Rescued, 0, 60},
    {506108, Bits, kSkills, 0x10}, {506109, Bits, kSkills, 0x20}, {506110, Bits, kSkills, 0x40}, {506111, Bits, kSkills, 0x80}, {506112, AllBits, kArmour, 0x18}, {506113, Bits, kMet, 0x01}, {506114, Bits, kMet, 0x02},
    {519481, RescuedIn, 0, 6}, {519482, RescuedIn, 1, 6}, {519483, RescuedIn, 2, 6}, {519484, RescuedIn, 3, 6}, {519485, RescuedIn, 4, 6}, {519486, RescuedIn, 5, 6}, {519487, RescuedIn, 6, 6}, {519488, RescuedIn, 7, 6},
    {519489, RescuedIn, 8, 6}, {519490, RescuedIn, 9, 6},
    {522123, Unhurt, 0, 0}, {540219, NoStation, 5, 0}, {540220, NoStation, 10, 0},
};
constexpr uint32_t kStation = 0xd02d8c, kHealth = 0xcd3d7d;     // the last station used in this level, 0 for none; the hero's
constexpr int kSteady = 20;                                 // pictures a condition holds before it counts: no half-loaded memory

Json one_json(const std::map<uint32_t, Here::One>& m) {
    Json all = Json::array();
    for (auto& [id, o] : m) {
        if (!o.when && o.progress.empty()) continue;
        Json j = Json::object();
        j.set("id", (double)id); j.set("when", (double)o.when); j.set("progress", o.progress); j.set("percent", (double)o.percent);
        all.a.push_back(j);
    }
    return all;
}
}

Here load_here(const fs::path& root) {
    Here h;
    std::string t, e;
    Json j;
    if (!read_text(root / "config/achievements.json", t) || !Json::parse(t, j, e)) return h;
    for (auto [name, to] : {std::pair("own", &h.own), std::pair("site", &h.site)}) for (auto& a : j[name].a) (*to)[(uint32_t)a["id"].n] = {(int64_t)a["when"].n, a["progress"].str(), (float)a["percent"].n};
    return h;
}
bool save_here(const fs::path& root, const Here& h) {
    Json j = Json::object();
    j.set("own", one_json(h.own)); j.set("site", one_json(h.site));
    return write_text(root / "config/achievements.json", j.dump() + "\n");
}
Known own_list(const Here& h, bool italian) {
    Known k;
    k.game = "PK: Out of the Shadows";
    for (const Goal& g : kGoals) {
        Item i{g.id, g.points, italian ? g.title_it : g.title, italian ? g.text_it : g.text, g.picture, "", "", 0, false, 0, ""};
        if (auto it = h.own.find(g.id); it != h.own.end()) { i.progress = it->second.progress; i.percent = it->second.percent; i.when = it->second.when; i.unlocked = i.when != 0; }
        k.items.push_back(i);
    }
    return k;
}
bool own_picture(const std::string& badge, std::string& name, float (&part)[4]) {
    char n[32];
    if (sscanf(badge.c_str(), "art:%31[^:]:%f:%f:%f:%f", n, &part[0], &part[1], &part[2], &part[3]) != 5) return false;
    name = n;
    return true;
}
void add_here(Known& site, const Here& h) {
    for (auto& i : site.items) if (auto it = h.site.find(i.id); it != h.site.end()) {
        if (it->second.when && !i.unlocked) { i.unlocked = true; i.when = it->second.when; }
        if (!i.unlocked && i.progress.empty()) { i.progress = it->second.progress; i.percent = it->second.percent; }
    }
}

struct Judge::Inner {
    fs::path root;
    Read read;
    std::function<void(const Popup&)> popup;
    bool italian = false;
    Here here;
    Known site;                                             // with conditions, or empty
    std::unique_ptr<rc_runtime_t> runtime;                  // judges the site's while there is no session
    int steady[std::size(kGoals)]{};
    uint32_t level = 0, highest = 0;
    bool dirty = false, over = false;
    int pictures = 0, wait = 0;
    struct Won { std::string title, text, badge; uint32_t points; };
    std::vector<Won> together;                              // unlocked in the same moment: a saved game was loaded
    std::map<uint32_t, int> steady_site;
    bool station = false, hurt = false;                     // in this try at the level; in this try at the last fight
    int left = 0;                                           // pictures since the game forgot the station
    uint8_t health = 0;

    uint8_t byte(uint32_t a) const { uint8_t b = 0; read(a, &b, 1); return b; }
    uint32_t word(uint32_t a) const { uint32_t w = 0; read(a, (uint8_t*)&w, 4); return w; }
    uint64_t rescued() const { return (word(kScientists) | (uint64_t)word(kScientists + 4) << 32) & ((1ull << kRescues) - 1); }

    template <class G> bool met(const G& g, uint32_t& have) const {
        const uint64_t saved = rescued();
        have = 0;
        switch (g.kind) {
            case Clear: return (level == g.at && byte(kClear) & 1) || highest > g.at;     // or a later one has been reached
            case Bits: return byte(g.at) & g.value;
            case AtLeast: have = std::min<uint32_t>(byte(g.at), g.value); return byte(g.at) >= g.value && byte(g.at) <= 3;
            case Rescued: have = std::min<uint32_t>((uint32_t)std::popcount(saved), g.value); return have >= g.value;
            case RescuedAll: for (uint32_t l = 0; l < kRescues / 6; l++) have = std::max<uint32_t>(have, (uint32_t)std::popcount(saved >> l * 6 & 63)); return have >= 6;
            case RescuedIn: have = (uint32_t)std::popcount(saved >> g.at * 6 & 63); return have >= 6;
            case AllBits: return (byte(g.at) & g.value) == g.value;
            case NoStation: return level == g.at && byte(kClear) & 1 && !station && !(byte(kMet) & 0x02);
            case Unhurt: return level == kLastLevel && byte(kLast) & 0x08 && !hurt;
        }
        return false;
    }
    void unlock(uint32_t id, const Item& i) {
        here.site[id] = {(int64_t)time(nullptr), "", 0};
        dirty = true;
        printf("achievements: unlocked %u '%s' on this computer\n", id, i.title.c_str());
        popup({Popup::Unlock, i.title, i.text, i.badge, i.points});
        Account who;
        if (load_account(root, who)) add_waiting(root, {who.user, id, (int64_t)time(nullptr)});        // the site hears of it with the next connection
    }
    static Inner*& current() { static Inner* p = nullptr; return p; }
    void start_runtime() {
        runtime = std::make_unique<rc_runtime_t>();
        rc_runtime_init(runtime.get());
        int n = 0, bad = 0;
        for (auto& i : site.items) {
            if (i.unlocked || i.conditions.empty()) continue;
            if (auto it = here.site.find(i.id); it != here.site.end() && it->second.when) continue;
            (rc_runtime_activate_achievement(runtime.get(), i.id, i.conditions.c_str(), nullptr, 0) == RC_OK ? n : bad)++;
        }
        printf("achievements: judging %d of the site's on this computer, without a connection%s\n", n, bad ? "; some conditions could not be read" : "");
    }
    void stop_runtime() { if (runtime) { rc_runtime_destroy(runtime.get()); runtime.reset(); } }
    // What has to be remembered between pictures.
    void watch() {
        const bool now = word(kStation) != 0;
        if (now) { station = true; left = 0; }
        else if (station && ++left > 900 && !(byte(kClear) & 1)) station = false;       // the game forgets it a moment before the end of the level; or the level was begun again
        const uint8_t h = byte(kHealth);
        if (h < health) hurt = h != 0;                      // at 0 the fight begins again, and with it the next try
        if (h && !health) hurt = false;
        health = h;
    }
    void judge_rules() {
        for (const Rule& r : kRules) {
            const Item* i = nullptr;
            for (auto& x : site.items) if (x.id == r.id && x.conditions.empty()) i = &x;
            Here::One& o = here.site[r.id];
            if (!i || o.when || i->unlocked) continue;
            uint32_t have = 0;
            int& s = steady_site[r.id];
            s = met(r, have) ? s + 1 : 0;
            if (s >= kSteady) {
                o = {(int64_t)time(nullptr), "", 0};
                dirty = true;
                printf("achievements: unlocked %u '%s' on this computer, level %u\n", r.id, i->title.c_str(), level);
                fflush(stdout);
                win({i->title, i->text, i->badge, i->points});
            } else if (have && r.value > 1) {
                const std::string p = std::to_string(have) + "/" + std::to_string(r.value);
                if (o.progress != p) { o.progress = p; o.percent = 100.0f * (float)have / (float)r.value; dirty = true; }
            }
        }
    }
    void win(const Won& w) { together.push_back(w); if (!wait) wait = 6; }
    void judge_site() {
        bool any = false;
        for (auto& i : site.items) any |= !i.conditions.empty();
        if (!any) return;
        if (!runtime) start_runtime();
        current() = this;
        rc_runtime_do_frame(runtime.get(), [](const rc_runtime_event_t* e) {
            if (e->type != RC_RUNTIME_EVENT_ACHIEVEMENT_TRIGGERED) return;
            Inner& s = *current();
            for (auto& i : s.site.items) if (i.id == e->id) s.unlock(e->id, i);
        }, [](uint32_t a, uint32_t n, void* p) -> uint32_t { uint32_t v = 0; ((Inner*)p)->read(a, (uint8_t*)&v, std::min(n, 4u)); return v; }, this, nullptr);
        if (pictures % 300 == 0) for (auto& i : site.items) {
            unsigned value = 0, target = 0;
            if (here.site.count(i.id) && here.site[i.id].when) continue;
            if (!rc_runtime_get_achievement_measured(runtime.get(), i.id, &value, &target) || !target || !value) continue;
            const std::string p = std::to_string(std::min(value, target)) + "/" + std::to_string(target);
            if (here.site[i.id].progress != p) { here.site[i.id] = {0, p, 100.0f * (float)std::min(value, target) / (float)target}; dirty = true; }
        }
    }
    void judge_own(bool session_active) {
        const uint32_t now = word(kLevel);
        if (now < 1 || now > kLastLevel) { memset(steady, 0, sizeof steady); steady_site.clear(); level = highest = 0; station = hurt = false; return; }      // the menu, or nothing loaded yet
        if (now != level) { level = now; memset(steady, 0, sizeof steady); steady_site.clear(); station = hurt = false; health = 0; }
        watch();
        highest = std::max(highest, level);
        for (size_t n = 0; n < std::size(kGoals); n++) {
            const Goal& g = kGoals[n];
            Here::One& o = here.own[g.id];
            if (o.when) continue;
            uint32_t have = 0;
            const bool is = met(g, have);
            steady[n] = is ? steady[n] + 1 : 0;
            if (steady[n] >= kSteady) {
                o = {(int64_t)time(nullptr), "", 0};
                dirty = true;
                if (site.items.empty()) win({italian ? g.title_it : g.title, italian ? g.text_it : g.text, g.picture, g.points});
                printf("achievements: unlocked '%s' on this computer, level %u\n", g.title, level);
                fflush(stdout);
            } else if (have && g.value > 1) {
                const std::string p = std::to_string(have) + "/" + std::to_string(g.value);
                if (g.kind != AtLeast && o.progress != p) { o.progress = p; o.percent = 100.0f * (float)have / (float)g.value; dirty = true; }
            }
        }
        if (!session_active) judge_rules();
        if (!wait || --wait) return;
        // Many at once were earned before: they come from a saved game, and one message is enough.
        if (together.size() > 3) popup({Popup::Info, "PK", "earlier " + std::to_string(together.size()), "", 0});
        else for (const Won& w : together) popup({Popup::Unlock, w.title, w.text, w.badge, w.points});        together.clear();
    }
};

Judge::Judge(fs::path root, Read read, std::function<void(const Popup&)> popup, bool italian) : in(new Inner) {
    in->root = std::move(root); in->read = read; in->popup = std::move(popup); in->italian = italian;
    in->here = load_here(in->root);
    if (Known k; load_known(in->root, k)) in->site = k;
    if (in->site.items.empty()) printf("achievements: %d of %d unlocked on this computer\n", own_list(in->here, false).unlocked(), (int)std::size(kGoals));
    else { Known k = in->site; add_here(k, in->here); printf("achievements: %d of the site's %d unlocked, on this computer or there\n", k.unlocked(), (int)k.items.size()); }
}
void Judge::frame(bool session_active) {
    if (in->over) return;
    in->pictures++;
    in->judge_own(session_active);
    if (session_active) in->stop_runtime();
    else if (!in->site.items.empty()) in->judge_site();
    if (in->dirty && in->pictures % 30 == 0) { in->dirty = false; save_here(in->root, in->here); }
}
void Judge::unlocked_by_session(uint32_t id) {
    in->here.site[id] = {(int64_t)time(nullptr), "", 0};
    in->dirty = true;
}
void Judge::finish() {
    if (in->over) return;
    in->over = true;
    in->stop_runtime();
    save_here(in->root, in->here);
}
Judge::~Judge() { finish(); delete in; }
} // namespace pk::ra