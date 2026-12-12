# FHA v0.17 — Target Resolution and Timeline Capacity

Based on the v0.16 animation source. This is a compatibility-focused source patch; it does not claim full KAG execution or PC pixel parity.

## Changes

- `movefg`, `move`, and `chgfg` now accept `target=` as a selector. Position aliases such as `left`/`right` are treated as positions; other values are treated as layer/actor selectors.
- If an explicit position, layer, or index is supplied but the asset-name filter does not match, the parser retries using the explicit selector. This avoids rejecting a valid position/layer target solely because the `storage` name differs.
- Layer-name matching accepts an exact asset stem or a shared actor prefix. Ambiguous matches are still rejected rather than moving/replacing multiple layers accidentally.
- Per-message visual timeline limits are raised from 64 steps / 256 key states / 30 seconds to 128 steps / 512 key states / 120 seconds. Bounds remain in place to prevent unbounded timelines.

## Regression checks

Run from the repository root:

```sh
c++ -std=c++17 -O2 -Iengine/src tools/fha_animation_regression.cpp engine/src/fha_probe.cpp engine/src/json.cpp engine/src/md5.cpp -lz -o animation-test
./animation-test

c++ -std=c++17 -O2 -Iengine/src tools/fha_layer_regression.cpp engine/src/fha_probe.cpp engine/src/json.cpp engine/src/md5.cpp -lz -o layer-test
./layer-test

c++ -std=c++17 -O2 -Iengine/src tools/fha_ui_regression.cpp engine/src/fha_probe.cpp engine/src/json.cpp engine/src/md5.cpp -lz -o ui-test
./ui-test
```

Linux regression results for this patch:
- 9 synthetic animation frames plus target-selector fallback and 128-step cap: passed.
- 11 synthetic layer frames: passed.
- Synthetic config, GUTL bounds, and page tests: passed.

## Still not implemented / not verified

- Parallel `nowait` animation tracks and true concurrent animation playback.
- Mid-animation cancellation (`stopmove`, `stopdash`, `stopquake`).
- Exact `wait mode=until` / `canskip=false` behavior.
- Multi-layer composite `storage` syntax and full asset-group semantics.
- Complete filters, blur, particle effects, audio/voice synchronization, and GUTB menu timelines.
- Real FHA PC frame-by-frame comparison and iOS SDK/device rendering.

## Report compatibility note

The report supplied with this patch was labelled v0.12, not v0.16. Its static KS scan is useful as a gap inventory, but it cannot be used as a v0.16/v0.17 regression result. Generate a fresh report from the v0.16/v0.17 app to measure whether the unsupported counts have changed.
