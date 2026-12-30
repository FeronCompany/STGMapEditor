# STGMapEditor UI 节点职责拆分：进展与待办

> 文档用途：记录 UI 节点职责拆分的已完成成果、验证证据与剩余事项，供后续会话直接接着推进。
> 当前仓库状态：分支 `everything-creator`，基线 `c2d676c`（UI重构-1）；本次 UI 拆分改动工作区共 71 个状态条目，尚未提交。
> 最近完整验证：`build.bat Release` 成功，CTest 5/5 通过，`stg_ui_node_check` 与 `cec_selftest` 均 0 失败，`git diff --check` 通过。

---

## 一、目标与执行顺序

用户原始诉求：原先 UI 是“一个大 UI 节点包管一切”的设计，父节点把绘制、布局、事件、业务都自己处理；需要拆分职责，让**父 UI 节点只关注自身逻辑以及与子 UI 节点的交互**，并把方案整理成实施步骤、逐阶段执行。

执行顺序：**先补内核基础能力 → 调整结构 → 以参数面板做试点 → 迁移资产浏览器 → 工作台拆分与收尾**。

---

## 二、已完成内容

### 阶段 1：内核基础能力（✅ 核心能力已有实现，⚠️ 立即模式控件输入仍待彻底解耦）

| 能力 | 状态 | 证据/位置 |
|---|---|---|
| 裁剪栈与裁剪感知命中 | ✅ 已做 | `core/include/ui/Ui.h`、`core/src/ui/Ui.cpp`、`core/src/ui/UiInput.cpp`、`core/src/ui/UiWidgets.cpp`：`pushClipRect`/`popClipRect`，命中判断考虑裁剪区 |
| 节点裁剪容器与子树裁剪 | ✅ 已做 | `core/include/ui/UiNode.h`、`core/src/ui/UiNode.cpp`：`UiClipNode` 与 `beginDraw`/`endDraw`/`postDraw` 钩子 |
| 节点更新阶段 | ✅ 已做 | `UiNode::update(InputState&, float)` / `updateSelf`；编辑器在输入路由前调用 `updateUi()` 更新背景、模态、弹窗三棵节点树 |
| 通用滚动视口 | ✅ 已做 | `UiScrollView` 支持纵向/横向滚动、内容尺寸夹取、滚轮消费和滚动条；已接入全部业务滚动区 |
| 输入消费与视口防穿透 | ✅ 已做（滚轮） | `UiScrollView::updateSelf` 处理滚轮并置 `InputState::wheel_consumed`；主视口相机/放置模式据此跳过同一次滚轮；模态打开时背景树不参与更新，避免背景滚动 |
| 裁剪/节点单元测试 | ✅ 已做 | `tests/UiNodeCheck.cpp`，目标 `stg_ui_node_check`；覆盖裁剪、纵向/横向滚动、视口外滚轮、内容缩小夹取、滚轮消费标记 |
| 稳定交互身份 | ⚠️ 部分 | `ComponentParamView` 组件控件 ID 使用稳定槽位并回收失效项；其余部分页面仍用遍历序号或固定 ID |
| 通用布局能力增强 | ⚠️ 部分 | 侧栏/右侧栏改为容器分配区域；滚动区域已由 `UiScrollView` 统一布局与裁剪，其他普通面板仍多由父节点在 draw 中设置 bounds |
| 事件与绘制彻底解耦 | ⚠️ 部分 | 容器滚动和焦点输入路径已有独立更新阶段；`UiButton`、`UiTextField`、`UiDropdown`、`UiSlider` 等核心立即模式控件仍在 `drawSelf` 内同时处理输入与绘制 |

### 阶段 2：左侧内容 / 右侧栏结构迁移（✅ 完成）

- `LeftDockPanel` 内容面板改由节点树持有（`addContent`），`layoutSelf` 按页签显隐与边界分配区域；`MainWorkbench` 删除 `drawDockedPanel` 回调和按页签手动调用 `draw` 的路径。
- `MainWorkbench` 新增 `layoutWorkbench`，把 overlay、左 dock、右面板挂到正确区域。
- `RightPanelPanel` 排版迁到 `layoutSelf`，`MapOverviewPanel`、`ObjectListPanel`、`RegionListPanel` 等子面板按自身矩形排版，不再由父节点在 draw 中统一算坐标。
- `LeftDockPanel` 使用 `x()/y()/width()/height()` 而非全局 `ctx_.layout`。

### 阶段 3：参数面板拆分（✅ 完成）

- `ParamPanel` 变为容器：只保留模式切换、目标分发与子视图组合。
- 新增独立视图：
  - `ObjectParamView`：滚动与子视图组合
  - `ObjectBaseParamView`：基础参数
  - `ComponentParamView`：组件参数，组件控件 ID 稳定槽位 + 失效回收
  - `ObjectPhysicsParamView`：物理参数
  - `RegionParamView`：区域参数
- 领域写操作收口到命令层：新增 `ObjectEditCommands`、`RegionEditCommands`，参数视图通过命令对象修改文档或历史。
- `ObjectParamView` 现在持有 `UiScrollView`，基础/组件/物理参数与“打开类编辑器”“删除对象”两个真实按钮均在滚动节点内布局和裁剪；切换选中对象时重置滚动与内容高度。

### 阶段 4：资产浏览器拆分（✅ 8/8 页签）

- **父面板**：`MaterialBrowserPanel` 只负责页签按钮、子视图显隐与区域分配；`clearMenus()` 只通知子视图。
- **缩略图服务**：`AssetThumbnailService` 从父面板迁出材质/纹理缩略图渲染与缓存。
- **独立视图**（均为 `UiClipNode`，均登记进 `CMakeLists.txt`）：
  - `MeshBrowserView`：项目/内置双列表、折叠头、应用、编辑、删除确认。
  - `SkeletalMeshBrowserView`：列表刷新、点击应用、右键删除与确认。
  - `AnimationBrowserView`：列表刷新、点击绑定、右键删除与确认。
  - `MaterialBrowserView`：新建、列表与缩略图、进入编辑器、复制/创建实例/删除菜单。
  - `MaterialInstanceBrowserView`：列表与缩略图、进入实例编辑器、右键删除。
  - `CustomNodeBrowserView`：新建表单、父类下拉、节点列表与详情、删除确认。
  - `TextureBrowserView`：纹理列表、缩略图、删除确认。
  - `AudioBrowserView`：项目/内置音频双列表、折叠、播放、删除、打开编辑器。
- **共享行部件**：`AssetBrowserWidgets` 统一行绘制与单条删除菜单；各视图自持按下行状态与右键菜单状态。
- **滚动统一**：资产浏览器全部 8 个页签的列表均迁移到 `UiScrollView` 子节点，共 11 个滚动视口（音频、网格体各 2 个）。滚动状态、`UiScroll::update`、`UiScroll::drawBar` 调用已从这些视图移除；右键菜单在 `postDraw()` 阶段覆盖绘制。
- **交互验证**：实际打开并核对了 8 个页签，包括材质缩略图、材质实例、自定义节点新建表单、纹理列表、网格体双列表、70 项音频列表、骨骼网格体与骨骼动作页签。

### 阶段 5：工作台拆分与滚动统一下沉（✅ 结构迁移完成，⚠️ 业务状态仍在父工作台）

- `WorkbenchHost` 将 Class、Material、Texture、Audio、Everything、StaticMesh 六个工作台作为 `layer_` 的子节点，生命周期、显隐、关闭统一走节点树。
- `MainWorkbench` 由“函数节点回调绘制”变为节点树成员。
- 六个工作台均已拆出界面区域子节点，新增文件：
  - `src/workbench/StaticMeshEditorViews.*`
  - `src/workbench/AudioEditorViews.*`
  - `src/workbench/TextureEditorViews.*`
  - `src/workbench/EverythingEditorViews.*`
  - `src/workbench/ClassEditorViews.*`
  - `src/workbench/MaterialEditorViews.*`
- 每个工作台由父节点添加页签栏、侧栏或预设、预览浮层、属性/参数/节点图等子节点；当前子节点主要委托父工作台已有的绘制方法，**复杂编辑状态仍在工作台父节点**。
- `Workbench.h` 新增 `virtual void handleInput()`，六个工作台均标记 `handleInput() override`；`WorkbenchHost::handleActiveWorkbenchInput()` 改为经基类调用 `tab->workbench->handleInput()`，移除按具体工作台类型的 if/else 分发。
- 工作台内部滚动区已全部迁移到 `UiScrollView`：
  - `StaticMeshEditorWorkbench` 属性区
  - `MaterialEditorWorkbench` 属性区（动态内容高度按帧收敛）
  - `EverythingEditorWorkbench` 预设区与属性区；底部按钮与提示改用独立覆盖节点，避免被滚动内容遮住
  - `ClassEditorWorkbench` 基础参数区与组件参数区
- 实际通过无窗口截图核对了 Class、Material、Everything 工作台界面；StaticMesh、Audio、Texture 工作台完成构建与自动化测试，尚未逐项做交互界面核对。

### 阶段 6：跨面板滚动、对话框与裁剪推广（✅ 本轮完成）

- 全部业务代码中的手工 `UiScroll::update` / `UiScroll::drawBar` 已移除；只剩 `UiScrollView` 自身调用底层绘制。
- `UiScrollView` 增加横向模式与内容宽度夹取，`WorkbenchTabBarPanel` 页签栏改由滚动节点负责横向滚动、裁剪和滚动条（横向滚动条绘制在底部 2 像素）。
- `ObjectSectionPanel` 自定义类列表的行节点移入 `UiScrollView`，保持真实 `UiListRow` 子控件的点击与右键菜单，列表行随滚动偏移布局并由节点裁剪。
- `CreateClassDialogPanel` 继承树行节点移入 `UiScrollView`。
- `DialogPanels` 中的列表迁移：
  - `SettingsDialogPanel` 左侧页面导航与快捷键列表（导航/快捷键按钮和标签为滚动节点子节点）
  - `ProjectDialogPanel` 目录/项目文件列表
  - `TextureImportDialogPanel` 文件列表
  - `AssetImportDialogPanel` 模型/音频文件列表
- 迁移后列表滚动、裁剪和滚动条统一由节点承担；各对话框只保留自己业务数据和子控件标签/可见性同步。
- 模态窗口打开时背景节点树不执行更新，避免背景滚动区抢走模态窗口的滚轮。

### 阶段 7：验证证据与收尾

- 构建：`cmd /c E:\WorldCreator\STGMapEditor\build.bat Release` 成功。
- 自动化：CTest **5/5** 通过；`stg_ui_node_check` **0 failure**；`cec_selftest` **0 failure**；`git diff --check` 通过。
- 主界面/工作区截图核对（无窗口 `--shot`）：
  - `.tmp_verify/ui_round16_main.png`：主工作台基础物体列表
  - `.tmp_verify/ui_round16_custom.png`：自定义对象类别与自定义类列表
  - `.tmp_verify/ui_round15_class_editor.png`：类编辑器
  - `.tmp_verify/ui_round15_material_editor.png`：材质编辑器（左侧属性滚动区）
  - `.tmp_verify/ui_round15_everything_editor.png`：万物编辑器（预设与属性滚动区）
  - `.tmp_verify/ui_round15_create_class.png`：创建类窗口继承树
- 截图基线：旧基线 `build/ui_refactor_baseline.png` 原 SHA-256 为 `1C19524C…D39C5F`；本轮 UI 结构调整后，用固定临时路径重新生成并覆盖为当前基线：
  - 文件：`build/ui_refactor_baseline.png`
  - 分辨率：1440×860
  - SHA-256：`A2ED47A1951BB03D10A82F2772951DBBDA4FB4FB0CCB9717E3AFDEBB153D9DC6`
  - 与旧基线逐像素比较，差异只在页签栏区域（边界框 `(6,49)-(641,72)`，4937 个像素），符合页签栏迁移到 `UiScrollView` 的预期。
- 临时项目已清理，真实测试项目未改写；显示偏好、最近项目路径已恢复；无残留编辑器进程。

---

## 三、已完成批次与剩余事项

### 本轮已完成批次

- **批次 A：剩余滚动列表迁移 — ✅ 完成**。工作台属性/预设/参数区、对象参数区、左侧自定义类列表、设置窗口导航与快捷键列表、文件/纹理/资产导入对话框列表、创建类继承树和横向工作台页签栏均已迁到 `UiScrollView`。
- **批次 B：输入阶段推进 — ✅ 滚轮链路完成**。节点树更新阶段前移到输入路由之前；滚动节点在更新阶段消费滚轮并标记；视口不再重复响应；模态期间禁止背景树更新。**立即模式基础控件的输入仍在绘制阶段**，这是尚未完成的部分。
- **批次 C：裁剪推广 — ✅ 业务滚动区完成**。所有滚动内容通过 `UiScrollView`/`UiClipNode` 裁剪；`UiScroll` 手工裁剪只保留在 `MaterialEditorWorkbench` 节点图画布的一处 `ui.setClipRect`（节点图保留手动画布裁剪）。
- **批次 D：回归与整理 — ✅ 本轮完成**。构建、CTest、UI 节点自检、核心自检、diff 检查与截图核对均已执行，临时项目已清理，基线已更新。

### 仍需后续的事项

1. **立即模式控件的输入/绘制彻底解耦（较高工程量）**
   `UiButton`、`UiTextField`、`UiDropdown`、`UiSlider`、`UiListRow` 等核心控件仍以立即模式在 `drawSelf` 中处理鼠标/键盘输入，未拆成独立输入阶段。本轮只把容器滚动和滚轮输入链路前移，未重做这些控件。若要彻底达到“父节点只做组合、输入完全由事件阶段驱动”，需要为这些控件引入持久 Widget 状态或统一事件队列/命中缓存，属于后续独立批次。

2. **节点图画布裁剪仍在业务绘制中手动设置**
   `MaterialEditorWorkbench::drawNodeGraph` 仍使用 `ui.setClipRect(canvas...)`；若要把裁剪完全下沉到视图节点，需要把节点图画布拆成单独 `UiClipNode` 子节点，并把工具栏与画布绘制分离。

3. **部分工作台/对话框的交互回归**
   StaticMesh、Audio、Texture 工作台本轮只完成编译与自动化测试；设置窗口、文件/导入对话框只完成编译与截图范围内的界面核对。后续如有时间应逐项做实际点击与滚轮操作验证（可用临时项目与桌面自动化，不要在真实项目上操作）。

4. **提交与最终发布说明**
   本次改动仍在工作区未提交（71 个状态条目）。后续提交方式与拆分策略需由用户确认，再整理最终变更说明。

---

## 四、关键约定与注意事项

- 构建统一用 `cmd /c E:\WorldCreator\STGMapEditor\build.bat Release`；受限沙箱下 Ninja 会因输出管道假死，必须申请完整权限（`danger-full-access`）执行，构建命令后不要接会缓冲输出的管道。
- 本地开发签名已配置；不要运行 `tools/sign-dev.ps1 -Setup` 修改证书存储，除非用户明确同意。
- 回归基线截图：`build/ui_refactor_baseline.png`（1440×860，SHA-256 `A2ED47A1951BB03D10A82F2772951DBBDA4FB4FB0CCB9717E3AFDEBB153D9DC6`）。使用固定临时路径 `.tmp_verify/round14_project` 下的项目副本通过 `--shot <file.png> --tool 2` 生成；比较截图时先确保项目路径、页签状态与界面设置一致。
- 自检命令：`build/stg_ui_node_check.exe`、`build/cec_selftest.exe`，均须 0 失败。
- `UiScrollView` 约定：滚动状态、滚轮、内容夹取、裁剪与滚动条由节点自身负责；业务代码不再保留 `scroll_` 或调用 `UiScroll`。内容为立即模式时用 `setContentPainter`；内容为真实子控件时把子控件 `addChild` 到滚动节点并在父 drawSelf 中按 `scroll()` 定位。`postDraw()` 用于滚动区之上的菜单/浮层。
- 节点树更新顺序：`EditorApp::updateUi()` 在输入路由之前执行；`UiScrollView::updateSelf` 命中滚轮后置 `InputState::wheel_consumed=true`，主视口相机与放置模式滚轮逻辑必须检查该标记，避免重复响应。
- 资产浏览器页签分发保持显式（`active_tab_ == 0..7`），不要留兜底 `else`。
- 新源文件必须登记到对应 `CMakeLists.txt` 的 `add_executable` / `add_library` 列表。
- 真实测试项目 `E:\WorldCreator\test_project_1` 不改写；UI 验证使用 `.tmp_verify` 下的临时项目副本，完成后删除。
- 验证后恢复 `build/stg_editor_settings.txt` 中的显示偏好与 `last_project`：
  - `viewport_show_colliders 1`
  - `viewport_show_mesh_wireframe 0`
  - `viewport_show_xray 0`
  - `last_project "E:\\WorldCreator\\test_project_1\\test_1.stgproj"`
- C++ 约束：禁止匿名命名空间；函数内禁止多行注释；函数声明处只写简单功能说明，不写内部实现细节。

---

## 五、本轮新增/修改文件速查

- 修改：`CMakeLists.txt`、`core/CMakeLists.txt`、`tests/UiNodeCheck.cpp`、`core/include/platform/Window.h`、`core/src/platform/Window.cpp`、`core/include/ui/UiNode.h`、`core/src/ui/UiNode.cpp`、`src/app/EditorApp.*`、`src/editor/EditorContext.*`、`src/editor/EditorInputRouter.cpp`。
- 修改：`src/panels/MaterialBrowserPanel.*`、`src/panels/TextureBrowserView.*`、`src/panels/AudioBrowserView.*`、`src/panels/ObjectParamView.*`、`src/panels/ObjectSectionPanel.*`、`src/panels/DialogPanels.*`、`src/panels/CreateClassPanel.*`、`src/panels/WorkbenchTabBarPanel.*`、`src/workbench/Workbench.h`、`src/workbench/WorkbenchHost.cpp`。
- 修改工作台：`StaticMeshEditorWorkbench.*`、`MaterialEditorWorkbench.*`、`EverythingEditorWorkbench.*`、`ClassEditorWorkbench.*` 等。
- 新增内核：`core/include/ui/UiScrollView.h`、`core/src/ui/UiScrollView.cpp`。
- 新增资产视图：`AnimationBrowserView`、`CustomNodeBrowserView`、`MaterialBrowserView`、`MaterialInstanceBrowserView`、`MeshBrowserView`、`SkeletalMeshBrowserView` 的 `.h/.cpp`。
- 新增共享部件：`src/panels/AssetBrowserWidgets.h/.cpp`。
- 新增工作台视图：`StaticMeshEditorViews`、`AudioEditorViews`、`TextureEditorViews`、`EverythingEditorViews`、`ClassEditorViews`、`MaterialEditorViews` 的 `.h/.cpp`。
