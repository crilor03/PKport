#include "pictures.h"

#include "core.h"
#include "frontend.h"
#include "mod_layer.h"
#include "render.h"
#include "runtime.h"
#include "scene.h"

#include <cstdio>
#include <cstdlib>

static unsigned long long g_number;
static std::string g_file;

int make_picture(const std::filesystem::path& root, const std::string& map, unsigned long long number, const std::filesystem::path& folder) {
    std::error_code e;
    std::filesystem::create_directories(folder, e);
    if (!_wfreopen((folder / (map + ".log")).c_str(), L"w", stdout)) return 1;
    g_number = number;
    g_file = pk::utf8(std::filesystem::relative(folder / (map + "_" + std::to_string(number) + ".png"), std::filesystem::current_path(e), e));
    if (g_file.empty()) g_file = pk::utf8(folder / (map + "_" + std::to_string(number) + ".png"));
    PictureOptions options;
    options.scale = 2;
    options.aspect = 16.0f / 9;
    if (!render_open(nullptr, 0, 0, options)) return 1;
    pad_set_source([](PadState& s) {
        const u64 n = kernel_vblanks();
        for (u64 at : {60, 120, 500}) if (n >= at && n < at + 6) s.buttons |= PadStart;     // past the title and the opening scene
    }, [](u8, u8) {});
    mods_open(folder, true);                        // no mods are there; the textures are written there
    if (!services_open_disc(root / "assets/extracted/disc/game.bin") || !memcard_open_folder(folder / ("card_" + map)) ||
        !rt_load_game(root / "assets/extracted/files/SLUS_204.78", 60) || !rt_first_map(map)) return 1;
    video_enable(false);
    kernel_set_speed(0);
    kernel_on_vblank([](u64 n) {
        if (n < g_number) return;
        const bool ok = scene_save(g_file.c_str());
        printf("picture %s\n", ok ? "saved" : "NOT saved");
        fflush(stdout);
        _Exit(ok ? 0 : 1);
    });
    kernel_boot([](Ctx& c) {
        rt_dispatch(c, g_entry);
        _Exit(1);
    });
    return 1;
}
