// Small MPEG-2 video decoder covering what the game's videos use: progressive
// frames, 4:2:0, frame prediction. Written for this project from the standard.
#pragma once
#include "guest.h"

#include <vector>

class Mpeg2 {
public:
    struct Picture { std::vector<u8> y, cb, cr; };
    u32 width = 0, height = 0;          // rounded up to whole macroblocks
    u32 shown_width = 0, shown_height = 0;
    u32 errors = 0, pictures = 0;

    void feed(const u8* data, size_t size) { in_.insert(in_.end(), data, data + size); }
    void finish() { ended_ = true; }
    // Next picture in display order, or null when more data is needed (or none is left).
    const Picture* next();
    static void to_rgba(const Picture& p, u32 stride, u32 w, u32 h, u32* out);

private:
    std::vector<u8> in_;
    size_t at_ = 0;
    bool ended_ = false, have_ref_ = false, flushed_ = false;
    Picture pic_[3];
    int older_ = 0, newer_ = 1;         // reference pictures; the remaining one is for B pictures
    u8 intra_[64], inter_[64];
    int type_ = 0, fcode_[2][2]{}, dc_precision_ = 0;
    bool intra_vlc_ = false, alternate_ = false, nonlinear_ = false, supported_ = true;

    struct Bits;
    size_t unit_end(size_t from) const;
    void sequence(Bits& b);
    void extension(Bits& b);
    void slice(Bits& b, u32 row, Picture& out);
    void block(Bits& b, int i, bool intra, int scale, int* dc, s16* out);
    void predict(const Picture& ref, Picture& out, u32 mx, u32 my, const int* mv, bool average);
};
