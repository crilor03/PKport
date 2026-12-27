#include "image.h"

#include <cstdio>
#include <cstring>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

namespace pk {
namespace {
IWICImagingFactory* factory() {                 // one per thread, as COM is
    static thread_local IWICImagingFactory* f = [] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IWICImagingFactory* x = nullptr;
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&x));
        return x;
    }();
    return f;
}
template <class T> struct Ref { T* p = nullptr; ~Ref() { if (p) p->Release(); } T* operator->() { return p; } };
}
bool load_image(const std::filesystem::path& path, uint32_t& w, uint32_t& h, std::vector<uint32_t>& rgba) {
    Ref<IWICBitmapDecoder> d; Ref<IWICBitmapFrameDecode> frame; Ref<IWICFormatConverter> c;
    if (!factory() || FAILED(factory()->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d.p)) || FAILED(d->GetFrame(0, &frame.p)) ||
        FAILED(factory()->CreateFormatConverter(&c.p)) || FAILED(c->Initialize(frame.p, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(c->GetSize(&w, &h)) || !w || !h || w > 8192 || h > 8192) return false;
    rgba.resize((size_t)w * h);
    return SUCCEEDED(c->CopyPixels(nullptr, w * 4, (UINT)rgba.size() * 4, (BYTE*)rgba.data()));
}
bool save_image(const std::filesystem::path& path, uint32_t w, uint32_t h, const uint32_t* rgba) {
    std::vector<uint32_t> bgra(rgba, rgba + (size_t)w * h);
    for (uint32_t& v : bgra) v = (v & 0xff00ff00u) | (v & 0xff) << 16 | (v >> 16 & 0xff);
    Ref<IWICStream> s; Ref<IWICBitmapEncoder> enc; Ref<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    return factory() && SUCCEEDED(factory()->CreateStream(&s.p)) && SUCCEEDED(s->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
           SUCCEEDED(factory()->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc.p)) && SUCCEEDED(enc->Initialize(s.p, WICBitmapEncoderNoCache)) &&
           SUCCEEDED(enc->CreateNewFrame(&frame.p, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(w, h)) &&
           SUCCEEDED(frame->SetPixelFormat(&format)) && SUCCEEDED(frame->WritePixels(h, w * 4, w * h * 4, (BYTE*)bgra.data())) && SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
}

bool load_wav(const std::filesystem::path& path, uint32_t& rate, std::vector<int16_t>& stereo) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    unsigned char h[12], c[8];
    uint16_t kind = 0, channels = 0, bits = 0;
    bool ok = false;
    if (fread(h, 1, 12, f) == 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) while (fread(c, 1, 8, f) == 8) {
        uint32_t n; memcpy(&n, c + 4, 4);
        if (!memcmp(c, "fmt ", 4) && n >= 16) {
            unsigned char d[16];
            if (fread(d, 1, 16, f) != 16) break;
            memcpy(&kind, d, 2); memcpy(&channels, d + 2, 2); memcpy(&rate, d + 4, 4); memcpy(&bits, d + 14, 2);
            n -= 16;
        } else if (!memcmp(c, "data", 4)) {
            if ((kind != 1 && kind != 0xfffe) || channels < 1 || channels > 2 || (bits != 8 && bits != 16) || rate < 4000 || rate > 192000 || n > 512u << 20) break;
            std::vector<unsigned char> d(n);
            d.resize(fread(d.data(), 1, n, f));
            const size_t unit = channels * bits / 8u, frames = d.size() / unit;
            stereo.resize(frames * 2);
            for (size_t i = 0; i < frames; i++) for (int k = 0; k < 2; k++) {
                const unsigned char* p = &d[i * unit + (channels == 2 ? (size_t)k : 0) * (bits / 8u)];
                int16_t v;
                if (bits == 16) memcpy(&v, p, 2); else v = (int16_t)((p[0] - 128) * 256);
                stereo[i * 2 + (size_t)k] = v;
            }
            ok = frames > 0;
            break;
        }
        if (_fseeki64(f, n + (n & 1), SEEK_CUR)) break;
    }
    fclose(f);
    return ok;
}
bool save_wav(const std::filesystem::path& path, uint32_t rate, const int16_t* stereo, size_t frames) {
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    uint32_t data = (uint32_t)frames * 4, riff = data + 36, sixteen = 16, bytes = rate * 4;
    uint16_t v[4] = {1, 2, 4, 16};
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sixteen, 4, 1, f);
    fwrite(v, 2, 2, f); fwrite(&rate, 4, 1, f); fwrite(&bytes, 4, 1, f); fwrite(v + 2, 2, 2, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    bool ok = fwrite(stereo, 4, frames, f) == frames;
    return !fclose(f) && ok;
}
} // namespace pk