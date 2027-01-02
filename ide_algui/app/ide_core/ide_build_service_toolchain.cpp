#include "ide_build_service_internal.hpp"

#include "../platform/ec_platform_cpp.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <random>

namespace easycore_ide::core {

namespace {

namespace fs = std::filesystem;

const char* build_mode_key(BuildMode mode) noexcept {
    switch (mode) {
        case BuildMode::Static:  return "static";
        case BuildMode::Debug:   return "debug";
        case BuildMode::Package: return "package";
        default:                 return "dynamic";
    }
}

fs::path find_ide_portable_root() {
    std::error_code ec;
    const std::string exe_dir_str = ec::platform::executable_dir();
    if (exe_dir_str.empty()) return {};
    const fs::path exe_dir = utf8_to_fs_path(exe_dir_str);
    for (const fs::path& dir : {exe_dir, exe_dir.has_parent_path() ? exe_dir.parent_path() : fs::path{}}) {
        if (!dir.empty() && fs::exists(dir / "portable", ec) && !ec)
            return fs::weakly_canonical(dir, ec);
    }
    return {};
}

std::string strip_matching_quotes(std::string s) {
    s = build_service_detail::trim_ascii_copy(s);
    if (s.size() >= 2 &&
        ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

std::string format_byte_size_label(uint64_t bytes) {
    // 千分位逗号 + 易读单位
    const std::string digits = std::to_string(bytes);
    std::string grouped;
    grouped.reserve(digits.size() + digits.size() / 3);
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && ((digits.size() - i) % 3 == 0)) grouped.push_back(',');
        grouped.push_back(digits[i]);
    }
    char buf[64]{};
    if (bytes >= 1024ull * 1024ull) {
        std::snprintf(buf, sizeof(buf), "%s 字节 (%.2f MB)", grouped.c_str(),
                      static_cast<double>(bytes) / (1024.0 * 1024.0));
        return buf;
    }
    if (bytes >= 1024ull) {
        std::snprintf(buf, sizeof(buf), "%s 字节 (%.1f KB)", grouped.c_str(),
                      static_cast<double>(bytes) / 1024.0);
        return buf;
    }
    return grouped + " 字节";
}

bool try_parse_hash_algos(std::string_view token, bool& want_md5, bool& want_sha256) {
    if (token.empty()) return false;
    bool md5 = false;
    bool sha256 = false;
    size_t pos = 0;
    size_t count = 0;
    while (pos <= token.size()) {
        size_t sep = token.find_first_of(",+|/", pos);
        if (sep == std::string_view::npos) sep = token.size();
        const std::string part = build_service_detail::ascii_lower_copy(
            build_service_detail::trim_ascii_copy(token.substr(pos, sep - pos)));
        if (part.empty()) {
            if (sep == token.size()) break;
            return false;
        }
        ++count;
        if (part == "md5") {
            md5 = true;
        } else if (part == "sha256" || part == "sha-256" || part == "sha_256") {
            sha256 = true;
        } else if (part == "all") {
            md5 = true;
            sha256 = true;
        } else {
            return false;
        }
        if (sep == token.size()) break;
        pos = sep + 1;
    }
    if (count == 0 || (!md5 && !sha256)) return false;
    want_md5 = md5;
    want_sha256 = sha256;
    return true;
}

bool run_builtin_hash_action(std::string_view arg_tail,
                             const BuildActionContext& ctx,
                             const std::function<void(const std::string&)>& emit,
                             std::string& out_err) {
    bool want_md5 = true;
    bool want_sha256 = true;
    std::string target_file = ctx.target_path;

    const std::string trimmed = build_service_detail::trim_ascii_copy(arg_tail);
    if (!trimmed.empty()) {
        // 如果首词未加引号且符合算法规格（md5 / sha256 / md5,sha256 / all），则将其作为算法表，剩余部分为文件路径
        if (trimmed.front() != '"' && trimmed.front() != '\'') {
            size_t sp = 0;
            while (sp < trimmed.size() && !std::isspace(static_cast<unsigned char>(trimmed[sp]))) ++sp;
            const std::string first_tok = trimmed.substr(0, sp);
            bool parsed_md5 = false;
            bool parsed_sha256 = false;
            if (try_parse_hash_algos(first_tok, parsed_md5, parsed_sha256)) {
                want_md5 = parsed_md5;
                want_sha256 = parsed_sha256;
                const std::string rest = strip_matching_quotes(trimmed.substr(sp));
                if (!rest.empty()) target_file = rest;
            } else {
                target_file = strip_matching_quotes(trimmed);
            }
        } else {
            target_file = strip_matching_quotes(trimmed);
        }
    }

    if (target_file.empty()) {
        out_err = "内置 @hash 缺少目标文件路径";
        return false;
    }

    std::error_code ec;
    const fs::path fp = utf8_to_fs_path(target_file);
    if (!fs::is_regular_file(fp, ec) || ec) {
        out_err = "内置 @hash 目标文件不存在：" + target_file;
        return false;
    }
    const uint64_t fsize = fs::file_size(fp, ec);
    const std::string size_text = ec ? std::string("大小未知") : format_byte_size_label(fsize);

    std::string md5_val;
    std::string sha256_val;
    if (want_md5) {
        md5_val = ec::platform::md5_file_hex(target_file);
        if (md5_val.empty()) {
            out_err = "内置 @hash 读取文件计算 MD5 失败：" + target_file;
            return false;
        }
    }
    if (want_sha256) {
        sha256_val = ec::platform::sha256_file_hex(target_file);
        if (sha256_val.empty()) {
            out_err = "内置 @hash 读取文件计算 SHA-256 失败：" + target_file;
            return false;
        }
    }

    if (emit) {
        emit("[哈希校验] 文件   : " + target_file + " (" + size_text + ")");
        if (want_md5)    emit("[哈希校验] MD5    : " + md5_val);
        if (want_sha256) emit("[哈希校验] SHA-256: " + sha256_val);
    }
    return true;
}

} // namespace

namespace build_service_detail {

std::string make_unique_token() {
    std::random_device rd;
    std::mt19937_64 gen((static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()));
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%08llx%08llx",
                  static_cast<unsigned long long>(gen() & 0xFFFFFFFFull),
                  static_cast<unsigned long long>(gen() & 0xFFFFFFFFull));
    return buf;
}

std::string trim_ascii_ws(std::string_view sv) {
    size_t b = 0, e = sv.size();
    while (b < e && (sv[b] == ' ' || sv[b] == '\t' || sv[b] == '\r' || sv[b] == '\n')) ++b;
    while (e > b && (sv[e - 1] == ' ' || sv[e - 1] == '\t' || sv[e - 1] == '\r' || sv[e - 1] == '\n')) --e;
    return std::string(sv.substr(b, e - b));
}

std::string trim_ascii_copy(std::string_view sv) {
    size_t b = 0, e = sv.size();
    while (b < e && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

std::string ascii_lower_copy(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

std::string default_output_extension(eobjparse::sections::CompileTarget target) {
    using CT = eobjparse::sections::CompileTarget;
    switch (target) {
        case CT::WindowsDll:       return ".dll";
        case CT::WindowsModule:
        case CT::LinuxModule:      return ".ec";
        case CT::LinuxConsole:     return "";
        case CT::AndroidNativeApp: return ".kt";
        case CT::HarmonyNativeApp: return ".ets";
        default:                   return ".exe";
    }
}

std::string sanitize_output_stem(std::string_view raw) {
    std::string out = trim_ascii_ws(raw);
    for (char& ch : out) {
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' ||
            ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            ch = '_';
        }
    }
    while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
    if (out.empty() || out == "." || out == "..") return "program";
    return out;
}

BuildActionContext make_build_action_context(const IdeProjectDoc& doc,
                                             const fs::path& target_path,
                                             const fs::path& companion_ec_path,
                                             BuildMode mode,
                                             BuildArch arch,
                                             bool want_linux_x64) {
    BuildActionContext ctx;
    ctx.target_path = fs_path_to_utf8(target_path);
    ctx.target_dir = target_path.has_parent_path() ? fs_path_to_utf8(target_path.parent_path()) : std::string{};
    ctx.target_name = fs_path_to_utf8(target_path.stem());
    ctx.target_file_name = fs_path_to_utf8(target_path.filename());
    ctx.target_ext = fs_path_to_utf8(target_path.extension());
    ctx.project_path = doc.path_utf8;
    if (!doc.path_utf8.empty()) {
        const fs::path pp = utf8_to_fs_path(doc.path_utf8);
        if (pp.has_parent_path()) ctx.project_dir = fs_path_to_utf8(pp.parent_path());
    }
    ctx.project_name = doc.raw.userInfo.programName;
    if (ctx.project_name.empty()) ctx.project_name = ctx.target_name;
    ctx.arch = want_linux_x64 ? "linux-x64" : build_arch_key(arch);
    ctx.mode = build_mode_key(mode);
    if (!companion_ec_path.empty()) {
        ctx.companion_ec_path = fs_path_to_utf8(companion_ec_path);
    }
    return ctx;
}

} // namespace build_service_detail

using namespace build_service_detail;

std::string resolve_easycl_path() {
    std::error_code ec;
#ifdef _WIN32
    constexpr const char* kExeName = "easycl.exe";
#else
    constexpr const char* kExeName = "easycl";
#endif

    // 0) 便携模式严格锁死在当前便携目录，屏蔽宿主机环境变量
    if (const fs::path portable = find_ide_portable_root(); !portable.empty()) {
        for (const fs::path& c : {portable / "easycl" / kExeName, portable / kExeName}) {
            if (fs::is_regular_file(c, ec) && !ec)
                return fs_path_to_utf8(fs::weakly_canonical(c, ec));
        }
        return {};
    }

    // 1) 显式编译器路径覆盖：OPENEASY_COMPILER > EASYCL_PATH > EASYCORE_COMPILER
    for (const char* env_var : {"OPENEASY_COMPILER", "EASYCL_PATH", "EASYCORE_COMPILER"}) {
        const std::string env_path = ec::platform::env_get(env_var);
        if (env_path.empty()) continue;
        const fs::path p = utf8_to_fs_path(env_path);
        if (fs::is_regular_file(p, ec) && !ec) return env_path;
        if (fs::is_regular_file(p / kExeName, ec) && !ec)
            return fs_path_to_utf8(fs::weakly_canonical(p / kExeName, ec));
    }

    // 2) 当前 IDE 同目录随附 easycl（优先于历史环境目录，防多安装串台）
    const std::string exe_dir_str = ec::platform::executable_dir();
    if (!exe_dir_str.empty()) {
        const fs::path exe_dir = utf8_to_fs_path(exe_dir_str);
        const std::vector<fs::path> candidates = {
            exe_dir / "easycl" / kExeName,
            exe_dir / kExeName,
            exe_dir.parent_path().parent_path() / "bin" / "easycl" / kExeName,
            exe_dir.parent_path().parent_path() / "easycl" / "build-x86" / kExeName,
            exe_dir.parent_path().parent_path() / "easycl" / "build" / kExeName,
        };
        for (const auto& c : candidates) {
            if (fs::is_regular_file(c, ec) && !ec) {
                return fs_path_to_utf8(fs::weakly_canonical(c, ec));
            }
        }
    }

    // 3) 根目录环境变量后备方案：OPENEASY_HOME > EASYCORE_HOME
    for (const char* env_var : {"OPENEASY_HOME", "EASYCORE_HOME"}) {
        const std::string env_home = ec::platform::env_get(env_var);
        if (env_home.empty()) continue;
        const fs::path home = utf8_to_fs_path(env_home);
        for (const fs::path& c : {home / "easycl" / kExeName, home / kExeName}) {
            if (fs::is_regular_file(c, ec) && !ec)
                return fs_path_to_utf8(fs::weakly_canonical(c, ec));
        }
    }
    return {};
}

std::string resolve_toolchain_root(const std::string& easycl_path_utf8) {
    std::error_code ec;
    // 0) 便携模式严格锁定在便携目录
    if (const fs::path portable = find_ide_portable_root(); !portable.empty())
        return fs_path_to_utf8(portable);

    auto has_toolchain_layout = [&](const fs::path& dir) -> bool {
        if (dir.empty() || !fs::is_directory(dir, ec)) return false;
        return fs::is_directory(dir / "libs", ec) ||
               fs::is_directory(dir / "sysroot", ec) ||
               fs::is_directory(dir / "lib", ec) ||
               fs::is_directory(dir / "static_lib", ec);
    };

    // 1) 优先使用当前 easycl / EasyLens 随附目录（防旧版 EASY_TOOLCHAIN_ROOT 劫持）
    std::vector<fs::path> candidates;
    if (!easycl_path_utf8.empty()) {
        const fs::path ep = utf8_to_fs_path(easycl_path_utf8);
        candidates.push_back(ep.parent_path().parent_path());
        candidates.push_back(ep.parent_path());
    }
    const std::string exe_dir_str = ec::platform::executable_dir();
    if (!exe_dir_str.empty()) {
        const fs::path exe_dir = utf8_to_fs_path(exe_dir_str);
        candidates.push_back(exe_dir);
        candidates.push_back(exe_dir.parent_path().parent_path() / "bin");
    }

    for (const auto& dir : candidates) {
        if (has_toolchain_layout(dir)) {
            return fs_path_to_utf8(fs::weakly_canonical(dir, ec));
        }
    }

    // 2) 环境变量后备查找（须通过有效工具链目录校验）：OPENEASY_HOME > EASY_TOOLCHAIN_ROOT > EASYCORE_HOME
    for (const char* env_var : {"OPENEASY_HOME", "EASY_TOOLCHAIN_ROOT", "EASYCORE_HOME"}) {
        const std::string env_root = ec::platform::env_get(env_var);
        if (env_root.empty()) continue;
        const fs::path dir = utf8_to_fs_path(env_root);
        if (has_toolchain_layout(dir))
            return fs_path_to_utf8(fs::weakly_canonical(dir, ec));
    }
    return {};
}

std::string default_build_output_path(const IdeProjectDoc& doc,
                                      BuildMode mode,
                                      BuildArch arch,
                                      const std::string& default_output_dir_utf8) {
    const auto proj_target = doc.raw.systemInfo.target;
    if (eobjparse::sections::IsMobileNativeTarget(proj_target)) {
        fs::path base_dir;
        if (!default_output_dir_utf8.empty()) {
            base_dir = utf8_to_fs_path(default_output_dir_utf8);
            if (base_dir.is_relative() && !doc.path_utf8.empty()) {
                const fs::path origin = utf8_to_fs_path(doc.path_utf8);
                if (origin.has_parent_path()) base_dir = origin.parent_path() / base_dir;
            }
        } else if (!doc.path_utf8.empty()) {
            base_dir = utf8_to_fs_path(doc.path_utf8).parent_path();
        } else {
            std::error_code ec;
            base_dir = fs::temp_directory_path(ec) / "easy_ide_algui_out";
        }
        const bool is_harmony = (proj_target == eobjparse::sections::CompileTarget::HarmonyNativeApp);
        return fs_path_to_utf8(base_dir / "out" / (is_harmony ? "harmony" : "android") /
                               (is_harmony ? "GeneratedMobileApp.ets" : "GeneratedMobileApp.kt"));
    }
    const bool is_package = (mode == BuildMode::Package);
    const bool is_module =
        proj_target == eobjparse::sections::CompileTarget::WindowsModule ||
        proj_target == eobjparse::sections::CompileTarget::LinuxModule;
    const bool effective_ec_module = is_module && !is_package;
    const bool is_linux_console =
        proj_target == eobjparse::sections::CompileTarget::LinuxConsole;
    const bool is_linux_project =
        is_linux_console || proj_target == eobjparse::sections::CompileTarget::LinuxModule;
    const bool want_linux_x64 =
        !effective_ec_module && ((is_package ? is_linux_project : is_linux_console) || arch == BuildArch::LinuxX64);

    std::string ext;
    if (is_android_arch(arch)) {
        ext = ".apk";
    } else if (is_package) {
        ext = ".epk";
    } else if (want_linux_x64) {
        ext.clear();
    } else if (mode == BuildMode::Debug) {
        ext = ".exe";
    } else {
        ext = default_output_extension(proj_target);
    }

    std::string stem;
    if (!doc.path_utf8.empty()) {
        const fs::path p = utf8_to_fs_path(doc.path_utf8);
        const std::string ext_low = ascii_lower_copy(fs_path_to_utf8(p.extension()));
        if (ext_low == ".eproj" || ext_low == ".e") {
            stem = fs_path_to_utf8(p.stem());
        } else if (doc.project_format == ProjectFormat::EzDir) {
            fs::path dir = p;
            if (!dir.empty() && dir.filename().empty()) dir = dir.parent_path();
            stem = fs_path_to_utf8(dir.filename());
        } else {
            stem = fs_path_to_utf8(p.stem());
        }
    }
    if (stem.empty()) {
        stem = sanitize_output_stem(doc.raw.userInfo.programName);
    }

    const bool need_win64_subdir =
        !effective_ec_module && !want_linux_x64 &&
        (mode == BuildMode::Dynamic || mode == BuildMode::Package) &&
        arch == BuildArch::X64;

    fs::path base_dir;
    if (!default_output_dir_utf8.empty()) {
        base_dir = utf8_to_fs_path(default_output_dir_utf8);
        if (base_dir.is_relative() && !doc.path_utf8.empty()) {
            const fs::path origin = utf8_to_fs_path(doc.path_utf8);
            if (origin.has_parent_path()) base_dir = origin.parent_path() / base_dir;
        }
    } else if (!doc.path_utf8.empty()) {
        base_dir = utf8_to_fs_path(doc.path_utf8).parent_path();
    } else {
        std::error_code ec;
        base_dir = fs::temp_directory_path(ec) / "easy_ide_algui_out";
    }

    if (is_android_arch(arch)) {
        base_dir /= build_arch_key(arch);
    } else if (need_win64_subdir) {
        base_dir /= "win64";
    }
    return fs_path_to_utf8(base_dir / utf8_to_fs_path(stem + ext));
}

std::vector<std::string> build_easycl_compile_args(
    const std::string& snapshot_path_utf8,
    const std::string& source_origin_utf8,
    const std::string& staged_image_utf8,
    BuildMode mode,
    BuildArch arch,
    bool is_module,
    const std::string& toolchain_utf8,
    bool is_linux_target,
    const BuildCompilerOptions* compiler_opts,
    const std::string& password_utf8,
    const std::vector<std::pair<std::string, std::string>>& module_passwords) {
    std::vector<std::string> args;
    args.push_back("compile");
    args.push_back(snapshot_path_utf8);
    if (!source_origin_utf8.empty()) {
        args.push_back("--source-origin");
        args.push_back(source_origin_utf8);
    }
    args.push_back("-o");
    args.push_back(staged_image_utf8);
    const bool is_package = (mode == BuildMode::Package);
    const bool effective_ec_module = is_module && !is_package;
    const bool want_linux_x64 = !effective_ec_module && (is_linux_target || arch == BuildArch::LinuxX64);
    if (is_android_arch(arch)) {
        if (is_module || is_package || mode == BuildMode::Debug || is_linux_target) return {};
        args.push_back("--static");
        args.push_back(std::string("--") + build_arch_key(arch));
    } else if (want_linux_x64) {
        args.push_back("--static");
        args.push_back("--linux-x64");
        if (mode == BuildMode::Debug) args.push_back("--source-debug");
    } else if (mode == BuildMode::Debug) {
        args.push_back("--debug");
        if (arch == BuildArch::X64) {
            args.push_back("--x64");
        }
    } else if (!effective_ec_module && (mode == BuildMode::Static || arch == BuildArch::X64)) {
        if (mode == BuildMode::Static) args.push_back("--static");
        if (arch == BuildArch::X64) {
            args.push_back("--x64");
        }
    }
    // 无论编译 EXE/DLL 还是 .ec 易模块，均透传 --toolchain 锁定当前安装目录的支持库
    if (!toolchain_utf8.empty()) {
        args.push_back("--toolchain");
        args.push_back(toolchain_utf8);
    }
    if (compiler_opts != nullptr) {
        args.push_back("--entry-preference");
        args.push_back(compiler_opts->entry_preference == 2u ? "2" : "1");
        args.push_back(compiler_opts->fast_array_access ? "--no-bounds-check" : "--bounds-check");
        args.push_back(compiler_opts->dll_stack_check ? "--dll-stack-check" : "--no-dll-stack-check");
        args.push_back(compiler_opts->check_byref ? "--check-byref" : "--no-check-byref");
        args.push_back(compiler_opts->check_dead_loop ? "--check-dead-loop" : "--no-check-dead-loop");
        args.push_back("--noise-level");
        args.push_back(std::to_string(std::min<uint32_t>(10u, compiler_opts->noise_level)));
        if (!effective_ec_module && !want_linux_x64 && !is_android_arch(arch)) {
            if (compiler_opts->manifest_mode == 1) {
                args.push_back("--no-manifest");
            } else if (compiler_opts->manifest_mode == 2 && !compiler_opts->custom_manifest_path.empty()) {
                args.push_back("--manifest");
                args.push_back(compiler_opts->custom_manifest_path);
            }
        }
    }
    if (!password_utf8.empty()) {
        args.push_back("--password");
        args.push_back(password_utf8);
    }
    for (const auto& [mod_key, mod_pw] : module_passwords) {
        if (mod_key.empty() || mod_pw.empty()) continue;
        args.push_back("--module-password");
        args.push_back(mod_key + "=" + mod_pw);
    }
    return args;
}

std::string expand_build_action_macros(std::string_view command_template,
                                       const BuildActionContext& ctx) {
    std::string out;
    out.reserve(command_template.size() + 64u);
    size_t i = 0;
    while (i < command_template.size()) {
        if (command_template[i] == '$' && i + 2 < command_template.size() && command_template[i + 1] == '(') {
            const size_t close = command_template.find(')', i + 2);
            if (close != std::string_view::npos) {
                const std::string key = ascii_lower_copy(
                    trim_ascii_copy(command_template.substr(i + 2, close - (i + 2))));
                const std::string* val = nullptr;
                if (key == "targetpath")          val = &ctx.target_path;
                else if (key == "targetdir")      val = &ctx.target_dir;
                else if (key == "targetname")     val = &ctx.target_name;
                else if (key == "targetfilename") val = &ctx.target_file_name;
                else if (key == "targetext")      val = &ctx.target_ext;
                else if (key == "projectpath")    val = &ctx.project_path;
                else if (key == "projectdir")     val = &ctx.project_dir;
                else if (key == "projectname")    val = &ctx.project_name;
                else if (key == "arch")           val = &ctx.arch;
                else if (key == "mode")           val = &ctx.mode;
                else if (key == "companionecpath") val = &ctx.companion_ec_path;
                if (val) {
                    out += *val;
                    i = close + 1;
                    continue;
                }
            }
        }
        out.push_back(command_template[i]);
        ++i;
    }
    return out;
}

bool build_action_ignores_failure(const IdeBuildAction& action) noexcept {
    if (action.ignore_failure) return true;
    size_t b = 0;
    while (b < action.command.size() && std::isspace(static_cast<unsigned char>(action.command[b]))) ++b;
    return b < action.command.size() && action.command[b] == '-';
}

bool run_build_action_list(const std::vector<IdeBuildAction>& actions,
                           bool is_post_build,
                           const BuildActionContext& ctx,
                           const std::function<void(const std::string&)>& on_log_line,
                           std::string& out_error_summary) {
    out_error_summary.clear();
    const char* stage_tag = is_post_build ? "[编译后]" : "[编译前]";
    const char* stage_name = is_post_build ? "编译后动作" : "编译前动作";

    // 先筛选出启用且非空的有效动作，以便输出清晰的 [k/N] 顺序编号
    std::vector<const IdeBuildAction*> active;
    active.reserve(actions.size());
    for (const auto& act : actions) {
        if (!act.enabled) continue;
        if (trim_ascii_copy(act.command).empty()) continue;
        active.push_back(&act);
    }
    if (active.empty()) return true;

    auto emit = [&](const std::string& line) {
        if (on_log_line) on_log_line(line);
    };

    // 决定工作目录：编译后优先产物目录，编译前优先源码目录
    auto pick_cwd = [&]() -> std::string {
        std::error_code ec;
        const std::string& first = is_post_build ? ctx.target_dir : ctx.project_dir;
        const std::string& second = is_post_build ? ctx.project_dir : ctx.target_dir;
        if (!first.empty() && fs::is_directory(utf8_to_fs_path(first), ec) && !ec) return first;
        ec.clear();
        if (!second.empty() && fs::is_directory(utf8_to_fs_path(second), ec) && !ec) return second;
        return {};
    };
    const std::string cwd = pick_cwd();

    for (size_t idx = 0; idx < active.size(); ++idx) {
        const IdeBuildAction& act = *active[idx];
        std::string raw_cmd = trim_ascii_copy(act.command);
        bool ignore_fail = act.ignore_failure;
        if (!raw_cmd.empty() && raw_cmd.front() == '-') {
            ignore_fail = true;
            raw_cmd = trim_ascii_copy(std::string_view(raw_cmd).substr(1));
        }
        if (raw_cmd.empty()) continue;

        const std::string expanded = expand_build_action_macros(raw_cmd, ctx);
        const std::string display_name = trim_ascii_copy(act.name);
        const std::string step_prefix = std::string(stage_tag) + " [" + std::to_string(idx + 1) + "/" +
                                        std::to_string(active.size()) + "] ";
        if (!display_name.empty()) {
            emit(step_prefix + display_name + ": " + expanded);
        } else {
            emit(step_prefix + "执行: " + expanded);
        }

        // 检查内置 @hash 动作（不区分大小写）
        const std::string low_head = ascii_lower_copy(
            expanded.size() >= 5 ? expanded.substr(0, 5) : expanded);
        const bool is_builtin_hash =
            (low_head == "@hash") &&
            (expanded.size() == 5 || std::isspace(static_cast<unsigned char>(expanded[5])));

        if (is_builtin_hash) {
            std::string hash_err;
            const std::string_view tail =
                expanded.size() > 5 ? std::string_view(expanded).substr(5) : std::string_view{};
            if (!run_builtin_hash_action(tail, ctx, emit, hash_err)) {
                if (ignore_fail) {
                    emit("[警告] " + std::string(stage_name) + "未完成（已按忽略规则继续）：" + hash_err);
                    continue;
                }
                out_error_summary = std::string(stage_name) + "失败：" + hash_err;
                emit("[错误] " + out_error_summary);
                return false;
            }
            continue;
        }

        // 外部 Shell 命令
        int32_t exit_code = -1;
        const bool launched = ec::platform::run_shell_capture(
            expanded, cwd,
            [&](const std::string& line) { emit("  " + line); },
            exit_code);
        if (!launched) {
            const std::string msg = "无法启动命令解释器执行：" + expanded;
            if (ignore_fail) {
                emit("[警告] " + std::string(stage_name) + "未启动（已按忽略规则继续）：" + msg);
                continue;
            }
            out_error_summary = std::string(stage_name) + "失败：" + msg;
            emit("[错误] " + out_error_summary);
            return false;
        }
        if (exit_code != 0) {
            const std::string label = display_name.empty() ? expanded : display_name;
            const std::string msg = label + " 返回退出码 " + std::to_string(exit_code);
            if (ignore_fail) {
                emit("[警告] " + std::string(stage_name) + " " + msg + "（已按忽略规则继续）");
                continue;
            }
            out_error_summary = std::string(stage_name) + "失败（退出码 " + std::to_string(exit_code) + "）：" + label;
            emit("[错误] " + out_error_summary);
            return false;
        }
    }

    return true;
}

} // namespace easycore_ide::core
