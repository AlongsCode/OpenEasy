#pragma once

#include "ide_core/ide_git_service.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::core {

struct GitHostAccount {
    GitHostKind kind = GitHostKind::Unknown;
    std::string username;
    std::string display_name;
    std::string email;
    std::string token;       // 内存中为明文，保存时在 Windows 下使用 DPAPI CryptProtectData 加密
    bool        connected = false;
};

struct GitAccountStore {
    GitHostAccount github{GitHostKind::GitHub};
    GitHostAccount gitee{GitHostKind::Gitee};
    std::string    github_oauth_client_id; // 可选：配置后启用 GitHub OAuth Device Flow 一键扫码/验证码登录
};

struct GitRemoteRepo {
    GitHostKind host = GitHostKind::Unknown;
    std::string name;
    std::string full_name;
    std::string description;
    std::string clone_url;
    std::string html_url;
    std::string default_branch;
    bool        is_private = false;
    std::string updated_at;
};

struct GitHubDeviceFlowStart {
    bool        ok = false;
    std::string device_code;
    std::string user_code;
    std::string verification_uri;
    int32_t     expires_in = 900;
    int32_t     interval_sec = 5;
    std::string error;
};

struct GitHttpRequest {
    std::string method; // "GET" / "POST"
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
};

struct GitHttpResponse {
    int32_t     status_code = 0;
    std::string body;
    std::string error;
};

using GitHttpTransportFn = std::function<GitHttpResponse(const GitHttpRequest&)>;

// 本机加密凭据库读写（存于用户配置目录 git_accounts.json，绝不写入工程目录）
std::string resolve_git_accounts_path(const std::string& path_override_utf8 = {});
GitAccountStore load_git_accounts(const std::string& path_override_utf8 = {});
bool save_git_accounts(const GitAccountStore& store,
                       std::string* out_error = nullptr,
                       const std::string& path_override_utf8 = {});

// 根据远程 URL 自动匹配对应平台账号凭据（github.com -> GitHub，gitee.com -> Gitee）
GitAuthCredential resolve_git_credential_for_url(const GitAccountStore& store,
                                                 std::string_view remote_url);

// 校验令牌并拉取 GitHub / Gitee 用户信息
bool verify_git_host_token(GitHostKind host,
                           const std::string& token,
                           GitHostAccount& out_account,
                           std::string& out_error,
                           const GitHttpTransportFn& transport = {});

// 枚举用户在 GitHub / Gitee 下的仓库列表（按更新时间倒序）
bool list_git_host_repos(const GitHostAccount& account,
                         std::vector<GitRemoteRepo>& out_repos,
                         std::string& out_error,
                         const GitHttpTransportFn& transport = {});

// 在 GitHub / Gitee 上新建仓库并返回克隆地址
bool create_git_host_repo(const GitHostAccount& account,
                          const std::string& repo_name,
                          const std::string& description,
                          bool is_private,
                          GitRemoteRepo& out_repo,
                          std::string& out_error,
                          const GitHttpTransportFn& transport = {});

// GitHub 官方 OAuth Device Flow（需提供已注册 OAuth App 的 Client ID）
GitHubDeviceFlowStart start_github_device_flow(const std::string& client_id,
                                               const GitHttpTransportFn& transport = {});
bool poll_github_device_token(const std::string& client_id,
                              const std::string& device_code,
                              std::string& out_access_token,
                              bool& out_pending,
                              std::string& out_error,
                              const GitHttpTransportFn& transport = {});

// 返回对应平台的令牌生成页面 URL（便于一键跳转浏览器创建 PAT）
const char* git_host_token_create_url(GitHostKind host) noexcept;

// ---- 社区包管理注册表（OpenEasy-Registry）自动 PR 投稿与拉取校验 ----

inline constexpr const char* kDefaultRegistryOwner = "AlongsCode";
inline constexpr const char* kDefaultRegistryRepo  = "OpenEasy-Registry";

struct GitRegistrySubmission {
    std::string id;              // 规范包标识（小写字母/数字/连字符，如 my-http-mod）
    std::string display_name;    // 中文/展示名称
    std::string kind;            // "source-project" | "source-module" | "compiled-module" | "edk-lib" | "ai-skill"
    std::string version;         // 语义版本号，如 "1.0.0"
    std::string description;     // 一句话简介
    std::string license;         // 如 "MIT" / "MPL-2.0" / "Apache-2.0" / "Proprietary"
    std::string category;        // 分类，如 "网络" / "界面" / "工具" / "游戏" / "模块" / "AI技能"
    std::string repo_url;        // 开发者公开 Git 仓库地址（HTTPS）
    GitHostKind host = GitHostKind::GitHub;
    std::string owner;           // 投稿作者账号名（用于防抢注校验）
    std::string commit_sha;      // 锁定的 40 位 Git Commit SHA（源码防篡改）
    std::string entry_path;      // 入口文件相对路径（如 app.eproj / dist/foo.ec / SKILL.md）
    std::string artifact_url;    // 可选：成品模块(.ec/.zip)或 Release 直链
    std::string artifact_sha256; // 成品文件大写 SHA-256（防篡改强校验）
    uint64_t    artifact_size = 0;
    std::string skill_url;       // 可选：随包附带的 AI 技能说明 SKILL.md 直链（ai-skill 类型主链接）
    std::string skill_sha256;    // 可选：SKILL.md 大写 SHA-256 校验值
    std::string registry_owner = kDefaultRegistryOwner;
    std::string registry_repo  = kDefaultRegistryRepo;
};

struct CommunityRegistryEntry {
    std::string id;
    std::string display_name;
    std::string kind;            // "source-project" | "source-module" | "compiled-module" | "edk-lib" | "ai-skill"
    std::string version;
    std::string description;
    std::string author;
    std::string owner;
    std::string license;
    std::string category;
    std::string repo_url;
    std::string commit_sha;
    std::string entry_path;
    std::string artifact_url;
    std::string mirror_url;      // 注册表归档镜像直链（防源仓库删除 404）
    std::string artifact_sha256;
    uint64_t    artifact_size = 0;
    std::string skill_url;       // 可选：AI 技能说明 SKILL.md 直链
    std::string skill_sha256;    // 可选：SKILL.md SHA-256
    std::string updated_at;
    bool        yanked = false;
};

// 计算本地文件的 SHA-256（大写 64 位十六进制）与字节大小
bool compute_file_sha256_hex(const std::string& file_path_utf8,
                             std::string& out_hex_upper,
                             uint64_t& out_size,
                             std::string& out_error);

// 规范化包 ID（小写字母、数字、连字符）
std::string sanitize_registry_pkg_id(std::string_view raw);

// 生成/合并单包清单 JSON（保留历史 versions[] 数组，更新 latest 指向新版本）
std::string build_registry_manifest_json(const GitRegistrySubmission& sub,
                                         std::string_view existing_json = {});

// 自动向社区包管理注册表仓提交审核 PR（Fork -> 建分支 -> 写入包清单 JSON -> 创建 PR）
// 支持 GitHub 与 Gitee；凭据仅使用开发者个人 PAT，无需官方仓库写权限。
bool submit_registry_pr(const GitHostAccount& account,
                        const GitRegistrySubmission& sub,
                        std::string& out_pr_url,
                        std::string& out_error,
                        const GitHttpTransportFn& transport = {});

// 拉取社区包索引（支持国内镜像 / GitHub 直连 / 本地开发预览索引）
bool fetch_community_registry_index(bool use_mirror,
                                    const std::string& local_fallback_json_path,
                                    std::vector<CommunityRegistryEntry>& out_entries,
                                    std::string& out_source_used,
                                    std::string& out_error,
                                    const GitHttpTransportFn& transport = {});

// 下载成品模块文件并强制校验 SHA-256（不匹配直接删除临时文件并报错）
bool download_file_verified_sha256(const std::string& url,
                                   const std::string& dest_path_utf8,
                                   const std::string& expected_sha256_upper,
                                   bool use_mirror,
                                   std::string& out_error);

// 根据公开 Git 仓库地址、锁定 Commit SHA 与相对路径推导不可变 raw 下载直链（支持 GitHub 与 Gitee）
std::string derive_immutable_raw_url(std::string_view repo_url,
                                     std::string_view commit_sha,
                                     std::string_view rel_path);

// 下载并安装社区 AI 技能 (SKILL.md) 到易镜用户技能目录 (<config_dir>/skills/<skill_name>/SKILL.md)
bool install_community_skill_md(const std::string& skill_url,
                                const std::string& skill_name,
                                const std::string& expected_sha256_upper,
                                bool use_mirror,
                                std::string& out_installed_path,
                                std::string& out_error,
                                const std::string& config_dir_override = {});

// 将本地已克隆仓库里的 SKILL.md 安装到易镜用户技能目录（供内置 AI 立即识别）
bool install_local_skill_md(const std::string& local_skill_md_path,
                            const std::string& skill_name,
                            std::string& out_installed_path,
                            std::string& out_error,
                            const std::string& config_dir_override = {});

} // namespace easycore_ide::core
