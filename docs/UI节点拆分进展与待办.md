# STGMapEditor UI 节点职责拆分：进展与待办

> 文档用途：记录 UI 节点职责拆分的已完成成果、验证证据与剩余事项，供后续会话直接接着推进。
> 当前仓库状态：分支 `everything-creator`，HEAD `ecbb1b4`（UI重构-3，前序 25 个输入/绘制与裁剪改动已提交）；本轮继续完成的 `UiNode::inputSelf` 与材质节点图输入/绘制函数拆分改动共 7 个状态条目（含本文档），尚未提交。
> 最近完整验证：`build.bat Release` 成功，CTest 5/5 通过，`stg_ui_node_check` 与 `cec_selftest` 均 0 失败，`git diff --check` 通过。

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
