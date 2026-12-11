# FHA v0.15 — 剧情图层兼容修复

基于 v0.14 完整源码。v0.14 真机报告确认原版静态标题和中文字体加载成功。截图中出现角色旧图残留。报告没有具体出错帧或真实剧本，故以下是基于现有 FSN 引擎语义和 FHA 预览器代码缺陷的兼容修复，并非已复现真实出错场景。

- 图层 slot 与绘制顺序 index 分离；同位置角色登场替换旧图，允许不同位置角色共享 index。
- 支持 ld/ldall/cl/clall 及部分别名，rep 读取 poss，支持 image/imageex 的基本显示与隐藏。
- chgfg 按显式目标或唯一角色名前缀替换；目标不明确时不随意替换，记录 unsupported。
- clfg、movefg、move、opacity 按明确目标匹配；不再因缺少 storage 移动全部角色。独立 X/Y 坐标标记。保留 v0.14 坐标单位和素材尺寸策略，尚未验证 FHA 原版坐标换算。
- 每个访问的剧情帧记录脚本行号、近期视觉指令（最多32条）、背景、图层标识、绘制顺序、素材名和位置；不主动记录对白。报告可能包含游戏内部资源名称。继续使用原报告导出功能。
- 保留静态原版标题、中文 EPK、旧存档格式和 FBO 修复。未改 GitHub Actions、CMake、资源导入。原版设置、时间轴、复杂变换和语音等仍未完整实现。

## 测试
```
c++ -std=c++17 -O2 -Iengine/src tools/fha_layer_regression.cpp engine/src/fha_probe.cpp engine/src/json.cpp engine/src/md5.cpp -lz -o layer-test
./layer-test
```
11 个合成剧情帧通过；旧 UI 回归测试通过；真实布局回归测试沿用 v0.14 样本。未在 iOS SDK 或实际游戏脚本上运行。真机请继续旧存档，检查同一处是否仍重叠；也可退回上一段再前进。若异常，请截图并导出新的检测报告。更新无需重导游戏资源；建议保留存档备份。
