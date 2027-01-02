#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

enum class GitHostKind : uint8_t {
    Unknown = 0,
    GitHub  = 1,
    Gitee   = 2,
};

struct GitAuthCredential {
    std::string host_prefix; // 例如 "https://github.com/" 或 "https://gitee.com/"
    std::string username;    // 用户名或 "x-access-token"
    std::string token;       // PAT / OAuth Access Token（绝不写入 .git/config 或日志）

    bool valid() const noexcept { return !host_prefix.empty() && !token.empty(); }
};

struct GitFileStatus {
    std::string path;            // 相对仓库根目录路径（统一 '/'）
    std::string orig_path;       // 重命名时的原路径
    char        staged_code = '.';   // X：'M','A','D','R','C','U','.'
    char        unstaged_code = '.'; // Y：'M','D','U','?','.'
    bool        staged = false;
    bool        unstaged = false;
    bool        untracked = false;
    bool        conflicted = false;

    std::string badge() const;
};

struct GitRemoteInfo {
    std::string name;
    std::string fetch_url;
    std::string push_url;
    GitHostKind host = GitHostKind::Unknown;
};

struct GitBranchInfo {
    std::string name;
    std::string upstream;
    bool        is_current = false;
    bool        is_remote = false;
};

struct GitCommitInfo {
    std::string hash;
    std::string short_hash;
    std::string author;
    std::string date;    // YYYY-MM-DD HH:MM
    std::string subject;
    std::string refs;
};

struct GitCommitFile {
    char        status = 'M'; // A / M / D / R
    std::string path;
    std::string orig_path;
};

struct GitRepoStatus {
    bool                       git_available = false;
    std::string                git_exe_utf8;
    std::string                git_version;
    bool                       is_repo = false;
    std::string                repo_root;
    std::string                branch;
    std::string                head_commit;
    bool                       detached_head = false;
    std::string                upstream;
    int32_t                    ahead = 0;
    int32_t                    behind = 0;
    bool                       has_commits = false;
    bool                       merge_in_progress = false;
    bool                       rebase_in_progress = false;
    int32_t                    conflict_count = 0;
    std::string                user_name;
    std::string                user_email;
    std::vector<GitFileStatus> files;
    std::vector<GitRemoteInfo> remotes;
    std::string                error;
};

struct GitOpResult {
    bool        ok = false;
    int32_t     exit_code = -1;
    std::string summary;
    std::string output;
    std::string error;
};

GitHostKind detect_git_host_from_url(std::string_view url);
std::string git_host_origin_prefix(GitHostKind kind);
const char* git_host_display_name(GitHostKind kind) noexcept;

// 解析系统已安装的 git 可执行文件路径（支持 PATH 及 Windows 常见 Git 安装目录）
std::string resolve_git_executable();
bool probe_git_version(std::string& out_exe_utf8, std::string& out_version);

// 生成易镜专属默认 .gitignore 内容（忽略构建/调试/备份产物，保留 .eproj / .ez / .ui.ez / 资源）
std::string default_easylens_gitignore_content();

// 查询目录所在仓库的完整状态（分支、领先/落后、变更文件、远程、用户身份）
GitRepoStatus git_query_status(const std::string& work_dir_utf8);

// 初始化本地 Git 仓库，可选自动写入 .gitignore 并设默认分支名
GitOpResult git_init_repo(const std::string& dir_utf8,
                          bool write_default_gitignore = true,
                          const std::string& initial_branch = "main");

// 暂存 / 取消暂存 / 丢弃回滚（丢弃操作严格校验相对路径位于仓库内部）
GitOpResult git_stage_file(const std::string& repo_root, const std::string& rel_path);
GitOpResult git_stage_all(const std::string& repo_root);
GitOpResult git_unstage_file(const std::string& repo_root, const std::string& rel_path);
GitOpResult git_unstage_all(const std::string& repo_root);
GitOpResult git_discard_file(const std::string& repo_root,
                             const std::string& rel_path,
                             bool is_untracked);

// 提交（使用临时 UTF-8 消息文件，避免中文与多行提交说明在 Windows 命令行转义出错）
GitOpResult git_commit(const std::string& repo_root, const std::string& message_utf8);

// 读取/写入 Git 用户身份（scope_global=true 写入 --global，否则写入当前仓库）
bool git_get_identity(const std::string& repo_root,
                      bool scope_global,
                      std::string& out_name,
                      std::string& out_email);
GitOpResult git_set_identity(const std::string& repo_root,
                             bool scope_global,
                             const std::string& name_utf8,
                             const std::string& email_utf8);

// 分支管理
std::vector<GitBranchInfo> git_list_branches(const std::string& repo_root);
GitOpResult git_create_branch(const std::string& repo_root,
                              const std::string& branch_name,
                              bool checkout_immediately = true);
GitOpResult git_checkout_branch(const std::string& repo_root, const std::string& branch_name);
GitOpResult git_delete_branch(const std::string& repo_root,
                              const std::string& branch_name,
                              bool force = false);

// 历史记录与文件版本读取/回滚
std::vector<GitCommitInfo> git_list_commits(const std::string& repo_root, int32_t max_count = 80);
std::vector<GitCommitFile> git_commit_files(const std::string& repo_root, const std::string& commit_hash);
bool git_show_file_at_ref(const std::string& repo_root,
                          const std::string& ref_spec, // 如 "HEAD", ":0"(暂存区), "<hash>", "<hash>^"
                          const std::string& rel_path,
                          std::string& out_content_utf8,
                          std::string* out_error = nullptr);
GitOpResult git_restore_file_from_commit(const std::string& repo_root,
                                         const std::string& commit_hash,
                                         const std::string& rel_path);

// 远程配置与推拉同步（使用临时请求头安全注入凭据，绝不把令牌写入 .git/config）
std::vector<GitRemoteInfo> git_list_remotes(const std::string& repo_root);
GitOpResult git_set_remote(const std::string& repo_root,
                           const std::string& name,
                           const std::string& url);
GitOpResult git_remove_remote(const std::string& repo_root, const std::string& name);
GitOpResult git_fetch(const std::string& repo_root,
                      const std::string& remote = "origin",
                      const GitAuthCredential& cred = {});
GitOpResult git_pull(const std::string& repo_root,
                     const std::string& remote = "origin",
                     const std::string& branch = {},
                     const GitAuthCredential& cred = {});
GitOpResult git_push(const std::string& repo_root,
                     const std::string& remote = "origin",
                     const std::string& branch = {},
                     bool set_upstream = false,
                     const GitAuthCredential& cred = {});
GitOpResult git_push_all_remotes(
    const std::string& repo_root,
    const std::string& branch,
    const std::function<GitAuthCredential(std::string_view remote_url)>& cred_resolver);

GitOpResult git_clone(const std::string& url,
                      const std::string& dest_dir_utf8,
                      const GitAuthCredential& cred = {},
                      const std::function<void(const std::string&)>& on_progress = {});

// 冲突解决与一键同步（先拉后推，遇冲突自动中止推送并提示进入冲突解决）
GitOpResult git_sync(const std::string& repo_root,
                     const std::string& remote = "origin",
                     const std::string& branch = {},
                     bool set_upstream = false,
                     const GitAuthCredential& cred = {});
bool git_read_conflict_versions(const std::string& repo_root,
                                const std::string& rel_path,
                                std::string& out_base_utf8,
                                std::string& out_ours_utf8,
                                std::string& out_theirs_utf8);
GitOpResult git_resolve_conflict_side(const std::string& repo_root,
                                      const std::string& rel_path,
                                      bool use_theirs);
GitOpResult git_resolve_conflict_both(const std::string& repo_root,
                                      const std::string& rel_path);
GitOpResult git_abort_merge(const std::string& repo_root);
GitOpResult git_checkout_commit_branch(const std::string& repo_root,
                                       const std::string& commit_sha,
                                       const std::string& local_branch_name);

// 解析当前工程对应的工作目录（Easy 文本工程为 .eproj 所在目录，.e 为文件所在目录）
std::string resolve_project_git_workdir(const std::string& project_path_utf8);

} // namespace easycore_ide::core
