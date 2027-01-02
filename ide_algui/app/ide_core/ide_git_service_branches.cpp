#include "ide_core/ide_git_service_internal.hpp"

#include "ide_core/ide_project_store.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace easycore_ide::core {

namespace fs = std::filesystem;
using namespace git_service_detail;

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

} // namespace easycore_ide::core
