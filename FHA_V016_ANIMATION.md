# SmashPlayer FHA v0.16 — 剧情演出时间轴

基于 v0.15。FHA 播放器原本在每个对白边界直接显示最终状态；v0.16 在该状态之前保存有限的演出步骤，并在正常向前播放时逐步执行。根据仓库原有 FSN Game/KAG 兼容实现移植，尚未用 FHA 的真实 KS 与 PC 画面对照。GUTB 菜单时间轴不在本次实现范围。

## 实现
- `movefg` / `move` / `opacity`：明确目标的坐标、透明度、缩放、旋转插值；`path=(x,y,opacity,zoom)...`，`affine=(x,y,deg,zoom,opacity,cx,cy)...`，支持空字段继承与 `accel` 缓动。`base` 新建图层，仿射锚点按 1280x720 转 1920x1080；path 坐标参考 FSN scrX/scrY，原有静态 left/top 坐标策略未改。纹理尺寸、path 缩放中心 mx/my 与坐标换算仍待 FHA 实测。
- `dash` / `dashcombo` 背景变焦与焦点；`quake` / `shock` 有限时长的近似震动；`superpose` 全屏叠图及撤销。
- `page=back` 暂存旧画面，`transex` 等提交转场；其他带时间的视觉指令采用交叉淡入淡出。`rule` 遮罩使用原引擎的 drawRule，加载失败回退交叉淡入淡出，离屏缓冲失败回退目标画面。
- `wait` 时间轴停留；动画期间单击先快进到本对白最终画面，再点击才推进；返回按钮始终可用。旧存档与后退直接恢复对应静态快照（不回放旧动画）。正常新场景首帧播放。
- 时间轴每条对白限 64 步、256 个关键状态、30 秒；无效或超限参数不执行并记录。报告新增动画步骤数量、时间、遮罩、图层缩放/旋转；设置中的全量剧情指令检查会增加各类视觉指令的最多4条本地实际样本（可能含游戏内部素材名、路径、参数）。

## 已知限制
目前仍是按对白边界串行播放的兼容演出器，不是完整 KAG VM。并行动画、nowait、stopmove/stopquake/stopdash 的中途停止、wait mode=until/canskip=false、动画与音频精确同步、尾部没有对白的演出、GUTB 菜单动画、滤镜/模糊/粒子等仍不完整。震动为近似实现，坐标、遮罩、速度与 PC 原版并未完成比对。native 对话框回退模式不播放动画。未验证 iOS SDK 编译和真机渲染，不声称实际 FHA 演出已完全还原。

## 测试
```
c++ -std=c++17 -O2 -Iengine/src tools/fha_animation_regression.cpp engine/src/fha_probe.cpp engine/src/json.cpp engine/src/md5.cpp -lz -o animation-test
./animation-test
```
同样命令可将测试源换为 fha_layer_regression.cpp、fha_ui_regression.cpp。fha_gutb_regression.cpp 可搭配已上传的布局样本解压目录运行。Linux 测试：9 个合成动画帧、11 个图层帧、中文布局/分页、215 个实际 GUTB 布局（387344 节点）通过。iOS 渲染层未编译验证。

## 更新
补丁覆盖 v0.15 仓库根目录，使用原 GitHub Actions 构建 IPA。无 CMake、Actions 或 Gfx/FBO 基础代码改动，无需重新导入游戏资源；建议保留原存档备份。若动画、立绘或转场不正确，在游戏内经过该段，然后从标题设置运行“全量剧情指令检查”，完成后“一键导出报告”，上传 ZIP 和异常截图。无需上传游戏本体。
