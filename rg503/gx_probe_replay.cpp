#include <dl_reader/dl_reader.h>
#include <integration/e2e.h>
#include <test_harness/test_harness.h>

#ifdef DUSK_GX_PROBE_SDL
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using gx::vtx::Attribute;
using gx::vtx::ComponentType;
using gx::vtx::Descriptor;
constexpr int width = 64;
constexpr int height = 64;

std::uint32_t read_be32(const std::uint8_t* p) {
    return (std::uint32_t{p[0]} << 24) | (std::uint32_t{p[1]} << 16) |
           (std::uint32_t{p[2]} << 8) | p[3];
}

struct Triangle {
    gx::vtx::VertexFormat format;
    std::array<std::uint8_t, 48> vertices;
    bool geometryPreview = false;
};

Triangle read_triangle(const char* path) {
    std::array<std::uint8_t, 72> bytes{};
    std::ifstream input(path, std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) ||
        input.peek() != std::char_traits<char>::eof()) {
        throw std::runtime_error("expected one complete GX probe capture");
    }
    const bool geometryPreview = std::memcmp(bytes.data(), "GXP2", 4) == 0;
    if (!geometryPreview && std::memcmp(bytes.data(), "GXP1", 4) != 0) {
        throw std::runtime_error("unknown GX probe capture format");
    }
    const gx::dl::CpVertexFormat cp{read_be32(bytes.data() + 4), read_be32(bytes.data() + 8),
        {read_be32(bytes.data() + 12), read_be32(bytes.data() + 16), read_be32(bytes.data() + 20)}};
    Triangle triangle{};
    triangle.geometryPreview = geometryPreview;
    if (!gx::dl::vertexFormatFromCp(cp, triangle.format)) {
        throw std::runtime_error("invalid CP vertex format");
    }
    const auto layout = gx::vtx::decode(triangle.format);
    if (layout.stride != 16 || layout.attributes.size() != 2) {
        throw std::runtime_error("only direct XYZ f32 / RGBA8 is supported");
    }
    const auto& pos = layout.attributes[0];
    const auto& color = layout.attributes[1];
    if (pos.attribute != Attribute::Position || pos.descriptor != Descriptor::Direct ||
        pos.offset != 0 || pos.size != 12 || pos.type != ComponentType::F32 ||
        color.attribute != Attribute::Color0 || color.descriptor != Descriptor::Direct ||
        color.offset != 12 || color.size != 4 || color.type != ComponentType::RGBA8 || !color.normalized) {
        throw std::runtime_error("unexpected vertex layout for GXP1 probe");
    }
    static_assert(sizeof(float) == sizeof(std::uint32_t));
    std::copy_n(bytes.begin() + 24, triangle.vertices.size(), triangle.vertices.begin());
    // GX writes position components big endian. The color is already four
    // separate bytes in RGBA order; do not swap it as a word.
    for (std::size_t vertex = 0; vertex < 3; ++vertex) {
        for (std::size_t component = 0; component < 3; ++component) {
            auto* out = triangle.vertices.data() + vertex * layout.stride + component * sizeof(float);
            const auto word = read_be32(out);
            float value;
            std::memcpy(&value, &word, sizeof(value));
            if (!std::isfinite(value)) {
                throw std::runtime_error("non-finite vertex coordinate");
            }
            std::memcpy(out, &value, sizeof(value));
        }
    }
    return triangle;
}

void render_triangle(const Triangle& triangle) {
    const auto layout = gx::vtx::decode(triangle.format);
    const auto locations = gx::vtx::attributeLocations(triangle.format);
    auto tev = gx::integration::makeTevState(gx::integration::E2ECase::Raster);
    tev.texCoordCount = 0;
    const auto sources = gx::integration::build(triangle.format, gx::vtx::XFState{}, tev);
    const auto program = gx::test_harness::compile_and_link(sources.vertex, sources.fragment);
    GLuint vao = 0, vbo = 0;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, triangle.vertices.size(), triangle.vertices.data(), GL_STATIC_DRAW);
    for (const auto& attrib : layout.attributes) {
        const auto location = std::find_if(locations.begin(), locations.end(), [&](const auto& entry) {
            return entry.attribute == attrib.attribute && entry.componentPart == attrib.componentPart;
        });
        if (location == locations.end() || location->location < 0) {
            throw std::runtime_error("shader has no location for vertex attribute");
        }
        const bool position = attrib.attribute == Attribute::Position;
        glEnableVertexAttribArray(location->location);
        glVertexAttribPointer(location->location, position ? 3 : 4, position ? GL_FLOAT : GL_UNSIGNED_BYTE,
                              attrib.normalized ? GL_TRUE : GL_FALSE, static_cast<GLsizei>(layout.stride),
                              reinterpret_cast<const void*>(attrib.offset));
    }
    glDisable(GL_BLEND);
    glDisable(GL_DITHER);
    glDisable(GL_DEPTH_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(program);
    constexpr std::array<GLfloat, 16> identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    glUniformMatrix4fv(glGetUniformLocation(program, "u_modelViewProjection"), 1, GL_FALSE, identity.data());
    glDrawArrays(GL_TRIANGLES, 0, 3);
    const auto error = glGetError();
    glBindVertexArray(0);
    glUseProgram(0);
    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(program);
    if (error != GL_NO_ERROR) {
        throw std::runtime_error("GLES draw failed: error " + std::to_string(error));
    }
}

void verify(const std::vector<std::uint8_t>& pixels) {
    const auto check = [&](int x, int y, std::array<int, 4> expected) {
        const auto offset = (y * width + x) * 4;
        for (int c = 0; c < 4; ++c) {
            if (std::abs(pixels[offset + c] - expected[c]) > 1) {
                throw std::runtime_error("pixel mismatch at " + std::to_string(x) + "," + std::to_string(y) +
                    " channel " + std::to_string(c) + ": got " + std::to_string(pixels[offset + c]));
            }
        }
    };
    check(32, 32, {230, 80, 30, 255});
    check(16, 16, {230, 80, 30, 255});
    check(0, 0, {0, 0, 0, 0});
    check(10, 50, {0, 0, 0, 0});
}
void render_and_verify(const Triangle& triangle, const gx::test_harness::OffscreenFramebuffer& target) {
    target.bind();
    render_triangle(triangle);
    const auto pixels = target.read_pixels();
    const auto* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    if (!triangle.geometryPreview) {
        verify(pixels);
        std::cout << "Aurora GX FIFO -> gx-gles VAO/TEV -> GLES FBO: 4 pixel checks passed ("
                  << renderer << ")\n";
        return;
    }
    std::size_t colored = 0;
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        if (pixels[i] >= 229 && pixels[i] <= 231 && pixels[i + 1] >= 79 && pixels[i + 1] <= 81 &&
            pixels[i + 2] >= 29 && pixels[i + 2] <= 31 && pixels[i + 3] == 255) {
            ++colored;
        }
    }
    if (colored < 25 || colored >= width * height) {
        throw std::runtime_error("geometry preview has unexpected coverage");
    }
    std::cout << "GX geometry preview (fixed color, not game materials): " << colored
              << " covered pixels (" << renderer << ")\n";
}

#ifdef DUSK_GX_PROBE_SDL
struct Window {
    SDL_Window* handle = nullptr;
    SDL_GLContext context = nullptr;
    ~Window() {
        if (context) SDL_GL_DestroyContext(context);
        if (handle) SDL_DestroyWindow(handle);
        SDL_Quit();
    }
};

void present(const Triangle& triangle) {
    Window window;
    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES) ||
        !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) ||
        !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2)) {
        throw std::runtime_error(SDL_GetError());
    }
    window.handle = SDL_CreateWindow("Dusklight GX-GLES FIFO probe", 640, 480, SDL_WINDOW_OPENGL);
    if (!window.handle || !(window.context = SDL_GL_CreateContext(window.handle))) {
        throw std::runtime_error(SDL_GetError());
    }
    gx::test_harness::OffscreenFramebuffer target(width, height);
    render_and_verify(triangle, target);
    const auto end = SDL_GetTicks() + 4000;
    bool quit = false;
    unsigned presented = 0;
    while (!quit && SDL_GetTicks() < end) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_KEY_DOWN) quit = true;
        }
        if (quit) break;
        int w, h;
        if (!SDL_GetWindowSizeInPixels(window.handle, &w, &h)) {
            throw std::runtime_error(SDL_GetError());
        }
        if (w > 0 && h > 0) {
            target.bind();
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            glBlitFramebuffer(0, 0, width, height, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            const auto error = glGetError();
            if (error != GL_NO_ERROR) {
                throw std::runtime_error("GLES blit failed: error " + std::to_string(error));
            }
            if (!SDL_GL_SwapWindow(window.handle)) {
                throw std::runtime_error(SDL_GetError());
            }
            ++presented;
        }
        SDL_Delay(16);
    }
    if (!presented) throw std::runtime_error("no frames presented");
    std::cout << "Presented " << presented << " frames through SDL " << SDL_GetCurrentVideoDriver() << '\n';
}
#endif
} // namespace

int main(int argc, char** argv) {
    if (argc != 2 && (argc != 3 || std::strcmp(argv[2], "--window") != 0)) {
        std::cerr << "usage: dusk-gx-probe-replay CAPTURE.gxp [--window]\n";
        return 1;
    }
    try {
        const auto triangle = read_triangle(argv[1]);
        if (argc == 3) {
#ifdef DUSK_GX_PROBE_SDL
            present(triangle);
#else
            throw std::runtime_error("window output requires a build with SDL3");
#endif
        } else {
            gx::test_harness::Context context;
            gx::test_harness::OffscreenFramebuffer target(width, height);
            render_and_verify(triangle, target);
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
