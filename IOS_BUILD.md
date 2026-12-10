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
