#!/usr/bin/env bash
# Build the PS Vita VPK from scratch: installs VitaSDK and the GPU libraries, then builds.
#
#   tools/build_vita.sh               -> dist/fsnr-native-vita.vpk
#
# Needs: Linux (x86_64 / arm64) or macOS, bash, git, curl, tar with bzip2, make, cmake >= 3.16.
# Reuses an existing VitaSDK when VITASDK is set; otherwise installs one into .toolchains/vitasdk
# (override with FSNR_TOOLCHAINS=/some/dir).
# Libraries: zlib, taiHEN stubs, SceShaccCgExt, math-neon, vitaShaRK from vdpm; vitaGL is built from source
# (pinned commit, without its splash screen).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TC=${FSNR_TOOLCHAINS:-$ROOT/.toolchains}
VITAGL_COMMIT=86a0c90
mkdir -p "$TC"
say() { printf '\n== %s\n' "$*"; }

# ---- VitaSDK
export VITASDK=${VITASDK:-$TC/vitasdk}
export PATH="$VITASDK/bin:$PATH"
if [ ! -x "$VITASDK/bin/arm-vita-eabi-gcc" ]; then
    say "installing VitaSDK into $VITASDK"
    [ -d "$TC/vdpm" ] || git clone -q --depth 1 https://github.com/vitasdk/vdpm "$TC/vdpm"
    (cd "$TC/vdpm" && ./bootstrap-vitasdk.sh --install-dir "$VITASDK")
fi

# ---- libraries
have() { [ -f "$VITASDK/arm-vita-eabi/lib/$1" ]; }
pkgs=()
have libz.a               || pkgs+=(zlib)
have libtaihen_stub.a     || pkgs+=(taihen)
have libSceShaccCgExt.a   || pkgs+=(SceShaccCgExt)
have libmathneon.a        || pkgs+=(libmathneon)
have libvitashark.a       || pkgs+=(vitaShaRK)
if [ ${#pkgs[@]} -gt 0 ]; then
    say "vdpm install ${pkgs[*]}"
    # an SDK without a package channel (e.g. a manually unpacked one) needs one first
    yes | vdpm install "${pkgs[@]}" || { vdpm refresh "${VITASDK_CHANNEL:-nightly}"; yes | vdpm install "${pkgs[@]}"; }
fi
if ! have libvitaGL.a; then
    say "building vitaGL ($VITAGL_COMMIT)"
    [ -d "$TC/vitaGL" ] || git clone -q https://github.com/Rinnegatamante/vitaGL "$TC/vitaGL"
    git -C "$TC/vitaGL" checkout -q "$VITAGL_COMMIT"
    make -C "$TC/vitaGL" -j"$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)" NO_SPLASHSCREEN=1 install
fi

# ---- sources of SDL2 & co, then the build
say "fetching SDL2 / SDL_image / SDL_mixer / SDL_ttf / libtheora"
"$ROOT/tools/fetch_deps.sh"
say "building"
cmake -S "$ROOT/engine" -B "$ROOT/build-vita" -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
      -DZLIB_LIBRARY="$VITASDK/arm-vita-eabi/lib/libz.a" -DZLIB_INCLUDE_DIR="$VITASDK/arm-vita-eabi/include" >/dev/null
cmake --build "$ROOT/build-vita" -j"$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"
mkdir -p "$ROOT/dist"
cp "$ROOT/build-vita/fsnr.vpk" "$ROOT/dist/fsnr-native-vita.vpk"
say "done: dist/fsnr-native-vita.vpk"
