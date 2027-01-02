# easycl

易语言命令行编译器，将工程声明和代码降级为 LLVM IR，再通过 Clang 与目标链接器生成 Windows、Linux x64 或 Android/HarmonyOS 目标产物。

## 构建

在 Visual Studio x86 开发者命令行下构建（需要 CMake 3.25+、Ninja、Windows SDK、MSVC 和 Clang，可用 `-DEASYCL_CLANG=...` 指定 Clang）：

```bat
cmake -S easycl -B easycl/build-x86 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build easycl/build-x86 --target easycl --parallel 4
```

完整同步发行目录可用 `.\scripts\sync-bin.ps1 -BuildEasycl`（参见根目录 [README.md](../README.md)）。

## 目标与常用命令

编译前先创建输出目录（默认拒绝覆盖已有目标或同名 `.ll`）。发行包内省略 `--toolchain` 时自动按编译器所在目录定位工具链；支持库按 `libs/<name>/lib.meta.json` 与 `libs/<name>/native/<target>/` 组织（兼容旧版 `lib/<arch>/` 与 `static_lib/<target>/`）。

| 目标 | 命令行选项 | 标准支持库目录 | 核心静态库 |
| --- | --- | --- | --- |
| Windows x86 | `--static`（省略为动态） | `libs/<name>/native/win32` | `ert_static.lib` |
| Windows x64 | `--x64 --static` | `libs/<name>/native/win64` | `ert_static.lib` |
| Linux x64 | `--linux-x64` | `libs/<name>/native/linux-x64-glibc` | `libert_static.a` |
| Android arm64 / armv7a / x64 | `--android-arm64` / `--android-armv7a` / `--android-x64` | `libs/<name>/native/android-{arm64-v8a,armeabi-v7a,x86_64}` | `libert_static.a` |

```bat
easycl check counter.e --x64 --toolchain D:\OpenEasy
easycl reach counter.e --linux-x64 --toolchain D:\OpenEasy
easycl compile counter.e --x64 --static --toolchain D:\OpenEasy -o output\counter.exe
easycl compile counter.e --linux-x64 --toolchain D:\OpenEasy -o output\counter
easycl compile counter.e --android-arm64 --toolchain D:\OpenEasy -o output\libcounter.so
```

- 64 位与交叉目标会调用同目录 `sdkprobe64.exe` 或离线元数据文件 `lib.meta.json` 读取支持库元数据；Linux 桌面程序需 `sysroot/linux-x64-glibc/`，Android 需 `ANDROID_NDK_HOME` 或 `tools/android-ndk`（API 28+）。
- Windows 默认动态链接并复制目标位宽 `ert.fne` 及所用扩展库（x86 调试用 `ert.fnr`）；`--static` 静态链接。普通控制台程序中，整数型启动子程序返回值作为退出码。
- 支持名称限定 `支持库名::命令` / `模块名::命令` / `程序集名::子程序`；`--merge-modules` 可在 `check`/`reach` 阶段载入模块实现。

## 核心库、迁移与平台过滤

- 工程统一基于 `ert` 1.x 核心运行时；传统桌面工程加载 `win32`，全平台工程加载 `algui`。旧 `krnln` 工程需先通过 `easy_migrate` 升级为 ERT 副本（参见 [easy_migrate README](../tools/easy_migrate/README.md)）。
- 全平台工程可在 Windows 目标调用 `win32::` 普通命令，配合 `.属性 启用条件, Windows` 隔离非 Windows 构建；平台不兼容的调用报 `10201`，类型/窗口不兼容报 `10202`。
- 普通工程编译 Linux 时，Win32 窗口与窗口程序集隐含按 `Windows` 条件排除（不改写源工程）。

## 启用条件与内置目标宏

可在程序集、类、子程序、DLL 命令、变量与数据类型上通过 `.属性 启用条件, <表达式>`（或兼容旧备注前缀 `$(...)`）按目标/自定义宏筛选声明，支持 `=`、`≠`、`且`、`或`、括号及子程序内 `.条件判断开始` / `.条件判断` / `.条件默认` / `.条件判断结束`（详见 [ERT.md](../docs/ERT.md)）。

| 目标 | 内置为真的平台/架构宏 |
| --- | --- |
| Windows x86 | `Windows`、`x86`、`32位`、`Win32`、`_WIN32` |
| Windows x64 | `Windows`、`x64`、`64位`、`Win64`、`_WIN32`、`_WIN64` |
| Linux x64 | `Linux`、`x64`、`64位` |
| Android arm64 / x64 | `Android`、`arm64` 或 `x64`、`64位` |

调试构建定义 `调试版`/`_DEBUG`/`_调试`，否则定义 `发布版`；链接方式定义 `静态编译` 或 `动态编译`。可用 `easycl check <工程> --<目标> -v` 查看实际生效宏。

## 语言语义要点

- **整除与求余（`\`、`%`）**：向零截断；全整型操作数保留对应整型位宽结果（含 64 位整数，不再统一退化为双精度），有符号最小值除 `-1` 回绕且余数为 0，除零报错停止。
- **文本比较**：`文本比较` 与比较运算符均按无符号字节序逐字节比较，不区分大小写时仅折叠 ASCII 字母，不做编码转换或 UTF-8 校验。

## 宿主解耦与 64 位/Linux 宿主路线说明

目前 `easycl` 只能在 Windows 32 位 MSVC 环境下编译和运行（见 `easycl/CMakeLists.txt` 中的 `MSVC` 与 `CMAKE_SIZEOF_VOID_P == 4` 检查）。按当前代码盘点，宿主绑定 32 位 Windows 的具体位置如下：

1. **编译期宏插件进程内加载**（`src/semantics/macro_plugin.cpp`）：宏命令直接调用 `LoadLibraryExW` + `GetProcAddress` 载入 32 位 `plugins/<名>.dll` 的 `MacroProcessor`（`__stdcall`），按 16 字节 `MACRO_DATA` ABI 将文本、字节集和数组指针直接塞入 32 位 `dataLow` 字段，并依赖 MSVC `__try`/`__except` 拦截插件异常。
2. **编译驱动进程内加载 32 位 `.fne` 支持库**（`src/codegen/driver/compile_metadata.cpp`、`src/codegen/driver/compile_ir_pipeline.cpp`、`src/cli/source_export.cpp`）：
   - `LibrarySession::ensureLoaded` 通过 `LoadLibraryExW` 载入 32 位 `ert.fne` 及用到的扩展支持库，直接读取 `GetNewInf` 返回的内存表，并经 `m_pfnNotify` 查询扩展属性表（`NasGetAttrSchema`）和平台支持表（`NasGetPlatformTable`），以及校验 `ert.fne` 导出的动态运行 ABI；同时 `ComApartmentScope` 初始化了 Win32 STA COM 与 936 代码页。
   - `BindForms` 在转换旧版 GBK 窗体设计属性时，会直接调用已载入 32 位 `win32.fne` 中的 `win32_ConvertDesignProperties`。
   - `LazySdkMetadata`（源码导出命令）同样在 32 位进程内直接 `LoadLibraryExW` + `GetNewInf` 反查符号名。
   - 注：语义检查阶段（`src/rt/support_library_host.cpp`）已优先读取离线 `lib.meta.json`，仅在缺少离线元数据时回退到独立 32 位进程 `sdkprobe.exe`；64 位目标布局修正也已由独立 64 位进程 `sdkprobe64.exe` 完成。
3. **Windows 宿主系统调用**（不绑死 32 位，但影响 Linux 宿主移植）：`src/codegen/packaging/pe_resources.cpp` 使用 `BeginUpdateResourceW`/`UpdateResourceW` 回写 PE 图标、清单和版本资源；子进程拉起（Clang、`lld-link`、`sdkprobe*`、`mcp_server.cpp`）和可执行路径查询直接调用 `CreateProcessW`、`GetModuleFileNameW` 等 Win32 API。

### 下一步解耦边界

目标是让编译器主进程不再直接加载任何 32 位 DLL，先支持原生 Windows x64 宿主，再补齐 Linux x64 宿主：

1. **驱动与源码导出全面切换为 `lib.meta.json` 优先**：
   - `compile_metadata.cpp` 与 `source_export.cpp` 改为优先通过 `easy_libmeta` 读取 `lib.meta.json`（含命令、类型、常量、扩展属性与平台表），64 位和交叉目标不再先载入 32 位 `.fne` 再叠加 `sdkprobe64.exe` 补丁。
   - 旧 GBK 窗体属性转换与核心库动态运行 ABI 版本检查转为静态规则或清单校验，不要求进程内加载 `win32.fne` / `ert.fne`。
2. **遗留 32 位二进制交互集中到独立 32 位辅助进程**（仅在 Windows 下且工程命中旧闭源 32 位组件时按需拉起）：
   - **旧支持库探测**：继续沿用 `sdkprobe.exe` 作为缺少 `lib.meta.json` 的闭源 32 位 `.fne` 回退通道，补齐驱动所需的类型、属性与平台表字段输出。
   - **32 位宏插件执行（新增独立辅助进程，如 `macrohost32.exe`）**：
     - 通信方式：通过 `stdin`/`stdout` 传递长度前缀二进制帧或 JSON 消息（参考 `sdkprobe64.exe`），单次编译内可复用子进程并设置超时控制。
     - 请求载荷：插件名、插件搜索目录列表、运行字符集，以及已求值的常量参数列表（按值序列化标量、文本字节、字节集与数组，不传递宿主指针）。
     - 响应载荷：执行状态（错误消息或 SEH 异常码）、返回类型（`MDT_INT`..`MDT_CODE`）、是否数组及序列化后的标量/数组/代码字节集数据；32 位 `MACRO_DATA` 封送与 `__try`/`__except` 保护留在辅助进程内部完成。
     - 降级行为：未调用宏命令的工程不启动该进程；在 Linux 宿主或缺少 32 位辅助进程时命中宏命令，直接给出 10161 诊断。
3. **跨平台宿主收尾**：
   - 解除 `easycl/CMakeLists.txt` 的 32 位检查，产出 Windows x64 原生 `easycl.exe`（Windows 下仍按需调用 32 位 `sdkprobe.exe` / `macrohost32.exe` 兼容旧库与旧宏插件）。
   - 将 `pe_resources.cpp` 替换为不依赖 Win32 API 的纯字节 PE 资源段写入，并将进程启动、路径和环境变量访问统一封装到平台薄层后，即可在 Linux x64 原生编译运行 `easycl`。

## 测试

```powershell
ctest --test-dir easycl/build-x86 --output-on-failure
python -B -X utf8 scripts/test_matrix.py
```
