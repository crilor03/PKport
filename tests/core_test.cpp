// Settings, mods, saves and installation checks, in a folder of their own.
// Usage: core_test <empty folder> <folder with a real save of the game: BASLUS-20478pksave inside> [project folder]
#include "core.h"
#include "image.h"

#include <cstdio>
#include <cstring>

using namespace pk;
static int g_count, g_failed;
static void check(bool ok, const char* what) { g_count++; if (!ok) { g_failed++; printf("FAIL  %s\n", what); } }
static fs::path g_dir;
static void mod(const std::string& folder, const std::string& json, std::initializer_list<const char*> files) {
    write_text(g_dir / "mods" / path_of(folder) / "mod.json", json);
    for (const char* f : files) write_text(g_dir / "mods" / path_of(folder) / f, folder + ":" + f);
}
static size_t at(const Mods& m, const char* id) { for (size_t i = 0; i < m.list.size(); i++) if (m.list[i].id == id) return i; return 999; }

static void settings() {
    const fs::path f = g_dir / "config/game.ini";
    Settings s;
    check(!s.load(f) && s.get("frame_rate") == "auto", "standards without a file");
    write_text(f, "# mine\r\nframe_rate = 144  # note\nold_thing = 5\nvsync = 0\nvsync = 1\nkey_cross = Left Ctrl\naspect_ratio=16:9\n");
    check(s.load(f) && s.get("frame_rate") == "144" && s.get("vsync") == "1" && s.get("key_cross") == "Left Ctrl", "values are read");
    check(s.problems.size() == 1 && s.problems[0].find("old_thing") != std::string::npos, "unknown entry is reported");
    s.set("frame_rate", "60");
    std::string t;
    check(s.save(f) && read_text(f, t) && t.find("# mine") == 0 && t.find("old_thing = 5") != std::string::npos && t.find("frame_rate = 60") != std::string::npos, "comments and unknown lines stay");
    Settings again;
    again.load(f);
    check(again == s && t.find("volume_music = 1") != std::string::npos, "all entries are written and read back");
    write_text(f, "vsync = 0\n# 1 gives the game's panels clean edges\nsharp_signs = 1\n# mine\nrumble = 1\n");
    check(s.load(f) && s.problems.empty() && s.save(f) && read_text(f, t) && t.find("sharp_signs") == std::string::npos && t.find("1 gives") == std::string::npos && t.starts_with("vsync = 0\n# mine\nrumble = 1\n"), "a setting that is gone leaves the file, with its explanation");
    write_text(f, "render_scale = 2\nwindow_width = 1280\nwindow_height = 960\n");
    s.load(f);
    check(s.get("window_height") == "720" && s.get("render_scale") == "auto", "old standards are brought up to date");
    check(aspect_of("auto") == 0 && aspect_of("16:9") > 1.77f && aspect_of("1:1") > 1.33f && aspect_of("9:1") < 2.14f, "aspect ratios");
}
static void json() {
    Json j;
    std::string e;
    check(Json::parse(R"({"a":[1,2.5,-3e2],"b":{"c":"x\n\u00e8\ud83d\ude00"},"d":true,"e":null})", j, e) && j["a"].a[2].n == -300 && j["b"]["c"].s == "x\n\xc3\xa8\xf0\x9f\x98\x80" && j["d"].b, "json is read");
    Json k;
    check(Json::parse(j.dump(), k, e) && k.dump() == j.dump(), "json survives writing");
    int bad = 0;
    for (const char* t : {"", "{", "[1,]", "{\"a\" 1}", "[1] 2", "\"open", "nul", "{1:2}", "[\"a\nb\"]", "\"\\q\"", "-"}) bad += !Json::parse(t, j, e) && !e.empty();
    check(bad == 11, "broken json is refused with a reason");
    check(!Json::parse(std::string(5000, '['), j, e), "deep nesting is refused");
}
static void mods() {
    mod("base", R"({"id":"base","name":"Base","version":"1.2","author":"T"})", {"files/gamebin/a.lvl", "textures/x/ABCD.png"});
    mod("top", R"({"id":"top","name":"Top","version":"2.0.1","dependencies":[{"id":"base","version":"1.1"}],"options":[{"id":"size","name":"Size","default":"big","choices":[{"id":"small","folder":"o/small"},{"id":"big","folder":"o/big"}]}]})", {"files/GAMEBIN/A.LVL", "o/small/sounds/11.wav", "o/big/music/22.wav"});
    mod("enemy", R"({"id":"enemy","version":"1","conflicts":["base"]})", {"files/B.LVL"});
    mod("future", R"({"id":"future","version":"1","engine":"99"})", {"files/C.LVL"});
    mod("other-game", R"({"id":"other-game","version":"1","game":"SLES-00000 1.00"})", {"files/C.LVL"});
    mod("broken", R"({"id":"broken",})", {});
    mod("nasty", R"({"id":"nasty","version":"1","options":[{"id":"a","choices":[{"id":"x","folder":"../../config"},{"id":"y"}]}]})", {});
    Mods m;
    m.load(g_dir);
    check(m.list.size() == 7 && !m.list[at(m, "broken")].broken.empty() && !m.list[at(m, "nasty")].broken.empty(), "mods are found; bad ones say why");
    check(m.resolve().empty(), "new mods are off");
    m.enable(at(m, "top"), true);
    check(m.list[at(m, "top")].problems.size() == 1 && m.resolve().empty(), "a missing base keeps a mod out");
    m.enable(at(m, "base"), true);
    m.enable(at(m, "top"), true);
    auto r = m.resolve();
    check(at(m, "top") < at(m, "base") && r.size() == 3 && r["files/GAMEBIN/A.LVL"].mod == "top" && r.count("textures/abcd") && r.count("music/22"), "winner, sub-folders and the standard option");
    check(m.overlaps().size() == 1 && m.overlaps().begin()->second[0] == "Top", "shared files are listed, winner first");
    m.list[at(m, "top")].chosen["size"] = "small";
    check(m.resolve().count("sounds/11") && !m.resolve().count("music/22"), "an option changes the files");
    m.move(at(m, "base"), 0);
    check(!m.list[at(m, "top")].problems.empty(), "moving the base above is noticed");
    m.enable(at(m, "top"), true);
    check(m.list[at(m, "top")].problems.empty(), "switching on puts it in order");
    m.enable(at(m, "enemy"), true);
    check(!m.list[at(m, "enemy")].problems.empty() && !m.list[at(m, "base")].problems.empty() && !m.list[at(m, "top")].problems.empty() && m.resolve().empty(), "a conflict stops both, and what builds on them");
    m.enable(at(m, "enemy"), false);
    m.enable(at(m, "future"), true);
    m.enable(at(m, "other-game"), true);
    check(!m.list[at(m, "future")].problems.empty() && !m.list[at(m, "other-game")].problems.empty(), "versions of port and game are compared");
    check(m.save(), "the list is written");
    Mods n;
    n.load(g_dir);
    check(n.list.size() == 7 && n.list[0].id == m.list[0].id && n.list[at(n, "top")].enabled && n.list[at(n, "top")].option(n.list[at(n, "top")].options[0]) == "small" && n.resolve().size() == m.resolve().size(), "order, state and options are read back");
    check(compare_versions("1.10", "1.9") > 0 && compare_versions("1.0", "1") == 0 && compare_versions("0.12", "0.12.1") < 0, "versions");
    // installing
    std::string msg;
    const fs::path src = g_dir / "download/My Mod";
    write_text(src / "inner/mod.json", R"({"id":"new-one","name":"New","version":"1.0"})");
    write_text(src / "inner/textures/00.png", "x");
    check(n.install(src, false, msg) == Mods::Install::Done && fs::exists(g_dir / "mods/new-one/textures/00.png") && at(n, "new-one") != 999, "a folder is installed");
    write_text(src / "inner/mod.json", R"({"id":"new-one","name":"New","version":"1.1"})");
    check(n.install(src, false, msg) == Mods::Install::Exists && msg.find("1.0") != std::string::npos, "an installed one is not replaced without asking");
    check(n.install(src, true, msg) == Mods::Install::Done && n.list[at(n, "new-one")].version == "1.1", "replaced when confirmed");
    std::string tar = std::string(getenv("SystemRoot")) + "\\System32\\tar.exe";
    write_text(src / "inner/mod.json", R"({"id":"zipped","version":"3"})");
    check(!run_hidden({tar, "-a", "-cf", utf8(g_dir / "download/z.zip"), "-C", utf8(src), "inner"}, g_dir) && n.install(g_dir / "download/z.zip", false, msg) == Mods::Install::Done && at(n, "zipped") != 999, "a .zip is installed");
    write_text(g_dir / "download/fake.zip", "not a zip");
    fs::create_directories(g_dir / "download/empty");
    write_text(g_dir / "download/nothing/mod.json", R"({"id":"nothing","version":"3"})");
    check(n.install(g_dir / "download/fake.zip", false, msg) == Mods::Install::Failed && n.install(g_dir / "download/empty", false, msg) == Mods::Install::Failed && n.install(g_dir / "download/nothing", false, msg) == Mods::Install::Failed && n.install(g_dir / "download/none.zip", false, msg) == Mods::Install::Failed, "nonsense is refused");
    int hidden = 0;
    for (auto& it : fs::directory_iterator(g_dir / "mods")) hidden += utf8(it.path().filename())[0] == '.';
    check(hidden == 0, "nothing is left behind");
    size_t before = n.list.size();
    check(n.remove(at(n, "zipped"), msg) && n.list.size() == before - 1 && !fs::exists(g_dir / "mods/zipped"), "a mod is removed");
}
static void saves(const fs::path& sample) {
    const char* name = "BASLUS-20478pksave";
    fs::create_directories(g_dir / "saves/memcard1");
    Saves s(g_dir);
    std::string msg, id;
    check(s.cards().size() == 1 && !s.cards()[0].used && s.cards()[0].title == "PK", "an empty card");
    check(!s.backup("memcard1", false, msg) && !msg.empty(), "nothing to back up yet");
    fs::copy(sample / name, g_dir / "saves/memcard1" / name, fs::copy_options::recursive);
    Card c = s.cards()[0];
    check(c.used && c.problem.empty() && c.games.size() == 1 && c.games[0].levels == 3 && c.games[0].items == 60 && c.games[0].name == "A--" && c.time.size() == 16, "the game's own save is understood");
    check(!c.games.empty() && level_name(c.games[0].levels) == "1-4", "where it continues");
    check(s.rename("memcard1", "Prova \xc3\xa8") && s.cards()[0].title == "Prova \xc3\xa8" && !s.rename("memcard1", "  ") && !s.rename("a/b", "a"), "names");
    check(s.backup("memcard1", true, msg) && s.backup("memcard1", true, msg) && s.backups("memcard1").size() == 1 && s.backups("memcard1")[0].automatic, "an unchanged save is backed up once");
    // a different save, then back
    std::string d;
    const fs::path file = g_dir / "saves/memcard1" / name / name;
    read_text(file, d);
    size_t p = d.find("e_nbre_de_maps_sauvees");
    d[p + 25] = 7;
    write_text(file, d);
    check(s.cards()[0].games[0].levels == 7, "the change is seen");
    check(s.restore("memcard1", s.backups("memcard1").back(), msg) && s.cards()[0].games[0].levels == 3, "a backup is restored");
    bool kept = false;
    for (auto& b : s.backups("memcard1")) kept |= b.content.games[0].levels == 7;
    check(s.backups("memcard1").size() == 2 && kept, "what it replaced was kept");
    check(s.export_to("memcard1", g_dir / "download/save.zip", msg) && fs::file_size(g_dir / "download/save.zip") > 1000, "exported");
    check(s.import_from(g_dir / "download/save.zip", id, msg) && id == "memcard2" && s.cards().size() == 2 && s.cards()[1].games[0].items == 60, "imported as a new card, over nothing");
    check(!s.import_from(g_dir / "download/fake.zip", id, msg) && !s.import_from(g_dir / "download/empty", id, msg) && s.cards().size() == 2, "nonsense is not imported");
    write_text(g_dir / "download/bad" / name / name, d.substr(0, 4000));
    check(!s.import_from(g_dir / "download/bad", id, msg) && msg.find("damaged") != std::string::npos, "a damaged save is not imported");
    check(s.remove("memcard2", msg) && s.cards().size() == 1 && s.backups("memcard2").size() == 1, "a deleted card leaves a backup");
    check(s.create("Due", id, msg) && id == "memcard3", "a new card never takes the backups of an old one");
    check(s.cards().size() == 2, "the backups folder is not a card");
    d.replace(d.find("nbsauvegarde"), 3, "xxx");
    write_text(file, d);
    check(s.cards()[0].used && !s.cards()[0].problem.empty() && !s.restore("memcard1", Backup{}, msg), "a damaged save is reported");
    check(s.remove_backup(s.backups("memcard1")[0], msg) && s.backups("memcard1").size() == 1, "a backup is deleted");
    int hidden = 0;
    for (auto& it : fs::directory_iterator(g_dir / "saves")) hidden += utf8(it.path().filename())[0] == '.';
    check(hidden == 0, "nothing is left behind");
}
static void files() {
    std::vector<uint32_t> px = {0xff0000ff, 0x8000ff00, 0x00ff0000, 0xffffffff, 0x40102030, 0xff808080}, back;
    uint32_t w = 0, h = 0, rate = 0;
    check(save_image(g_dir / "a.png", 3, 2, px.data()) && load_image(g_dir / "a.png", w, h, back) && w == 3 && h == 2 && back == px, "pictures survive");
    std::vector<int16_t> s = {1, -1, 32767, -32768, 5, 6}, t;
    check(save_wav(g_dir / "a.wav", 22050, s.data(), 3) && load_wav(g_dir / "a.wav", rate, t) && rate == 22050 && s == t, "sounds survive");
    check(!load_image(g_dir / "a.wav", w, h, back) && !load_wav(g_dir / "a.png", rate, t), "wrong files are refused");
    write_status(g_dir, {"running", "say \"x\"", "BOSS6"});
    Status x = read_status(g_dir);
    check(x.state == "running" && x.message == "say \"x\"" && x.map == "BOSS6", "status");
    check(!check_installation(g_dir).ready && !check_installation(g_dir).problem.empty(), "a missing installation is reported");
}
int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "defaults") {         // for the package: the settings nobody has changed
        Settings s;
        s.reset();
        return !s.save(path_of(argv[2]));
    }
    if (argc < 3) return 1;
    g_dir = fs::absolute(path_of(argv[1]));
    if (fs::exists(g_dir) && !fs::is_empty(g_dir)) { puts("the folder must be empty"); return 1; }
    fs::create_directories(g_dir);
    settings(); json(); mods(); saves(fs::absolute(path_of(argv[2]))); files();
    if (argc > 3) check(check_installation(fs::absolute(path_of(argv[3]))).ready, "the installed game is accepted");
    printf("%d checks, %d failures\n", g_count, g_failed);
    return g_failed;
}
