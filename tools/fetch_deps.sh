#!/bin/sh
# Fetch pinned SDL2 libraries (with vendored deps) into engine/third_party
set -e
cd "$(dirname "$0")/../engine" && mkdir -p third_party && cd third_party
clone() { [ -d "$2" ] || git clone -q --depth 1 -b "$3" --recurse-submodules --shallow-submodules "https://github.com/libsdl-org/$1.git" "$2"; }
clone SDL SDL2 release-2.32.10
clone SDL_image SDL2_image release-2.8.12
clone SDL_mixer SDL2_mixer release-2.8.2
clone SDL_ttf SDL2_ttf release-2.24.0
[ -d theora ] || git clone -q --depth 1 -b v1.2.0 https://github.com/xiph/theora.git theora
echo "deps ready in $(pwd)"
