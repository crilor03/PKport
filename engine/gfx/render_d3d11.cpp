#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <timeapi.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#undef DrawState                                // Windows headers claim this name
#include "render.h"

namespace {
template <class T> struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com& o) : p(o.p) { if (p) p->AddRef(); }
    Com(Com&& o) noexcept : p(o.p) { o.p = nullptr; }
    Com& operator=(Com o) noexcept { std::swap(p, o.p); return *this; }
    ~Com() { if (p) p->Release(); }
    T* operator->() const { return p; }
    T** put() { if (p) p->Release(); p = nullptr; return &p; }
    explicit operator bool() const { return p; }
};
constexpr u32 kTargetHeight = 512;

Com<ID3D11Device> dev;
Com<ID3D11DeviceContext> ctx;
Com<IDXGISwapChain1> swap;
Com<ID3D11RenderTargetView> back;
PictureOptions g_options;
std::atomic<float> g_screen_rate{60};
Com<IDXGIDevice1> g_device1;
std::atomic<u32> g_win_w{0}, g_win_h{0};
float g_sx = 1, g_sy = 1;                   // pixels per console pixel
std::mutex g_gpu;                           // the context, the targets and the window buffers
std::mutex g_image_lock;

struct Image { Com<ID3D11ShaderResourceView> view; u32 w = 0, h = 0; u64 used = 0; };
struct Target {
    Com<ID3D11Texture2D> tex, copy;
    Com<ID3D11RenderTargetView> rtv;
    Com<ID3D11ShaderResourceView> srv, copy_srv;
    u32 width = 640;
};
struct Depth { Com<ID3D11DepthStencilView> view; u32 width = 0; };
std::unordered_map<u64, Image> g_images;
std::map<u32, Target> g_targets;
std::map<std::pair<u32, u32>, Depth> g_depths;
std::atomic<u64> g_frame{0};

Com<ID3D11VertexShader> vs, screen_vs;
Com<ID3D11PixelShader> ps, screen_ps, effect_ps, overlay_ps;
Com<ID3D11InputLayout> layout;
Com<ID3D11Buffer> constants, motions;
Com<ID3D11ShaderResourceView> motions_view;
u32 g_motion_room;
Com<ID3D11RasterizerState> raster;
std::map<u32, Com<ID3D11BlendState>> g_blends;
std::map<u32, Com<ID3D11DepthStencilState>> g_depth_states;
Com<ID3D11SamplerState> g_samplers[8];

struct Constants {
    float screen[2], uv[2];
    float alpha_ref, alpha0, alpha1, premultiply;
    float fog_color[3], constant_factor;
    u32 texturing, alpha_test, dest_alpha_test, flags;
    float spread[2], pad[2];                // of an outline; and how far a copied piece of the picture is moved
};

const char* kShader = R"(
cbuffer C : register(b0) {
    float2 screen, uvmul; float alpha_ref, alpha0, alpha1, premul;
    float3 fog_color; float constant_factor;
    uint texturing, alpha_test, dest_test, flags; float2 spread, pad;
};
Texture2D tex : register(t0); Texture2D dest : register(t1); SamplerState smp : register(s0);
struct Move { row_major float4x4 m; float4 pad; };
StructuredBuffer<Move> moves : register(t2);
struct V { float3 pos : P; float4 color : C; float4 stqf : T; uint motion : M; };
struct I { float4 pos : SV_Position; noperspective float4 color : C; noperspective float fog : F; float3 stq : T; };
I vmain(V v) {
    I o;
    o.color = v.color * (255.0 / 128.0); o.fog = v.stqf.w;
    float3 at = v.pos;
    o.stq = v.stqf.xyz;
    if ((flags & 32) && v.motion) {         // where this point is at the moment being drawn
        float w = 1 / v.stqf.z;
        float4 p = mul(moves[v.motion].m, float4(v.pos, 1) * w);
        if (p.w * w > 0) {                  // points behind the eye exist too, and stay behind it as on the console
            at = p.xyz / p.w;
            o.stq = float3(v.stqf.xy * w, 1) / p.w;
        }
    }
    o.pos = float4(at.x * screen.x - 1, 1 - at.y * screen.y, at.z, 1);
    return o;
}
struct O { float4 color : SV_Target0; float4 factor : SV_Target1; };
O pmain(I i) {
    float4 c = i.color;
    if (texturing) {
        float2 uv = (i.stq.xy / i.stq.z - (texturing > 1 ? pad : 0)) * uvmul;
        float4 t = tex.Sample(smp, uv);
        if (spread.x > 0) {                  // the outline of a character: its shape grows a little with each copy
            [unroll] for (int n = 0; n < 8; n++) { float2 way; sincos(n * 0.785398, way.x, way.y); t.a = max(t.a, tex.Sample(smp, uv + way * spread).a); }
        }
        if (texturing == 1) t.a *= 255.0 / 128.0;
        else if (texturing == 3) t.a = (flags & 8) && !any(t.rgb) ? 0 : alpha0;
        else if (texturing == 4) t.a = t.a >= 0.5 ? alpha1 : ((flags & 8) && !any(t.rgb) ? 0 : alpha0);
        if (flags & 1) { c.rgb = t.rgb; if (flags & 2) c.a = t.a; }
        else { c.rgb = t.rgb * c.rgb; if (flags & 2) c.a = t.a * c.a; }
    } else c.rgb *= 128.0 / 255.0;
    c = min(c, float4(1, 1, 1, 255.0 / 128.0));
    float a = round(c.a * 128), r = alpha_ref;
    if ((alpha_test == 0) || (alpha_test == 2 && a >= r) || (alpha_test == 3 && a > r) || (alpha_test == 4 && a != r) ||
        (alpha_test == 5 && a < r) || (alpha_test == 6 && a <= r) || (alpha_test == 7 && a == r)) discard;
    if (dest_test) {
        bool set = dest.Load(int3(i.pos.xy, 0)).a >= 0.996;     // 128 of 255 or more; kept as 1
        if (set != (dest_test == 2)) discard;
    }
    if (flags & 4) c.rgb = lerp(fog_color, c.rgb, i.fog);
    O o;
    float f = constant_factor >= 0 ? constant_factor : c.a;
    o.color = float4(c.rgb * premul * ((flags & 16) ? c.a : 1), min(c.a, 1));
    o.factor = saturate(f).xxxx;
    return o;
}
struct S { float4 pos : SV_Position; float2 uv : T; };
S svmain(uint id : SV_VertexID) {
    S o; float2 p = float2(id & 1, id >> 1);
    o.pos = float4(p * 2 - 1, 0, 1); o.pos.y = -o.pos.y; o.uv = p * uvmul; return o;
}
float4 emain(S i) : SV_Target {
    float4 c = tex.Load(int3(i.pos.xy, 0));
    if (texturing == 0) return float4(step(127.5 / 255, c.rgb) * (128.0 / 255), step(0.996, c.a));
    return float4(c.r, c.g, c.r, min(c.g * (255.0 / 128), 1));
}
float4 spmain(S i) : SV_Target {         // premul: share of the line below, at the distance pad.x, down to pad.y
    float3 c = tex.Sample(smp, i.uv).rgb;
    if (premul > 0) c = lerp(c, tex.Sample(smp, float2(i.uv.x, min(i.uv.y + pad.x, pad.y))).rgb, premul);
    return float4(c * constant_factor, 1);
}
float4 opmain(S i) : SV_Target { return tex.Sample(smp, i.uv) * premul; }
)";

bool check(HRESULT r, const char* what) {
    if (SUCCEEDED(r)) return true;
    printf("renderer: %s failed (0x%lx)\n", what, (unsigned long)r);
    return false;
}
bool compile(const char* entry, const char* model, Com<ID3DBlob>& out) {
    Com<ID3DBlob> err;
    HRESULT r = D3DCompile(kShader, strlen(kShader), "pk", nullptr, nullptr, entry, model, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, out.put(), err.put());
    if (FAILED(r) && err) printf("renderer: %s\n", (const char*)err->GetBufferPointer());
    return check(r, entry);
}

Com<ID3D11ShaderResourceView> make_image(u32 w, u32 h, const u32* rgba, bool smaller = false) {
    D3D11_SUBRESOURCE_DATA s[14]{{rgba, w * 4, 0}};
    std::vector<std::vector<u32>> levels;                   // each half the size of the one before, for the sharp filter
    for (u32 a = w, b = h; smaller && (a > 1 || b > 1) && levels.size() < 13;) {
        const u32* from = (const u32*)s[levels.size()].pSysMem;
        const u32 na = std::max(1u, a / 2), nb = std::max(1u, b / 2);
        std::vector<u32> to(na * nb);
        for (u32 y = 0; y < nb; y++) for (u32 x = 0; x < na; x++) {
            const u32 x2 = std::min(x * 2 + 1, a - 1), y2 = std::min(y * 2 + 1, b - 1), p[4] = {from[y * 2 * a + x * 2], from[y * 2 * a + x2], from[y2 * a + x * 2], from[y2 * a + x2]};
            u32 v = 0;
            for (int c = 0; c < 32; c += 8) v |= (((p[0] >> c & 255) + (p[1] >> c & 255) + (p[2] >> c & 255) + (p[3] >> c & 255) + 2) / 4) << c;
            to[y * na + x] = v;
        }
        levels.push_back(std::move(to));
        a = na; b = nb;
        s[levels.size()] = {levels.back().data(), a * 4, 0};
    }
    D3D11_TEXTURE2D_DESC d{w, h, (UINT)levels.size() + 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    Com<ID3D11Texture2D> t;
    Com<ID3D11ShaderResourceView> v;
    if (check(dev->CreateTexture2D(&d, s, t.put()), "image")) check(dev->CreateShaderResourceView(t.p, nullptr, v.put()), "image view");
    return v;
}
u32 px(u32 console, float scale) { return std::max(1u, (u32)std::lround(console * scale)); }
Target& target(u32 id, u32 width) {
    auto it = g_targets.find(id);
    if (it != g_targets.end() && it->second.width >= width) return it->second;
    Target t;
    t.width = width ? width : 64;
    D3D11_TEXTURE2D_DESC d{px(t.width, g_sx), px(kTargetHeight, g_sy), 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
                           D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
    check(dev->CreateTexture2D(&d, nullptr, t.tex.put()), "target");
    check(dev->CreateRenderTargetView(t.tex.p, nullptr, t.rtv.put()), "target view");
    check(dev->CreateShaderResourceView(t.tex.p, nullptr, t.srv.put()), "target image");
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    check(dev->CreateTexture2D(&d, nullptr, t.copy.put()), "target copy");
    check(dev->CreateShaderResourceView(t.copy.p, nullptr, t.copy_srv.put()), "target copy view");
    float black[4] = {0, 0, 0, 0};
    ctx->ClearRenderTargetView(t.rtv.p, black);
    return g_targets[id] = std::move(t);
}
ID3D11DepthStencilView* depth(u32 id, u32 width) {
    Depth& d = g_depths[{id, width}];
    if (!d.view) {
        D3D11_TEXTURE2D_DESC t{px(width, g_sx), px(kTargetHeight, g_sy), 1, 1, DXGI_FORMAT_D32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0};
        Com<ID3D11Texture2D> x;
        check(dev->CreateTexture2D(&t, nullptr, x.put()), "depth");
        check(dev->CreateDepthStencilView(x.p, nullptr, d.view.put()), "depth view");
        ctx->ClearDepthStencilView(d.view.p, D3D11_CLEAR_DEPTH, 0, 0);
    }
    return d.view.p;
}
void area(float wide, float& w, float& h) {     // the part of the window the picture fills
    w = (float)g_win_w; h = (float)g_win_h;
    const float aspect = 4.0f / 3 * wide;
    if (w > h * aspect) w = h * aspect; else h = w / aspect;
}
void choose_size(float wide) {                  // new surfaces when the wanted resolution changes
    float x = g_options.scale * wide, y = g_options.scale, w, h;
    if (!g_options.scale) {
        if (g_win_w && g_win_h) { area(wide, w, h); x = w / 640; y = h / 448; } else { x = wide; y = 1; }
    }
    x = std::clamp(x, 0.25f, 12.0f); y = std::clamp(y, 0.25f, 12.0f);
    if (std::fabs(x - g_sx) < 1e-3f && std::fabs(y - g_sy) < 1e-3f) return;
    g_sx = x; g_sy = y;
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    g_targets.clear(); g_depths.clear();
}ID3D11BlendState* blend(const DrawState& s) {
    u32 key = (u32)s.src | (u32)s.dst << 4 | (u32)s.op << 8 | (u32)s.write_mask << 12;
    auto& b = g_blends[key];
    if (!b) {
        static const D3D11_BLEND map[] = {D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_SRC1_ALPHA, D3D11_BLEND_INV_SRC1_ALPHA,
                                          D3D11_BLEND_DEST_ALPHA, D3D11_BLEND_INV_DEST_ALPHA};
        D3D11_BLEND_DESC d{};
        auto& t = d.RenderTarget[0];
        t.BlendEnable = TRUE;
        t.SrcBlend = map[(int)s.src]; t.DestBlend = map[(int)s.dst];
        t.BlendOp = s.op == BlendOp::Add ? D3D11_BLEND_OP_ADD : D3D11_BLEND_OP_REV_SUBTRACT;
        t.SrcBlendAlpha = D3D11_BLEND_ONE; t.DestBlendAlpha = D3D11_BLEND_ZERO; t.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        t.RenderTargetWriteMask = s.write_mask;
        check(dev->CreateBlendState(&d, b.put()), "blend state");
    }
    return b.p;
}
ID3D11DepthStencilState* depth_state(const DrawState& s) {
    auto& b = g_depth_states[s.depth_test | (u32)s.depth_write << 4];
    if (!b) {
        static const D3D11_COMPARISON_FUNC map[] = {D3D11_COMPARISON_NEVER, D3D11_COMPARISON_ALWAYS, D3D11_COMPARISON_GREATER_EQUAL, D3D11_COMPARISON_GREATER};
        D3D11_DEPTH_STENCIL_DESC d{};
        d.DepthEnable = TRUE;
        d.DepthWriteMask = s.depth_write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        d.DepthFunc = map[s.depth_test & 3];
        check(dev->CreateDepthStencilState(&d, b.put()), "depth state");
    }
    return b.p;
}
ID3D11SamplerState* sampler(bool ws, bool wt, bool linear) {
    auto& b = g_samplers[ws | wt << 1 | linear << 2];
    if (!b) {
        D3D11_SAMPLER_DESC d{};
        d.Filter = !linear || g_options.filter == TextureFilter::Pixel ? D3D11_FILTER_MIN_MAG_MIP_POINT : g_options.filter == TextureFilter::Sharp ? D3D11_FILTER_ANISOTROPIC : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        d.MaxAnisotropy = 16;
        d.AddressU = ws ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
        d.AddressV = wt ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
        d.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        d.MaxLOD = D3D11_FLOAT32_MAX;
        d.ComparisonFunc = D3D11_COMPARISON_NEVER;
        check(dev->CreateSamplerState(&d, b.put()), "sampler");
    }
    return b.p;
}
ID3D11SamplerState* screen_sampler() {                      // the finished picture, whatever the texture filter
    static Com<ID3D11SamplerState> b;
    if (!b) {
        D3D11_SAMPLER_DESC d{};
        d.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        d.AddressU = d.AddressV = d.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        d.MaxLOD = D3D11_FLOAT32_MAX;
        d.ComparisonFunc = D3D11_COMPARISON_NEVER;
        check(dev->CreateSamplerState(&d, b.put()), "sampler");
    }
    return b.p;
}
void set_constants(const Constants& c) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx->Map(constants.p, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    memcpy(m.pData, &c, sizeof c);
    ctx->Unmap(constants.p, 0);
}
void make_back() {
    Com<ID3D11Texture2D> t;
    if (check(swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)t.put()), "window buffer"))
        check(dev->CreateRenderTargetView(t.p, nullptr, back.put()), "window view");
}
std::atomic<u64> g_presented{0};
std::atomic<float> g_light{1};
double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// --- a card over the picture ----------------------------------------------------
struct Overlay { Com<ID3D11ShaderResourceView> view; float w = 0, h = 0; double start = 0, length = 0; } g_card;    // under g_gpu
struct Corner { Com<ID3D11ShaderResourceView> view; float w = 0, h = 0, height = 0, alpha = 0; } g_corner;                   // under g_gpu
Com<ID3D11BlendState> g_card_blend;
std::string g_photograph;
void draw_over(ID3D11ShaderResourceView* view, float x, float y, float w, float h, float alpha) {
    if (!g_card_blend) {
        D3D11_BLEND_DESC b{};
        b.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, 15};
        dev->CreateBlendState(&b, g_card_blend.put());
    }
    D3D11_VIEWPORT vp{std::round(x), std::round(y), w, h, 0, 1};
    ctx->RSSetViewports(1, &vp);
    Constants c{};
    c.uv[0] = c.uv[1] = 1;
    c.premultiply = alpha;
    set_constants(c);
    ctx->PSSetShader(overlay_ps.p, nullptr, 0);
    ctx->PSSetShaderResources(0, 1, &view);
    ctx->OMSetBlendState(g_card_blend.p, nullptr, ~0u);
    ctx->Draw(4, 0);
}
void draw_corner() {
    if (!g_corner.view || g_corner.alpha <= 0) return;
    const float h = std::round((float)g_win_h * g_corner.height), w = h * g_corner.w / g_corner.h, gap = h * 0.45f;
    draw_over(g_corner.view.p, (float)g_win_w - w - gap, gap + (g_card.view ? g_card.h * 1.2f : 0), w, h, g_corner.alpha);     // under a card that is there
}
void draw_card() {
    if (!g_card.view) return;
    const double t = seconds() - g_card.start, left = g_card.length - t;
    if (left <= 0) { g_card = {}; return; }
    auto ease = [](double v) { v = std::clamp(v, 0.0, 1.0); return (float)(1 - (1 - v) * (1 - v) * (1 - v)); };
    const float in = std::min(ease(t / 0.45), ease(left / 0.4)), gap = g_card.h * 0.2f;
    // upper right: the game's own signs are at the bottom
    draw_over(g_card.view.p, (float)g_win_w - (g_card.w + gap) * in, gap, g_card.w, g_card.h, std::min(1.0f, in * 1.2f));
}
bool write_png(const char* path, u32 w, u32 h, const std::vector<u8>& rgb);
void photograph() {
    Com<ID3D11Texture2D> from, to;
    if (FAILED(swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)from.put()))) return;
    D3D11_TEXTURE2D_DESC d;
    from->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.MiscFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    D3D11_MAPPED_SUBRESOURCE m;
    if (!check(dev->CreateTexture2D(&d, nullptr, to.put()), "photograph")) return;
    ctx->CopyResource(to.p, from.p);
    if (FAILED(ctx->Map(to.p, 0, D3D11_MAP_READ, 0, &m))) return;
    std::vector<u8> rgb(d.Width * d.Height * 3);
    for (u32 y = 0; y < d.Height; y++) for (u32 x = 0; x < d.Width; x++) memcpy(&rgb[(y * d.Width + x) * 3], (const u8*)m.pData + y * m.RowPitch + x * 4, 3);
    ctx->Unmap(to.p, 0);
    write_png(g_photograph.c_str(), d.Width, d.Height, rgb);
    g_photograph.clear();
}
void show(ID3D11ShaderResourceView* view, float u, float v, float line, float wide, bool wait) {
    if (!swap || !back) return;
    float black[4] = {0, 0, 0, 1};
    ID3D11ShaderResourceView* none[2] = {};
    ctx->PSSetShaderResources(0, 2, none);
    ctx->OMSetRenderTargets(1, &back.p, nullptr);
    ctx->ClearRenderTargetView(back.p, black);
    float w, h;
    area(wide, w, h);
    D3D11_VIEWPORT vp{(g_win_w - w) / 2, (g_win_h - h) / 2, w, h, 0, 1};
    D3D11_RECT all{0, 0, (LONG)g_win_w, (LONG)g_win_h};
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetScissorRects(1, &all);
    Constants c{};
    c.uv[0] = u; c.uv[1] = v;
    c.constant_factor = g_light;
    if (g_options.blend_lines) { c.premultiply = 0.5f; c.pad[0] = line; c.pad[1] = v; }
    set_constants(c);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(screen_vs.p, nullptr, 0);
    ctx->PSSetShader(screen_ps.p, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &constants.p);
    ctx->PSSetConstantBuffers(0, 1, &constants.p);
    ID3D11SamplerState* s = screen_sampler();
    ctx->PSSetSamplers(0, 1, &s);
    ctx->PSSetShaderResources(0, 1, &view);
    ctx->OMSetBlendState(nullptr, nullptr, ~0u);
    ctx->OMSetDepthStencilState(nullptr, 0);
    ctx->Draw(4, 0);
    draw_corner();
    draw_card();
    if (!g_photograph.empty()) photograph();
    ctx->PSSetShaderResources(0, 1, none);
    swap->Present(wait ? 1 : 0, 0);
    g_presented++;
}

u32 crc(const u8* p, size_t n, u32 c) {
    c = ~c;
    for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & (0u - (c & 1))); }
    return ~c;
}
bool write_png(const char* path, u32 w, u32 h, const std::vector<u8>& rgb) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    auto be = [](std::vector<u8>& o, u32 v) { for (int s = 24; s >= 0; s -= 8) o.push_back((u8)(v >> s)); };
    auto chunk = [&](const char* id, const std::vector<u8>& d) {
        std::vector<u8> o;
        be(o, (u32)d.size());
        o.insert(o.end(), id, id + 4);
        o.insert(o.end(), d.begin(), d.end());
        be(o, crc(o.data() + 4, d.size() + 4, 0));
        fwrite(o.data(), 1, o.size(), f);
    };
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    std::vector<u8> head;
    be(head, w); be(head, h);
    head.insert(head.end(), {8, 2, 0, 0, 0});
    chunk("IHDR", head);
    std::vector<u8> raw, z{0x78, 1};
    for (u32 y = 0; y < h; y++) { raw.push_back(0); raw.insert(raw.end(), &rgb[y * w * 3], &rgb[y * w * 3] + w * 3); }
    u32 a = 1, b = 0;
    for (u8 x : raw) { a = (a + x) % 65521; b = (b + a) % 65521; }
    for (size_t at = 0; at < raw.size(); at += 65535) {
        u32 n = (u32)std::min<size_t>(65535, raw.size() - at);
        z.insert(z.end(), {(u8)(at + n == raw.size()), (u8)n, (u8)(n >> 8), (u8)~n, (u8)(~n >> 8)});
        z.insert(z.end(), &raw[at], &raw[at] + n);
    }
    be(z, b << 16 | a);
    chunk("IDAT", z);
    chunk("IEND", {});
    fclose(f);
    return true;
}

// --- drawing a recorded picture ----------------------------------------------
struct Loaded { Frame f; Com<ID3D11Buffer> vertices; Com<ID3D11ShaderResourceView> image; double before = 0; };

void load(Loaded& l) {
    Frame& f = l.f;
    if (!f.image.empty()) { l.image = make_image(f.image_w, f.image_h, f.image.data()); return; }
    if (f.vertices.empty()) return;
    D3D11_BUFFER_DESC d{(UINT)(f.vertices.size() * sizeof(Vertex)), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0};
    D3D11_SUBRESOURCE_DATA v{f.vertices.data(), 0, 0};
    check(dev->CreateBuffer(&d, &v, l.vertices.put()), "vertices");
}

// t = 0 is where the previous picture left things, 1 is this picture.
void set_motions(const Frame& f, float t) {
    const u32 n = (u32)f.motions.size();
    if (n > g_motion_room) {
        g_motion_room = n + n / 2 + 64;
        D3D11_BUFFER_DESC d{g_motion_room * (UINT)sizeof(Motion), D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE,
                            D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(Motion)};
        check(dev->CreateBuffer(&d, nullptr, motions.put()), "motions");
        check(dev->CreateShaderResourceView(motions.p, nullptr, motions_view.put()), "motions view");
    }
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx->Map(motions.p, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    Motion* out = (Motion*)m.pData;
    const float k = 1 + f.margin;
    for (u32 i = 0; i < n; i++) {
        float a[16], cx = f.motions[i].cx, cy = f.motions[i].cy;
        for (u32 j = 0; j < 16; j++) a[j] = (1 - t) * f.motions[i].m[j] + (j % 5 == 0 ? t : 0);
        for (u32 j = 0; j < 4; j++) {       // the margin is pushed outside the picture
            a[j] = k * a[j] + (1 - k) * cx * a[12 + j];
            a[4 + j] = k * a[4 + j] + (1 - k) * cy * a[12 + j];
        }
        memcpy(out[i].m, a, sizeof a);
    }
    ctx->Unmap(motions.p, 0);
}

// A drawing that looks at the picture it changes needs a copy of it. For a rectangle only that part is copied.
void copy_picture(Target& t, const Loaded& l, const Frame::Step& step) {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    static const bool whole = getenv("PK_WHOLE");         // tests
    bool part = step.count <= 6 && !whole;
    for (u32 i = step.first; part && i < step.first + step.count; i++) {
        const Vertex& v = l.f.vertices[i];
        part = !v.motion;
        x0 = std::min(x0, v.x); y0 = std::min(y0, v.y); x1 = std::max(x1, v.x); y1 = std::max(y1, v.y);
    }
    const u32 w = px(t.width, g_sx), h = px(kTargetHeight, g_sy);
    const auto edge = [](float v, float scale, u32 most) { return (u32)std::clamp(v * scale, 0.0f, (float)most); };
    constexpr float room = 8;                               // pieces are copied from a few pixels beside where they go
    const D3D11_BOX b{edge(x0 - room, g_sx, w), edge(y0 - room, g_sy, h), 0, edge(x1 + room, g_sx, w), edge(y1 + room, g_sy, h), 1};
    if (part && b.left < b.right && b.top < b.bottom) ctx->CopySubresourceRegion(t.copy.p, 0, b.left, b.top, 0, t.tex.p, 0, &b);
    else ctx->CopyResource(t.copy.p, t.tex.p);
}
void draw(const Loaded& l, const Frame::Step& step, bool moving) {
    const DrawState& s = step.state;
    Target& t = target(s.target, s.target_width);
    ID3D11ShaderResourceView* views[2] = {};
    ctx->PSSetShaderResources(0, 2, views);
    Constants c{};
    c.screen[0] = 2.0f / t.width; c.screen[1] = 2.0f / kTargetHeight;
    c.uv[0] = c.uv[1] = 1;
    Com<ID3D11ShaderResourceView> image;
    if (s.texturing == Texturing::Image) {
        std::lock_guard lock(g_image_lock);
        auto it = g_images.find(s.texture);
        if (it == g_images.end()) return;
        it->second.used = g_frame;
        image = it->second.view;
        views[0] = image.p;
    } else if (s.texturing != Texturing::None) {
        auto it = g_targets.find((u32)s.texture);
        if (it == g_targets.end()) return;
        Target& from = it->second;
        views[0] = from.srv.p;
        if (&from == &t) {
            const Vertex& v = l.f.vertices[step.first];     // a piece from elsewhere in the picture needs all of it
            if (std::fabs(v.s / v.q * (float)s.texture_width - v.x) < 6 && std::fabs(v.t / v.q * (float)s.texture_height - v.y) < 6) copy_picture(t, l, step);
            else ctx->CopyResource(t.copy.p, t.tex.p);
            views[0] = t.copy_srv.p;
        }
        c.uv[0] = (float)s.texture_width / from.width; c.uv[1] = (float)s.texture_height / kTargetHeight;
        // The console looks at a pixel's corner, this renderer at its middle. For the world that is no difference, but a
        // piece of the picture copied onto itself would land half a pixel off.
        c.pad[0] = 0.5f / (float)s.texture_width; c.pad[1] = 0.5f / (float)s.texture_height;
        // Characters are outlined by copying their shape (the picture's alpha) four times, a third of a pixel off towards
        // each corner. The console's coarse pixels make a line one pixel wide of that; finer ones need a push to get there.
        const float push = 0.25f * std::max(0.0f, 1 - 1 / g_sy);
        if (&from == &t && s.write_mask == 8 && s.linear) { c.spread[0] = push * g_sy / g_sx / (float)from.width; c.spread[1] = push / (float)kTargetHeight; }
    }
    if (s.dest_alpha_test) { copy_picture(t, l, step); views[1] = t.copy_srv.p; }
    c.alpha_ref = s.alpha_ref; c.alpha0 = s.alpha0; c.alpha1 = s.alpha1; c.premultiply = s.premultiply;
    memcpy(c.fog_color, s.fog_color, sizeof c.fog_color);
    c.constant_factor = s.constant_factor;
    c.texturing = (u32)s.texturing; c.alpha_test = s.alpha_test; c.dest_alpha_test = s.dest_alpha_test;
    c.flags = s.decal | s.texture_alpha << 1 | s.fog << 2 | s.alpha_zero_if_black << 3 | s.premultiply_alpha << 4 | moving << 5;
    set_constants(c);

    ctx->OMSetRenderTargets(1, &t.rtv.p, depth(s.depth, t.width));
    D3D11_VIEWPORT vp{0, 0, (float)px(t.width, g_sx), (float)px(kTargetHeight, g_sy), 0, 1};
    auto edge = [](s32 v, float k) { return (LONG)std::lround(v * k); };
    D3D11_RECT sc{edge(s.scissor[0], g_sx), edge(s.scissor[1], g_sy), edge(s.scissor[2], g_sx), edge(s.scissor[3], g_sy)};
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetScissorRects(1, &sc);
    ctx->RSSetState(raster.p);
    ctx->OMSetBlendState(blend(s), nullptr, ~0u);
    ctx->OMSetDepthStencilState(depth_state(s), 0);
    UINT stride = sizeof(Vertex), offset = 0;
    ctx->IASetInputLayout(layout.p);
    ctx->IASetVertexBuffers(0, 1, &l.vertices.p, &stride, &offset);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs.p, nullptr, 0);
    ctx->PSSetShader(ps.p, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &constants.p);
    ctx->PSSetConstantBuffers(0, 1, &constants.p);
    ctx->VSSetShaderResources(2, 1, &motions_view.p);
    ID3D11SamplerState* sm = sampler(s.wrap_s, s.wrap_t, s.linear);
    ctx->PSSetSamplers(0, 1, &sm);
    ctx->PSSetShaderResources(0, 2, views);
    ctx->Draw(step.count, step.first);
}
void effect(u32 id, Effect e) {
    auto it = g_targets.find(id);
    if (it == g_targets.end()) return;
    Target& t = it->second;
    ID3D11ShaderResourceView* none[2] = {};
    ctx->PSSetShaderResources(0, 2, none);
    ctx->CopyResource(t.copy.p, t.tex.p);
    ctx->OMSetRenderTargets(1, &t.rtv.p, nullptr);
    D3D11_VIEWPORT vp{0, 0, (float)px(t.width, g_sx), (float)px(kTargetHeight, g_sy), 0, 1};
    D3D11_RECT all{0, 0, (LONG)px(t.width, g_sx), (LONG)px(kTargetHeight, g_sy)};
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetScissorRects(1, &all);
    Constants c{};
    c.uv[0] = c.uv[1] = 1;
    c.texturing = (u32)e;
    set_constants(c);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(screen_vs.p, nullptr, 0);
    ctx->PSSetShader(effect_ps.p, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &constants.p);
    ctx->PSSetConstantBuffers(0, 1, &constants.p);
    ctx->PSSetShaderResources(0, 1, &t.copy_srv.p);
    ctx->OMSetBlendState(nullptr, nullptr, ~0u);
    ctx->OMSetDepthStencilState(nullptr, 0);
    ctx->Draw(4, 0);
    ctx->PSSetShaderResources(0, 1, none);
}
void play(const Loaded& l, float t, bool wait, bool shown = true) {
    std::lock_guard lock(g_gpu);
    const Frame& f = l.f;
    if (l.image) { if (shown) show(l.image.p, 1, 1, 1.0f / 448, 1, wait); return; }
    choose_size(f.wide);
    if (f.still) t = 1;
    const bool moving = t < 1 || f.margin > 0;
    if (moving) set_motions(f, t);
    for (auto& s : f.steps) if (s.effect) effect(s.state.target, s.which); else if (l.vertices) draw(l, s, moving);
    auto it = g_targets.find(f.shown);
    if (shown && it != g_targets.end()) show(it->second.srv.p, 639.0f / it->second.width, (f.height - 1.0f) / kTargetHeight, 1.0f / kTargetHeight, f.wide, wait);
}

// --- pictures in between -----------------------------------------------------
// The game makes 59.94 pictures per second. A separate thread shows them a little later than they were
// made, so that the next one is already known, and draws each at the exact moment the screen refreshes.
std::atomic<bool> g_between{false};
std::mutex g_queue_lock;
std::condition_variable g_queue_signal;
std::deque<std::shared_ptr<Loaded>> g_queue;
std::shared_ptr<Loaded> g_last;

void presenter() {
    timeBeginPeriod(1);
    std::shared_ptr<Loaded> now;
    double next = 0;
    bool finished = false;                      // the current picture has been shown complete
    bool drawn = true;
    // The game may paint something once and count on it later, as the background of its loading screen. So a picture
    // there is no time to show is still drawn, unless it is a whole scene, which the next one paints again.
    std::vector<std::shared_ptr<Loaded>> late;
    constexpr size_t kScene = 100, kWaiting = 8;
    for (;;) {
        const double delay = 1 / 59.94 + 0.004;
        {
            std::unique_lock l(g_queue_lock);
            if (finished || !now) g_queue_signal.wait(l, [] { return !g_queue.empty(); });
            const double at = seconds() - delay;
            while (!g_queue.empty() && (!now || now->f.time < at || g_queue.size() > kWaiting)) {
                if (now && !drawn && now->f.steps.size() < kScene) late.push_back(now);
                now = g_queue.front(); g_queue.pop_front(); finished = drawn = false;
            }
        }
        for (auto& l : late) play(*l, 1, false, false);
        late.clear();
        const double span = now->f.time - now->before, at = seconds() - delay;
        float t = span > 0 && span < 0.1 ? (float)std::clamp((at - now->before) / span, 0.0, 1.0) : 1;
        const bool paced = g_options.rate < g_screen_rate - 1 || !g_options.vsync;
        play(*now, t, !paced);
        drawn = true;
        finished = t >= 1 || now->f.still;
        if (!paced) continue;
        next = std::max(next + 1 / (double)g_options.rate, seconds() - 0.05);
        while (seconds() < next) std::this_thread::sleep_for(std::chrono::microseconds(next - seconds() > 0.002 ? 1000 : 100));
    }
}
} // namespace

bool render_open(void* window, u32 width, u32 height, const PictureOptions& options) {
    g_options = options;
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1, D3D11_SDK_VERSION, dev.put(), nullptr, ctx.put())) &&
        !check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &level, 1, D3D11_SDK_VERSION, dev.put(), nullptr, ctx.put()), "Direct3D 11"))
        return false;
    if (window) {
        Com<IDXGIDevice> dx; Com<IDXGIAdapter> ad; Com<IDXGIFactory2> fa;
        dev->QueryInterface(__uuidof(IDXGIDevice), (void**)dx.put());
        dx->GetAdapter(ad.put());
        ad->GetParent(__uuidof(IDXGIFactory2), (void**)fa.put());
        DXGI_SWAP_CHAIN_DESC1 d{};
        g_win_w = d.Width = width; g_win_h = d.Height = height;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc = {1, 0};
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = 3; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if (!check(fa->CreateSwapChainForHwnd(dev.p, (HWND)window, &d, nullptr, nullptr, swap.put()), "swap chain")) return false;
        fa->MakeWindowAssociation((HWND)window, DXGI_MWA_NO_ALT_ENTER);
        dx->QueryInterface(__uuidof(IDXGIDevice1), (void**)g_device1.put());
        if (g_device1) g_device1->SetMaximumFrameLatency(1);
        make_back();
    }
    Com<ID3DBlob> a, b, c, d, fx, o;
    if (!compile("vmain", "vs_5_0", a) || !compile("pmain", "ps_5_0", b) || !compile("svmain", "vs_5_0", c) || !compile("spmain", "ps_5_0", d) || !compile("emain", "ps_5_0", fx) || !compile("opmain", "ps_5_0", o)) return false;
    dev->CreatePixelShader(o->GetBufferPointer(), o->GetBufferSize(), nullptr, overlay_ps.put());
    dev->CreateVertexShader(a->GetBufferPointer(), a->GetBufferSize(), nullptr, vs.put());
    dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, ps.put());
    dev->CreateVertexShader(c->GetBufferPointer(), c->GetBufferSize(), nullptr, screen_vs.put());
    dev->CreatePixelShader(d->GetBufferPointer(), d->GetBufferSize(), nullptr, screen_ps.put());
    dev->CreatePixelShader(fx->GetBufferPointer(), fx->GetBufferSize(), nullptr, effect_ps.put());
    D3D11_INPUT_ELEMENT_DESC in[] = {{"P", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                     {"C", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                     {"T", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                     {"M", 0, DXGI_FORMAT_R32_UINT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    if (!check(dev->CreateInputLayout(in, 4, a->GetBufferPointer(), a->GetBufferSize(), layout.put()), "vertex layout")) return false;
    D3D11_BUFFER_DESC k{sizeof(Constants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
    D3D11_RASTERIZER_DESC r{};
    r.FillMode = D3D11_FILL_SOLID; r.CullMode = D3D11_CULL_NONE; r.ScissorEnable = TRUE; r.DepthClipEnable = FALSE;
    if (!check(dev->CreateBuffer(&k, nullptr, constants.put()), "constants") || !check(dev->CreateRasterizerState(&r, raster.put()), "rasterizer")) return false;
    if (window && g_options.rate > 62) { g_between = true; std::thread(presenter).detach(); }
    return true;
}
void render_window(u32& w, u32& h) { std::lock_guard lock(g_gpu); w = g_win_w; h = g_win_h; }
void render_overlay(u32 w, u32 h, const u32* rgba, float length) {
    if (!dev) return;
    Overlay o{make_image(w, h, rgba), (float)w, (float)h, 0, length};
    std::lock_guard lock(g_gpu);
    o.start = seconds();
    g_card = std::move(o);
}
void render_corner(u32 w, u32 h, const u32* rgba, float height, float alpha) {
    if (!dev) return;
    Corner c;
    if (alpha > 0) c = {make_image(w, h, rgba), (float)w, (float)h, height, alpha};
    std::lock_guard lock(g_gpu);
    g_corner = std::move(c);
}
void render_dim(float light) { g_light = light; }
bool render_overlay_busy() { std::lock_guard lock(g_gpu); return (bool)g_card.view; }
void render_photograph(const char* png) { std::lock_guard lock(g_gpu); g_photograph = png; }
void render_set_rate(float rate) { g_screen_rate = rate; }
bool render_ready() { return (bool)dev; }
TextureFilter render_filter() { return g_options.filter; }
void render_resize(u32 w, u32 h) {
    std::lock_guard lock(g_gpu);
    if (!swap || !w || !h || (w == g_win_w && h == g_win_h)) return;
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    back = {};
    g_win_w = w; g_win_h = h;
    check(swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0), "window resize");
    make_back();
}
float render_widening() {
    float aspect = g_options.aspect;
    if (aspect <= 0) aspect = g_win_h ? (float)g_win_w / g_win_h : 4.0f / 3;
    return std::clamp(aspect * 0.75f, 1.0f, 1.6f);          // beyond that the engine leaves objects out at the sides
}
float render_margin() { return g_options.rate > 62 ? 0.06f : 0; }
bool render_has_image(u64 key) {
    std::lock_guard lock(g_image_lock);
    auto it = g_images.find(key);
    if (it == g_images.end()) return false;
    it->second.used = g_frame;
    return true;
}
void render_add_image(u64 key, u32 w, u32 h, const u32* rgba) {
    if (!dev) return;
    Image i{make_image(w, h, rgba, g_options.filter == TextureFilter::Sharp), w, h, g_frame};
    std::lock_guard lock(g_image_lock);
    g_images[key] = std::move(i);
}
void render_submit(Frame&& f) {
    if (!dev) return;
    if (++g_frame % 120 == 0) {
        std::lock_guard lock(g_image_lock);
        std::erase_if(g_images, [](auto& i) { return i.second.used + 600 < g_frame; });
    }
    auto l = std::make_shared<Loaded>();
    l->f = std::move(f);
    load(*l);
    if (g_last) l->before = g_last->f.time;
    if (g_last && (l->image || g_last->image)) l->f.still = true;
    g_last = l;
    if (!g_between) return play(*l, 1, false);
    std::lock_guard lock(g_queue_lock);
    g_queue.push_back(l);
    if (g_queue.size() > 1000) g_queue.pop_front();         // the screen takes nothing any more
    g_queue_signal.notify_one();
}
void render_replay(float t) { if (g_last) play(*g_last, t, false); }
u64 render_shown() { return g_presented; }
bool render_write_png(const char* path, u32 w, u32 h, const u32* rgba) {
    std::vector<u8> rgb(w * h * 3);
    for (u32 i = 0; i < w * h; i++) memcpy(&rgb[i * 3], &rgba[i], 3);
    return write_png(path, w, h, rgb);
}
bool render_pixels(u32 id, u32 height, u32& w, u32& h, std::vector<u32>& rgba) {
    std::lock_guard lock(g_gpu);
    auto it = g_targets.find(id);
    if (it == g_targets.end()) return false;
    D3D11_TEXTURE2D_DESC d;
    it->second.tex->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Com<ID3D11Texture2D> t;
    if (!check(dev->CreateTexture2D(&d, nullptr, t.put()), "readback")) return false;
    ctx->CopyResource(t.p, it->second.tex.p);
    D3D11_MAPPED_SUBRESOURCE m;
    if (!check(ctx->Map(t.p, 0, D3D11_MAP_READ, 0, &m), "readback map")) return false;
    w = d.Width; h = px(height, g_sy);
    rgba.resize((size_t)w * h);
    for (u32 y = 0; y < h; y++) memcpy(&rgba[(size_t)y * w], (u8*)m.pData + (size_t)y * m.RowPitch, (size_t)w * 4);
    ctx->Unmap(t.p, 0);
    return true;
}
bool render_save(u32 id, u32 height, const char* png) {
    u32 w, h;
    std::vector<u32> px;
    return render_pixels(id, height, w, h, px) && render_write_png(png, w, h, px.data());
}
