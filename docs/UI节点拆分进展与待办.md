# STGMapEditor UI 节点职责拆分：进展与待办

> 文档用途：汇总 `session-540d90a1-9d2b-4358-882b-8fddde25387e`（2026-12-30 11:10–12:45）与本次续做会话（12:45–13:20）的 UI 重构进度，供下一轮继续推进时对照。
> 当前仓库状态：分支 `everything-creator`，改动**尚未提交**（32 个已修改文件 + 21 个新增文件，含测试），最近一次成功构建为 2026-12-30 13:13:28 的 `build/STGMapEditor.exe`。

---

## 一、目标（上次会话建立）

用户原始诉求：当前 UI 是“一个大 UI 节点包管一切”的设计，父节点把绘制、布局、事件、业务都自己处理；希望做任务拆解，让**父 UI 节点只关注自己的内部逻辑以及与子 UI 节点的交互**，并把方案整理成实施步骤、自动逐阶段执行。

上次会话据此建立的目标（goal-800d388a）：
> 按调研方案分阶段重构 STGMapEditor 的 UI：补齐内核的布局、裁剪、事件与稳定交互身份能力，让父节点只负责子节点组合、布局与交互协调；依次迁移左侧内容/右侧栏结构、拆分 ParamPanel、资产浏览器与工作台，并完成构建与必要的回归验证。

当时规划的执行顺序：**先补内核基础能力 → 调整结构 → 以参数面板做试点 → 迁移资产浏览器 → 工作台拆分与收尾**。

---

## 二、已办项

### 阶段 1：内核基础能力（部分完成）

| 能力 | 状态 | 涉及文件 |
|---|---|---|
| 裁剪栈与裁剪感知命中 | ✅ 已做 | `core/include/ui/Ui.h`、`core/src/ui/Ui.cpp`、`core/src/ui/UiInput.cpp`、`core/src/ui/UiWidgets.cpp`：新增 `pushClipRect`/`popClipRect`，`mouseOver` 等命中判断考虑当前裁剪区 |
| 节点裁剪容器与整棵子树裁剪钩子 | ✅ 已做 | `core/include/ui/UiNode.h`、`core/src/ui/UiNode.cpp`：新增 `UiClipNode` 与 `beginDraw`/`endDraw` 钩子 |
| 裁剪/节点单元测试 | ✅ 已做 | `tests/UiNodeCheck.cpp`，CMake 目标 `stg_ui_node_check`，已全部通过 |
| 事件与绘制解耦 | ⚠️ 未系统完成 | 控件仍在 `drawSelf` 内消费输入；仅通过裁剪/命中做了局部改进 |
| 通用滚动视口节点 | ❌ 未做 | 仍靠父节点手动 `UiScroll` 与可见性裁剪 |
| 通用布局能力增强 | ⚠️ 部分 | 侧栏/右侧栏改为容器分配区域，但控件仍多在 draw 里 setBounds |
| 稳定交互身份 | ⚠️ 部分 | `ComponentParamView` 组件控件 ID 改为稳定槽位并回收失效项；其余页面仍用遍历序号或固定 ID |

### 阶段 2：左侧内容 / 右侧栏结构迁移（✅ 完成）

- `LeftDockPanel`：内容面板改为真正由节点树持有（`addContent`），`layoutSelf` 按页签显隐与边界分配区域；`MainWorkbench` 删除 `drawDockedPanel` 回调和按页签手动调用 `draw` 的路径。
- `MainWorkbench`：新增 `layoutWorkbench`，把 overlay/左 dock/右面板挂到正确区域。
- `RightPanelPanel`：排版迁到 `layoutSelf`，`MapOverviewPanel`/`ObjectListPanel`/`RegionListPanel` 等子面板按自身矩形排版，不再在 draw 中由父节点统一算坐标。
- `LeftDockPanel` 自身也改用 `x()/y()/w()/h()` 而非全局 `ctx_.layout`。
- 已构建通过、节点自检/核心自检通过、主界面截图哈希与基线一致。

### 阶段 3：参数面板拆分（✅ 本轮范围内完成）

- `ParamPanel` 由 1551 行大节点缩为容器：只保留模式切换、目标分发与子视图组合（diff 约 -1551 行）。
- 新增独立视图：
  - `ObjectParamView`（容器：滚动与子视图组合）
  - `ObjectBaseParamView`（基础参数）
  - `ComponentParamView`（组件参数，组件控件 ID 稳定槽位 + 失效回收）
  - `ObjectPhysicsParamView`（物理参数）
  - `RegionParamView`（区域参数）
- 领域写回收口到命令层：新增 `ObjectEditCommands`、`RegionEditCommands`，参数视图通过命令对象修改文档/历史。
- 回归：`ObjectParamView` 拆分后截图哈希与拆分前完全一致；UI 节点自检、核心自检 0 失败。

### 阶段 4：资产浏览器拆分（🔄 进行中，2/8 页签完成）

- **缩略图服务**（✅）：`AssetThumbnailService` 从 `MaterialBrowserPanel` 迁出材质/纹理缩略图渲染与缓存，面板按需取缓存再绘制。
- **纹理页签**（✅ 本次续做完成）：
  - 新文件 `src/panels/TextureBrowserView.h/.cpp`（`UiNode` 子类），持有纹理行数据、滚动、刷新修订、右键菜单与删除确认、独立缩略图服务。
  - 已登记进 `CMakeLists.txt`；`MaterialBrowserPanel` 构造函数 `addChild` 创建子节点，页签切换时设置其显隐与区域；父节点删除 `TextureRow`、`refreshTextureRows`、`drawTexturesTab`、`requestDeleteTexture`、纹理滚动/缓存字段，`clearMenus` 改为通知子视图。
  - 修复了拆分时出现的分发错误：去掉 `active_tab_ == 3` 分支后兜底 `else` 误落到动画页，现改为显式 `active_tab_ == 7`。
  - 回归：构建通过、自检通过、主界面截图哈希不变；实际启动编辑器切到“纹理浏览器”页签，确认显示纹理页自身的“暂无导入纹理…”提示。
- **音频页签**（✅ 本次续做完成）：
  - 新文件 `src/panels/AudioBrowserView.h/.cpp`（`UiNode` 子类），持有项目音频/内置音频两段数据、折叠状态、独立滚动、右键菜单（播放/删除/打开音频编辑器）与删除确认；只保留一个行绘制回调（`RowPainter`），行的具体画法仍由父面板的 `drawTaggedRow` 提供。
  - 已登记进 `CMakeLists.txt` 并接入父面板；父节点删除 `AudioRow`、`refreshAudioRows`、`drawAudiosTab`、`drawAudioMenu`、`requestDeleteAudio` 及音频状态字段，并去掉对 `AudioService.h` 的依赖。
  - 回归：构建通过、自检通过、主界面截图哈希不变；实际启动编辑器切到“音频”页签，确认“项目音频 (0)”空提示与“内置音频 (70)”列表、滚动条显示正常。
- **网格体页签**（❌ 未开始）：原本计划下一步拆成独立视图（两段列表 + 折叠头 + 右键编辑/删除菜单 + 应用到选中对象的命令）。目前仍全部在 `MaterialBrowserPanel` 中。
- **其余未拆页签**（❌ 未开始）：材质、材质实例、自定义节点、骨骼网格体、骨骼动作，仍都在 `MaterialBrowserPanel` 这个大节点里。

### 阶段 5：工作台拆分（⚠️ 仅结构起步）

- `WorkbenchHost`：各编辑器工作台（Class/Material/Texture/Audio/Everything/StaticMesh）从各自 `TabEntry.owned` 改为 `layer_` 的子节点，生命周期、显隐、关闭统一走节点树。
- `MainWorkbench`：由“函数节点回调绘制”变为节点树成员。
- **未做**：各工作台内部的大 `drawSelf` 仍未拆分；输入仍由 `WorkbenchHost::handleActiveWorkbenchInput` 按工作台类型分发；绘制与事件未分离。

---

## 三、待办项

### A. 资产浏览器继续拆分（按优先级）

1. **网格体页签** → `MeshBrowserView`：两段列表（项目/内置）、折叠头、独立滚动、右键菜单（编辑/删除）、删除确认、点击应用到选中对象的静态网格体组件（内置图元/项目网格体），行绘制回调与删除业务可后续继续下沉。
2. **骨骼网格体页签** → `SkeletalMeshBrowserView`：列表刷新、滚动、点击应用到当前选中对象、右键删除与确认。
3. **骨骼动作页签** → `AnimationBrowserView`：列表刷新、滚动、点击绑定到选中对象的骨骼网格体组件、右键删除与确认。
4. **材质页签** → `MaterialBrowserView`：新建材质按钮、列表与缩略图、点击进入材质编辑器、右键菜单（复制/创建实例/删除）、删除确认。
5. **材质实例页签** → `MaterialInstanceBrowserView`：列表与缩略图、点击进入实例编辑器、右键删除与确认。
6. **自定义节点页签** → `CustomNodeBrowserView`：新建节点表单（名称/显示名/父类下拉/创建/取消）、节点列表与详情面板、删除节点脚本与确认。这是结构最复杂的一项。
7. **抽取共享行部件**：纹理页签已有独立 `drawRow`，音频/网格体/骨骼/材质等仍复用父面板的 `drawTaggedRow` 与 `drawAssetDeleteMenu`；所有页签拆完后父面板只剩页签切换壳，共享的行绘制/菜单/确认可下沉为公共部件或视图基类。

### B. 工作台与架构收尾

8. 各编辑器工作台（Class/Material/Texture/Audio/Everything/StaticMesh）内部大节点拆分。
9. 事件与绘制解耦、输入分发统一到节点树（替代按工作台类型 if/else 分发）。
10. 通用滚动视口节点（`UiScroll` 的滚动、裁剪、命中由视口节点自身负责）。
11. 在更多页面推广裁剪/布局能力（内核能力目前主要落在左侧 dock、右侧栏、参数视图）。

### C. 验证与整理

12. 每完成一项拆分：`build.bat Release` → `stg_ui_node_check` / `cec_selftest` → 主界面截图哈希对比 → 实际切到对应页签核对界面。
13. 全部完成后整理最终变更说明（当前改动尚未提交，是否提交/分次提交需用户确认）。

---

## 四、关键约定与注意事项

- 构建一律用 `cmd /c build.bat Release`（Ninja）。在受限沙箱下构建会假死，需以完整权限执行或由用户在普通终端运行。
- 回归基线截图：`build/ui_after_stable_ids.png`（1440×860，SHA-256 `C5ABCB1B…2A21C1ED`）。`--shot <file.png> --tool 2` 生成主界面截图。
- 自检命令：`build/stg_ui_node_check.exe`、`build/cec_selftest.exe`，两者均须 0 失败。
- 交互验证：`build/STGMapEditor.exe` 启动后点左侧 docker 文件夹图标打开内容浏览器，再点对应页签（窗口初始为 1915×1210、1.25× DPI 缩放；点击前先截图，按比例换算坐标）。验证完应关闭该进程。
- 页签分发必须保持显式（`active_tab_ == 0..7`），不要留兜底 `else`。
- 新源文件必须登记到 `CMakeLists.txt` 的 `add_executable(STGMapEditor ...)` 列表（当前 `TextureBrowserView.cpp`、`AudioBrowserView.cpp` 已登记）。
- 本会话普通沙箱无法给 `D:\github-clone\STGMapEditor` 授权（当前用户对该目录缺少写权限，诊断脚本只读检查后被规则要求停止，未改任何 ACL）；所有读取、构建、桌面验证均在申请完整权限后执行。若用户希望免去每次提权，可为该目录补齐当前用户完全控制权限。
- 现场无残留编辑器进程；本次暂停时工作区处于“纹理、音频已拆完并通过验证，网格体及以后未动”的干净中间状态。

---

## 五、本轮新增/修改文件速查（仅本次续做部分）

- 修改：`CMakeLists.txt`、`src/panels/MaterialBrowserPanel.h`、`src/panels/MaterialBrowserPanel.cpp`（另加 `TextureBrowserView.cpp`/`.h` 与 `AudioBrowserView.cpp`/`.h` 四个新文件）。
- 上次会话遗留的未提交改动与新增文件（`UiNodeCheck.cpp`、`AssetThumbnailService.*`、`ObjectEditCommands.*`、`RegionEditCommands.*`、各 `*ParamView.*` 等）均仍然保留在工作区，未做回退或提交。
