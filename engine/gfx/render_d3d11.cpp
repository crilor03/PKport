#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <unordered_map>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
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
constexpr u32 kTargetHeight = 512, kVertices = 65536;

Com<ID3D11Device> dev;
Com<ID3D11DeviceContext> ctx;
Com<IDXGISwapChain1> swap;
Com<ID3D11RenderTargetView> back;
u32 g_scale = 2, g_win_w, g_win_h;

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
u64 g_frame, g_draws;

Com<ID3D11VertexShader> vs, screen_vs;
Com<ID3D11PixelShader> ps, screen_ps, effect_ps;
Com<ID3D11InputLayout> layout;
Com<ID3D11Buffer> vertices, constants;
Com<ID3D11RasterizerState> raster;
std::map<u32, Com<ID3D11BlendState>> g_blends;
std::map<u32, Com<ID3D11DepthStencilState>> g_depth_states;
Com<ID3D11SamplerState> g_samplers[8];
u32 g_vertex_at;

struct Constants {
    float screen[2], uv[2];
    float alpha_ref, alpha0, alpha1, premultiply;
    float fog_color[3], constant_factor;
    u32 texturing, alpha_test, dest_alpha_test, flags;
    float target_size[2], pad[2];
};

const char* kShader = R"(
cbuffer C : register(b0) {
    float2 screen, uvmul; float alpha_ref, alpha0, alpha1, premul;
    float3 fog_color; float constant_factor;
    uint texturing, alpha_test, dest_test, flags; float2 target_size, pad;
};
Texture2D tex : register(t0); Texture2D dest : register(t1); SamplerState smp : register(s0);
struct V { float3 pos : P; float4 color : C; float4 stqf : T; };
struct I { float4 pos : SV_Position; noperspective float4 color : C; noperspective float4 stqf : T; };
I vmain(V v) {
    I o;
    o.pos = float4(v.pos.x * screen.x - 1, 1 - v.pos.y * screen.y, v.pos.z, 1);
    o.color = v.color * (255.0 / 128.0); o.stqf = v.stqf;
    return o;
}
struct O { float4 color : SV_Target0; float4 factor : SV_Target1; };
O pmain(I i) {
    float4 c = i.color;
    if (texturing) {
        float2 uv = i.stqf.xy / i.stqf.z * uvmul;
        float4 t = tex.Sample(smp, uv);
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
        bool set = dest.Load(int3(i.pos.xy, 0)).a >= 0.5;
        if (set != (dest_test == 2)) discard;
    }
    if (flags & 4) c.rgb = lerp(fog_color, c.rgb, i.stqf.w);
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
float4 spmain(S i) : SV_Target { return float4(tex.Sample(smp, i.uv).rgb, 1); }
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

Com<ID3D11ShaderResourceView> make_image(u32 w, u32 h, const u32* rgba) {
    D3D11_TEXTURE2D_DESC d{w, h, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    D3D11_SUBRESOURCE_DATA s{rgba, w * 4, 0};
    Com<ID3D11Texture2D> t;
    Com<ID3D11ShaderResourceView> v;
    if (check(dev->CreateTexture2D(&d, &s, t.put()), "image")) check(dev->CreateShaderResourceView(t.p, nullptr, v.put()), "image view");
    return v;
}
Target& target(u32 id, u32 width) {
    auto it = g_targets.find(id);
    if (it != g_targets.end() && it->second.width >= width) return it->second;
    Target t;
    t.width = width ? width : 64;
    D3D11_TEXTURE2D_DESC d{t.width * g_scale, kTargetHeight * g_scale, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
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
        D3D11_TEXTURE2D_DESC t{width * g_scale, kTargetHeight * g_scale, 1, 1, DXGI_FORMAT_D32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0};
        Com<ID3D11Texture2D> x;
        check(dev->CreateTexture2D(&t, nullptr, x.put()), "depth");
        check(dev->CreateDepthStencilView(x.p, nullptr, d.view.put()), "depth view");
        ctx->ClearDepthStencilView(d.view.p, D3D11_CLEAR_DEPTH, 0, 0);
    }
    return d.view.p;
}
ID3D11BlendState* blend(const DrawState& s) {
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
        d.Filter = linear ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT;
        d.AddressU = ws ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
        d.AddressV = wt ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
        d.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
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
void show(ID3D11ShaderResourceView* view, float u, float v) {
    if (!swap || !back) return;
    float black[4] = {0, 0, 0, 1};
    ID3D11ShaderResourceView* none[2] = {};
    ctx->PSSetShaderResources(0, 2, none);
    ctx->OMSetRenderTargets(1, &back.p, nullptr);
    ctx->ClearRenderTargetView(back.p, black);
    float w = (float)g_win_w, h = (float)g_win_h;      // the game is always shown as 4:3
    if (w * 3 > h * 4) w = h * 4 / 3; else h = w * 3 / 4;
    D3D11_VIEWPORT vp{(g_win_w - w) / 2, (g_win_h - h) / 2, w, h, 0, 1};
    D3D11_RECT all{0, 0, (LONG)g_win_w, (LONG)g_win_h};
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetScissorRects(1, &all);
    Constants c{};
    c.uv[0] = u; c.uv[1] = v;
    set_constants(c);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(screen_vs.p, nullptr, 0);
    ctx->PSSetShader(screen_ps.p, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &constants.p);
    ctx->PSSetConstantBuffers(0, 1, &constants.p);
    ID3D11SamplerState* s = sampler(false, false, true);
    ctx->PSSetSamplers(0, 1, &s);
    ctx->PSSetShaderResources(0, 1, &view);
    ctx->OMSetBlendState(nullptr, nullptr, ~0u);
    ctx->OMSetDepthStencilState(nullptr, 0);
    ctx->Draw(4, 0);
    ctx->PSSetShaderResources(0, 1, none);
    swap->Present(0, 0);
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
} // namespace

bool render_open(void* window, u32 width, u32 height, u32 scale) {
    g_scale = scale ? scale : 1;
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
        d.Width = g_win_w = width; d.Height = g_win_h = height;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc = {1, 0};
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = 3; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if (!check(fa->CreateSwapChainForHwnd(dev.p, (HWND)window, &d, nullptr, nullptr, swap.put()), "swap chain")) return false;
        fa->MakeWindowAssociation((HWND)window, DXGI_MWA_NO_ALT_ENTER);
        make_back();
    }
    Com<ID3DBlob> a, b, c, d, fx;
    if (!compile("vmain", "vs_5_0", a) || !compile("pmain", "ps_5_0", b) || !compile("svmain", "vs_5_0", c) || !compile("spmain", "ps_5_0", d) || !compile("emain", "ps_5_0", fx)) return false;
    dev->CreateVertexShader(a->GetBufferPointer(), a->GetBufferSize(), nullptr, vs.put());
    dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, ps.put());
    dev->CreateVertexShader(c->GetBufferPointer(), c->GetBufferSize(), nullptr, screen_vs.put());
    dev->CreatePixelShader(d->GetBufferPointer(), d->GetBufferSize(), nullptr, screen_ps.put());
    dev->CreatePixelShader(fx->GetBufferPointer(), fx->GetBufferSize(), nullptr, effect_ps.put());
    D3D11_INPUT_ELEMENT_DESC in[] = {{"P", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                     {"C", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                     {"T", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    if (!check(dev->CreateInputLayout(in, 3, a->GetBufferPointer(), a->GetBufferSize(), layout.put()), "vertex layout")) return false;
    D3D11_BUFFER_DESC v{kVertices * sizeof(Vertex), D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
    D3D11_BUFFER_DESC k{sizeof(Constants), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
    D3D11_RASTERIZER_DESC r{};
    r.FillMode = D3D11_FILL_SOLID; r.CullMode = D3D11_CULL_NONE; r.ScissorEnable = TRUE; r.DepthClipEnable = FALSE;
    return check(dev->CreateBuffer(&v, nullptr, vertices.put()), "vertex buffer") && check(dev->CreateBuffer(&k, nullptr, constants.put()), "constants") &&
           check(dev->CreateRasterizerState(&r, raster.put()), "rasterizer");
}
bool render_ready() { return (bool)dev; }
void render_resize(u32 w, u32 h) {
    if (!swap || !w || !h || (w == g_win_w && h == g_win_h)) return;
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    back = {};
    g_win_w = w; g_win_h = h;
    check(swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0), "window resize");
    make_back();
}
bool render_has_image(u64 key) { auto it = g_images.find(key); if (it == g_images.end()) return false; it->second.used = g_frame; return true; }
void render_add_image(u64 key, u32 w, u32 h, const u32* rgba) { if (dev) g_images[key] = {make_image(w, h, rgba), w, h, g_frame}; }
bool render_has_target(u32 id) { return g_targets.count(id); }

void render_draw(const DrawState& s, const Vertex* v, u32 count) {
    if (!dev || !count) return;
    for (; count > kVertices; v += kVertices / 3 * 3, count -= kVertices / 3 * 3) render_draw(s, v, kVertices / 3 * 3);
    g_draws++;
    Target& t = target(s.target, s.target_width);
    ID3D11ShaderResourceView* views[2] = {};
    ctx->PSSetShaderResources(0, 2, views);
    Constants c{};
    c.screen[0] = 2.0f / t.width; c.screen[1] = 2.0f / kTargetHeight;
    c.uv[0] = c.uv[1] = 1;
    if (s.texturing == Texturing::Image) {
        auto it = g_images.find(s.texture);
        if (it == g_images.end()) return;
        it->second.used = g_frame;
        views[0] = it->second.view.p;
    } else if (s.texturing != Texturing::None) {
        auto it = g_targets.find((u32)s.texture);
        if (it == g_targets.end()) return;
        Target& from = it->second;
        views[0] = from.srv.p;
        if (&from == &t) { ctx->CopyResource(from.copy.p, from.tex.p); views[0] = from.copy_srv.p; }
        c.uv[0] = (float)s.texture_width / from.width; c.uv[1] = (float)s.texture_height / kTargetHeight;
    }
    if (s.dest_alpha_test) { ctx->CopyResource(t.copy.p, t.tex.p); views[1] = t.copy_srv.p; }
    c.alpha_ref = s.alpha_ref; c.alpha0 = s.alpha0; c.alpha1 = s.alpha1; c.premultiply = s.premultiply;
    memcpy(c.fog_color, s.fog_color, sizeof c.fog_color);
    c.constant_factor = s.constant_factor;
    c.texturing = (u32)s.texturing; c.alpha_test = s.alpha_test; c.dest_alpha_test = s.dest_alpha_test;
    c.flags = s.decal | s.texture_alpha << 1 | s.fog << 2 | s.alpha_zero_if_black << 3 | s.premultiply_alpha << 4;
    set_constants(c);

    bool wrap = g_vertex_at + count > kVertices;
    if (wrap) g_vertex_at = 0;
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx->Map(vertices.p, 0, wrap ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE, 0, &m))) return;
    memcpy((Vertex*)m.pData + g_vertex_at, v, count * sizeof(Vertex));
    ctx->Unmap(vertices.p, 0);

    ctx->OMSetRenderTargets(1, &t.rtv.p, depth(s.depth, t.width));
    D3D11_VIEWPORT vp{0, 0, (float)t.width * g_scale, (float)kTargetHeight * g_scale, 0, 1};
    LONG k = (LONG)g_scale;
    D3D11_RECT sc{s.scissor[0] * k, s.scissor[1] * k, s.scissor[2] * k, s.scissor[3] * k};
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetScissorRects(1, &sc);
    ctx->RSSetState(raster.p);
    ctx->OMSetBlendState(blend(s), nullptr, ~0u);
    ctx->OMSetDepthStencilState(depth_state(s), 0);
    UINT stride = sizeof(Vertex), offset = 0;
    ctx->IASetInputLayout(layout.p);
    ctx->IASetVertexBuffers(0, 1, &vertices.p, &stride, &offset);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs.p, nullptr, 0);
    ctx->PSSetShader(ps.p, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &constants.p);
    ctx->PSSetConstantBuffers(0, 1, &constants.p);
    ID3D11SamplerState* sm = sampler(s.wrap_s, s.wrap_t, s.linear);
    ctx->PSSetSamplers(0, 1, &sm);
    ctx->PSSetShaderResources(0, 2, views);
    ctx->Draw(count, g_vertex_at);
    g_vertex_at += count;
}

void render_load_target(u32 id, u32 width, u32 w, u32 h, const u32* rgba, u32 x, u32 y) {
    if (!dev) return;
    u64 key = ~0ull;
    g_images[key] = {make_image(w, h, rgba), w, h, g_frame};
    DrawState s;
    s.target = id; s.target_width = width; s.depth = ~0u; s.depth_write = false;
    s.texturing = Texturing::Image; s.texture = key; s.linear = false; s.decal = s.texture_alpha = true;
    s.wrap_s = s.wrap_t = false;
    s.scissor[2] = (s32)width; s.scissor[3] = kTargetHeight;
    Vertex q[6];
    static const u8 cx[6] = {0, 1, 0, 1, 1, 0}, cy[6] = {0, 0, 1, 0, 1, 1};
    for (int i = 0; i < 6; i++) q[i] = {(float)(x + cx[i] * w), (float)(y + cy[i] * h), 0, {128, 128, 128, 128}, (float)cx[i], (float)cy[i], 1, 1};
    render_draw(s, q, 6);
}
void render_effect(u32 id, Effect e) {
    auto it = g_targets.find(id);
    if (!dev || it == g_targets.end()) return;
    Target& t = it->second;
    ID3D11ShaderResourceView* none[2] = {};
    ctx->PSSetShaderResources(0, 2, none);
    ctx->CopyResource(t.copy.p, t.tex.p);
    ctx->OMSetRenderTargets(1, &t.rtv.p, nullptr);
    D3D11_VIEWPORT vp{0, 0, (float)t.width * g_scale, (float)kTargetHeight * g_scale, 0, 1};
    D3D11_RECT all{0, 0, (LONG)(t.width * g_scale), (LONG)(kTargetHeight * g_scale)};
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
void render_present(u32 id, u32 height) {
    g_frame++;
    if (dev && g_frame % 120 == 0) std::erase_if(g_images, [](auto& i) { return i.second.used + 600 < g_frame; });
    auto it = g_targets.find(id);
    if (it != g_targets.end()) show(it->second.srv.p, 639.0f / it->second.width, (height - 1.0f) / kTargetHeight);
}
void render_present_image(u32 w, u32 h, const u32* rgba) {
    g_frame++;
    if (!dev || !swap) return;
    auto v = make_image(w, h, rgba);
    if (v) show(v.p, 1, 1);
}
bool render_write_png(const char* path, u32 w, u32 h, const u32* rgba) {
    std::vector<u8> rgb(w * h * 3);
    for (u32 i = 0; i < w * h; i++) memcpy(&rgb[i * 3], &rgba[i], 3);
    return write_png(path, w, h, rgb);
}
bool render_save(u32 id, u32 height, const char* png) {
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
    u32 w = d.Width, h = height * g_scale;
    std::vector<u8> rgb(w * h * 3);
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) memcpy(&rgb[(y * w + x) * 3], (u8*)m.pData + y * m.RowPitch + x * 4, 3);
    ctx->Unmap(t.p, 0);
    return write_png(png, w, h, rgb);
}
