// Two lists of achievements. The one of RetroAchievements, casual mode only: its conditions come from the server and are
// judged by the official library (rcheevos); this project contains nothing of it, not even the game's number. And a list
// of this project's own (here.cpp), which needs no connection and no account and never leaves this computer.
//
// The game uses Session. The launcher uses the functions that wait for an answer.
#pragma once
#include "core.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

struct rc_client_t;

namespace pk::ra {
// --- network: only https://*.retroachievements.org (or this computer, for tests) -----------
struct Reply { int status = 0; std::string body; };         // status 0: no connection
Reply http(const std::string& url, const std::string* post, const std::string& type = "");
const std::string& user_agent();
const char* host();                                         // null: the official one

// --- account: name and token, encrypted for this Windows user. The password is never stored ---
struct Account { std::string user, token; };
bool load_account(const fs::path& root, Account& out);
bool save_account(const fs::path& root, const Account& a);
void forget_account(const fs::path& root);

// --- what was last heard from the server, for looking at without a connection ----------------
struct Item {
    uint32_t id = 0, points = 0;
    std::string title, text, badge, badge_locked;           // the last two are addresses of pictures
    std::string progress;                                   // "12/50", as last seen in the game
    float percent = 0;
    bool unlocked = false;
    int64_t when = 0;                                       // 0 when the server did not say
    std::string conditions;                                 // the site's, so that they can be judged without a connection
};
struct Known {
    std::string user, game, notice, time;                   // notice: a warning of the server about this program
    std::vector<Item> items;
    int unlocked() const, points() const, points_unlocked() const;
};
bool load_known(const fs::path& root, Known& out);
bool save_known(const fs::path& root, const Known& k);
fs::path badge_file(const fs::path& root, const std::string& url);              // where it is, or would be, kept
bool fetch_badge(const fs::path& root, const std::string& url);                 // true when it is there

enum class Result { Ok, NoConnection, LoginNeeded, NotSupported, Failed };
Result login(const fs::path& root, const std::string& user, std::string& password, std::string& message);   // wipes the password
Result synchronise(const fs::path& root, Known& out, std::string& message);     // also sends unlocks that are waiting

std::string disc_hash(const fs::path& root);                // the official identification of the player's disc
Result find_game(const std::string& hash, uint32_t& game);  // does the server know this disc? Needs no account

// --- unlocks that have not reached the server ----------------------------------------------------
struct Waiting { std::string user; uint32_t id = 0; int64_t when = 0; };
std::vector<Waiting> load_waiting(const fs::path& root);
void add_waiting(const fs::path& root, const Waiting& w);
void remove_waiting(const fs::path& root, const std::string& user, uint32_t id);

// --- while playing ------------------------------------------------------------------------------------
struct Popup { enum Kind { Unlock, Info, Warning } kind = Info; std::string title, text, badge; uint32_t points = 0; };
struct State { std::string state, message; int unlocked = 0, total = 0; };      // off, connecting, active, offline, login, unsupported
void write_state(const fs::path& root, const State& s);
State read_state(const fs::path& root);

// --- on this computer -------------------------------------------------------------------------------------
// What was unlocked here, with or without an account: config/achievements.json. "own" are the numbers of this project's
// list, "site" those of the site.
struct Here {
    struct One { int64_t when = 0; std::string progress; float percent = 0; };      // when: 0 while it is locked
    std::map<uint32_t, One> own, site;
};
Here load_here(const fs::path& root);
bool save_here(const fs::path& root, const Here& h);
bool has_unlocks(const fs::path& root);                     // is there anything to erase?
bool erase_unlocks(const fs::path& root);                   // everything unlocked, its dates, progress and what waits for the site; the list and its pictures stay
Known own_list(const Here& h, bool italian);                // pictures: "art:<name>:<x>:<y>:<width>:<height>", a part of one from the player's disc
bool own_picture(const std::string& badge, std::string& name, float (&part)[4]);
bool import_page(const fs::path& root);                     // the site's page about the game, saved by the player in reference/achievements, becomes the list
void fetch_pictures(const fs::path& root, const Known& k, const std::function<bool()>& stop);          // both pictures of each, once
void add_here(Known& site, const Here& h);                  // the site's list, with what was unlocked on this computer

// Judges while the game runs: the own list always, the site's while nobody else does. Without the site's conditions,
// which only somebody who is logged in gets, its achievements are judged by rules of this project (here.cpp). Those
// unlocks are never sent to the site.
class Judge {
public:
    using Read = uint32_t (*)(uint32_t address, uint8_t* out, uint32_t count);
    Judge(fs::path root, Read read, std::function<void(const Popup&)> popup, bool italian);
    ~Judge();
    void frame(bool session_active);                        // once per picture
    void unlocked_by_session(uint32_t id);
    void finish();
    struct Inner;
private:
    Inner* in;
};

class Session {
public:
    using Read = uint32_t (*)(uint32_t address, uint8_t* out, uint32_t count);  // console addresses, as the library lists them
    Session(fs::path root, Read read, std::function<void(const Popup&)> popup);
    ~Session();
    void frame();                                           // once per picture of the game, from its own thread
    void finish(double seconds);                            // gives unsent unlocks a last chance; then the session is over
    const State& state() const;
    bool active() const;                                    // the site's achievements are being judged here
    std::function<void(uint32_t)> on_unlock;
    struct Inner;
private:
    Inner* in;
};
rc_client_t* make_client(uint32_t (*read)(uint32_t, uint8_t*, uint32_t, rc_client_t*), void* server_call);  // casual, always
} // namespace pk::ra
