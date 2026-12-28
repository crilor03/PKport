#include "canvas.h"

#include "core.h"
#include "image.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <objbase.h>
#include <wincodec.h>

std::wstring wide(const std::string& s) {
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size());
    return w;
}
static D2D1_RECT_F rect(Rect r) { return {r.x, r.y, r.x + r.w, r.y + r.h}; }
static D2D1_COLOR_F color(Color c) { return {c.r, c.g, c.b, c.a}; }

bool Canvas::open(HWND hwnd, const std::filesystem::path& folder) {
    window = hwnd;
    art = folder;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d)) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&write))) return false;
    IDWriteFontCollection* fonts = nullptr;
    if (SUCCEEDED(write->GetSystemFontCollection(&fonts, FALSE))) {
        UINT32 i; BOOL yes = FALSE;
        if (SUCCEEDED(fonts->FindFamilyName(L"Bahnschrift", &i, &yes)) && yes) face = "Bahnschrift";
        fonts->Release();
    }
    read_letters();
    return true;
}
void Canvas::size(int width, int height) {
    pw = std::max(width, 1); ph = std::max(height, 1);
    k = std::min(pw / 1280.0f, ph / 720.0f);        // everything grows together
    w = pw / k; h = ph / k;
    if (window_rt) window_rt->Resize({(UINT32)pw, (UINT32)ph});
    else if (rt) drop();
}
void Canvas::scaled(int width, int height, float scale) {
    if (width != pw || height != ph) drop();
    pw = std::max(width, 1); ph = std::max(height, 1); k = scale;
    w = pw / k; h = ph / k;
}
void Canvas::reload() { drop(); glyphs.clear(); read_letters(); }
void Canvas::clear() { const D2D1_COLOR_F none = {0, 0, 0, 0}; rt->Clear(&none); }
bool Canvas::pixels(uint32_t& width, uint32_t& height, std::vector<uint32_t>& rgba) {
    if (!memory) return false;
    width = (uint32_t)pw; height = (uint32_t)ph;
    rgba.resize((size_t)pw * ph);
    if (FAILED(((IWICBitmap*)memory)->CopyPixels(nullptr, (UINT)pw * 4, (UINT)rgba.size() * 4, (BYTE*)rgba.data()))) return false;
    for (uint32_t& v : rgba) v = (v & 0xff00ff00u) | (v & 0xff) << 16 | (v >> 16 & 0xff);
    return true;
}
void Canvas::drop() {
    for (auto& [n, b] : pictures) if (b) b->Release();
    pictures.clear();
    if (solid) solid->Release();
    if (rt) rt->Release();
    if (memory) ((IWICBitmap*)memory)->Release();
    solid = nullptr; rt = nullptr; window_rt = nullptr; memory = nullptr;
}
bool Canvas::create() {
    if (rt) return true;
    D2D1_RENDER_TARGET_PROPERTIES p = {D2D1_RENDER_TARGET_TYPE_DEFAULT, {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT};
    if (window) {
        p.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
        D2D1_HWND_RENDER_TARGET_PROPERTIES hw = {window, {(UINT32)pw, (UINT32)ph}, D2D1_PRESENT_OPTIONS_NONE};
        if (FAILED(d2d->CreateHwndRenderTarget(&p, &hw, &window_rt))) return false;
        rt = window_rt;
    } else {
        IWICImagingFactory* f = nullptr;
        IWICBitmap* b = nullptr;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
        f->CreateBitmap((UINT)pw, (UINT)ph, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &b);
        f->Release();
        memory = b;
        if (!b || FAILED(d2d->CreateWicBitmapRenderTarget(b, &p, &rt))) return false;
    }
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    return SUCCEEDED(rt->CreateSolidColorBrush(D2D1_COLOR_F{1, 1, 1, 1}, &solid));
}
bool Canvas::begin() {
    if (!create()) return false;
    rt->BeginDraw();
    rt->SetTransform(D2D1::Matrix3x2F::Scale(k, k));
    return true;
}
void Canvas::end() { if (rt && rt->EndDraw() == D2DERR_RECREATE_TARGET) drop(); }
bool Canvas::save(const std::filesystem::path& png) {
    if (!memory) return false;
    std::vector<uint32_t> px((size_t)pw * ph);
    if (FAILED(((IWICBitmap*)memory)->CopyPixels(nullptr, (UINT)pw * 4, (UINT)px.size() * 4, (BYTE*)px.data()))) return false;
    for (uint32_t& v : px) v = 0xff000000u | (v & 0xff00) | (v & 0xff) << 16 | (v >> 16 & 0xff);
    return pk::save_image(png, (uint32_t)pw, (uint32_t)ph, px.data());
}
ID2D1SolidColorBrush* Canvas::brush(Color c) { solid->SetColor(color(c)); return solid; }

void Canvas::box(Rect r, Color c, float radius) {
    if (radius > 0) rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{rect(r), radius, radius}, brush(c)); else rt->FillRectangle(rect(r), brush(c));
}
void Canvas::frame(Rect r, Color c, float thick, float radius) {
    r = r.in(thick / 2);
    if (radius > 0) rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{rect(r), radius, radius}, brush(c), thick); else rt->DrawRectangle(rect(r), brush(c), thick);
}
void Canvas::fade(Rect r, Color a, Color b, bool down, float radius) {
    D2D1_GRADIENT_STOP s[2] = {{0, color(a)}, {1, color(b)}};
    ID2D1GradientStopCollection* stops = nullptr;
    ID2D1LinearGradientBrush* g = nullptr;
    if (SUCCEEDED(rt->CreateGradientStopCollection(s, 2, &stops))) {
        D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES p = {{r.x, r.y}, {down ? r.x : r.x + r.w, down ? r.y + r.h : r.y}};
        if (SUCCEEDED(rt->CreateLinearGradientBrush(p, stops, &g))) {
            if (radius > 0) rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{rect(r), radius, radius}, g); else rt->FillRectangle(rect(r), g);
            g->Release();
        }
        stops->Release();
    }
}
void Canvas::line(float x0, float y0, float x1, float y1, Color c, float thick) { rt->DrawLine({x0, y0}, {x1, y1}, brush(c), thick); }
void Canvas::corner(Rect r, Color fill, Color edge, float radius, float thick) {
    ID2D1PathGeometry *shape = nullptr, *outline = nullptr;
    for (ID2D1PathGeometry** p : {&shape, &outline}) {
        ID2D1GeometrySink* s = nullptr;
        if (FAILED(d2d->CreatePathGeometry(p)) || FAILED((*p)->Open(&s))) continue;
        s->BeginFigure({r.x, r.y + r.h}, p == &shape ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        s->AddLine({r.x, r.y + radius});
        s->AddArc(D2D1_ARC_SEGMENT{{r.x + radius, r.y}, {radius, radius}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
        s->AddLine({r.x + r.w, r.y});
        if (p == &shape) s->AddLine({r.x + r.w, r.y + r.h});
        s->EndFigure(p == &shape ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        s->Close();
        s->Release();
    }
    if (shape) { rt->FillGeometry(shape, brush(fill)); shape->Release(); }
    if (outline) { rt->DrawGeometry(outline, brush(edge), thick); outline->Release(); }
}

void Canvas::icon(Icon i, float cx, float cy, float s, Color c, float thick) {
    ID2D1PathGeometry* path = nullptr;
    ID2D1GeometrySink* g = nullptr;
    if (FAILED(d2d->CreatePathGeometry(&path)) || FAILED(path->Open(&g))) return;
    const float u = s / 2;
    auto P = [&](float x, float y) { return D2D1_POINT_2F{cx + x * u, cy + y * u}; };
    auto poly = [&](std::initializer_list<D2D1_POINT_2F> p, bool closed) {
        g->BeginFigure(*p.begin(), D2D1_FIGURE_BEGIN_FILLED);
        for (auto q = p.begin() + 1; q != p.end(); ++q) g->AddLine(*q);
        g->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
    };
    auto arc = [&](float x, float y, float r, bool clockwise, bool large = false) { g->AddArc(D2D1_ARC_SEGMENT{P(x, y), {r * u, r * u}, 0, clockwise ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, large ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL}); };
    bool fill = false;
    switch (i) {
    case Icon::Puzzle:                              // knobs above and right, notches below and left
        g->BeginFigure(P(-0.8f, -0.45f), D2D1_FIGURE_BEGIN_FILLED);
        g->AddLine(P(-0.32f, -0.45f)); arc(0.08f, -0.45f, 0.27f, true, true); g->AddLine(P(0.5f, -0.45f));
        g->AddLine(P(0.5f, 0.02f)); arc(0.5f, 0.42f, 0.27f, true, true); g->AddLine(P(0.5f, 0.85f));
        g->AddLine(P(0.08f, 0.85f)); arc(-0.32f, 0.85f, 0.25f, false, true); g->AddLine(P(-0.8f, 0.85f));
        g->AddLine(P(-0.8f, 0.42f)); arc(-0.8f, 0.02f, 0.25f, false, true);
        g->EndFigure(D2D1_FIGURE_END_CLOSED);
        break;
    case Icon::Trophy:
        g->BeginFigure(P(-0.5f, -0.85f), D2D1_FIGURE_BEGIN_FILLED);
        g->AddLine(P(0.5f, -0.85f)); g->AddLine(P(0.5f, -0.35f)); arc(-0.5f, -0.35f, 0.52f, true); g->EndFigure(D2D1_FIGURE_END_CLOSED);
        g->BeginFigure(P(-0.5f, -0.65f), D2D1_FIGURE_BEGIN_HOLLOW); g->AddLine(P(-0.9f, -0.65f)); arc(-0.45f, -0.12f, 0.5f, false); g->EndFigure(D2D1_FIGURE_END_OPEN);
        g->BeginFigure(P(0.5f, -0.65f), D2D1_FIGURE_BEGIN_HOLLOW); g->AddLine(P(0.9f, -0.65f)); arc(0.45f, -0.12f, 0.5f, true); g->EndFigure(D2D1_FIGURE_END_OPEN);
        poly({P(0, 0.17f), P(0, 0.6f)}, false);
        poly({P(-0.42f, 0.85f), P(-0.3f, 0.6f), P(0.3f, 0.6f), P(0.42f, 0.85f)}, true);
        break;
    case Icon::Gear: {
        const int n = 8;
        bool first = true;
        for (int t = 0; t < n; t++) for (int e = 0; e < 4; e++) {
            const float half = 6.2831853f / n / 2, a = 6.2831853f * t / n + (e == 0 ? -half * 0.62f : e == 1 ? -half * 0.4f : e == 2 ? half * 0.4f : half * 0.62f), r = e == 0 || e == 3 ? 0.66f : 0.92f;
            const D2D1_POINT_2F p = P(std::cos(a) * r, std::sin(a) * r);
            if (first) { g->BeginFigure(p, D2D1_FIGURE_BEGIN_FILLED); first = false; } else g->AddLine(p);
        }
        g->EndFigure(D2D1_FIGURE_END_CLOSED);
        g->BeginFigure(P(-0.3f, 0), D2D1_FIGURE_BEGIN_FILLED); arc(0.3f, 0, 0.3f, true); arc(-0.3f, 0, 0.3f, true); g->EndFigure(D2D1_FIGURE_END_CLOSED);
        break;
    }
    case Icon::Play: poly({P(-0.55f, -0.75f), P(0.75f, 0), P(-0.55f, 0.75f)}, true); fill = true; break;
    case Icon::Up: poly({P(-0.6f, 0.35f), P(0, -0.4f), P(0.6f, 0.35f)}, true); fill = true; break;
    case Icon::Down: poly({P(-0.6f, -0.35f), P(0, 0.4f), P(0.6f, -0.35f)}, true); fill = true; break;
    case Icon::Left: poly({P(0.35f, -0.6f), P(-0.4f, 0), P(0.35f, 0.6f)}, true); fill = true; break;
    case Icon::Right: poly({P(-0.35f, -0.6f), P(0.4f, 0), P(-0.35f, 0.6f)}, true); fill = true; break;
    case Icon::Check: poly({P(-0.65f, 0.05f), P(-0.2f, 0.5f), P(0.7f, -0.5f)}, false); break;
    case Icon::Warning: poly({P(0, -0.8f), P(0.85f, 0.7f), P(-0.85f, 0.7f)}, true); poly({P(0, -0.25f), P(0, 0.2f)}, false); poly({P(0, 0.4f), P(0, 0.48f)}, false); break;
    case Icon::Lock:
        poly({P(-0.6f, -0.1f), P(0.6f, -0.1f), P(0.6f, 0.8f), P(-0.6f, 0.8f)}, true);
        g->BeginFigure(P(-0.38f, -0.1f), D2D1_FIGURE_BEGIN_HOLLOW); g->AddLine(P(-0.38f, -0.42f)); arc(0.38f, -0.42f, 0.38f, true); g->AddLine(P(0.38f, -0.1f)); g->EndFigure(D2D1_FIGURE_END_OPEN);
        break;
    case Icon::Folder: poly({P(-0.85f, -0.6f), P(-0.25f, -0.6f), P(-0.05f, -0.35f), P(0.85f, -0.35f), P(0.85f, 0.65f), P(-0.85f, 0.65f)}, true); break;
    case Icon::Floppy:                              // the slider above, the label below
        poly({P(-0.8f, -0.8f), P(0.48f, -0.8f), P(0.8f, -0.48f), P(0.8f, 0.8f), P(-0.8f, 0.8f)}, true);
        poly({P(-0.42f, -0.8f), P(-0.42f, -0.25f), P(0.36f, -0.25f), P(0.36f, -0.8f)}, false);
        poly({P(0.12f, -0.62f), P(0.12f, -0.45f)}, false);
        poly({P(-0.5f, 0.8f), P(-0.5f, 0.15f), P(0.5f, 0.15f), P(0.5f, 0.8f)}, false);
        break;
    case Icon::Plus: poly({P(-0.6f, 0), P(0.6f, 0)}, false); poly({P(0, -0.6f), P(0, 0.6f)}, false); break;
    }
    g->Close();
    g->Release();
    if (fill) rt->FillGeometry(path, brush(c)); else rt->DrawGeometry(path, brush(c), thick);
    path->Release();
}

ID2D1Bitmap* Canvas::find(const std::string& name) {
    auto it = pictures.find(name);
    if (it != pictures.end()) return it->second;
    uint32_t bw, bh;
    std::vector<uint32_t> px;
    ID2D1Bitmap* b = nullptr;
    if (pk::load_image(art / pk::path_of(name + ".png"), bw, bh, px)) {
        const bool glow = name == "sphere";         // drawn by the game as light on black
        for (uint32_t& v : px) {
            uint32_t a = v >> 24, r = v & 255, g = v >> 8 & 255, l = v >> 16 & 255;
            if (glow) a = std::max({r, g, l});
            else { r = r * a / 255; g = g * a / 255; l = l * a / 255; }
            v = a << 24 | r << 16 | g << 8 | l;
        }
        D2D1_BITMAP_PROPERTIES p = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96};
        rt->CreateBitmap({bw, bh}, px.data(), bw * 4, &p, &b);
    }
    return pictures[name] = b;
}
bool Canvas::picture(const std::string& name, Rect to, float alpha, Rect part, float radius) {
    ID2D1Bitmap* b = find(name);
    if (!b) return false;
    const D2D1_SIZE_F s = b->GetSize();
    D2D1_RECT_F src = {part.x * s.width, part.y * s.height, (part.x + part.w) * s.width, (part.y + part.h) * s.height}, dst = rect(to);
    if (radius <= 0) { rt->DrawBitmap(b, &dst, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &src); return true; }
    ID2D1BitmapBrush* q = nullptr;
    D2D1_BITMAP_BRUSH_PROPERTIES bp = {D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR};
    const float sx = to.w / (src.right - src.left), sy = to.h / (src.bottom - src.top);
    D2D1_BRUSH_PROPERTIES op = {alpha, D2D1::Matrix3x2F(sx, 0, 0, sy, to.x - src.left * sx, to.y - src.top * sy)};
    if (SUCCEEDED(rt->CreateBitmapBrush(b, &bp, &op, &q))) { rt->FillRoundedRectangle(D2D1_ROUNDED_RECT{dst, radius, radius}, q); q->Release(); }
    return true;
}
void Canvas::cover(const std::string& name, Rect to, float alpha, float radius) {
    ID2D1Bitmap* b = find(name);
    if (!b) return;
    const D2D1_SIZE_F s = b->GetSize();
    float pw2 = 1, ph2 = 1;
    if (s.width * to.h > s.height * to.w) pw2 = to.w * s.height / (to.h * s.width); else ph2 = to.h * s.width / (to.w * s.height);
    picture(name, to, alpha, {(1 - pw2) / 2, (1 - ph2) / 2, pw2, ph2}, radius);
}

// --- the game's lettering ------------------------------------------------------------
// Seven rows; the exact widths are measured in the picture.
void Canvas::read_letters() {
    static const std::wstring rows[7] = {L"0123456789", L"ABCDEFGHIJ", L"KLMNOPQRST", L"UVWXYZ\u00c1\u00c3\u00c8\u00ca", L"\u00c4\u00dc\u00d6\u00c0\u00c9\u00d3\u00d1\u00d5\u00db\u00c7",
                                         L"\u00d9\u00da\u00cc\u00cd\u00d2)(\u00df;:", L"-\u00ce\u00a1!\"\u00bf?%/.,"};
    static const int even[] = {0, 25, 48, 77, 99, 125, 150, 175, 200, 225, 250}, last[] = {0, 17, 31, 50, 75, 100, 125, 150, 178, 200, 222, 250};
    uint32_t bw, bh;
    std::vector<uint32_t> px;
    if (!pk::load_image(art / "font.png", bw, bh, px) || bw != 256 || bh != 256) return;
    for (int r = 0; r < 7; r++) {
        const int top = r * 25 + 2, bottom = r * 25 + (r == 6 ? 25 : 27);       // accents and tails reach into the space between rows
        const int* limit = r == 6 ? last : even;
        for (size_t c = 0; c < rows[r].size(); c++) {
            int a = 999, b = -1;
            for (int x = limit[c]; x < limit[c + 1]; x++) for (int y = top; y < bottom; y++)
                if ((px[(size_t)y * bw + (size_t)x] >> 24) > 70) { a = std::min(a, x); b = std::max(b, x); }
            if (b >= 0) glyphs[rows[r][c]] = {{(float)a, (float)top, (float)b + 1, (float)bottom}, true};
        }
    }
}
static unsigned capital(unsigned c) {
    if ((c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7)) return c - 32;
    if (c == '_') return '-';
    if (c == 0x2019 || c == '\'') return '\'';
    if (c == 0x2013 || c == 0x2014) return '-';
    return c;
}
float Canvas::title(const std::string& t, float x, float y, float size, Color c, Align a, float limit) {
    const std::wstring s = wide(t);
    bool all = !glyphs.empty();
    for (wchar_t ch : s) { const unsigned u = capital(ch); all = all && (u == ' ' || u == '\'' || glyphs.count(u)); }
    if (!all) {                                     // a letter the game does not have, or no pictures: ordinary text in capitals
        std::wstring up = s;
        for (wchar_t& ch : up) ch = (wchar_t)capital(ch);
        std::string u8(WideCharToMultiByte(CP_UTF8, 0, up.data(), (int)up.size(), nullptr, 0, nullptr, nullptr), 0);
        WideCharToMultiByte(CP_UTF8, 0, up.data(), (int)up.size(), u8.data(), (int)u8.size(), nullptr, nullptr);
        const float tw = text_width(u8, size * 0.92f, true);
        text(u8, {a == Align::Center ? x - tw / 2 : a == Align::Right ? x - tw : x, y - size * 0.1f, tw + 4, size * 1.3f}, size * 0.92f, c, Align::Left, true, true);
        return tw;
    }
    ID2D1Bitmap* b = rt ? find("font") : nullptr;
    if (!b) return 0;
    float z = size / 16;                            // capitals are 16 dots high
    auto advance = [&](unsigned u) { return u == ' ' ? 8.0f : u == '\'' ? 5.0f : glyphs[u].at.right - glyphs[u].at.left + 2; };
    float total = 0;
    for (wchar_t ch : s) total += advance(capital(ch));
    if (limit > 0 && total * z > limit) z = limit / total;
    float at = a == Align::Center ? x - total * z / 2 : a == Align::Right ? x - total * z : x;
    y += (size - 16 * z) / 2;
    ID2D1SolidColorBrush* q = brush(c);
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);      // opacity masks ask for it
    for (wchar_t ch : s) {
        const unsigned u = capital(ch);
        if (u == '\'') rt->FillRectangle(D2D1_RECT_F{at + z, y, at + 3.4f * z, y + 5.5f * z}, q);
        else if (u != ' ') {
            const D2D1_RECT_F g = glyphs[u].at;     // capitals start seven dots below the top; accents rise above
            const D2D1_RECT_F to = {at, y - 7 * z, at + (g.right - g.left) * z, y + (g.bottom - g.top - 7) * z};
            rt->FillOpacityMask(b, q, D2D1_OPACITY_MASK_CONTENT_GRAPHICS, &to, &g);
        }
        at += advance(u) * z;
    }
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    return total * z;
}

// --- the letters of the largest button -------------------------------------------------
// The game's letters are 16 dots high and soften when they are made large. These are the same shapes as outlines, in dots
// from the upper left corner of each; the third number is how far a corner is rounded. A letter is one or two outlines.
namespace {
struct Corner { float x, y, round; };
struct Shape { char letter; float width; std::vector<std::vector<Corner>> lines; };
constexpr float T = -0.46f, U = 1.73f, L = 13.74f, B = 16;      // top, lower edge of the upper bar, upper edge of the lower bar, bottom
const std::vector<Shape>& shapes() {
    static const std::vector<Shape> s = {
        {'A', 20, {{{7.85f, T}, {12.14f, T}, {19.83f, B}, {14.24f, B}, {12.33f, 11.46f}, {5.04f, 11.46f}, {3.15f, B}, {0.31f, B}}, {{8.68f, 3.1f}, {11.41f, 9.27f}, {5.96f, 9.27f}}}},
        {'C', 13, {{{0, T, 2.8f}, {13.1f, T}, {13.1f, U}, {5, U}, {5, L}, {13.1f, L}, {13.1f, B}, {0, B, 3.2f}}}},
        {'E', 14, {{{0.54f, T}, {14.1f, T}, {14.1f, U}, {5.46f, U}, {5.46f, 6.54f}, {13.46f, 6.54f}, {13.46f, 8.73f}, {5.46f, 8.73f}, {5.46f, L}, {14.1f, L}, {14.1f, B}, {0.54f, B}}}},
        {'F', 14, {{{0, T}, {13.53f, T}, {13.53f, U}, {5, U}, {5, 6.54f}, {12.85f, 6.54f}, {12.85f, 8.73f}, {5, 8.73f}, {5, B}, {0, B}}}},
        {'G', 17, {{{0.54f, T, 2.8f}, {16.26f, T}, {16.26f, U}, {5.46f, U}, {5.46f, L}, {12.54f, L}, {12.54f, 8.26f}, {6.74f, 8.26f}, {6.74f, 6}, {17, 6}, {17, B}, {0.54f, B, 3.2f}}}},
        {'I', 6, {{{0.74f, T}, {5.74f, T}, {5.74f, B}, {0.74f, B}}}},
        {'L', 14, {{{0, T}, {5, T}, {5, L}, {13.55f, L}, {13.55f, B}, {0, B}}}},
        {'M', 22, {{{0.27f, T}, {6.55f, T}, {11.35f, 11.5f}, {16.2f, T}, {22, T}, {22, B}, {17.54f, B}, {17.54f, 1.6f}, {11.75f, B}, {8.2f, B}, {2.46f, 1.5f}, {2.46f, B}, {0.27f, B}}}},
        {'O', 17, {{{0, T, 2.8f}, {16.46f, T, 2.8f}, {16.46f, B, 3.2f}, {0, B, 3.2f}}, {{5, U}, {11.54f, U}, {11.54f, L}, {5, L}}}},
        {'P', 17, {{{0.54f, T}, {17, T, 2.8f}, {17, 10, 3.2f}, {5.46f, 10}, {5.46f, B}, {0.54f, B}}, {{5.46f, U}, {12.54f, U}, {12.54f, 7.74f}, {5.46f, 7.74f}}}},
        {'R', 17, {{{0.27f, T}, {16.46f, T, 2.8f}, {16.46f, 8.73f, 2.4f}, {13.95f, 8.73f}, {17.1f, B}, {11.85f, B}, {9.1f, 8.73f}, {5.26f, 8.73f}, {5.26f, B}, {0.27f, B}}, {{5.26f, U}, {12, U}, {12, 6.54f}, {5.26f, 6.54f}}}},
        {'S', 15, {{{0, T, 2.8f}, {14.93f, T}, {14.93f, U}, {4.46f, U}, {4.46f, 4.95f}, {15.2f, 4.95f, 2.8f}, {15.2f, B, 2.8f}, {0.27f, B}, {0.27f, L}, {10.74f, L}, {10.74f, 9.73f}, {0, 9.73f, 2.4f}}}},
        {'T', 16, {{{0.6f, T}, {15.4f, T}, {15.4f, U}, {10.46f, U}, {10.46f, B}, {5.54f, B}, {5.54f, U}, {0.6f, U}}}},
        {'Y', 17, {{{-0.25f, T}, {5.3f, T}, {9.7f, 6.3f}, {14.17f, T}, {16.92f, T}, {10.73f, 8.65f}, {10.73f, B}, {5.74f, B}, {5.74f, 8.7f}}}}};
    return s;
}
}
ID2D1PathGeometry* Canvas::outline(char letter, float& width) {
    for (auto& s : shapes()) if (s.letter == letter) {
        width = s.width;
        ID2D1PathGeometry*& g = drawn[letter];
        if (g) return g;
        ID2D1GeometrySink* to = nullptr;
        if (FAILED(d2d->CreatePathGeometry(&g)) || FAILED(g->Open(&to))) return nullptr;
        to->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
        for (auto& l : s.lines) {
            const size_t n = l.size();
            const auto towards = [](const Corner& a, const Corner& b, float d) { const float k = d / std::hypot(b.x - a.x, b.y - a.y); return D2D1_POINT_2F{a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k}; };
            for (size_t i = 0; i < n; i++) {
                const Corner &c = l[i], &before = l[(i + n - 1) % n], &after = l[(i + 1) % n];
                const D2D1_POINT_2F in = towards(c, before, c.round), out = towards(c, after, c.round);
                if (i) to->AddLine(in); else to->BeginFigure(in, D2D1_FIGURE_BEGIN_FILLED);
                if (c.round > 0) to->AddQuadraticBezier(D2D1_QUADRATIC_BEZIER_SEGMENT{{c.x, c.y}, out});
            }
            to->EndFigure(D2D1_FIGURE_END_CLOSED);
        }
        to->Close();
        to->Release();
        return g;
    }
    return nullptr;
}
float Canvas::letters(const std::string& t, float x, float y, float size, Color c, Align a, float limit) {
    float total = 0, one = 0;
    for (char ch : t) { if (!outline(ch, one)) return title(t, x, y, size, c, a, limit); total += one + 2; }
    float z = size / 16;
    if (limit > 0 && total * z > limit) z = limit / total;
    float at = a == Align::Center ? x - total * z / 2 : a == Align::Right ? x - total * z : x;
    y += (size - 16 * z) / 2;
    D2D1_MATRIX_3X2_F was;
    rt->GetTransform(&was);
    for (char ch : t) {
        ID2D1PathGeometry* g = outline(ch, one);
        D2D1_MATRIX_3X2_F m;
        m._11 = z * was._11; m._12 = z * was._12; m._21 = z * was._21; m._22 = z * was._22;
        m._31 = at * was._11 + y * was._21 + was._31; m._32 = at * was._12 + y * was._22 + was._32;
        rt->SetTransform(m);
        rt->FillGeometry(g, brush(c));
        at += (one + 2) * z;
    }
    rt->SetTransform(was);
    return total * z;
}

// --- ordinary text -------------------------------------------------------------------
IDWriteTextFormat* Canvas::format(float size, bool bold) {
    char key[40];
    snprintf(key, sizeof key, "%.1f%d", size, bold);
    auto& f = formats[key];
    if (!f) write->CreateTextFormat(wide(face).c_str(), nullptr, bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &f);
    return f;
}
IDWriteTextLayout* Canvas::layout(const std::string& t, float width, float height, float size, bool bold, Align a, bool one) {
    const std::wstring s = wide(t);
    IDWriteTextLayout* l = nullptr;
    IDWriteTextFormat* f = format(size, bold);
    if (!f || FAILED(write->CreateTextLayout(s.data(), (UINT32)s.size(), f, std::max(width, 1.0f), std::max(height, 1.0f), &l))) return nullptr;
    l->SetTextAlignment(a == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER : a == Align::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
    if (one) {
        l->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        IDWriteInlineObject* dots = nullptr;
        DWRITE_TRIMMING trim = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        if (SUCCEEDED(write->CreateEllipsisTrimmingSign(f, &dots))) { l->SetTrimming(&trim, dots); dots->Release(); }
    }
    return l;
}
float Canvas::text(const std::string& t, Rect r, float size, Color c, Align a, bool bold, bool one) {
    IDWriteTextLayout* l = layout(t, r.w, r.h > 0 ? r.h : 10000, size, bold, a, one);
    if (!l) return 0;
    DWRITE_TEXT_METRICS m;
    l->GetMetrics(&m);
    rt->DrawTextLayout({r.x, one && r.h > 0 ? r.y + (r.h - m.height) / 2 : r.y}, l, brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    l->Release();
    return m.height;
}
float Canvas::text_height(const std::string& t, float width, float size, bool bold) {
    IDWriteTextLayout* l = layout(t, width, 10000, size, bold, Align::Left, false);
    DWRITE_TEXT_METRICS m{};
    if (l) { l->GetMetrics(&m); l->Release(); }
    return m.height;
}
float Canvas::text_width(const std::string& t, float size, bool bold) {
    IDWriteTextLayout* l = layout(t, 10000, 1000, size, bold, Align::Left, false);
    DWRITE_TEXT_METRICS m{};
    if (l) { l->GetMetrics(&m); l->Release(); }
    return m.widthIncludingTrailingWhitespace;
}
void Canvas::push(Rect r) { rt->PushAxisAlignedClip(rect(r), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE); }
void Canvas::pop() { rt->PopAxisAlignedClip(); }
