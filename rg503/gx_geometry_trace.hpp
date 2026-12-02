#pragma once

#include <dl_reader/dl_reader.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>

// Included from Aurora's command processor, after gx.hpp. This is an opt-in
// diagnostic observer: it never intercepts a game draw or changes GX state.
namespace dusk::rg503 {
namespace geometry_trace {
using namespace ::gx::vtx;

inline u32 int_component(const u8* p, unsigned size, bool littleEndian) noexcept {
    u32 value = 0;
    for (unsigned i = 0; i < size; ++i) {
        value = (value << 8) | p[littleEndian ? size - i - 1 : i];
    }
    return value;
}

inline bool project(const aurora::gx::GXState& state, const AttributeLayout& attr,
                    const u8* vertex, std::array<float, 3>& ndc) noexcept {
    const auto componentBytes = componentSize(attr.type);
    if (!componentBytes || componentBytes > 4 || attr.components > 3 ||
        attr.descriptor == Descriptor::None) return false;
    const u8* position = vertex + attr.offset;
    bool littleEndian = false;
    if (attr.descriptor != Descriptor::Direct) {
        const auto& array = state.arrays[GX_VA_POS];
        const auto index = int_component(position, attr.descriptor == Descriptor::Index8 ? 1 : 2, false);
        const auto offset = static_cast<std::size_t>(index) * array.stride;
        if (!array.data || offset > array.size || componentBytes * attr.components > array.size - offset) {
            return false;
        }
        position = static_cast<const u8*>(array.data) + offset;
        littleEndian = array.le;
    }
    std::array<float, 4> pos{0, 0, 0, 1};
    for (unsigned i = 0; i < attr.components; ++i) {
        const auto value = int_component(position + i * componentBytes, componentBytes, littleEndian);
        float decoded;
        switch (attr.type) {
        case ComponentType::U8: case ComponentType::U16: decoded = static_cast<float>(value); break;
        case ComponentType::S8: decoded = static_cast<float>(std::bit_cast<s8>(static_cast<u8>(value))); break;
        case ComponentType::S16: decoded = static_cast<float>(std::bit_cast<s16>(static_cast<u16>(value))); break;
        case ComponentType::F32: pos[i] = std::bit_cast<float>(value); continue;
        default: return false;
        }
        pos[i] = std::ldexp(decoded, -static_cast<int>(attr.fractionalBits));
    }
    if (state.currentPnMtx >= state.pnMtx.size()) return false;
    const auto& mv = state.pnMtx[state.currentPnMtx].pos;
    const auto dot = [](const auto& row, const auto& vector) {
        return row[0] * vector[0] + row[1] * vector[1] + row[2] * vector[2] + row[3] * vector[3];
    };
    const std::array<float, 4> view{dot(mv.m0, pos), dot(mv.m1, pos), dot(mv.m2, pos), 1};
    const float w = dot(state.proj.m3, view);
    if (!(w > 0.0f) || !std::isfinite(w)) return false;
    ndc = {dot(state.proj.m0, view) / w, dot(state.proj.m1, view) / w, 0.0f};
    // This preview omits depth and clipping. Pick a fully visible triangle.
    return std::isfinite(ndc[0]) && std::isfinite(ndc[1]) && std::abs(ndc[0]) <= 1 && std::abs(ndc[1]) <= 1;
}

inline bool save(const char* path, const std::array<std::array<float, 3>, 3>& triangle) noexcept {
    auto* file = std::fopen(path, "wb");
    if (!file) return false;
    std::array<u8, 72> bytes{'G', 'X', 'P', '2'};
    std::size_t cursor = 4;
    const auto append = [&](u32 word) {
        for (int shift = 24; shift >= 0; shift -= 8) bytes[cursor++] = static_cast<u8>(word >> shift);
    };
    // Canonical XYZ F32 + RGBA8. Geometry is real; preview color is fixed.
    for (const auto word : {0x2200u, 0u, 0x40016009u, 0x80000000u, 0u}) append(word);
    for (const auto& point : triangle) {
        for (float component : point) append(std::bit_cast<u32>(component));
        append(0xE6501EFFu);
    }
    const auto written = std::fwrite(bytes.data(), 1, bytes.size(), file);
    const auto closeResult = std::fclose(file);
    return written == bytes.size() && closeResult == 0;
}
} // namespace geometry_trace

inline void trace_geometry(const aurora::gx::GXState& state, GXPrimitive primitive, GXVtxFmt fmt,
                           u16 count, const u8* bytes, u32 size) {
    using namespace geometry_trace;
    static const char* const path = std::getenv("DUSK_GX_GEOMETRY_TRACE");
    static bool attempted = false; // Owned by Aurora's single FIFO consumer.
    if (!path || !*path || attempted || count < 3 ||
        (primitive != GX_TRIANGLES && primitive != GX_QUADS && primitive != GX_TRIANGLESTRIP && primitive != GX_TRIANGLEFAN)) {
        return;
    }
    if (primitive == GX_QUADS && count < 4) return;
    const auto i = static_cast<unsigned>(fmt);
    if (i >= 8) return;
    if (!state.cpRegValid.test(0x50) || !state.cpRegValid.test(0x60) || !state.cpRegValid.test(0x70 + i) ||
        !state.cpRegValid.test(0x80 + i) || !state.cpRegValid.test(0x90 + i)) return;
    const auto& cp = state.cpRegCache;
    const auto format = decode({cp[0x50], cp[0x60]}, {{cp[0x70 + i], cp[0x80 + i], cp[0x90 + i]}});
    if (format.format.descriptors[static_cast<unsigned>(Attribute::PositionMatrixIndex)] != Descriptor::None) return;
    const auto layout = decode(format.format);
    if (!bytes || static_cast<std::size_t>(layout.stride) * count != size) return;
    const auto pos = std::find_if(layout.attributes.begin(), layout.attributes.end(), [](const auto& attr) {
        return attr.attribute == Attribute::Position;
    });
    if (pos == layout.attributes.end() || (pos->components != 2 && pos->components != 3)) return;
    std::array<std::array<float, 3>, 3> triangle{};
    for (std::size_t v = 0; v < triangle.size(); ++v) {
        if (!project(state, *pos, bytes + v * layout.stride, triangle[v])) return;
    }
    const auto& [a, b, c] = triangle;
    const float area2 = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    if (std::abs(area2) < 0.08f || std::abs(area2) >= 4.0f) return;
    attempted = true;
    if (save(path, triangle)) {
        std::fprintf(stderr, "GX geometry trace: captured draw primitive=%u VAT=%u vertices=%u to %s\n",
                     static_cast<unsigned>(primitive), i, static_cast<unsigned>(count), path);
    } else {
        std::fprintf(stderr, "GX geometry trace: could not write %s\n", path);
    }
}
} // namespace dusk::rg503
