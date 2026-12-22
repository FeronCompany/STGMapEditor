# CreatorEngineCore（core/）

STG 游戏与特化编辑器共用的核心引擎库（纯 C++17，零第三方依赖），已作为 `core/` 子目录并入 `STGMapEditor` 仓库。

当前阶段提供的是「地图编辑器内核」：地形、行政区划图层、几何体场景、光照与一个软件光栅化渲染后端。
上层编辑器（仓库根目录的 `STGMapEditor`）和未来的游戏本体（`STFY`）都复用这里的代码。

## 目录结构

```
include/                     对外头文件（命名空间 cec::core，目录已扁平化）
  Export.h                   DLL 导出宏 CEC_CORE_API（构建 DLL 时 dllexport，使用方 dllimport）
  math/Math.h                Vec2/Vec3/Vec4/Mat4/AABB/Ray，sRGB<->线性色彩辅助
  diagnostics/Log.h          轻量日志：{} 占位符格式化 + LOG_SCREEN_* / LOG_FILE_* 宏
  render/Mesh.h              Vertex/Mesh + 程序化几何体（立方体/球/圆柱/圆锥/棱锥/圆环/平面）
  render/Material.h          材质资产/节点图/HLSL 生成与材质槽数据模型
  render/MaterialLibrary.h   内置只读材质与项目 data/materials/*.mat 材质库
  scene/Terrain.h            高度场地形：雕刻笔刷、双线性采样、射线拾取、法线与地形着色
  scene/RegionMap.h          行政区划图层：格子 ID、笔刷涂绘、边界缎带、面积统计
  scene/World.h              可编辑文档：地形 + 行政区 + 几何体 + 光照 + 存读档
  render/Camera.h            轨道相机（旋转/平移/缩放/屏幕射线）
  render/Rasterizer.h        软件光栅器：近裁剪、Z-Buffer、半透明混合、平行光/点光源、雾
  render/Image.h             无依赖 PNG 写出（用于无窗口截图）
  platform/Window.h          Win32 窗口 + 32bpp DIB 表面 + 键鼠输入
  ui/UiRenderer.h            GPU UI 绘制器（字形图集 + 四边形批）
  concurrency/TaskPool.h     持久线程池
  concurrency/Timer.h        高性能定时器：延迟/周期/异步任务、最小堆调度与主线程派发
  diagnostics/SelfTest.h     无界面自检入口
  script/ScriptValue.h       PD Script 值对象（空值/布尔/整数/浮点/字符串/对象/宿主原生句柄）
  script/ScriptInterpreter.h PD Script 解释器（加载脚本、import 包解析、调用函数、注册宿主函数）
  script/MapScript.h         地图专属脚本 map_{地图文件名}.pdscript 与生命周期钩子管理
src/                         对应实现（按 concurrency / diagnostics / platform / render / scene / ui / script 分组）
```

## 渲染管线要点

- 行主序 `Mat4`，列向量约定 `v' = M * v`。
- 顶点在 CPU 端变换到世界空间后提交，光栅器内部做「`w > 0` + 近平面」双重裁剪，避免跨相机平面的退化三角形。
- 光照在线性空间进行：作者输入的 sRGB 颜色用 `decodeColor()`（γ2.0 近似）转入线性，输出时 `encodeColor()` 还原，热路径不调用 `powf`。
- 光照模型：半球环境光 + 平行光（Lambert + 可选 Blinn 高光）+ 点光源（平方衰减）+ 指数距离雾，最后过一层 ACES 近似色调映射。
- 半透明材质只做深度测试、不写深度，用于行政区划覆盖层。
- `FrameBuffer::fillSkyGradient()` 既填背景也重置深度缓冲，作为每帧的 begin 使用；漏掉深度清理会导致第二帧起所有不透明几何体被上一帧深度剔除（单帧截图模式看不出来，务必用交互路径验证）。
- 相机侧：`OrbitCamera::orbit()` 把俯仰限制在 `[0.05, 1.45]`，`Mat4::lookAt()` 在视线与 up 平行时切换参考上方向，避免视图矩阵退化出 NaN。

## 构建

本模块是纯 CMake 工程，对外暴露一个动态库（DLL）目标 `cec_core`（别名 `cec::core`）和一个自检程序 `cec_selftest`。日常推荐直接在仓库根目录构建（一次出编辑器与引擎）：

```bat
STGMapEditor\build.bat
```

也可以单独构建本目录：

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release   :: 需 MSVC 环境（vcvars64）
cmake --build build
build\bin\cec_core.dll        :: 引擎 DLL，随上层安装包一起部署
build\bin\cec_selftest.exe
```

- 公共头文件中的类/自由函数用 `CEC_CORE_API`（定义在 `include/Export.h`）标记；构建 DLL 时 CMake 定义 `CEC_CORE_EXPORTS` 走 `dllexport`，使用方默认走 `dllimport`。新增对外符号必须加该宏。
- DLL 与使用它的可执行文件需要同一目录：独立构建时放 `build\bin`；被上层 `STGMapEditor` 通过 `add_subdirectory` 引入时由上层改到 exe 同目录，保证整个安装目录可任意移动。
- 仓库根 `CMakeLists.txt` 通过 `add_subdirectory(core ...)` 直接引入本目录，无需额外下载或配置外部路径。

`cec_core` 对使用方公开：`include/` 头文件目录、`cxx_std_17`、系统库链接，以及 MSVC 必需的 `/utf-8`、`/EHsc`、`/wd4251` 编译选项，接入方无需重复声明。新增源文件需要在 `core/CMakeLists.txt` 的 `add_library` 列表里登记。

依赖情况：无第三方库；构建期仅需 MSVC 2017+ 与 CMake 3.21+（VS 2019 之后自带 cmake 与 ninja，`build.bat` 会自动回退使用）。踩坑记录见 `STGMapEditor/Readme.md` 的「依赖与工具链问题记录」。

Ninja/NMake 构建会导出 `build\compile_commands.json`；日常经 `STGMapEditor/build.bat` 构建时，引擎源文件出现在根仓库那份 DB 里，根目录 `.vscode/settings.json` 同时覆盖引擎与编辑器源码（详见 `STGMapEditor/Readme.md` 的「IntelliSense」小节）。

## PD Script

面向 PDCreator 的胶水脚本（`.pdscript`），语法以 `script/test_grammar.pdscript` 为准：

- 支持 `#` 行注释、`package` 声明、`import 包名;`、全局 `var` 变量、`var`/`void` 函数、`class`（字段与方法）、`local` 局部变量、`new Class`、成员访问、方法调用、`return`、`+ - * / %`、比较与 `&& ||` 运算符。
- 支持 `lambda(参数列表) { ... }` 匿名函数表达式：可赋值给局部变量/字段/全局变量、立即调用或作为参数传递；创建时按值捕获当前局部变量与 `this`，返回 `return` 的值，未写 `return` 时返回空值。
- 支持作用域解析语法 `::`：`::fetchObject(...)` 调用系统/宿主原生函数，`pkg::func(...)` 调用指定包内函数，`new pkg::Class` 实例化指定包内的类；`pkg::name` 也可读取该包声明的全局变量。
- `local` 变量是函数调用帧内的局部变量：每次函数调用创建独立的局部作用域，函数返回或异常退出时局部变量随之销毁；若返回值/成员变量持有脚本对象引用，对象本身可继续存活。
- 没有主入口：`loadFile`/`loadSource` 执行顶层声明与顶层语句，宿主通过 `runFunction` 调用脚本函数；`import` 在脚本目录及搜索路径中按文件内 `package 名称;` 匹配解析，容忍循环引用。
- 内置 `LOG_SCREEN_DEBUG/INFO/WARN/ERROR`、`LOG_FILE_DEBUG/INFO/WARN/ERROR`，字符串中的 `{}` 占位符按参数顺序格式化并接入 `Logger`。
- 内置定时器接口（回调参数可以是脚本全局函数名字符串或 lambda 表达式，回调在主线程定时派发时执行）：
  - `SetTimer("callback", interval_seconds)` / `SetTimer(lambda() { ... }, interval_seconds)`：定时任务，按间隔重复执行，返回 `timer_id`。
  - `SetTimeout("callback", delay_seconds)` / `SetTimeout(lambda() { ... }, delay_seconds)`：延迟任务，延迟后执行一次，返回 `timer_id`。
  - `PostAsync("callback")` / `PostAsync(lambda() { ... })`：单次异步任务，在本次脚本调用结束后的主线程定时派发阶段执行一次，返回 `timer_id`。
  - `CancelTimer(timer_id)`：取消尚未执行的定时/延迟/异步任务，返回 `bool`。
  - 脚本卸载或地图脚本重置时会自动取消该解释器创建的全部定时器。
- 宿主通过 `registerNative` 注册原生函数（如 `fetchObject`），参数与返回值使用 `ScriptValue`；原生句柄通过 `ScriptValue::makeNative` 传递，生命周期由宿主管理。
- 错误信息统一为 `文件:行:列: 描述`，可从 `lastError()` 读取；模块加载失败会回滚已注册符号。

### 地图专属脚本

地图专属脚本位于项目根目录 `script/` 下，文件名为 `map_{地图文件名}.pdscript`（地图资源 `maps/physics_simulation.stgmap` 对应 `script/map_physics_simulation.pdscript`），由 `MapScript` 管理生命周期：

- `initMap()`：地图初始化时执行；脚本未定义该函数时跳过。
- `gameStart()`：`initMap()` 执行完毕后立即执行；脚本未定义该函数时跳过，未完成 `initMap()` 前调用会报错。
- `destroy()`：地图析构时执行，随后卸载脚本；重复销毁或脚本缺失时为空操作。
- 加载下一张地图前会先执行旧地图脚本的 `destroy()`；`MapScript::startMap()` 按“加载脚本 -> `initMap` -> `gameStart`”顺序执行。
- 地图脚本缺失视为正常情况；脚本加载或钩子运行时出错会通过 `lastError()` 返回错误并保留模块回滚行为。
- 编辑器地图面板下方提供四个图标按钮：游玩（新建无辅助线的独立窗口）、测试（当前窗口执行且保留辅助标志）、暂停（中断脚本并冻结 `World`/`Actor` 暂停状态，再点恢复）、结束（执行 `destroy` 钩子并按快照恢复地图原状）；暂停与结束对游玩、测试均有效。脚本仅在进入游玩/测试会话时执行，普通编辑加载地图不触发。

## 核心定时器（concurrency/Timer.h）

`Timer::instance()` 提供统一的引擎内核计时器：

- `delay(seconds, callback)`：延迟任务，到期后在主线程执行一次。
- `repeat(seconds, callback)`：定时任务，按周期重复执行，直到 `cancel(id)`。
- `post(callback)`：单次异步任务，立即投递到后台工作线程线程池执行。
- `cancel(id)`：取消任务；周期任务取消后不再触发。
- `pump()`：主线程每帧调用，派发到期的 `delay`/`repeat` 回调，回调执行期间不持锁，可安全调用脚本与修改场景。
- 调度使用按到期时间排序的最小堆（O(log n) 插入），取消采用标记位惰性清理；后台最多 4 个工作线程处理 `post` 异步任务。
- 编辑器主循环已每帧调用 `Timer::instance().pump()`，状态栏临时提示自动恢复、屏幕日志存活时间均已改用延迟任务实现。

## 代码约定

- 命名空间：引擎核心 `cec::core`，游戏内容 `cec::stfy`，编辑器 `cec::editor`。
- 成员变量带尾下划线（`life_of_object_`），方法小驼峰（`init` / `destroy` / `actAsOrdered`）。
- 接口统一返回 `int`，0 表示成功，非 0 表示错误码；日志用 `LOG_FILE_*`（落盘）和 `LOG_SCREEN_*`（仅调试输出）。

## 后续规划

1. 渲染后端抽象：把 `Rasterizer` 抽成 `IRenderBackend`，追加 OpenGL/Vulkan 实现（软件后端保留作为无 GPU 环境与截图参考）。
2. 脚本接入（优先级靠后）：场景对象与工具行为通过脚本扩展，先考虑 Lua 或 WASM，`World::saveScene` 的文本格式已预留可读结构。
3. 地形 LOD / 分块，支持更大尺度的 STG 战场。
4. 关卡逻辑数据（敌人波次、路径、触发区域）并入 `World`。
## 性能

- 光栅化按**屏幕水平条带**多线程并行（`TaskPool`，持久线程池，条带互不重叠故无需加锁）；天空填充、色调映射输出、FXAA 同样按行分块并行。
- 依赖地形的派生数据（行政区覆盖层）通过 `RegionMap::rebuildIfDirty(terrain)` 监听 `Terrain::version()` 自动重建。
- **高度采样必须与渲染三角化一致**：`Terrain::worldHeight` 按网格三角化（每格两个三角形）插值，而不是双线性；否则贴地物体会穿模。
- 参考数据：128×128 地形、1440×860 画布，单帧 12.6 ms（≈79 fps，i7-14700KF）；`STGMapEditor.exe --bench 3` 可复测。
## 地面着色层（Ground Overlay）

「涂在地表上的颜色」（行政区划、选区高亮等）**不要**用独立网格去贴合地形——三角化误差会随坡度与地图尺寸放大，最终必然穿模。引擎提供的是数据层方案：

- `RegionMap` 把格子归属烘焙成 **预乘 RGBA 覆盖图**（`overlayTexels()`，2×2 纹素/格，两次盒式模糊平滑边界）。
- `ShadeEnv::overlay` 携带这张图（指针 + 世界范围 + 强度），`Material::ground_overlay = true` 的网格会在着色阶段逐像素双线性采样并调制反照率。
- 因为和地形共用同一张表面，**结构上不可能穿模**；每像素成本固定（一次双线性采样），与地图尺寸、边界复杂度无关。
- 覆盖图分辨率与格子一一对应，地图扩大时显存线性增长；如需更大规模，可改 uint8 存储或分块按需构建。
### 着色规则（按镜头距离过渡）

- **拉远**（`far_blend → 1`）：整块实色，区块边界清晰，适合总览。
- **拉近**（`far_blend → 0`）：只在边界带内着色 —— `alpha = coverage * (1 - smoothstep(d_surface / band_width))`，边界处最浓、带外完全透明，内部露出地形本身。
- 距离用**表面距离**而不是水平距离：`d_surface ≈ d_xz / n.y`。否则陡坡上「沿坡往上」几乎不增加水平距离，整面峭壁会得到同一个 alpha，看起来就该淡不淡。
- `GroundOverlay::distance` 是「到最近边界的距离场」（`RegionMap` 用倒角距离变换生成，O(N)），`band_width` 由编辑器按 `相机距离 × 0.18` 设置（屏幕上观感宽度大致恒定），`far_blend` 用 `smoothstep((dist-240)/80)²`，240 m 内纯带状、320 m 外整块，缩放时连续过渡。
- 两种模式都只是调制反照率，货真价实「贴在同一张表面上」，不存在穿模。
## 上屏（present）

- 优先 **DXGI flip-model**：`D3D11CreateDevice` → `CreateSwapChainForHwnd(FLIP_DISCARD)`；每帧把 CPU 光栅结果（BGRA DIB）逐行 memcpy 进 dynamic texture，`CopyResource` 到后台缓冲，`Present(1, 0)`。由合成器整帧换入，不存在「半新半旧」的撕裂。
- 回退：设备/交换链创建失败、或 `Present` 返回 `DEVICE_REMOVED/RESET` 时，自动退回 GDI `BitBlt`（该路径用 `DwmFlush` + 按刷新率限流规避撕裂）。
- 基准模式（`--bench`）刻意走 GDI：flip 模型即使 `Present(0)` 也会被缓冲队列限速到刷新率。
## 渲染后端

- **GPU（默认）**：`RasterizerGpu.cpp` 里的 D3D11 后端。`Rasterizer::begin/drawMesh/drawLine` 直接把三角形/线段交给显卡，着色器复刻了 CPU 版的半球环境光、平行光、点光源、指数雾、ACES 色调映射，以及行政区着色层（覆盖图 + 距离场两张纹理逐像素采样，公式与 CPU 完全一致）。天空用全屏三角形做 zenith→horizon→ground 渐变。
- **回退**：没有 D3D11 / 着色器编译失败 / 顶点缓冲超限时自动走 CPU 软光栅（多线程条带 + FXAA）。
- **4x MSAA**：颜色/深度目标按 4 倍多重采样创建，`end()` 用 `ResolveSubresource` 解析后再回读，轮廓与边界线不再有锯齿（设备不支持时自动退回 1x）。\n- **静态网格缓冲常驻**：`Mesh` 带 `revision`，GPU 后端用 (数据指针, 修订号, 顶点数) 判定缓存命中，命中时连 CPU 端的顶点展开都省掉；地形 3.2 万三角形不再每帧上传 3.5 MB。\n- `Rasterizer::end()` 在 GPU 模式下把画布回读成 BGRA，编辑器再贴进窗口表面叠加 GDI 绘制的 UI。**回读 + UI 仍走 CPU 是目前唯一剩下的固定开销**（约 2 ms）；要彻底去掉需要把 UI 一起搬到 GPU（GDI 文字要预先栅格化成字形图集才能带 alpha），属于独立的一次改造。

## GPU UI（默认启用）

`core::UiRenderer` 把面板/文字/图形都变成三角形由显卡绘制，窗口在 `present` 时把它们叠在后台缓冲上：

- **字形图集**：每个 (字符, 字号, 粗细) 用「内存 DC + 32bpp DIB + TextOut」栅格化一次（白字黑底，取灰度作 alpha），shelf 打包进 1024×1024 图集；带 ascent/advance/bearing 缓存与图集满重建。
- **批渲染**：矩形/描边/线段/圆/文字统一进一个动态顶点缓冲，一次 `Draw`，`VS_Ui` 在 CPU 侧已换算好 NDC，`PS_Ui` 做图集 alpha × 顶点色混合。
- **回退**：`--ui-gdi` 强制走原来的 GDI 像素路径（截图模式也自动走 GDI，因为导出的是 CPU 侧位图）。
- 踩坑记录：最初用 `GetGlyphOutlineW(GGO_GRAY8_BITMAP)` 逐字形取轮廓，在部分中文字形上会 `0xC0000005`；换成 GDI 正常绘制路径（TextOut 到 DIB）后彻底稳定。
