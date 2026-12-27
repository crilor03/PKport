// The launcher's pictures, made from the player's own disc after the installation: the game runs unseen a few times,
// saves views of its levels and the textures of its menu. They stay on this computer.
#include "app.h"
#include "image.h"

#include <algorithm>

namespace {
struct View { const char* map; int number; const char* name; bool pieces; };
const View kViews[] = {{"MAP1", 1000, "", true}, {"CREDITS", 1000, "", true}, {"WLD1LV2", 900, "title", true}, {"WLD1LV2", 2200, "wld1lv2", true}, {"WLD2LV1", 2200, "wld2lv1", false},
    {"WLD3LV1", 2200, "wld3lv1", false}, {"BOSS6", 2200, "boss6", false}, {"WLD2LV2", 2200, "wld2lv2", false}, {"ZONMAP", 2400, "zonmap", false}, {"WLD4LV1", 3400, "wld4lv1", false}};
const std::pair<const char*, const char*> kPieces[] = {{"ring", "29fba4b7"}, {"font", "9a6087e3"}, {"sphere", "27b1ad6b"}, {"medal", "8d62d2ee"}, {"green", "32b03d11"}, {"pink", "d3e857e2"}};

int make(const fs::path& root, const fs::path& game, std::atomic<int>& done) {
    std::error_code e;
    const fs::path work = root / "temp/pictures", out = root / "assets/processed/launcher";
    fs::remove_all(work, e);
    fs::create_directories(work, e);
    fs::create_directories(out, e);
    std::atomic<size_t> next{0};
    std::vector<std::thread> hands;
    const unsigned at_once = std::clamp(std::thread::hardware_concurrency() / 3, 1u, 4u);
    for (unsigned i = 0; i < at_once; i++) hands.emplace_back([&] {
        for (size_t k; (k = next++) < std::size(kViews);) {
            const View& v = kViews[k];              // a folder each, so that two runs of a map do not meet
            pk::run_hidden({pk::utf8(game), pk::utf8(root), "--picture", v.map, std::to_string(v.number), pk::utf8(work / std::to_string(k))}, root);
            done++;
        }
    });
    for (auto& h : hands) h.join();
    int made = 0;
    for (size_t k = 0; k < std::size(kViews); k++) {
        const View& v = kViews[k];
        const fs::path from = work / std::to_string(k);
        if (*v.name) made += fs::copy_file(from / (std::string(v.map) + "_" + std::to_string(v.number) + ".png"), out / (std::string(v.name) + ".png"), fs::copy_options::overwrite_existing, e);
        if (!v.pieces) continue;
        for (auto& it : fs::directory_iterator(from / "cache/dump/textures", e)) for (auto& [name, start] : kPieces) {
            if (!pk::utf8(it.path().filename()).starts_with(start) || fs::exists(out / (std::string(name) + ".png"), e)) continue;
            uint32_t w, h;
            std::vector<uint32_t> px;
            if (!pk::load_image(it.path(), w, h, px)) continue;
            for (uint32_t y = 0; y < h / 2; y++) std::swap_ranges(px.begin() + (long long)y * w, px.begin() + (long long)(y + 1) * w, px.begin() + (long long)(h - 1 - y) * w);   // the game keeps them upside down
            made += pk::save_image(out / (std::string(name) + ".png"), w, h, px.data());
        }
    }
    fs::remove_all(work, e);
    return made;
}
}

bool App::art_missing() const {
    std::error_code e;
    for (auto& [name, start] : kPieces) if (!fs::exists(root / "assets/processed/launcher" / (std::string(name) + ".png"), e)) return true;
    for (auto& v : kViews) if (*v.name && !fs::exists(root / "assets/processed/launcher" / (std::string(v.name) + ".png"), e)) return true;
    return false;
}
void App::make_art() {
    const fs::path game = game_program();
    if (art || game.empty() || !installed.ready || !art_missing()) return;
    art = std::make_shared<Art>();
    std::thread([a = art, r = root, game] { a->made = make(r, game, a->done); a->finished = true; }).detach();
}
void App::art_made() {
    if (!art || !art->finished || art_loaded) return;
    art_loaded = true;
    ui.c.reload();
    transcript += "pictures made: " + std::to_string(art->made) + "\n";
}
std::string App::art_progress() const {
    if (!art || art->finished) return "";
    return std::string(tr("Preparing the pictures from your disc: ", "Preparo le immagini dal tuo disco: ")) + std::to_string((int)art->done * 100 / (int)std::size(kViews)) + "%";
}
