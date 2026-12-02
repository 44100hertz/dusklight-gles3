#pragma once

#include <dolphin/gx/GXEnum.h>
#include <tex_decode/tex_decode.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace dusk::rg503 {

// Produce exactly the tightly packed mip chain Aurora's RGBA8 upload expects.
// Paletted formats (including dynamic EFB palettes) and PC formats stay with Aurora.
inline std::optional<std::vector<std::uint8_t>> decode_texture(
    std::uint32_t format, unsigned width, unsigned height, unsigned mips,
    const std::uint8_t* data, std::size_t size) {
    namespace tex = ::gx::tex_decode;
    using tex::Format;
    Format f;
    switch (format) {
    case GX_TF_I4: f = Format::I4; break;
    case GX_TF_I8: f = Format::I8; break;
    case GX_TF_IA4: f = Format::IA4; break;
    case GX_TF_RGB565: f = Format::RGB565; break;
    case GX_TF_RGB5A3: f = Format::RGB5A3; break;
    case GX_TF_RGBA8: f = Format::RGBA8; break;
    case GX_TF_CMPR: f = Format::CMPR; break;
    // Keep Aurora's IA8 byte interpretation until it can be checked against
    // real game textures. It differs from gx_gles's interpretation.
    default: return std::nullopt;
    }

    // GX texture dimensions are at most 1024x1024. Check the complete source
    // chain before allocating any output (mips past 1x1 are not valid here).
    if (!data || !width || !height || width > 1024 || height > 1024 || !mips) {
        return std::nullopt;
    }
    unsigned maxMips = 1;
    for (unsigned extent = width > height ? width : height; extent > 1; extent >>= 1) {
        ++maxMips;
    }
    if (mips > maxMips) return std::nullopt;
    const auto levels = tex::GetMipLevels(f, width, height, mips);
    if (levels.size() != mips) {
        return std::nullopt;
    }
    std::size_t sourceOffset = 0;
    std::size_t outputSize = 0;
    for (const auto& level : levels) {
        if (level.byte_size > size - sourceOffset) {
            return std::nullopt;
        }
        sourceOffset += level.byte_size;
        outputSize += static_cast<std::size_t>(level.width) * level.height * 4;
    }

    std::vector<std::uint8_t> pixels;
    pixels.reserve(outputSize);
    sourceOffset = 0;
    tex::Image image;
    for (const auto& level : levels) {
        if (!tex::Decode(f, level.width, level.height, data + sourceOffset, level.byte_size, image)) {
            return std::nullopt;
        }
        if (f == Format::I4 || f == Format::I8) {
            // Aurora's GX intensity textures provide intensity in alpha too.
            for (std::size_t i = 0; i < image.rgba.size(); i += 4) {
                image.rgba[i + 3] = image.rgba[i];
            }
        }
        pixels.insert(pixels.end(), image.rgba.begin(), image.rgba.end());
        sourceOffset += level.byte_size;
    }
    return pixels;
}

} // namespace dusk::rg503
