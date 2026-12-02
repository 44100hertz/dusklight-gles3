#!/bin/sh
# RG503 / ROCKNIX launcher for the Dawn OpenGLES + gx-gles texture-decoding build.
set -eu
if [ "$#" -lt 1 ] || [ ! -f "$1" ]; then
    printf 'Usage: %s /path/to/twilight-princess.iso [Dusklight options]\n' "$0" >&2
    exit 2
fi
iso=$(realpath "$1")
shift
cd "$(dirname "$0")"
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/run/0-runtime-dir}
export WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-wayland-1}
export SDL_VIDEO_DRIVER=wayland
export SDL_VIDEO_EGL_DRIVER=/usr/lib/libmali.so.1
export SDL_OPENGL_ES_DRIVER=/usr/lib/libmali.so.1
# Keep shaders separate from a stock installation's warmup cache.
export XDG_DATA_HOME="$PWD/data"
mkdir -p "$XDG_DATA_HOME" "$PWD/config" "$PWD/log"
exec ./dusklight --backend opengles --user-dir "$PWD/config" --log-dir "$PWD/log" \
    --log-level info --cvar video.enableFullscreen=true --cvar video.maxFrameRate=30 \
    --cvar game.internalResolutionScale=1 --cvar game.bloomMode=0 --cvar game.depthOfFieldMode=0 \
    --cvar backend.wasPresetChosen=true "$@" "$iso"
