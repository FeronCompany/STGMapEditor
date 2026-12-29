

# 项目约束
- 代码仓库
  - 引擎核心 `CreatorEngineCore` 与地图编辑器 `STGMapEditor` 合并在本仓库：引擎放在 `core/`，编辑器源码在根目录 `src/`
  - 游戏内容放独立仓库 STFY（通过 `cec::core` 复用引擎）
- 本项目所有仓库代码均遵循本文件开发规范

# 构建约束
- 构建体系统一用 CMake（`cmake_minimum_required(VERSION 3.21)`），生成器用 Ninja 或 Visual Studio，不引入其它构建系统（premake/msbuild 手写工程等）。
- 本仓库根 `CMakeLists.txt` 通过 `add_subdirectory(core ...)` 引入引擎；引擎以动态库（DLL）目标 `cec_core`（别名 `cec::core`）对外，公开符号用 `core/include/Export.h` 的 `CEC_CORE_API` 标记，包含头文件目录、`cxx_std_17`、系统库与 MSVC 必需选项都通过 `target_*` 传递，使用方不重复声明。
- `cec_core.dll` 必须与使用它的 exe 输出到同一目录；编辑器发布包由 CPack 打成 zip（`build.bat Release package`），解压后整个目录可任意移动。
- 新增源文件必须登记到对应 `CMakeLists.txt` 的 `add_library` / `add_executable` 列表。
- 一键脚本：`STGMapEditor/build.bat`（Ninja，第二参数 `package` 同时打 zip 包）、`STGMapEditor/build-vs.bat`（VS 生成器）、`run.bat`（构建并启动）。
- 坑位记录：`.bat` 必须是 **纯 ASCII + CRLF**（cmd 按 OEM 代码页读取）；`if (...)` 块内的 `echo` 文案不能出现裸括号；MSVC 必须带 `/utf-8`（中文源码）与 `/EHsc`（C4530）。详见 `STGMapEditor/Readme.md` 的「依赖与工具链问题记录」。
- **Agent 构建注意**：在受限 Windows 沙箱中不要直接跑 `ninja` / `cmake --build` / `build.bat`，沙箱会拦截 Ninja 子进程的输出管道导致 ninja 假死（CPU 接近 0、无输出，常停在 `Exporting core SDK...`）。请申请 `danger-full-access` 提权后执行 `build.bat Release`，或让用户在普通终端执行；详情见工作区根 `AGENTS.md`。

# 代码约束
## C++ 示例代码格式
In header:
```
namespace cec {
namespace stfy {

class AllByMyselfClass {
public:
    AllByMyselfClass();
    ~AllByMyselfClass();

    int init();
    int destroy();
    int actAsOrdered(const std::string& order_id, TestClass* out_object);

private:
    int life_of_object_ = 0;
};

}
}
```
In Cpp file
```
namespace cec {
namespace stfy {

int AllByMyselfClass::actAsOrdered(const std::string& order_id, TestClass* out_object) {
    /*
    此处省略代码
    */
    LOG_SCREEN_INFO("{}:{}.", order_id, out_object->actionTypeName());
    LOG_FILE_WARN("{} is not right.", order_id);
    int action_sequence = Utils::GetSequence();
    life_of_object_++;
    LOG_SCREEN_DEBUG("{}:{}.", order_id, life_of_object_);
    return 0;
}

}
}
```
禁止项：
- 禁止使用匿名命名空间
- 函数内禁止使用多行注释
- 函数声明处只允许简单介绍函数功能和参数作用，不允许介绍函数内部实现细节
