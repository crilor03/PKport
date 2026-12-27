// RetroAchievements, casual mode only. The conditions of the achievements come from the server and are judged by the
// official library (rcheevos); this project contains no list of achievements, no conditions and no game number.
//
// The game uses Session. The launcher uses the functions that wait for an answer.
#pragma once
#include "core.h"

#include <cstdint>
#include <functional>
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

class Session {
public:
    using Read = uint32_t (*)(uint32_t address, uint8_t* out, uint32_t count);  // console addresses, as the library lists them
    Session(fs::path root, Read read, std::function<void(const Popup&)> popup);
    ~Session();
    void frame();                                           // once per picture of the game, from its own thread
    void finish(double seconds);                            // gives unsent unlocks a last chance; then the session is over
    const State& state() const;
    struct Inner;
private:
    Inner* in;
};
rc_client_t* make_client(uint32_t (*read)(uint32_t, uint8_t*, uint32_t, rc_client_t*), void* server_call);  // casual, always
} // namespace pk::ra
