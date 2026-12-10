# iOS build (GitHub Actions)

This is an initial iOS build port for the existing fsnr-native project.
It builds an **unsigned** iPhone/iPad ARM64 app. It does not sign or install
the app, and it does not add Fate/hollow ataraxia REMASTERED support.

## Build

1. Push this repository to a GitHub repository on the `main` branch.
2. Open **Actions** and run **iOS build** (or push a commit to `main`).
3. Download the `SmashPlayer-unsigned-IPA` artifact from the completed run.
4. Sign the IPA with your own Apple ID / developer certificate before installing.

## Game data

The app exposes its `Documents` folder in the iOS Files app. For the current
FSN-only engine, copy your own legally obtained Fate/stay night REMASTERED
files into `On My iPhone/SmashPlayer/Documents/fsnr/`.

Generate `fsnr.keys` on your own PC using the project's `tools/genkeys.py`.
Do not commit game archives, `fsnr.keys`, decrypted assets, or other copyrighted
game data to GitHub.

## Important scope

The upstream project README describes a native reimplementation of
Fate/stay night REMASTERED for Android and PS Vita. It is not a generic SMASH
engine player and does not currently support Fate/hollow ataraxia REMASTERED.
This patch only starts the iOS platform/build port. FHA format and script
compatibility is a separate reverse-engineering task.

## Notes

This is an unverified first-pass port. GitHub Actions is the first real iOS
SDK build check; compiler/linker errors will need to be fixed from the run log.


## Follow-up fix for libwebp CMake configure error

The iOS workflow sets `CMAKE_MACOSX_BUNDLE=OFF` as the default for targets
created by vendored dependencies. The actual `fsnr` application target is
explicitly marked as a bundle in `engine/CMakeLists.txt`. This prevents
helper executables such as `webpmux` from being treated as app bundles.

## v3: iOS main.cpp compile fix

Scope the iOS path lookup locally to avoid redeclaring `b` in findDataDir.
The iOS SDK build and device launch still require validation.

## v4: faster GitHub Actions builds

Only the workflow changes; v3 engine fixes are retained. The first run fills
separate caches for pinned dependencies and CMake feature checks, before the
engine compilation begins. Xcode intermediate build results are also cached
after a completed compile step, even if it fails. The workspace path, SDK,
Xcode, runner image and CMake version scope the configuration/build caches.
The configuration is rerun using cached results for correctness; Xcode may
recompile files after a runner change. Only the fsnr target is built and the
runner's available CPU count determines parallelism. Existing Xcode generator
and unsigned IPA layout are retained.

Use the workflow_dispatch clean_build checkbox to bypass caches if needed.
The first build can still take as long as before (or longer while uploading
caches); later cache hits should speed up the configuration stage. Actual
time savings and iOS compilation need to be confirmed in GitHub Actions.


## v5: WebP archive fix

The previous Xcode build reached final linking but did not generate libwebp.a.
A small C source is now attached to the vendored webp static library on iOS/Xcode,
following CMake's documented workaround for object-only library targets.
WebP functionality stays enabled. This is not yet verified on an Apple runner.
The workflow is named `iOS build v5` and retains the v4 cache steps.
Update both `engine/CMakeLists.txt` and `.github/workflows/ios-build.yml` in
the existing repository, commit, and start the workflow from the new commit.
Do not rerun an old workflow run, which uses its original commit.


## v6 linker fix

The iOS target explicitly links ImageIO and MobileCoreServices because the
SDL2_image ImageIO backend references CGImageSource* and legacy UTType
symbols. The Xcode PRODUCT_BUNDLE_IDENTIFIER is also set to match the app
Info.plist identifier.
