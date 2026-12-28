#include "ra.h"

#include "rc_api_runtime.h"
#include "rc_api_user.h"
#include "rc_client.h"
#include "rc_consoles.h"
#include "rc_hash.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dpapi.h>
#include <winhttp.h>

#include <algorithm>
#include <ctime>
#include <mutex>

namespace pk::ra {
namespace {
constexpr uint32_t kServerNotice = 101000000;       // the server's own messages come as achievements from here on
std::mutex g_files;

bool ends_with_host(const std::wstring& name, const std::wstring& end) { return name == end || (name.size() > end.size() && name.ends_with(L"." + end)); }
struct Handle { HINTERNET h; ~Handle() { if (h) WinHttpCloseHandle(h); } operator HINTERNET() const { return h; } };

// Encrypted by Windows with a key of the signed-in user; useless on another computer or account.
bool write_secret(const fs::path& p, const std::string& text) {
    DATA_BLOB in{(DWORD)text.size(), (BYTE*)text.data()}, out{};
    if (!CryptProtectData(&in, L"PK", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    const bool ok = write_text(p, std::string((char*)out.pbData, out.cbData));
    LocalFree(out.pbData);
    return ok;
}
bool read_secret(const fs::path& p, std::string& text) {
    std::string raw;
    if (!read_text(p, raw) || raw.empty()) return false;
    DATA_BLOB in{(DWORD)raw.size(), (BYTE*)raw.data()}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    text.assign((char*)out.pbData, out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}
fs::path token_file(const fs::path& root) { return root / "config/achievements.token"; }
fs::path waiting_file(const fs::path& root) { return root / "config/achievements-waiting.token"; }

rc_api_host_t* hosts() { static rc_api_host_t h{}; h.host = h.media_host = host(); return host() ? &h : nullptr; }
rc_api_server_response_t given(const Reply& r) {
    rc_api_server_response_t s{};
    s.body = r.body.c_str(); s.body_length = r.body.size(); s.http_status_code = r.status ? r.status : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    return s;
}
Reply send(rc_api_request_t& q) {
    const std::string post = q.post_data ? q.post_data : "";
    Reply r = http(q.url, q.post_data ? &post : nullptr, q.content_type ? q.content_type : "");
    rc_api_destroy_request(&q);
    return r;
}
Result judge(const Reply& r, int code, const rc_api_response_t& a, std::string& message) {
    if (code == RC_OK && a.succeeded) return Result::Ok;
    message = a.error_message ? a.error_message : r.status ? rc_error_str(code) : "";
    if (r.status == 0 || r.status >= 500 || r.status == 429) return Result::NoConnection;
    if (code == RC_INVALID_CREDENTIALS || code == RC_EXPIRED_TOKEN || code == RC_ACCESS_DENIED || r.status == 401 || r.status == 403) return Result::LoginNeeded;
    return code == RC_NOT_FOUND || r.status == 404 ? Result::NotSupported : Result::Failed;
}
}

// --- network ---------------------------------------------------------------------------
const char* host() {
    // Tests run against a small server on this computer. No other address is ever accepted.
    static const std::string h = [] { const char* e = getenv("PK_RA_HOST"); std::string s = e ? e : ""; return s.starts_with("http://127.0.0.1:") ? s : std::string(); }();
    return h.empty() ? nullptr : h.c_str();
}
const std::string& user_agent() {
    static const std::string s = [] {
        char clause[64] = "", os[48];
        rc_client_t* c = make_client([](uint32_t, uint8_t*, uint32_t, rc_client_t*) -> uint32_t { return 0; }, nullptr);
        rc_client_get_user_agent_clause(c, clause, sizeof clause);
        rc_client_destroy(c);
        OSVERSIONINFOW v{};
        v.dwOSVersionInfoSize = sizeof v;
        if (auto f = (LONG(WINAPI*)(OSVERSIONINFOW*))(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")) f(&v);
        snprintf(os, sizeof os, " (Windows NT %lu.%lu) ", v.dwMajorVersion, v.dwMinorVersion);
        return std::string("PK-OutOfTheShadows-PC/") + kEngineVersion + ".0" + os + clause;
    }();
    return s;
}
Reply http(const std::string& url, const std::string* post, const std::string& type) {
    Reply r;
    const std::wstring u = path_of(url).native();
    URL_COMPONENTS c{};
    c.dwStructSize = sizeof c;
    wchar_t name[256] = L"", path[4096] = L"";
    c.lpszHostName = name; c.dwHostNameLength = 256; c.lpszUrlPath = path; c.dwUrlPathLength = 4096;
    if (!WinHttpCrackUrl(u.c_str(), 0, 0, &c)) return r;
    const bool secure = c.nScheme == INTERNET_SCHEME_HTTPS, test = host() && url.starts_with(std::string(host()) + "/");
    if (!test && !(secure && ends_with_host(name, L"retroachievements.org"))) return r;
    Handle session{WinHttpOpen(path_of(user_agent()).native().c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session) return r;
    WinHttpSetTimeouts(session, 5000, 5000, 10000, 15000);
    Handle connection{WinHttpConnect(session, name, c.nPort, 0)};
    if (!connection) return r;
    Handle request{WinHttpOpenRequest(connection, post ? L"POST" : L"GET", path, nullptr, nullptr, nullptr, secure ? WINHTTP_FLAG_SECURE : 0)};
    if (!request) return r;
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;     // a token is only ever sent where it was meant to go
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
    const std::wstring head = post ? L"Content-Type: " + path_of(type.empty() ? "application/x-www-form-urlencoded" : type).native() : L"";
    if (!WinHttpSendRequest(request, head.empty() ? nullptr : head.c_str(), (DWORD)-1, post ? (void*)post->data() : nullptr, post ? (DWORD)post->size() : 0, post ? (DWORD)post->size() : 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr)) return r;
    DWORD status = 0, n = sizeof status;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &n, nullptr);
    char b[16384];
    for (;;) {
        if (!WinHttpReadData(request, b, sizeof b, &n)) return {};      // cut off half way: as if it had not come
        if (!n) break;
        r.body.append(b, n);
        if (r.body.size() > 32u << 20) return {};
    }
    r.status = (int)status;
    return r;
}

rc_client_t* make_client(uint32_t (*read)(uint32_t, uint8_t*, uint32_t, rc_client_t*), void* server_call) {
    static auto nowhere = [](const rc_api_request_t*, rc_client_server_callback_t done, void* data, rc_client_t*) {
        rc_api_server_response_t s{};
        s.http_status_code = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
        done(&s, data);
    };
    rc_client_t* c = rc_client_create(read, server_call ? (rc_client_server_call_t)server_call : (rc_client_server_call_t)nowhere);
    rc_client_set_hardcore_enabled(c, 0);           // the rules for ports: casual only, so no leaderboards either
    if (host()) rc_client_set_host(c, host());
    return c;
}

// --- account ------------------------------------------------------------------------------
bool load_account(const fs::path& root, Account& out) {
    std::string t, e;
    Json j;
    if (!read_secret(token_file(root), t) || !Json::parse(t, j, e)) return false;
    out = {j["user"].str(), j["token"].str()};
    return !out.user.empty() && !out.token.empty();
}
bool save_account(const fs::path& root, const Account& a) {
    Json j = Json::object();
    j.set("user", a.user); j.set("token", a.token);
    return write_secret(token_file(root), j.dump());
}
void forget_account(const fs::path& root) {
    std::error_code e;
    fs::remove(token_file(root), e);
    // the list stays, without what the account had unlocked: it can be played for on this computer
    if (Known k; load_known(root, k)) { k.user.clear(); k.notice.clear(); for (auto& i : k.items) { i.unlocked = false; i.when = 0; i.progress.clear(); i.percent = 0; } save_known(root, k); }
    write_state(root, {"off", "", 0, 0});
}
Result login(const fs::path& root, const std::string& user, std::string& password, std::string& message) {
    struct Out { int code = RC_NO_RESPONSE; std::string text; Account a; } out;
    int status = 0;
    static thread_local int* seen;
    seen = &status;
    rc_client_t* c = make_client([](uint32_t, uint8_t*, uint32_t, rc_client_t*) -> uint32_t { return 0; },
        (void*)+[](const rc_api_request_t* q, rc_client_server_callback_t done, void* data, rc_client_t*) {
            std::string post = q->post_data ? q->post_data : "";
            Reply r = http(q->url, q->post_data ? &post : nullptr, q->content_type ? q->content_type : "");
            SecureZeroMemory(post.data(), post.size());
            *seen = r.status;
            auto s = given(r);
            done(&s, data);
        });
    rc_client_begin_login_with_password(c, user.c_str(), password.c_str(), [](int code, const char* error, rc_client_t* c, void* p) {
        Out& o = *(Out*)p;
        o.code = code;
        if (error) o.text = error;
        if (const rc_client_user_t* u = code == RC_OK ? rc_client_get_user_info(c) : nullptr) o.a = {u->username, u->token};
    }, &out);
    SecureZeroMemory(password.data(), password.size());
    password.clear();
    rc_client_destroy(c);
    message = out.text;
    if (out.code != RC_OK) return !status || status >= 500 || status == 429 ? Result::NoConnection : out.code == RC_INVALID_CREDENTIALS || out.code == RC_ACCESS_DENIED || out.code == RC_EXPIRED_TOKEN ? Result::LoginNeeded : Result::Failed;
    if (!save_account(root, out.a)) { message = "config/achievements.token could not be written"; return Result::Failed; }
    return Result::Ok;
}

// --- identification ---------------------------------------------------------------------------
std::string disc_hash(const fs::path& root) {
    char hash[33] = "";
    rc_hash_iterator_t it;
    const std::string path = utf8(root / "assets/extracted/disc/game.cue");
    std::error_code e;
    if (!fs::exists(root / "assets/extracted/disc/game.cue", e)) {       // the index of the disc is one line that never differs
        if (!fs::exists(root / "assets/extracted/disc/game.bin", e)) return "";
        write_text(root / "assets/extracted/disc/game.cue", "FILE \"game.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n");
    }
    rc_hash_initialize_iterator(&it, path.c_str(), nullptr, 0);
    const int ok = rc_hash_generate(hash, RC_CONSOLE_PLAYSTATION_2, &it);
    rc_hash_destroy_iterator(&it);
    return ok ? hash : "";
}
Result find_game(const std::string& hash, uint32_t& game) {
    rc_api_resolve_hash_request_t p{};
    rc_api_request_t q;
    p.game_hash = hash.c_str();
    if (rc_api_init_resolve_hash_request_hosted(&q, &p, hosts()) != RC_OK) return Result::Failed;
    const Reply r = send(q);
    rc_api_resolve_hash_response_t a;
    auto s = given(r);
    const int code = rc_api_process_resolve_hash_server_response(&a, &s);
    std::string m;
    const Result out = judge(r, code, a.response, m);
    game = code == RC_OK ? a.game_id : 0;
    rc_api_destroy_resolve_hash_response(&a);
    return out == Result::Ok && !game ? Result::NotSupported : out;
}

// --- the list -------------------------------------------------------------------------------------
int Known::unlocked() const { return (int)std::count_if(items.begin(), items.end(), [](auto& i) { return i.unlocked; }); }
int Known::points() const { int n = 0; for (auto& i : items) n += (int)i.points; return n; }
int Known::points_unlocked() const { int n = 0; for (auto& i : items) if (i.unlocked) n += (int)i.points; return n; }
bool load_known(const fs::path& root, Known& out) {
    std::string t, e;
    Json j;
    { std::lock_guard g(g_files); if (!read_text(root / "cache/achievements/list.json", t)) return false; }
    if (!Json::parse(t, j, e)) return false;
    out = {j["user"].str(), j["game"].str(), j["notice"].str(), j["time"].str(), {}};
    for (auto& a : j["achievements"].a)
        out.items.push_back({(uint32_t)a["id"].n, (uint32_t)a["points"].n, a["title"].str(), a["description"].str(), a["badge"].str(), a["badge_locked"].str(),
                             a["progress"].str(), (float)a["percent"].n, a["unlocked"].b, (int64_t)a["when"].n, a["conditions"].str()});
    return true;
}
bool save_known(const fs::path& root, const Known& k) {
    Json j = Json::object(), all = Json::array();
    j.set("user", k.user); j.set("game", k.game); j.set("notice", k.notice); j.set("time", k.time);
    for (auto& i : k.items) {
        Json a = Json::object();
        a.set("id", (double)i.id); a.set("points", (double)i.points); a.set("title", i.title); a.set("description", i.text); a.set("badge", i.badge); a.set("badge_locked", i.badge_locked);
        a.set("progress", i.progress); a.set("percent", (double)i.percent); a.set("unlocked", i.unlocked); a.set("when", (double)i.when); a.set("conditions", i.conditions);
        all.a.push_back(a);
    }
    j.set("achievements", all);
    std::lock_guard g(g_files);
    return write_text(root / "cache/achievements/list.json", j.dump() + "\n");
}
fs::path badge_file(const fs::path& root, const std::string& url) {
    std::string name = url.substr(url.find_last_of('/') + 1);
    std::erase_if(name, [](char c) { return !isalnum((unsigned char)c) && c != '_' && c != '-' && c != '.'; });
    if (name.empty() || name[0] == '.') return {};
    return root / "cache/achievements/badges" / name;
}
bool fetch_badge(const fs::path& root, const std::string& url) {
    const fs::path to = badge_file(root, url);
    std::error_code e;
    if (to.empty()) return false;
    if (fs::exists(to, e)) return true;
    const Reply r = http(url, nullptr);
    return r.status == 200 && r.body.starts_with("\x89PNG") && write_text(to, r.body);
}

void fetch_pictures(const fs::path& root, const Known& k, const std::function<bool()>& stop) {
    int missing = 0;
    for (bool locked : {false, true}) for (auto& i : k.items) {
        if (stop() || missing > 3) return;                      // no connection: another time
        const std::string& url = locked ? i.badge_locked : i.badge;
        if (!url.empty() && !fetch_badge(root, url)) missing++;
    }
}
// The page carries its data as one JSON text. Only names, descriptions, points and the addresses of the pictures are used.
bool import_page(const fs::path& root) {
    std::error_code e;
    for (auto& f : fs::directory_iterator(root / "reference/achievements", e)) {
        std::string t, why;
        if ((f.path().extension() != ".html" && f.path().extension() != ".htm") || !read_text(f.path(), t)) continue;
        const std::string mark = "type=\"application/json\">";
        size_t at = t.find("data-page=\"app\"");
        if (at == std::string::npos || (at = t.find(mark, at)) == std::string::npos) continue;
        at += mark.size();
        Json j;
        if (!Json::parse(t.substr(at, t.find("</script>", at) - at), j, why)) { printf("achievements: the saved page cannot be read: %s\n", why.c_str()); continue; }
        const Json& game = j["props"]["game"];
        Known k;
        k.game = game["title"].str();
        for (auto& set : game["gameAchievementSets"].a) {
            if (!k.items.empty()) break;                        // the first is the set of the game itself
            for (auto& a : set["achievementSet"]["achievements"].a)
                k.items.push_back({(uint32_t)a["id"].n, (uint32_t)a["points"].n, a["title"].str(), a["description"].str(), a["badgeUnlockedUrl"].str(), a["badgeLockedUrl"].str(), "", 0, false, 0, ""});
        }
        if (k.items.empty() || !save_known(root, k)) continue;
        // the pictures saved with the page: the grey ones
        fs::path folder = f.path();
        folder.replace_extension();
        folder += "_files";
        for (auto& i : k.items) for (const std::string& url : {i.badge, i.badge_locked}) {
            const fs::path to = badge_file(root, url), from = to.empty() ? to : folder / to.filename();
            if (to.empty() || fs::exists(to, e) || !fs::exists(from, e)) continue;
            fs::create_directories(to.parent_path(), e);
            fs::copy_file(from, to, e);
        }
        printf("achievements: %zu from the page you saved\n", k.items.size());
        return true;
    }
    return false;
}

Result synchronise(const fs::path& root, Known& out, std::string& message) {
    Account who;
    if (!load_account(root, who)) return Result::LoginNeeded;
    const std::string hash = disc_hash(root);
    if (hash.empty()) { message = "The game has not been installed from your disc image yet."; return Result::Failed; }
    // unlocks that could not be sent while playing
    for (auto& w : load_waiting(root)) {
        if (w.user != who.user) continue;
        rc_api_award_achievement_request_t p{};
        rc_api_request_t q;
        p.username = who.user.c_str(); p.api_token = who.token.c_str(); p.achievement_id = w.id; p.game_hash = hash.c_str();
        p.seconds_since_unlock = (uint32_t)std::max<int64_t>(0, time(nullptr) - w.when);
        if (rc_api_init_award_achievement_request_hosted(&q, &p, hosts()) != RC_OK) continue;
        const Reply r = send(q);
        rc_api_award_achievement_response_t a;
        auto s = given(r);
        const int code = rc_api_process_award_achievement_server_response(&a, &s);
        const Result got = judge(r, code, a.response, message);
        rc_api_destroy_award_achievement_response(&a);
        if (got == Result::NoConnection || got == Result::LoginNeeded) return got;
        remove_waiting(root, who.user, w.id);       // accepted, or refused for good
    }
    Known k, before;
    load_known(root, before);
    k.user = who.user;
    uint32_t game = 0;
    {
        rc_api_fetch_game_sets_request_t p{};
        rc_api_request_t q;
        p.username = who.user.c_str(); p.api_token = who.token.c_str(); p.game_hash = hash.c_str();
        if (rc_api_init_fetch_game_sets_request_hosted(&q, &p, hosts()) != RC_OK) return Result::Failed;
        const Reply r = send(q);
        rc_api_fetch_game_sets_response_t a;
        auto s = given(r);
        const int code = rc_api_process_fetch_game_sets_server_response(&a, &s);
        Result got = judge(r, code, a.response, message);
        if (got == Result::Ok && !a.id) got = Result::NotSupported;
        if (got == Result::Ok) {
            game = a.id;
            k.game = a.title;
            for (uint32_t i = 0; i < a.num_sets; i++) for (uint32_t n = 0; n < a.sets[i].num_achievements; n++) {
                const auto& x = a.sets[i].achievements[n];
                if (x.id > kServerNotice) { k.notice = std::string(x.title) + "\n" + x.description; continue; }
                if (x.category != RC_ACHIEVEMENT_CATEGORY_CORE) continue;
                Item y{x.id, x.points, x.title, x.description, x.badge_url ? x.badge_url : "", x.badge_locked_url ? x.badge_locked_url : "", "", 0, false, 0, x.definition ? x.definition : ""};
                for (auto& b : before.items) if (b.id == x.id && before.user == k.user) { y.progress = b.progress; y.percent = b.percent; y.when = b.when; }
                k.items.push_back(y);
            }
        }
        rc_api_destroy_fetch_game_sets_response(&a);
        if (got != Result::Ok) return got;
    }
    for (uint32_t hard = 0; hard < 2; hard++) {     // earned in either way, with any program; asking changes nothing
        rc_api_fetch_user_unlocks_request_t p{};
        rc_api_request_t q;
        p.username = who.user.c_str(); p.api_token = who.token.c_str(); p.game_id = game; p.hardcore = hard;
        if (rc_api_init_fetch_user_unlocks_request_hosted(&q, &p, hosts()) != RC_OK) return Result::Failed;
        const Reply r = send(q);
        rc_api_fetch_user_unlocks_response_t a;
        auto s = given(r);
        const int code = rc_api_process_fetch_user_unlocks_server_response(&a, &s);
        const Result got = judge(r, code, a.response, message);
        if (got == Result::Ok) for (uint32_t i = 0; i < a.num_achievement_ids; i++) for (auto& x : k.items) if (x.id == a.achievement_ids[i]) x.unlocked = true;
        rc_api_destroy_fetch_user_unlocks_response(&a);
        if (got != Result::Ok) return got;
    }
    k.time = local_time(fs::file_time_type::clock::now());
    save_known(root, k);
    out = k;
    return Result::Ok;
}

// --- unlocks waiting for a connection -----------------------------------------------------------------
std::vector<Waiting> load_waiting(const fs::path& root) {
    std::vector<Waiting> out;
    std::string t, e;
    Json j;
    if (read_secret(waiting_file(root), t) && Json::parse(t, j, e)) for (auto& a : j.a) out.push_back({a["user"].str(), (uint32_t)a["id"].n, (int64_t)a["when"].n});
    return out;
}
static void save_waiting(const fs::path& root, const std::vector<Waiting>& list) {
    std::error_code e;
    if (list.empty()) { fs::remove(waiting_file(root), e); return; }
    Json all = Json::array();
    for (auto& w : list) { Json a = Json::object(); a.set("user", w.user); a.set("id", (double)w.id); a.set("when", (double)w.when); all.a.push_back(a); }
    write_secret(waiting_file(root), all.dump());
}
void add_waiting(const fs::path& root, const Waiting& w) {
    auto l = load_waiting(root);
    for (auto& x : l) if (x.user == w.user && x.id == w.id) return;      // the first time counts
    l.push_back(w);
    save_waiting(root, l);
}
void remove_waiting(const fs::path& root, const std::string& user, uint32_t id) {
    auto l = load_waiting(root);
    if (std::erase_if(l, [&](auto& w) { return w.user == user && w.id == id; })) save_waiting(root, l);
}

bool has_unlocks(const fs::path& root) {
    const Here h = load_here(root);
    if (!h.own.empty() || !h.site.empty() || !load_waiting(root).empty()) return true;
    Known k;
    return load_known(root, k) && std::any_of(k.items.begin(), k.items.end(), [](const Item& i) { return i.unlocked || !i.progress.empty(); });
}
bool erase_unlocks(const fs::path& root) {
    std::error_code e;
    fs::remove(root / "config/achievements.json", e);
    fs::remove(waiting_file(root), e);
    if (Known k; load_known(root, k)) {
        for (auto& i : k.items) { i.unlocked = false; i.when = 0; i.progress.clear(); i.percent = 0; }
        save_known(root, k);
    }
    write_state(root, {"off", "", 0, 0});
    return !has_unlocks(root);
}

void write_state(const fs::path& root, const State& s) {
    Json j = Json::object();
    j.set("state", s.state); j.set("message", s.message); j.set("unlocked", s.unlocked); j.set("total", s.total);
    write_text(root / "logs/achievements.json", j.dump() + "\n");
}
State read_state(const fs::path& root) {
    std::string t, e;
    Json j;
    if (!read_text(root / "logs/achievements.json", t) || !Json::parse(t, j, e)) return {"off", "", 0, 0};
    return {j["state"].str(), j["message"].str(), (int)j["unlocked"].n, (int)j["total"].n};
}
} // namespace pk::ra
