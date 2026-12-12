# SmashPlayer FHA v0.18 — GUTB runtime bridge

This increment continues from the uploaded v0.17 source and the user's `FHA_UI_LAYOUT_SAMPLES.zip`.

## What changed

- Added `fha_gutb_xml.h`: converts parsed FHA GUTL/GUTC nodes into the XML-like DOM already consumed by the PC GUT runtime.
- `gut::Layout::load()` now accepts native `.gutb` layouts and falls back from empty `.gut` placeholders to `.gutb` files.
- Component references whose `FilePath` ends in `.gut` now load the corresponding `.gutb` component when the XML placeholder is empty or absent.
- GUTB timeline tracks are inferred from their key payloads and mapped to the existing Transform, Alpha, Color, ChipIndex and Label track classes.
- The existing GUT renderer now searches FHA WebP texture variants (`@2x.webp`, `.webp`, `@4x.webp`) for the `.png` names stored in layout metadata.
- The FHA iOS bootstrap can copy the FPD key derived from the user's own local PC executable into the existing VFS, allowing the existing GUT renderer to read the original resident layout, texture and font files from the imported archives.
- The iOS title screen attempts the original `title_h.gutb` layout first, including its timeline and touch-hit regions; the existing title preview remains as a fallback if the original layout or its textures fail preflight.
- Added a developer preview entry for the original title, config, save, load, history, gallery, map, play, play-menu, selection and dialog layouts.
- `IsUseToggle` is now carried into the runtime node model; tapping a toggle updates its on/off state.

## Uploaded layout sample audit

`FHA_UI_LAYOUT_SAMPLES.zip` contains 215 GUTB files in total:

- 158 under the FHA resident GUI tree: 39 GUTL + 119 GUTC.
- 57 under `.smash` (launcher/platform UI, not FHA resident game UI): 30 GUTL + 27 GUTC.
- 70 XML files (55 resident, 15 `.smash`).
- `KAGTextConfig.json`.

The bundle is reference/layout-only. It does **not** contain the 4,004 texture files or 113 font files listed in `UIManifest.json`; those counts are references from the source resource tree. The runtime therefore reads actual textures/fonts from the user's imported game archives, not from this sample ZIP.

## Local tests run

- Existing GUTB parser regression: 215/215 parsed, 0 failures, 387,344 records.
- Resident-only parser regression: 158/158 parsed, 0 failures, 360,400 records.
- GUTB-to-runtime DOM conversion regression: 215/215 converted, 13,608 node elements, 3,780 image nodes, 1,409 component-reference nodes, 455 action fields.
- Five populated timeline track types were found and mapped: Transform, Alpha, Color, ChipIndex and Label.
- Existing synthetic UI, animation and layer regression tests passed.

## Not yet verified

- This environment did not run an Xcode/iOS build or a real-device test.
- The uploaded layout sample ZIP does not contain the actual textures/fonts, so end-to-end rendering of every page cannot be verified here.
- The new UI page picker is a layout/animation/touch preview. Save-slot data binding, history population, settings persistence, gallery unlocks, map event logic and all original menu actions are not claimed complete by this increment.
- The complete game-runtime regression needs the full local game directory (PC EXE plus the required FPD archives); the mounted sample set in this build environment does not include all required OBB archives.

## Install

Apply the patch over the existing v0.17 source tree, then run the existing GitHub Actions macOS/iOS build. Keep the imported game data and current saves. Do not replace or delete the user's game archives.
