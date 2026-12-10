#!/usr/bin/env bash
# Build the Android APK from scratch: downloads everything it needs, then runs Gradle.
#
#   tools/build_android.sh            -> dist/fsnr-native-android.apk (arm64)
#   ABIS=arm64-v8a,x86_64 tools/build_android.sh   (also x86_64, for emulators)
#
# Needs: Linux x86_64, bash, git, curl, unzip, tar.  ~6 GB of disk for the SDK / NDK.
# Reuses an existing JDK 21+ (JAVA_HOME) and Android SDK (ANDROID_HOME / ANDROID_SDK_ROOT) when they are set;
# otherwise installs them into .toolchains/ (override with FSNR_TOOLCHAINS=/some/dir).
# By running this you accept the Android SDK licences (sdkmanager --licenses).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TC=${FSNR_TOOLCHAINS:-$ROOT/.toolchains}
ABIS=${ABIS:-arm64-v8a}
NDK=28.2.13676358 CMAKE=3.31.6 PLATFORM=android-36 BUILDTOOLS=36.0.0
CMDTOOLS_URL=https://dl.google.com/android/repository/commandlinetools-linux-13114758_latest.zip
JDK_URL=https://api.adoptium.net/v3/binary/latest/21/ga/linux/x64/jdk/hotspot/normal/eclipse
mkdir -p "$TC"
say() { printf '\n== %s\n' "$*"; }

# ---- JDK 21+
jdk_ok() { [ -x "$1/bin/java" ] && "$1/bin/java" -version 2>&1 | grep -Eq 'version "(2[1-9]|[3-9][0-9])'; }
if [ -n "${JAVA_HOME:-}" ] && jdk_ok "$JAVA_HOME"; then :
else
    JAVA_HOME=$(ls -d "$TC"/jdk-21* 2>/dev/null | head -1 || true)
    if [ -z "$JAVA_HOME" ] || ! jdk_ok "$JAVA_HOME"; then
        say "downloading JDK 21 (Eclipse Temurin)"
        curl -fL "$JDK_URL" -o "$TC/jdk21.tgz"
        tar -xzf "$TC/jdk21.tgz" -C "$TC" && rm "$TC/jdk21.tgz"
        JAVA_HOME=$(ls -d "$TC"/jdk-21* | head -1)
    fi
fi
export JAVA_HOME PATH="$JAVA_HOME/bin:$PATH"

# ---- Android SDK + NDK + CMake
SDK=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$TC/android-sdk}}
SDKM=$(ls "$SDK"/cmdline-tools/*/bin/sdkmanager 2>/dev/null | head -1 || true)
if [ -z "$SDKM" ]; then
    say "downloading Android command-line tools"
    mkdir -p "$SDK/cmdline-tools"
    curl -fL "$CMDTOOLS_URL" -o "$TC/cmdtools.zip"
    rm -rf "$SDK/cmdline-tools/latest" "$SDK/cmdline-tools/cmdline-tools"
    unzip -q "$TC/cmdtools.zip" -d "$SDK/cmdline-tools" && rm "$TC/cmdtools.zip"
    mv "$SDK/cmdline-tools/cmdline-tools" "$SDK/cmdline-tools/latest"
    SDKM=$SDK/cmdline-tools/latest/bin/sdkmanager
fi
need=()
[ -d "$SDK/ndk/$NDK" ] || need+=("ndk;$NDK")
[ -d "$SDK/cmake/$CMAKE" ] || need+=("cmake;$CMAKE")
[ -d "$SDK/platforms/$PLATFORM" ] || need+=("platforms;$PLATFORM")
[ -d "$SDK/build-tools/$BUILDTOOLS" ] || need+=("build-tools;$BUILDTOOLS")
if [ ${#need[@]} -gt 0 ]; then
    say "installing SDK packages: ${need[*]}"
    yes | "$SDKM" --sdk_root="$SDK" --licenses >/dev/null || true
    "$SDKM" --sdk_root="$SDK" "${need[@]}"
fi
echo "sdk.dir=$SDK" > "$ROOT/android/local.properties"

# ---- sources of SDL2 & co, then the build
say "fetching SDL2 / SDL_image / SDL_mixer / SDL_ttf / libtheora"
"$ROOT/tools/fetch_deps.sh"
say "building ($ABIS)"
(cd "$ROOT/android" && ./gradlew --no-daemon -q assembleRelease -Pabis="$ABIS")
mkdir -p "$ROOT/dist"
cp "$ROOT/android/app/build/outputs/apk/release/app-release.apk" "$ROOT/dist/fsnr-native-android.apk"
say "done: dist/fsnr-native-android.apk"
