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

- 64 位与交叉目标会调用同目录 `sdkprobe64.exe` 或旁车 `lib.meta.json` 读取支持库元数据；Linux 桌面程序需 `sysroot/linux-x64-glibc/`，Android 需 `ANDROID_NDK_HOME` 或 `tools/android-ndk`（API 28+）。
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

## 测试

```powershell
ctest --test-dir easycl/build-x86 --output-on-failure
python -B -X utf8 scripts/test_matrix.py
```
