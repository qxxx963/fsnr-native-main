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

## v0.6 标题素材预览

检测完成后选择「进入标题画面预览」。程序从 pack00m/pack00d 读取原版 WebP 背景和中文 Logo，优先 @2x。点击画面打开中文操作菜单，可以切换背景、导出报告、返回检测结果。布局为手工重建而非原版 GUTL 解释；新游戏、原版菜单、EPK、音频和剧情尚未实现。原有数据无需重新导入。报告额外记录 iOS WebP 解码结果和图片尺寸，不导出素材本身。


## v0.7 综合预览（非完整游戏）

在检测后选择「进入综合预览」。使用原版标题背景、Logo 及三个按钮素材，点击新游戏进入 `真・冒頭-01.ks` 的日文线性阅读；上一页、下一页、返回标题和独立的阅读进度保存已接入。继续阅读加载 `fha-reader-v1.save`，不是原版存档。设置中可切换标题背景、预览冬木地图素材、试听菜单音效。GUTL 只检测结构和字符串，未执行原版布局。FCD 中确认存在直接可读的 Ogg/Vorbis 菜单音效，其他音频及语音、完整 KAG 命令、中文 EPK、地图事件与四日循环仍未实现。

Linux 本地实测四个用户样本包（boot.dat、smashboot.dat、mge00.bin、pack00m.bin）共 7904 条；首段 KS 20 页、67 段文本、169 条未执行的 @ 指令。原版菜单音效通过 ffprobe 确认为 48kHz 双声道 Vorbis。UI C++ 仅通过模拟 SDL 头文件语法检查，未使用 iOS SDK 构建。无需重新导入已有完整游戏，CMake/工作流/应用标识均未修改。报告仅包含诊断元数据；源码包不包含用户上传的游戏数据、字体、图片、音频或剧本文本。

## v0.8 官方简体中文 EPK 预览

新增 FHA EPK 初始化表读取、改版 Blowfish 解码、DAT 和 UTF-8 校验、中文文本编号映射。读取用户自己导入的 EXE，不执行 Windows 程序，不分发解密表或游戏资源。扫描 pack00m 中的 `root/data/locale/ck/epk/`，首段 KS 按编号匹配官方中文；缺失或校验失败则明确回退日文。阅读界面优先使用游戏自带中文字体。

真实样本本地 C++ 验证：454/454 个中文 EPK 通过，46,610 条带标签记录，开头 20 页、67/67 段匹配，日文回退 0。字体 cmap 覆盖首段全部 413 个不同非空白字符。模拟无效 EPK 初始化表时，454 个表均安全失败，67 段回退日文，FPD 检测正常。报告只包含计数及路径，不含解密文本。iOS SDL 界面仅进行了模拟头文件语法检查，尚未通过 Xcode 和真机验证。

保持 CMake、工作流、Bundle ID 和游戏导入目录不变；可覆盖 v0.7 后使用现有数据和阅读存档。仍然是首段线性阅读预览，而非完整剧情解释器。GUTL 控件、剧情特效、语音、地图事件和四日循环尚未完成。

## v0.9 综合剧情演出测试（非完整游戏）

在 v0.8 基础上加入 `FhaRuntime`：解析 FPD 及 `pack/fileinfo_*.txt` 内部素材索引，按偏移读取单个资源（上限 64 MiB），不把数 GB 的内包全部载入内存。按原始 KS 文本边界构建背景、立绘状态、音频指令与简化过渡，使用原版简体中文 EPK 文本。`fadein`、`rep`、`fg`、`chgfg`、`clfg`、`movefg`、`play`、`playstop`、`say`、`se`、`seloop`、`sestop` 等仅实现部分语义；不执行原版 KAG 条件分支和动画轨道。未实现的指令写入中文报告。音频仅接受校验为 Ogg/WAV 的负载；FCD 加密负载仍须逆向验证。点击「新游戏」进入开头演出，继续游戏使用 `fha-scene-v1.save` 独立测试存档，不覆盖旧线性阅读存档，也不读取原版存档。

设置中的「四日地图测试」或完成开头演出后的入口，提供第1—4天及卫宫邸、学校、街道、柳洞寺的真实 KS 选择，按天切换并回到第一天。属于自由选场景的测试导航，不是原版 FCF 条件、事件解锁、昼夜循环或剧情顺序。原版标题仍为手工重建。现有游戏数据、应用标识、CMake 和工作流保持不变。

本地验证：真实 pack00m 的 454 个中文 EPK 全部解析；开头 67/67 段匹配，169 条指令（其中 12 种命令未模拟），64 个文本状态关联非纯色背景、31 个含立绘、43 个关联 BGM、23 个含语音指令。四天四个地点共找到 132 个 KS，131 个生成了可显示的文本；1 个没有可显示文本。使用模拟内部 FPD 数据包测试非零偏移解码、两种素材及异常越界索引；用户未上传真实 pack10d/11d/12d，尚无法验证其中图片与语音解码。真实原版菜单 Ogg 和地图 WebP 的资源读取成功。UI 仅通过模拟 SDL 头文件 C++ 语法检查，尚未经过真实 Xcode/iOS SDK 构建和真机渲染、音频播放测试。报告不含原版剧情、解密表或游戏素材，只包含诊断数据和资源路径。

## FHA v0.10 — combined flow and minigame test

- New game starts at the existing opening scene (FCF node 1). Continue resumes the independent graph position and separate scene cursor. The flow browser reads actual FCF ROUTE and OUTERLABEL references, with node selection and persistent flags. Scene flags and condition comparisons use the existing FSN engine interpretation as an experimental compatibility rule; selector-specific conditions and other unrecognized conditions are not interpreted. All outgoing links can be selected for testing even when the trial calculation says locked. This does **not** implement the original four-day unlock/time progression or full KS VM.
- Settings offers the original FCF graph browser, the existing free day/location browser, and a minigame menu. The quiz reads the original `scenario/iriya/ir_quiz.txt` in mge00 (106 questions, Japanese fallback). The card exercise is a separate simplified 48-card month-matching game vs CPU, not original Hanafuda/Koi-Koi: no yaku, skills, match storyline or rewards. Full original minigame logic remains unimplemented.
- Save files: `fha-flow-v1.save` (FHAFLOW2 format), `fha-graph-scene-v1.save` (scene cursor); v0.9 free reader save is retained, not migrated automatically. No original game save compatibility. Starting a new graph replaces its test save.
- Local Linux C++ tests using actual user-owned boot.dat, smashboot.dat, pack00m.bin and mge00.bin: 27 FCF files, 524 nodes, 725 valid links, 0 dangling local links, 374 scene nodes (255 with corresponding KS file), 27 selector nodes, 78 outer labels (77 targets resolve), 313 links with recognized condition record (48 with nonempty checks), 188 parsed flag operations, 106 quiz questions. Existing 67/67 opening Chinese messages and 454/454 Chinese EPK table load pass regression. UI translation and iOS build/device behavior still require actual testing; UI C++ syntax checked with mock SDL headers only. No game resources included.
- No changes to CMake or Actions. Rebuild and install over the same app identifier to keep imported data.


## FHA v0.11 流程兼容与存档更新

- 主线 SCENE 节点按原有 FSN 兼容规则试算自动跳转：先匹配有条件的连接，再走无条件连接，保留 FCF 中的声明顺序。未知条件不自动跳转；地图节点、选择节点仍需手动确认，不能视作完整原版四日循环。连续自动跳转 64 次后暂停等待人工选择。
- SELECTER 条件后缀只解析已识别的 `:数量:条件...:1` 结构；其他结构保留未知标记。主线隐藏试算未解锁的选项；未知选项允许人工测试。
- FHAFLOW3 将场景帧、流程位置、旗标和访问次数保存在同一个原子替换文件中。读取 FHAFLOW2 时尽可能迁移旧游标；独立 FCF 测试保存到 fha-flow-sandbox.save，不再覆盖主线。新游戏覆盖旧主线存档前会确认。
- 改进立绘的 last、pos、index 定位和 clfg 局部清除，加入 BGM/环境音音量快照和 BGM 循环设置。只在文本边界应用，不是完整实时音频淡变、动画或 KAG VM。加密音频未解决。
- 设置中新增“全量剧情指令检查”，将静态统计附加到中文报告。统计包含读取到的 KS 指令、线性快照及未模拟指令，不代表执行全剧情或通关。

本地 Linux C++ 测试（用户提供的 boot、smashboot、pack00m、mge00 和 EXE）：27 份 FCF、524 节点、725 条连接，无无效连接；67/67 开头中文文本；自动试算 1→9→13→卫宫邸第一天目标；53/80 SELECTER 连接条件结构识别；465 份 root/data/kag 下的 KS 静态扫描无读取失败。存档读写、主线/测试隔离和损坏输入拒绝通过。iOS 主入口仅使用模拟 SDL 头文件进行了 C++ 语法检查，未使用 Xcode 或真机验证。完整四日规则、GUTL、脚本调用/跳转、加密音频及原版花札仍未实现。

升级时替换 engine/src/fha_probe.h、fha_probe.cpp、fha_main.cpp 和 IOS_BUILD.md。不要重新导入游戏；保留原 Bundle ID。CMake 和 Actions 不变。

## v0.12 — iOS black-screen presentation fix

Use SDL_GetWindowWMInfo to bind UIKit's actual framebuffer and color renderbuffer before rendering and swapping. Query the drawable each frame. Add one-time GL/FBO and pixel sample diagnostics to the existing report for boot and title. No game data re-import or CMake change. This is a source fix for the confirmed incorrect default-framebuffer assumption; actual display must be verified on an iPhone.

## FHA v0.13 重建版（基于 v0.12 源码）

- 从手机已经导入的原版资源中读取 `root/data/fuzz/release/root/resident/KAGTextConfig.json` 的 `ck/main_font` 与 `ck/scenario_window`，校验字号、行高、边距、文字区域及字体文件。成功后使用配置驱动的全屏文字排版、黑色描边、UTF-8 换行；失败则保留 v0.12 的阅读框。
- 识别 `*page`、`@pg`、`@pgnl`、`@pgtg`、`@r`、`@lr`、`@br` 的基础分页/换行作用，按原来消息序号累计本页内容，存档编号不变。过长页显示最新若干行；不等于完整原版排版（逐字、标点禁则、ruby、特殊字效等尚未实现）。
- 剧情中点击推进；配置排版模式左下角上一段、右上角返回。设置中可切换回 v0.12 排版（本次启动有效）。原版字体无法打开时回退旧阅读器。
- GUTL/GUTC 文件按原版资源索引扫描，记录长度校验、已知 GUTL 分区边界、索引字数、标题相关标识和偏移。GUTC 仅验证文件头；没有把未验证的二进制字段当成控件坐标。标题仍使用 v0.12 原版素材预览、原版布局自动渲染未完成。报告可继续一键导出，不含原版图片、脚本文本或完整布局文件。
- 此次仅收到 v0.12 源码 ZIP，没有收到实际 FHA 资源、旧 v0.13 源码或报告，无法重现此前声称的 215 份真实布局解析结果。已在 Linux 编译解析模块并运行合成配置、分区边界和分页单元测试；iOS 主入口仅做模拟 SDL 声明下的 C++ 语法检查，未进行真实 Xcode 编译或真机验证。
- 不修改 CMake、Actions、Bundle ID、gfx.cpp 或存档格式。覆盖补丁并重新构建安装；无需重新导入游戏。进入综合预览后才能产生新增 UI 诊断，之后通过一键导出发送报告。

合成单元测试（不需要游戏数据）：

```sh
c++ -std=c++17 -O2 -Iengine/src tools/fha_ui_regression.cpp engine/src/fha_probe.cpp engine/src/md5.cpp engine/src/json.cpp -lz -o /tmp/fha-ui-test
/tmp/fha-ui-test
```
