# RG503 / ROCKNIX bring-up

This branch has an **experimental texture-decoding adapter** and a standalone
GX FIFO → GLES draw probe, not a playable native GLES backend. Enable the
adapter when configuring Dusklight with an absolute path
passed as `-DDUSK_GX_GLES_SOURCE_DIR=/path/to/gx-gles`. Leaving the option empty
retains the stock build. The conversion hook is in the Aurora submodule at
`extern/aurora/lib/gfx/texture_convert.cpp`; keep that change with the parent
CMake and adapter changes.

The adapter handles GX I4, I8, IA4, RGB565, RGB5A3, RGBA8, and CMPR. Aurora
still handles IA8, palettes, and PC formats. The adapter preserves Aurora's
intensity-as-alpha behavior for I4/I8 and returns tightly packed RGBA8 mips.
WebGPU still owns texture upload, drawing, and presentation.

## Standalone adapter test

From the workspace containing both repositories:

```sh
cmake --build gx-gles/build --target gx_gles
c++ -std=c++17 -I dusklight/extern/aurora/include -I gx-gles/src \
    dusklight/rg503/test_gx_gles_texture.cpp gx-gles/build/libgx_gles.a \
    -o /tmp/test-gx-gles-texture
/tmp/test-gx-gles-texture
```

For ROCKNIX 20250517 on the RG503, the equivalent standalone test built with
`zig c++ -target aarch64-linux-gnu.2.40 -mcpu=cortex_a55` and the corresponding
AArch64 fork library in `gx-gles/rocknix-build/libgx_gles.a`.

## Device findings and next rendering milestone

- The fork's bump, lighting, and textured end-to-end tests passed on the
  ROCKNIX Mali-G52 GLES driver. These are fork tests, not game footage.
- The stock Dusklight v2.0.3 arm64 AppImage extracted and ran. With
  `--backend opengles`, Dawn could create the Wayland surface and identify the
  Mali-G52 but could not create the device (`maxStorageBuffersInVertexStage`:
  requested 2, supported 0). Aurora uses both bindings to fetch draw data,
  so asking for a lower limit alone is not a fix. Vulkan reported no driver;
  the Null backend can start the process but cannot render the game.
- The supplied `GZ2E01` ISO matches Dusklight's XXH3-128 disc catalog. The
  copy on the handheld also matches the local SHA-1.

## Full game: RG503 ARM64 OpenGLES build

Aurora packs each raw vertex or GX attribute-array word into an `R32Uint` 2D
texture (`1024` words wide) when its Dawn OpenGLES adapter reports fewer than
two vertex storage buffers, and uses CPU-backed staging buffers (`WriteBuffer` /
`WriteTexture`) to avoid flushing 63 MiB of `glMapBufferRange`/`glUnmapBuffer`
memory per frame. To work around a Mali-G52 (`libmali g13p0`) slot-1
`DATA_INVALID_FAULT` driver bug on consecutive draws reusing the same GX
pipeline (and large single-pass J2D batches), Aurora inserts a zero-write
dummy-texture barrier draw between consecutive same-pipeline GX draws and caps
single render passes at 128 draws.

Wayland presentation uses double-buffered zero-copy `EGLImage` textures shared
between SDL3's Wayland GLES3 context and Dawn via
`dawn::native::opengl::WrapExternalEGLImage` (with automatic fallback to CPU
readback if `EGLImage` setup fails), since this Dawn version's `SwapChainEGL`
only accepts 32-bit X11 window handles. Set `AURORA_FORCE_GX_TEXTURE_FETCH=1`
to test texture fetch on another backend, or `AURORA_LOG_FPS=1` to log 5-second
frame-timing summaries.

From the directory containing both `dusklight/` and `gx-gles/`:

```sh
podman build -t dusklight-arm64 -f dusklight/rg503/Containerfile dusklight/rg503
podman run --rm -v "$PWD:/workspace" dusklight-arm64 sh -ec '
  cmake -S dusklight -B build-arm64 -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=/workspace/dusklight/rg503/debian-arm64-toolchain.cmake \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" \
    -DDUSK_GX_GLES_SOURCE_DIR=/workspace/gx-gles -DDUSK_ENABLE_CODE_MODS=OFF \
    -DDUSK_RG503_LOW_MEMORY=ON \
    -DAURORA_ENABLE_TESTS=OFF -DAURORA_DAWN_PROVIDER=package \
    -DAURORA_NOD_PROVIDER=package -DAURORA_SDL3_PROVIDER=vendor \
    -DAURORA_SDL3_LINKAGE=static -DSDL_WAYLAND=ON -DSDL_WAYLAND_SHARED=ON \
    -DSDL_X11=OFF -DSDL_TEST_LIBRARY=OFF
  cmake --build build-arm64 --target dusklight -j8
'
```

Use vendored SDL3: Debian trixie's SDL3 3.2 lacks APIs required by Aurora.
Inspect the target binary with `readelf -d` and `readelf --version-info` before
transferring it and the generated `res/` directory. The installed ROCKNIX
release must provide compatible runtime libraries; do not copy host GPU
libraries onto it. Copy `rg503/run-compat.sh` next to the binary and `res/`, then
run it from a terminal on the target with the path to the ISO:

```sh
./run-compat.sh /path/to/twilight-princess.iso
```

The launcher keeps the shader cache separate from stock Dusklight. For a boot
smoke test that skips the first-run preset dialog, add
`--cvar backend.wasPresetChosen=true` after the ISO path.

On ROCKNIX 20250517 (RG503, RK3566 + Mali-G52), the build boots the supplied
`GZ2E01` ISO at 960×544 fullscreen with zero-copy `EGLImage` presentation,
48 kHz PipeWire audio output, `retrogame_joypad` input, and clean exit (`0`).
Verified across the opening 3D intro/title screen (20–30 FPS, 0 GPU faults),
Memory Card / File Select / Name Entry (22–26 FPS), and Ordon Spring 3D scene
(22–26 FPS, 0 GPU faults). Installed on the RG503 at
`/storage/roms/ports/dusklight/` with PortMaster launcher
`/storage/roms/ports/Twilight Princess.sh`.

## Direct GLES renderer options

Set these as environment variables in the launcher script.

| Variable | Default | Effect |
|---|---|---|
| `AURORA_DIRECT_GX_GLES` | `0` | `1` uses the direct GX → GLES renderer. |
| `AURORA_DIRECT_GX_THREADED` | `1` | `0` renders on the game thread instead of a second core. |
| `AURORA_DIRECT_GX_SCALE` | `0.667` | Render size as a fraction of the window, from 0.25 to 2. |
| `AURORA_DIRECT_GX_SCALE_X` | unset | Width only, from 0.25 to 2. Unset uses `AURORA_DIRECT_GX_SCALE`. |
| `AURORA_LOG_FPS` | `0` | `1` logs frame timing every 5 seconds. |

`AURORA_DIRECT_GX_SCALE_X` draws fewer pixels across and stretches them to fill
the screen, like Wii widescreen. The aspect ratio does not change; the picture is
a little softer horizontally. It helps where the GPU is the limit. On the RG503's
960×544 screen:

```sh
# 847×480, square pixels
export AURORA_DIRECT_GX_SCALE=0.882353

# 640×480 stretched to fill the screen: about 24% fewer pixels
export AURORA_DIRECT_GX_SCALE=0.882353
export AURORA_DIRECT_GX_SCALE_X=0.666667
```

## Native draw probe (verified on RG503)

`dusk-gx-probe-capture` uses Aurora's actual `GXBegin`, vertex functions and
`GXEnd`, then runs Aurora's FIFO command processor. A probe-only sink captures
VCD/VAT and vertex bytes before WebGPU staging, without initializing Dawn. The
capture is one direct XYZ-float/RGBA8 triangle, not a trace from the game. The
replay decodes the format with the fork, converts big-endian floats for a
native GLES VAO, uses the fork's shader generators for a fixed raster-color
TEV stage, and verifies two covered and two clear pixels in a color/depth FBO.
With SDL3 enabled, the probe also blits the FBO and swaps the Wayland surface.
The replay binary does not link Dawn.

Build the capture target on the host. In the Dusklight Nix dev shell, use a
workspace path without spaces if the compiler wrapper splits output paths:

```sh
cmake -S dusklight -B build/gx-probe -G Ninja \
    -DDUSK_GX_GLES_SOURCE_DIR="$(realpath gx-gles)" \
    -DDUSK_GX_GLES_DRAW_PROBE=ON -DDUSK_ENABLE_CODE_MODS=OFF \
    -DAURORA_ENABLE_TESTS=OFF
cmake --build build/gx-probe --target dusk-gx-probe-capture
build/gx-probe/dusk-gx-probe-capture probe.gxp
```

Build the replay with the existing AArch64 fork archive. Set `GLES_HEADERS`
(to the EGL/GLES include directory), `SDL3_HEADERS` (the parent of `SDL3/`),
and `SDL3_ARM64` (the path to the AArch64 `libSDL3.so.0`):

```sh
zig c++ -target aarch64-linux-gnu.2.40 -mcpu=cortex_a55 -O2 -std=c++17 \
    -DDUSK_GX_PROBE_SDL=1 -I "$SDL3_HEADERS" -I "$GLES_HEADERS" \
    -I gx-gles/src -I gx-gles/include dusklight/rg503/gx_probe_replay.cpp \
    gx-gles/rocknix-build/libgx_gles.a gx-gles/rocknix-build/libs/libmali.so \
    "$SDL3_ARM64" -o dusk-gx-probe-replay
```

Copy the replay and `probe.gxp` to the handheld. I used Debian trixie arm64
`libSDL3.so.0` (3.2.10) and its missing ROCKNIX dependencies `libsndio.so.7`,
`libbsd.so.0` and `libmd.so.0` in the probe directory only; the GPU driver
remains the system Mali driver. From that directory on the RG503:

```sh
LD_LIBRARY_PATH="$PWD" XDG_RUNTIME_DIR=/run/0-runtime-dir \
    WAYLAND_DISPLAY=wayland-1 SDL_VIDEODRIVER=wayland \
    SDL_VIDEO_EGL_DRIVER=/usr/lib/libmali.so.1 \
    SDL_OPENGL_ES_DRIVER=/usr/lib/libmali.so.1 \
    ./dusk-gx-probe-replay probe.gxp --window
```

Omit `--window` for offscreen verification, and omit the SDL define, headers,
and library at compile time if you only need the offscreen build.

## Geometry trace from a running game

A Dusklight build with `DUSK_GX_GLES_DRAW_PROBE=ON` can also write a one-triangle
geometry preview. Set `DUSK_GX_GEOMETRY_TRACE` to an output file and launch with
an actual rendering backend (the stock Null backend does not boot the game):

```sh
DUSK_GX_GEOMETRY_TRACE="$PWD/game.gxp" \
    build/gx-probe/dusklight --backend vulkan /path/to/twilight-princess.iso
```

The observer takes the first suitable draw, resolving direct or indexed
position data with its live CP layout and applying the current model-view and
projection matrices. Replay `game.gxp` the same way as the fixture. This is a
geometry-only preview with a fixed color, not a captured frame: it does not
reproduce viewport/scissor, materials, depth or clipping. The capture does not
replace or modify the original draw, and it is disabled unless requested.

Verified with the supplied ISO: the host build booted with Vulkan and emitted
an in-game `GX_QUADS` draw (VAT 0, four vertices). On ROCKNIX the replay drew
its first triangle with `gx-gles` on the Mali-G52 (528 covered pixels in a
64×64 framebuffer) and presented it through SDL/Wayland. The game simulation
ran on the host, not the RG503, during this test.

For playable rendering, connect a native sink to the game render thread and
support live vertex streams, XF/TEV and texture state, EFB copies and depth
peeks, frame lifecycle, and UI/post-processing. The fork provides the decoding
and shader components but not that game runtime.
