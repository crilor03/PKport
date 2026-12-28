// Achievements while the game runs. The library is only touched from the game's thread; requests travel on another
// one, and their answers wait here until the next picture.
#include "ra.h"

#include "rc_client.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace pk::ra {
namespace {
double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
constexpr uint32_t kServerNotice = 101000000;
}

struct Session::Inner {
    struct Call { std::string url, post, type; bool has_post = false; rc_client_server_callback_t done = nullptr; void* data = nullptr; uint32_t award = 0; Reply reply; };
    // Shared with the network thread, which may outlive the session by one request.
    struct Mail { std::mutex lock; std::condition_variable signal; std::deque<Call> out, in; bool stop = false; };
    std::shared_ptr<Mail> mail = std::make_shared<Mail>();
    fs::path root;
    Read read;
    std::function<void(const Popup&)> popup;
    std::function<void(uint32_t)> told;
    rc_client_t* client = nullptr;
    Account who;
    std::string hash;
    State state{"off", "", 0, 0};
    enum { Idle, LoggingIn, Loading, Playing, Over } step = Idle;
    double again = 0;                               // when to try once more
    bool told_offline = false;
    int awards = 0;                                 // unlocks on their way
    std::vector<uint32_t> unsent;                   // from this session

    static Inner* of(rc_client_t* c) { return (Inner*)rc_client_get_userdata(c); }
    void set(const char* s, const std::string& m = "") {
        if (state.state != s || state.message != m) printf("achievements: %s%s%s\n", s, m.empty() ? "" : ": ", m.c_str());
        state.state = s; state.message = m;
        write_state(root, state);
    }
    void retry(const char* why, const std::string& m) {
        set("offline", m);
        if (!told_offline) popup({Popup::Info, "RetroAchievements", why, "", 0});
        told_offline = true;
        step = Idle;
        again = now() + 30;
    }
    void refuse(const char* s, const std::string& m, const char* text) { set(s, m); popup({Popup::Warning, "RetroAchievements", text, "", 0}); step = Over; }

    void start() {
        step = LoggingIn;
        set("connecting");
        rc_client_begin_login_with_token(client, who.user.c_str(), who.token.c_str(), [](int code, const char* error, rc_client_t* c, void*) { of(c)->logged_in(code, error ? error : ""); }, nullptr);
    }
    void logged_in(int code, const std::string& error) {
        if (code == RC_INVALID_CREDENTIALS || code == RC_EXPIRED_TOKEN || code == RC_ACCESS_DENIED) return refuse("login", error, "login");
        if (code != RC_OK) return retry("offline", error);
        for (auto& w : load_waiting(root)) if (w.user == who.user) resend(w);
        step = Loading;
        rc_client_begin_load_game(client, hash.c_str(), [](int code, const char* error, rc_client_t* c, void*) { of(c)->loaded(code, error ? error : ""); }, nullptr);
    }
    void loaded(int code, const std::string& error) {
        const rc_client_game_t* g = rc_client_get_game_info(client);
        if (code == RC_NO_GAME_LOADED || (code == RC_OK && (!g || !g->id))) return refuse("unsupported", error, "unsupported");
        if (code == RC_LOGIN_REQUIRED || code == RC_INVALID_CREDENTIALS || code == RC_EXPIRED_TOKEN || code == RC_ACCESS_DENIED) return refuse("login", error, "login");
        if (code != RC_OK) return retry("offline", error);
        step = Playing;
        told_offline = false;
        const Known k = remember();
        state.unlocked = k.unlocked(); state.total = (int)k.items.size();
        set("active");
        printf("achievements: %d of %d unlocked, casual mode, disc %s\n", state.unlocked, state.total, hash.c_str());
        char url[256] = "";
        rc_client_game_get_image_url(g, url, sizeof url);
        popup({Popup::Info, g->title, "loaded " + std::to_string(state.unlocked) + " " + std::to_string(state.total), url, 0});
        for (auto& i : k.items) if (!i.unlocked) popup({Popup::Info, "", "", i.badge, 0});     // no title: only fetch the picture
    }
    // Leaves the list and the progress for the launcher.
    Known remember() {
        Known k, before;
        load_known(root, before);
        k.user = who.user;
        k.time = local_time(fs::file_time_type::clock::now());
        const rc_client_game_t* g = rc_client_get_game_info(client);
        if (g && g->title) k.game = g->title;
        rc_client_achievement_list_t* l = rc_client_create_achievement_list(client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
        for (uint32_t b = 0; l && b < l->num_buckets; b++) for (uint32_t i = 0; i < l->buckets[b].num_achievements; i++) {
            const rc_client_achievement_t* a = l->buckets[b].achievements[i];
            if (a->id > kServerNotice) { k.notice = std::string(a->title) + "\n" + a->description; continue; }
            Item x{a->id, a->points, a->title, a->description, "", "", a->measured_progress, a->measured_percent, a->unlocked != 0, (int64_t)a->unlock_time};
            char url[256];
            if (rc_client_achievement_get_image_url(a, RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED, url, sizeof url) == RC_OK) x.badge = url;
            if (rc_client_achievement_get_image_url(a, RC_CLIENT_ACHIEVEMENT_STATE_ACTIVE, url, sizeof url) == RC_OK) x.badge_locked = url;
            for (auto& y : before.items) if (y.id == x.id) x.conditions = y.conditions;
            if (x.progress.empty() && !x.unlocked && before.user == k.user) for (auto& y : before.items) if (y.id == x.id) { x.progress = y.progress; x.percent = y.percent; }
            k.items.push_back(x);
        }
        if (l) rc_client_destroy_achievement_list(l);
        std::vector<Item> sorted;                   // in the order of the set, as the launcher had it
        for (auto& y : before.items) for (auto& x : k.items) if (x.id == y.id) sorted.push_back(x);
        for (auto& x : k.items) { bool there = false; for (auto& y : sorted) there = there || y.id == x.id; if (!there) sorted.push_back(x); }
        k.items = sorted;
        save_known(root, k);
        return k;
    }
    void event(const rc_client_event_t* e) {
        switch (e->type) {
            case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: {
                const rc_client_achievement_t* a = e->achievement;
                char url[256] = "";
                rc_client_achievement_get_image_url(a, RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED, url, sizeof url);
                printf("achievements: unlocked %u '%s'\n", a->id, a->title);
                fflush(stdout);
                if (a->id > kServerNotice) { popup({Popup::Warning, a->title, a->description, url, 0}); return; }
                popup({Popup::Unlock, a->title, a->description, url, a->points});
                const Known k = remember();
                state.unlocked = k.unlocked();
                write_state(root, state);
                if (told) told(a->id);
                break;
            }
            case RC_CLIENT_EVENT_GAME_COMPLETED: popup({Popup::Info, "RetroAchievements", "completed", "", 0}); break;
            case RC_CLIENT_EVENT_DISCONNECTED: popup({Popup::Warning, "RetroAchievements", "lost", "", 0}); set("offline"); break;
            case RC_CLIENT_EVENT_RECONNECTED: popup({Popup::Info, "RetroAchievements", "back", "", 0}); set("active"); break;
            case RC_CLIENT_EVENT_SERVER_ERROR:
                printf("achievements: the server refused %s %u: %s\n", e->server_error->api, e->server_error->related_id, e->server_error->error_message);
                popup({Popup::Warning, "RetroAchievements", e->server_error->error_message ? e->server_error->error_message : "", "", 0});
                break;
            default: break;                         // leaderboards belong to the other mode
        }
    }

    // --- requests ---
    void post(Call&& c) { std::lock_guard g(mail->lock); mail->out.push_back(std::move(c)); mail->signal.notify_one(); }
    static uint32_t awarded(const std::string& p) {         // which unlock a request is about, 0 for others
        if (p.find("r=awardachievement&") == std::string::npos) return 0;
        const size_t at = p.find("&a=");
        return at == std::string::npos ? 0 : (uint32_t)strtoul(p.c_str() + at + 3, nullptr, 10);
    }
    static void server(const rc_api_request_t* q, rc_client_server_callback_t done, void* data, rc_client_t* c) {
        Inner& s = *of(c);
        Call k{q->url, q->post_data ? q->post_data : "", q->content_type ? q->content_type : "", q->post_data != nullptr, done, data, 0, {}};
        k.award = awarded(k.post);
        if (k.award) {
            s.awards++;
            bool known = false;
            for (uint32_t id : s.unsent) known = known || id == k.award;
            if (!known) { s.unsent.push_back(k.award); add_waiting(s.root, {s.who.user, k.award, (int64_t)time(nullptr)}); }
        }
        s.post(std::move(k));
    }
    void resend(const Waiting& w);                  // below: an unlock of an earlier session
    void answers() {
        std::deque<Call> list;
        { std::lock_guard g(mail->lock); list.swap(mail->in); }
        for (Call& c : list) {
            if (c.award) {
                awards--;
                Json j;
                std::string e;
                // "Success" is also given for something that was already unlocked
                if (c.reply.status == 200 && Json::parse(c.reply.body, j, e) && j["Success"].b) { remove_waiting(root, who.user, c.award); std::erase(unsent, c.award); }
            }
            if (!c.done) continue;
            rc_api_server_response_t r{};
            r.body = c.reply.body.c_str(); r.body_length = c.reply.body.size();
            r.http_status_code = c.reply.status ? c.reply.status : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
            c.done(&r, c.data);
        }
    }
};
} // namespace pk::ra

#include "rc_api_runtime.h"
namespace pk::ra {
void Session::Inner::resend(const Waiting& w) {
    rc_api_award_achievement_request_t p{};
    rc_api_request_t q;
    p.username = who.user.c_str(); p.api_token = who.token.c_str(); p.achievement_id = w.id; p.game_hash = hash.c_str();
    p.seconds_since_unlock = (uint32_t)std::max<int64_t>(0, time(nullptr) - w.when);
    rc_api_host_t h{};
    h.host = h.media_host = host();
    if (rc_api_init_award_achievement_request_hosted(&q, &p, host() ? &h : nullptr) != RC_OK) return;
    awards++;
    printf("achievements: sending unlock %u of an earlier session\n", w.id);
    post({q.url, q.post_data, q.content_type ? q.content_type : "", true, nullptr, nullptr, w.id, {}});
    rc_api_destroy_request(&q);
}

Session::Session(fs::path root, Read read, std::function<void(const Popup&)> popup) : in(new Inner) {
    in->root = std::move(root); in->read = read; in->popup = std::move(popup);
    if (!load_account(in->root, in->who)) { in->set("off"); in->step = Inner::Over; return; }
    in->hash = disc_hash(in->root);
    if (in->hash.empty()) { in->set("unsupported", "the disc could not be identified"); in->step = Inner::Over; return; }
    in->client = make_client([](uint32_t a, uint8_t* out, uint32_t n, rc_client_t* c) -> uint32_t { return Inner::of(c)->read(a, out, n); }, (void*)&Inner::server);
    rc_client_set_userdata(in->client, in);
    rc_client_set_event_handler(in->client, [](const rc_client_event_t* e, rc_client_t* c) { Inner::of(c)->event(e); });
    rc_client_enable_logging(in->client, RC_CLIENT_LOG_LEVEL_WARN, [](const char* m, const rc_client_t*) { printf("achievements: %s\n", m); });
    std::thread([mail = in->mail] {
        for (;;) {
            Inner::Call c;
            {
                std::unique_lock l(mail->lock);
                mail->signal.wait(l, [&] { return mail->stop || !mail->out.empty(); });
                if (mail->out.empty()) return;
                c = std::move(mail->out.front());
                mail->out.pop_front();
            }
            c.reply = http(c.url, c.has_post ? &c.post : nullptr, c.type);
            std::lock_guard l(mail->lock);
            mail->in.push_back(std::move(c));
        }
    }).detach();
}
void Session::frame() {
    if (!in->client || in->step == Inner::Over) return;
    in->told = on_unlock;
    in->answers();
    if (in->step == Inner::Idle && now() >= in->again) in->start();
    rc_client_do_frame(in->client);
}
void Session::finish(double seconds) {
    if (!in->client) return;
    if (in->step == Inner::Playing) in->remember();
    for (const double end = now() + seconds; in->awards > 0 && now() < end;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        in->answers();
        rc_client_idle(in->client);
    }
    if (!in->unsent.empty()) printf("achievements: %d unlocks could not be sent yet; they are kept for next time\n", (int)in->unsent.size());
    { std::lock_guard g(in->mail->lock); in->mail->stop = true; in->mail->out.clear(); in->mail->signal.notify_one(); }
    rc_client_destroy(in->client);
    in->client = nullptr;
    in->step = Inner::Over;
    in->state.message.clear();
    in->state.state = "off";
    write_state(in->root, in->state);
}
const State& Session::state() const { return in->state; }
bool Session::active() const { return in->step == Inner::Playing; }
Session::~Session() { finish(0); delete in; }
} // namespace pk::ra
