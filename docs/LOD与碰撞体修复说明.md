# LOD 展示与碰撞体修复说明

> 本轮修复三个问题：静态网格体编辑器生成 LOD 后看不到层级；复杂多面体碰撞体与原网格差异过大；类编辑器中新建碰撞体不可见，且缺少胶囊体/球体形状。改动尚未提交。

## 1. 静态网格体编辑器：LOD 层级展示与生成可靠性

### 根因

- 原有 UI 只有一排很小的 `LOD0..N` 按钮，生成后没有层级列表、三角形统计、简化比例或切换阈值，用户很难判断生成结果。
- `generateMeshLods` 在简化过程中把三角形叉积长度阈值写成 `1e-14`，但后续 `prepareMesh` 校验要求叉积平方 `> 1e-12`（即长度 `> 1e-6`）。简化可能产出面积落在两者之间的退化三角形。
- 生成某一级失败时，函数直接返回 `false`，`StaticMeshEditorSession::regenerateLods` 随即丢弃已经成功生成的 LOD1、LOD2。测试项目的 `han_city_2_Han_City.pdmesh` 正是在生成 LOD3 时触发 `Degenerate triangle 8`，结果点击“生成 LOD”后看不到任何层级。

### 改动

- `core/src/render/MeshLod.cpp`
  - 简化折叠校验使用与 `prepareMesh` 一致的三角形叉积长度阈值（`1e-6`）。
  - 某一级简化/拓扑校验失败时保留前序成功级别；仅当没有任何级别生成时才返回失败。
- `src/workbench/StaticMeshEditorSession.*`
  - 区分“生成失败”和“没有可继续简化的层级”，并给出明确提示文案。
  - 成功时显示“已生成 N 个高级别 LOD（LOD1–LODN）”。
- `src/workbench/StaticMeshEditorViews.cpp`
  - 属性区改为“汇总 + 层级列表”：
    - 每级整行可点击，选中行高亮并立即切换视口预览。
    - 显示 LOD 编号、源网格/简化层级、三角形数、相对 LOD0 的百分比、屏幕占比切换阈值。
    - LOD0 显示“始终显示”。
    - 列表高度计入滚动内容高度，级数变化后不会截断。
  - 生成/清除/错误提示状态在会话中同步维护。

### 验证

- 真实资产 `han_city_2_Han_City.pdmesh`：修复前 LOD3 报 `Degenerate triangle 8` 且返回失败、输出 0 级；修复后成功返回 LOD1（1626 三角形）和 LOD2（865 三角形），不再报错。
- 真实资产 `圆石2_33846.pdmesh`：生成 3 级（1943 / 971 / 466 三角形）。
- 交互式桌面验证：点击“生成 LOD”后，静态网格体编辑器属性区从“仅 LOD0”变为 LOD0–LOD2 列表，显示 1626（51%）、865（27%）和 0.5 / 0.25 阈值；点击 LOD2 后预览区标题切换为 LOD2、三角形 865。
- 截图：`build/ui_verify/lod_generated_with_collider.webp`、`build/ui_verify/lod_list.png`。

## 2. 复杂多面体碰撞体：贴合度与线框可读性

### 根因

- 体素分解后用“体素中心凸包”再按区域包围盒做非均匀拉伸，导致凸包越过真实外轮廓；`han_city_2_Han_City.pdmesh` 初始结果体积约为原网格的 **2.0 倍**，包围盒超出约一个体素（约 1.75m）。
- 复杂分解默认只有 16 个部件、每部件最多 64 顶点；圆石类网格会生成 16 个部件、381 顶点、2107 条线框边，视觉上非常杂乱。
- 凸包体积累计依赖 `buildConvexHullMesh` 的三角化。在共面点较多的网格上，其三角面会重叠/不一致，例如 `Han_City` 真实凸包体积约 46,362，旧构建器输出约 118,640，直接影响凹度判断和分割决策。
- 线框提取把“同一支撑平面上的任意顶点对”都当作棱边，因此长方体面的对角线也会被画出，进一步放大视觉混乱。

### 改动

- `core/src/physics/ColliderDecomposition.cpp`
  - 区域凸包优先使用区域内原始表面顶点的方向极值采样（`sampleExtremePoints`），避免中心点凸包拉伸；表面顶点不足或明显欠覆盖时回退到占据体素凸包。
  - 区域实体体积按“原网格体积 / 体素实体体积”归一化，避免表面体素壳导致凹度判断失真。
  - 严重欠拟合（凸包体积低于实体体积 25% 以上）的区域继续分割，避免把采样不足误判为已经贴合。
  - 最终部件支持自适应顶点预算：如果按部件预算采样后体积明显低于该区域目标，则提升到最多 128 顶点，仅影响需要更高精度的部件。
- `core/src/physics/ColliderBuilder.cpp`
  - 复杂多面体单部件基础预算放宽为 `max(64, hull_vertex_budget)`；欠覆盖部件以 0.95 体积覆盖率为目标逐步翻倍采样。
  - 增加全局硬上限：碰撞体总顶点数不超过 `floor(源网格顶点数 × 0.6)`；低点数网格按总上限 / 12 限制部件数，确保每个部件有足够顶点；若仍有部件总量超限，则按比例分配预算并从原始表面点重新采样。
  - 最终凸包顶点裁剪到源网格包围盒内，避免体素回退造成越界。
- `core/src/physics/ColliderShape.cpp`
  - 凸包线框只在“一对顶点存在至少两个不同支撑平面”时判定为真实棱边，去掉共面内部连线和对角线。
  - 为球体、胶囊体、圆柱体生成真实曲面轮廓线框（而非包围盒）。

### 量化结果（真实项目网格）

| 资产 | 修复前 | 修复后 |
|---|---|---|
| `han_city_2_Han_City.pdmesh` | 16 部件，凸包体积累计算约 2.00×，包围盒越界约 1.75m，线框约 520 条 | 16 部件，238 顶点（上限 2621），体积比约 1.11×，凸包顶点裁剪到源包围盒内，线框 477 条 |
| `han_city_2_SimpleTree.pdmesh` | 16 部件，体积比约 1.26×，线框 1169 条 | 6 部件，64 顶点（上限 79），体积比约 0.97×，线框 104 条 |
| `圆石1_94572.pdmesh` | 16 部件，273 顶点，1184 条线框，体积比约 1.15× | 5 部件，233 顶点（上限 1299），线框 651 条，体积比约 1.00× |
| `圆石2_33846.pdmesh` | 16 部件，381 顶点，2107 条线框，体积比约 1.01× | 5 部件，256 顶点（上限 1299），线框 684 条，体积比约 1.00× |

> 体积比由碰撞形状部件重新求凸包体积后与原网格体积比较。合成圆环 64×24 的新版复杂碰撞体积比约 0.895（192/921 点），程序化岩石约 0.905（256/921 点）。所有统计网格的总点数均不超过 60% 上限。

### 验证

- 新增自动化断言：
  - 复杂多面体体积相对源网格保持在合理区间。
  - 复杂多面体包围盒不超出源网格。
  - 默认圆环凹形碰撞体的体积比保持接近源网格。
  - 立方体凸包只输出 12 条真实棱边、不输出面对角线。
  - 复杂多面体总顶点数不超过 `floor(源顶点数 × 60%)`（覆盖生成岩石、默认圆环与低多边形圆环）。
- CTest 全量通过（详见第 4 节）。
- 截图：`build/ui_verify/class_complex_collider.png`（TestCity 复杂碰撞线框）、`build/ui_verify/lod_generated_with_collider.webp`（静态网格体编辑器中的复杂碰撞预览）。

## 3. 类编辑器：碰撞体可见性与盒体/胶囊体/球体支持

### 根因

- `ColliderComponent` 原来没有“显式基础形状”字段；形状由源网格/图元推导。类编辑器中新建碰撞体使用 Auto 模式，当父网格资产默认碰撞为“无”时，`ensureShape` 返回空形状，视口不可见。
- 类编辑器碰撞体线框使用深度测试，且新碰撞体默认位于网格中心、尺寸与网格重合时容易被实体表面遮住。
- 原绘制逻辑只有凸包时会画真实棱边，球体/胶囊体/长方体退化为绘制局部包围盒。
- 场景文本虽然写出 `shape_key`，但读取时未应用；类脚本模板也只保存变换等少量字段，没有形状持久化。

### 改动

- 核心形状模型
  - `core/include/scene/ColliderComponent.h` 新增 `ColliderShapePreset { Auto, Box, Capsule, Sphere }`、`shapePreset()/setShapePreset()`。
  - 显式形状在 `ensureShape` 中直接生成：盒体/球体走解析图元构建，胶囊体直接生成 `ColliderShapeKind::Capsule`；不受网格“默认碰撞=无”影响。Auto 保持旧类原有行为。
  - 碰撞体缓存完整 `wireSegments()`；球体绘制三向大圆，胶囊体绘制上下圆环、母线、球冠弧线；圆柱同样使用曲面轮廓。
  - 胶囊体物理代理按轴向 3–8 个小球近似，并按体积比重分配密度以保持质量；预览与存档仍是完整胶囊形状。
- 持久化
  - 场景文本在碰撞体行末追加 `auto/box/capsule/sphere` 预设字段，旧场景缺少该字段时回退 Auto（追加在行末，兼容旧解析）。
  - `PdClassStore` 的 pdclass 块增加 `shape_preset`，并保存/应用完整碰撞体参数。
  - 新语法 `.pdscript` 路径补充 `shape_preset` 及其他碰撞体参数字段，并在 `EditorDocument::applyScriptComponentParams` 中应用回组件。
- 类编辑器
  - 右键“添加组件”和组件搜索目录新增“盒体碰撞体 / 胶囊体碰撞体 / 球体碰撞体”（内部 kind 1/3/4）。
  - 新碰撞体按父网格体的实际包围盒（含组件局部变换后的 AABB）初始化偏移和缩放，创建后立即可见、尺寸合适。
  - 类编辑器碰撞体线框使用完整 `wireSegments()` 并关闭深度测试，新建碰撞体即使与网格重合也可见。
  - 类编辑器组件参数面板与主编辑器组件参数面板增加“基础形状”盒体/胶囊体/球体按钮，切换后立即重建形状并刷新预览。
- 主视口碰撞体叠加绘制同步改用完整 `wireSegments()`，所以胶囊/球体在主视口也不再显示成包围盒。

### 交互验证

1. 打开 `TestRock` 类，组件树右键 →“添加组件”子菜单包含：
   - 网格体组件
   - 盒体碰撞体
   - 音源组件
   - 胶囊体碰撞体
   - 球体碰撞体
2. 在 `static_mesh_1` 行执行“添加组件 → 胶囊体碰撞体”：
   - 生成 `capsule_collider_1 (Capsule)`，自动选中；
   - 右侧“基础形状”中“胶囊体”高亮，组件信息显示 `Capsule LOD0 parts 1 verts 8`；
   - 线框初始化为约 0.64 缩放、偏移约 `{0.03, 0.64, -0.05}`，视口中立即可见。
3. 选中 `collider_1 (Sphere)`，点击“基础形状”中的“胶囊体”，组件树与视口立即从 `Sphere` 切换为 `Capsule`，类页签出现未保存标记。
4. Ctrl+S 后临时类脚本新增：
   - `$::addChildComponent(static_mesh_1, capsule_collider_1);`
   - `capsule_collider_1.shape_preset = 2;`
   - 新碰撞体的偏移/缩放与其他碰撞体参数。
5. 重新加载临时项目后，`collider_1 (Capsule)` 与 `capsule_collider_1 (Capsule)` 同时存在且视口中均可见。

截图：`build/ui_verify/class_capsule.png`、`build/ui_verify/class_sphere.png`、`build/ui_verify/class_capsule_reload.png`、`build/ui_verify/class_add_collider_menu.webp`、`build/ui_verify/class_new_capsule_visible.webp`、`build/ui_verify/class_shape_switch_capsule.webp`。

## 4. 自动化与构建验证

- `cmd /c E:\WorldCreator\STGMapEditor\build.bat Release`：成功。
- CTest（Release，TEMP/TMP 指向可写临时目录）：**6/6 通过**。
  - `render_d3d11`
  - `editor_logic`
  - `ui_node`
  - `workbench_host`（91 checks，0 failures）
  - `asset_formats`（含新增 LOD/碰撞体断言）
  - `render_shader_reload`
- `stg_ui_node_check.exe`：0 failures。
- `cec_selftest.exe`：0 failures（含新增显式形状、线框、网格默认碰撞为无、场景存档恢复、胶囊物理代理断言）。
- `git diff --check`：通过。

## 5. 工作台页签拖动排序与项目记忆（后续追加）

### 改动

- `IWorkbenchHost` 新增 `moveWorkbenchTab(tab_id, target_index)`，目标索引是页签最终槽位。
- `WorkbenchHost::moveWorkbenchTab`：
  - 主工作台固定在索引 0，不参与拖动；其它工作台页签可在非主槽位之间移动。
  - 移动后按稳定 page id 重新定位当前激活页签，激活页签跟随移动且不会被误切换。
  - 立即调用 `syncProjectTabs()`，将新顺序写入项目 `opened_tabs`，并保持 `focused_tab` 指向当前激活页签。
- `WorkbenchTabBarPanel`：
  - 按下非主页签后移动超过 4px 进入拖动；按鼠标横坐标选择最近的非主页签槽位，目标页签底部显示强调色落点条。
  - 鼠标释放时调用宿主 `moveWorkbenchTab`；拖动结束不会把拖动误判为页签激活或关闭。
  - 原有普通点击切页、关闭按钮和横向滚轮滚动保持不变。
- 项目原有 `opened_tabs` 已按顺序写出；`restoreWorkbenchTabs` 会跳过固定的 main，并按保存顺序重建非主页签，因此项目重新加载后保持拖动后的顺序。正常退出和项目保存都会持久化该顺序。

### 验证

- `WorkbenchHostCheck` 新增：
  - 多页签 `moveWorkbenchTab` 顺序、激活页签跟随、项目 `opened_tabs` 同步。
  - 主工作台固定在索引 0，移动到越界目标自动钳制。
  - `restoreWorkbenchTabs` 按保存顺序重建。
  - 使用真实 `Ui` 输入/绘制帧和 `WorkbenchTabBarPanel` 模拟按下→移动→释放，验证面板拖动逻辑会实际重排宿主页签并同步项目。
- 项目文件往返断言新增 `opened_tabs` 顺序与 `focused_tab` 恢复检查。
- 无窗口启动截图验证：把临时项目 `opened_tabs` 改为 `main → class:TestRock → everything → han_city → class:TestCity` 后，启动页签栏按该顺序显示。截图：`build/ui_verify/tab_order_restored.png`。
- 说明：本轮 CUA 桌面服务超时，未能执行真实鼠标拖动；已用节点级输入帧测试覆盖实际页签栏控件逻辑，并通过项目文件顺序与启动恢复截图验证持久化。

## 6. 已知限制与后续可选项

- 复杂多面体仍是近似凸分解：`Han_City` 体积比约 1.11（已从约 2.0 降下来），凹入空间仍不可能被有限凸包完全还原；如果后续需要更高精度，可继续引入更细粒度的凸分解或对静态物体使用三角网格碰撞。
- 总顶点数 60% 上限在低顶点数网格上会减少部件数或降低细节（例如简树 133 个源顶点，上限 79，最终 6 部件 64 顶点，体积比约 0.97）。
- 主工作台固定在页签栏索引 0，只允许其余工作台页签拖动排序。
- 胶囊体物理目前是多点球链近似，不是解析胶囊-胶囊/胶囊-盒体接触；若后续需要高精度胶囊碰撞，可在物理求解器中增加胶囊专用窄相。
- 结构极复杂、凸包顶点极多的网格（例如高分辨率圆环）会通过自适应预算使用更多顶点，可能增加单个碰撞体的构建与渲染成本。
- 本轮未提交代码；验证用临时项目与探针已清理，编辑器显示偏好恢复为 `viewport_show_colliders 1`、`viewport_show_mesh_wireframe 0`、`viewport_show_xray 0`，`last_project` 恢复为真实测试项目。
