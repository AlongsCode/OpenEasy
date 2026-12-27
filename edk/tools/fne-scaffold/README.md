# 从 FNE 生成 EDK 工程

从已信任的 `.fne` 通过 `GetNewInf` 与符号查询通知提取元数据，生成 C++（CMake / VS2026）或 Rust（`edk-rs`）空工程。

## 图形界面与命令行

- **GUI**：将 `.fne` 拖入 `fne-scaffold-gui.exe`，自动识别 x86/x64，选择输出目录与工程格式后生成。`fne-scaffold-gui.exe` 旁需保留 `x86`、`x64` 子目录（含各自 `fne-scaffold.exe`、`include`、`rust-sdk`）。
- **CLI**（目标目录须尚不存在；x64 用 `x64\fne-scaffold.exe`）：

~~~powershell
.\build\fne-scaffold\x86\fne-scaffold.exe .\bin\lib\win32\console.fne .\out\console_cpp
.\build\fne-scaffold\x86\fne-scaffold.exe --lang rust .\bin\lib\win32\console.fne .\out\console_rs
~~~

## 生成内容

新工程保留原库 GUID 与自身版本，最低系统版本为 `6.0`、最低核心版本为 ERT `1.0`，元数据转码为 UTF-8（`Lang::UTF8`），并生成 `commands.tsv` 记录槽位、名称、原符号与源文件映射。

- **C++ 工程**：分文件放在 `commands/`、`types/`、`constants/`，通过 `EDK_DEFINE_CMD` / `EDK_DEFINE_METHOD` / `EDK_DEFINE_NAMED_RAW_CMD` / `EDK_DEFINE_ENUM` / `EDK_DEFINE_CLASS_TYPE` / `EDK_DEFINE_CONST_*` 按原槽位登记；窗口组件在 `components.hpp` 生成创建入口。可用 `-DEDK_INCLUDE_DIR=<路径>` 覆盖随附头文件。动静态目标分别产出 `.fne` 与 `_static.lib`（按命令单文件裁剪）。
- **Rust 工程（`--lang rust` / `--rust`）**：附带离线 `sdk/rust/`（`edk-abi`/`edk-macros`/`edk` 与 `tools/isolate_staticlib.py`）。`src/lib.rs` 用 `edk_scaffold_library!` 声明元数据与依赖；`src/commands/*.rs` 生成 `#[edk::edk_cmd]` 或 `edk::edk_raw_cmd!`；`src/types/*.rs` 声明属性、事件（v1 自动升级为 `EventInfo2`）和组件骨架；`src/constants.rs` 按原槽位声明常量；`build.ps1` 按原库位宽启用 `+crt-static` 构建 `.fne` 与 `_static.lib`，并自动调用 `sdk/rust/tools/isolate_staticlib.py`（需 Python 3 与 `rustup component add llvm-tools`）隔离 Rust 内部符号，避免与 `ert_static.lib` 或其它 Rust 静态库链接冲突。

## 构建生成的 C++ 工程与生成器自身

~~~powershell
# 在生成的 C++ 工程目录（x64 将 Win32 改为 x64）
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake -S . -B build-vs -G "Visual Studio 18 2026" -A Win32

# 构建生成器自身（分别在 x86 和 x64 开发者命令行执行）
cmake -S edk/tools/fne-scaffold -B build/fne-scaffold/x86 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/fne-scaffold/x86
~~~
