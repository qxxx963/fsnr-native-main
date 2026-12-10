# fsnr-native

A from-scratch, native reimplementation of the *Fate/stay night REMASTERED* engine for **Android** and
**PS Vita** (plus Linux for development). It plays **your own, legally purchased copy** of the Steam release:
the original data archives are read directly, with no game code, Steam, Wine or emulation used at runtime.

> **No game files are included or distributed — not in this repository, not in the releases.**
> You need your own copy of *Fate/stay night REMASTERED* (Steam). Please support the official release.
> No keys are included either: the decryption tables are read on your PC from your own installed copy by
> `tools/genkeys.py`. The app icons are original placeholder art; the achievement icons are not included.
> The screenshots below show the engine running the author's own copy.
>
> This is an unofficial fan project, not affiliated with or endorsed by TYPE-MOON or the publishers.
> *Fate/stay night* and all related assets are the property of their respective owners.

The engine was written by studying the file formats and the PC version's behaviour, and is compared
against the running PC game. It is a reimplementation, not a decompilation: none of the original
program code is included.

## Screenshots

Linux build, 1920x1080 (the Android build looks the same):

| | |
|---|---|
| ![Title](docs/screenshots/title.jpg) | ![Prologue](docs/screenshots/prologue_saber.jpg) |
| ![Text](docs/screenshots/prologue_text.jpg) | ![Menu](docs/screenshots/menu.jpg) |
| ![Save](docs/screenshots/save.jpg) | ![Config](docs/screenshots/config.jpg) |
| ![Gallery](docs/screenshots/gallery.jpg) | ![Flowchart](docs/screenshots/flowchart.jpg) |

PS Vita (PS Vita 1000, screenshots taken on the console, 960x544):

| | |
|---|---|
| ![Title](docs/screenshots/vita/title.jpg) | ![Menu](docs/screenshots/vita/menu.jpg) |
| ![Saber](docs/screenshots/vita/saber.jpg) | ![Prologue](docs/screenshots/vita/prologue_cg.jpg) |
| ![Text](docs/screenshots/vita/prologue_text.jpg) | ![Text](docs/screenshots/vita/prologue_oath.jpg) |
| ![Controls](docs/screenshots/vita/controls.jpg) | |

## Status

### Android: playable

| Area | State |
|---|---|
| Archives (FPD), inner packs, text tables (JP / EN / ZH), voice and music | done, bit-exact with the original |
| Scenario interpreter, flowcharts, choices, flags, route branching | playable start to finish |
| Text window (normal / interlude / Tiger Dojo layouts), read-text dimming, click-wait glyphs | done, compared with PC captures |
| Backgrounds, sprites, CGs, transitions, rule masks, camera moves, shakes, `@move` paths | done |
| Screen filters (sepia, monochrome, negative, colour, contrast, blur, cinescope, flicker, haze, noise), time-of-day tint | done; sunset / moonlit tint close to PC but not exact |
| Date cards, spline / combo moves, heart-tone and other effect commands | done (a few `*combo` / `defocus` effects are approximations) |
| Original GUI (`.gut` layouts): title, system menu, save / load with thumbnails, backlog, config, flowchart | done |
| Gallery: pictures, movies, music, flowchart replay, servants, weapons, library, ending list, achievements | done (achievement icons are not included: plain tiles) |
| Opening movies, title attract movie | done |
| Autosave, continue, skip / auto modes, previous page / rewind | done |
| Touch (tap, hold to fast-forward, left edge to rewind, swipes), game controllers | done; the analogue-stick cursor is untested on hardware |

Known gaps: CG variant picker in the picture gallery, some PC timing values are estimates (rewind
hold, release-build skip speed), not every effect is pixel-identical to the PC.

### PS Vita: **experimental, runs on hardware**

Boots and plays on a PS Vita 1000 (firmware 3.73). Rendering goes through vitaGL; the data set uses
half-resolution assets and render targets, verified on Linux to look the same as the full-resolution game at
the Vita's resolution. Not yet tested much: performance across the whole game, movies, long sessions.

| Area | State |
|---|---|
| VitaSDK build (SDL2 for input/audio + vitaGL), VPK with LiveArea | runs on hardware |
| `vita.pak`: images pre-scaled to the 960x544 screen, decrypted, one file (4.6 GB) | built and checked on Linux |
| Render targets at 960x540 instead of 1920x1080 | checked on Linux (same image at Vita resolution) |
| Movies: 960x540 H.264 through the hardware decoder (SceAvPlayer) | play on hardware |
| Controls: buttons, front touch | work on hardware |

### Linux

Used for development and testing; same feature set as Android.

## What you need

From your Steam installation of *Fate/stay night REMASTERED*
(`Steam/steamapps/common/<game folder>`):

| File | Used for |
|---|---|
| `boot.dat`, `smashboot.dat`, `pldep.dat` | game data |
| `obb/pack00d.bin`, `pack00m.bin`, `pack01d.bin`, `pack10d.bin`, `pack11d.bin`, `pack12d.bin`, `patch00d.bin`, `patch00m.bin`, `patch01d.bin` | game data (≈8.2 GB) |
| `fsn2-win64vc14-release.exe`, `fzmedia-win64vc14-release-dynamic.dll` | only read on your PC by `genkeys.py` to produce `fsnr.keys`; never copied to the device |

On a PC with Python 3 (plus `numpy`; for the Vita also `Pillow` and `ffmpeg`), generate the keys once:

```sh
pip install numpy
python3 tools/genkeys.py "<game folder>"          # -> fsnr.keys (run the tools from the repo root, next to it)
```

## Install: Android

1. Download `fsnr-native-android-<version>.apk` from [Releases](../../releases) and install it
   (allow installing from unknown sources). arm64 devices, Android 7+.
2. Copy the game data and `fsnr.keys` into **one folder** on the phone. Any of these works:
   `Download/fsnr/`, `Documents/fsnr/`, `fsnr/` on internal storage, or the app folder
   `Android/data/org.fsnr.port/files/` (adb only). Layout:
   ```
   fsnr/fsnr.keys  boot.dat  smashboot.dat  pldep.dat  pack00d.bin … patch01d.bin
   ```
   (the `obb/` subfolder may be kept or flattened). With adb: `tools/push_android.sh "<game folder>" fsnr.keys`.
3. Start the app and grant **All files access** when asked. Saves go to `fsnr-saves/` next to the data,
   so they survive reinstalling the app.

Touch: tap = advance, hold = fast-forward read text, tap / hold the left edge = previous page / rewind,
two-finger tap (or the Back button) = menu, swipe down = backlog, swipe up = hide the text window,
swipe left / right = auto / skip mode. Controllers follow the PC button guide. The in-game Controls page
(menu → Controls) lists the touch and controller inputs.

## Install: PS Vita (experimental)

Requirements: a Vita on HENkaku / Ensō with VitaShell, ≈5 GB free on `ux0:`, and the decrypted shader compiler
`ur0:data/libshacccg.suprx` (the same file every vitaGL port needs; if another vitaGL game already runs on your
Vita, you have it).

1. Build the Vita data on your PC (≈10 minutes, needs ≈13 GB of temporary space):
   ```sh
   python3 tools/extract_all.py "<game folder>" extract          # decrypt your archives
   python3 tools/mkvita.py extract vita-data                     # -> vita-data/vita.pak + vita-data/movie/
   ```
2. Copy to the Vita (VitaShell USB mode is much faster than FTP):
   ```
   ux0:data/fsnr/vita.pak
   ux0:data/fsnr/movie/op01.mp4 op02.mp4 op03.mp4 logomv_h.mp4
   ux0:data/fsnr/fsnr.keys
   ```
3. Install `fsnr-native-vita-<version>.vpk` from [Releases](../../releases) with VitaShell.
   Saves go to `ux0:data/fsnr/saves/`, a log to `ux0:data/fsnr/fsnr.log` (please attach it to bug reports).

Controls: Cross advance / confirm, Circle cancel / hide text window, Square menu, Triangle backlog, hold R fast
forward, tap R auto mode, L previous page (hold: rewind), D-pad up flowchart, Start / Select quick save / load.
The front touch screen works like on Android (two-finger tap = menu, swipes, left edge = previous page).

## Building

You don't need to build anything to play: the APK and VPK on [Releases](../../releases) are built from this
repository. To build them yourself, two scripts set everything up and build (Linux x86_64; the Vita script also
runs on macOS). The toolchains go into `.toolchains/` in the repository, the results into `dist/`.

```sh
tools/build_android.sh        # -> dist/fsnr-native-android.apk
tools/build_vita.sh           # -> dist/fsnr-native-vita.vpk
```

- **Android** (`build_android.sh`): needs `git curl unzip tar`. Downloads a JDK 21 (Eclipse Temurin) and the Android
  command-line tools, then installs the NDK r28, CMake, platform and build tools with `sdkmanager` (≈6 GB; running
  it means accepting the Android SDK licences). An existing SDK / JDK is reused when `ANDROID_HOME` / `JAVA_HOME`
  are set. `ABIS=arm64-v8a,x86_64 tools/build_android.sh` also builds x86_64 (emulators).
  The release APK is signed with the debug key.
- **PS Vita** (`build_vita.sh`): needs `git curl tar bzip2 make cmake`. Installs [VitaSDK](https://vitasdk.org)
  through vdpm (or reuses `$VITASDK`), installs zlib, taiHEN stubs, SceShaccCgExt, math-neon and vitaShaRK with
  `vdpm`, and builds [vitaGL](https://github.com/Rinnegatamante/vitaGL) from source (pinned commit, splash screen
  off).

Both run `tools/fetch_deps.sh` (SDL2, SDL_image / mixer / ttf, libtheora → `engine/third_party`) and can be re-run:
steps that are already done are skipped.

**Linux** (development build; needs a C++17 compiler, CMake and the SDL2 build dependencies):

```sh
tools/fetch_deps.sh
cmake -S engine -B build-linux && cmake --build build-linux -j
build-linux/fsnr <data folder>                        # folder with the game files and fsnr.keys
```

Enter / Space / click advance, Ctrl skip, A auto, Esc / right-click menu.

## Tools

| Tool | Purpose |
|---|---|
| `genkeys.py` | derive the archive / text / audio tables from your installed exe + fzmedia dll |
| `extract_all.py`, `fpd.py` | extract the FPD archives |
| `mkvita.py` | build the Vita data set (`vita.pak`, H.264 movies) |
| `epk.py`, `fcd.py`, `getasset.py`, `gutdump.py` | decrypt text tables / audio, extract named assets, dump GUI layouts |
| `build_android.sh`, `build_vita.sh` | set up the toolchains and build the APK / VPK into `dist/` |
| `build_android.sh`, `build_vita.sh` | set up the toolchains and build the APK / VPK into `dist/` |
| `push_android.sh` | copy data + keys to a phone over adb |
| `mkicons.py` | regenerate the project's own placeholder app icons |

File format notes: [docs/FORMATS.md](docs/FORMATS.md).

## Credits

- [SDL2](https://libsdl.org) and SDL_image / SDL_mixer / SDL_ttf (zlib licence), libtheora / libogg (BSD), stb_vorbis,
  libwebp, FreeType, zlib.
- Cantarell font (SIL OFL) for the achievements page.
- PS Vita: [VitaSDK](https://vitasdk.org); [vitaGL](https://github.com/Rinnegatamante/vitaGL) and
  [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) by Rinnegatamante (LGPL-3.0, statically linked: the
  complete source of this program is in this repository, so you can relink against a modified vitaGL),
  [math-neon](https://github.com/Rinnegatamante/math-neon) (MIT), SceShaccCgExt (LGPL-2.1), taiHEN stubs (MIT).
