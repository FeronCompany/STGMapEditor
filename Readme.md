# STGMapEditor

STG 地图编辑器 Demo（基于 `CreatorEngineCore`，纯 C++17 + Win32，无第三方依赖）。

## 已实现功能

| 模块 | 说明 |
| --- | --- |
| 地形 | 128×128 格（512×512 米）高度场；抬升/压低/平滑/压平/噪波 五种笔刷，可调半径与强度，Shift 反向；程序化随高度与坡度着色（沙地/草地/岩石/雪线）；随机丘陵生成；单帧可撤销栈（24 步） |
| 行政区划 | 独立于地形的格子图层；圆形笔刷涂绘、Shift 擦除；自动配色新建行政区；**地面色块不是独立几何**，而是烘焙成「预乘 RGBA 覆盖图」，渲染时逐像素采样调制地表反照率——与地形共用同一张表面，所以再陡的坡、再大的地图都不可能穿模；边界线沿等值线 + Chaikin 平滑生成立体缎带；右侧面板实时统计面积；`G` 切换图层显隐 |
| 物体 | 立方体/球/圆柱/圆锥/棱锥/圆环；**可处于「不放置」状态**（默认，此时左键只选中/拖动，不会误放），点选类型才会进入放置模式、再点一次取消；点击已选中物体显示**变换 gizmo**（移动=三轴箭头、旋转=三轴圆环、缩放=三轴方块），拖轴变换、Shift 吸附；面板里的位置/旋转/缩放都是**可直接输入的数值框**（点击输入，回车提交，Esc 取消，首次输入自动覆盖原值） |
| 光照 | 平行光（方位角、高度角、强度、色温预设 + **调色盘**，随太阳角度改变天空与雾色）+ 可增删的点光源（强度、半径、颜色调色盘）；太阳方向箭头、点光源影响范围可视化。点光源交互遵循「一次点击一个动作」：左键点击只选中、按住拖动才移动、Shift+左键新建 |
| 画面 | 内置轻量 FXAA 抗锯齿（可开关），消除地形/边界/物体轮廓的锯齿；GUI 子系统，双击启动不弹控制台窗口 |
| 场景 IO | `Ctrl+S` 保存 / `Ctrl+O` 读取 `stg_demo_map.stgmap`（纯文本，可读可 diff） |
| 界面多语言 | 中文 / English 双语，默认跟随系统语言；右上角**下拉框**或 `F2` 实时切换，`--lang zh|en` 指定启动语言；新增语言只需加一份字符串表 |
| 边界平滑 | 行政区边界用 marching squares 提取等值线 + Chaikin 三次细分，得到平滑闭合曲线而非格子台阶 |
| 交互手感 | 鼠标增量按 30 ms 时间常数摊到多帧 + 固定周期帧节奏（Sleep 粗睡 + 1.5 ms 自旋补齐），消除「一帧大、一帧小」的顿挫 |
| 截图 | `F12` 输出 `screenshot.png`；`--shot <path>` 无窗口渲染一帧后退出，便于 CI 生成预览图 |

## 构建与运行

构建系统采用 **CMake（CMakeLists 驱动，Ninja/MSBuild 后端）**，本机不需要额外装编译器或第三方库。

```bat
build.bat                 :: CMake + Ninja + MSVC → build\STGMapEditor.exe（日常用这个）
build-vs.bat              :: Visual Studio 生成器 → build-vs\Release\STGMapEditor.exe 与 .sln
run.bat                   :: 编译并启动
```

等价的纯 CMake 命令：

```bat
:: 需先在 "VS 开发者命令提示" 里，或先 call vcvars64.bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build

:: 或者完全不依赖环境变量（直接用 VS 生成器）
cmake -S . -B build-vs -G "Visual Studio 18 2026" -A x64
cmake --build build-vs --config Release
```

也可用 `CMakePresets.json`（`vs` / `ninja-release` 两个 preset），VS Code 的 CMake Tools 与 Visual Studio 都能直接导入。

### 构建前置条件

| 依赖 | 版本 | 说明 |
| --- | --- | --- |
| Windows | 10/11 x64 | 仅支持 Windows（Win32 窗口 + GDI） |
| Visual Studio | 2017+（本机 18 / 2026） | 需「使用 C++ 的桌面开发」工作负载 |
| CMake | 3.21+ | 本机用 VS 自带的 4.2.3，无需单独安装 |
| Ninja | 任意 | 本机用 VS 自带的 1.13.2；没有则用 `build-vs.bat` |
| 第三方库 | 无 | 仅链接系统库 `user32` / `gdi32` |

构建脚本自动完成：`vswhere` 定位 VS → 找 `vcvars64.bat` → 初始化 MSVC 环境 → PATH 里没有 `cmake`/`ninja` 时回退到 VS 内置副本。

### 依赖与工具链问题记录

切换到 CMake 过程中踩到的问题，均已解决并固化在脚本/CMakeLists 里：

| 现象 | 原因 | 处理 |
| --- | --- | --- |
| `cmake` 命令不存在 | 本机只装了 VS，CMake/Ninja 在 `%VSINSTALL%\Common7\IDE\CommonExtensions\Microsoft\CMake\` 下，不在 PATH | `build.bat` 先查 PATH，再回退到 VS 内置副本；找不到才报错 |
| Ninja 配置时报 `No CMAKE_CXX_COMPILER could be found` | Ninja 不自带环境初始化，进程里没有 `cl.exe` | 配置前 `call vcvars64.bat`；或用 VS 生成器（自带工具链定位） |
| `-G "Visual Studio 17 2022"` 打不开本机工程 | 本机是 VS 18，生成器名是全新的 `Visual Studio 18 2026`，CMake ≤ 3.31 不认识 | 主路径用 Ninja；`build-vs.bat` 用 VS 生成器，注释里写明版本依赖 |
| 批处理输出乱码 / 报 `'L' 不是内部或外部命令`、`'3.' 不是内部或外部命令` | `.bat` 被写成 UTF-8 中文注释，cmd 按 OEM 代码页（936）解析，字节被拆坏 | 批处理一律保持 **纯 ASCII + CRLF**，中文只出现在 Markdown 源码里 |
| 批处理报 `. was unexpected at this time.` 且没有任何输出 | `if (...)` 块内的 `echo` 文案里有未转义的括号，如 `(Visual Studio generator)`，把块提前闭合 | 块内文案去掉裸括号；确需保留时写 `^(` `^)` |
| 编译出现大量 `warning C4530: 使用了 C++ 异常处理程序，但未启用展开语义` | CMake 用 Ninja 生成 MSVC 编译命令时没有带 `/EHsc` | 两个 target 显式加 `/EHsc` |
| 中文字符串字面量告警 C4819 | MSVC 默认按本地代码页读源文件 | 显式 `/utf-8` |
| Debug/Release 产物互相覆盖 | 多配置生成器会把 `<Config>` 子目录追加到 `RUNTIME_OUTPUT_DIRECTORY` | 只设通用 `RUNTIME_OUTPUT_DIRECTORY`：Ninja 出 `build\STGMapEditor.exe`，VS 出 `build-vs\Release\...` |
| 只有编辑器仓库时找不到引擎 | 三个仓库平级，没有统一的 superbuild | 编辑器 CMakeLists 用 `CEC_ROOT`（默认 `../CreatorEngineCore`）引入引擎，`-DCEC_ROOT=` 可覆盖 |

构建产物：`build\STGMapEditor.exe`（编辑器）、`build\bin\cec_selftest.exe`（无界面自检）、`build\CreatorEngineCore\cec_core.lib`（引擎静态库）。

- 界面文字走 GDI，字体按 `Microsoft YaHei UI → Microsoft YaHei → SimHei → Segoe UI` 顺序探测，缺字体时自动降级。
- 生成的 exe 直接双击即可，`stg_editor_log.txt` 为运行日志。

### 命令行参数

```
STGMapEditor.exe [--width 1440] [--height 860] [--seed 20261213] [--tool 0-3] [--lang zh|en] [--aa 0|1] [--fps 120]
STGMapEditor.exe --shot preview.png      # 无窗口渲染一帧并输出 PNG
STGMapEditor.exe --bench 3               # 取消帧率限制跑 3 秒，输出帧耗时/分阶段耗时统计
STGMapEditor.exe --selftest              # 核心逻辑自检（地形/行政区/物体/存读档）
cec_selftest.exe                         # 同一个自检的独立入口，适合 CI
```

`--bench` 输出示例（本机 i7-14700KF，1440×860）：

```
[bench] frames=296 avg=10.16ms p50=10.06 p95=10.69 max=20.21 fps=98.4
[bench] stage: scene=7.81ms ui=1.93ms present=0.39ms
```

软光栅的性能调优都靠这个基准验证，单帧 **44 ms → 10.2 ms**（≈98 fps）：

| 手段 | 说明 |
| --- | --- |
| 多线程光栅化 | `TaskPool`（持久线程池，16 工作线程）：裁剪完成的三角形按**屏幕水平条带**并行光栅化，条带互不重叠所以不需要任何锁 |
| 并行像素 pass | 天空填充、色调映射输出、FXAA（亮度预计算 + 方向滤波）都按行分块并行 |
| 覆盖层不再是几何 | 行政区地面色块改成逐像素采样覆盖图，省掉一整条填充 pass（约 4 ms），代价与边界复杂度无关 |
| 面板做不透明 | UI 面板底色改成不透明色，填充走「直接写字节」快路径；混合从浮点改定点 |
| 绘制顺序 | 底平面在地形之后绘制，整屏像素被早深测直接刷掉 |
| 覆盖层材质 | 行政区填充用无光照材质（顶点色里烘焙坡度明暗） |
| 逐像素近似 | 雾用 `x/(1+x)` 近似 `1-exp(-x)`、色调映射预烘焙 4096 级查找表 |

## 操作

| 操作 | 说明 |
| --- | --- |
| 右键拖动 | 旋转视角 |
| 中键拖动 / Alt+左键 | 平移视角 |
| 滚轮 | 缩放 |
| `W` `A` `S` `D` / `Q` `E` | 平移 / 升高降低相机焦点 |
| `1` `2` `3` `4` | 切换 地形 / 行政区 / 几何体 / 光源 工具 |
| 左键 | 使用当前工具（雕刻、涂绘、放置物体、选中并拖动；光源工具下只选中） |
| 左键拖动 | 物体工具：拖 gizmo 轴做移动/旋转/缩放（`Shift` 吸附到 1 单位 / 15°）；光源工具：拖动选中的点光源 |
| 面板数值框 | 点击后直接输入数字，回车提交、Esc 取消 |
| Shift + 左键 | 雕刻反向、擦除行政区、新建点光源 |
| `[` `]` | 缩小/放大笔刷 |
| `F` | 相机聚焦到光标处 |
| `G` / `R` / `H` | 行政区图层 / 光源可视化 / 编辑网格 显隐 |
| `Ctrl+Z` / `Ctrl+S` / `Ctrl+O` | 撤销 / 保存 / 读取 |
| `Delete` | 删除选中几何体或点光源 |
| `F2` | 中英文界面切换（等同右上角语言下拉框） |
| `F12` | 截图 |

## 本地化（i18n）

- 文案集中在 `src/I18n.cpp` 的两张表 `kZh` / `kEn` 里，索引与 `src/I18n.h` 的 `enum class Str` 一一对应；`static_assert` 保证表长与枚举同步，漏加文案会直接编译失败。
- 取值统一用 `tr(Str::X)`，带格式化的用 `trf(Str::X, ...)`（表里写 `%d` / `%.1f` 等）。
- 语言优先级：`--lang zh|en` > 系统 UI 语言（`GetUserDefaultUILanguage`，中文系统 → 中文，其余 → 英文）；运行期可用右上角下拉框（`Ui::dropdown`，浮层由 `Ui::drawPopups` 在帧尾绘制）/ `F2` 切换。
- 布局不写死宽度：顶栏按钮、工具按钮的宽度都由 `ui_.textWidth()` 测量后摆放，中英文都可完整显示。
- 新增语言：在 `Lang` 枚举加一项、在 `I18n.cpp` 加一张同长度表、`tableFor()` 里加一个分支即可。

## 已修复问题记录

| 现象 | 根因 | 处理 |
| --- | --- | --- |
| 双击启动后左侧/顶栏按钮只有底色、没有文案（`--shot` 截图却正常） | `Ui` 缓存了窗口的 HDC，而窗口尺寸变化（含 DPI 缩放）时窗口会重建 DIB+HDC，缓存的旧 DC 让 `TextOutW` 全部静默失败 | `Ui::beginFrame` 每帧接收当前 HDC；字体按可用性探测降级 |
| 右键旋转视角后很快整屏只剩天空 / 什么都看不见 | 每帧的 `fillSkyGradient` 只重置颜色、**没重置深度缓冲**；第二帧起所有不透明几何体都被上一帧的深度剔除，相机一动连覆盖层也被剔掉 | `fillSkyGradient` 内一并把深度重置为远值；`--shot` 单帧模式掩盖了这个 bug，已改为按真实多帧路径验证 |
| 旋转到接近水平时相机钻进山体，地形被背面剔除后整屏空白 | 俯仰角下限是负值（-0.15 rad），且相机高度不受地形约束 | 俯仰角限制在 `[0.05, 1.45]`；每帧 `clampCamera()` 保证视点高于所在地表 10 m；`Mat4::lookAt` 增加视线与 up 平行时的退化保护 |
| 鼠标拖动视角「不平滑」，但 FPS 看着不低 | ① 鼠标消息约 125 Hz、渲染帧率与它不同步，直接把每帧累积的 `delta` 一次性吃掉就会出现一帧大、一帧小的台阶；② 帧间隔用 `Sleep(16.6-耗时)` 控制，Windows 的 Sleep 粒度（默认 15.6 ms）让实际帧间隔忽长忽短 | ① 增量先累积，再按 30 ms 时间常数指数摊到多帧（`drainSmoothed`）；② 帧节奏改成「周期对齐 + 粗睡 + 1.5 ms 自旋补齐」，帧间隔稳定在目标值 |
| 行政区边界是一圈直角台阶 | 边界直接按格子边挤竖直缎带，格子是 4 m 的方格子 | 改用 marching squares 在格子中心网格上提等值线、链接成闭合环，再 Chaikin 细分 3 次，最后沿平滑折线挤出缎带 |
| 软光栅单帧 61 ms（1440×860） | 底平面先画（整屏着色后又被地形覆盖）、区域覆盖层走全套光照、雾用 `expf`、色调映射逐像素算 sqrt | 底平面改到地形之后（早深测直接刷掉）、覆盖层改无光照 + 顶点色烘焙坡度、雾用 `x/(1+x)` 近似、色调映射改 4096 级查找表；另加 `--bench` 便于持续验证 |
| 地面材质/边界仍有锯齿 | 软光栅 1 采样，边界缎带与地形轮廓只能在整数像素上跳变 | 帧尾加轻量 FXAA（只处理高对比像素，方向加权平均），可用「画面抗锯齿」开关或 `--aa 0` 关闭 |
| 双击启动会额外弹一个黑色控制台窗口 | 可执行文件是 CONSOLE 子系统（要 printf 输出） | 改为 `add_executable(... WIN32)` + `wWinMain`；命令行模式（`--shot/--bench/--selftest/--help`）按需 `AttachConsole` 或沿用重定向的 stdout |
| 浮层（下拉框/调色盘）展开时，点击会同时命中下面的控件 | 立即模式 UI 里浮层在帧尾绘制，之前绘制的控件已经消费了同一次 press | 新增「有效按下」`press_`：光标在浮层内时控件忽略本次按下 |
| 点一下光源，灯就闪到光标下方的地面上 | 按下即置 `dragging = true`，同一帧就把灯位置覆盖成 `光标落点 + 高度` | 改为「按下只抓取」，累计移动 > 4px 才算拖动，并保持按下时的相对偏移，纯点击不改变位置 |
| 行政区地面色块仍有格子台阶 | 填充是按 4 m 格子铺的四边形，边界天然是阶梯；只平滑边界线不够 | 填充改为与边界共用同一条平滑轮廓：按区域半径自适应生成「同心环三角带」，三角形尺寸 ≈ 1 个格子以免穿进地形；贴地图边缘的行政区靠 contour 采样网格外扩一圈闭合；材质加 `depth_bias` 防止被地形微小凸起戳穿 |
| 物体工具下点空地就多一个物体 | 面板没有「不选类型」状态，`place_kind_` 恒有值，左键空地必然放置 | 增加 `place_enabled_`：默认不放置（此时左键只选中/取消选中），点选类型进入放置、再点一次取消；画布提示与放置范围圈同步变化 |

## 场景文件格式

`stg_demo_map.stgmap` 为逐行文本：

```
cec_scene 2
grid 128 128 4
heights 16641
 <逐行浮点高度>
regiondefs 5
<id> <visible> <r> <g> <b> <name>
cells 16384
 <逐行格子归属 id，0 表示未划分>
objects 8
<id> <kind key> <px py pz> <rx ry rz> <sx sy sz> <r g b>   (v1 只有 rotY，读取时仍兼容)
sun <dx dy dz> <r g b> <intensity>
lights 2
<px py pz> <r g b> <intensity> <radius>
```

## 源码结构

```
src/EditorApp.h/.cpp        应用生命周期、主循环、布局、输入分发
src/EditorAppTools.cpp      各工具的笔刷/放置/拾取逻辑、撤销、存读档、截图
src/EditorScene.cpp         3D 渲染（天空、地面、地形、网格、对象、行政区、Gizmo）
src/EditorPanels.cpp        顶栏/左栏/右栏/底栏与画布叠加文字
src/EditorSections.cpp      左栏各工具参数面板（地形/行政区/几何体/光源）
src/Ui.h/.cpp               立即模式 UI：直接写 BGRA 缓冲区，文字走 GDI（支持中文）
src/I18n.h/.cpp             中英文案表、语言切换与系统语言探测
src/main.cpp                命令行解析
CMakeLists.txt              CMake 构建定义（引入 ../CreatorEngineCore，产出编辑器）
CMakePresets.json           vs / ninja-release 两个 preset，供 IDE 直接导入
build.bat                   CMake + Ninja + MSVC 一键构建（自动定位 VS/cmake/ninja）
build-vs.bat                CMake + Visual Studio 生成器，产出 .sln 用于调试
run.bat                     编译并启动
```

## 已知取舍

- 渲染为 CPU 软件光栅 + 多线程；128×128 地形在 1440×860 下约 **10.2 ms/帧（≈98 fps）**（`--bench` 实测，见上文）。后续换 GPU 后端只需替换 `Rasterizer` 的实现。还能再压的方向：地形 LOD/视锥剔除、SIMD 光栅化、三角形变换阶段也并行。
- 撤销目前是整张地形/行政区快照，粒度按「一次笔刷笔画」；更大规模应改为脏区块差分。
- 行政区只存格子 id，没有地块多边形拓扑；导出给游戏逻辑时需要再生成边界折线（`RegionMap` 已有边界检测逻辑可复用）。
| 行政区覆盖层不跟随地形、出现穿模/悬空 | `RegionMap` 只在格子变化时重建，地形被雕刻/撤销/读档后覆盖层顶点高度没更新 | `Terrain` 每次高度变化递增 `version()`，`RegionMap::rebuildIfDirty` 发现版本不同就重建；覆盖层本身也改成贴合地形的平滑三角带 + `depth_bias` |
| 物体只能沿地面拖，不能按轴变换/精确输入 | 之前只有面板滑块 + 沿地面拖动 | 增加「移动/旋转/缩放」三模式 gizmo（三轴箭头 / 三轴圆环 / 三轴方块），射线与轴求最近点做约束拖动；`SceneObject` 改为三轴欧拉角，场景格式升到 v2（兼容读 v1）；面板加数值输入框（`Ui::numberField` + `WM_CHAR`） |
| 地形陡峭处行政区覆盖层穿模 | ① `Terrain::worldHeight` 用**双线性插值**，而渲染网格每格是**两个平面三角形**，陡峭格子上两者差出好几米；② 更根本的是「贴地色块用独立几何近似地表」这个做法本身：三角形越大、地形越陡、地图越大，误差就越大，靠抬升量和深度偏移只是掩盖 | 分两步根治：先把 `worldHeight` 改成与渲染三角化完全一致的插值；再把**地面色块从几何改成数据**——行政区烘焙成预乘 RGBA 覆盖图（2×2 纹素/格 + 两次盒式模糊），渲染时在地形着色阶段逐像素采样调制反照率。与地形共用同一张表面 → **结构上不可能穿模**，且开销只与可见像素数有关，与地图尺寸、边界复杂度无关。`fillMesh` 整条 pass 已删除 |
| 帧数只有 20 出头（单帧 44 ms） | 光栅化与全屏 pass 全是单线程；行政区填充的三角形数量过多（约 5 万个细碎三角形）；UI 面板走浮点混合 | 加 `TaskPool` 持久线程池：三角形按屏幕条带并行光栅化，天空/色调映射/FXAA 按行分块并行；填充环数与边界采样按「≤1 格」自适应；面板改不透明色（走写字节快路径）+ 定点混合；帧率上限提到 120（`--fps` 可调），实测 12.6 ms/帧 ≈ 79 fps |
