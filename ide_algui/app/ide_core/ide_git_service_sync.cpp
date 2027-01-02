#include "ide_core/ide_git_service_internal.hpp"

#include "ide_core/ide_project_store.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easycore_ide::core {

namespace fs = std::filesystem;
using namespace git_service_detail;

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

} // namespace easycore_ide::core
