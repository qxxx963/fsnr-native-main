# FHA v0.14：真实 GUTB 静态标题测试版

基于 v0.13 rebuilt。保留 v0.12 iOS FBO 修复、资源导入、中文 EPK、存档和报告导出。无需重新提取 PC 资源，也不需要把 UI Bundle 导入 iPhone：程序直接从已导入的游戏文件读取布局。

- `fha_gutb.h`：GUTL/GUTC 0x00080001 节点树、字符串索引、8/16/32 位数值表、组件引用和静态几何。未知类型、越界或缺少素材会失败而非猜测。
- `fha_probe.cpp`：直接读取原版 `title_h.gutb`、组件及对应 WebP 贴图；优先 2x，中文 Logo 使用 `_ck` 资源。全部 215 个真实样本解析通过（387344 条记录）。
- `fha_main.cpp`：静态 normal 标题；按独立主线测试存档切换 `menu_1_1` / `menu_4_1`；按钮使用组件的 image 和 collision 矩形。设置和退出映射到现有兼容测试菜单。若任意必需贴图缺失，回退旧预览。设置中可切换。视口由背景节点确定（1280x720，编辑画布内 Y=120），映射到 1920x1080。
- `fha_ui.h`：支持真实中文配置的 `rowMax`，12 行。

限制：这是静态标题布局验证版，未执行原版时间轴、锚点/缩放的全部语义、贴图裁切、动画和解锁条件。设置/存读档/历史/地图仍是原兼容实现，不是完整 PC 界面。没有真实贴图二进制或 iOS SDK，未验证实际 iPhone 输出。未改 CMake、Actions、原始游戏数据或存档格式。测试只用用户提供的布局样本，不随源码分发游戏资源。

## 本地回归测试
从源码根目录执行：
```
c++ -std=c++17 -O2 -Iengine/src tools/fha_gutb_regression.cpp engine/src/json.cpp -o gut-test
./gut-test /path/to/FHA_UI_LAYOUT_SAMPLES/extracted
c++ -std=c++17 -O2 -Iengine/src tools/fha_ui_regression.cpp engine/src/fha_probe.cpp engine/src/json.cpp engine/src/md5.cpp -lz -o ui-test
./ui-test
```

真机检查：打开标题预览，分别检查有/无存档布局、中文 Logo、新游戏/继续/设置/退出、原版文字排版。设置内可一键导出检测报告，包含真实布局解析计数和标题贴图加载情况。
