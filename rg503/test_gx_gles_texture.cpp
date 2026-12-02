#include "gx_gles_texture.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace {
int failures = 0;
void check(bool pass, const char* name) {
    if (!pass) {
        std::fprintf(stderr, "FAIL: %s\n", name);
        ++failures;
    }
}
}

int main() {
    using dusk::rg503::decode_texture;
    using Pixel = std::array<std::uint8_t, 4>;
    // Odd-sized 9x5 I4 image uses two padded tiles. The next mip is 4x2
    // and uses one tile; each level must start after the previous padding.
    std::array<std::uint8_t, 96> i4{};
    std::fill_n(i4.begin(), 32, 0x11);
    std::fill_n(i4.begin() + 32, 32, 0x99);
    std::fill_n(i4.begin() + 64, 32, 0xff);
    const auto mips = decode_texture(GX_TF_I4, 9, 5, 2, i4.data(), i4.size());
    check(mips && mips->size() == 212 && (*mips)[3] == 0x11 && (*mips)[35] == 0x99 &&
              (*mips)[180] == 0xff && (*mips)[211] == 0xff,
          "I4 mip packing, odd edges and intensity alpha");
    check(!decode_texture(GX_TF_I4, 9, 5, 2, i4.data(), i4.size() - 1), "truncated second mip");
    check(!decode_texture(GX_TF_I4, 1, 1, 2, i4.data(), i4.size()), "mips beyond 1x1");
    check(!decode_texture(GX_TF_I4, 1, 1, ~0u, i4.data(), i4.size()), "excessive mip count");
    check(!decode_texture(GX_TF_I4, 1025, 1, 1, i4.data(), i4.size()), "invalid GX dimensions");
    check(!decode_texture(GX_TF_C4, 1, 1, 1, i4.data(), i4.size()), "leave indexed textures with Aurora");
    check(!decode_texture(GX_TF_IA8, 1, 1, 1, i4.data(), i4.size()), "leave IA8 with Aurora");

    const auto checkPixel = [](unsigned format, const auto& tile, Pixel want, const char* label) {
        const auto pixels = decode_texture(format, 1, 1, 1, tile.data(), tile.size());
        check(pixels && pixels->size() == want.size() && std::equal(want.begin(), want.end(), pixels->begin()), label);
    };
    const std::array<std::uint8_t, 32> i8{0x5c};
    checkPixel(GX_TF_I8, i8, {0x5c, 0x5c, 0x5c, 0x5c}, "I8 intensity alpha");
    const std::array<std::uint8_t, 32> ia4{0xb3};
    checkPixel(GX_TF_IA4, ia4, {0x33, 0x33, 0x33, 0xbb}, "IA4");
    const std::array<std::uint8_t, 32> rgb565{0xf8, 0x00};
    checkPixel(GX_TF_RGB565, rgb565, {255, 0, 0, 255}, "RGB565");
    const std::array<std::uint8_t, 32> rgb5a3{0x71, 0x23};
    checkPixel(GX_TF_RGB5A3, rgb5a3, {0x11, 0x22, 0x33, 255}, "RGB5A3");
    const std::array<std::uint8_t, 32> cmpr{0x00, 0x00, 0xff, 0xff, 0xc0};
    checkPixel(GX_TF_CMPR, cmpr, {127, 127, 127, 0}, "CMPR transparent midpoint");
    std::array<std::uint8_t, 64> rgba8{127, 20};
    rgba8[32] = 30;
    rgba8[33] = 40;
    checkPixel(GX_TF_RGBA8, rgba8, {20, 30, 40, 127}, "RGBA8 split planes");
    if (!failures) {
        std::puts("GX-GLES texture adapter: all checks passed");
    }
    return failures ? 1 : 0;
}
