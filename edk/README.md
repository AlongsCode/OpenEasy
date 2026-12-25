# EDK (`edk.hpp`) — C++23 易语言支持库 SDK

面向 EasyCL 与 ERT 运行时的 C++ 支持库 SDK（头文件要求 C++20 及以上，本仓库 CMake 工程默认启用 C++23），同一份源码可构建动态 `.fne` 与静态 `_static.lib` / `lib*_static.a`，支持 UTF-8 / GBK 与 x86 / x64。

可选的原生窗口服务使用通知 `1050`。C++ 引入 [edk/gui.hpp](include/edk/gui.hpp) 后调用 `edk::gui::query()`，Rust 入口为 [edk::gui](rust/crates/edk/src/gui.rs)。

## 设计概览
1. **统一入口头文件**：支持库代码只需 `#include "edk.hpp"`（内部聚合 `edk/include/edk/` 下的 `utils.hpp`、`abi.hpp`、`ids.hpp`、`form_layout.hpp`、`text.hpp`、`archive.hpp` 6 个头文件），不依赖 MFC 或旧版 `lib2.h`，并在编译期通过 `static_assert` 校验与 EasyCL 一致的 ABI 结构体布局。
2. **基于普通 C++20 函数的类型推导**：自动从函数签名推导返回类型、参数类型、可空、传址、数组和变长参数标志，并在编译期通过 `static_assert` 检查 `edk::arg(...)` 数量是否与函数参数匹配。
3. **只追加命令表与稳定索引**：模式一的 `edk::cmd_table(...)` 在编译期生成只读元数据表（进 `.rdata`），避免静态初始化顺序和 `DllMain` 加锁问题，并在编译期检查重复符号；废弃命令用 `EDK_TOMBSTONE` 占位，保证既有索引不变，避免破坏已编译的 `.e` 工程。
4. **同源构建动态库与静态库**：自动生成 `extern "C"` 命令入口、`GetNewInf`（x86 自动按无修饰名导出）及 `ProcessNotifyLib`（实现 `NL_GET_CMD_FUNC_NAMES`、`NL_GET_NOTIFY_LIB_FUNC_NAME`、`NL_GET_DEPENDENT_LIBS`）。
5. **UTF-8 / GBK 编码与系统字符串转换**：支持 `edk::lang::utf8` (`__UTF8_LANG_VER = 5`) 与 `edk::lang::gbk` (`1`)，提供 `edk::os::to_wide` / `edk::os::from_wide` 等编码辅助函数。

## 内存归档

`edk/archive.hpp` 提供向 `edk::bytes` 追加的写入器和借用只读字节视图的读取器。包含 `edk.hpp` 也可直接使用。

```cpp
edk::bytes picture{0x41, 0x00, 0xff};
edk::bytes encoded;
edk::archive_writer(encoded) << std::uint16_t{1} << picture;

std::uint16_t version{};
edk::bytes restored;
edk::archive_reader reader(encoded);
reader >> version >> restored;
```

整数和浮点字段采用小端序。`edk::bytes` 字段沿用 `CFreqMem` 的四字节有符号长度和原始内容，空值写四个零。`std::string` 使用窄 `CStringA` 长度前缀并保留原编码。`write_count` 和 `read_count` 使用 VC6 的 32 位计数格式。`write_raw` 和 `read_raw` 处理无长度前缀的原始字节。

读取期间需保持输入存储有效且内容稳定。`read_raw` 返回借用的视图。截断、负字节集长度、宽字符串标记或扩展的 64 位字符串长度会抛出 `edk::archive_error`，当前字段的目标值和读取位置保持原状。超过长度上限会抛出 `std::length_error`。

## 支持的 C++ 类型自动映射

| C++ 类型 | 易语言类型 | 自动附加标志 |
|---|---|---|
| `uint8_t` / `int16_t` / `uint16_t` / `int32_t` / `uint32_t` / `int64_t` / `uint64_t` / `float` / `double` | 对应数值型 | — |
| `bool` / `edk::date_time` | 逻辑型 / 日期时间型 | — |
| `std::string_view` / `std::string` | 文本型（返回自动 `NRS_MALLOC`） | — |
| `edk::bytes_view` / `edk::bytes` | 字节集（自动处理 8 字节头） | — |
| `std::optional<T>` | 同 `T` | `AS_DEFAULT_VALUE_IS_EMPTY` |
| `edk::byref<T>` | 同 `T`（参考传址，自动释放旧文本/字节集） | `AS_RECEIVE_VAR` |
| `edk::array_view<T>`（输入） / `std::vector<T>`（返回） | 数组型 | `AS_RECEIVE_ARRAY_DATA` / `CT_RETRUN_ARY_TYPE_DATA` |
| `edk::variadic<T>`（末参） | 同 `T`（变长追加） | `CT_ALLOW_APPEND_NEW_ARG` |
| `edk::self<MyClass>`（对象方法首参） | 自动绑定 C++ 类指针与构造/复制/析构 | `m_shtCategory = -1` |
| `edk::any_arg` | 通用型 `_SDT_ALL` | — |

在 `EDK_DEFINE_NAMED_CMD` 中，`edk::command_desc::state` 接受完整的 `edk::abi::CommandState`。例如 Windows 隐藏命令可写 `.state = abi::cmd_os(abi::OsFlag::Windows) | abi::CommandState::Hidden`，其中 `abi` 是 `edk::abi` 的别名。读取命令元数据时，`cmd_info::is_hidden()`、`is_error()` 和 `is_disabled_in_release()` 分别查询对应的标志位。

跨平台命令与数据类型也可直接使用条件隐藏辅助函数：`edk::host_os_flag()`、`edk::cmd_state_os` / `cmd_state_cross` / `cmd_state_win_only` / `cmd_state_linux_only` / `cmd_state_always_hidden` 及 `edk::dt_state_os` / `dt_state_cross` / `dt_state_win_only` / `dt_state_linux_only`（非当前宿主平台自动附带 `Hidden`）。

处理自定义复合数据类型与原始一维数组 ABI 时，可使用：`edk::get_compound_param<T>`（自动兼容值传参与 `dt_is_var` 二级间接引用）、`edk::set_text_field` / `free_text_field`、`edk::set_compound_result`、`edk::make_compound_ary` / `set_compound_ary_result`，以及 `edk::make_empty_ary` / `make_text_ary` / `make_int_ary`。

## 解码运行时文本

当宿主按运行时代码页传入 `SDT_TEXT` 时，可以用下面的接口解码。

- `edk::os::runtime_code_page()` 返回 Windows `GetACP()` 的代码页。Linux 按 UTF-8 约定返回 `65001`。
- `edk::os::decode_to_ostring(text)` 返回系统字符串。Windows 返回 UTF-16LE 的 `std::wstring`，Linux 返回 UTF-8 的 `std::string`。
- `edk::os::decode_to_utf8(text)` 返回 UTF-8 的 `std::string`。
- `edk::os::to_os_string(text)` / `from_os_string(native)` 及 `edk::os::to_path(text)` / `from_path(path)` 提供跨平台系统字符串与 `std::filesystem::path` 双向转换。

两个解码函数在输入为空或解码失败时返回空字符串。

## 多页选择夹组件（`DataTypeState::TabUnit`）与设计器协作

带 `DataTypeState::TabUnit`（`LDT_IS_TAB_UNIT = 1 << 8`）+ `DataTypeState::Container`（`LDT_IS_CONTAINER = 1 << 7`）标志的原生窗口组件支持多页子夹设计：

- **分页索引约定**：宿主按 `0` 分隔的 `FormUnit::childIds` 保存各子夹子组件；推荐把「现行子夹」整型属性放在本地属性索引 `4`（对齐核心 `选择夹` 与 `iext3` `高级选择夹`），宿主通过 `ITF_GET_PROPERTY_DATA(4)` 或 `TCM_GETCURSEL` 查询当前逻辑子夹索引。
- **设计器交互（宿主 → 组件）**：用户在设计器画布点击标签头时，宿主向组件窗口转发客户区 `WM_LBUTTONDOWN` / `WM_LBUTTONUP`（核心选择夹按 `TCM_HITTEST` + `ITF_NOTIFY_PROPERTY_CHANGED` 切页）；在属性栏修改「现行子夹」时调用 `ITF_NOTIFY_PROPERTY_CHANGED`。
- **切页显隐通知（组件 → 宿主）**：子夹切换后，第三方支持库在**设计期和运行期均推荐调用标准通知 `edk::host::notify(NotifySys::NrsChkTabVisible, form_id, unit_id)`**，设计器宿主和运行时会立即同步各子夹下子组件的显隐状态；为兼容原版 `krnln.fne`，设计器宿主同时也监听父设计窗体收到的私有消息 `0x83F2`（`WM_APP + 0x3F2`，`WPARAM = tab_hwnd`）。

## 一键构建示例库
```powershell
.\examples\demo_lib\build.ps1 -Arch x86
.\examples\demo_lib\build.ps1 -Arch x64
```
将在 `examples\demo_lib\build\<arch>\` 生成 `demo_lib.fne` 和 `demo_lib_static.lib`。

## 从支持库生成空工程

将你信任的 `.fne` 拖入 `fne-scaffold-gui.exe`，工具会自动识别 x86 或 x64，并按选择生成 VS2026 解决方案或 CMake 工程。生成结果保留库身份、命令编号和类归属，使用可读的 UTF-8 文本。命令、类型和常量都在各自的 `.cpp` 中登记，能映射的类方法通过 `edk::self<T>` 访问对象。也可以通过 `fne-scaffold.exe` 批量生成。[用法及构建说明](tools/fne-scaffold/README.md)

## 模式二：分文件自动收集（适合命令较多的支持库）
参考 [examples/modular_lib/](examples/modular_lib/)：每个命令、类型或常量独立放在一个 `.cpp` 中，新增或删除文件时无需修改 `library.cpp` 或集中汇总表。
- 底层通过链接段收集指针记录（COFF/PE 使用 `.edkc$m` / `.edkt$m` / `.edkk$m`，ELF 使用 `edkc` / `edkt` / `edkk`），在首次调用 `GetNewInf()` 时惰性组装为 `LIB_INFO` 所需的连续数组，避免全局构造函数初始化顺序与 `DllMain` 加锁问题，兼容 `/OPT:REF /OPT:ICF`。
- 槽位号 `id` 固定为 0-based 下标：移除旧 `.cpp` 后留下的空槽会自动填充隐藏占位项（`CT_IS_HIDED | CT_IS_ERROR`），保持后续命令索引不变，兼容既有 `.e` 工程。
- 两个 `.cpp` 使用相同槽位号时，链接器会因重复符号直接报错（如 MSVC `LNK2005`）。
- 跨文件的 `EDK_DEFINE_METHOD(lib, id, TYPE_ID, ...)` 会在组装阶段按 `id` 排序并挂入对应数据类型的成员方法表。
- 编译 `_static.lib` 时不生成元信息段，静态链接可按 `.cpp` 粒度裁剪未引用的命令。

```powershell
.\examples\modular_lib\build.ps1 -Arch x86
.\examples\modular_lib\build.ps1 -Arch x64
```
