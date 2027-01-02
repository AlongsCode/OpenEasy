#include "ide_build_service_internal.hpp"
#include "ide_settings.hpp"

#include "../platform/ec_platform_cpp.h"
#include "eobjparse/universal_controls.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace easycore_ide::core {

namespace {

namespace fs = std::filesystem;
using namespace build_service_detail;

bool same_file_contents(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (fs::file_size(a, ec) != fs::file_size(b, ec) || ec) return false;
    std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
    return fa && fb && std::equal(std::istreambuf_iterator<char>(fa), {},
                                  std::istreambuf_iterator<char>(fb), {});
}

bool publish_single_file(const fs::path& src, const fs::path& dst, bool replace, std::string& out_err) {
    std::error_code ec;
    if (dst.has_parent_path()) fs::create_directories(dst.parent_path(), ec);
    if (!replace) {
        // A 32-bit and a 64-bit runtime have the same name. Never replace
        // another executable's dependencies, even on POSIX where rename overwrites.
        if (fs::copy_file(src, dst, fs::copy_options::none, ec) || same_file_contents(src, dst))
            return true;
        out_err = "运行库无法发布或与现有文件冲突，请选择独立输出目录：" + fs_path_to_utf8(dst);
        return false;
    }

    fs::path tmp = dst.parent_path() / utf8_to_fs_path("." + make_unique_token() + ".tmp");
    fs::copy_file(src, tmp, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        out_err = "复制构建产物失败：" + fs_path_to_utf8(dst) + " (" + ec.message() + ")";
        return false;
    }

    fs::rename(tmp, dst, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove(tmp, ignored);
        out_err = "发布目标文件失败：" + fs_path_to_utf8(dst) + " (" + ec.message() + ")";
        return false;
    }
    return true;
}

bool publish_build_artifacts(const fs::path& staged_image, const fs::path& final_target,
                             std::string& out_err,
                             const fs::path* companion_src = nullptr,
                             const fs::path* companion_dst = nullptr) {
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(staged_image.parent_path(), ec)) {
        if (ec || !entry.is_regular_file(ec)) continue;
        const fs::path p = entry.path();
        if (p == staged_image) continue;
        if (companion_src && p == *companion_src) continue;
        const std::string ext = fs_path_to_utf8(p.extension());
        if (ext == ".ll" || ext == ".e") continue;
        const fs::path dst = final_target.parent_path() / p.filename();
        if (!publish_single_file(p, dst, false, out_err)) return false;
    }
    if (!publish_single_file(staged_image, final_target, true, out_err)) return false;
    if (companion_src && companion_dst) {
        if (!publish_single_file(*companion_src, *companion_dst, true, out_err)) return false;
    }
    return true;
}

} // namespace

BuildResult run_easycl_build(const IdeProjectDoc& doc,
                             const BuildRequest& req,
                             const std::function<void(const std::string&)>& on_log_line) {
    BuildResult res;
    auto emit = [&](const std::string& line) {
        res.log_lines.push_back(line);
        if (on_log_line) on_log_line(line);
    };

    if (!doc.loaded) {
        res.summary = "没有已加载的工程";
        emit("[构建] " + res.summary);
        return res;
    }

    if (eobjparse::sections::IsMobileNativeTarget(doc.raw.systemInfo.target)) {
        return build_mobile_native_project(doc, req, emit);
    }

    if (!doc.source_statement_issues.empty()) {
        res.summary = "编译已阻止：源码可能被篡改";
        for (const auto& issue : doc.source_statement_issues) {
            BuildDiagnostic diagnostic;
            diagnostic.kind = 0;
            diagnostic.code = issue.diagnostic.code;
            diagnostic.message = issue.diagnostic.message;
            diagnostic.file = doc.path_utf8;
            diagnostic.handler_id = issue.handlerId;
            diagnostic.stmt_offset = issue.statementOffset;
            diagnostic.target_kind = BuildDiagTargetKind::Subroutine;
            res.diagnostics.push_back(std::move(diagnostic));
            emit("[错误] " + issue.diagnostic.ToString());
        }
        return res;
    }

    const bool android = is_android_arch(req.arch);
    const bool android_debug = android && req.mode == BuildMode::Debug;
    if (auto error = eobjparse::universal::form_target_error(
            doc.raw.resource, doc.raw.systemInfo.target); !error.empty()) {
        res.summary = std::move(error);
        emit("[错误] " + res.summary);
        BuildDiagnostic diagnostic;
        diagnostic.kind = 0;
        diagnostic.code = "10202";
        diagnostic.message = res.summary;
        diagnostic.file = doc.path_utf8;
        res.diagnostics.push_back(std::move(diagnostic));
        return res;
    }
    if (android) {
        if (doc.raw.systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp ||
            doc.raw.systemInfo.fileType != eobjparse::sections::FileType::Source)
            res.summary = "Android 打包仅支持全平台程序，请切换工程或编译目标。";
        else if (android_debug && (!req.source_debug_port || req.source_debug_token.empty()))
            res.summary = "Android 源码断点需要先启动 IDE 调试会话。";
        else if (req.mode == BuildMode::Package)
            res.summary = "Android 目标不能生成易包，请使用编译生成 APK。";
#ifndef _WIN32
        else
            res.summary = "当前 Android 打包工具需要 Windows 主机。";
#endif
        if (!res.summary.empty()) {
            emit("[错误] " + res.summary);
            return res;
        }
    }

    const std::string easycl = req.easycl_path_utf8.empty() ? resolve_easycl_path() : req.easycl_path_utf8;
    std::error_code ec;
    if (easycl.empty() || !fs::is_regular_file(utf8_to_fs_path(easycl), ec)) {
        res.summary = "缺少编译器工具链 easycl（请在菜单点击「T.工具 -> 工具链管理器…」检查安装，或设置环境变量 EASYCL_PATH）";
        emit("[错误] " + res.summary);
        return res;
    }

    const std::string toolchain =
        req.toolchain_root_utf8.empty() ? resolve_toolchain_root(easycl) : req.toolchain_root_utf8;
    const std::string executable = android ? android_packager_path(toolchain) : easycl;
    std::string device = req.android_device;
    if (android) {
        if (toolchain.empty() || executable.empty()) {
#ifdef _WIN32
            res.summary = "缺少 Android 工具链（未找到 tools/easy_android.exe）。请在菜单点击「T.工具 -> 工具链管理器…」，勾选「Android」后点击安装。";
#else
            res.summary = "缺少 Android 工具链（未找到 tools/easy_android）。请在菜单点击「T.工具 -> 工具链管理器…」，勾选「Android」后点击安装。";
#endif
            emit("[错误] " + res.summary);
            return res;
        }
        if (!req.android_stop_file.empty() && fs::exists(utf8_to_fs_path(req.android_stop_file), ec)) {
            res.summary = "Android 任务已停止";
            return res;
        }
        if (android_debug && device.empty()) {
            emit("[构建] 正在检查 Android ADB 设备...");
            if (!choose_android_device(executable, req.android_stop_file, device, res)) {
                if (!req.android_stop_file.empty() && fs::exists(utf8_to_fs_path(req.android_stop_file), ec)) {
                    res.android_devices.clear();
                    res.summary = "Android 任务已停止";
                    return res;
                }
                if (res.android_devices.empty()) emit("[错误] " + res.summary);
                return res;
            }
        }
    }

    // 1. 准备暂存目录（Debug 放工程旁 debug_out/session-* 或系统临时目录）
    fs::path stage_parent;
    if (req.mode == BuildMode::Debug && !android && !doc.path_utf8.empty()) {
        const fs::path origin = utf8_to_fs_path(doc.path_utf8);
        if (origin.has_parent_path()) stage_parent = origin.parent_path() / "debug_out";
    }
    if (stage_parent.empty()) {
        stage_parent = fs::temp_directory_path(ec) / "easy_ide_algui_build";
    }
    if (!ec) fs::create_directories(stage_parent, ec);
    // A sibling may belong to a live debugger or to the user. Cleanup is
    // owned by this build, then transferred to the session on debug success.
    const fs::path stage_dir = stage_parent / ("session-" + make_unique_token());
    if (ec || !fs::create_directory(stage_dir, ec)) {
        res.summary = "创建构建临时目录失败：" + fs_path_to_utf8(stage_dir);
        emit("[错误] " + res.summary);
        return res;
    }

    auto cleanup_stage = [&] {
        std::error_code ignored;
        fs::remove_all(stage_dir, ignored);
    };

    // 2. 写出当前内存工程快照 .e（即便工程未保存也能编译）
    const fs::path snapshot_path = stage_dir / "snapshot.e";
    std::string snap_err;
    if (!write_project_snapshot(doc, fs_path_to_utf8(snapshot_path), snap_err)) {
        res.summary = "写出临时编译快照失败：" + snap_err;
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }

    const auto proj_target = doc.raw.systemInfo.target;
    const bool is_package = (req.mode == BuildMode::Package);
    const bool is_module =
        proj_target == eobjparse::sections::CompileTarget::WindowsModule ||
        proj_target == eobjparse::sections::CompileTarget::LinuxModule;
    const bool effective_ec_module = is_module && !is_package;
    const bool is_linux_console =
        proj_target == eobjparse::sections::CompileTarget::LinuxConsole;
    const bool is_linux_project =
        is_linux_console || proj_target == eobjparse::sections::CompileTarget::LinuxModule;
    const bool is_linux_target_for_args = is_package ? is_linux_project : is_linux_console;
    const bool want_linux_x64 = !effective_ec_module && (is_linux_target_for_args || req.arch == BuildArch::LinuxX64);

    if (is_package && doc.raw.systemInfo.fileType != eobjparse::sections::FileType::Source) {
        res.summary = "编译易包 (.epk) 仅支持 .e 源程序工程";
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }
    if (proj_target == eobjparse::sections::CompileTarget::LinuxModule && req.mode == BuildMode::Debug) {
        res.summary = "Linux 易语言模块 (.ec) 不支持本地调试运行，请使用「编译」输出 .ec 模块文件";
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }
    if (!is_package && want_linux_x64 &&
        proj_target != eobjparse::sections::CompileTarget::LinuxConsole &&
        proj_target != eobjparse::sections::CompileTarget::WindowsConsole &&
        proj_target != eobjparse::sections::CompileTarget::UniversalApp) {
        res.summary = "Linux x64 交叉编译支持控制台和全平台程序（当前工程为 Windows 窗口程序 / DLL，请改选 Win32/x64 或在「程序配置」切换为控制台程序）";
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }

    // 解析系统配置中的编译标志、默认输出目录、调试输出文件名与编译前/后动作
    BuildCompilerOptions eff_opts = req.compiler_options;
    std::string eff_out_dir = req.default_output_dir_utf8;
    std::string eff_dbg_out = req.debug_output_file_utf8;
    std::vector<IdeBuildAction> eff_pre_actions = req.pre_build_actions;
    std::vector<IdeBuildAction> eff_post_actions = req.post_build_actions;
    bool eff_run_actions_on_debug = req.run_build_actions_on_debug;
    if (req.use_saved_settings) {
        const IdeGeneralSettings gs = load_ide_general_settings();
        eff_opts.entry_preference = gs.effective_entry_preference();
        eff_opts.fast_array_access = gs.fast_array_access;
        eff_opts.dll_stack_check = gs.dll_stack_check;
        eff_opts.check_byref = gs.check_byref;
        eff_opts.check_dead_loop = gs.check_dead_loop;
        eff_opts.noise_level = gs.effective_noise_level();
        eff_opts.manifest_mode = std::clamp(gs.manifest_mode, 0, 2);
        eff_opts.custom_manifest_path = gs.custom_manifest_path;
        eff_out_dir = gs.default_output_dir;
        eff_dbg_out = gs.debug_output_file;
        eff_pre_actions = gs.pre_build_actions;
        eff_post_actions = gs.post_build_actions;
        eff_run_actions_on_debug = gs.run_build_actions_on_debug;
    }

    fs::path final_target = !req.output_path_utf8.empty()
        ? utf8_to_fs_path(req.output_path_utf8)
        : utf8_to_fs_path(default_build_output_path(doc, req.mode, req.arch, eff_out_dir));
    if (is_package && ascii_lower_copy(fs_path_to_utf8(final_target.extension())) != ".epk") {
        final_target.replace_extension(utf8_to_fs_path(".epk"));
    }
    if (android && ascii_lower_copy(fs_path_to_utf8(final_target.extension())) != ".apk")
        final_target.replace_extension(".apk");

    // easycl 契约：
    // - 易包 (.epk) 的配套 .ec 会把目标文件 stem 写入 PackageInfo，必须在 stage_dir 中以最终 stem.epk 暂存
    // - Linux x64 输出无后缀静态 ELF；Windows Debug 对 DLL 和易模块一律输出调试 .exe 载体
    const std::string ext = android ? ".apk" : is_package
        ? std::string(".epk")
        : (want_linux_x64
               ? std::string("")
               : ((req.mode == BuildMode::Debug)
                      ? std::string(".exe")
                      : default_output_extension(proj_target)));
    fs::path staged_image;
    fs::path staged_companion_ec;
    if (is_package) {
        std::string epk_stem = fs_path_to_utf8(final_target.stem());
        if (epk_stem.empty()) epk_stem = "program";
        staged_image = stage_dir / utf8_to_fs_path(epk_stem + ".epk");
        staged_companion_ec = stage_dir / utf8_to_fs_path(epk_stem + ".ec");
    } else {
        staged_image = stage_dir / ("program" + ext);
    }
    const bool debug_run = req.mode == BuildMode::Debug;
    if (debug_run && !android && !want_linux_x64 && !eff_dbg_out.empty()) {
        fs::path dbg_p = utf8_to_fs_path(eff_dbg_out);
        if (!dbg_p.empty()) {
            if (!dbg_p.has_filename() || dbg_p.filename() == "." || dbg_p.filename() == "..") {
                dbg_p /= "program.exe";
            } else if (!dbg_p.has_extension()) {
                dbg_p += ".exe";
            }
            fs::path candidate = dbg_p.is_absolute() ? dbg_p : (stage_dir / dbg_p);
            std::error_code dir_ec;
            if (candidate.has_parent_path()) {
                fs::create_directories(candidate.parent_path(), dir_ec);
            }
            if (!dir_ec) {
                staged_image = std::move(candidate);
            } else {
                emit("[警告] 无法创建调试输出目录，已回退至临时目录：" + fs_path_to_utf8(staged_image));
            }
        }
    }
    if (!android && !effective_ec_module && !want_linux_x64 && eff_opts.manifest_mode == 2 && eff_opts.custom_manifest_path.empty()) {
        emit("[警告] 系统配置选择了自定义清单但未填写文件路径，本次将回退为默认清单 (ComCtl 6.0)。");
    }

    // 2.5 编译前动作（严格按配置顺序执行；仅在常规/静态/易包编译，或勾选调试运行时也执行）
    const bool run_build_events = !debug_run || eff_run_actions_on_debug;
    const auto action_mode = android && !android_debug ? BuildMode::Static : req.mode;
    fs::path predicted_companion_ec;
    if (is_package) {
        predicted_companion_ec = final_target;
        predicted_companion_ec.replace_extension(utf8_to_fs_path(".ec"));
    }
    const BuildActionContext pre_act_ctx = make_build_action_context(
        doc, debug_run ? staged_image : final_target, predicted_companion_ec,
        action_mode, req.arch, want_linux_x64);
    if (run_build_events && !eff_pre_actions.empty()) {
        std::string pre_err;
        if (!run_build_action_list(eff_pre_actions, /*is_post_build=*/false, pre_act_ctx, emit, pre_err)) {
            res.summary = pre_err;
            BuildDiagnostic d;
            d.kind = 0;
            d.code = "ECL-PRE";
            d.message = pre_err;
            d.project = doc.raw.userInfo.programName.empty() ? "新建程序" : doc.raw.userInfo.programName;
            d.file = doc.path_utf8;
            res.diagnostics.push_back(std::move(d));
            cleanup_stage();
            return res;
        }
    }

    // 3. 拼装 easycl 参数（遵循 easycl CLI 契约，含架构/静态/编译检查/清单/花指令/加密模块密码）
    const auto build_module_passwords = resolve_build_module_passwords(doc);
    const std::string build_password =
        !doc.source_password.empty() ? doc.source_password
                                     : (build_module_passwords.empty() ? resolve_build_password(doc) : std::string());
    std::vector<std::string> args = android
        ? build_android_package_args(doc, fs_path_to_utf8(snapshot_path), fs_path_to_utf8(staged_image),
                                     req.arch, toolchain, device)
        : build_easycl_compile_args(fs_path_to_utf8(snapshot_path), doc.path_utf8, fs_path_to_utf8(staged_image),
                                    req.mode, req.arch, is_module, toolchain, is_linux_target_for_args, &eff_opts,
                                    build_password, build_module_passwords);

    if (!android) emit("[构建] 启动 easycl: " + easycl);
    if (!android && (!build_password.empty() || !build_module_passwords.empty())) {
        emit("[构建] 已附带加密易模块/源码访问密码");
    }
    if (!android) {
        std::string flags_msg = std::string("[构建] 编译选项: 启动=") +
            (eff_opts.entry_preference == 2u ? "子程序优先(2)" : "窗口优先(1)") +
            "，数组越界检查=" + (eff_opts.fast_array_access ? "关(快速访问)" : "开") +
            "，DLL堆栈检查=" + (eff_opts.dll_stack_check ? "开" : "关") +
            "，严格传址检查=" + (eff_opts.check_byref ? "开" : "关") +
            "，死循环检查=" + (eff_opts.check_dead_loop ? "开" : "关") +
            "，花指令级别=" + std::to_string(eff_opts.noise_level);
        if (!effective_ec_module && !want_linux_x64) {
            flags_msg += (eff_opts.manifest_mode == 1)
                ? "，清单=不写入"
                : ((eff_opts.manifest_mode == 2 && !eff_opts.custom_manifest_path.empty())
                       ? ("，清单=" + eff_opts.custom_manifest_path)
                       : "，清单=默认(ComCtl 6.0)");
        }
        emit(flags_msg);
    }
    if (android) {
        if (android_debug) {
            args.insert(args.end(), {"--adb-debug", "--source-debug", std::to_string(req.source_debug_port),
                                     "--debug-token", req.source_debug_token});
        } else if (!req.android_signing_input.empty()) {
            args.emplace_back("--signing-stdin");
        }
        if (!req.android_stop_file.empty()) {
            if (fs::exists(utf8_to_fs_path(req.android_stop_file), ec)) {
                cleanup_stage();
                return res;
            }
            args.insert(args.end(), {"--adb-stop-file", req.android_stop_file});
        }
        emit(std::string("[构建] Android ") + android_abi(req.arch) +
             (android_debug ? "，使用调试签名构建 APK" : "，按工程配置构建并签名 APK"));
        if (!device.empty()) emit("[构建] 目标设备 " + device);
    } else if (want_linux_x64) {
        if (is_package) {
            emit("[构建] 目标架构: Linux x64 易包 (.epk ELF 共享库 + 配套 .ec)");
        } else if (req.mode == BuildMode::Debug) {
            emit("[构建] 目标架构: Linux x64 (glibc 2.28，源码调试)");
        } else {
            emit("[构建] 目标架构: Linux x64 (glibc 2.28 静态交叉链接 ELF)");
        }
    } else if (req.mode == BuildMode::Debug && req.arch == BuildArch::X64) {
        emit("[构建] 目标架构: x64 (Windows 64位动态调试)");
    } else if (is_package) {
        emit(req.arch == BuildArch::X64
                 ? "[构建] 目标架构: x64 易包 (Windows 64位 .epk + 配套 .ec)"
                 : "[构建] 目标架构: x86 易包 (Windows 32位 .epk + 配套 .ec)");
    } else if (!effective_ec_module && req.arch == BuildArch::X64) {
        if (req.mode == BuildMode::Dynamic) {
            emit("[构建] 目标架构: x64 (Windows 64位动态链接)");
        } else {
            emit("[构建] 目标架构: x64 (Windows 64位静态链接)");
        }
    } else if (!effective_ec_module) {
        emit("[构建] 目标架构: x86 (Windows 32位)");
    }
    if (!toolchain.empty()) emit("[构建] 工具链目录: " + toolchain);

    int32_t exit_code = -1;
    bool logcat = false;
    const bool launched = ec::platform::run_process_capture(
        executable, args, "",
        [&](const std::string& line) {
            // 日志可持续数小时，不能累计到编译结果或被误读为编译器诊断。
            if (android_debug && line.starts_with("[ADB] serial=")) logcat = true;
            if (logcat) {
                if (on_log_line) on_log_line(line);
                return;
            }
            std::string clean_line = line;
            parse_diagnostic_line(line, doc, res.diagnostics, clean_line);
            emit(clean_line);
        },
        exit_code,
        android ? req.android_stop_file : std::string{},
        android && !android_debug ? req.android_signing_input : std::string{});
    std::stable_sort(res.diagnostics.begin(), res.diagnostics.end(),
                     [](const BuildDiagnostic& a, const BuildDiagnostic& b) {
                         return a.kind < b.kind;
                     });

    res.exit_code = exit_code;
    if (!launched) {
        res.summary = "无法启动构建工具：" + executable;
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }

    if (exit_code != 0) {
        res.summary = std::string(android_debug ? "Android 构建或调试失败" :
                                   android ? "Android 打包失败" : "easycl 编译失败") +
                      "（退出码 " + std::to_string(exit_code) + "）";
        if (res.diagnostics.empty()) {
            BuildDiagnostic d;
            d.kind = 0;
            d.code = "ECL";
            d.message = res.log_lines.empty() ? res.summary : res.log_lines.back();
            d.project = doc.raw.userInfo.programName;
            resolve_diagnostic_location(doc, 0u, 0u, false, d);
            res.diagnostics.push_back(std::move(d));
        }
        // 编译失败时把常见环境问题（缺工具链 / 缺支持库 / 版本不够）挑出来置顶，免得用户盯着底层报错发懵
        auto compat = inspect_project_library_compatibility(doc, req.installed_libraries);
        if (compat.empty()) {
            const std::string proj_name = doc.raw.userInfo.programName.empty() ? "新建程序" : doc.raw.userInfo.programName;
            auto make_env_diag = [&](const char* code, std::string msg) {
                BuildDiagnostic d;
                d.kind = 0;
                d.code = code;
                d.project = proj_name;
                d.message = std::move(msg);
                resolve_diagnostic_location(doc, 0u, 0u, false, d);
                compat.push_back(std::move(d));
            };

            auto extract_lib_name = [](const std::string& ln) -> std::string {
                for (const char* prefix : {"缺少支持库：", "缺少 64 位动态支持库: libs/", "支持库 "}) {
                    const size_t p = ln.find(prefix);
                    if (p == std::string::npos) continue;
                    std::string rest = ln.substr(p + std::strlen(prefix));
                    size_t end = rest.find_first_of(" /\\（(：:。\r\n");
                    if (end != std::string::npos) rest.resize(end);
                    if (rest.size() > 4 && ascii_lower_copy(rest.substr(rest.size() - 4)) == ".fne") {
                        rest.resize(rest.size() - 4);
                    }
                    if (!rest.empty()) return rest;
                }
                const size_t st = ln.find("_static.");
                if (st != std::string::npos && st > 0) {
                    size_t beg = st;
                    while (beg > 0 && (std::isalnum(static_cast<unsigned char>(ln[beg - 1])) || ln[beg - 1] == '_')) {
                        --beg;
                    }
                    std::string stem = ln.substr(beg, st - beg);
                    if (stem.rfind("lib", 0) == 0 && stem.size() > 3) stem.erase(0, 3);
                    if (!stem.empty()) return stem;
                }
                return {};
            };

            for (const auto& ln : res.log_lines) {
                const std::string low = ascii_lower_copy(ln);

                // 1) 缺少支持库（优先于工具链判断，避免误导）
                if (ln.find("缺少支持库") != std::string::npos ||
                    ln.find("缺少 64 位动态支持库") != std::string::npos ||
                    ln.find("静态支持库") != std::string::npos ||
                    ln.find("目标静态库") != std::string::npos ||
                    (ln.find("支持库 ") != std::string::npos && ln.find("未提供") != std::string::npos) ||
                    (low.find("_static.lib") != std::string::npos &&
                     (low.find("cannot open") != std::string::npos || low.find("could not open") != std::string::npos ||
                      ln.find("缺少") != std::string::npos || ln.find("找不到") != std::string::npos))) {
                    const std::string lib_name = extract_lib_name(ln);
                    const std::string who = lib_name.empty() ? "所需支持库" : ("「" + lib_name + "」");
                    make_env_diag("ECL-MISSING-LIB",
                                  "缺少支持库" + who + "（属于支持库缺失，不是工具链问题）。"
                                  "请在菜单栏点击「T.工具 -> 支持库包管理...」安装" + who +
                                  "，或点击「T.工具 -> L.支持库配置...」检查本地目录。");
                    break;
                }

                // 2) 缺少编译工具链（MSVC/Windows SDK / Clang / LLD / Linux sysroot / Android JDK/NDK/SDK）
                // 注意：仅当报错行确实指明“打不开/找不到”对应 CRT/SDK 库时才判为缺少工具链，
                // 避免链接器命令行回显里的 libcmt.lib / kernel32.lib 字样误报。
                const bool mentions_crt_lib =
                    low.find("libcmt.lib") != std::string::npos ||
                    low.find("libvcruntime.lib") != std::string::npos ||
                    low.find("libcpmt.lib") != std::string::npos ||
                    low.find("libucrt.lib") != std::string::npos ||
                    low.find("kernel32.lib") != std::string::npos;
                const bool is_missing_lib_err =
                    low.find("cannot open") != std::string::npos ||
                    low.find("could not open") != std::string::npos ||
                    low.find("lnk1104") != std::string::npos ||
                    low.find("lnk1181") != std::string::npos ||
                    low.find("unable to find") != std::string::npos ||
                    low.find("no such file") != std::string::npos;
                if ((mentions_crt_lib && is_missing_lib_err) ||
                    ln.find("Windows SDK") != std::string::npos ||
                    ln.find("未找到 MSVC") != std::string::npos) {
                    make_env_diag("ECL-TOOLCHAIN",
                                  "缺少 Windows 静态编译工具链（未找到 MSVC/Windows SDK 静态库）。"
                                  "请在菜单栏点击「T.工具 -> 工具链管理器…」，勾选「Windows」后点击安装。");
                    break;
                }
                if (ln.find("找不到 clang.exe") != std::string::npos ||
                    ln.find("找不到 lld-link.exe") != std::string::npos ||
                    ln.find("找不到 ld.lld.exe") != std::string::npos ||
                    ln.find("Linux x64 工具链缺少") != std::string::npos ||
                    ln.find("工具链缺少") != std::string::npos) {
                    make_env_diag("ECL-TOOLCHAIN",
                                  "缺少编译工具链组件（" + ln + "）。"
                                  "请在菜单栏点击「T.工具 -> 工具链管理器…」，勾选对应平台后点击安装。");
                    break;
                }
                if (ln.find("JDK 17") != std::string::npos ||
                    ln.find("JAVA_HOME") != std::string::npos ||
                    ln.find("Android NDK") != std::string::npos ||
                    ln.find("ANDROID_NDK") != std::string::npos ||
                    ln.find("ANDROID_HOME") != std::string::npos ||
                    ln.find("Android SDK") != std::string::npos) {
                    make_env_diag("ECL-TOOLCHAIN",
                                  "缺少 Android 打包工具链（JDK / Android SDK / NDK）。"
                                  "请在菜单栏点击「T.工具 -> 工具链管理器…」，勾选「Android」后点击安装。");
                    break;
                }

                // 3) 支持库版本/容量过低
                const size_t pos = ln.find("insufficient library capacity:");
                if (pos != std::string::npos) {
                    std::string lib_id = ln.substr(pos + std::strlen("insufficient library capacity:"));
                    while (!lib_id.empty() && std::isspace(static_cast<unsigned char>(lib_id.front()))) lib_id.erase(0, 1);
                    while (!lib_id.empty() && std::isspace(static_cast<unsigned char>(lib_id.back()))) lib_id.pop_back();
                    if (lib_id.empty()) {
                        const auto& libs = doc.raw.program.libraries;
                        lib_id = libs.empty() || libs.front().file.empty() ? "ert" : libs.front().file;
                    }
                    make_env_diag("ECL-LIB",
                                  "支持库「" + lib_id + "」版本低于当前工程要求。"
                                  "请在菜单栏点击「H.帮助 -> 检查更新...」或「T.工具 -> 支持库包管理...」更新该支持库。");
                    break;
                }
            }
        }
        if (!compat.empty()) {
            for (const auto& c : compat) {
                emit("[错误] " + c.message);
            }
            const std::string& lead = compat.front().message;
            const size_t dot = lead.find("。");
            res.summary = "编译失败：" + (dot == std::string::npos ? lead : lead.substr(0, dot));
            res.diagnostics.insert(res.diagnostics.begin(),
                                   std::make_move_iterator(compat.begin()),
                                   std::make_move_iterator(compat.end()));
        }
        cleanup_stage();
        return res;
    }

    if (!fs::is_regular_file(staged_image, ec)) {
        res.summary = "构建工具返回 0 但未生成输出产物：" + fs_path_to_utf8(staged_image);
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }
    if (is_package && !fs::is_regular_file(staged_companion_ec, ec)) {
        res.summary = "easycl 返回 0 但未生成配套易模块产物：" + fs_path_to_utf8(staged_companion_ec);
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }

    // 本机调试需要保留可执行文件和映射。Android 调试结束后清理插桩 APK，避免覆盖 F7 产物。
    if (debug_run) {
        res.ok = true;
        if (android) {
            res.summary = "Android 调试已结束";
        } else {
            res.output_path_utf8 = fs_path_to_utf8(staged_image);
            res.stage_dir_utf8 = fs_path_to_utf8(stage_dir);
            res.snapshot_path_utf8 = fs_path_to_utf8(snapshot_path);
            fs::path payload_path = staged_image;
            payload_path.replace_extension(utf8_to_fs_path(".debug.bin"));
            if (fs::is_regular_file(payload_path, ec) && !ec) {
                res.debug_payload_path_utf8 = fs_path_to_utf8(payload_path);
            }
            res.summary = "调试编译成功：" + res.output_path_utf8;
        }
        emit("[构建] " + res.summary);
        if (run_build_events && !eff_post_actions.empty()) {
            const BuildActionContext post_ctx = make_build_action_context(
                doc, staged_image, {}, req.mode, req.arch, want_linux_x64);
            std::string post_err;
            if (!run_build_action_list(eff_post_actions, /*is_post_build=*/true, post_ctx, emit, post_err)) {
                res.ok = false;
                res.summary = post_err;
                BuildDiagnostic d;
                d.kind = 0;
                d.code = "ECL-POST";
                d.message = post_err;
                d.project = doc.raw.userInfo.programName.empty() ? "新建程序" : doc.raw.userInfo.programName;
                d.file = doc.path_utf8;
                res.diagnostics.push_back(std::move(d));
            }
        }
        if (android || !res.ok) cleanup_stage();
        return res;
    }

    fs::path final_companion_ec;
    if (is_package) {
        final_companion_ec = final_target;
        final_companion_ec.replace_extension(utf8_to_fs_path(".ec"));
    }

    std::string pub_err;
    const bool published = android ? publish_single_file(staged_image, final_target, true, pub_err)
        : publish_build_artifacts(staged_image, final_target, pub_err,
                                  is_package ? &staged_companion_ec : nullptr,
                                  is_package ? &final_companion_ec : nullptr);
    if (!published) {
        res.summary = pub_err;
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }
#ifndef _WIN32
    if (want_linux_x64 && !is_package) {
        std::error_code pec;
        fs::permissions(final_target,
                        fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                        fs::perm_options::add, pec);
    }
#endif

    cleanup_stage();
    // TODO: 原版另存/发布时会问要不要把依赖的支持库和模块一起拷过去，我们还没有
    res.ok = true;
    res.output_path_utf8 = fs_path_to_utf8(final_target);
    if (is_package) {
        res.companion_ec_path_utf8 = fs_path_to_utf8(final_companion_ec);
        const std::string arch_tag = want_linux_x64
            ? " (Linux x64 ELF)"
            : (req.arch == BuildArch::X64 ? " (x64)" : "");
        res.summary = "易包编译成功" + arch_tag + "：" + res.output_path_utf8 +
                      "（配套模块：" + res.companion_ec_path_utf8 + "）";
        emit("[构建] 配套易模块：" + res.companion_ec_path_utf8);
    } else if (android) {
        res.summary = std::string("Android APK 打包成功（") + android_abi(req.arch) + "）：" + res.output_path_utf8;
    } else if (want_linux_x64) {
        res.summary = "交叉编译成功 (Linux x64 ELF)：" + res.output_path_utf8;
    } else {
        const bool effective_static = !effective_ec_module && req.mode == BuildMode::Static;
        const std::string arch_tag = (!effective_ec_module && req.arch == BuildArch::X64) ? " (x64)" : "";
        res.summary = std::string(effective_static ? "静态编译成功" : "编译成功") + arch_tag + "：" +
                      res.output_path_utf8;
    }
    emit("[构建] " + res.summary);
    if (run_build_events && !eff_post_actions.empty()) {
        const BuildActionContext post_ctx = make_build_action_context(
            doc, final_target, final_companion_ec, action_mode, req.arch, want_linux_x64);
        std::string post_err;
        if (!run_build_action_list(eff_post_actions, /*is_post_build=*/true, post_ctx, emit, post_err)) {
            res.ok = false;
            res.summary = post_err;
            BuildDiagnostic d;
            d.kind = 0;
            d.code = "ECL-POST";
            d.message = post_err;
            d.project = doc.raw.userInfo.programName.empty() ? "新建程序" : doc.raw.userInfo.programName;
            d.file = doc.path_utf8;
            res.diagnostics.push_back(std::move(d));
        }
    }
    return res;
}

} // namespace easycore_ide::core
