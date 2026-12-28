// Drawing for the launcher and the game's notifications: shapes, pictures, the game's own lettering and ordinary text (Direct2D, DirectWrite).
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

struct Rect { float x = 0, y = 0, w = 0, h = 0; bool has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; } Rect in(float d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; } };
struct Color { float r = 0, g = 0, b = 0, a = 1; Color fade(float k) const { return {r, g, b, a * k}; } };
inline Color mix(Color a, Color b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t}; }
enum class Align { Left, Center, Right };
enum class Icon { Puzzle, Trophy, Gear, Play, Up, Down, Left, Right, Check, Warning, Lock, Folder, Plus, Floppy };

class Canvas {
public:
    bool open(HWND window, const std::filesystem::path& art);       // null window: draws in memory, for tests
    void size(int width, int height);                               // pixels; the layout is always 1280 wide units or more
    void scaled(int width, int height, float scale);    // a small picture with another scale (in memory only)
    void clear();                                       // transparent
    bool pixels(uint32_t& width, uint32_t& height, std::vector<uint32_t>& rgba);     // premultiplied
    bool begin();
    void end();
    bool save(const std::filesystem::path& png);
    void reload();                                      // the pictures on the disk have changed
    float width() const { return w; }
    float height() const { return h; }
    float scale() const { return k; }

    void box(Rect r, Color c, float radius = 0);
    void frame(Rect r, Color c, float thick = 1, float radius = 0);
    void fade(Rect r, Color from, Color to, bool down, float radius = 0);     // gradient
    void line(float x0, float y0, float x1, float y1, Color c, float thick);
    void corner(Rect r, Color fill, Color edge, float radius, float thick);    // rounded only at the top left
    void icon(Icon i, float cx, float cy, float size, Color c, float thick = 2);
    bool picture(const std::string& name, Rect to, float alpha = 1, Rect part = {0, 0, 1, 1}, float radius = 0);
    void cover(const std::string& name, Rect to, float alpha, float radius = 0);     // fills, keeping proportions
    float title(const std::string& text, float x, float y, float size, Color c, Align a = Align::Left, float limit = 0);   // the game's capitals; returns the width
    float letters(const std::string& text, float x, float y, float size, Color c, Align a = Align::Left, float limit = 0);   // the same capitals as outlines, sharp at any size; only those of a few words
    float text(const std::string& text, Rect r, float size, Color c, Align a = Align::Left, bool bold = false, bool one_line = false);   // returns the height
    float text_height(const std::string& text, float width, float size, bool bold = false);
    float text_width(const std::string& text, float size, bool bold = false);
    void push(Rect r);
    void pop();
private:
    struct Glyph { D2D1_RECT_F at{}; bool here = false; };
    ID2D1Factory* d2d = nullptr;
    IDWriteFactory* write = nullptr;
    ID2D1RenderTarget* rt = nullptr;
    ID2D1HwndRenderTarget* window_rt = nullptr;
    void* memory = nullptr;                         // IWICBitmap in tests
    HWND window = nullptr;
    int pw = 1280, ph = 720;
    float w = 1280, h = 720, k = 1;
    std::filesystem::path art;
    std::map<std::string, ID2D1Bitmap*> pictures;
    std::map<unsigned, Glyph> glyphs;
    std::map<char, ID2D1PathGeometry*> drawn;
    std::map<std::string, IDWriteTextFormat*> formats;
    std::string face = "Segoe UI";
    bool create();
    void drop();
    ID2D1Bitmap* find(const std::string& name);
    ID2D1SolidColorBrush* brush(Color c);
    ID2D1SolidColorBrush* solid = nullptr;
    IDWriteTextFormat* format(float size, bool bold);
    IDWriteTextLayout* layout(const std::string& t, float width, float height, float size, bool bold, Align a, bool one_line);
    void read_letters();
    ID2D1PathGeometry* outline(char letter, float& width);
};
std::wstring wide(const std::string& utf8);
