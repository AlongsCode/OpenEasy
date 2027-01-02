#pragma once

#include "ide_project_store.hpp"
#include "ide_settings.hpp"

#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

struct ec_proc;

namespace easycore_ide::core {

enum class BuildMode : uint8_t {
    Dynamic = 0, // 常规编译（F7，生成依赖运行库的可执行/DLL）
    Static  = 1, // 静态编译（Shift+F7，--static）
    Debug   = 2, // 调试运行构建（F5，Windows 保留 .debug.bin，Android 部署到设备）
    Package = 3, // 易包编译（生成 .epk 共享库与同名配套 .ec 声明模块）
};

enum class BuildArch : uint8_t {
    X86           = 0, // Windows x86 (32位)
    X64           = 1, // Windows x64 (64位，--x64 可选择动态或静态链接)
    LinuxX64      = 2, // Linux x64 (glibc 2.28 ELF，通过 easycl --static --linux-x64 交叉链接)
    AndroidX64    = 3,
    AndroidArm64  = 4,
    AndroidArmv7a = 5,
};

inline constexpr bool is_android_arch(BuildArch arch) noexcept {
    return arch == BuildArch::AndroidX64 || arch == BuildArch::AndroidArm64 || arch == BuildArch::AndroidArmv7a;
}

inline constexpr const char* android_abi(BuildArch arch) noexcept {
    return arch == BuildArch::AndroidArm64  ? "arm64-v8a" :
           arch == BuildArch::AndroidArmv7a ? "armeabi-v7a" :
           arch == BuildArch::AndroidX64    ? "x86_64" : "";
}

inline const char* build_arch_key(BuildArch arch) noexcept {
    switch (arch) {
        case BuildArch::X64:           return "x64";
        case BuildArch::LinuxX64:      return "linux-x64";
        case BuildArch::AndroidX64:    return "android-x64";
        case BuildArch::AndroidArm64:  return "android-arm64";
        case BuildArch::AndroidArmv7a: return "android-armv7a";
        default:                       return "x86";
    }
}

inline BuildArch parse_build_arch_key(std::string_view key) noexcept {
    if (key == "android-x64" || key == "android-x86_64") return BuildArch::AndroidX64;
    if (key == "android-arm64" || key == "android-arm64-v8a") return BuildArch::AndroidArm64;
    if (key == "android-armv7a" || key == "android-armeabi-v7a" || key == "android-arm32") return BuildArch::AndroidArmv7a;
    if (key == "x64" || key == "X64") return BuildArch::X64;
    if (key == "linux-x64" || key == "linux_x64" || key == "Linux-x64" ||
        key == "LINUX-X64" || key == "linux64" || key == "linux") {
        return BuildArch::LinuxX64;
    }
    return BuildArch::X86;
}

enum class BuildDiagTargetKind : uint8_t {
    None = 0,
    Statement = 1,        // handler_id + stmt_offset
    Subroutine = 2,       // handler_id
    Parameter = 3,        // handler_id + item_index
    LocalVariable = 4,    // handler_id + item_index
    AssemblyVariable = 5, // owner_id (assembly) + item_index
    GlobalVariable = 6,   // item_index
    DataTypeMember = 7,   // owner_id (dataType) + item_index
    DllParameter = 8,     // owner_id (dllCommand) + item_index
    DataType = 9,         // owner_id (dataType)
};

struct BuildDiagnostic {
    int32_t     kind = 1; // 0 = 错误, 1 = 警告, 2 = 信息（对齐 ALGUI_ERR_*）
    std::string code;
    std::string message;
    std::string project;
    std::string file;
    int32_t     line = 0;
    uint32_t    handler_id = 0;
    uint32_t    stmt_offset = 0;
    // 结构化声明/语句定位字段（追加在末尾并带默认值，保持聚合初始化向后兼容）
    BuildDiagTargetKind target_kind = BuildDiagTargetKind::None;
    uint32_t            owner_id = 0;
    int32_t             item_index = -1;
};

// 解析 easycl 单行编译器输出为结构化 BuildDiagnostic，同时返回剥离内部 @... 定位标签后的干净输出行。
bool parse_easycl_diagnostic_line(const std::string& line,
                                  const IdeProjectDoc& doc,
                                  BuildDiagnostic& out_diag,
                                  std::string& out_clean_line);

// 当前运行环境已安装支持库的真实快照（供构建失败时精确比对源码需求版本与实际支持库版本/容量）
struct InstalledLibrarySnapshot {
    uint16_t    slot = 0;         // 0 = ERT，1+ = 工程引用的其他支持库槽位
    std::string file_stem;        // 如 "ert", "iext"
    std::string name;             // 如 "系统核心支持库"
    std::string path_utf8;        // 实际加载的 .fne 路径（如有）
    int32_t     major_ver = 0;    // LIB_INFO::m_nMajorVersion
    int32_t     minor_ver = 0;    // LIB_INFO::m_nMinorVersion
    int32_t     cmd_count = 0;    // LIB_INFO::m_nCmdCount（不含离线回退数据）
    int32_t     type_count = 0;   // LIB_INFO::m_nDataTypeCount（不含离线回退数据）
    int32_t     const_count = 0;  // LIB_INFO::m_nLibConstCount
    bool        loaded = false;   // 是否为真实从 .fne 探测到的数据
};

struct BuildCompilerOptions {
    uint32_t    entry_preference = 1u;     // 1 = _启动窗口, 2 = _启动子程序（--entry-preference <1|2>）
    bool        fast_array_access = false; // true -> --no-bounds-check, false -> --bounds-check
    bool        dll_stack_check = true;    // --dll-stack-check / --no-dll-stack-check
    bool        check_byref = true;        // --check-byref / --no-check-byref
    bool        check_dead_loop = true;    // --check-dead-loop / --no-check-dead-loop
    uint32_t    noise_level = 0u;          // 0..10 -> --noise-level <n>
    int32_t     manifest_mode = 0;         // 0 = 默认清单 (ComCtl 6.0), 1 = --no-manifest, 2 = --manifest <path>
    std::string custom_manifest_path;      // manifest_mode == 2 时外部清单文件路径
};

struct BuildRequest {
    BuildMode   mode = BuildMode::Dynamic;
    BuildArch   arch = BuildArch::X86;
    std::string output_path_utf8; // Dynamic/Static 时为最终输出文件；Debug 时可留空（自动放入 debug_out/session-*）
    std::string easycl_path_utf8; // 可选显式覆盖
    std::string toolchain_root_utf8; // 可选显式覆盖
    std::vector<InstalledLibrarySnapshot> installed_libraries; // 可选：当前已加载支持库真实快照
    bool                        use_saved_settings = true;  // 默认从 settings.json 读取编译选项/默认输出目录/调试输出文件名/编译事件
    BuildCompilerOptions        compiler_options{};         // use_saved_settings == false 时显式使用
    std::string                 default_output_dir_utf8;    // use_saved_settings == false 时显式使用
    std::string                 debug_output_file_utf8;     // use_saved_settings == false 时显式使用
    std::vector<IdeBuildAction> pre_build_actions;          // use_saved_settings == false 时显式使用
    std::vector<IdeBuildAction> post_build_actions;         // use_saved_settings == false 时显式使用
    bool                        run_build_actions_on_debug = false; // use_saved_settings == false 时显式使用
    std::string                 android_device;
    std::string                 android_signing_input;  // Only for the packager's stdin.
    uint16_t                    source_debug_port = 0; // 仅 Android F5 连接 IDE 的一次性调试会话
    std::string                 source_debug_token;
    std::string                 android_stop_file;
};

// 编译前/编译后动作可用上下文宏
struct BuildActionContext {
    std::string target_path;       // $(TargetPath) 最终输出文件完整路径
    std::string target_dir;        // $(TargetDir) 输出文件所在目录
    std::string target_name;       // $(TargetName) 输出文件名（不含扩展名）
    std::string target_file_name;  // $(TargetFileName) 输出文件名（含扩展名）
    std::string target_ext;        // $(TargetExt) 输出文件扩展名（含点）
    std::string project_path;      // $(ProjectPath) 当前 .e 源码路径
    std::string project_dir;       // $(ProjectDir) 当前 .e 源码所在目录
    std::string project_name;      // $(ProjectName) 工程名称
    std::string arch;              // $(Arch) 对应 build_arch_key
    std::string mode;              // $(Mode) "dynamic" | "static" | "debug" | "package"
    std::string companion_ec_path; // $(CompanionEcPath) 易包配套 .ec 路径（其余模式为空）
};

// 展开命令行中的 $(TargetPath) / $(TargetDir) / $(TargetName) / $(TargetFileName) / $(TargetExt) /
// $(ProjectPath) / $(ProjectDir) / $(ProjectName) / $(Arch) / $(Mode) / $(CompanionEcPath) 宏（不区分大小写）。
std::string expand_build_action_macros(std::string_view command_template,
                                       const BuildActionContext& ctx);

// 判断单条动作是否处于“失败时忽略继续”语义（勾选 ignore_failure 或命令以 '-' 开头）。
bool build_action_ignores_failure(const IdeBuildAction& action) noexcept;

// 按顺序执行编译前或编译后动作列表（支持内置 @hash 与任意外部命令行，实时回调 on_log_line）。
// 任一未标记忽略失败的动作失败即立即中止后续动作并返回 false。
bool run_build_action_list(const std::vector<IdeBuildAction>& actions,
                           bool is_post_build,
                           const BuildActionContext& ctx,
                           const std::function<void(const std::string&)>& on_log_line,
                           std::string& out_error_summary);

struct AndroidDevice {
    std::string serial;
    std::string model;
};

struct BuildResult {
    bool        ok = false;
    int32_t     exit_code = -1;
    std::string output_path_utf8;
    std::string companion_ec_path_utf8;   // 仅 Package 模式下记录配套 .ec 模块最终发布路径
    std::string stage_dir_utf8;           // 仅 Debug 模式下保留供运行，结束后清理
    std::string snapshot_path_utf8;       // Debug 模式下的临时 .e 快照路径
    std::string debug_payload_path_utf8;  // Debug 模式下 easycl 生成的 .debug.bin 映射路径
    std::string summary;
    std::vector<std::string>     log_lines;
    std::vector<BuildDiagnostic> diagnostics;
    std::vector<AndroidDevice> android_devices; // 多台在线时由 IDE 选择后再构建
    bool queued = false;
};

// 解析 easycl 编译器路径与 toolchain 根目录（全跨平台，仅调用 ec_os_platform.h）
std::string resolve_easycl_path();
std::string android_packager_path(const std::string& toolchain);
std::string resolve_toolchain_root(const std::string& easycl_path_utf8 = {});

// 计算给定工程/模式/架构与默认输出目录对应的默认编译输出文件完整路径（UTF-8）
std::string default_build_output_path(const IdeProjectDoc& doc,
                                      BuildMode mode,
                                      BuildArch arch,
                                      const std::string& default_output_dir_utf8 = {});

// 直接传给原生 Android 打包工具 (tools/easy_android) 的参数列表。工程、输出和设备名保持为独立参数。
std::vector<std::string> build_android_package_args(
    const IdeProjectDoc& doc, const std::string& snapshot_path_utf8, const std::string& staged_apk_utf8,
    BuildArch arch, const std::string& toolchain_utf8, const std::string& device = {});

// 组装 EasyCL 的原生产物编译参数。
std::vector<std::string> build_easycl_compile_args(
    const std::string& snapshot_path_utf8,
    const std::string& source_origin_utf8,
    const std::string& staged_image_utf8,
    BuildMode mode,
    BuildArch arch,
    bool is_module,
    const std::string& toolchain_utf8 = {},
    bool is_linux_target = false,
    const BuildCompilerOptions* compiler_opts = nullptr,
    const std::string& password_utf8 = {},
    const std::vector<std::pair<std::string, std::string>>& module_passwords = {});

// 比对当前工程源码实际依赖的支持库版本/类型/命令容量与当前已安装支持库快照，
// 生成清晰的中文版本/能力不兼容诊断（含需求版本、当前版本、类型/命令容量差额及首次引用位置）。
std::vector<BuildDiagnostic> inspect_project_library_compatibility(
    const IdeProjectDoc& doc,
    const std::vector<InstalledLibrarySnapshot>& installed_libraries);

// 仿照 MFC 版 ide/EasyclBuild.cpp：
//   1. 写出临时 .e 快照（含未保存修改），传 --source-origin <原路径>
//   2. 执行 easycl compile 捕获实时输出并解析 (0x<handler> +0x<offset>) 错误定位
//   3. 发布主程序与随附运行库（跳过 .ll），Debug 模式保留 session 目录
BuildResult run_easycl_build(const IdeProjectDoc& doc,
                             const BuildRequest& req,
                             const std::function<void(const std::string&)>& on_log_line = {});

// 打包和 logcat 共用一个后台任务。只有 poll 在 UI 线程交付日志和诊断。
class AndroidBuildSession {
public:
    ~AndroidBuildSession();
    bool start(const IdeProjectDoc& doc, BuildRequest req, std::string& error);
    bool active() const { return task_.valid(); }
    bool stopping() const { return stopping_; }
    bool request_stop();
    bool poll(std::deque<std::string>& lines, BuildResult& result);
private:
    std::string stop_file_;
    bool stopping_ = false;
    std::mutex mutex_;
    std::deque<std::string> pending_;
    std::future<BuildResult> task_;
};

// 跨平台运行期进程会话（F5 启动 / Ctrl+F5 终止，零 Win32 头）
class IdeRunSession {
public:
    IdeRunSession() = default;
    ~IdeRunSession();

    IdeRunSession(const IdeRunSession&) = delete;
    IdeRunSession& operator=(const IdeRunSession&) = delete;

    bool start(const std::string& exe_utf8,
               const std::string& cwd_utf8,
               bool new_console,
               const std::string& temp_dir_to_cleanup,
               std::string& out_error,
               const std::vector<std::string>& args_utf8 = {});
    bool is_alive() const;
    bool stop();

    const std::string& running_exe() const noexcept { return exe_utf8_; }

private:
    void cleanup_stage_dir();

    ec_proc*    proc_ = nullptr;
    std::string exe_utf8_;
    std::string temp_stage_dir_;
};

} // namespace easycore_ide::core
