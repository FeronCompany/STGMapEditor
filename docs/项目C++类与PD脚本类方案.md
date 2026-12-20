# 项目 C++ 类、项目工程结构与 PD Script 类方案

> 状态：方案已确认并实现。**更新：不再使用独立 `.pdclass` 文件；pdclass 直接按脚本语法写在 `.pdscript` 的 `class` 内（强类型组件字段 + `init()/destroy()/onGameStart()` 生命周期 + `$::` 父类调用），参考 `script/classes/TestActor2.pdscript`。**

### pdclass 新语法示例

```pdscript
package test_package;

class TestActor2 : Actor {
    void init() {
        $::addComponent(static_mesh_1);
        $::addChildComponent(static_mesh_1, static_mesh_2);
    }
    void destroy() {}
    void onGameStart() {
        LOG_SCREEN_INFO("TestActor2 calls.");
    }

    StaticMeshComponent static_mesh_1;
    StaticMeshComponent static_mesh_2;
}

class TestActor3 : TestActor2 {
    void init() { $::init(); }
}
```

- `StaticMeshComponent` / `ColliderComponent` 等强类型字段声明类组件；运行时创建脚本实例时自动生成组件对象。
- `$::method(...)` 调用父类实现：父类为脚本类时沿继承链调用被覆写的 pdclass 方法，父类为 C++ 类时调用暴露给脚本的原生方法（如 `Actor.addComponent`、`Actor.addChildComponent`）。
- `init()`、`destroy()`、`onGameStart()` 是所有 pdclass 自带的虚函数；子类可继承/覆写，未定义时为空实现。
> 目标：把「项目内 C++ 类 + PD Script 类 + 编辑器动态加载 + 项目工程脚手架 + 创建自定义类窗口」做成一套分阶段落地的体系。

## 1. 已确认决策

| 编号 | 决策 |
| --- | --- |
| D1 | 采用内核下沉方案：把可被项目继承的 `BaseGeometry` / `CollisionVolume` 等公共 Actor 类与类注册表下沉到 `core/`，由 `cec_core.dll` 导出；项目只依赖内核 SDK，不依赖编辑器 `src/` 或 `STGMapEditor/` 下任何代码。 |
| D2 | 类编辑器数据（pdclass）保存在 `.pdscript` 的 `class` 内，不使用独立 `.pdclass` 文件；外部修改类文件/C++ 源码/脚本后，允许在编辑器中重新载入项目动态库和脚本。脚本类继承自 C++ 类时的权限按后续确认执行。 |
| D3 | 项目类/自定义类的添加入口位于 **物体 → 自定义物体** 面板；该面板增加「创建自定义类」按钮。 |
| D4 | 项目 C++ 类（以及脚本类）可放置到地图；PD Script 中「引用」指脚本代码中实际使用到某个类而产生的依赖关系；脚本**不允许多继承**；继承语法采用 `class A : Base`。 |
| D5 | `InitEnv.bat` 自动检测并尝试帮助用户安装缺失依赖；项目根 `CMakeLists.txt` 构建项目运行库到 `build/<Config>/<Project>_runtime.dll`。已有项目迁移通过**独立脚本**完成，不把迁移逻辑带进编辑器。 |
| D6 | 在 物体/自定义物体 面板下增加「创建自定义类」按钮，弹出创建窗口：可选择创建 **脚本类** 或 **C++ 类**，选择 **继承已有类** 或 **从头开发**；窗口展示 C++ 与脚本类的继承关系树，支持从继承树选择基类，也支持顶部搜索框按类名搜索并继承。只允许脚本类继承 C++ 类，不允许 C++ 类继承脚本类。 |
| D7 | **类和类编辑器数据都按脚本语法写在 `.pdscript` 内**：脚本类的类名、基类、字段、方法写在 `.pdscript`；编辑器维护的默认参数/自有组件以 `pdclass { ... }` 块直接写在同一个 `class` 内（不使用独立 `.pdclass` 文件）。 |
| D8 | 创建 C++ 类后，编辑器**自动进行**项目模块构建与重新加载，并提供 **进行中 / 完成 / 失败** 等明确状态提示；失败时给出错误原因/构建日志入口。 |
| D9 | PD Script 类首期只允许继承 **Actor、Component 及其子类**（内核/编辑器/项目定义的 Actor 类与组件类）；其它普通 C++ 类的继承后续按需支持。 |
| D10 | 内核构建产物（动态库 + 公开头文件 + 导入库）临时统一输出到 `E:\WorldCreator\pdcreator_lib`；具体项目只依赖该目录，**禁止直接依赖 `STGMapEditor` 编辑器目录（包括 `STGMapEditor/core`、`STGMapEditor/src`）中的任何代码**。`test_project_1` 配置该 SDK 路径依赖。 |

### 1.1 继承规则

| 子类 \ 基类 | 内核/编辑器 C++ Actor/Component 类 | 项目 C++ Actor/Component 类 | PD Script 类 | 从头开发（无基类） |
| --- | --- | --- | --- | --- |
| 创建 C++ 类 | 允许 | 允许 | **禁止** | 允许 |
| 创建 PD Script 类 | 允许 | 允许 | 允许 | 允许 |

- 单继承：`class A : Base`，脚本不允许多继承。
- 脚本类首期只能继承 Actor / Component 家族及其子类；普通 C++ 工具类等后续再扩展。
- C++ 类不能继承脚本类（语言层面与创建窗口校验双重限制）。
- 权限规则：
  - 内核/编辑器 C++ 类：只读；
  - 项目 C++ 子类：自身组件与默认参数可改，父类组件/默认参数只读；
  - 脚本类继承 C++ 类：按只读策略处理（具体只读范围见第 8 节确认项 2）；
  - 自定义类（有 `.pdclass` 可编辑数据的类）：可在编辑器内修改并写回 `.pdclass`。
- 「引用」不是继承：脚本代码中出现 `new ClassName`、成员/方法调用、类名引用时，自动形成依赖边，供类编辑器/关系图展示，不参与继承与权限。

## 2. 总体架构

```text
                     ┌────────────────────────────────────────────┐
                     │ PD 内核 SDK：E:\WorldCreator\pdcreator_lib  │
                     │  include/ + lib/ + bin/cec_core.dll          │
                     │  - Actor / Component / World / Project      │
                     │  - 下沉的公共 Actor 基类 + 类注册表          │
                     │  - .pdclass 类数据读取与覆盖应用             │
                     │  - 工程模块 C ABI 注册接口                   │
                     │  - PD Script 解释器（单继承/依赖分析）       │
                     └───────────────▲───────────────▲────────────┘
                                     │ 单向依赖       │ 单向依赖
              ┌──────────────────────┴───────┐  ┌────┴─────────────────────────┐
              │ 项目运行库 <Project>_runtime │  │ 编辑器 STGMapEditor.exe       │
              │ (cpp_source + CMake 构建)    │  │  - 动态加载项目库 / 重载       │
              │ 仅链接 pdcreator_lib 内核 SDK │  │  - 类编辑器 / 自定义物体面板   │
              └──────────────────────────────┘  │  - 创建自定义类窗口/自动构建   │
                                                └─────────────────────────────┘
```

### 2.1 类种类与数据来源

| 类种类 | 定义/实现来源（权威） | 编辑器类数据/覆盖 | 编辑器权限 |
| --- | --- | --- | --- |
| 内核 C++ 类（`actor` 等） | `core/` → `pdcreator_lib` | 无 | 只读 |
| 编辑器 C++ 类（下沉后的 `BaseGeometry` / `CollisionVolume` 等） | `core/` → `pdcreator_lib` | 无 | 只读 |
| 项目 C++ 类 | `cpp_source` + 编译出的项目 DLL | `data/classes/<type_key>.pdclass` | 自身可改、父类只读 |
| PD Script 类 | `script/classes/<ClassName>.pdscript`（类名/基类/字段/方法） | `.pdclass` 仅保存编辑器默认参数/组件覆盖（脚本继承 C++ 时只读） | 见第 8 节 |
| 自定义类（编辑器新建） | 按选择生成 `.pdscript` 或 C++ 源码 | `.pdclass` 记录类数据 | 可在编辑器内修改 |

### 2.2 源码职责边界

- **`.pdscript`（脚本类唯一结构定义）**：
  - 使用脚本语法书写：`class Turret : BaseGeometry { var ...; void ... }`；
  - 类名、基类、字段、方法、继承关系全部以 `.pdscript` 为准；
  - 编辑器不自动改写 `.pdscript`，外部修改后通过重载生效。
- **`.cpp/.h`（C++ 类唯一结构定义）**：
  - C++ 类实现、`typeKey()`、`clone()`、默认工厂、构造时默认组件在 `cpp_source` 中；
  - 类继承关系由 C++ 代码决定，创建窗口生成骨架。
- **`.pdclass`（编辑器类数据/覆盖）**：
  - 不重复声明脚本类结构；保存编辑器可编辑的类默认参数、自有组件增删与参数覆盖、显示名/注册辅助数据；
  - 项目 C++ 类的编辑修改保存到 `.pdclass`；
  - 格式为可外部编辑的文本（建议沿用项目文件的简洁行式文本，版本头如 `cec_pdclass 1`；是否 JSON 见第 8 节）；
  - 外部修改后与脚本/动态库一起重载。

## 3. 项目目录规范与工程脚手架（WP1）

### 3.1 新项目目录结构

```text
<Project>/
  <Project>.stgproj
  cpp_source/
    include/...                     # 项目 C++ 类头文件
    src/...                         # 项目 C++ 类实现
  script/
    map_<map_stem>.pdscript         # 地图脚本（沿用现有命名）
    classes/<ClassName>.pdscript    # 自定义脚本类（一文件一类，脚本语法定义）
  data/                             # 原 <Project>_data
    maps/*.stgmap
    classes/<type_key>.pdclass      # 类默认参数/组件覆盖数据
    ...                             # 其它资源
  build/                            # 构建输出（运行库等）
  CMakeLists.txt                    # 构建 <Project>_runtime.dll
  InitEnv.bat                       # 自动检测/尝试安装依赖并准备构建环境
  .gitignore
```

- `.stgproj v3` 字段：`name`、`active`、`data "data"`、`cpp_source "cpp_source"`、`script "script"`、`runtime_module "build/Release/<project>_runtime.dll"`、`axis_mode`、`maps`。
- 资源路径仍相对 `data/`，保持 `maps/...` 不变。
- **依赖边界**：项目 CMake/源码只允许使用 `E:\WorldCreator\pdcreator_lib`（或 `CEC_CORE_DIR` 指向的同一 SDK 目录）中的内核头文件与库，不能 include 或链接 `STGMapEditor/src`、`STGMapEditor/core` 或编辑器项目定义。

### 3.2 内核 SDK 输出：`E:\WorldCreator\pdcreator_lib`

- 内核构建时（`build.bat` / CMake install 或 post-build 步骤）统一把对外交付产物输出到 `E:\WorldCreator\pdcreator_lib`：
  ```text
  E:\WorldCreator\pdcreator_lib\
    include\...              # core/include 下公开头文件（Export.h、scene/、physics/、script/、project/ 等）
    lib\cec_core.lib         # 链接导入库（Release；Debug 可按需加后缀）
    bin\cec_core.dll         # 运行时动态库
    cmake\cec_coreConfig.cmake（可选，便于 find_package）
  ```
- 路径允许通过 CMake 变量覆盖（如 `CEC_SDK_OUTPUT_DIR`，默认 `E:/WorldCreator/pdcreator_lib`），避免写死绝对路径影响其它机器。
- 编辑器自身构建仍可使用仓库内 `core/`，但必须同步更新 `pdcreator_lib`；项目侧构建/运行只认 SDK 目录。
- `test_project_1` 的 `CMakeLists.txt` / `InitEnv.bat` 配置 `CEC_CORE_DIR=E:\WorldCreator\pdcreator_lib`（或优先环境变量、默认该路径），include 与 link 均来自该目录；运行库需要 `cec_core.dll` 时从 `pdcreator_lib/bin` 获取/确保与编辑器同版本。

### 3.3 新建项目脚手架

- 新建项目/首次保存时生成完整目录与模板文件（模板可放 `STGMapEditor/templates/project/`，复制并替换项目名/命名空间/目标名）：
  - `cpp_source/`、`script/`、`script/classes/`、`data/maps/`、`data/classes/`、`build/`；
  - `CMakeLists.txt`、`InitEnv.bat`、`.gitignore`；
  - 可选示例：最小 C++ 模块注册骨架、`map_<默认地图>.pdscript` 空模板。
- 根 `CMakeLists.txt`：
  - 默认 `CEC_CORE_DIR` 指向 `E:/WorldCreator/pdcreator_lib`，支持通过环境变量/参数覆盖；
  - `include_directories(${CEC_CORE_DIR}/include)`，链接 `${CEC_CORE_DIR}/lib/cec_core.lib`；
  - 构建 `<project>_runtime.dll` 到 `build/<Config>/`；
  - 不出现任何 `STGMapEditor` 路径。

### 3.4 `InitEnv.bat`

职责（自动检测 + 尝试安装 + 配置环境，尽量全自动）：

1. 检测 Visual Studio / MSVC 工具链（`vswhere` 等）；缺失时尝试通过 `winget` 安装 Build Tools（含 UAC/失败回退/手动指引）；
2. 检测 CMake、Ninja；缺失时尝试 `winget` 安装，失败则输出手动安装指引或回退 VS 生成器；
3. 定位内核 SDK：优先 `CEC_CORE_DIR` 环境变量，其次默认 `E:\WorldCreator\pdcreator_lib`；缺失/不完整时输出明确错误（提示先构建编辑器内核 SDK），不引用 `STGMapEditor` 目录；
4. 设置 `CEC_CORE_DIR` 与必要 `PATH`，创建 `build/`，执行 CMake configure（可用参数控制是否一并编译）；
5. 校验/复制 `pdcreator_lib\bin\cec_core.dll` 到运行库输出目录附近；
6. 纯 ASCII + CRLF，符合仓库 `.bat` 规范；每步输出清晰中文/英文状态提示（进行中/成功/失败）。

### 3.5 已有项目迁移（独立脚本，不进编辑器）

- 提供独立迁移脚本（建议 `STGMapEditor/tools/migrate_project.ps1`，可附 `.bat` 封装）：输入项目目录/`.stgproj`，**不修改编辑器加载逻辑**。
- 迁移动作（幂等）：
  1. `<stem>_data/` → `data/`（冲突时不覆盖已有文件并明确报告）；
  2. `.stgproj` v2 → v3，备份原文件（如 `.stgproj.bak`）；
  3. 补建 `cpp_source/`、`script/classes/`、`data/classes/`、`build/`、`CMakeLists.txt`、`InitEnv.bat`、`.gitignore`；
  4. 生成 CMake/InitEnv 时固定使用 `pdcreator_lib` 路径依赖（默认 `E:/WorldCreator/pdcreator_lib`）；
  5. 检查并修正资源中可能残留的旧 `xxx_data` 路径；
  6. 输出迁移摘要。
- `test_project_1` 迁移后：
  - `test_1_data/` → `data/`；`test_1.stgproj` 更新为 v3；
  - 保留 `script/`、`cpp_source/`；
  - 根 `CMakeLists.txt` / `InitEnv.bat` 指向 `E:\WorldCreator\pdcreator_lib`，不依赖 `STGMapEditor` 目录。

## 4. 项目 C++ 类与动态加载（WP2）

### 4.1 内核侧准备

- 下沉公共类与注册表（D1）：`BaseGeometry`、`CollisionVolume` 及 Actor/Component 类注册表移入 `core/`，由 `cec_core.dll` 导出；编辑器复用内核定义与元数据，只保留 UI 与权限展示。
- 类注册表统一登记：`type_key`、显示名、来源（EngineCpp / EditorCpp / ProjectCpp / PdScript / Custom）、父类、默认工厂、`.pdclass` 数据、脚本依赖信息。
- 工程模块 C ABI（`core/include/project/ProjectModuleApi.h`）：
  ```cpp
  extern "C" int cec_project_register_module(const CecProjectHostApi* host);
  ```
  - `CecProjectHostApi` 提供 API/内核版本校验、类注册、组件注册（按需）、原生函数注册、日志回调等函数指针；
  - 项目 DLL 返回模块信息（模块名、版本、类列表、可选卸载回调）；
  - ABI 约定：同一 MSVC 工具集、`/MD`、C++17、`/utf-8`、同一份 `cec_core.dll`；跨 DLL 传参使用 C ABI 与内核导出基类/句柄。

### 4.2 构建与动态加载

- 项目运行库：`build/<Config>/<project>_runtime.dll`，由项目根 `CMakeLists.txt` 链接 `pdcreator_lib` 构建。
- 编辑器加载流程（打开项目/切换项目）：
  1. 按 `.stgproj` 的 `runtime_module` 或默认路径定位 DLL；
  2. 复制 DLL 到运行缓存（如 `<project>/build/module_cache/<hash>/<project>_runtime.dll`）后 `LoadLibraryExW` 加载，避免占用构建输出文件；
  3. `GetProcAddress("cec_project_register_module")`，校验版本后调用注册；
  4. 注册类进入内核类注册表与场景 Actor 工厂；读取并应用 `data/classes/*.pdclass`；刷新类编辑器、自定义物体列表、脚本基类解析；
  5. 失败（入口/版本/重复 `type_key`/工厂错误）给出明确提示，不崩溃、不污染已有类。
- 未知项目类型保护：场景包含未加载模块的 `type_key` 时保留原始类型键与数据，提示构建/加载模块，避免无提示丢类型。

### 4.3 热重载（外部修改后重新载入）

- 触发：
  - 手动入口：项目/文件菜单「重新加载项目模块与脚本」，或自定义物体面板刷新按钮；
  - 自动检测：记录项目构建产物、`script/`、`data/classes/` 文件时间戳/大小，变化时提示重新载入。
- 重载内容：项目 DLL（构建产物变更时）、`script/**/*.pdscript`、`data/classes/*.pdclass`。
- 安全顺序：
  1. 保存当前场景快照；
  2. 结束 Play/Test 会话、关闭类编辑器模板、清理脚本解释器与旧项目/脚本类注册；
  3. 卸载旧 DLL（保证无存活实例/函数指针；不满足时提示重启编辑器）并加载新 DLL；
  4. 重新应用 `.pdclass` 与脚本类，恢复场景快照并重建实例；
  5. 刷新类列表/继承树/自定义物体列表。
- 仅 `.pdclass` 或脚本变化时可只重载脚本/类数据，不卸载 DLL。

### 4.4 pdclass 内嵌于 `.pdscript` class（新语法）

- 不再创建独立的 `data/classes/*.pdclass` 文件，也不再创建 `data/classes` 目录。
- 类定义直接按脚本语法写在 `script/classes/<ClassName>.pdscript` 的 `class` 内：
  - 强类型组件字段：`StaticMeshComponent static_mesh_1;`、`ColliderComponent collider_1;` 等；
  - 生命周期方法：`init()`（实例初始化）、`destroy()`（销毁）、`onGameStart()`（游戏开始）；
  - 父类调用：`$::method(...)`，可调用父脚本类方法或父 C++ 类暴露的原生方法。
- 生命周期约定：
  - `init()`、`destroy()`、`onGameStart()` 为所有 pdclass 自带虚函数；子类未覆写时为空实现；
  - 子类覆写后可通过 `$::init()` / `$::onGameStart()` 等调用父类实现；
  - 编辑器 Play/Test 会话启动时为脚本类 Actor 绑定实例并执行 `init()`，随后调用 `onGameStart()`；会话结束时调用 `destroy()`。
- 原生 C++ 父类方法（首期已暴露）：
  - `$::addComponent(component_field)` → `Actor::addComponent`
  - `$::addChildComponent(parent_field, child_field)` → `Actor::addChildComponent`
- 旧版 `pdclass { ... }` 块语法在解析器中保留兼容跳过，但新项目代码统一使用上述新语法。

### 4.5 物体/自定义物体面板与「创建自定义类」窗口

#### 4.5.1 自定义物体面板

- `物体` 面板页签仍为 **基础物体 / 自定义物体**。
- `自定义物体` 页签：
  - 增加「创建自定义类」按钮；
  - 展示已加载的自定义类列表：项目 C++ 类、PD Script 类、自定义 `.pdclass` 类（带 C++/脚本/自定义标识与继承层级提示）；
  - 点击条目进入放置模式，在画布落点通过对应工厂创建实例（支持选中/拖动/撤销等现有流程）；
  - 项目模块未构建/未加载时，依赖它的 C++ 类条目标记不可用并提示构建/重新载入。

#### 4.5.2 「创建自定义类」窗口

布局与交互：

```text
┌──────────────────────────────────────────────────────────┐
│ 创建自定义类                                              │
│ 类名: [__________________]                                │
│ 类类型: [ 脚本类 (PD Script) ] [ C++ 类 ]                 │
│ 来源:   (·) 继承已有类      ( ) 从头开发                  │
│ 搜索:   [ 按类名搜索... ]                                 │
│ ┌──────────────────────────────────────────────────────┐ │
│ │ 继承树（C++ 类 / 脚本类，带类型标识与层级）             │ │
│ └──────────────────────────────────────────────────────┘ │
│ 状态: 正在生成文件 / 正在构建项目模块 / 完成 / 失败       │
│ [取消]                                         [创建]     │
└──────────────────────────────────────────────────────────┘
```

- 继承树同时展示 C++ 类与脚本类的继承关系；顶部搜索框按类名模糊搜索并定位/选中匹配节点；
- 选择从头开发时不需要选择基类；
- 仅脚本类模式允许选择 C++ 或脚本类为基类；C++ 类模式仅允许选择 C++ 类，脚本类节点禁用并说明原因；校验类名/类型键合法且唯一、基类存在、无循环继承；
- 创建动作：
  - **脚本类**：在 `script/classes/` 生成 `.pdscript`（`class Name : Base { ... }` 或 `class Name { ... }`）；生成/更新 `.pdclass` 元数据；立即登记到类列表/继承树；
  - **C++ 类**：在 `cpp_source/include|src` 生成头文件、源文件与模块注册代码（继承所选 C++ Actor/Component 基类）；生成/更新 `.pdclass`；随后**自动执行项目构建与重新加载**；
- **自动构建状态提示（D8）**：
  - 创建窗口中显示当前阶段：`正在生成源码…` → `正在构建项目模块…` → `正在加载模块…` → `完成`；
  - 构建/加载失败时显示 `失败` 状态、错误摘要（编译错误/模块注册失败原因），提供「查看日志」/关闭窗口查看详细构建输出的入口；不刷新出坏类，保留已生成源码便于修复；
  - 构建过程不应卡死编辑器（后台线程/子进程运行构建，窗口显示进度/处理中状态；或使用带消息泵的模态进度窗口），成功后自动刷新自定义物体列表并提示完成。

## 5. PD Script 类继承与引用（WP3）

### 5.1 语法与语义

```pdscript
package battle;
import common;

# 单继承，基类为 Actor/Component 家族 C++ 类或脚本类
class Turret : BaseGeometry {
  var fire_interval = 1.0;
  void fire() {
    ...
  }
}

class LaserTurret : battle::Turret {
  void fire() {
    super.fire();
    ...
  }
}
```

- 语法固定：`class A : Base`；`class A : B, C` 解析报错（不允许多继承）。
- 首期支持的基类：内核/编辑器/项目定义的 **Actor、Component 及其子类**（如 `Actor`、`BaseGeometry`、`CollisionVolume`、`StaticMeshComponent`、项目 Actor/Component 类等）；普通非 Actor/Component C++ 类的继承后续按需支持。
- 基类解析：无包限定按当前包/已导入符号/全局类注册表查找；`package::Class` 查找导入包中的脚本类；C++ 类按全局类名/类型键查找；未找到、循环继承、C++ 类继承脚本类均报错。
- 「引用」= 脚本代码中对某个类的实际使用（如 `new X`、方法/成员调用、类型/类名出现）产生的依赖边；不写额外声明、不影响继承关系，用于类编辑器/关系图展示。
- 继承自 C++ 的脚本类：遵循只读策略（具体见第 8 节）；脚本源码为行为与类结构唯一来源。

### 5.2 运行时改造

1. AST/Parser：`ClassDecl` 增加单基类字段与包限定名解析；旧无继承语法保持兼容。
2. 类元数据：统一类注册表包含父类链接、种类来源、依赖类集合；加载时检查基类存在、种类合法（C++ 不可继承脚本）、循环继承。
3. 对象模型：
   - 脚本类继承脚本类：`ScriptObject` 支持字段初始化（父到子）、方法链分派、`super.method()` 调用父方法；
   - 脚本类继承 C++ Actor 类：`new` 通过类工厂创建 C++ Actor 实例并返回带原生句柄的脚本对象；可作为 Actor 放置到场景并序列化（记录脚本类 `type_key` + 脚本字段）；C++ 属性/方法通过宿主属性访问/方法绑定桥接；生命周期与 `World` 绑定；
   - 脚本类继承 C++ Component 类：通过类工厂/绑定表挂载到 Actor 的组件体系，供场景/组件参数访问（按需支持组件绑定接口）。
4. 项目打开/重载时扫描 `script/` 注册脚本类；运行会话启动前加载项目模块与脚本类；脚本类出现在类视图/自定义物体面板（可放置的 Actor 类）。

## 6. 测试与验收（WP4）

- 单元测试：
  - 项目脚手架生成（目录/文件/占位符、CMake/InitEnv 指向 `pdcreator_lib`）；
  - 独立迁移脚本（v2→v3、`xxx_data`→`data`、幂等、备份、冲突）；
  - 内核 SDK 输出目录（`pdcreator_lib/include|lib|bin` 完整、项目侧不依赖 `STGMapEditor`）；
  - 类注册表/继承解析/权限/环检测/依赖边；
  - `.pdclass` 读写、覆盖合并、外部修改重载、错误报告；
  - PD Script 单继承、`super`、基类种类限制（仅 Actor/Component 家族）、脚本继承 C++ 只读、旧脚本回归；
  - 动态加载：正常注册、版本不匹配、重复 `type_key`、构建失败/加载失败提示。
- 集成测试：
  - 新项目 → `InitEnv.bat` → 构建 `<Project>_runtime.dll` → 编辑器加载 → 自定义物体列表出现项目类 → 放置/保存/重载地图；
  - 创建自定义类窗口：脚本类/C++ 类、继承/从头、继承树/搜索、禁止 C++ 继承脚本、自动构建状态提示（进行中/完成/失败）；
  - 修改 `.pdscript`/C++ 源码/`.pdclass` 外部文件 → 重载 → 类与场景更新；
  - `test_project_1` 经迁移脚本转换、指向 `pdcreator_lib` 后正常构建/打开。

## 7. 分阶段实施

1. **阶段 0**：冻结 `.pdclass` 格式、模块 C ABI、脚本语法细节；确认第 8 节唯一疑问。
2. **阶段 1**：内核下沉 + `pdcreator_lib` SDK 输出 + 项目脚手架/InitEnv + 独立迁移脚本（含 `test_project_1` 适配）。
3. **阶段 2**：项目 DLL 动态加载/重载 + `.pdclass` 读写 + 自定义物体面板 + 创建自定义类窗口（含自动构建状态提示）。
4. **阶段 3**：PD Script 单继承（Actor/Component 家族基类）、`super`、C++ 桥接、依赖边、脚本类展示/放置/序列化。
5. **阶段 4**：完善错误处理、测试与开发者文档。

## 8. 已确认细节

1. **脚本类继承 C++ 的只读策略：选项 A**。脚本类继承 C++ 类时，整个脚本类在类编辑器内只读展示，不能修改默认参数/组件；字段与方法全部通过 `.pdscript` 源码定义。
2. **`.pdclass` 格式**：采用简洁行式文本（非 JSON），用于保存类元数据与默认参数/覆盖数据（如 `cec_pdclass 1`、`type_key`、`default_scale`、`default_color`、`physics` 等）；脚本类的结构定义仍以 `.pdscript` 脚本语法为准。
