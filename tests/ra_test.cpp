// RetroAchievements without the game. "disc <root>" identifies the player's disc and asks the real site whether it
// knows it (no account needed; nothing but the identification number is sent). "rules <dir> <root with disc>"
// runs login, list, unlocks, lost connections and refusals against tests/ra_server.py (PK_RA_HOST).
#include "ra.h"

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <thread>

namespace fs = std::filesystem;
using namespace pk;
static int g_checks, g_bad;
static void check(bool ok, const char* what) { g_checks++; if (!ok) g_bad++; printf("%s %s\n", ok ? "ok   " : "FAIL ", what); }
static unsigned char g_memory[64];              // a pretend console
static std::vector<ra::Popup> g_popups;
static void control(const char* what) { ra::http(std::string(ra::host()) + "/control?" + what, nullptr); }     // of the test server
static std::string heard() { return ra::http(std::string(ra::host()) + "/control?log", nullptr).body; }         // the requests it had
static bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }
static bool popup(ra::Popup::Kind k, const char* text) { for (auto& p : g_popups) if (p.kind == k && (has(p.title, text) || has(p.text, text))) return true; return false; }

struct Play {
    ra::Session s;
    explicit Play(const fs::path& root) : s(root, [](uint32_t a, uint8_t* out, uint32_t n) -> uint32_t {
        if (a + n > sizeof g_memory) return 0;
        memcpy(out, g_memory + a, n);
        return n;
    }, [](const ra::Popup& p) { if (!p.title.empty()) g_popups.push_back(p); }) { g_popups.clear(); }
    void run(double seconds) { for (int i = 0; i < seconds * 60; i++) { s.frame(); std::this_thread::sleep_for(std::chrono::milliseconds(16)); } }
    bool until(const char* state) { for (int i = 0; i < 600 && s.state().state != state; i++) run(0.02); return s.state().state == state; }
};

static void rules(const fs::path& root) {
    std::string pass, message;
    ra::Known k;
    ra::Account a;
    control("reset");
    check(ra::synchronise(root, k, message) == ra::Result::LoginNeeded, "without an account the list cannot be asked for");
    { Play p(root); p.run(0.2); check(p.s.state().state == "off" && heard().empty(), "without an account the game asks the server nothing"); }
    pass = "wrong";
    check(ra::login(root, "tester", pass, message) == ra::Result::LoginNeeded && !ra::load_account(root, a) && has(message, "Invalid"), "a wrong password is refused, with the server's words");
    control("offline=1");
    pass = "test-pass";
    check(ra::login(root, "tester", pass, message) == ra::Result::NoConnection, "no connection is told apart from a wrong password");
    control("offline=0");
    pass = "test-pass";
    check(ra::login(root, "tester", pass, message) == ra::Result::Ok && pass.empty(), "login; the password is wiped at once");
    check(ra::load_account(root, a) && a.user == "Tester" && a.token == "token-1", "name and token are kept");
    std::string raw;
    read_text(root / "config/achievements.token", raw);
    bool plain = false;
    std::error_code e;
    for (auto& f : fs::recursive_directory_iterator(root, e)) { std::string t; if (f.is_regular_file(e) && f.file_size(e) < 1 << 20 && read_text(f.path(), t)) plain = plain || has(t, "test-pass") || has(t, "token-1"); }
    check(!raw.empty() && !plain, "neither password nor token can be read in any file");
    check(ra::synchronise(root, k, message) == ra::Result::Ok && k.items.size() == 4 && k.game == "Test Game" && k.unlocked() == 1 && k.points() == 40, "the list comes from the server, with what is unlocked");
    check(has(k.notice, "Unknown"), "the server's notice about an unknown program is kept apart from the achievements");
    control("offline=1");
    ra::Known seen;
    check(ra::synchronise(root, k, message) == ra::Result::NoConnection && ra::load_known(root, seen) && seen.items.size() == 4, "without a connection the last list can still be read");
    control("offline=0");

    // playing
    memset(g_memory, 0, sizeof g_memory);
    {
        Play p(root);
        check(p.until("active") && p.s.state().total == 4 && p.s.state().unlocked == 1, "the game connects and loads the set");
        check(popup(ra::Popup::Info, "loaded 1 4"), "the player is told");
        p.run(0.5);
        check(!popup(ra::Popup::Unlock, ""), "nothing is unlocked while nothing happens");
        g_memory[4] = 3;                        // achievement 2: 0xH0004=3
        p.run(0.6);
        check(popup(ra::Popup::Unlock, "Second") && p.s.state().unlocked == 2, "a condition of the server that comes true unlocks its achievement");
        g_memory[8] = 7;                        // measured: 7 of 10
        p.run(0.3);
        p.s.finish(3);
    }
    std::string log = heard();
    check(has(log, "r=awardachievement&u=Tester&t=token-1&a=9002&h=0"), "the unlock is sent as casual");
    check(!has(log, "h=1&m=") && !has(log, "r=submitlbentry"), "nothing is ever sent as hardcore, and no leaderboard entry");
    check(ra::load_waiting(root).empty(), "nothing is left waiting");
    check(ra::load_known(root, seen) && seen.unlocked() == 2 && [&] { for (auto& i : seen.items) if (i.id == 9003) return i.progress == "7/10"; return false; }(), "the launcher finds unlocks and progress afterwards");

    // the connection breaks while playing and does not come back
    memset(g_memory, 0, sizeof g_memory);
    {
        Play p(root);
        p.until("active");
        p.run(0.2);
        control("offline=1");
        g_memory[8] = 10;
        p.run(2);
        check(popup(ra::Popup::Unlock, "Third") && popup(ra::Popup::Warning, "lost"), "an unlock without connection is shown, and the player is told");
        p.s.finish(1);
    }
    auto w = ra::load_waiting(root);
    check(w.size() == 1 && w[0].id == 9003 && w[0].user == "Tester", "it is kept for the next time");
    {
        g_popups.clear();
        Play p(root);
        check(p.until("offline") && popup(ra::Popup::Info, "offline"), "starting without connection says so and goes on");
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    control("offline=0");
    control("clear");
    memset(g_memory, 0, sizeof g_memory);
    {
        Play p(root);
        p.until("active");
        p.run(0.3);
        check(p.s.state().unlocked == 3 && ra::load_waiting(root).empty(), "the next session sends it before anything else");
    }
    log = heard();
    const size_t at = log.find("a=9003&h=0");
    check(at != std::string::npos && log.find("&o=", at) != std::string::npos && at < log.find("r=startsession"), "with the time that has passed since");

    // back after a moment, in the same session
    {
        Play p(root);
        p.until("active");
        p.run(0.2);
        control("offline=1");
        g_memory[12] = 1;
        p.run(1);
        control("offline=0");
        p.run(6);
        check(popup(ra::Popup::Info, "back") && ra::load_waiting(root).empty() && popup(ra::Popup::Info, "completed"), "a connection that returns sends it by itself; the last one completes the game");
    }
    // refusals
    control("expired=1");
    { Play p(root); check(p.until("login") && popup(ra::Popup::Warning, "login"), "an expired token asks for a new login"); }
    check(ra::synchronise(root, k, message) == ra::Result::LoginNeeded, "also in the launcher");
    control("expired=0");
    control("unknown=1");
    { Play p(root); check(p.until("unsupported") && popup(ra::Popup::Warning, "unsupported"), "a disc the server does not know is reported, not hidden"); }
    check(ra::synchronise(root, k, message) == ra::Result::NotSupported, "also in the launcher");
    uint32_t game = 1;
    check(ra::find_game("0123", game) == ra::Result::NotSupported && !game, "and when only asking");
    control("unknown=0");
    check(ra::fetch_badge(root, std::string(ra::host()) + "/Badge/00001.png") && fs::exists(ra::badge_file(root, "x/00001.png")), "pictures are kept on this computer");
    check(ra::http("http://example.com/", nullptr).status == 0 && ra::http("https://example.com/", nullptr).status == 0, "no other address is ever contacted");
    log = heard();
    const std::string agent = "UA=" + ra::user_agent() + "\n";
    size_t lines = 0, same = 0;
    for (size_t i = 0; (i = log.find("UA=", i)) != std::string::npos; i++) { lines++; same += log.compare(i, agent.size(), agent) == 0; }
    check(lines > 5 && lines == same && ra::user_agent().starts_with("PK-OutOfTheShadows-PC/") && has(ra::user_agent(), "rcheevos/"), "every request carries the same name of this program");
    ra::Here h;
    h.own[1].when = h.site[9003].when = 5;
    ra::save_here(root, h);
    ra::add_waiting(root, {"Tester", 9003, 5});
    const bool any = ra::has_unlocks(root), erased = ra::erase_unlocks(root);
    check(any && erased && ra::load_here(root).own.empty() && ra::load_here(root).site.empty() && ra::load_waiting(root).empty(), "erasing leaves nothing unlocked here, and nothing on its way to the site");
    check(ra::load_known(root, seen) && seen.items.size() == 4 && !seen.unlocked() && !seen.items[0].conditions.empty() && ra::load_account(root, a), "the list and the account stay");
    ra::forget_account(root);
    check(!ra::load_account(root, a) && ra::synchronise(root, k, message) == ra::Result::LoginNeeded, "logging out forgets the account");
    check(ra::load_known(root, seen) && seen.user.empty() && !seen.items.empty() && !seen.unlocked() && !seen.items[0].conditions.empty(), "the list stays, without what the account had unlocked");
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const fs::path root = fs::absolute(path_of(argv[2]));
    if (!strcmp(argv[1], "disc")) {
        const std::string h = ra::disc_hash(root);
        printf("program  %s\ndisc     %s\n", ra::user_agent().c_str(), h.c_str());
        if (argc > 3 && !strcmp(argv[3], "ask")) {
            uint32_t game = 0;
            const ra::Result r = ra::find_game(h, game);
            printf("site     %s %u\n", r == ra::Result::Ok ? "knows it as game" : r == ra::Result::NoConnection ? "cannot be reached" : "does not know it", game);
        }
        return h.empty();
    }
    if (!ra::host()) { puts("PK_RA_HOST must name the test server"); return 2; }
    setvbuf(stdout, nullptr, _IONBF, 0);
    rules(root);
    printf("%d checks, %d failures\n", g_checks, g_bad);
    return g_bad != 0;
}
