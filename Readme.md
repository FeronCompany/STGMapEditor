# STGMapEditor

PDCreator 地图编辑器 Demo（基于 `CreatorEngineCore`，纯 C++17 + Win32，无第三方依赖）。

## 已实现功能

| 模块 | 说明 |
| --- | --- |
| 地形 | 128×128 格（512×512 米）高度场；抬升/压低/平滑/压平/噪波 五种笔刷，可调半径与强度，Shift 反向；程序化随高度与坡度着色（沙地/草地/岩石/雪线）；随机丘陵生成；单帧可撤销栈（24 步） |
| 行政区划 | 独立于地形的格子图层；圆形笔刷涂绘、Shift 擦除；自动配色新建行政区；**地面色块不是独立几何**，而是烘焙成「RGBA 覆盖图 + 到边界距离场」，渲染时逐像素采样调制地表反照率——与地形共用同一表面，所以陡坡/大地图都不会穿模；着色随镜头缩放变化：**拉远时整块实色**（区块边界清晰），**拉近时只在边界带内着色**且越靠边界越浓、内部渐透明（距离按**表面距离**算，陡坡同样会淡）；边界沿等值线 + Chaikin 平滑加密后生成**贴着地表的 2 m 宽色带**（与区块同色，随山体起伏）；右侧面板实时统计面积；`G` 切换图层显隐 |
| 物体 | 立方体/球/圆柱/圆锥/棱锥/圆环；**可处于「不放置」状态**（默认，此时左键只选中/拖动，不会误放），点选类型才会进入放置模式、再点一次取消；点击已选中物体显示**变换 gizmo**（移动=三轴箭头、旋转=三轴圆环、缩放=三轴方块），拖轴变换、Shift 吸附；面板里的位置/旋转/缩放都是**可直接输入的数值框**（点击输入，回车提交，Esc 取消，首次输入自动覆盖原值） |
| 光照 | 平行光（方位角、高度角、强度、色温预设 + **调色盘**，随太阳角度改变天空与雾色）+ 可增删的点光源（强度、半径、颜色调色盘）；太阳方向箭头、点光源影响范围可视化。点光源交互遵循「一次点击一个动作」：左键点击只选中、按住拖动才移动、Shift+左键新建 |
| 画面 | 内置轻量 FXAA 抗锯齿（可开关），消除地形/边界/物体轮廓的锯齿；GUI 子系统，双击启动不弹控制台窗口 |
| 场景 IO | `Ctrl+S` 保存 / `Ctrl+O` 读取 `stg_demo_map.stgmap`（纯文本，可读可 diff） |
| 界面多语言 | `locales/*.lang` 配置文件按语言分类保存文案，插件式扫描加载；右上角下拉框或 `F2` 实时切换，`--lang zh|en` 指定启动语言；新增语言只需向 `locales/` 放入语言文件，缺失键自动回退英文 |
| 边界平滑 | 行政区边界用 marching squares 提取等值线 + Chaikin 三次细分，得到平滑闭合曲线而非格子台阶 |
| 交互手感 | 鼠标增量按 30 ms 时间常数摊到多帧 + 固定周期帧节奏（Sleep 粗睡 + 1.5 ms 自旋补齐），消除「一帧大、一帧小」的顿挫 |
| 截图 | `F12` 输出 `screenshot.png`；`--shot <path>` 无窗口渲染一帧后退出，便于 CI 生成预览图 |

## 构建与运行

构建系统采用 **CMake（CMakeLists 驱动，Ninja/MSBuild 后端）**，本机不需要额外装编译器或第三方库。

### 首次初始化（自动获取引擎依赖）

本仓库依赖同级仓库 `CreatorEngineCore`（两个仓库平级，不做成 git submodule）。新克隆本仓库后：

```bat
init.bat                  :: 初始化开发环境：自动克隆 ../CreatorEngineCore
build.bat                 :: 已内置调用 init.bat，直接构建即可
```

- `init.bat` 是幂等的：若 `../CreatorEngineCore/CMakeLists.txt` 已存在则直接跳过，否则执行 `git clone https://github.com/FeronCompany/CreatorEngineCore.git ../CreatorEngineCore`。
- 环境变量可覆盖默认行为：`CEC_REPO_URL` 指定引擎仓库地址（镜像/私有源），`CEC_ROOT` 指定引擎目录。
- `build.bat`、`build-vs.bat`、`run.bat` 都会先自动执行 `init.bat`；直接使用纯 CMake 命令时请先运行一次 `init.bat`，或用 `-DCEC_ROOT=<path>` / 环境变量 `CEC_ROOT` 指向已有引擎目录。

```bat
build.bat                 :: CMake + Ninja + MSVC → build\STGMapEditor.exe（日常用这个）
build.bat Release package :: 构建并把安装目录打成 zip → build\dist\STGMapEditor-<version>-win64.zip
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

::: 打发布包（等价于 build.bat Release package）
cmake --build build --target package
```

也可用 `CMakePresets.json`（`vs` / `ninja-release` 两个 preset），VS Code 的 CMake Tools 与 Visual Studio 都能直接导入。

### IntelliSense（compile_commands.json）

Ninja 构建会自动导出 `build\compile_commands.json`（`CMAKE_EXPORT_COMPILE_COMMANDS=ON`，只有单配置生成器支持）。这份 DB 由 `build.bat` / `ninja-release` preset 在 configure 阶段刷新，**同时包含 `add_subdirectory` 引入的 `CreatorEngineCore` 源文件**（编译参数与其独立构建完全一致），所以多个仓库共用一份，不需要额外合并脚本。

- 多仓库工作区 `../world_creator.code-workspace` 的 `settings`、以及 `CreatorEngineCore/.vscode/settings.json`、本仓库 `.vscode/settings.json` 都指向这份 DB。
- `C_Cpp.default.compilerPath` 显式写成 `cl.exe` 的绝对路径：VS Code 通常不是从「VS 开发者命令提示」启动的，PATH 里没有 `cl.exe`，缺这一项时 MSVC 系统头（`<string>` / `<vector>` 等）全部解析失败。升级 VS / MSVC 工具集后只需改这一行的版本号。
- `build-vs.bat`（Visual Studio 生成器 + MSBuild）**不产出** DB，这是 CMake 的限制：需要 IntelliSense 时先跑一次 `build.bat`。
- 新增源文件后不必手工维护 DB，重新执行 `build.bat`（configure 阶段会重写）即可。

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
| 只有编辑器仓库时找不到引擎 | 三个仓库平级，没有统一的 superbuild | 编辑器 CMakeLists 用 `CEC_ROOT`（默认 `../CreatorEngineCore`，也读取同名环境变量）引入引擎，`-DCEC_ROOT=` 可覆盖；`init.bat` 负责自动克隆引擎，`build.bat` / `build-vs.bat` / `run.bat` 自动调用它 |
| 引擎改成 DLL 后大量 `warning C4251: ... 需要有 dll 接口` | 导出类内嵌 `std::vector` / `std::string` 等标准库成员，MSVC 默认提示其类型未导出；标准库由共享 CRT 统一管理，跨模块安全 | 头文件用 `cec/core/Export.h` 的 `CEC_CORE_API` 标注导出符号，`cec_core` 目标以 PUBLIC 选项加 `/wd4251` 并传给使用方 |
| 解压后的编辑器换目录打不开（缺 `cec_core.dll`） | Windows 按 exe 所在目录（而非 PATH/源码树）查找 DLL，旧构建把 DLL 留在子目录 | CMake 将 `cec_core.dll`、`STGMapEditor.exe`、`cec_selftest.exe` 输出到同一目录；CPack zip 把 exe + DLL + VC 运行时平铺打包 |

构建产物：`build\STGMapEditor.exe`（编辑器）、`build\cec_core.dll`（引擎 DLL，与 exe 同目录）、`build\cec_selftest.exe`（无界面自检）、`build\CreatorEngineCore\cec_core.lib`（导入库）。

- 界面文字走 GDI，字体按 `Microsoft YaHei UI → Microsoft YaHei → SimHei → Segoe UI` 顺序探测，缺字体时自动降级。
- 生成的 exe 直接双击即可，`stg_editor_log.txt` 为运行日志；用户偏好保存在系统文档库下 `PDCreator/stg_editor_settings.txt`。

### 发布包（zip）

`build.bat Release package`（或 `cmake --build build --target package`）通过 CPack 生成 `build\dist\STGMapEditor-<version>-win64.zip`。解压后是一个自包含的顶层目录：

```
STGMapEditor-0.1.0-win64/
  STGMapEditor.exe
  cec_core.dll
  vcruntime140*.dll / msvcp140*.dll / concrt140.dll   (MSVC 运行时，随包部署)
```

- 引擎核心 `CreatorEngineCore` 以 `cec_core` **DLL** 目标构建，CMake 将其输出目录与编辑器 exe 对齐，Windows 加载器按 exe 所在目录找到 `cec_core.dll`；包内没有绝对路径依赖。
- 整个安装目录可以解压到任意位置、整体移动或改名后直接双击 `STGMapEditor.exe` 运行，不需要 PATH 或单独安装 VC Redist。
- 新的对外符号需要在头文件用 `CEC_CORE_API` 标记（宏定义见 `CreatorEngineCore/include/cec/core/Export.h`）。

### 命令行参数

```
STGMapEditor.exe [--width 1440] [--height 860] [--seed 20261213] [--tool 0-3] [--lang zh|en] [--aa 0|1] [--fps 120] [--cam 305] [--cam-target x y z] [--cam-pitch rad]
STGMapEditor.exe --shot preview.png      # 无窗口渲染一帧并输出 PNG
STGMapEditor.exe --bench 3               # 取消帧率限制跑 3 秒，输出帧耗时/分阶段耗时统计
STGMapEditor.exe --selftest              # 核心逻辑自检（地形/行政区/物体/存读档）
cec_selftest.exe                         # 同一个自检的独立入口，适合 CI
```

`--bench` 输出示例（本机 i7-14700KF，1440×860）：

```
[bench] frames=469 avg=6.41ms p50=6.24 p95=7.07 max=82.65 fps=156.1
[bench] stage: scene=4.17ms ui=1.90ms present=0.33ms   # --bench 关 vsync，上屏走 GDI 回退路径，故 UI 记的是 GDI 耗时；交互模式（vsync 开、DXGI 上屏）UI 为 0.13 ms
```

软光栅的性能调优都靠这个基准验证，单帧 **44 ms → 9.3 ms**（≈108 fps）：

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

- 文案集中在 `src/i18n/I18n.cpp` 的两张表 `kZh` / `kEn` 里，索引与 `src/i18n/I18n.h` 的 `enum class Str` 一一对应；`static_assert` 保证表长与枚举同步，漏加文案会直接编译失败。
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
src/app/main.cpp            命令行解析与程序入口
src/app/EditorApp.h/.cpp    应用生命周期、主循环、布局、输入分发、用户设置
src/editor/EditorAppTools.cpp 各工具的笔刷/放置/拾取逻辑、撤销、存读档、截图
src/editor/EditorGizmo.cpp  物体/光源变换 gizmo（移动/旋转/缩放）
src/editor/EditorScene.cpp  3D 渲染（天空、地面、地形、网格、对象、行政区、悬停高亮）
src/panels/EditorPanels.cpp 顶栏/左栏/右栏/底栏与画布叠加文字
src/panels/EditorSections.cpp 左栏各面板参数（地形/行政区/物体/光源）
src/ui/Ui.h/.cpp            立即模式 UI：直接写 BGRA 缓冲区，文字走 GDI（支持中文）
src/i18n/I18n.h/.cpp        中英文案表、语言切换与系统语言探测
CMakeLists.txt              CMake 构建定义（引入 ../CreatorEngineCore，产出编辑器、cec_core.dll 与 zip 发布包）
CMakePresets.json           vs / ninja-release 两个 preset，供 IDE 直接导入
.vscode/settings.json       IntelliSense 配置，指向 build\compile_commands.json
init.bat                    初始化开发环境（自动克隆 ../CreatorEngineCore，支持 CEC_ROOT / CEC_REPO_URL）
build.bat                   CMake + Ninja + MSVC 一键构建（自动定位 VS/cmake/ninja，第二参数 package 同时打包）
build-vs.bat                CMake + Visual Studio 生成器，产出 .sln 用于调试
run.bat                     编译并启动
```

## 已知取舍

- 渲染为 CPU 软件光栅 + 多线程；128×128 地形在 1440×860 下约 **9.3 ms/帧（≈108 fps）**（最重视角约 19 ms，见下）（`--bench` 实测，见上文）。后续换 GPU 后端只需替换 `Rasterizer` 的实现。还能再压的方向：地形 LOD/视锥剔除、SIMD 光栅化、三角形变换阶段也并行。
- 撤销目前是整张地形/行政区快照，粒度按「一次笔刷笔画」；更大规模应改为脏区块差分。
- 行政区只存格子 id，没有地块多边形拓扑；导出给游戏逻辑时需要再生成边界折线（`RegionMap` 已有边界检测逻辑可复用）。
| 行政区覆盖层不跟随地形、出现穿模/悬空 | `RegionMap` 只在格子变化时重建，地形被雕刻/撤销/读档后覆盖层顶点高度没更新 | `Terrain` 每次高度变化递增 `version()`，`RegionMap::rebuildIfDirty` 发现版本不同就重建；覆盖层本身也改成贴合地形的平滑三角带 + `depth_bias` |
| 物体只能沿地面拖，不能按轴变换/精确输入 | 之前只有面板滑块 + 沿地面拖动 | 增加「移动/旋转/缩放」三模式 gizmo（三轴箭头 / 三轴圆环 / 三轴方块），射线与轴求最近点做约束拖动；`SceneObject` 改为三轴欧拉角，场景格式升到 v2（兼容读 v1）；面板加数值输入框（`Ui::numberField` + `WM_CHAR`） |
| 地形陡峭处行政区覆盖层穿模 | ① `Terrain::worldHeight` 用**双线性插值**，而渲染网格每格是**两个平面三角形**，陡峭格子上两者差出好几米；② 更根本的是「贴地色块用独立几何近似地表」这个做法本身：三角形越大、地形越陡、地图越大，误差就越大，靠抬升量和深度偏移只是掩盖 | 分两步根治：先把 `worldHeight` 改成与渲染三角化完全一致的插值；再把**地面色块从几何改成数据**——行政区烘焙成预乘 RGBA 覆盖图（2×2 纹素/格 + 两次盒式模糊），渲染时在地形着色阶段逐像素采样调制反照率。与地形共用同一张表面 → **结构上不可能穿模**，且开销只与可见像素数有关，与地图尺寸、边界复杂度无关。`fillMesh` 整条 pass 已删除 |
| 帧数只有 20 出头（单帧 44 ms） | 光栅化与全屏 pass 全是单线程；行政区填充的三角形数量过多（约 5 万个细碎三角形）；UI 面板走浮点混合 | 加 `TaskPool` 持久线程池：三角形按屏幕条带并行光栅化，天空/色调映射/FXAA 按行分块并行；填充环数与边界采样按「≤1 格」自适应；面板改不透明色（走写字节快路径）+ 定点混合；帧率上限提到 120（`--fps` 可调），实测 12.6 ms/帧 ≈ 79 fps |
| East_March 拉远就显得发白、其它三个区正常 | 区块色被往白色里混了 55%，压在明亮沙地上几乎同色；另两个区（蓝/紫）与地形色差大所以正常 | 覆盖图直接用区块本色并压暗 0.8，强度 0.62 → 0.75；所有区块在远景下都能分辨 |
| 拉近 East_March 明显掉帧 | 那个机位地形几乎填满屏幕（掠射视角），像素覆盖与 overdraw 远高于默认视角：实测同一分辨率下最重视角 16~19 ms，默认 6.5 ms | 光栅器做了 6 项优化：顶点变换/裁剪按三角形分块并行（各线程私有队列、按序拼接，混合顺序不变）、裁剪前快速剔除、按行求真实跨度替代包围盒扫描、丢弃不足 1 像素的碎三角形、地形单面背面剔除、远景跳过距离场采样。最重视角 19 → 16.3 ms，默认 10 → 6.5 ms；剩余瓶颈是掠射视角的像素覆盖，需地形 LOD / 视锥剔除才能再降 |
| 编辑器一进就崩（`0xC0000005`，故障指令写 `400.0f`） | 上一轮为了「拉远时省一次距离场采样」，把 `sampleOverlay` 的 `out_distance` 改成可传 `nullptr`，但只给「越界早退」分支加了判空，**正常分支仍无条件 `*out_distance = 400.0f`**。`far_blend ≥ 0.995`（相机距离 ≳ 330 m）时才传空指针，所以默认视角正常、一拉远就整屏每像素往空指针写 | 改为「局部变量 `d` 累好后统一判空写回」，所有写入都判空；最远视角（`--cam 700`）与滚轮外拉均验证通过 |
| 崩溃后无从定位 | 只有 `stg_editor_log.txt`（缓冲输出，崩溃即丢）与 Windows 事件日志 | 入口安装 `SetUnhandledExceptionFilter`，把异常码与故障地址追加写入 `crash_log.txt`（立即 flush）；同时 `Ui::colorPicker` 在浮层打开期间每帧刷新颜色指针，避免底层容器重分配后悬空
| 行政区边界是一堵「垂直的墙」 | 边界几何是按格子边挤出的竖直缎带（高 1.1 m 的墙），陡坡上像栅栏 | 改为屏幕空间等宽折线：折线点逐个取地形高度、再按 ≤0.9 m 加密，绘制时用「像素宽度」而不是「世界宽度」（宽度不随坡度和朝向变化），并叠三层（暗描边 6px / 区色 4px / 白芯 2px）保证清晰；深度偏移 2~3 m 避免被地表细微起伏咬断，真正挡在前面的山脊仍会正确遮挡 |
| 希望滑块能直接输入数值 | 原先滑块只支持拖动，精确值只能慢慢挪，且改不到范围外还好、改到范围外也没有保护 | `Ui::slider` 右上角内嵌数值输入框（复用 `numberField`）：点击键入、回车提交、Esc 取消，输入值统一 `clamp(lo, hi)`；所有面板的滑块一次性获得该能力 |
| 边界想有实际宽度且与区块同色 | 之前是屏幕空间矢量线（宽 1~2 px、白色芯），只保证“看得见”，没有地图书上的色带感 | 改为**贴地 2 m 色带**：折线加密到 ≤0.5 m、逐点取地形高度生成四边形带（宽 `RegionMap::kBorderWidth`），颜色用区块本色略微提亮，材质无光照 + 0.6 m 深度偏移避免共面闪烁
| 蒙版外缘与 2 m 色带之间有色差 | 蒙版用「压暗的区块色 + 0.75 强度」，色带用「提亮的区块色 + 无光照」，两者颜色与着色方式都不同，接缝处必然出现一圈断层 | 统一成同一套：蒙版颜色改为与色带完全相同（`color*1.02+0.06` 的线性值），强度 0.92，色带改为**正常光照**（顶点取地形法线），于是边界处两者是同色同光照，接缝消失 |
| 拉近时区块「突然」从蒙版变成透明 | 之前是「带状结果」和「整块结果」之间用 `far_blend` 插值，`smoothstep(...)²` 让它在 240~320 m 之间几乎瞬间切换 | 去掉硬切换：只保留一个连续变量「边界带宽度」，随相机距离从 `0.2·dist` 平滑增长到 340 m（`smoothstep(170→470)` 过渡）。带子变宽的同一套公式自然过渡出「整块」，缩放时颜色是渐变的 |
| 陡坡上边界色带生硬、还会断裂 | ① 每段各自算偏移方向，拐角处两条边对不上 → 裂缝；② 偏移量按**水平方向**给，陡坡上色带被压扁、且四边形与地表相交；③ 抬升是固定 0.14 m，陡处被地表起伏咬断 | ① 改成「每个点算一次偏移、相邻四边形**共用顶点**」，物理上不可能有缝；② 偏移方向改为 `cross(地形法线, 走向)`（在切平面内），带宽按**地表距离**算，陡坡不再被压扁；③ 抬升随坡度增加（`0.14 + 0.34·(1-n.y)`） |
| 相邻两个行政区只有一条边界线 | 色带以边界为中心左右各铺一半，两块区的色带互相覆盖，后画的赢 | 色带改为**只向区内铺**：用探针判断哪一侧属于本区（`cells` 归属），整条带子单侧展开 2 m。相邻两块各自向自己一侧铺开，于是能看到两条边界线 |
| 边界色带像「折过的纸」，一块亮一块暗 | 色带顶点法线取的是**最近的网格顶点法线**：同一条带子在 4 m 格子内法线相同、跨格子突变，明暗就成了方块 | 新增 `Terrain::normalAtWorld()`（顶点法线双线性插值，与渲染插值一致），色带法线再向「上」压平 35% —— 明暗沿带子连续变化，颜色看起来是统一的；深度偏移提到 1.2 m 消除残留杂点 |
| 反复旋转/缩放后「拉近也不再有腹地变透明」 | 判据只看 `camera_.distance`（轨道半径）。而相机贴地时 `clampCamera()` 会不断抬高焦点，此时半径可能仍然很大、视点其实已经贴地了 —— 于是"看起来很近、判据认为是远景"，腹地就一直保持不透明 | 判据加兜底：离地高度 < 25 m 时同时用离地高度参与判断；底部状态栏新增 **区域带**（当前带宽，单位 m）实时显示，便于直接核对判据是否合理 |
| 右键旋转时视口中间出现一道「上下半帧对不齐」的撕裂 | 单帧画面本身是完整的（旋转中抓图验证过），问题在**上屏**：GDI `BitBlt` 与桌面合成器（DWM）的合成时机不对齐，合成器读到一半时被我们改写，屏幕上就出现半旧半新的一帧 | `present()` 先 `BitBlt` 再 `DwmFlush()`（顺序反了会把写表面正好排进合成器读取窗口），并按显示器刷新率**严格限制一个刷新周期只上屏一次**（实测上屏间隔稳定 16.6 ms），因为同一周期写两次表面必然有一次落在合成读取过程中——这正是「快速旋转时撕裂」的来源。`--bench` 自动关闭 vsync；顶栏同时显示「FPS 上屏 / 渲染」两个数，避免把 vsync 对齐误看成性能下降 |
| 快速旋转时仍有撕裂 / 上屏性能疑问 | 上屏一直用 GDI `BitBlt`（软件 DIB → 窗口表面）。GDI 拷贝本身不慢（实测 0.4~0.9 ms），但它**没有与刷新同步的上屏通道**，只能靠 `DwmFlush` + 限流「尽量不撞车」，无法从机制上根除；而 DXGI flip-model 的 `Present(1)` 由合成器整帧换入 | 上屏改为 **D3D11 + DXGI flip-model 交换链**（`DXGI_SWAP_EFFECT_FLIP_DISCARD`，2 缓冲，格式 `B8G8R8A8_UNORM` 与我们的 DIB 一致，逐行 memcpy 进 dynamic texture → `CopyResource` → `Present(1,0)`）；`--bench` 仍走 GDI（flip 模型即使 `Present(0)` 也会被队列限速到刷新率，会污染吞吐数据），失败时自动回退 GDI
| 想用 GPU 渲染（原来纯 CPU 软光栅） | `Rasterizer` 只有软件实现，1440×860 下单场景 6.6 ms | 新增 D3D11 后端（`RasterizerGpu.cpp`）：同一套 `drawMesh/drawLine` 调用改为显卡绘制，着色器对齐 CPU 的光照/雾/色调映射/行政区着色层，天空用全屏渐变三角形；失败自动回退 CPU。场景耗时 6.6 → **4.3 ms**，帧率 103 → **~150 fps**（`--bench` 实测，含回读与 UI）
| GPU 画质与 CPU→GPU 流量 | 4x MSAA 之前靠 CPU 端 FXAA（GPU 路径下 FXAA 被跳过，边缘是硬锯齿）；地形每帧都要重建并上传 3.5 MB 顶点 | ① GPU 侧加 **4x MSAA**（`ResolveSubresource` 解析后回读，设备不支持自动退 1x）；② `Mesh` 增加 `revision`，GPU 用 (指针, 修订号, 顶点数) 缓存静态顶点缓冲，命中时连 CPU 顶点展开都省掉。场景 4.30 → **3.95 ms**，整帧 6.68 → **6.24 ms（≈160 fps）** |
| UI 一直由 GDI 逐像素绘制 | `Ui` 的历史实现是「往 BGRA 位图上 blend 像素 + TextOut 刷字」，每帧约 2 ms，且无法与 GPU 渲染的 3D 合成 | 新增 `core::UiRenderer`：字形用「内存 DC + DIB + TextOut」预栅格化进图集，面板/文字/图形统一成四边形批，一次 `Draw`；`Ui` 的 fill/stroke/line/circle/text/textWidth 全部路由到批次，窗口 `present` 在后台缓冲上叠加。**UI 阶段 2.05 → 0.13 ms**，整帧 6.2 → **4.4 ms（≈226 fps）**；`--ui-gdi` 可回退 |
| 默认（GPU UI）下界面整体消失、背景发黑 | ① `Ui` 切到 GPU 批次后不再往位图刷 UI，而 `present()` 里叠加 UI 依赖 `backbufferView()`（后台缓冲 RTV）；该 RTV 为空或交换链路径不同时，UI 就无处可画，面板区只剩黑色背景；② 只判断了 `UiRenderer::init()` 成功，没校验 RTV | ① 启用条件加上 `window_.backbufferView() != nullptr`；② 新增运行时保险：GPU UI 连续 30 帧仍未成功上屏（`presentCount()==0`）就自动 `ui_.setGpuRenderer(nullptr)` 退回 GDI，并在日志里记 `GPU UI produced no frames; falling back to GDI UI` |
| 窗口最大化/缩放后 UI 消失、只剩背景 | `Win32Window::resizePresent()` 释放旧 RTV 并 `ResizeBuffers` 后只重建了上传纹理，没有按新后台缓冲重建 `backbuffer_rtv_`，`presentFrameDxgi()` 因 RTV 为空跳过 `UiRenderer::submit()`；`destroyPresent()` 也漏释放 RTV | `resizePresent()` 在 `ResizeBuffers` 成功后重新 `GetBuffer(0)` 并创建 RTV（失败则回退）；`destroyPresent()` 先释放并置空 `backbuffer_rtv_` |
| 地图中间的方块一直闪烁 | GPU 静态顶点缓冲按 `(顶点指针, revision, 顶点数)` 缓存，但物体网格是**每帧新建的临时 Mesh**：分配器复用同一块内存、revision 恒为 0，于是被误判为「未变化」，顶点缓冲不再更新，画面在旧/新几何之间跳 | 只对 `revision > 0` 的网格启用缓存（地形这类原地复用、重建时自增的），临时网格一律每帧上传 |
