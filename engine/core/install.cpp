// Checks the game data taken from the player's own disc, and takes it from the disc image.
#include "core.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace pk {
namespace {
constexpr size_t kRaw = 2352, kHeader = 24, kUser = 2048;
constexpr const char* kProgramHash = "aee02b86ae80f571e92aac2177a421391e2f8483fb669d575c2f760d116e864a";  // SLUS_204.78, version 1.00
constexpr const char* kDisc = "assets/extracted/disc/game.bin";
constexpr const char* kProgram = "assets/extracted/files/SLUS_204.78";

struct Image {
    FILE* f;
    explicit Image(const fs::path& p) : f(_wfopen(p.c_str(), L"rb")) {}
    ~Image() { if (f) fclose(f); }
    bool sectors(uint32_t lba, uint32_t n, std::vector<unsigned char>& out) {
        std::vector<unsigned char> raw(n * kRaw);
        if (!f || _fseeki64(f, (long long)lba * (long long)kRaw, SEEK_SET) || fread(raw.data(), kRaw, n, f) != n) return false;
        out.resize(n * kUser);
        for (uint32_t i = 0; i < n; i++) memcpy(&out[i * kUser], &raw[i * kRaw + kHeader], kUser);
        return true;
    }
    bool file(const std::string& name, std::vector<unsigned char>& out) {       // in the main folder of the disc
        auto le = [](const unsigned char* p) { uint32_t v; memcpy(&v, p, 4); return v; };
        std::vector<unsigned char> d, dir;
        if (!sectors(16, 1, d) || memcmp(&d[1], "CD001", 5)) return false;
        uint32_t size = le(&d[156 + 10]);
        if (size > 1 << 20 || !sectors(le(&d[156 + 2]), (uint32_t)((size + kUser - 1) / kUser), dir)) return false;
        for (size_t o = 0; o + 33 < dir.size();) {
            const size_t n = dir[o];
            if (!n) { o = (o / kUser + 1) * kUser; continue; }
            if (n < 34 || o + n > dir.size() || 33u + dir[o + 32] > n) return false;
            if (std::string((char*)&dir[o + 33], dir[o + 32]) == name) {
                size = le(&dir[o + 10]);
                if (size > 64u << 20 || !sectors(le(&dir[o + 2]), (uint32_t)((size + kUser - 1) / kUser), out)) return false;
                out.resize(size);
                return true;
            }
            o += n;
        }
        return false;
    }
};
}

Installation check_installation(const fs::path& root) {
    std::error_code e;
    const fs::path disc = root / kDisc, program = root / kProgram;
    if (!fs::exists(disc, e) || !fs::exists(program, e)) return {false, "The game has not been installed from your disc image yet."};
    if (fs::file_size(disc, e) != 284473ull * kRaw) return {false, "The installed disc data is incomplete."};
    Image image(disc);
    std::vector<unsigned char> cnf;
    if (!image.file("SYSTEM.CNF;1", cnf)) return {false, "The installed disc data cannot be read."};
    if (std::string(cnf.begin(), cnf.end()).find("SLUS_204.78") == std::string::npos) return {false, "The installed disc is not PK: Out of the Shadows (SLUS-20478)."};
    if (sha256(program) != kProgramHash) return {false, "The installed game program is damaged or from another version. Version 1.00 of SLUS-20478 is needed."};
    return {true, ""};
}

std::vector<fs::path> find_disc_images(const fs::path& root) {      // only next to the launcher; elsewhere the player points to it
    std::vector<fs::path> out;
    std::error_code e;
    for (auto& it : fs::directory_iterator(root, e)) {
        std::string x = utf8(it.path().extension());
        for (char& c : x) c = (char)tolower((unsigned char)c);
        if (x == ".chd" && it.is_regular_file(e)) out.push_back(it.path());
    }
    return out;
}

bool install_game(const fs::path& root, const fs::path& chd, const std::function<void(const char*, float)>& progress, std::string& message) {
    std::error_code e;
    const fs::path tool = root / "tools/mame/chdman.exe", work = root / "temp/install";
    auto fail = [&](const std::string& why) { fs::remove_all(work, e); message = why; return false; };
    if (!fs::exists(tool, e)) { message = "tools/mame/chdman.exe is missing."; return false; }
    fs::remove_all(work, e);
    fs::create_directories(work, e);
    if (fs::space(root, e).available < 1500ull << 20) return fail("At least 1.5 GB of free space is needed.");
    progress("verify", 0.05f);
    std::string said;
    if (run_hidden({utf8(tool), "verify", "-i", utf8(chd)}, root, &said)) return fail("The disc image is damaged or is not a CHD file.");
    progress("extract", 0.45f);
    if (run_hidden({utf8(tool), "extractcd", "-i", utf8(chd), "-o", utf8(work / "game.cue"), "-ob", utf8(work / "game.bin")}, root, &said)) return fail("The disc image could not be extracted.");
    progress("check", 0.85f);
    std::vector<unsigned char> program;
    {
        Image image(work / "game.bin");
        if (!image.file("SLUS_204.78;1", program)) return fail("This is not PK: Out of the Shadows for the American PlayStation 2 (SLUS-20478).");
    }
    FILE* f = _wfopen((work / "SLUS_204.78").c_str(), L"wb");
    if (!f) return fail("The project folder cannot be written.");
    bool ok = fwrite(program.data(), 1, program.size(), f) == program.size();
    ok = !fclose(f) && ok;
    if (!ok) return fail("The project folder cannot be written.");
    if (sha256(work / "SLUS_204.78") != kProgramHash) return fail("This is another version of the game. Version 1.00 of SLUS-20478 is needed.");
    progress("place", 0.95f);
    fs::create_directories((root / kDisc).parent_path(), e);
    fs::create_directories((root / kProgram).parent_path(), e);
    fs::rename(work / "game.bin", root / kDisc, e);
    if (!e) fs::rename(work / "game.cue", (root / kDisc).parent_path() / "game.cue", e);
    if (!e) fs::rename(work / "SLUS_204.78", root / kProgram, e);
    if (e) return fail("The game data is in use. Close the game and try again.");
    fs::remove_all(work, e);
    Installation i = check_installation(root);
    message = i.ready ? "" : i.problem;
    progress("done", 1);
    return i.ready;
}
} // namespace pk