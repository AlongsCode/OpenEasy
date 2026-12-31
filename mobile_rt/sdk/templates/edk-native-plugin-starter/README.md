# 跨平台原生 EDK `.so` 插件起步模板（`edk-native-plugin-starter`）

> **适用目标**：**`安卓原生程序 (实验性)`**（`AndroidApp` · JNI `MiniErtNative`） · **`鸿蒙原生程序 (实验性)`**（`HarmonyApp` · N-API `MiniErtNative` / `MiniErtNapi`） · 桌面端 ERT

这是一个 **零第三方依赖**、**零 `openeasy-miniert` 编译期耦合** 的独立 Rust EDK 支持库模板。它直接实现标准 OpenEasy EDK C-ABI，并在运行时被 `MiniERT` 动态 `dlopen` 装载、完成 `NotifyLib` 握手与零泄漏内存回收。

---

## 目录结构

```text
edk-native-plugin-starter/
├── Cargo.toml         # 独立 cdylib + rlib 工程（零外部 crate 依赖）
├── src/lib.rs         # GetNewInf / NotifyLib / edk_cmd_echo_upper + 宿主内存单测
├── build-android.ps1  # Android NDK arm64-v8a / x86_64 16KB 对齐交叉编译脚本
└── README.md          # 构建与运行时动态加载说明
```

---

## 一、核心 EDK ABI 约定

1. **标准导出符号**：
   - `GetNewInf() -> *const EdkLibDescriptor`：声明支持库版本（`LIB_FORMAT_VER == 2026_0101`）、编码（`LANG_UTF8 == 5`）、`NotifyLib` 指针及命令描述符表。
   - `NotifyLib(msg, param1, param2)`：响应 `NL_SYS_NOTIFY_FUNCTION (1)` 保存宿主 `PfnNotifySys` 回调，并在卸载时响应 `NL_FREE_LIB_DATA (6)` 清理状态。
   - `edk_cmd_echo_upper(ret_data, arg_count, arg_inf)`：标准 `PfnExecuteCmd` 命令（注册名为 `"echo_upper"`，中文别名为 `"回显大写"`），将 UTF-8 文本中的 ASCII 字母转为大写并保留中文字符不变。
2. **宿主统一内存路由（零泄漏保证）**：
   - 返回给宿主的 `SDT_TEXT` 缓冲区一律通过 `PfnNotifySys(NRS_MALLOC = 2024, size, 0)` 申请；
   - 异常路径主动调用 `PfnNotifySys(NRS_MFREE = 2025, ptr, 0)` 释放；
   - 正常返回后由 `MiniERT` 解码并立即经 `NRS_MFREE (2025)` 释放，同时在返回 JSON 中上报 `active_blocks_delta: 0` / `active_bytes_delta: 0` 零泄漏遥测。

---

## 二、本地测试与交叉编译

### 1. 本机零告警检查与单元测试

```powershell
$env:RUSTFLAGS = "-D warnings"
cargo check
cargo test
```

### 2. 交叉编译 Android `.so`（含 Android 15+ 16 KB 页对齐）

```powershell
# 首次需安装 Rust Android 目标
rustup target add aarch64-linux-android x86_64-linux-android

# 编译 arm64-v8a 与 x86_64 动态库到 out/android/<abi>/libopeneasy_edk_plugin_starter.so
.\build-android.ps1 -NdkRoot "D:\OpenEasyToolchain\android-ndk-r27d"
```

- **HarmonyOS NEXT 交叉编译提示**：配置 HarmonyOS NDK clang 链接器后，使用 `--target aarch64-unknown-linux-ohos` 执行 `cargo build --release` 即可输出同等 C-ABI 的 `libopeneasy_edk_plugin_starter.so`。

---

## 三、在 OpenEasy 移动应用中运行时动态加载

将编译好的 `libopeneasy_edk_plugin_starter.so` 打包进 Android `src/main/jniLibs/<abi>/`（或 HarmonyOS `libs/<abi>/`）后，即可在 `e26` 源码中通过 `MiniErtNative` 动态加载与调用（无需重新编译 `libopeneasy_miniert.so`）：

```e
.子程序 调用社区EDK插件
    .局部变量 加载结果, 文本型
    .局部变量 句柄, 长整数型
    .局部变量 执行结果, 文本型
    .局部变量 回显文本, 文本型

    加载结果 ＝ MiniErtNative.加载EDK支持库 (库文件完整路径)
    句柄 ＝ EJson.解析 (加载结果).取整数 (“handle”, 0)
    如果真 (句柄 > 0)
        ' 支持通过注册名 "echo_upper"、符号名 "edk_cmd_echo_upper" 或中文别名 "回显大写" 调用
        执行结果 ＝ MiniErtNative.调用EDK文本命令 (句柄, “echo_upper”, 参数列表)
        回显文本 ＝ EJson.解析 (执行结果).取文本 (“text”, “”)
        MiniErtNative.卸载EDK支持库 (句柄)
    如果真结束
```

> 亦可参考仓库内置宿主桥接与集成测试：[`mobile_rt/edk_bridge/`](../../edk_bridge/) 与 [`mobile_rt/miniert/src/edk_loader.rs`](../../miniert/src/edk_loader.rs)。
