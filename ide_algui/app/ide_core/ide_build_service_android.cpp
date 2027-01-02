#include "ide_build_service_internal.hpp"

#include "../platform/ec_platform_cpp.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

namespace easycore_ide::core {

namespace {

namespace fs = std::filesystem;
using namespace build_service_detail;

std::string resolve_mobilec_path(const BuildRequest& req) {
    std::error_code ec;
#ifdef _WIN32
    constexpr const char* kMobilecExe = "openeasy-mobilec.exe";
#else
    constexpr const char* kMobilecExe = "openeasy-mobilec";
#endif

    auto try_candidate = [&](const fs::path& p) -> std::string {
        ec.clear();
        if (p.empty()) return {};
        if (fs::is_regular_file(p, ec) && !ec) {
            const fs::path canon = fs::weakly_canonical(p, ec);
            return fs_path_to_utf8(!ec && !canon.empty() ? canon : p);
        }
        return {};
    };

    // 1) Explicit env override: OPENEASY_MOBILEC
    const std::string env_override = ec::platform::env_get("OPENEASY_MOBILEC");
    if (!env_override.empty()) {
        const fs::path p = utf8_to_fs_path(env_override);
        if (auto found = try_candidate(p); !found.empty()) return found;
        if (auto found = try_candidate(p / kMobilecExe); !found.empty()) return found;
    }

    // 2) Toolchain root: <toolchain_root>/tools/openeasy-mobilec(.exe)
    const std::string toolchain_root = !req.toolchain_root_utf8.empty()
        ? req.toolchain_root_utf8
        : resolve_toolchain_root(req.easycl_path_utf8.empty() ? resolve_easycl_path() : req.easycl_path_utf8);
    if (!toolchain_root.empty()) {
        const fs::path tc = utf8_to_fs_path(toolchain_root);
        if (auto found = try_candidate(tc / "tools" / kMobilecExe); !found.empty()) return found;
    }

    // 3) Executable directory: <exe_dir>/tools/openeasy-mobilec(.exe)
    const std::string exe_dir_str = ec::platform::executable_dir();
    if (!exe_dir_str.empty()) {
        const fs::path exe_dir = utf8_to_fs_path(exe_dir_str);
        if (auto found = try_candidate(exe_dir / "tools" / kMobilecExe); !found.empty()) return found;
    }

    // 4) Development repo build outputs: <repo>/mobile_rt/compiler/target/{release,debug}/openeasy-mobilec(.exe)
    auto probe_ancestors = [&](fs::path start, int max_levels) -> std::string {
        for (int depth = 0; depth <= max_levels && !start.empty(); ++depth) {
            for (const char* profile : {"release", "debug"}) {
                if (auto found = try_candidate(start / "mobile_rt" / "compiler" / "target" / profile / kMobilecExe);
                    !found.empty()) {
                    return found;
                }
            }
            const fs::path parent = start.parent_path();
            if (parent == start) break;
            start = parent;
        }
        return {};
    };
    if (!exe_dir_str.empty()) {
        if (auto found = probe_ancestors(utf8_to_fs_path(exe_dir_str), 5); !found.empty()) return found;
    }
    ec.clear();
    const fs::path cwd = fs::current_path(ec);
    if (!ec && !cwd.empty()) {
        if (auto found = probe_ancestors(cwd, 4); !found.empty()) return found;
    }

    return {};
}

} // namespace

std::vector<std::string> build_android_package_args(
    const IdeProjectDoc& doc, const std::string& snapshot_path_utf8, const std::string& staged_apk_utf8,
    BuildArch arch, const std::string& toolchain_utf8, const std::string& device) {
    if (!is_android_arch(arch) || toolchain_utf8.empty()) return {};
    auto label = doc.raw.userInfo.programName;
    if (label.empty() && !doc.path_utf8.empty())
        label = fs_path_to_utf8(utf8_to_fs_path(doc.path_utf8).stem());
    if (label.empty()) label = "OpenEasy";
    const auto& guid = doc.raw.program.programGuid;
    std::string app_id = "org.alongscode.openeasy.p";
    if (doc.raw.program.hasProgramGuid && std::any_of(guid.begin(), guid.end(), [](auto b) { return b != 0; })) {
        constexpr char hex[] = "0123456789abcdef";
        for (const auto byte : guid) {
            app_id.push_back(hex[byte >> 4]);
            app_id.push_back(hex[byte & 15u]);
        }
    } else {
        // 无 GUID 的旧工程以逻辑名标识，同一工程换目录或换 ABI 后仍可覆盖安装。
        app_id += ec::platform::sha256_hex(label).substr(0, 32);
    }
    std::vector<std::string> args{"--project", snapshot_path_utf8, "--abi", android_abi(arch),
                                  "--toolchain", toolchain_utf8, "--output", staged_apk_utf8,
                                  "--default-app-id", app_id, "--default-label", label};
    if (!doc.path_utf8.empty()) {
        args.emplace_back("--source-origin");
        args.push_back(doc.path_utf8);
    }
    if (!device.empty()) {
        args.emplace_back("--device");
        args.push_back(device);
    }
    return args;
}

std::string android_packager_path(const std::string& toolchain) {
    std::error_code ec;
    const auto override_path = ec::platform::env_get("EASY_ANDROID_TOOL");
    if (!override_path.empty())
        return fs::is_regular_file(utf8_to_fs_path(override_path), ec) ? override_path : std::string{};
    if (toolchain.empty()) return {};
#ifdef _WIN32
    const auto file = utf8_to_fs_path(toolchain) / "tools" / "easy_android.exe";
#else
    const auto file = utf8_to_fs_path(toolchain) / "tools" / "easy_android";
#endif
    return fs::is_regular_file(file, ec) ? fs_path_to_utf8(file) : std::string{};
}

namespace build_service_detail {

bool choose_android_device(const std::string& packager,
                           const std::string& stop_file,
                           std::string& serial,
                           BuildResult& result) {
    int32_t code = -1;
    std::string detail;
    bool pending = false;
    const bool started = ec::platform::run_process_capture(
        packager, {"--list-devices"}, "",
        [&](const std::string& line) {
            const auto end = line.find('\t');
            if (end != std::string::npos && end > 0) {
                const auto split = line.find('\t', end + 1);
                const auto state = line.substr(end + 1, split - end - 1);
                if (state == "device") {
                    result.android_devices.push_back({line.substr(0, end),
                        split == std::string::npos ? "" : line.substr(split + 1)});
                    return;
                }
                pending |= state == "unauthorized" || state == "offline";
            }
            if (!line.empty() && detail.size() < 512) detail += " " + line;
        }, code, stop_file);
    if (!started || code != 0 || result.android_devices.empty()) {
        result.android_devices.clear();
        result.summary = !started || code != 0 ? "读取 ADB 设备列表失败。" :
            "未发现在线设备，请启动模拟器或连接手机并授权 USB 调试。";
        result.summary += detail;
        return false;
    }
    // A newly connected phone can still be awaiting USB authorization while
    // an emulator is ready. Never silently deploy to the other device.
    if (pending || result.android_devices.size() > 1) {
        result.summary = pending ? "有设备离线或未授权。请选择在线设备，或取消并在手机上授权后重试。"
                                 : "检测到多台在线设备，请选择安装和调试目标";
        return false;
    }
    serial = result.android_devices.front().serial;
    result.android_devices.clear();
    return true;
}

BuildResult build_mobile_native_project(
    const IdeProjectDoc& doc,
    const BuildRequest& req,
    const std::function<void(const std::string&)>& emit) {
    BuildResult res;
    std::error_code ec;

    const auto proj_target = doc.raw.systemInfo.target;
    const bool is_harmony = (proj_target == eobjparse::sections::CompileTarget::HarmonyNativeApp);
    const std::string target_flag = is_harmony ? "harmony" : "android";
    const char* target_label = is_harmony
        ? "鸿蒙原生 (HarmonyOS NEXT ArkTS/ArkUI + MiniERT)"
        : "安卓原生 (Android Jetpack Compose + MiniERT)";
    const std::string proj_name = doc.raw.userInfo.programName.empty()
        ? std::string("新建程序") : doc.raw.userInfo.programName;

    // 1) Resolve openeasy-mobilec compiler binary
    const std::string mobilec = resolve_mobilec_path(req);
    if (mobilec.empty()) {
        res.summary =
            "缺少移动原生编译器 openeasy-mobilec（请点击「工具 -> 工具链管理器…」或运行 scripts\\sync-bin.ps1 -BuildMobileTools 安装）";
        emit("[错误] " + res.summary);
        BuildDiagnostic d;
        d.kind = 0;
        d.code = "MOB-TOOLCHAIN";
        d.message = res.summary;
        d.project = proj_name;
        d.file = doc.path_utf8;
        res.diagnostics.push_back(std::move(d));
        return res;
    }

    // 2) Verify doc.path_utf8 points to an existing .eproj, or stage starter mobile Easy files for unsaved docs
    fs::path eproj_path;
    fs::path project_root;
    fs::path stage_dir;
    bool staged_temp = false;

    if (!doc.path_utf8.empty()) {
        const fs::path p = utf8_to_fs_path(doc.path_utf8);
        if (fs::is_regular_file(p, ec) && !ec &&
            ascii_lower_copy(fs_path_to_utf8(p.extension())) == ".eproj") {
            eproj_path = p;
            project_root = p.parent_path();
        }
    }

    auto cleanup_stage = [&] {
        if (staged_temp && !stage_dir.empty()) {
            std::error_code ignored;
            fs::remove_all(stage_dir, ignored);
        }
    };

    if (eproj_path.empty()) {
        ec.clear();
        const fs::path stage_parent = fs::temp_directory_path(ec) / "easy_ide_algui_mobile_build";
        if (!ec) fs::create_directories(stage_parent, ec);
        stage_dir = stage_parent / ("session-" + make_unique_token());
        if (ec || !fs::create_directory(stage_dir, ec)) {
            res.summary = "创建移动原生构建临时目录失败：" + fs_path_to_utf8(stage_dir);
            emit("[错误] " + res.summary);
            return res;
        }
        staged_temp = true;

        std::string scaffold_err;
        if (!scaffold_mobile_native_project_dir(proj_target, proj_name, stage_dir, eproj_path, scaffold_err)) {
            res.summary = "生成移动原生临时工程脚手架失败：" + scaffold_err;
            emit("[错误] " + res.summary);
            cleanup_stage();
            return res;
        }
        // 将内存中设计器实时修改的 *.ui.ez 写入临时编译目录，确保未保存工程也可直接编译最新界面
        for (const auto& [page_name, ui_src] : doc.mobile_page_uis) {
            if (page_name.empty() || ui_src.empty()) continue;
            const fs::path ui_path = stage_dir / utf8_to_fs_path("src/" + page_name + ".ui.ez");
            std::ofstream ofs(ui_path, std::ios::binary | std::ios::trunc);
            if (ofs) {
                ofs.write(ui_src.data(), static_cast<std::streamsize>(ui_src.size()));
            }
        }
        project_root = stage_dir;
    }

    // 3) Compute Android / Harmony output targets
    fs::path out_android = project_root / "out" / "android";
    fs::path out_harmony = project_root / "out" / "harmony";
    if (!req.output_path_utf8.empty()) {
        const fs::path req_out = utf8_to_fs_path(req.output_path_utf8);
        const std::string ext_low = ascii_lower_copy(fs_path_to_utf8(req_out.extension()));
        if (!is_harmony && ext_low == ".kt") {
            out_android = req_out;
            out_harmony = req_out.parent_path() / "harmony";
        } else if (is_harmony && ext_low == ".ets") {
            out_harmony = req_out;
            out_android = req_out.parent_path() / "android";
        } else {
            out_android = req_out / "android";
            out_harmony = req_out / "harmony";
        }
    }
    const fs::path expected_out = is_harmony
        ? (ascii_lower_copy(fs_path_to_utf8(out_harmony.extension())) == ".ets"
               ? out_harmony : (out_harmony / "GeneratedMobileApp.ets"))
        : (ascii_lower_copy(fs_path_to_utf8(out_android.extension())) == ".kt"
               ? out_android : (out_android / "GeneratedMobileApp.kt"));

    const std::string eproj_utf8 = fs_path_to_utf8(eproj_path);
    const std::string work_dir_utf8 = fs_path_to_utf8(project_root);

    emit("[构建] 启动移动原生编译器 openeasy-mobilec: " + mobilec);
    emit(std::string("[构建] 移动原生目标: ") + target_label);
    emit("[构建] 工程清单: " + eproj_utf8);

    auto run_mobilec_step = [&](const char* step_label, const std::vector<std::string>& args) -> bool {
        int32_t exit_code = -1;
        std::string last_line;
        const bool launched = ec::platform::run_process_capture(
            mobilec, args, work_dir_utf8,
            [&](const std::string& line) {
                if (!trim_ascii_ws(line).empty()) last_line = line;
                emit(line);
            },
            exit_code);
        res.exit_code = exit_code;
        if (!launched) {
            res.summary = "无法启动移动原生编译器 openeasy-mobilec：" + mobilec;
            emit("[错误] " + res.summary);
            BuildDiagnostic d;
            d.kind = 0;
            d.code = "MOB-LAUNCH";
            d.message = res.summary;
            d.project = proj_name;
            d.file = eproj_utf8;
            res.diagnostics.push_back(std::move(d));
            return false;
        }
        if (exit_code != 0) {
            res.summary = std::string("移动原生") + step_label + "失败（退出码 " + std::to_string(exit_code) + "）";
            emit("[错误] " + res.summary);
            BuildDiagnostic d;
            d.kind = 0;
            d.code = "MOB";
            d.message = last_line.empty() ? res.summary : last_line;
            d.project = proj_name;
            d.file = eproj_utf8;
            res.diagnostics.push_back(std::move(d));
            return false;
        }
        return true;
    };

    // 4) Run `openeasy-mobilec check` then `openeasy-mobilec compile`
    const std::vector<std::string> check_args = {
        "check", eproj_utf8, "--target", target_flag
    };
    if (!run_mobilec_step("静态检查", check_args)) {
        cleanup_stage();
        return res;
    }

    const std::vector<std::string> compile_args = {
        "compile", eproj_utf8, "--target", target_flag,
        "--out-android", fs_path_to_utf8(out_android),
        "--out-harmony", fs_path_to_utf8(out_harmony)
    };
    if (!run_mobilec_step("编译", compile_args)) {
        cleanup_stage();
        return res;
    }

    ec.clear();
    if (!fs::is_regular_file(expected_out, ec) || ec) {
        res.summary = "openeasy-mobilec 返回 0 但未生成目标文件：" + fs_path_to_utf8(expected_out);
        emit("[错误] " + res.summary);
        cleanup_stage();
        return res;
    }

    // If output was written outside the temporary stage dir, clean up stage_dir now;
    // otherwise retain stage_dir so output_path_utf8 remains readable on disk.
    if (staged_temp && !req.output_path_utf8.empty()) {
        ec.clear();
        const fs::path norm_stage = fs::weakly_canonical(stage_dir, ec);
        const fs::path norm_out = fs::weakly_canonical(expected_out, ec);
        const std::string stage_s = fs_path_to_utf8(norm_stage);
        const std::string out_s = fs_path_to_utf8(norm_out);
        if (!stage_s.empty() && !out_s.starts_with(stage_s)) {
            cleanup_stage();
        } else {
            res.stage_dir_utf8 = fs_path_to_utf8(stage_dir);
        }
    } else if (staged_temp) {
        res.stage_dir_utf8 = fs_path_to_utf8(stage_dir);
    }

    res.ok = true;
    res.exit_code = 0;
    res.output_path_utf8 = fs_path_to_utf8(expected_out);
    res.summary = is_harmony
        ? ("鸿蒙原生编译成功 (实验性)：" + res.output_path_utf8)
        : ("安卓原生编译成功 (实验性)：" + res.output_path_utf8);
    emit("[构建] " + res.summary);
    return res;
}

} // namespace build_service_detail

AndroidBuildSession::~AndroidBuildSession() {
    if (!active()) return;
    request_stop();
    task_.wait();
    std::error_code ignored;
    fs::remove(utf8_to_fs_path(stop_file_), ignored);
}

bool AndroidBuildSession::start(const IdeProjectDoc& doc, BuildRequest req, std::string& error) {
    if (active()) {
        error = "Android 任务正在运行。";
        return false;
    }
    std::error_code ec;
    const auto temp = fs::temp_directory_path(ec);
    if (ec) {
        error = "无法获取 Android 构建临时目录。";
        return false;
    }
    stopping_ = false;
    stop_file_ = fs_path_to_utf8(temp / ("easy-android-" + make_unique_token() + ".stop"));
    req.android_stop_file = stop_file_;
    task_ = std::async(std::launch::async, [this, doc, req = std::move(req)] {
        return run_easycl_build(doc, req, [this](const std::string& line) {
            std::lock_guard lock(mutex_);
            if (pending_.size() >= 1024) pending_.pop_front();
            pending_.push_back(line);
        });
    });
    return true;
}

bool AndroidBuildSession::request_stop() {
    if (!active() || stopping_) return stopping_;
    std::ofstream signal(utf8_to_fs_path(stop_file_), std::ios::binary);
    stopping_ = signal.good();
    return stopping_;
}

bool AndroidBuildSession::poll(std::deque<std::string>& lines, BuildResult& result) {
    if (!active()) return false;
    const bool done = task_.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    {
        std::lock_guard lock(mutex_);
        pending_.swap(lines);
    }
    if (!done) return false;
    result = task_.get();
    std::error_code ignored;
    fs::remove(utf8_to_fs_path(stop_file_), ignored);
    return true;
}

IdeRunSession::~IdeRunSession() {
    (void)stop();
}

void IdeRunSession::cleanup_stage_dir() {
    if (temp_stage_dir_.empty()) return;
    const auto stage = utf8_to_fs_path(temp_stage_dir_);
    std::error_code ec;
    fs::remove_all(stage, ec);
#ifdef _WIN32
    // wsl.exe 退出时，Linux 可能还在释放对临时 ELF 的映射。
    for (int i = 0; i < 10 && (ec == std::errc::permission_denied ||
             ec == std::errc::device_or_resource_busy || ec == std::errc::directory_not_empty); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        fs::remove_all(stage, ec);
    }
#endif
    temp_stage_dir_.clear();
}

bool IdeRunSession::start(const std::string& exe_utf8,
                          const std::string& cwd_utf8,
                          bool new_console,
                          const std::string& temp_dir_to_cleanup,
                          std::string& out_error,
                          const std::vector<std::string>& args_utf8) {
    (void)stop();
    if (exe_utf8.empty()) {
        out_error = "运行目标路径为空";
        return false;
    }
    std::vector<const char*> argv_ptrs;
    if (!args_utf8.empty()) {
        argv_ptrs.reserve(args_utf8.size() + 1u);
        for (const auto& arg : args_utf8) {
            argv_ptrs.push_back(arg.c_str());
        }
        argv_ptrs.push_back(nullptr);
    }
    ec_proc* p = ec_process_spawn(exe_utf8.c_str(),
                                  argv_ptrs.empty() ? nullptr : argv_ptrs.data(),
                                  cwd_utf8.empty() ? nullptr : cwd_utf8.c_str(),
                                  new_console ? 1 : 0);
    if (!p) {
        out_error = "无法启动目标进程：" + exe_utf8;
        return false;
    }
    proc_ = p;
    exe_utf8_ = exe_utf8;
    temp_stage_dir_ = temp_dir_to_cleanup;
    return true;
}

bool IdeRunSession::is_alive() const {
    return proc_ && ec_process_is_alive(proc_) != 0;
}

bool IdeRunSession::stop() {
    bool stopped = false;
    if (proc_) {
        if (ec_process_is_alive(proc_)) {
            ec_process_terminate(proc_);
            stopped = true;
        }
        ec_process_close(proc_);
        proc_ = nullptr;
    }
    exe_utf8_.clear();
    cleanup_stage_dir();
    return stopped;
}

} // namespace easycore_ide::core
