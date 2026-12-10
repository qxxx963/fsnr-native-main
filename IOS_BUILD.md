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


## v0.3 简体中文界面

启动菜单、导入提示、检测结果与异常信息使用简体中文。`fha-probe.txt` 和 `fha-inventory.tsv` 采用 UTF-8（带 BOM），保留原始文件名、资源路径、格式标识和数值。iOS 系统文件选择器及系统返回的错误详情仍跟随系统语言。无需重新导入已有数据。本版未变更资源解析逻辑、应用标识、构建配置或游戏兼容性。


## v0.4 一键导出报告

检测结束后点击「一键导出报告」，会将原有的 UTF-8 中文报告 `fha-probe.txt` 和 `fha-inventory.tsv` 打包成 `FHA-检测报告.zip` 并打开 iOS 系统分享菜单。可选择存储到文件、AirDrop 等系统提供的目的地。取消分享不会删除报告，也不会重新扫描游戏。启动菜单中的「导出上次检测报告」可直接分享现有报告；必需资源检测失败或启动图片解码失败时，如报告已写入，也会提供导出按钮。压缩包仅包含两份诊断报告，不包含游戏资源或 EXE，保存在 Documents/fha 中。未修改构建配置及应用标识。iOS 分享界面仍需真机测试。

## v0.5 标题布局结构诊断

完整索引包含所有验证通过的 FPD 条目。检测报告追加标题 GUTB、开头 FCF、相关 KS、KAG 配置及部分 EPK 的结构元数据；不导出游戏文本、图片或 EXE 内容，不执行脚本。仍使用原有两份报告及一键导出功能。未修改 CMake、工作流或 Bundle ID。
