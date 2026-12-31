#include "ide_core/ide_git_service.hpp"

#include "ide_core/ide_project_store.hpp"
#include "platform/ec_platform_cpp.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>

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

std::string trim_copy(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
        sv.remove_prefix(1);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
        sv.remove_suffix(1);
    return std::string(sv);
}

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

bool run_git_lines(const std::string& cwd,
                   std::vector<std::string> args,
                   std::vector<std::string>& out_lines,
                   int32_t& out_exit_code,
                   const GitAuthCredential& cred = {},
                   const std::function<void(const std::string&)>& on_line = {}) {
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

std::string join_lines(const std::vector<std::string>& lines) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) out.push_back('\n');
        out += lines[i];
    }
    return out;
}

// 原始字节采集 stdout（用于 `git show <ref>:<path>`，避免按行回调丢失尾空行或混入 stderr）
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

GitOpResult make_simple_git_result(bool launched, int32_t code,
                                   const std::vector<std::string>& lines,
                                   std::string_view ok_msg, std::string_view fail_prefix) {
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

} // namespace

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

GitOpResult git_stage_file(const std::string& repo_root, const std::string& rel_path) {
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(repo_root, {"add", "-A", "--", rel_path}, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已暂存文件", "暂存文件失败");
}

GitOpResult git_stage_all(const std::string& repo_root) {
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(repo_root, {"add", "-A"}, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已全部暂存", "全部暂存失败");
}

GitOpResult git_unstage_file(const std::string& repo_root, const std::string& rel_path) {
    std::vector<std::string> lines;
    int32_t rc = -1;
    // 兼容无初始提交（HEAD 尚不存在）的仓库
    bool ok = run_git_lines(repo_root, {"restore", "--staged", "--", rel_path}, lines, rc);
    if (ok && rc != 0) {
        lines.clear();
        ok = run_git_lines(repo_root, {"rm", "--cached", "-q", "--", rel_path}, lines, rc);
    }
    return make_simple_git_result(ok, rc, lines, "已取消暂存", "取消暂存失败");
}

GitOpResult git_unstage_all(const std::string& repo_root) {
    std::vector<std::string> lines;
    int32_t rc = -1;
    bool ok = run_git_lines(repo_root, {"reset", "HEAD"}, lines, rc);
    if (ok && rc != 0) {
        lines.clear();
        ok = run_git_lines(repo_root, {"rm", "--cached", "-r", "-q", "."}, lines, rc);
    }
    return make_simple_git_result(ok, rc, lines, "已全部取消暂存", "取消暂存失败");
}

GitOpResult git_discard_file(const std::string& repo_root,
                             const std::string& rel_path,
                             bool is_untracked) {
    fs::path abs_path;
    if (!is_safe_repo_rel_path(repo_root, rel_path, abs_path)) {
        return {.ok = false, .summary = "无效的仓库文件路径：" + rel_path, .error = "无效路径"};
    }
    if (is_untracked) {
        std::error_code ec;
        if (fs::exists(abs_path, ec)) {
            fs::remove_all(abs_path, ec);
            if (ec) {
                return {.ok = false, .summary = "删除未跟踪文件失败：" + ec.message(), .error = ec.message()};
            }
        }
        return {.ok = true, .exit_code = 0, .summary = "已删除未跟踪文件：" + rel_path};
    }
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(repo_root, {"checkout", "HEAD", "--", rel_path}, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已回滚文件修改", "回滚文件失败");
}

GitOpResult git_commit(const std::string& repo_root, const std::string& message_utf8) {
    const std::string trimmed = trim_copy(message_utf8);
    if (trimmed.empty()) {
        return {.ok = false, .summary = "提交说明不能为空。", .error = "提交说明不能为空"};
    }

    // 写入临时 UTF-8 消息文件，彻底避免 Windows 命令行多行/引号转义问题
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    std::error_code tec;
    const fs::path msg_file = fs::temp_directory_path(tec) /
                              ("easylens_git_commit_" + std::to_string(stamp) + ".txt");
    {
        std::ofstream ofs(msg_file, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            return {.ok = false, .summary = "无法创建临时提交消息文件", .error = "无法写入临时文件"};
        }
        ofs.write(trimmed.data(), static_cast<std::streamsize>(trimmed.size()));
    }

    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(repo_root, {"commit", "-F", fs_path_to_utf8(msg_file)}, lines, rc);
    std::error_code ec;
    fs::remove(msg_file, ec);
    return make_simple_git_result(ok, rc, lines, "提交成功", "提交失败");
}

bool git_get_identity(const std::string& repo_root,
                      bool scope_global,
                      std::string& out_name,
                      std::string& out_email) {
    out_name.clear();
    out_email.clear();
    auto query_one = [&](const char* key) -> std::string {
        std::vector<std::string> args = {"config"};
        if (scope_global) args.push_back("--global");
        args.push_back("--get");
        args.push_back(key);
        std::vector<std::string> lines;
        int32_t rc = -1;
        if (run_git_lines(scope_global ? std::string{} : repo_root, std::move(args), lines, rc) &&
            rc == 0 && !lines.empty()) {
            return trim_copy(lines.front());
        }
        return {};
    };
    out_name = query_one("user.name");
    out_email = query_one("user.email");
    return !out_name.empty() && !out_email.empty();
}

GitOpResult git_set_identity(const std::string& repo_root,
                             bool scope_global,
                             const std::string& name_utf8,
                             const std::string& email_utf8) {
    const std::string nm = trim_copy(name_utf8);
    const std::string em = trim_copy(email_utf8);
    if (nm.empty() || em.empty()) {
        return {.ok = false, .summary = "Git 用户名与邮箱均不能为空。", .error = "用户名或邮箱为空"};
    }
    const std::string cwd = scope_global ? std::string{} : repo_root;
    std::vector<std::string> lines;
    int32_t rc = -1;
    std::vector<std::string> a1 = {"config"};
    if (scope_global) a1.push_back("--global");
    a1.push_back("user.name");
    a1.push_back(nm);
    bool ok = run_git_lines(cwd, std::move(a1), lines, rc);
    if (!ok || rc != 0) return make_simple_git_result(ok, rc, lines, "", "设置 Git 用户名失败");

    lines.clear();
    std::vector<std::string> a2 = {"config"};
    if (scope_global) a2.push_back("--global");
    a2.push_back("user.email");
    a2.push_back(em);
    ok = run_git_lines(cwd, std::move(a2), lines, rc);
    return make_simple_git_result(ok, rc, lines, "已保存 Git 提交身份", "设置 Git 邮箱失败");
}

std::vector<GitBranchInfo> git_list_branches(const std::string& repo_root) {
    std::vector<GitBranchInfo> out;
    std::vector<std::string> lines;
    int32_t rc = -1;
    if (!run_git_lines(repo_root,
                       {"for-each-ref", "--format=%(HEAD)\t%(refname:short)\t%(upstream:short)", "refs/heads"},
                       lines, rc) || rc != 0) {
        return out;
    }
    for (const auto& ln : lines) {
        const size_t t1 = ln.find('\t');
        if (t1 == std::string::npos) continue;
        const size_t t2 = ln.find('\t', t1 + 1);
        GitBranchInfo bi;
        bi.is_current = (ln.substr(0, t1) == "*");
        bi.name = (t2 == std::string::npos) ? ln.substr(t1 + 1) : ln.substr(t1 + 1, t2 - t1 - 1);
        if (t2 != std::string::npos) bi.upstream = ln.substr(t2 + 1);
        if (!bi.name.empty()) out.push_back(std::move(bi));
    }
    return out;
}

GitOpResult git_create_branch(const std::string& repo_root,
                              const std::string& branch_name,
                              bool checkout_immediately) {
    const std::string bn = trim_copy(branch_name);
    if (bn.empty()) return {.ok = false, .summary = "分支名称不能为空"};
    std::vector<std::string> lines;
    int32_t rc = -1;
    const std::vector<std::string> args = checkout_immediately
        ? std::vector<std::string>{"checkout", "-b", bn}
        : std::vector<std::string>{"branch", bn};
    const bool ok = run_git_lines(repo_root, args, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已创建分支", "创建分支失败");
}

GitOpResult git_checkout_branch(const std::string& repo_root, const std::string& branch_name) {
    const std::string bn = trim_copy(branch_name);
    if (bn.empty()) return {.ok = false, .summary = "分支名称不能为空"};
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(repo_root, {"checkout", bn}, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已切换分支", "切换分支失败");
}

GitOpResult git_delete_branch(const std::string& repo_root, const std::string& branch_name, bool force) {
    const std::string bn = trim_copy(branch_name);
    if (bn.empty()) return {.ok = false, .summary = "分支名称不能为空"};
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(repo_root, {"branch", force ? "-D" : "-d", bn}, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已删除分支", "删除分支失败");
}

std::vector<GitCommitInfo> git_list_commits(const std::string& repo_root, int32_t max_count) {
    std::vector<GitCommitInfo> out;
    if (max_count <= 0) max_count = 50;
    std::vector<std::string> lines;
    int32_t rc = -1;
    // 使用 ASCII 0x1F 分隔字段，避免提交说明包含制表符/竖线时错列
    const bool ok = run_git_lines(
        repo_root,
        {"log", "-n", std::to_string(max_count), "--date=format:%Y-%m-%d %H:%M",
         "--pretty=format:%H\x1f%h\x1f%an\x1f%ad\x1f%D\x1f%s"},
        lines, rc);
    if (!ok || rc != 0) return out;

    for (const auto& ln : lines) {
        std::vector<std::string> parts;
        size_t p = 0;
        for (int k = 0; k < 5; ++k) {
            const size_t sep = ln.find('\x1f', p);
            if (sep == std::string::npos) break;
            parts.push_back(ln.substr(p, sep - p));
            p = sep + 1;
        }
        parts.push_back(p <= ln.size() ? ln.substr(p) : std::string{});
        if (parts.size() < 6) continue;
        GitCommitInfo ci;
        ci.hash = std::move(parts[0]);
        ci.short_hash = std::move(parts[1]);
        ci.author = std::move(parts[2]);
        ci.date = std::move(parts[3]);
        ci.refs = std::move(parts[4]);
        ci.subject = std::move(parts[5]);
        out.push_back(std::move(ci));
    }
    return out;
}

std::vector<GitCommitFile> git_commit_files(const std::string& repo_root, const std::string& commit_hash) {
    std::vector<GitCommitFile> out;
    if (commit_hash.empty()) return out;
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(
        repo_root,
        {"diff-tree", "--no-commit-id", "--name-status", "-r", "--root", commit_hash},
        lines, rc);
    if (!ok || rc != 0) return out;
    for (const auto& ln : lines) {
        if (ln.empty()) continue;
        const size_t t1 = ln.find('\t');
        if (t1 == std::string::npos || t1 == 0) continue;
        GitCommitFile cf;
        cf.status = ln[0];
        if (cf.status == 'R' || cf.status == 'C') {
            const size_t t2 = ln.find('\t', t1 + 1);
            if (t2 != std::string::npos) {
                cf.orig_path = ln.substr(t1 + 1, t2 - t1 - 1);
                cf.path = ln.substr(t2 + 1);
            } else {
                cf.path = ln.substr(t1 + 1);
            }
        } else {
            cf.path = ln.substr(t1 + 1);
        }
        if (!cf.path.empty()) out.push_back(std::move(cf));
    }
    return out;
}

bool git_show_file_at_ref(const std::string& repo_root,
                          const std::string& ref_spec,
                          const std::string& rel_path,
                          std::string& out_content_utf8,
                          std::string* out_error) {
    out_content_utf8.clear();
    if (out_error) out_error->clear();
    const std::string obj = (ref_spec == ":0" || ref_spec == ":")
        ? (":" + rel_path)
        : (ref_spec + ":" + rel_path);
    std::string err;
    int32_t rc = -1;
    const bool ok = run_git_raw_stdout(repo_root, {"show", obj}, out_content_utf8, err, rc);
    if (!ok || rc != 0) {
        if (out_error) *out_error = trim_copy(err);
        out_content_utf8.clear();
        return false;
    }
    return true;
}

GitOpResult git_restore_file_from_commit(const std::string& repo_root,
                                         const std::string& commit_hash,
                                         const std::string& rel_path) {
    fs::path abs_path;
    if (!is_safe_repo_rel_path(repo_root, rel_path, abs_path)) {
        return {.ok = false, .summary = "无效的仓库文件路径：" + rel_path};
    }
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(repo_root, {"checkout", commit_hash, "--", rel_path}, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已将文件还原到指定提交版本", "还原文件版本失败");
}

std::vector<GitRemoteInfo> git_list_remotes(const std::string& repo_root) {
    std::vector<GitRemoteInfo> out;
    std::vector<std::string> lines;
    int32_t rc = -1;
    if (!run_git_lines(repo_root, {"remote", "-v"}, lines, rc) || rc != 0) return out;
    std::unordered_map<std::string, size_t> index_by_name;
    for (const auto& ln : lines) {
        const size_t tab = ln.find('\t');
        if (tab == std::string::npos) continue;
        const std::string name = trim_copy(ln.substr(0, tab));
        std::string rest = trim_copy(ln.substr(tab + 1));
        bool is_push = false;
        if (rest.ends_with("(push)")) {
            is_push = true;
            rest = trim_copy(rest.substr(0, rest.size() - 6));
        } else if (rest.ends_with("(fetch)")) {
            rest = trim_copy(rest.substr(0, rest.size() - 7));
        }
        auto it = index_by_name.find(name);
        if (it == index_by_name.end()) {
            index_by_name.emplace(name, out.size());
            GitRemoteInfo ri;
            ri.name = name;
            if (is_push) ri.push_url = rest; else ri.fetch_url = rest;
            ri.host = detect_git_host_from_url(rest);
            out.push_back(std::move(ri));
        } else {
            auto& ri = out[it->second];
            if (is_push) ri.push_url = rest; else ri.fetch_url = rest;
            if (ri.host == GitHostKind::Unknown) ri.host = detect_git_host_from_url(rest);
        }
    }
    for (auto& ri : out) {
        if (ri.push_url.empty()) ri.push_url = ri.fetch_url;
        if (ri.fetch_url.empty()) ri.fetch_url = ri.push_url;
    }
    return out;
}

GitOpResult git_set_remote(const std::string& repo_root,
                           const std::string& name,
                           const std::string& url) {
    const std::string rn = trim_copy(name);
    const std::string ru = trim_copy(url);
    if (rn.empty() || ru.empty()) {
        return {.ok = false, .summary = "远程名称和仓库地址不能为空"};
    }
    const auto existing = git_list_remotes(repo_root);
    bool exists = false;
    for (const auto& r : existing) {
        if (r.name == rn) { exists = true; break; }
    }
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = exists
        ? run_git_lines(repo_root, {"remote", "set-url", rn, ru}, lines, rc)
        : run_git_lines(repo_root, {"remote", "add", rn, ru}, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已配置远程仓库", "配置远程仓库失败");
}

GitOpResult git_remove_remote(const std::string& repo_root, const std::string& name) {
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(repo_root, {"remote", "remove", trim_copy(name)}, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已移除远程仓库", "移除远程仓库失败");
}

GitOpResult git_fetch(const std::string& repo_root,
                      const std::string& remote,
                      const GitAuthCredential& cred) {
    std::vector<std::string> lines;
    int32_t rc = -1;
    const std::string rname = remote.empty() ? "origin" : remote;
    const bool ok = run_git_lines(repo_root, {"fetch", "--prune", rname}, lines, rc, cred);
    return make_simple_git_result(ok, rc, lines, "已抓取远程更新", "抓取远程更新失败");
}

GitOpResult git_pull(const std::string& repo_root,
                     const std::string& remote,
                     const std::string& branch,
                     const GitAuthCredential& cred) {
    std::vector<std::string> args = {"pull", "--no-edit"};
    if (!remote.empty()) args.push_back(remote);
    if (!branch.empty()) args.push_back(branch);
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(repo_root, std::move(args), lines, rc, cred);
    return make_simple_git_result(ok, rc, lines, "拉取完成", "拉取失败");
}

GitOpResult git_push(const std::string& repo_root,
                     const std::string& remote,
                     const std::string& branch,
                     bool set_upstream,
                     const GitAuthCredential& cred) {
    std::vector<std::string> args = {"push"};
    if (set_upstream) args.push_back("-u");
    args.push_back(remote.empty() ? "origin" : remote);
    if (!branch.empty()) args.push_back(branch);
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(repo_root, std::move(args), lines, rc, cred);
    return make_simple_git_result(ok, rc, lines, "推送完成", "推送失败");
}

GitOpResult git_push_all_remotes(
    const std::string& repo_root,
    const std::string& branch,
    const std::function<GitAuthCredential(std::string_view remote_url)>& cred_resolver) {
    const auto remotes = git_list_remotes(repo_root);
    if (remotes.empty()) {
        return {.ok = false, .summary = "当前仓库尚未配置任何远程仓库"};
    }
    GitOpResult agg;
    agg.ok = true;
    agg.exit_code = 0;
    int32_t ok_cnt = 0;
    int32_t fail_cnt = 0;
    std::ostringstream oss;
    for (size_t i = 0; i < remotes.size(); ++i) {
        const auto& rm = remotes[i];
        const GitAuthCredential cred = cred_resolver ? cred_resolver(rm.push_url) : GitAuthCredential{};
        const GitOpResult r = git_push(repo_root, rm.name, branch, /*set_upstream=*/(i == 0), cred);
        if (r.ok) {
            ++ok_cnt;
            oss << "[OK] " << rm.name << " (" << git_host_display_name(rm.host) << ")\n";
        } else {
            ++fail_cnt;
            agg.ok = false;
            agg.exit_code = r.exit_code;
            oss << "[FAIL] " << rm.name << " (" << git_host_display_name(rm.host) << "): " << r.error << "\n";
        }
    }
    agg.output = oss.str();
    if (fail_cnt == 0) {
        agg.summary = "已同步推送全部 " + std::to_string(ok_cnt) + " 个远程仓库";
    } else {
        agg.summary = "多远程推送完成：成功 " + std::to_string(ok_cnt) + "，失败 " + std::to_string(fail_cnt);
        agg.error = agg.output;
    }
    return agg;
}

GitOpResult git_clone(const std::string& url,
                      const std::string& dest_dir_utf8,
                      const GitAuthCredential& cred,
                      const std::function<void(const std::string&)>& on_progress) {
    const std::string u = trim_copy(url);
    if (u.empty() || dest_dir_utf8.empty()) {
        return {.ok = false, .summary = "仓库地址与目标目录不能为空"};
    }
    std::error_code ec;
    const fs::path dest = utf8_to_fs_path(dest_dir_utf8);
    if (dest.has_parent_path()) fs::create_directories(dest.parent_path(), ec);
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines({}, {"clone", "--progress", u, dest_dir_utf8}, lines, rc, cred, on_progress);
    return make_simple_git_result(ok, rc, lines, "克隆仓库完成", "克隆仓库失败");
}

GitOpResult git_sync(const std::string& repo_root,
                     const std::string& remote,
                     const std::string& branch,
                     bool set_upstream,
                     const GitAuthCredential& cred) {
    const std::string rname = remote.empty() ? "origin" : remote;
    // 若已存在未解决冲突，直接阻止同步并提示
    const GitRepoStatus before = git_query_status(repo_root);
    if (before.conflict_count > 0) {
        return {.ok = false,
                .summary = "存在 " + std::to_string(before.conflict_count) + " 个未解决冲突，请先处理冲突后再同步",
                .error = "存在未解决合并冲突"};
    }
    const GitOpResult pull_res = git_pull(repo_root, rname, branch, cred);
    if (!pull_res.ok) {
        const GitRepoStatus after_pull = git_query_status(repo_root);
        if (after_pull.conflict_count > 0 || after_pull.merge_in_progress) {
            return {.ok = false,
                    .exit_code = pull_res.exit_code,
                    .summary = "拉取产生 " + std::to_string(after_pull.conflict_count) + " 个合并冲突，请在下方列表解决冲突后再提交推送",
                    .output = pull_res.output,
                    .error = pull_res.error};
        }
        // 远端尚未建立该分支（首次推送场景）时允许继续尝试推送
        if (!set_upstream) {
            return pull_res;
        }
    }
    const GitOpResult push_res = git_push(repo_root, rname, branch, set_upstream, cred);
    if (!push_res.ok) return push_res;
    return {.ok = true,
            .exit_code = 0,
            .summary = "同步完成（拉取 + 推送）",
            .output = pull_res.output + (pull_res.output.empty() || push_res.output.empty() ? "" : "\n") + push_res.output};
}

bool git_read_conflict_versions(const std::string& repo_root,
                                const std::string& rel_path,
                                std::string& out_base_utf8,
                                std::string& out_ours_utf8,
                                std::string& out_theirs_utf8) {
    out_base_utf8.clear();
    out_ours_utf8.clear();
    out_theirs_utf8.clear();
    const bool b = git_show_file_at_ref(repo_root, ":1", rel_path, out_base_utf8);
    const bool o = git_show_file_at_ref(repo_root, ":2", rel_path, out_ours_utf8);
    const bool t = git_show_file_at_ref(repo_root, ":3", rel_path, out_theirs_utf8);
    return b || o || t;
}

GitOpResult git_resolve_conflict_side(const std::string& repo_root,
                                      const std::string& rel_path,
                                      bool use_theirs) {
    fs::path abs_path;
    if (!is_safe_repo_rel_path(repo_root, rel_path, abs_path)) {
        return {.ok = false, .summary = "无效的冲突文件路径：" + rel_path};
    }
    std::vector<std::string> lines;
    int32_t rc = -1;
    const std::string flag = use_theirs ? "--theirs" : "--ours";
    bool ok = run_git_lines(repo_root, {"checkout", flag, "--", rel_path}, lines, rc);
    if (!ok || rc != 0) {
        // 兼容“一方修改、另一方删除”的冲突：若所选一侧已删除该文件，直接 git rm 标记解决
        std::string probe;
        const bool has_side = git_show_file_at_ref(repo_root, use_theirs ? ":3" : ":2", rel_path, probe);
        if (!has_side) {
            lines.clear();
            ok = run_git_lines(repo_root, {"rm", "-f", "--", rel_path}, lines, rc);
            return make_simple_git_result(
                ok, rc, lines,
                use_theirs ? "已采用远程删除并标记冲突解决" : "已采用本地删除并标记冲突解决",
                "解决删除冲突失败");
        }
        return make_simple_git_result(ok, rc, lines, "", "检出冲突版本失败");
    }
    lines.clear();
    ok = run_git_lines(repo_root, {"add", "--", rel_path}, lines, rc);
    return make_simple_git_result(
        ok, rc, lines,
        use_theirs ? ("已采用远程版本并标记解决：" + rel_path) : ("已采用本地版本并标记解决：" + rel_path),
        "标记冲突已解决失败");
}

GitOpResult git_resolve_conflict_both(const std::string& repo_root,
                                      const std::string& rel_path) {
    fs::path abs_path;
    if (!is_safe_repo_rel_path(repo_root, rel_path, abs_path)) {
        return {.ok = false, .summary = "无效的冲突文件路径：" + rel_path};
    }
    std::ifstream ifs(abs_path, std::ios::binary);
    if (!ifs) {
        return {.ok = false, .summary = "无法读取冲突文件：" + rel_path};
    }
    std::string raw((std::istreambuf_iterator<char>(ifs)), {});
    ifs.close();

    // 剥离 <<<<<<< / ||||||| / ======= / >>>>>>> 标记，同时保留本地与远程两侧内容
    std::string out;
    out.reserve(raw.size());
    size_t pos = 0;
    bool in_base_section = false;
    bool saw_marker = false;
    while (pos < raw.size()) {
        size_t nl = raw.find('\n', pos);
        const size_t end = (nl == std::string::npos) ? raw.size() : (nl + 1);
        std::string_view line(raw.data() + pos, end - pos);
        std::string_view trimmed = line;
        while (!trimmed.empty() && (trimmed.back() == '\r' || trimmed.back() == '\n')) trimmed.remove_suffix(1);
        if (trimmed.starts_with("<<<<<<<")) {
            saw_marker = true;
            in_base_section = false;
        } else if (trimmed.starts_with("|||||||")) {
            saw_marker = true;
            in_base_section = true;
        } else if (trimmed == "=======") {
            saw_marker = true;
            in_base_section = false;
        } else if (trimmed.starts_with(">>>>>>>")) {
            saw_marker = true;
            in_base_section = false;
        } else if (!in_base_section) {
            out.append(line.data(), line.size());
        }
        pos = end;
    }
    if (!saw_marker) {
        // 若工作区文件无冲突标记（例如二方冲突已被改写），回退拼接 :2 + :3
        std::string base, ours, theirs;
        if (git_read_conflict_versions(repo_root, rel_path, base, ours, theirs) && (!ours.empty() || !theirs.empty())) {
            out = ours;
            if (!out.empty() && out.back() != '\n' && !theirs.empty()) out.push_back('\n');
            out += theirs;
        }
    }
    {
        std::ofstream ofs(abs_path, std::ios::binary | std::ios::trunc);
        if (!ofs) return {.ok = false, .summary = "写回合并内容失败：" + rel_path};
        ofs.write(out.data(), static_cast<std::streamsize>(out.size()));
    }
    std::vector<std::string> lines;
    int32_t rc = -1;
    const bool ok = run_git_lines(repo_root, {"add", "--", rel_path}, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已保留双方内容并标记解决：" + rel_path, "标记冲突已解决失败");
}

GitOpResult git_abort_merge(const std::string& repo_root) {
    const GitRepoStatus st = git_query_status(repo_root);
    std::vector<std::string> lines;
    int32_t rc = -1;
    if (st.rebase_in_progress) {
        const bool ok = run_git_lines(repo_root, {"rebase", "--abort"}, lines, rc);
        return make_simple_git_result(ok, rc, lines, "已中止变基并恢复工作区", "中止变基失败");
    }
    const bool ok = run_git_lines(repo_root, {"merge", "--abort"}, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已中止合并并恢复合并前状态", "中止合并失败");
}

GitOpResult git_checkout_commit_branch(const std::string& repo_root,
                                       const std::string& commit_sha,
                                       const std::string& local_branch_name) {
    const std::string sha = trim_copy(commit_sha);
    if (sha.empty()) return {.ok = true, .exit_code = 0, .summary = "未指定锁定提交"};
    std::vector<std::string> lines;
    int32_t rc = -1;
    const std::string br = trim_copy(local_branch_name);
    const std::vector<std::string> args = br.empty()
        ? std::vector<std::string>{"checkout", "--detach", sha}
        : std::vector<std::string>{"checkout", "-B", br, sha};
    const bool ok = run_git_lines(repo_root, args, lines, rc);
    return make_simple_git_result(ok, rc, lines, "已检出审核锁定的提交 " + sha.substr(0, std::min<size_t>(8, sha.size())), "检出指定提交失败");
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
