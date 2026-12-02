#include <dolphin/gx.h>

#include "gx/command_processor.hpp"
#include "gx/fifo.hpp"
#include "gx/gx.hpp"

#include <array>
#include <cstdio>

namespace {
FILE* output = nullptr;
unsigned draws = 0;
bool saved = false;

bool capture(uint8_t primitive, uint8_t format, uint16_t count,
             const uint8_t* data, uint32_t size) noexcept {
    ++draws;
    // Consume every draw in this probe: no WebGPU frame has been started.
    if (draws != 1 || primitive != GX_TRIANGLES || format != GX_VTXFMT0 || count != 3 || size != 48) {
        return true;
    }
    // GXP1 = one direct GX triangle; five BE CP registers and 48 FIFO bytes.
    const auto& state = aurora::gx::g_gxState;
    const std::array<unsigned, 5> registers{0x50, 0x60, 0x70, 0x80, 0x90};
    for (auto reg : registers) {
        if (!state.cpRegValid.test(reg)) {
            return true;
        }
    }
    if (std::fwrite("GXP1", 1, 4, output) != 4) {
        return true;
    }
    for (auto reg : registers) {
        const auto word = state.cpRegCache[reg];
        const std::array<uint8_t, 4> bytes{static_cast<uint8_t>(word >> 24), static_cast<uint8_t>(word >> 16),
                                           static_cast<uint8_t>(word >> 8), static_cast<uint8_t>(word)};
        if (std::fwrite(bytes.data(), 1, bytes.size(), output) != bytes.size()) {
            return true;
        }
    }
    saved = std::fwrite(data, 1, size, output) == size;
    return true;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2 || !(output = std::fopen(argv[1], "wb"))) {
        std::fprintf(stderr, "usage: dusk-gx-probe-capture OUTPUT.gxp\n");
        return 1;
    }
    namespace fifo = aurora::gx::fifo;
    GXInit(nullptr, 0);
    fifo::clear_buffer();
    aurora::gx::g_gxState = aurora::gx::GXState{};
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    float modelView[3][4]{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    float projection[4][4]{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    GXLoadPosMtxImm(modelView, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXSetProjection(projection, GX_ORTHOGRAPHIC);

    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GXPosition3f32(-0.75f, -0.75f, 0.0f);
    GXColor4u8(230, 80, 30, 255);
    GXPosition3f32(0.75f, -0.75f, 0.0f);
    GXColor4u8(230, 80, 30, 255);
    GXPosition3f32(0.0f, 0.75f, 0.0f);
    GXColor4u8(230, 80, 30, 255);
    GXEnd();

    fifo::set_direct_draw_probe(capture);
    const auto result = fifo::process(fifo::get_buffer_data(), fifo::get_buffer_size());
    fifo::set_direct_draw_probe(nullptr);
    const bool complete = result.bytesProcessed == fifo::get_buffer_size();
    fifo::shutdown();
    const auto closeResult = std::fclose(output);
    if (!saved || !complete || draws != 1 || closeResult != 0) {
        std::fprintf(stderr, "failed to capture exactly one direct GX triangle (%u draws)\n", draws);
        return 1;
    }
    std::puts("Captured one GXBegin/GXEnd triangle from the Aurora command processor");
}
