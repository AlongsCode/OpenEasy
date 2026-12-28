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
    std::string token;       // 内存中为明文，落盘时在 Windows 下使用 DPAPI CryptProtectData 加密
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

} // namespace easycore_ide::core
