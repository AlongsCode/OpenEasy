#include "ide_core/ide_git_hosting_internal.hpp"

#include "ide_core/ide_project_store.hpp"
#include "ide_core/ide_settings.hpp"
#include "platform/ec_platform_cpp.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <winhttp.h>
#else
#include <sys/stat.h>
#endif
#include <chrono>

namespace easycore_ide::core {

namespace fs = std::filesystem;

namespace git_hosting_detail {

std::string trim_copy(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
        sv.remove_prefix(1);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
        sv.remove_suffix(1);
    return std::string(sv);
}

bool contains_crlf(std::string_view s) noexcept {
    return s.find('\r') != std::string_view::npos || s.find('\n') != std::string_view::npos;
}

std::string base64_encode(const uint8_t* data, size_t len) {
    static constexpr char kTbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    size_t i = 0;
    while (i + 3 <= len) {
        const uint32_t v = (static_cast<uint32_t>(data[i]) << 16) |
                           (static_cast<uint32_t>(data[i + 1]) << 8) |
                           static_cast<uint32_t>(data[i + 2]);
        out.push_back(kTbl[(v >> 18) & 0x3Fu]);
        out.push_back(kTbl[(v >> 12) & 0x3Fu]);
        out.push_back(kTbl[(v >> 6) & 0x3Fu]);
        out.push_back(kTbl[v & 0x3Fu]);
        i += 3;
    }
    if (i < len) {
        uint32_t v = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < len) v |= static_cast<uint32_t>(data[i + 1]) << 8;
        out.push_back(kTbl[(v >> 18) & 0x3Fu]);
        out.push_back(kTbl[(v >> 12) & 0x3Fu]);
        out.push_back(i + 1 < len ? kTbl[(v >> 6) & 0x3Fu] : '=');
        out.push_back('=');
    }
    return out;
}

std::vector<uint8_t> base64_decode(std::string_view in) {
    static const auto dec = [](unsigned char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::vector<uint8_t> out;
    out.reserve((in.size() * 3) / 4);
    int val = 0, valb = -8;
    for (unsigned char c : in) {
        if (c == '=') break;
        const int d = dec(c);
        if (d < 0) continue;
        val = (val << 6) + d;
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<uint8_t>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

std::string url_encode(std::string_view s) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0xFu]);
            out.push_back(kHex[c & 0xFu]);
        }
    }
    return out;
}

#ifdef _WIN32
std::wstring to_wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

struct WinHttpScoped {
    HINTERNET h = nullptr;
    ~WinHttpScoped() { if (h) ::WinHttpCloseHandle(h); }
};
#endif

GitHttpResponse default_http_request(const GitHttpRequest& req) {
    GitHttpResponse resp;
#ifdef _WIN32
    const std::wstring wurl = to_wide(req.url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host_buf[256]{};
    wchar_t path_buf[2048]{};
    wchar_t extra_buf[2048]{};
    uc.lpszHostName = host_buf;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path_buf;
    uc.dwUrlPathLength = 2048;
    uc.lpszExtraInfo = extra_buf;
    uc.dwExtraInfoLength = 2048;
    if (!::WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        resp.error = "无效的 API 地址：" + req.url;
        return resp;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS) {
        resp.error = "出于安全要求，Git 托管平台 API 仅允许 HTTPS 连接";
        return resp;
    }

    WinHttpScoped sess{::WinHttpOpen(L"EasyLens-IDE/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!sess.h) {
        resp.error = "初始化 WinHTTP 会话失败";
        return resp;
    }
    ::WinHttpSetTimeouts(sess.h, 10000, 10000, 15000, 20000);

    const std::wstring host_w(uc.lpszHostName, uc.dwHostNameLength);
    WinHttpScoped conn{::WinHttpConnect(sess.h, host_w.c_str(), uc.nPort, 0)};
    if (!conn.h) {
        resp.error = "连接服务器失败";
        return resp;
    }

    std::wstring path_w(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength > 0) {
        path_w.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    }
    const std::wstring method_w = to_wide(req.method.empty() ? "GET" : req.method);
    WinHttpScoped hreq{::WinHttpOpenRequest(conn.h, method_w.c_str(), path_w.c_str(), nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE)};
    if (!hreq.h) {
        resp.error = "创建 HTTPS 请求失败";
        return resp;
    }

    std::wstring hdrs;
    for (const auto& [k, v] : req.headers) {
        if (contains_crlf(k) || contains_crlf(v)) continue;
        hdrs += to_wide(k);
        hdrs += L": ";
        hdrs += to_wide(v);
        hdrs += L"\r\n";
    }
    if (!hdrs.empty()) {
        ::WinHttpAddRequestHeaders(hreq.h, hdrs.c_str(), static_cast<DWORD>(hdrs.size()),
                                   WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    const BOOL sent = ::WinHttpSendRequest(
        hreq.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
        req.body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(req.body.data()),
        static_cast<DWORD>(req.body.size()),
        static_cast<DWORD>(req.body.size()), 0);
    if (!sent || !::WinHttpReceiveResponse(hreq.h, nullptr)) {
        resp.error = "网络请求失败（错误码 " + std::to_string(::GetLastError()) + "），请检查网络连接或代理设置";
        return resp;
    }

    DWORD status = 0;
    DWORD status_sz = sizeof(status);
    ::WinHttpQueryHeaders(hreq.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz, WINHTTP_NO_HEADER_INDEX);
    resp.status_code = static_cast<int32_t>(status);

    for (;;) {
        DWORD avail = 0;
        if (!::WinHttpQueryDataAvailable(hreq.h, &avail) || avail == 0) break;
        std::string chunk(avail, '\0');
        DWORD read_now = 0;
        if (!::WinHttpReadData(hreq.h, chunk.data(), avail, &read_now) || read_now == 0) break;
        resp.body.append(chunk.data(), read_now);
        if (resp.body.size() > 64u * 1024u * 1024u) break;
    }
    return resp;
#else
    (void)req;
    resp.error = "当前平台暂未内置 HTTPS 传输，请使用命令行或自定义传输";
    return resp;
#endif
}

GitHttpResponse invoke_http(const GitHttpRequest& req, const GitHttpTransportFn& transport) {
    return transport ? transport(req) : default_http_request(req);
}

std::string json_str(yyjson_val* obj, const char* key) {
    if (!yyjson_is_obj(obj)) return {};
    yyjson_val* v = yyjson_obj_get(obj, key);
    return yyjson_is_str(v) ? std::string(yyjson_get_str(v)) : std::string{};
}

bool json_bool(yyjson_val* obj, const char* key, bool fallback) {
    if (!yyjson_is_obj(obj)) return fallback;
    yyjson_val* v = yyjson_obj_get(obj, key);
    return yyjson_is_bool(v) ? yyjson_get_bool(v) : fallback;
}

std::string extract_api_error(const GitHttpResponse& resp, std::string_view fallback) {
    if (!resp.error.empty()) return resp.error;
    if (!resp.body.empty()) {
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
            yyjson_read(resp.body.data(), resp.body.size(), 0), yyjson_doc_free);
        if (doc) {
            yyjson_val* root = yyjson_doc_get_root(doc.get());
            std::string msg = json_str(root, "message");
            if (msg.empty()) msg = json_str(root, "error_description");
            if (msg.empty()) msg = json_str(root, "error");
            if (!msg.empty()) {
                return std::string(fallback) + " (HTTP " + std::to_string(resp.status_code) + "): " + msg;
            }
        }
    }
    return std::string(fallback) + " (HTTP " + std::to_string(resp.status_code) + ")";
}


} // namespace git_hosting_detail

using namespace git_hosting_detail;

namespace {

std::string protect_token_for_disk(const std::string& plain) {
    if (plain.empty()) return {};
#ifdef _WIN32
    DATA_BLOB in_blob{};
    in_blob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(plain.data()));
    in_blob.cbData = static_cast<DWORD>(plain.size());
    DATA_BLOB out_blob{};
    if (::CryptProtectData(&in_blob, L"EasyLensGitToken", nullptr, nullptr, nullptr,
                           CRYPTPROTECT_UI_FORBIDDEN, &out_blob)) {
        std::string b64 = "dpapi:" + base64_encode(out_blob.pbData, out_blob.cbData);
        ::LocalFree(out_blob.pbData);
        return b64;
    }
#endif
    return "b64:" + base64_encode(reinterpret_cast<const uint8_t*>(plain.data()), plain.size());
}

std::string unprotect_token_from_disk(std::string_view stored) {
    if (stored.empty()) return {};
#ifdef _WIN32
    if (stored.starts_with("dpapi:")) {
        const auto raw = base64_decode(stored.substr(6));
        if (raw.empty()) return {};
        DATA_BLOB in_blob{};
        in_blob.pbData = const_cast<BYTE*>(raw.data());
        in_blob.cbData = static_cast<DWORD>(raw.size());
        DATA_BLOB out_blob{};
        if (::CryptUnprotectData(&in_blob, nullptr, nullptr, nullptr, nullptr,
                                 CRYPTPROTECT_UI_FORBIDDEN, &out_blob)) {
            std::string plain(reinterpret_cast<const char*>(out_blob.pbData), out_blob.cbData);
            ::SecureZeroMemory(out_blob.pbData, out_blob.cbData);
            ::LocalFree(out_blob.pbData);
            return plain;
        }
        return {};
    }
#endif
    if (stored.starts_with("b64:")) {
        const auto raw = base64_decode(stored.substr(4));
        return std::string(reinterpret_cast<const char*>(raw.data()), raw.size());
    }
    return {};
}

} // namespace

std::string resolve_git_accounts_path(const std::string& path_override_utf8) {
    if (!path_override_utf8.empty()) return path_override_utf8;
    const fs::path settings = utf8_to_fs_path(resolve_ide_settings_path());
    if (settings.has_parent_path()) {
        return fs_path_to_utf8(settings.parent_path() / "git_accounts.json");
    }
    return "git_accounts.json";
}

GitAccountStore load_git_accounts(const std::string& path_override_utf8) {
    GitAccountStore store;
    store.github.kind = GitHostKind::GitHub;
    store.gitee.kind = GitHostKind::Gitee;

    const std::string env_cid = ec::platform::env_get("EASYLENS_GITHUB_CLIENT_ID");
    if (!env_cid.empty()) store.github_oauth_client_id = trim_copy(env_cid);

    const fs::path path = utf8_to_fs_path(resolve_git_accounts_path(path_override_utf8));
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return store;
    const std::string raw((std::istreambuf_iterator<char>(ifs)), {});
    if (raw.empty()) return store;

    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read(raw.data(), raw.size(), 0), yyjson_doc_free);
    if (!doc) return store;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return store;

    auto read_acct = [](yyjson_val* obj, GitHostKind k, GitHostAccount& out) {
        out.kind = k;
        if (!yyjson_is_obj(obj)) return;
        out.username = json_str(obj, "username");
        out.display_name = json_str(obj, "displayName");
        out.email = json_str(obj, "email");
        out.token = unprotect_token_from_disk(json_str(obj, "tokenEnc"));
        out.connected = !out.token.empty() && !out.username.empty();
    };
    read_acct(yyjson_obj_get(root, "github"), GitHostKind::GitHub, store.github);
    read_acct(yyjson_obj_get(root, "gitee"), GitHostKind::Gitee, store.gitee);
    const std::string saved_cid = json_str(root, "githubOAuthClientId");
    if (!saved_cid.empty()) store.github_oauth_client_id = saved_cid;
    return store;
}

bool save_git_accounts(const GitAccountStore& store,
                       std::string* out_error,
                       const std::string& path_override_utf8) {
    if (out_error) out_error->clear();
    const fs::path path = utf8_to_fs_path(resolve_git_accounts_path(path_override_utf8));
    std::error_code ec;
    if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);

    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> mdoc(
        yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);
    yyjson_mut_obj_add_int(mdoc.get(), root, "version", 1);
    if (!store.github_oauth_client_id.empty()) {
        yyjson_mut_obj_add_strcpy(mdoc.get(), root, "githubOAuthClientId",
                                  store.github_oauth_client_id.c_str());
    }

    auto write_acct = [&](const char* key, const GitHostAccount& a) {
        yyjson_mut_val* obj = yyjson_mut_obj(mdoc.get());
        yyjson_mut_obj_add_strcpy(mdoc.get(), obj, "username", a.username.c_str());
        yyjson_mut_obj_add_strcpy(mdoc.get(), obj, "displayName", a.display_name.c_str());
        yyjson_mut_obj_add_strcpy(mdoc.get(), obj, "email", a.email.c_str());
        const std::string enc = a.connected ? protect_token_for_disk(a.token) : std::string{};
        yyjson_mut_obj_add_strcpy(mdoc.get(), obj, "tokenEnc", enc.c_str());
        yyjson_mut_obj_add_val(mdoc.get(), root, key, obj);
    };
    write_acct("github", store.github);
    write_acct("gitee", store.gitee);

    size_t len = 0;
    std::unique_ptr<char, decltype(&std::free)> json(
        yyjson_mut_write(mdoc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, &len), std::free);
    if (!json) {
        if (out_error) *out_error = "序列化 Git 账号配置失败";
        return false;
    }

    const fs::path tmp = path.parent_path() / (path.filename().wstring() + L".tmp");
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            if (out_error) *out_error = "无法写入账号配置文件";
            return false;
        }
        ofs.write(json.get(), static_cast<std::streamsize>(len));
        if (!ofs) {
            if (out_error) *out_error = "写入账号配置文件失败";
            return false;
        }
    }
#ifndef _WIN32
    ::chmod(fs_path_to_utf8(tmp).c_str(), 0600);
#endif
    fs::rename(tmp, path, ec);
    if (ec) {
        ec.clear();
        fs::remove(path, ec);
        ec.clear();
        fs::rename(tmp, path, ec);
        if (ec) {
            if (out_error) *out_error = "替换账号配置文件失败：" + ec.message();
            return false;
        }
    }
    return true;
}

GitAuthCredential resolve_git_credential_for_url(const GitAccountStore& store,
                                                 std::string_view remote_url) {
    const GitHostKind kind = detect_git_host_from_url(remote_url);
    if (kind == GitHostKind::GitHub && store.github.connected && !store.github.token.empty()) {
        return {
            git_host_origin_prefix(GitHostKind::GitHub),
            store.github.username.empty() ? "x-access-token" : store.github.username,
            store.github.token,
        };
    }
    if (kind == GitHostKind::Gitee && store.gitee.connected && !store.gitee.token.empty()) {
        return {
            git_host_origin_prefix(GitHostKind::Gitee),
            store.gitee.username,
            store.gitee.token,
        };
    }
    return {};
}

bool verify_git_host_token(GitHostKind host,
                           const std::string& token,
                           GitHostAccount& out_account,
                           std::string& out_error,
                           const GitHttpTransportFn& transport) {
    out_error.clear();
    const std::string tok = trim_copy(token);
    if (tok.empty() || contains_crlf(tok)) {
        out_error = "令牌为空或包含非法换行符";
        return false;
    }

    GitHttpRequest req;
    req.method = "GET";
    if (host == GitHostKind::GitHub) {
        req.url = "https://api.github.com/user";
        req.headers = {
            {"Authorization", "Bearer " + tok},
            {"Accept", "application/vnd.github+json"},
            {"X-GitHub-Api-Version", "2022-11-28"},
            {"User-Agent", "EasyLens-IDE"},
        };
    } else if (host == GitHostKind::Gitee) {
        req.url = "https://gitee.com/api/v5/user?access_token=" + url_encode(tok);
        req.headers = {
            {"Accept", "application/json"},
            {"User-Agent", "EasyLens-IDE"},
        };
    } else {
        out_error = "不支持的托管平台";
        return false;
    }

    const GitHttpResponse resp = invoke_http(req, transport);
    if (resp.status_code != 200) {
        out_error = extract_api_error(resp, "验证令牌失败");
        return false;
    }

    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read(resp.body.data(), resp.body.size(), 0), yyjson_doc_free);
    if (!doc) {
        out_error = "解析用户信息 JSON 失败";
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    const std::string login = json_str(root, "login");
    if (login.empty()) {
        out_error = "服务器未返回有效用户名";
        return false;
    }
    out_account.kind = host;
    out_account.username = login;
    out_account.display_name = json_str(root, "name");
    if (out_account.display_name.empty()) out_account.display_name = login;
    out_account.email = json_str(root, "email");
    out_account.token = tok;
    out_account.connected = true;
    return true;
}

bool list_git_host_repos(const GitHostAccount& account,
                         std::vector<GitRemoteRepo>& out_repos,
                         std::string& out_error,
                         const GitHttpTransportFn& transport) {
    out_repos.clear();
    out_error.clear();
    if (!account.connected || account.token.empty()) {
        out_error = "请先登录对应的托管平台账号";
        return false;
    }

    GitHttpRequest req;
    req.method = "GET";
    if (account.kind == GitHostKind::GitHub) {
        req.url = "https://api.github.com/user/repos?sort=updated&per_page=100&affiliation=owner,collaborator";
        req.headers = {
            {"Authorization", "Bearer " + account.token},
            {"Accept", "application/vnd.github+json"},
            {"X-GitHub-Api-Version", "2022-11-28"},
            {"User-Agent", "EasyLens-IDE"},
        };
    } else if (account.kind == GitHostKind::Gitee) {
        req.url = "https://gitee.com/api/v5/user/repos?sort=updated&direction=desc&per_page=100&access_token=" +
                  url_encode(account.token);
        req.headers = {
            {"Accept", "application/json"},
            {"User-Agent", "EasyLens-IDE"},
        };
    } else {
        out_error = "不支持的托管平台";
        return false;
    }

    const GitHttpResponse resp = invoke_http(req, transport);
    if (resp.status_code != 200) {
        out_error = extract_api_error(resp, "拉取仓库列表失败");
        return false;
    }

    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read(resp.body.data(), resp.body.size(), 0), yyjson_doc_free);
    if (!doc) {
        out_error = "解析仓库列表 JSON 失败";
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_arr(root)) {
        out_error = "仓库列表格式异常";
        return false;
    }
    size_t idx = 0, max = 0;
    yyjson_val* item = nullptr;
    yyjson_arr_foreach(root, idx, max, item) {
        if (!yyjson_is_obj(item)) continue;
        GitRemoteRepo r;
        r.host = account.kind;
        r.name = json_str(item, "name");
        r.full_name = json_str(item, "full_name");
        r.description = json_str(item, "description");
        r.clone_url = json_str(item, "clone_url");
        if (r.clone_url.empty()) r.clone_url = json_str(item, "html_url");
        if (!r.clone_url.empty() && !r.clone_url.ends_with(".git")) r.clone_url += ".git";
        r.html_url = json_str(item, "html_url");
        r.default_branch = json_str(item, "default_branch");
        if (r.default_branch.empty()) r.default_branch = "main";
        r.is_private = json_bool(item, "private", false);
        r.updated_at = json_str(item, "updated_at");
        if (!r.name.empty()) out_repos.push_back(std::move(r));
    }
    return true;
}

bool create_git_host_repo(const GitHostAccount& account,
                          const std::string& repo_name,
                          const std::string& description,
                          bool is_private,
                          GitRemoteRepo& out_repo,
                          std::string& out_error,
                          const GitHttpTransportFn& transport) {
    out_error.clear();
    const std::string rn = trim_copy(repo_name);
    if (!account.connected || account.token.empty()) {
        out_error = "请先登录对应的托管平台账号";
        return false;
    }
    if (rn.empty()) {
        out_error = "仓库名称不能为空";
        return false;
    }

    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> mdoc(
        yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "name", rn.c_str());
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "description", description.c_str());
    yyjson_mut_obj_add_bool(mdoc.get(), root, "private", is_private);
    yyjson_mut_obj_add_bool(mdoc.get(), root, "auto_init", false);
    if (account.kind == GitHostKind::Gitee) {
        yyjson_mut_obj_add_strcpy(mdoc.get(), root, "access_token", account.token.c_str());
    }
    size_t blen = 0;
    std::unique_ptr<char, decltype(&std::free)> body_ptr(
        yyjson_mut_write(mdoc.get(), 0, &blen), std::free);
    if (!body_ptr) {
        out_error = "构造建库请求失败";
        return false;
    }

    GitHttpRequest req;
    req.method = "POST";
    req.body.assign(body_ptr.get(), blen);
    if (account.kind == GitHostKind::GitHub) {
        req.url = "https://api.github.com/user/repos";
        req.headers = {
            {"Authorization", "Bearer " + account.token},
            {"Accept", "application/vnd.github+json"},
            {"Content-Type", "application/json; charset=utf-8"},
            {"X-GitHub-Api-Version", "2022-11-28"},
            {"User-Agent", "EasyLens-IDE"},
        };
    } else if (account.kind == GitHostKind::Gitee) {
        req.url = "https://gitee.com/api/v5/user/repos";
        req.headers = {
            {"Accept", "application/json"},
            {"Content-Type", "application/json; charset=utf-8"},
            {"User-Agent", "EasyLens-IDE"},
        };
    } else {
        out_error = "不支持的托管平台";
        return false;
    }

    const GitHttpResponse resp = invoke_http(req, transport);
    if (resp.status_code != 200 && resp.status_code != 201) {
        out_error = extract_api_error(resp, "创建远程仓库失败");
        return false;
    }

    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read(resp.body.data(), resp.body.size(), 0), yyjson_doc_free);
    if (!doc) {
        out_error = "解析建库响应 JSON 失败";
        return false;
    }
    yyjson_val* rroot = yyjson_doc_get_root(doc.get());
    out_repo.host = account.kind;
    out_repo.name = json_str(rroot, "name");
    out_repo.full_name = json_str(rroot, "full_name");
    out_repo.description = json_str(rroot, "description");
    out_repo.clone_url = json_str(rroot, "clone_url");
    out_repo.html_url = json_str(rroot, "html_url");
    if (out_repo.clone_url.empty() && !out_repo.html_url.empty()) {
        out_repo.clone_url = out_repo.html_url;
        if (!out_repo.clone_url.ends_with(".git")) out_repo.clone_url += ".git";
    }
    out_repo.default_branch = json_str(rroot, "default_branch");
    if (out_repo.default_branch.empty()) out_repo.default_branch = "main";
    out_repo.is_private = json_bool(rroot, "private", is_private);
    return !out_repo.clone_url.empty();
}

GitHubDeviceFlowStart start_github_device_flow(const std::string& client_id,
                                               const GitHttpTransportFn& transport) {
    GitHubDeviceFlowStart out;
    const std::string cid = trim_copy(client_id);
    if (cid.empty()) {
        out.error = "未配置 GitHub OAuth Client ID（可直接使用个人访问令牌 PAT 登录）";
        return out;
    }
    GitHttpRequest req;
    req.method = "POST";
    req.url = "https://github.com/login/device/code";
    req.headers = {
        {"Accept", "application/json"},
        {"Content-Type", "application/x-www-form-urlencoded"},
        {"User-Agent", "EasyLens-IDE"},
    };
    req.body = "client_id=" + url_encode(cid) + "&scope=" + url_encode("repo read:user user:email");
    const GitHttpResponse resp = invoke_http(req, transport);
    if (resp.status_code != 200) {
        out.error = extract_api_error(resp, "发起 GitHub 设备授权失败");
        return out;
    }
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read(resp.body.data(), resp.body.size(), 0), yyjson_doc_free);
    if (!doc) {
        out.error = "解析设备授权响应失败";
        return out;
    }
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    out.device_code = json_str(root, "device_code");
    out.user_code = json_str(root, "user_code");
    out.verification_uri = json_str(root, "verification_uri");
    if (yyjson_val* v = yyjson_obj_get(root, "expires_in"); yyjson_is_int(v))
        out.expires_in = static_cast<int32_t>(yyjson_get_sint(v));
    if (yyjson_val* v = yyjson_obj_get(root, "interval"); yyjson_is_int(v))
        out.interval_sec = std::max<int32_t>(2, static_cast<int32_t>(yyjson_get_sint(v)));
    out.ok = !out.device_code.empty() && !out.user_code.empty() && !out.verification_uri.empty();
    if (!out.ok) out.error = extract_api_error(resp, "设备授权响应字段不完整");
    return out;
}

bool poll_github_device_token(const std::string& client_id,
                              const std::string& device_code,
                              std::string& out_access_token,
                              bool& out_pending,
                              std::string& out_error,
                              const GitHttpTransportFn& transport) {
    out_access_token.clear();
    out_pending = false;
    out_error.clear();
    GitHttpRequest req;
    req.method = "POST";
    req.url = "https://github.com/login/oauth/access_token";
    req.headers = {
        {"Accept", "application/json"},
        {"Content-Type", "application/x-www-form-urlencoded"},
        {"User-Agent", "EasyLens-IDE"},
    };
    req.body = "client_id=" + url_encode(trim_copy(client_id)) +
               "&device_code=" + url_encode(trim_copy(device_code)) +
               "&grant_type=" + url_encode("urn:ietf:params:oauth:grant-type:device_code");
    const GitHttpResponse resp = invoke_http(req, transport);
    if (resp.status_code != 200) {
        out_error = extract_api_error(resp, "轮询 GitHub 授权结果失败");
        return false;
    }
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read(resp.body.data(), resp.body.size(), 0), yyjson_doc_free);
    if (!doc) {
        out_error = "解析授权令牌响应失败";
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    const std::string tok = json_str(root, "access_token");
    if (!tok.empty()) {
        out_access_token = tok;
        return true;
    }
    const std::string err = json_str(root, "error");
    if (err == "authorization_pending" || err == "slow_down") {
        out_pending = true;
        return false;
    }
    out_error = extract_api_error(resp, "GitHub 授权未完成");
    return false;
}

const char* git_host_token_create_url(GitHostKind host) noexcept {
    switch (host) {
        case GitHostKind::GitHub:
            return "https://github.com/settings/tokens/new?scopes=repo,read:user&description=EasyLens+IDE";
        case GitHostKind::Gitee:
            return "https://gitee.com/profile/personal_access_tokens/new";
        default:
            return "";
    }
}

bool compute_file_sha256_hex(const std::string& file_path_utf8,
                             std::string& out_hex_upper,
                             uint64_t& out_size,
                             std::string& out_error) {
    out_hex_upper.clear();
    out_size = 0;
    out_error.clear();
    if (file_path_utf8.empty()) {
        out_error = "文件路径为空";
        return false;
    }
    std::ifstream ifs(utf8_to_fs_path(file_path_utf8), std::ios::binary);
    if (!ifs) {
        out_error = "无法打开文件：" + file_path_utf8;
        return false;
    }
#ifdef _WIN32
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (::BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        out_error = "初始化 SHA-256 算法失败";
        return false;
    }
    DWORD hash_len = 0, cb_res = 0;
    ::BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hash_len), sizeof(hash_len), &cb_res, 0);
    if (hash_len == 0 || ::BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) != 0) {
        ::BCryptCloseAlgorithmProvider(alg, 0);
        out_error = "创建 SHA-256 句柄失败";
        return false;
    }
    std::vector<uint8_t> buf(65536);
    while (ifs) {
        ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = ifs.gcount();
        if (got > 0) {
            out_size += static_cast<uint64_t>(got);
            if (::BCryptHashData(hash, buf.data(), static_cast<ULONG>(got), 0) != 0) {
                ::BCryptDestroyHash(hash);
                ::BCryptCloseAlgorithmProvider(alg, 0);
                out_error = "计算 SHA-256 失败";
                return false;
            }
        }
    }
    std::vector<uint8_t> digest(hash_len);
    const NTSTATUS fin = ::BCryptFinishHash(hash, digest.data(), hash_len, 0);
    ::BCryptDestroyHash(hash);
    ::BCryptCloseAlgorithmProvider(alg, 0);
    if (fin != 0) {
        out_error = "完成 SHA-256 计算失败";
        return false;
    }
    static constexpr char kHex[] = "0123456789ABCDEF";
    out_hex_upper.reserve(digest.size() * 2);
    for (uint8_t b : digest) {
        out_hex_upper.push_back(kHex[(b >> 4) & 0xFu]);
        out_hex_upper.push_back(kHex[b & 0xFu]);
    }
    return true;
#else
    out_error = "当前平台暂未实现 SHA-256 文件摘要";
    return false;
#endif
}

} // namespace easycore_ide::core
