# STGMapEditor UI 节点职责拆分：进展与待办

> 文档用途：记录 UI 节点职责拆分的已完成成果、验证证据与剩余事项，供后续会话直接接着推进。
> 当前仓库状态：分支 `everything-creator`，HEAD `bb4108e`（去耦合P1）；本轮在工作区把上下文收窄推进到全部面板、工作台壳层、服务类与输入路由，并完成复合节点输入阶段收口与六种资产编辑器创建分支的无窗口测试，改动尚未提交。
> 最近完整验证：`build.bat Release` 成功，CTest 6/6 通过，`stg_ui_node_check`、`cec_selftest` 均 0 失败，`stg_workbench_host_check` 72 项检查 0 失败（含六种资产编辑器创建分支），`git diff --check` 通过，主界面截图人工核对正常。

---

## 一、目标与执行顺序

用户原始诉求：原先 UI 是“一个大 UI 节点包管一切”的设计，父节点把绘制、布局、事件、业务都自己处理；需要拆分职责，让**父 UI 节点只关注自身逻辑以及与子 UI 节点的交互**，并把方案整理成实施步骤、逐阶段执行。

执行顺序：**先补内核基础能力 → 调整结构 → 以参数面板做试点 → 迁移资产浏览器 → 工作台拆分与收尾**。

---

## 二、已完成内容

### 阶段 1：内核基础能力（✅ 完成）

| 能力 | 状态 | 证据/位置 |
|---|---|---|
| 裁剪栈与裁剪感知命中 | ✅ 已做 | `core/include/ui/Ui.h`、`core/src/ui/Ui.cpp`、`core/src/ui/UiInput.cpp`、`core/src/ui/UiWidgets.cpp`：`pushClipRect`/`popClipRect`，命中判断考虑裁剪区 |
| 节点裁剪容器与子树裁剪 | ✅ 已做 | `core/include/ui/UiNode.h`、`core/src/ui/UiNode.cpp`：`UiClipNode` 与 `beginDraw`/`endDraw`/`postDraw` 钩子 |
| 节点更新阶段 | ✅ 已做 | `UiNode::update(InputState&, float)` / `updateSelf`；编辑器在输入路由前调用 `updateUi()` 更新背景、模态、弹窗三棵节点树 |
| 通用滚动视口 | ✅ 已做 | `UiScrollView` 支持纵向/横向滚动、内容尺寸夹取、滚轮消费和滚动条；已接入全部业务滚动区 |
| 输入消费与视口防穿透 | ✅ 已做（滚轮） | `UiScrollView::updateSelf` 处理滚轮并置 `InputState::wheel_consumed`；主视口相机/放置模式据此跳过同一次滚轮；模态打开时背景树不参与更新，避免背景滚动 |
| 裁剪/节点单元测试 | ✅ 已做 | `tests/UiNodeCheck.cpp`，目标 `stg_ui_node_check`；覆盖裁剪、纵向/横向滚动、视口外滚轮、内容缩小夹取、滚轮消费标记，以及输入帧不写像素、绘制帧不重复上报点击 |
| 稳定交互身份 | ⚠️ 部分 | `ComponentParamView` 组件控件 ID 使用稳定槽位并回收失效项；其余部分页面仍用遍历序号或固定 ID |
| 通用布局能力增强 | ⚠️ 部分 | 侧栏/右侧栏改为容器分配区域；滚动区域已由 `UiScrollView` 统一布局与裁剪，其他普通面板仍多由父节点在 draw 中设置 bounds |
| 输入帧与绘制帧分离 | ✅ 完成 | `Ui::beginInputFrame` / `beginDrawPass` / `endFrame`、`UiNode::input` 与 `inputSelf`；输入帧遍历节点树时控件处理命中与键盘但不写像素，绘制帧屏蔽原始边沿输入、滚轮、键盘和文本输入并只绘制；全部滚轮交互移到更新/输入阶段；音频波形、纹理裁剪框等自定义拖拽输入迁到 `handleInput`，材质节点图拆为 `handleNodeGraphInput`（输入帧）与 `drawNodeGraphCanvas`（绘制帧） |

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
- 实际通过无窗口截图核对了 Class、Material、Everything、StaticMesh、Audio、Texture 全部六个工作台界面；实际桌面交互验证了主界面、万物编辑器、材质编辑器与设置/项目对话框。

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
- 材质节点图画布拆为 `MaterialEditorNodeGraphCanvasView : UiClipNode` 子节点，工具栏留在父节点；节点、连线与画布内浮层不再自行调用 `Ui::setClipRect`。业务代码中手工 `setClipRect` 调用已降为 0。
- 新增 `UiNode::inputSelf` 输入帧钩子（默认复用 `drawSelf` 兼容立即模式控件）；`MaterialEditorNodeGraphCanvasView` 覆写 `inputSelf`，先调用 `handleNodeGraphInput` 处理节点/连线/选择/菜单状态，再在绘制帧调用 `drawNodeGraphCanvas` 只计算绘制几何并渲染。
- `LeftDockPanel` 保留自绘标签条外观，但滚轮与滚动条拖动逻辑已移入 `updateSelf`，命中后标记 `wheel_consumed`，绘制阶段不再消费新的滚轮/按压输入。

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
  - `.tmp_verify/ui_round18_material.png`：材质节点图画布 `UiClipNode` 改造后的编辑器
  - `.tmp_verify/ui_round19_create.png`、`.tmp_verify/ui_round19_material.png`：输入/绘制双阶段后的创建类窗口与材质编辑器
  - `.tmp_verify/ui_round20_staticmesh.png`、`.tmp_verify/ui_round20_audio.png`、`.tmp_verify/ui_round20_texture.png`：StaticMesh、Audio、Texture 三个工作台
- 实际桌面交互回归（临时项目副本）：主工作台页签切换、基础/自定义对象类别切换、万物预设行点击、滑条拖动、文本输入、设置弹窗导航/快捷键列表滚动/按键捕获按钮、面板菜单弹出与条目选择、材质编辑器添加节点菜单、节点图滚轮缩放、项目文件对话框列表行选中与取消，均正常。
- 自定义绘制输入整治后再次桌面验证：材质节点图中的节点可正常拖动（节点位置图空间变化、材质标记为未保存），证明输入帧门控未影响节点图状态机。
- 节点图输入/绘制拆分后再次桌面验证：节点拖动、添加节点菜单、菜单项选择均正常，节点图渲染与修改状态一致。
- 截图基线：旧基线 `build/ui_refactor_baseline.png` 原 SHA-256 为 `1C19524C…D39C5F`；本轮 UI 结构调整后，用固定临时路径重新生成并覆盖为当前基线：
  - 文件：`build/ui_refactor_baseline.png`
  - 分辨率：1440×860
  - SHA-256：`A2ED47A1951BB03D10A82F2772951DBBDA4FB4FB0CCB9717E3AFDEBB153D9DC6`
  - 与旧基线逐像素比较，差异只在页签栏区域（边界框 `(6,49)-(641,72)`，4937 个像素），符合页签栏迁移到 `UiScrollView` 的预期。
  - 完成输入/绘制双阶段与节点图裁剪改造后再次生成，当前截图 SHA-256 仍为 `A2ED47A1951BB03D10A82F2772951DBBDA4FB4FB0CCB9717E3AFDEBB153D9DC6`，与基线完全一致，确认无视觉回归。
- 临时项目已清理，真实测试项目未改写；显示偏好、最近项目路径已恢复；无残留编辑器进程。

---

## 三、已完成批次与剩余事项

### 本轮已完成批次

- **批次 A：剩余滚动列表迁移 — ✅ 完成**。工作台属性/预设/参数区、对象参数区、左侧自定义类列表、设置窗口导航与快捷键列表、文件/纹理/资产导入对话框列表、创建类继承树和横向工作台页签栏均已迁到 `UiScrollView`。
- **批次 B：输入与绘制阶段解耦 — ✅ 完成**。`Ui` 拆分为输入帧与绘制帧：输入帧执行节点树遍历与全部立即模式控件输入但不写像素；随后输入路由识别滚轮消费标记；绘制帧屏蔽鼠标边沿/位移、滚轮、键盘与文本输入并只绘制。所有滚轮路径（滚动视口、工作台页签栏、停靠栏标签条、材质节点图、主视口相机）均移到更新/输入阶段。新增单元测试验证输入帧点击、绘制帧不重复上报点击、输入帧不写像素。
- **批次 C：裁剪推广 — ✅ 完成**。所有滚动内容通过 `UiScrollView`/`UiClipNode` 裁剪；材质节点图画布已拆为 `MaterialEditorNodeGraphCanvasView : UiClipNode`，工具栏留在父节点。`src` 业务代码中手工 `setClipRect` 调用为 0。
- **批次 D：回归与整理 — ✅ 完成**。构建、CTest、UI 节点自检、核心自检、diff 检查、六个工作台截图、桌面交互回归均已执行；临时项目已清理，基线校验无变化。

### 仍需后续的事项

1. **继续按 `inputSelf` 模式拆分其他复合节点（可选，性能优化）**
   材质节点图已完成 `handleNodeGraphInput`（输入帧）与 `drawNodeGraphCanvas`（绘制帧）拆分；音频波形、纹理裁剪框的拖拽逻辑也已迁到 `handleInput`。类编辑器组件图、上下文菜单、CanvasOverlayPanel 等仍有输入判断与绘制同函数；后续可按同样模式逐步迁移，纯悬停读取保留在绘制阶段。当前不影响正确性。

2. **提交与最终发布说明**
   前序 71 个改动已提交为 `eefb901`（UI重构-2），随后的 25 个输入/绘制与裁剪改动已提交为 `ecbb1b4`（UI重构-3）；本轮 `inputSelf` 与节点图 input/draw 拆分共 7 个状态条目（含本文档）仍在工作区未提交。提交方式与拆分策略需由用户确认，再整理最终变更说明。

---

## 四、关键约定与注意事项

- 构建统一用 `cmd /c E:\WorldCreator\STGMapEditor\build.bat Release`；受限沙箱下 Ninja 会因输出管道假死，必须申请完整权限（`danger-full-access`）执行，构建命令后不要接会缓冲输出的管道。
- 本地开发签名已配置；不要运行 `tools/sign-dev.ps1 -Setup` 修改证书存储，除非用户明确同意。
- 回归基线截图：`build/ui_refactor_baseline.png`（1440×860，SHA-256 `A2ED47A1951BB03D10A82F2772951DBBDA4FB4FB0CCB9717E3AFDEBB153D9DC6`）。使用固定临时路径 `.tmp_verify/round14_project` 下的项目副本通过 `--shot <file.png> --tool 2` 生成；比较截图时先确保项目路径、页签状态与界面设置一致。
- 自检命令：`build/stg_ui_node_check.exe`、`build/cec_selftest.exe`，均须 0 失败。
- `UiScrollView` 约定：滚动状态、滚轮、内容夹取、裁剪与滚动条由节点自身负责；业务代码不再保留 `scroll_` 或调用 `UiScroll`。内容为立即模式时用 `setContentPainter`；内容为真实子控件时把子控件 `addChild` 到滚动节点并在父 drawSelf 中按 `scroll()` 定位。`postDraw()` 用于滚动区之上的菜单/浮层。
- 节点树与输入阶段顺序：`EditorApp::updateUi()` 先执行节点 `updateSelf`，再调用 `Ui::beginInputFrame` 并用 `UiNode::input` 遍历节点树处理全部控件输入（此阶段绘制调用不写像素），随后 `handleInput()` 运行输入路由；`drawFrame()` 调用 `Ui::beginDrawPass` 只做绘制。`Ui::endFrame` 恢复绘制帧临时屏蔽的输入状态。
- 输入阶段约定：`UiScrollView`、`LeftDockPanel` 等命中滚轮后置 `InputState::wheel_consumed=true`；主视口相机、放置模式与材质节点图滚轮逻辑必须检查该标记，避免重复响应。绘制帧中 `InputState::ui_draw_phase=true`，此阶段不得再消费按下/滚轮/键盘/文本边沿输入。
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
- 修改核心输入/绘制：`core/include/ui/Ui.h`、`core/src/ui/Ui.cpp`、`core/src/ui/UiInput.cpp`、`core/src/ui/UiWidgets.cpp`、`core/src/ui/UiPopups.cpp`；新增输入帧/绘制帧 API、`InputState::ui_draw_phase`、`UiNode::input` 与 `UiNode::inputSelf`，为文本/数值/滑条/调色盘绘制帧增加状态保护。
- 自定义输入前移/阶段保护：`src/workbench/AudioEditorWorkbench.cpp`（波形选区拖拽迁到 `handleInput`）、`src/workbench/TextureEditorWorkbench.*`（裁剪框拖拽迁到 `handleInput`，绘制只读缓存裁剪框）、`src/workbench/MaterialEditorWorkbench.*`（节点图拆为 `handleNodeGraphInput` 与 `drawNodeGraphCanvas`，共享 `collectNodeGraphLayout`）、`src/workbench/ClassEditorWorkbench.cpp`（上下文菜单悬停状态门控）、`src/panels/AudioPlayerPanel.cpp`（进度条/音量拖动门控）、`src/panels/TerrainSectionPanel.cpp`（滑块拖动清理门控）、`src/panels/DialogPanels.cpp`（清理未使用鼠标读取）。
- 修改：`src/panels/MaterialBrowserPanel.*`、`src/panels/TextureBrowserView.*`、`src/panels/AudioBrowserView.*`、`src/panels/ObjectParamView.*`、`src/panels/ObjectSectionPanel.*`、`src/panels/DialogPanels.*`、`src/panels/CreateClassPanel.*`、`src/panels/WorkbenchTabBarPanel.*`、`src/workbench/Workbench.h`、`src/workbench/WorkbenchHost.cpp`。
- 修改工作台：`StaticMeshEditorWorkbench.*`、`MaterialEditorWorkbench.*`、`MaterialEditorViews.*`（节点图画布 `UiClipNode` 子节点）、`EverythingEditorWorkbench.*`、`ClassEditorWorkbench.*` 等。
- 修改面板：`LeftDockPanel.*`（标签条滚轮与滚动条拖动移入 `updateSelf`）。
- 新增内核：`core/include/ui/UiScrollView.h`、`core/src/ui/UiScrollView.cpp`。
- 新增资产视图：`AnimationBrowserView`、`CustomNodeBrowserView`、`MaterialBrowserView`、`MaterialInstanceBrowserView`、`MeshBrowserView`、`SkeletalMeshBrowserView` 的 `.h/.cpp`。
- 新增共享部件：`src/panels/AssetBrowserWidgets.h/.cpp`。
- 新增工作台视图：`StaticMeshEditorViews`、`AudioEditorViews`、`TextureEditorViews`、`EverythingEditorViews`、`ClassEditorViews`、`MaterialEditorViews` 的 `.h/.cpp`。

---

## 六、整体架构评估与后续收口计划（2026-12-30）

### 6.1 总体评估

从 `c2d676c` 到当前 `ca1bd0a`，UI 重构共改动 80 个文件（约 +5182 / -3077 行）。结论是**部分达到“高内聚、低耦合”**：

- 资产浏览器、参数面板、滚动/裁剪节点：职责边界较清楚，基本达到目标。
- 工作台内部拆分：目前主要是“区域节点外壳”，视图节点普遍只有对 `workbench_.drawXxx()` 的单行转发，状态、输入、业务仍在工作台父类。六个工作台视图 cpp 合计仅约 128 行，同时存在 25 个 `friend class ...View`；工作台父类 cpp 相比重构前反而增大（例如 `MaterialEditorWorkbench.cpp` 约 3068 → 3284 行）。
- `WorkbenchHost`：`TabEntry` 仍保存六个具体工作台指针，宿主内仍有大量 `WorkbenchKind::...`/具体成员分支（grep 约 159 处），只完成了 `handleInput` 这一条基类分发，尚未面向抽象工作台。
- `EditorContext`：面板/工作台头文件中仍有约 89 处 `EditorContext&` 成员，所有视图都能访问完整编辑器服务，属于服务定位器式耦合。
- 输入/绘制解耦：`Ui::beginInputFrame` / `beginDrawPass`、`UiNode::inputSelf` 方向正确，但目前只有材质节点图画布真正拆出 `handleNodeGraphInput`；大量立即模式节点仍每帧执行两遍 `drawSelf`，且 `InputState::ui_draw_phase` 泄漏到少量业务类。
- 验证：内核节点、滚动/裁剪/输入阶段有较好的自动化测试；高层节点职责是否自治缺少直接测试。

### 6.2 P0：`WorkbenchHost` 面向抽象工作台（最高优先级）

目标：让宿主只依赖 `Workbench` 基类，不再在导航、标签、生命周期、保存、撤销、渲染中判断具体类型。

实施步骤：

1. 在 `src/workbench/Workbench.h` 增加通用虚接口：
   - `virtual std::string tabTitle() const { return {}; }`
   - `virtual bool modified() const { return false; }`
   - `virtual void prepare() {}`
   - `virtual bool renderViewport() { return false; }`
   - `virtual bool handleSave() { return false; }`（返回 true 表示快捷保存已被当前工作台消费）
   - `virtual bool handleUndo() { return false; }`（返回 true 表示快捷撤销已被当前工作台消费）
   - `virtual void persist() {}`
   - `virtual void persistClassData() {}`
   - `virtual bool splitterHot() const { return false; }`
2. 六个具体工作台覆写上述接口：
   - Class：tabTitle=className、modified、prepare、renderViewport、persist、persistClassData。
   - Material：tabTitle=displayName、modified、prepare、renderViewport、persist、splitterHot。
   - Texture：tabTitle=displayName、modified、renderViewport（返回 true）、handleUndo。
   - Audio：tabTitle=displayName、modified、renderViewport（返回 true）、handleSave、handleUndo。
   - Everything：tabTitle=本地化名称、modified、prepare、renderViewport、handleSave。
   - StaticMesh：tabTitle=displayName、modified、prepare、renderViewport、handleSave、handleUndo（返回 true）。
   - Main：tabTitle=主工作台名称、modified=false。
3. `TabEntry` 只保留 `id/kind/key/Workbench* workbench`，删除六个具体工作台指针。
4. `WorkbenchHost.cpp` 中以下路径改为基类调用：`prepareTab`、`activateTabIndex`、`syncTabVisibility`、标签标题/dirty、`removeTabAt`、`persistClassEditorData`、`persistWorkbenchDataBeforeSave`、`handleActiveWorkbenchSave/Undo`、`renderActiveWorkbenchViewport`、`splitterHot`、`classEditorCameraSpeed` 传播。
5. 仅保留无法抽象的最小具体边界：具体工作台对象创建、类编辑器专属查询/打开（`classEditorWorkbench*`）、纹理 pending data 恢复。此类位置使用 `dynamic_cast` 并集中封装。
6. 验收：`WorkbenchHost.h` 删除六个具体指针；`WorkbenchHost.cpp` 的 `WorkbenchKind::`/具体工作台成员引用显著下降，只剩创建工厂和少量专属桥接；构建、CTest、六个工作台截图与交互回归通过。

实施结果（✅ 已完成）：

- `Workbench` 基类新增 `tabTitle/modified/prepare/renderViewport/handleSave/handleUndo/persist/persistClassData/splitterHot`；`renderViewport` 统一返回 bool，表示当前工作台是否接管视口渲染。
- `TabEntry` 只剩 `id/kind/key/workbench`，六种具体工作台的成员引用为 0；具体类型只保留在创建工厂和类编辑器/纹理改名等专属桥接中，共 8 处 `dynamic_cast`。
- `WorkbenchHost.cpp` 约 962 → 849 行；`WorkbenchKind::` 引用约 159 → 35，剩余用于页签 ID 解析、页签类型信息与内部导航策略，不再用于工作台能力分发。
- 标签标题/dirty、`prepare`、`onActivated/onDeactivated`、持久化、保存、撤销、视口渲染与 splitter 判断均已改为经 `Workbench` 基类分发。
- 验证：`build.bat Release` 成功；CTest 5/5；`stg_ui_node_check` 0 failure；`cec_selftest` 0 failure；`git diff --check` 通过。临时项目桌面回归：七个页签标题正确；材质/类/万物/静态网格体视口渲染正常；纹理/音频分支正常；音频切换归一化后页签出现未保存标记，Ctrl+S 保存后标记消失，Ctrl+Z 撤销恢复；静态网格体与万物编辑器 Ctrl+S 保存正常。

### 6.3 P1：工作台视图真正持有状态（下一优先级）

目标：把工作台父类的业务状态和输入/绘制职责迁入子节点或共享会话模型，消除 `friend class ...View`。

实施步骤：

1. 以最小的 `StaticMeshEditorWorkbench` 为试点：
   - 属性区状态、材质选择缓存、LOD/碰撞体编辑状态迁入 `StaticMeshEditorPropertiesView` 或其持有的编辑会话。
   - 预览浮层状态迁入 `StaticMeshEditorPreviewOverlayView`。
   - 父工作台只保留文档对象/保存协调/布局组合。
   - 删除对应 `friend` 声明。
2. 按 `Everything → Texture → Audio → Material → Class` 顺序推广；Material/Class 可先引入共享编辑会话对象，避免多个视图互相持有。
3. 视图通过回调或会话接口与父/文档交互，不再通过 `workbench_.xxx_private` 访问私有字段。
4. 验收：父工作台 cpp 明显缩小；无 `friend class ...View`；视图可单独测试/复用；构建与交互回归通过。

实施结果（`StaticMesh`、`Everything`、`Texture`、`Audio` ✅ 已完成；`Material` 第一阶段完成；`Class` 待推广）：

- 新增 `StaticMeshEditorSession`（`.h/.cpp`，已登记 `CMakeLists.txt`），持有相对路径、显示名、网格体文档、loaded/dirty、错误/状态、LOD 设置与预览级别、碰撞体预览线等共享编辑状态。
- `StaticMeshEditorPropertiesView` 自己创建并持有 `UiScrollView`、材质下拉候选缓存与选择同步状态，属性区绘制/交互（碰撞体、LOD、材质槽）整体迁入视图；`reset()` / `invalidateMaterialChoices()` 供工作台在切换资产或激活时调用。
- `StaticMeshEditorHeaderView` 与 `StaticMeshEditorPreviewOverlayView` 改为读取 `StaticMeshEditorSession`，页签栏通过回调触发保存/返回；预览浮层仍负责自身覆盖层绘制与显示开关。
- 父 `StaticMeshEditorWorkbench` 只保留资产加载/保存协调、预览渲染与相机、布局组合；cpp 约 720 → 303 行，3 个 `friend class ...View` 全部删除。
- 验证：构建成功；CTest 5/5；`stg_ui_node_check` 0 failure；`cec_selftest` 0 failure；`git diff --check` 通过。桌面回归（临时项目副本）：静态网格体编辑器正常渲染；切换默认碰撞体为“盒体”后预览碰撞线更新且页签出现未保存标记；属性区滚轮滚动正常；材质下拉可展开并切换材质；预览浮层的线框开关与渲染联动正常。
- `EverythingEditorWorkbench` 同一模式：新增 `EverythingEditorSession`，参数/预览网格/错误状态/保存快照归会话；预设视图与属性视图各自持有 `UiScrollView`，属性视图还持有材质下拉缓存、随机按钮与提示浮层状态；页签栏、预览浮层按会话读取，导出/保存/重置/返回通过回调通知工作台。父 cpp 约 950 → 400 行，4 个 `friend` 全部删除；CTest 5/5、`stg_ui_node_check` 0 failure、`cec_selftest` 0 failure；桌面回归验证预设切换、随机种子、材质下拉、恢复默认、导出到项目、页签未保存标记与预览渲染均正常。
- `TextureEditorWorkbench` 同一模式：新增 `TextureEditorSession`，纹理文档、快照/撤销重做栈、裁剪选区与拖动状态、预览缓存、贴图生成参数全部迁入会话；侧栏视图接管属性交互（重命名/裁剪/缩放/清晰化/法线/粗糙度），预览视图接管基础/法线/粗糙度卡片、裁剪框绘制与裁剪输入状态机，页签栏通过回调触发撤回/重做/重新导入/返回。父 cpp 约 911 → 81 行，3 个 `friend` 全部删除，同时删除父类重复的 `EditorContext&` 成员。CTest 5/5、`stg_ui_node_check` 0 failure、`cec_selftest` 0 failure；桌面回归验证纹理预览、重新生成法线贴图、Ctrl+Z 撤回均正常；裁剪框拖动逻辑原样迁移，但自动化合成鼠标未能稳定命中手柄，未作为通过项。
- `AudioEditorWorkbench` 同一模式：新增 `AudioEditorSession`，音频文档、播放器、波形缓存、选区拖拽状态、应用/撤销/重做状态、试听状态全部迁入会话；侧栏视图接管音频属性和编辑参数，主视图接管波形绘制与波形输入状态机，页签栏通过回调触发取消/撤回/重做。父 cpp 约 827 → 93 行，3 个 `friend` 全部删除，同时删除父类重复的 `EditorContext&` 成员。CTest 5/5、`stg_ui_node_check` 0 failure、`cec_selftest` 0 failure；桌面回归验证波形渲染、归一化勾选后 Ctrl+S 保存、Ctrl+Z 撤销均正常。
- `MaterialEditorWorkbench` 第一阶段：新增 `MaterialEditorSession`，把材质文档（`material_`/`material_id_`）、read-only/instance/dirty、编译错误、状态文本、预览形状与分隔条拖拽状态迁入会话；页签栏视图、预览浮层视图、分隔条视图迁出父类，浮层自己按自身 bounds 计算形状按钮布局，页签栏通过回调返回主工作台。`MaterialEditorWorkbench.cpp` 约 3285 → 3230 行，`friend` 从 6 个降为 3 个；桌面回归验证材质预览、切换预览形状（立方体）、修改材质属性后页签未保存标记均正常。
- `MaterialEditorWorkbench` 第二阶段：`MaterialEditorPropertiesView` 自己创建并持有 `UiScrollView`，接管属性面板/滚动内容、材质名称编辑、纹理下拉缓存与纹理槽状态；新增 `MaterialEditorNodeHelpers.h` 共享节点类型标签与向量参数标签；`selected_node_/selected_nodes_` 迁入会话。父 cpp 约 3230 → 2648 行，`friend` 从 3 个降为 2 个；桌面回归验证属性编辑（双面切换）与属性区滚动正常。
- `MaterialEditorWorkbench` 第三阶段：节点图选择/拖动/框选/连线/菜单/内联编辑/缩放平移/辅助线/纹理预览缓存等状态全部迁入 `MaterialEditorSession`；节点图画布与节点图视图的绘制、布局收集、输入状态机整体移入 `MaterialEditorNodeGraphCanvasView` / `MaterialEditorNodeGraphView`；节点图相关纯函数与 UI ID 抽到 `MaterialEditorNodeGraphHelpers.h`。`MaterialEditorWorkbench.cpp` 约 2648 → 654 行，`MaterialEditorViews.cpp` 约 2393 行，`MaterialEditorWorkbench.h` 中 6 个 `friend` 全部删除。CTest 5/5、`stg_ui_node_check` 0 failure、`cec_selftest` 0 failure；桌面回归验证节点拖动、选中节点后属性面板联动、添加节点菜单展开并创建新节点均正常。
- `ClassEditorWorkbench` 第一阶段：新增 `ClassEditorSession`，把类模板 `template_actor_`、类名/类型标识/来源/只读/dirty、继承组件列表、选中与滚动组件、组件变换模式与拖动/gizmo 状态、右键菜单状态、基础参数与组件参数控件轴值、网格体/材质/音频下拉缓存等状态迁入会话；`ClassEditorHeaderView` 迁出父类，页签栏按会话数据渲染，并通过 `persistClassData()`/`classReadOnly()`/`classSourceLabel()` 公开操作与工作台交互。父 cpp 约 2809 → 2781 行，`friend` 从 6 个降为 5 个；CTest 5/5、`stg_ui_node_check` 0 failure、`cec_selftest` 0 failure；桌面回归验证类编辑器渲染与组件变换模式切换（旋转）正常。
- `ClassEditorWorkbench` 第二阶段：类编辑器共享辅助函数与 UI ID 抽到 `ClassEditorHelpers.h`（搜索匹配、组件标签、矩阵/射线工具、右键菜单布局等）；`ClassEditorGraphView` 接管组件树绘制、搜索、右键菜单触发与组件拖拽/重排交互，`ClassEditorContextMenuView` 接管右键菜单/添加组件子菜单绘制；父工作台公开组件树所需编辑操作。父 cpp 约 2781 → 2125 行，`friend` 从 5 个降为 3 个（基础参数、组件参数、视口边框）；CTest 5/5、`stg_ui_node_check` 0 failure、`cec_selftest` 0 failure；桌面回归验证组件树渲染、右键菜单展开与“添加组件”子菜单展开正常。
- `ClassEditorWorkbench` 第三阶段：`ClassEditorBasicParamsView` 自己持有基础参数滚动节点并接管基础参数面板/滚动内容；`ClassEditorComponentParamsView` 自己持有组件参数滚动节点并接管组件参数、只读组件参数与滚动内容；`ClassEditorViewportFrameView` 接管视口边框、变换模式按钮、相机速度控件、轴向指示器和空根占位绘制，通过 `previewCamera()`/`viewportSpeedRect()`/`updatePreviewBounds()` 公开接口与工作台交互。父 cpp 约 2125 → 1346 行，最后 3 个 `friend` 删除；CTest 5/5、`stg_ui_node_check` 0 failure、`cec_selftest` 0 failure；桌面回归验证类编辑器渲染、基础参数“启用物理”切换与组件动作模式切换正常。
- **P1 收尾**：六个工作台（`StaticMesh`、`Everything`、`Texture`、`Audio`、`Material`、`Class`）的 `friend class ...View` 全部清零，编辑/交互状态已迁入各自会话或视图，父工作台保留加载/保存协调、渲染资源与布局组合。

### 6.4 P2：复合节点输入阶段收口（再下一优先级）

目标：继续按 `inputSelf` 模式拆分仍混合输入判断与绘制的复合节点，减少双遍遍历中的状态计算。

实施步骤：

1. 类编辑器组件图/上下文菜单、CanvasOverlay、其他仍有直接输入判断的复合节点拆出 `handleXxxInput` 与 `drawXxx`。
2. 立即模式菜单/内联字段优先节点化；无法节点化时，把输入路径集中在 `inputSelf`。
3. 减少 `ctx_.input.ui_draw_phase` 在业务类中的散落判断；阶段判断收敛到 UI 内核或节点输入入口。
4. 做一次 UI 帧耗时测量，确认双遍 `drawSelf` 的成本；必要时保留输入帧只处理交互控件、绘制帧只负责渲染的拆分。
5. 验收：复合节点绘制函数不再修改交互状态；输入/绘制帧单元测试和实际交互回归通过。

实施结果（✅ 本轮已完成）：

- 业务代码中的 `ctx_.input.ui_draw_phase` 与局部 `input_phase` 判断已清零：阶段判断统一走 `Ui::isInputPhase()`，`core` 之外的 `src` 已不再直接读取 `ui_draw_phase`。
- `AudioPlayerDialogPanel` 新增 `inputSelf`：进度条与音量的按下/拖动/释放状态机从 `drawSelf` 迁出，绘制阶段只读状态绘制。
- `ClassEditorContextMenuView` 的子菜单悬停展开/收起改用 `ui.isInputPhase()`；`TerrainSectionPanel` 的纹理打乱拖动重置同样改用 `ui.isInputPhase()`。
- `ClassEditorGraphView` 新增 `inputSelf` 与 `handleGraphInput`：右键上下文菜单、组件拖拽起点/移动、松手重挂等交互状态全部离开 `drawSelf`；`drawSelf` 只保留文本输入框、列表行等立即模式控件与拖拽高亮/标签绘制，`postDraw` 仅负责覆盖层绘制。
- `MaterialEditorNodeGraphCanvasView::handleNodeGraphInput` 只在 `inputSelf` 中调用，函数内恒真的 `input_phase` 局部常量已移除；右键平移、连线拖动、框选等判断直接按输入帧语义执行。
- `UiNodeCheck.cpp` 新增 `SplitProbeNode` / `FallbackProbeNode`：验证输入帧调用 `inputSelf` 而绘制帧只调用 `drawSelf`，以及未覆写 `inputSelf` 的节点在输入帧回退复用 `drawSelf`。
- 验证：`build.bat Release` 成功；CTest **5/5** 通过；`stg_ui_node_check` **0 failure**；`cec_selftest` **0 failure**。

剩余（未在本轮完成）：`CanvasOverlayPanel` 等仍以立即模式控件和悬停读取为主的复合节点尚未逐一 `inputSelf` 化；`InputState::ui_draw_phase` 已收敛到 `Ui` 内部写入，可考虑后续删除该字段或改为 `Ui` 私有阶段。双遍遍历的 UI 帧耗时专项测量已在 6.5 补做。

补充说明：本节验证在本机工作区完成（`D:\github-clone\STGMapEditor`），文档前文提到的 `build/ui_refactor_baseline.png` 与 `E:\WorldCreator\...` 路径属于上次会话环境，本工作区不存在该基线文件；本轮改用 `--shot build/ui_after_closeout.png --tool 2` 生成主界面截图人工核对（1440×860，界面正常、无报错）。截图哈希与旧基线不同是项目路径与启动项目状态不同所致，非本次改动引起的回归。

### 6.5 P3：依赖收窄、稳定身份与遗留清理

1. **EditorContext 收窄**：按领域为视图提供窄接口/服务集合，减少 89 处全量 `EditorContext&` 依赖；先处理新拆出的资产视图和工作台视图。
2. **稳定交互身份**：统一行/控件 ID 分配器，逐步替换硬编码区间（如 `2140xxx`、`2150xxx`、`2160xxx`）。
3. **遗留滚动与布局**：`LeftDockPanel` 标签条迁到 `UiScrollView`；继续减少父节点手工计算滚动内容高度/子控件 bounds。
4. **依赖与代码清理**：清理 `MaterialBrowserPanel.cpp` 等遗留的未使用领域 include；补充节点级测试，覆盖视图独立行为和 `WorkbenchHost` 的抽象接口调用。
5. 验收：关键依赖计数下降，无功能回退，自动化与截图/交互验证通过。

实施结果（本轮已完成）：

- **统一 UI ID 分配器**：新增 `src/editor/EditorUiIds.h`，定义 `UiIdRange`（`control/row/secondaryRow/grid`）与 `ui_id_ranges::...`；`src/panels/AssetBrowserIds.h` 的 `AssetBrowserIdRange` 改为 `using AssetBrowserIdRange = UiIdRange;`，原 `asset_id_ranges::...` 用法不变。`LeftDockPanel`（2300000）、`WorkbenchTabBarPanel`（2500000）、`ComponentParamView`（2190000）、`CanvasOverlayPanel`（2400000）、`ObjectSectionPanel`（2070000）、`DialogPanels`（2670000），以及 `AudioEditorViews`、`ClassEditorHelpers`、`EverythingEditorViews`、`MaterialEditorNodeGraphHelpers`、`StaticMeshEditorViews`、`TextureEditorViews`、`ClassEditorViews` 和 `AudioBrowserView` 中的硬编码 UI ID 全部迁到分配器；同步修复原来的区间冲突（`2160000` 曾同时被静态网格体编辑器与组件参数面板使用，拆为 `kStaticMeshEditor` 与 `kComponentParam`；材质暴露参数 `2140000` 与资产页签冲突，拆为 `kMaterialExposedParam`；纹理预览 `2160000` 拆为 `kTextureEditorPreview`）。`git grep` 复核 `src/` 中已无遗留的六/七位硬编码 UI ID 常量。
- **EditorContext 收窄**：新增 `src/editor/EditorViewContext.h/.cpp`，从 32 个引用成员的 `EditorContext` 中抽出资产视图与工作台视图实际使用的 15 个服务/状态引用（本轮补入 `layout` 后为 16 个）（`ui/input/window/document/materials/textures/meshes/audios/history/preferences/status/selection/view/workbenches/dialogs`），保留 `EditorContext&` 可隐式转换为窄上下文的构造与 `from(ctx)`。8 个资产视图（`Audio/Texture/Mesh/SkeletalMesh/Animation/Material/MaterialInstance/CustomNode`）与 6 个工作台视图文件（`Audio/Class/Everything/Material/StaticMesh/TextureEditorViews`）的构造参数和成员改为 `EditorViewContext`，`AssetThumbnailService::bindContext` 改为绑定窄上下文；`MaterialBrowserPanel` 持有 `view_ctx_` 并统一下发给 8 个子视图；6 个工作台构造内创建 `EditorViewContext view_ctx` 后传给子视图；`AudioEditorSession`/`TextureEditorSession` 的上下文参数也统一为 `const EditorViewContext&`。`grep "EditorContext&"` 在这些收窄后的视图/会话文件中为 0；`Workbench` 基类、`MainWorkbench`、`ComponentParamView` 等未迁移面板仍保留完整上下文，作为下一阶段事项。
- **LeftDockPanel 标签条迁移**：删除自绘 `tab_scroll_`、`tab_track_*`、`tab_strip_*`、`tab_max_scroll_`、`dragging_tab_scrollbar_` 与 `updateSelf`，页签栏改由 `UiScrollView` 子节点承载（`setHorizontal(true)`、`setRowStep(46)`、`setHorizontalBarThickness(4)`、内容绘制回调 `drawTabs`）；滚轮、视口裁剪、横向滚动条绘制与命中均归通用滚动视图。页签 ID 使用 `ui_id_ranges::kLeftDockTabs.control(index)`；`drawSelf` 只负责布局、内容宽度/滚动定位与分隔线。`UiScrollView` 新增 `setHorizontalBarThickness`、`draggingScrollBar()`、`Ui::mouseState()`，并将横向滚动条命中/按下/拖动/释放状态机放在 `inputSelf`（输入帧）——修正了初版落在 `drawSelf` 导致绘制期改状态的问题；`UiNodeCheck.cpp` 新增 `testHorizontalScrollBar`，覆盖输入帧抓取滑块、绘制两次不改状态、拖动越界钳制、点击轨道居中、移出视口继续拖动、视口外释放结束、隐藏滚动条不可抓取。
- **WorkbenchHost 抽象接口测试**：新增 `tests/WorkbenchHostCheck.cpp` 与 `stg_workbench_host_check`；根 `CMakeLists.txt` 把编辑器主体源码（除 `main.cpp` 与 `app.rc`）拆成静态库 `stg_editor_core`，供 `STGMapEditor` 与测试目标共用。测试在无窗口环境中构造真实 `EditorContext`（各服务默认构造）和 `UiGroupNode` 层，经 `IWorkbenchHost*`/`IWorkbenchRuntime*` 接口覆盖：主工作台注册/页签信息/主页签不可关闭、空或缺失资产请求的 no-op、`openMaterialBrowser` 转 dock、`layoutWorkbenches`、`persistClassEditorData`/`persistWorkbenchDataBeforeSave`/`syncWorkbenchTabsToProject`/`resetClassEditorTemplate`/`restoreWorkbenchTabs`/`closeClassEditorTabs`、相机速度透传；万物编辑器页签的创建/复用/激活/关闭/挂载与卸载、`returnToMainWorkbench`/`switchToPreviousWorkbench`/`switchWorkbench`/`activateWorkbenchTab`、`handleActiveWorkbenchSave/Undo/Input`、`renderActiveWorkbenchViewport`、`splitterHot`；以及零页签、`registerMainWorkbench(nullptr)` 与未 `bindContext` 宿主的空安全调用。实际运行 **65 项检查、0 失败**，并纳入 CTest `workbench_host`。
- **双遍 UI 遍历耗时测量**：`EditorApp` 在 `--bench` 模式为 `updateUi()` 增加独立计时（`bench_ms_ui_input_`），`drawFrame()` 原有 `drawUi()` 计时保留（`bench_ms_ui_`）；`reportBenchIfDone()` 与日志新增 `[bench] ui traversal: input=...ms draw=...ms total=...ms`。本机 Release、1440×860、主工作台默认场景 `--bench 3` 实测：`frames=555 avg=5.41ms p50=5.98 p95=7.40 max=69.71 avg fps≈184.7`，`scene=0.85ms`、`ui(input)=0.235ms`、`ui(draw)=0.397ms`、两遍合计 `0.632ms`、`present=3.87ms`（同次运行 `--bench 2` 复核为 input 0.249ms + draw 0.389ms = 0.638ms）。说明：`ui(draw)` 目前包含 `drawUi()` 内的 `beginDrawPass + 背景/弹窗节点树 draw + endFrame`，`ui(input)` 包含 `updateUi()` 的节点 update/inputSelf；数值为软件光栅默认场景，仅作回归参照，未纳入正式断言。
- **回归与验证**：`build.bat Release` 成功；CTest **6/6** 通过（原 5 项 + `workbench_host`）；`stg_ui_node_check`、`cec_selftest`、`stg_workbench_host_check` 均 0 失败；`git diff --check` 通过；`--shot build/ui_after_closeout.png --tool 2` 生成 1440×860 主界面截图，人工核对界面完整、左 dock 对象页签与内容正常、无报错。

（6.6 当轮的待办，第 1~3 项已在 6.7 完成，保留为历史记录；最新待办见文末 6.7。）

仍待后续：

1. 工作台层与参数/对话框子树已收窄，但仍有 12 个面板持有完整 `EditorContext&`：`BottomBarPanel`、`CanvasOverlayPanel`、`LeftDockPanel`、`MapOverviewPanel`、`ObjectListPanel`、`ObjectSectionPanel`、`RegionListPanel`、`RegionSectionPanel`、`RightPanelPanel`、`TerrainSectionPanel`、`TopBarPanel`、`WorkbenchTabBarPanel`；`MainWorkbench`、`WorkbenchHost`、`DialogRouter` 与服务类仍保留完整上下文。这些面板合计用到 32 个成员中的 30 个，不适合再合成巨型结构，后续宜逐域/逐小面板拆分。
2. `WorkbenchHost` 测试新增了 3 个对话框的构造烟雾检查；具体资产编辑器（材质/纹理/音频/静态网格体/类编辑器）的创建分支仍依赖真实资产与 GPU/项目上下文，尚未在无窗口测试中逐一实例化，目前由构建、CTest 与主界面截图覆盖。
3. 部分旧业务复合节点（如 `CanvasOverlayPanel` 等）仍保留立即模式控件与绘制期悬停读取，`inputSelf` 化可按 6.4 的后续清单继续；`InputState::ui_draw_phase` 已删除，输入帧/绘制帧阶段来源仅由 `Ui` 内部保存的输入快照表达。
4. 页签栏/左 dock 的拖动滚动条行为已由 `UiNodeCheck.cpp` 的内核级测试覆盖，但真实窗口中的鼠标拖动、右键关闭、溢出滚动与 tooltip 属于图形交互，本机自动化未做合成鼠标逐项回归；已通过主界面截图核对静态显示。

### 6.6 本轮（工作台/参数/对话框上下文收窄）实施结果

1. **工作台层收窄**：`EditorViewContext` 增加 `EditorLayout& layout`，共 16 个成员；`Workbench` 基类改为持有 `EditorViewContext ctx_`，6 个编辑器工作台（Audio/Class/Everything/Material/StaticMesh/Texture）的构造参数改为 `EditorViewContext`；`MainWorkbench` 构造仍接收完整 `EditorContext&` 以构建子面板，但只把窄上下文传给基类。
2. **移除 `InputState::ui_draw_phase`**：`core/include/platform/Window.h`、`core/src/ui/Ui.cpp`、`core/src/platform/Window.cpp` 中对该字段的声明、写入与复位全部删除；输入/绘制帧分离继续由 `Ui` 内部的输入快照实现。
3. **参数面板窄上下文**：新增 `src/editor/EditorParamContext.h/.cpp`，14 个成员（`ui/document/materials/meshes/audios/history/status/selection/tool/view/sun_sky/interaction/project_workflow/workbenches`）；`ParamPanel`、`LightSectionPanel`、`ObjectParamView`、`ObjectBaseParamView`、`ObjectPhysicsParamView`、`RegionParamView`、`ComponentParamView` 的构造参数和 `ctx_` 成员改为 `EditorParamContext`（按值持有，隐式转换自完整上下文）；`ObjectEditCommands` / `RegionEditCommands` 改为持有 `EditorParamContext&`，`ObjectBase/ObjectPhysics/RegionParamView` 的 `commands_` 绑定到成员 `ctx_`，避免绑定到构造参数临时对象造成悬空引用。
4. **模态对话框窄上下文**：新增 `src/editor/EditorDialogContext.h/.cpp`，16 个成员（`ui/input/document/textures/meshes/audios/project_workflow/preferences/status/view/session/diagnostics/options/rasterizer/workbenches/dialogs`）；`DialogPanels` 的 7 个对话框与 `CreateClassDialogPanel`、`AudioPlayerDialogPanel` 的构造参数和成员改为 `EditorDialogContext`；`DialogRouter` 仍绑定完整上下文，`EditorApp` 的调用点依赖隐式转换不变。
5. **附带清理**：6 个编辑器工作台构造内冗余的 `EditorViewContext view_ctx = ctx;` 局部别名已删除，子视图直接接收 `ctx`；`MaterialBrowserPanel` 删除未使用的完整上下文成员，构造参数与成员改为 `EditorViewContext`；根 `CMakeLists.txt` 的 `STG_EDITOR_CORE_SOURCES` 登记 `EditorParamContext.cpp`、`EditorDialogContext.cpp`。
6. **测试与验证**：`tests/WorkbenchHostCheck.cpp` 增加 `testDialogContexts`，在无窗口环境用完整上下文构造 `ConfirmDialogPanel`、`AudioPlayerDialogPanel`、`CreateClassDialogPanel` 并检查子节点非空；`build.bat Release` 成功，CTest 6/6 通过，`cec_selftest`、`stg_ui_node_check` 均 0 失败，`stg_workbench_host_check` 66 项检查 0 失败；`--shot build/ui_after_closeout.png --tool 2` 截图（1440×860）人工核对界面正常；`git diff --check` 通过。

### 6.7 本轮（剩余面板/宿主/服务收窄、复合节点收口与资产编辑器测试）实施结果

1. **剩余 12 个面板全部脱离完整 `EditorContext&`**：新增 5 个领域窄上下文（均为隐式转换自完整上下文，源码登记在根 `CMakeLists.txt` 的 `STG_EDITOR_CORE_SOURCES`）：`EditorCanvasContext`（15 成员，供 `CanvasOverlayPanel`）、`EditorDockContext`（6 成员，供 `LeftDockPanel`/`WorkbenchTabBarPanel`）、`EditorSidebarContext`（15 成员，供 `RightPanelPanel`/`MapOverviewPanel`/`ObjectListPanel`/`RegionListPanel`）、`EditorShellContext`（11 成员，供 `TopBarPanel`/`BottomBarPanel`）、`EditorLeftSectionContext`（18 成员，供 `TerrainSectionPanel`/`RegionSectionPanel`/`ObjectSectionPanel`）。12 个面板的构造参数与 `ctx_` 成员改为对应领域上下文，`EditorContext&` 在 `src/panels` 中清零。
2. **工作台壳层收窄**：`EditorViewContext` 补入 `DockState& dock`（共 17 成员）；`WorkbenchHost` 改为 `std::optional<EditorViewContext>`，覆盖全部工作台创建、导航、布局、持久化路径并保留未绑定时的空安全；`DialogRouter` 改为 `std::optional<EditorDialogContext>`，`bindContext` 仍接收完整上下文并隐式收窄。`MainWorkbench` 构造不再接收 `EditorContext&`，改为 `MainWorkbench(EditorViewContext, unique_ptr<CanvasOverlayPanel>, unique_ptr<LeftDockPanel>, unique_ptr<RightPanelPanel>)`，由 `EditorApp::buildUiTree()` 注入各领域子面板（左 dock 内容面板与右栏子面板的构造仍经隐式转换）。`WorkbenchHost`/`DialogRouter`/`EditorApp` 现在仍持有完整 `EditorContext` 的只剩 `EditorApp` 自身与 `EditorContext.cpp`（聚合根）。
3. **全部 17 个服务类与输入路由收窄**：`AudioService`、`MeshService`、`TextureService`、`MaterialService`、`ScenePicker`、`EditorDiagnostics`、`EditorDocument`、`EditorHistory`、`EditorPreferences`、`EditorSession`、`SunSkyController`、`InteractionController`、`PlacementController`、`ProjectWorkflow`、`ViewportGizmoOverlay`、`ViewportOverlayRenderer`、`EditorInputRouter` 各自定义只含实际读取成员的嵌套 `Context` 结构（成员数 1~20 不等），以 `std::optional<Context>` 保存，`bindContext(EditorContext&)`/构造签名保持兼容，内部不再持有完整 `EditorContext`；`ProjectWorkflow.cpp` 的两个自由辅助函数改为接收 `EditorDocument&`/`EditorViewState&`。
4. **复合节点输入阶段收口**：`CanvasOverlayPanel` 新增 `inputSelf`，输入帧只探测相机速度滑条（`drawCameraSpeedControl`），其余浮层图标/徽标/文本均为纯绘制；`LeftDockPanel` 的页签悬停提示（`tab_tooltip_`/`tooltip_x/y`）改为仅在输入阶段更新或清空，绘制阶段只读；`ObjectSectionPanel` 的自定义类右键菜单（关闭、行命中、菜单外左键关闭）用 `ui.isInputPhase()` 限定，绘制阶段不改菜单状态。
5. **资产编辑器创建分支测试**：`tests/WorkbenchHostCheck.cpp` 的 `TestEnv` 绑定全部服务上下文，新增 `testAssetEditorBranches` 与 `testAssetEditorFileBranches`：在无窗口环境经 `IWorkbenchHost` 实际覆盖类编辑器（内置 `actor` 类创建/关闭）、材质编辑器（`builtin:default`）、纹理编辑器（`openPendingTextureEditor`）、音频编辑器与静态网格体编辑器（临时目录 `%TEMP%/stg_ui_refactor_check` 下写入最小 `.pdaudio`/`.pdmesh` 资产后创建标签页，用例结束后清理）；连同一切编辑器与对话框烟雾，共 **72 项检查、0 失败**。
6. **回归与验证**：`build.bat Release` 成功；CTest **6/6** 通过；`cec_selftest` 0 失败；`stg_ui_node_check` 0 失败；`stg_workbench_host_check` 72 项检查 0 失败；`git diff --check` 通过；`--shot build/ui_after_round3.png --tool 2`（1440×860）截图核对界面正常，与上一轮截图一致。

现在仍待后续：

1. 真实窗口中鼠标拖动页签滚动条、右键关闭页签、溢出滚动与 tooltip，以及画布速度滑条拖动、对象类右键菜单，仍属于图形交互回归，本机自动化只覆盖了内核级测试与静态截图，未做合成鼠标逐项验证。
2. `EditorContext` 仅剩 `EditorApp`（聚合根）与上下文转换构造函数引用；若后续再拆服务，可按现有窄上下文继续拆分 `DialogRouter` 的子对话框直传路径等。