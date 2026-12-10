# SmashPlayer FHA v0.1 — resource probe (not a playable port)

This branch reuses the iOS build and folder importer from v8.1. Its iOS entry point is a separate FHA diagnostic, not FSN's Game class. The Windows executable is only read as data; it is never executed. The bundle ID is different from the old FSN version. The FPD table locations are specific to the tested FHA EXE version; different releases may fail validation.

## Build and install

Upload the extracted source at the root of a GitHub repository. Run **FHA iOS FPD probe v0.1** in Actions. Download the unsigned IPA artifact and sign with your existing method. The iOS app build has not been run here (no Xcode). The standalone C++ resource parser has been compiled and tested on Linux with the real uploaded samples.

## Import

Choose a folder with `hollow-win64vc14-release.exe`, `boot.dat`, `smashboot.dat`; optionally `pldep.dat` and the original `obb/` folder. The three required files suffice for the boot warning test. The full game folder provides the additional archive inventory. No fsnr.keys file is required. Do not upload game files to GitHub. Only your own locally obtained files should be imported. The importer copies files into Documents/fha; a full game folder requires additional disk space. A new import replaces the previous probe data.

If successful, the app displays the original Chinese boot warning PNG and a diagnostic message. It does not show or implement the original game title menu. It writes `fha-probe.txt` and `fha-inventory.tsv` in Documents/fha. The inventory contains paths and sizes, not decrypted script contents. Send these two small reports for further FHA adaptation.

Validated against boot.dat (17 entries), smashboot.dat (236 entries), and mge00.bin (2307 entries). EPK decoding, game-specific title, scenario flow, time loop, audio and minigames are not implemented or validated. No game binaries, assets or extracted tables are included in this source package.

## v0.2: continue scanning after an invalid optional archive

The probe now records missing and unsupported archives separately, including the file size and first 16 bytes of failed archives. It continues scanning after an error in optional packs (including pack13d.bin). boot.dat and smashboot.dat are still required; reports are saved even if a required archive fails. The app is a diagnostic probe, not a playable port. Keep the existing workflow and bundle identifier to reuse build caches and previously imported data. On launch select Verify existing data; there is no need to re-import unless the original data is incomplete.
