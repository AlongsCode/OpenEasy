#include "ide_core/ide_git_service_internal.hpp"

#include "ide_core/ide_project_store.hpp"
#include "platform/ec_platform_cpp.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace easycore_ide::core {

namespace fs = std::filesystem;

namespace {

std::string lower_ascii_copy(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

std::string base64_encode_str(std::string_view in) {
    static constexpr char kTbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((in.size() + 2) / 3) * 4);
    size_t i = 0;
    while (i + 3 <= in.size()) {
        const uint32_t v = (static_cast<uint32_t>(static_cast<unsigned char>(in[i])) << 16) |
                           (static_cast<uint32_t>(static_cast<unsigned char>(in[i + 1])) << 8) |
                           static_cast<uint32_t>(static_cast<unsigned char>(in[i + 2]));
        out.push_back(kTbl[(v >> 18) & 0x3Fu]);
        out.push_back(kTbl[(v >> 12) & 0x3Fu]);
        out.push_back(kTbl[(v >> 6) & 0x3Fu]);
        out.push_back(kTbl[v & 0x3Fu]);
        i += 3;
    }
    if (i < in.size()) {
        uint32_t v = static_cast<uint32_t>(static_cast<unsigned char>(in[i])) << 16;
        if (i + 1 < in.size()) v |= static_cast<uint32_t>(static_cast<unsigned char>(in[i + 1])) << 8;
        out.push_back(kTbl[(v >> 18) & 0x3Fu]);
        out.push_back(kTbl[(v >> 12) & 0x3Fu]);
        out.push_back(i + 1 < in.size() ? kTbl[(v >> 6) & 0x3Fu] : '=');
        out.push_back('=');
    }
    return out;
}

std::string sanitize_git_output_line(std::string line) {
    // 绝不在日志/错误中暴露 Basic/Bearer 令牌
    const std::string low = lower_ascii_copy(line);
    if (low.find("authorization:") != std::string::npos ||
        low.find("extraheader") != std::string::npos) {
        return "[已隐藏认证头信息]";
    }
    return line;
}

void prepend_common_git_flags(std::vector<std::string>& args, const GitAuthCredential& cred = {}) {
    std::vector<std::string> prefix;
    prefix.reserve(args.size() + 14);
    prefix.push_back("-c");
    prefix.push_back("core.quotepath=false");
    prefix.push_back("-c");
    prefix.push_back("i18n.logOutputEncoding=utf-8");
    prefix.push_back("-c");
    prefix.push_back("i18n.commitEncoding=utf-8");
    if (cred.valid()) {
        const std::string user = cred.username.empty() ? "x-access-token" : cred.username;
        const std::string b64 = base64_encode_str(user + ":" + cred.token);
        prefix.push_back("-c");
        prefix.push_back("credential.helper=");
        prefix.push_back("-c");
        prefix.push_back("core.askPass=");
        prefix.push_back("-c");
        prefix.push_back("http." + cred.host_prefix + ".extraHeader=Authorization: Basic " + b64);
    }
    prefix.insert(prefix.end(), args.begin(), args.end());
    args = std::move(prefix);
}

std::string join_lines(const std::vector<std::string>& lines) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) out.push_back('\n');
        out += lines[i];
    }
    return out;
}

} // namespace

namespace git_service_detail {

std::string trim_copy(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
        sv.remove_prefix(1);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
        sv.remove_suffix(1);
    return std::string(sv);
}

bool run_git_lines(const std::string& cwd,
                   std::vector<std::string> args,
                   std::vector<std::string>& out_lines,
                   int32_t& out_exit_code,
                   const GitAuthCredential& cred,
                   const std::function<void(const std::string&)>& on_line) {
    out_lines.clear();
    out_exit_code = -1;
    const std::string git_exe = resolve_git_executable();
    if (git_exe.empty()) return false;
    prepend_common_git_flags(args, cred);
    return ec::platform::run_process_capture(
        git_exe, args, cwd,
        [&](const std::string& ln) {
            std::string clean = sanitize_git_output_line(ln);
            if (on_line) on_line(clean);
            out_lines.push_back(std::move(clean));
        },
        out_exit_code);
}

bool run_git_raw_stdout(const std::string& cwd,
                        std::vector<std::string> args,
                        std::string& out_stdout,
                        std::string& out_stderr,
                        int32_t& out_exit_code) {
    out_stdout.clear();
    out_stderr.clear();
    out_exit_code = -1;
    const std::string git_exe = resolve_git_executable();
    if (git_exe.empty()) {
        out_stderr = "未检测到系统 Git";
        return false;
    }
    prepend_common_git_flags(args);

#ifdef _WIN32
    auto to_wide = [](std::string_view s) -> std::wstring {
        if (s.empty()) return {};
        const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        if (n <= 0) return {};
        std::wstring w(static_cast<size_t>(n), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
        return w;
    };
    auto quote_arg = [](const std::wstring& a) -> std::wstring {
        if (a.empty()) return L"\"\"";
        if (a.find_first_of(L" \t\n\v\"") == std::wstring::npos) return a;
        std::wstring out(1, L'"');
        size_t bs = 0;
        for (wchar_t ch : a) {
            if (ch == L'\\') {
                ++bs;
            } else if (ch == L'"') {
                out.append(bs * 2 + 1, L'\\');
                out.push_back(L'"');
                bs = 0;
            } else {
                out.append(bs, L'\\');
                bs = 0;
                out.push_back(ch);
            }
        }
        out.append(bs * 2, L'\\');
        out.push_back(L'"');
        return out;
    };

    const std::wstring wexe = to_wide(git_exe);
    std::wstring cmd = quote_arg(wexe);
    for (const auto& a : args) {
        cmd.push_back(L' ');
        cmd += quote_arg(to_wide(a));
    }
    const std::wstring wcwd = to_wide(cwd);

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE out_r = nullptr, out_w = nullptr;
    HANDLE err_r = nullptr, err_w = nullptr;
    if (!::CreatePipe(&out_r, &out_w, &sa, 0)) return false;
    if (!::CreatePipe(&err_r, &err_w, &sa, 0)) {
        ::CloseHandle(out_r);
        ::CloseHandle(out_w);
        return false;
    }
    ::SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
    ::SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = out_w;
    si.hStdError = err_w;
    si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi{};
    const BOOL ok = ::CreateProcessW(
        wexe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
        wcwd.empty() ? nullptr : wcwd.c_str(), &si, &pi);
    ::CloseHandle(out_w);
    ::CloseHandle(err_w);
    if (!ok) {
        ::CloseHandle(out_r);
        ::CloseHandle(err_r);
        out_stderr = "无法启动 git 进程";
        return false;
    }
    ::CloseHandle(pi.hThread);

    // 并发排空 stdout，同时最后排空 stderr（git show stderr 极短）
    char buf[8192];
    DWORD got = 0;
    while (::ReadFile(out_r, buf, sizeof(buf), &got, nullptr) && got > 0) {
        out_stdout.append(buf, got);
    }
    while (::ReadFile(err_r, buf, sizeof(buf), &got, nullptr) && got > 0) {
        out_stderr.append(buf, got);
    }
    ::WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    ::GetExitCodeProcess(pi.hProcess, &code);
    out_exit_code = static_cast<int32_t>(code);
    ::CloseHandle(pi.hProcess);
    ::CloseHandle(out_r);
    ::CloseHandle(err_r);
    return true;
#else
    std::vector<std::string> lines;
    const bool launched = run_git_lines(cwd, std::move(args), lines, out_exit_code);
    if (!launched) return false;
    out_stdout = join_lines(lines);
    if (!out_stdout.empty()) out_stdout.push_back('\n');
    return true;
#endif
}

bool is_safe_repo_rel_path(const std::string& repo_root, const std::string& rel_path, fs::path& out_abs) {
    if (repo_root.empty() || rel_path.empty()) return false;
    if (rel_path[0] == '/' || rel_path[0] == '\\') return false;
    if (rel_path.size() >= 2 && rel_path[1] == ':') return false;
    const fs::path root = utf8_to_fs_path(repo_root).lexically_normal();
    const fs::path cand = (root / utf8_to_fs_path(rel_path)).lexically_normal();
    const fs::path rel = cand.lexically_relative(root);
    if (rel.empty()) return false;
    for (const auto& part : rel) {
        if (part == "..") return false;
    }
    out_abs = cand;
    return true;
}

GitOpResult make_simple_git_result(bool launched,
                                   int32_t code,
                                   const std::vector<std::string>& lines,
                                   std::string_view ok_msg,
                                   std::string_view fail_prefix) {
    GitOpResult r;
    r.exit_code = code;
    r.output = join_lines(lines);
    if (!launched) {
        r.ok = false;
        r.error = "未检测到系统 Git，请先安装 Git for Windows 并确保 git.exe 可访问。";
        r.summary = r.error;
        return r;
    }
    r.ok = (code == 0);
    if (r.ok) {
        r.summary = std::string(ok_msg);
    } else {
        r.error = r.output.empty() ? std::string(fail_prefix) : (std::string(fail_prefix) + "：" + r.output);
        r.summary = r.error;
    }
    return r;
}

} // namespace git_service_detail

using namespace git_service_detail;

std::string GitFileStatus::badge() const {
    if (conflicted) return "U";
    if (untracked) return "?";
    if (staged && unstaged) {
        std::string b;
        b.push_back(staged_code);
        b.push_back(unstaged_code);
        return b;
    }
    if (staged) return std::string(1, staged_code);
    if (unstaged) return std::string(1, unstaged_code);
    return "M";
}

GitHostKind detect_git_host_from_url(std::string_view url) {
    const std::string low = lower_ascii_copy(trim_copy(url));
    if (low.find("github.com") != std::string::npos) return GitHostKind::GitHub;
    if (low.find("gitee.com") != std::string::npos) return GitHostKind::Gitee;
    return GitHostKind::Unknown;
}

std::string git_host_origin_prefix(GitHostKind kind) {
    switch (kind) {
        case GitHostKind::GitHub: return "https://github.com/";
        case GitHostKind::Gitee:  return "https://gitee.com/";
        default:                  return {};
    }
}

const char* git_host_display_name(GitHostKind kind) noexcept {
    switch (kind) {
        case GitHostKind::GitHub: return "GitHub";
        case GitHostKind::Gitee:  return "Gitee";
        default:                  return "Git 远程";
    }
}

std::string resolve_git_executable() {
    std::error_code ec;
    const std::string path_env = ec::platform::env_get("PATH");
#ifdef _WIN32
    constexpr char kSep = ';';
    const char* kExeName = "git.exe";
#else
    constexpr char kSep = ':';
    const char* kExeName = "git";
#endif
    size_t pos = 0;
    while (pos < path_env.size()) {
        const size_t sep = path_env.find(kSep, pos);
        const std::string_view dir_sv = (sep == std::string::npos)
            ? std::string_view(path_env).substr(pos)
            : std::string_view(path_env).substr(pos, sep - pos);
        std::string dir = trim_copy(dir_sv);
        if (dir.size() >= 2 && dir.front() == '"' && dir.back() == '"') {
            dir = dir.substr(1, dir.size() - 2);
        }
        if (!dir.empty()) {
            const fs::path cand = utf8_to_fs_path(dir) / kExeName;
            if (fs::is_regular_file(cand, ec) && !ec) {
                return fs_path_to_utf8(cand);
            }
        }
        if (sep == std::string::npos) break;
        pos = sep + 1;
    }

#ifdef _WIN32
    std::vector<fs::path> fallbacks;
    // 优先检测易镜环境配置按需安装的便携 MinGit（<安装目录>\tools\git\cmd\git.exe）
    const std::string exe_dir = ec::platform::executable_dir();
    if (!exe_dir.empty()) {
        const fs::path app_root = utf8_to_fs_path(exe_dir);
        fallbacks.push_back(app_root / L"tools" / L"git" / L"cmd" / L"git.exe");
        fallbacks.push_back(app_root / L"tools" / L"git" / L"mingw64" / L"bin" / L"git.exe");
    }
    fallbacks.push_back(L"C:\\Program Files\\Git\\cmd\\git.exe");
    fallbacks.push_back(L"C:\\Program Files\\Git\\bin\\git.exe");
    fallbacks.push_back(L"C:\\Program Files (x86)\\Git\\cmd\\git.exe");
    const std::string local_app = ec::platform::env_get("LOCALAPPDATA");
    if (!local_app.empty()) {
        fallbacks.push_back(utf8_to_fs_path(local_app) / L"Programs" / L"Git" / L"cmd" / L"git.exe");
    }
    for (const auto& p : fallbacks) {
        ec.clear();
        if (fs::is_regular_file(p, ec) && !ec) return fs_path_to_utf8(p);
    }
#else
    for (const char* p : {"/usr/bin/git", "/usr/local/bin/git"}) {
        ec.clear();
        if (fs::is_regular_file(p, ec) && !ec) return std::string(p);
    }
#endif
    return {};
}

bool probe_git_version(std::string& out_exe_utf8, std::string& out_version) {
    out_exe_utf8 = resolve_git_executable();
    out_version.clear();
    if (out_exe_utf8.empty()) return false;
    int32_t rc = -1;
    std::string line0;
    const bool ok = ec::platform::run_process_capture(
        out_exe_utf8, {"--version"}, {},
        [&](const std::string& ln) {
            if (line0.empty() && !trim_copy(ln).empty()) line0 = trim_copy(ln);
        },
        rc);
    if (!ok || rc != 0) return false;
    out_version = line0;
    return true;
}

std::string default_easylens_gitignore_content() {
    return
        "# EasyLens / OpenEasy 自动忽略构建、调试与本地工作区产物\n"
        "debug_out/\n"
        ".openeasy_backup/\n"
        ".easy/\n"
        "*.user.json\n"
        "*.eproj.user\n"
        "*.bak\n"
        "\n"
        "# 编译输出与调试符号\n"
        "*.exe\n"
        "*.dll\n"
        "*.epk\n"
        "*.pdb\n"
        "*.ilk\n"
        "*.obj\n"
        "*.lib\n"
        "*.exp\n"
        "*.debug.bin\n"
        "*.apk\n"
        "\n"
        "# 操作系统临时文件\n"
        ".DS_Store\n"
        "Thumbs.db\n";
}

GitRepoStatus git_query_status(const std::string& work_dir_utf8) {
    GitRepoStatus st;
    st.git_available = probe_git_version(st.git_exe_utf8, st.git_version);
    if (!st.git_available) {
        st.error = "未检测到系统 Git，请安装 Git 后刷新。";
        return st;
    }
    if (work_dir_utf8.empty()) return st;

    std::error_code ec;
    if (!fs::is_directory(utf8_to_fs_path(work_dir_utf8), ec) || ec) {
        return st;
    }

    // 1. 定位仓库根
    std::vector<std::string> top_lines;
    int32_t rc = -1;
    if (!run_git_lines(work_dir_utf8, {"rev-parse", "--show-toplevel"}, top_lines, rc) ||
        rc != 0 || top_lines.empty()) {
        st.is_repo = false;
        return st;
    }
    st.is_repo = true;
    st.repo_root = trim_copy(top_lines.front());

    // 2. 解析 git status --porcelain=v2 --branch -uall
    std::vector<std::string> lines;
    if (!run_git_lines(st.repo_root, {"status", "--porcelain=v2", "--branch", "-uall"}, lines, rc) ||
        rc != 0) {
        st.error = "读取 Git 状态失败：" + join_lines(lines);
        return st;
    }

    for (const std::string& ln : lines) {
        if (ln.empty()) continue;
        if (ln.starts_with("# branch.oid ")) {
            const std::string oid = trim_copy(ln.substr(13));
            st.has_commits = (oid != "(initial)" && !oid.empty());
            if (st.has_commits) st.head_commit = oid;
        } else if (ln.starts_with("# branch.head ")) {
            const std::string head = trim_copy(ln.substr(14));
            if (head == "(detached)") {
                st.detached_head = true;
                st.branch = "HEAD (游离)";
            } else {
                st.branch = head;
            }
        } else if (ln.starts_with("# branch.upstream ")) {
            st.upstream = trim_copy(ln.substr(18));
        } else if (ln.starts_with("# branch.ab ")) {
            const std::string ab = trim_copy(ln.substr(12));
            const size_t sp = ab.find(' ');
            if (sp != std::string::npos && !ab.empty() && ab[0] == '+' &&
                sp + 1 < ab.size() && ab[sp + 1] == '-') {
                st.ahead = std::atoi(ab.c_str() + 1);
                st.behind = std::atoi(ab.c_str() + sp + 2);
            }
        } else if (ln.starts_with("1 ") && ln.size() >= 5) {
            // 1 XY sub mH mI mW hH hI path
            const char x = ln[2];
            const char y = ln[3];
            size_t pos = 0;
            int spaces = 0;
            while (pos < ln.size() && spaces < 8) {
                if (ln[pos] == ' ') ++spaces;
                ++pos;
            }
            if (pos < ln.size()) {
                GitFileStatus fs_item;
                fs_item.path = ln.substr(pos);
                fs_item.staged_code = x;
                fs_item.unstaged_code = y;
                fs_item.staged = (x != '.');
                fs_item.unstaged = (y != '.');
                st.files.push_back(std::move(fs_item));
            }
        } else if (ln.starts_with("2 ") && ln.size() >= 5) {
            // 2 XY sub mH mI mW hH hI Xscore path\torigPath
            const char x = ln[2];
            const char y = ln[3];
            size_t pos = 0;
            int spaces = 0;
            while (pos < ln.size() && spaces < 9) {
                if (ln[pos] == ' ') ++spaces;
                ++pos;
            }
            if (pos < ln.size()) {
                const std::string rest = ln.substr(pos);
                const size_t tab = rest.find('\t');
                GitFileStatus fs_item;
                fs_item.path = (tab == std::string::npos) ? rest : rest.substr(0, tab);
                if (tab != std::string::npos) fs_item.orig_path = rest.substr(tab + 1);
                fs_item.staged_code = x;
                fs_item.unstaged_code = y;
                fs_item.staged = (x != '.');
                fs_item.unstaged = (y != '.');
                st.files.push_back(std::move(fs_item));
            }
        } else if (ln.starts_with("u ") && ln.size() >= 5) {
            // u XY sub m1 m2 m3 mW h1 h2 h3 path
            size_t pos = 0;
            int spaces = 0;
            while (pos < ln.size() && spaces < 10) {
                if (ln[pos] == ' ') ++spaces;
                ++pos;
            }
            if (pos < ln.size()) {
                GitFileStatus fs_item;
                fs_item.path = ln.substr(pos);
                fs_item.staged_code = 'U';
                fs_item.unstaged_code = 'U';
                fs_item.conflicted = true;
                fs_item.unstaged = true;
                ++st.conflict_count;
                st.files.push_back(std::move(fs_item));
            }
        } else if (ln.starts_with("? ") && ln.size() > 2) {
            GitFileStatus fs_item;
            fs_item.path = ln.substr(2);
            fs_item.staged_code = '.';
            fs_item.unstaged_code = '?';
            fs_item.untracked = true;
            fs_item.unstaged = true;
            st.files.push_back(std::move(fs_item));
        }
    }

    // 3. 检测是否处于合并/变基状态（兼容普通仓库与 worktree）
    {
        std::vector<std::string> gdir;
        int32_t grc = -1;
        fs::path git_dir = utf8_to_fs_path(st.repo_root) / ".git";
        if (run_git_lines(st.repo_root, {"rev-parse", "--git-dir"}, gdir, grc) && grc == 0 && !gdir.empty()) {
            const fs::path parsed = utf8_to_fs_path(trim_copy(gdir.front()));
            git_dir = parsed.is_absolute() ? parsed : (utf8_to_fs_path(st.repo_root) / parsed);
        }
        std::error_code gec;
        st.merge_in_progress = fs::is_regular_file(git_dir / "MERGE_HEAD", gec) && !gec;
        gec.clear();
        st.rebase_in_progress = (fs::is_directory(git_dir / "rebase-merge", gec) && !gec) ||
                                (fs::is_directory(git_dir / "rebase-apply", gec) && !gec);
    }

    st.remotes = git_list_remotes(st.repo_root);
    (void)git_get_identity(st.repo_root, false, st.user_name, st.user_email);
    return st;
}

GitOpResult git_init_repo(const std::string& dir_utf8,
                          bool write_default_gitignore,
                          const std::string& initial_branch) {
    if (dir_utf8.empty()) {
        return {.ok = false, .summary = "工程目录为空，请先保存工程。"};
    }
    std::error_code ec;
    fs::create_directories(utf8_to_fs_path(dir_utf8), ec);

    std::vector<std::string> lines;
    int32_t rc = -1;
    const std::string br = initial_branch.empty() ? "main" : initial_branch;
    bool launched = run_git_lines(dir_utf8, {"init", "-b", br}, lines, rc);
    if (launched && rc != 0) {
        // 兼容老版本 Git（不支持 init -b）
        lines.clear();
        launched = run_git_lines(dir_utf8, {"init"}, lines, rc);
        if (launched && rc == 0) {
            std::vector<std::string> dummy;
            int32_t rc2 = -1;
            (void)run_git_lines(dir_utf8, {"symbolic-ref", "HEAD", "refs/heads/" + br}, dummy, rc2);
        }
    }
    GitOpResult res = make_simple_git_result(launched, rc, lines, "已初始化本地 Git 仓库", "初始化 Git 仓库失败");
    if (!res.ok) return res;

    if (write_default_gitignore) {
        const fs::path gi = utf8_to_fs_path(dir_utf8) / ".gitignore";
        if (!fs::exists(gi, ec)) {
            std::ofstream ofs(gi, std::ios::binary | std::ios::trunc);
            if (ofs) {
                const std::string content = default_easylens_gitignore_content();
                ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
            }
        }
    }
    return res;
}

std::string resolve_project_git_workdir(const std::string& project_path_utf8) {
    if (project_path_utf8.empty()) return {};
    std::error_code ec;
    const fs::path p = utf8_to_fs_path(project_path_utf8);
    if (fs::is_directory(p, ec) && !ec) return fs_path_to_utf8(p);
    if (p.has_parent_path()) return fs_path_to_utf8(p.parent_path());
    return {};
}

} // namespace easycore_ide::core
