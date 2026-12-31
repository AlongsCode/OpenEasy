#include "ide_core/ide_git_hosting.hpp"

#include "ide_core/ide_project_store.hpp"
#include "ide_core/ide_settings.hpp"
#include "platform/ec_platform_cpp.h"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>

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
#include <ctime>
#include <thread>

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

bool json_bool(yyjson_val* obj, const char* key, bool fallback = false) {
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

namespace {

std::string today_iso_date() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &tt);
#else
    localtime_r(&tt, &tm_buf);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d",
                  tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday);
    return buf;
}

std::string upper_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return s;
}

std::string kind_subdir(std::string_view kind) {
    if (kind == "compiled-module") return "modules";
    if (kind == "source-module") return "modules";
    if (kind == "edk-lib") return "libs";
    if (kind == "ai-skill") return "skills";
    return "projects";
}

const char* kind_display_zh(std::string_view kind) {
    if (kind == "compiled-module") return "成品模块 (.ec)";
    if (kind == "source-module") return "开源源码模块";
    if (kind == "edk-lib") return "EDK 支持库";
    if (kind == "ai-skill") return "AI 技能包 (SKILL.md)";
    return "开源源码工程 (e26)";
}

std::vector<std::pair<std::string, std::string>> github_headers(const std::string& token, bool with_json_body = false) {
    std::vector<std::pair<std::string, std::string>> h = {
        {"Authorization", "Bearer " + token},
        {"Accept", "application/vnd.github+json"},
        {"X-GitHub-Api-Version", "2022-11-28"},
        {"User-Agent", "EasyLens-IDE"},
    };
    if (with_json_body) h.emplace_back("Content-Type", "application/json; charset=utf-8");
    return h;
}

} // namespace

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

std::string sanitize_registry_pkg_id(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    bool prev_dash = false;
    for (unsigned char c : raw) {
        if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
            prev_dash = false;
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') {
            out.push_back(static_cast<char>(c));
            prev_dash = false;
        } else if (c == '-' || c == ' ' || c == '.') {
            if (!out.empty() && !prev_dash) {
                out.push_back('-');
                prev_dash = true;
            }
        }
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    if (out.size() > 48) out.resize(48);
    return out;
}

std::string build_registry_manifest_json(const GitRegistrySubmission& sub,
                                         std::string_view existing_json) {
    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> mdoc(
        yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);

    const std::string today = today_iso_date();
    const std::string sha_upper = upper_ascii(trim_copy(sub.artifact_sha256));
    const std::string skill_sha_upper = upper_ascii(trim_copy(sub.skill_sha256));

    yyjson_mut_obj_add_int(mdoc.get(), root, "schema", 1);
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "id", sub.id.c_str());
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "display", sub.display_name.c_str());
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "kind", sub.kind.c_str());
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "owner", sub.owner.c_str());
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "author", sub.owner.c_str());
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "license", sub.license.empty() ? "MIT" : sub.license.c_str());
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "category", sub.category.empty() ? "通用" : sub.category.c_str());
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "description", sub.description.c_str());
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "repo_url", sub.repo_url.c_str());
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "host", sub.host == GitHostKind::Gitee ? "gitee" : "github");
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "latest", sub.version.c_str());
    yyjson_mut_obj_add_strcpy(mdoc.get(), root, "updated_at", today.c_str());
    yyjson_mut_obj_add_bool(mdoc.get(), root, "yanked", false);

    yyjson_mut_val* versions = yyjson_mut_arr(mdoc.get());
    // 合并旧版本列表（移除与当前 version 同号的旧记录，最新放最前）
    auto add_ver = [&](const std::string& ver, const std::string& sha, const std::string& entry,
                       const std::string& art_url, const std::string& art_sha, uint64_t art_sz,
                       const std::string& mirror, const std::string& sk_url, const std::string& sk_sha,
                       const std::string& date_str) {
        yyjson_mut_val* v = yyjson_mut_obj(mdoc.get());
        yyjson_mut_obj_add_strcpy(mdoc.get(), v, "version", ver.c_str());
        yyjson_mut_obj_add_strcpy(mdoc.get(), v, "commit", sha.c_str());
        if (!entry.empty()) yyjson_mut_obj_add_strcpy(mdoc.get(), v, "entry", entry.c_str());
        if (!art_url.empty()) yyjson_mut_obj_add_strcpy(mdoc.get(), v, "artifact_url", art_url.c_str());
        if (!art_sha.empty()) yyjson_mut_obj_add_strcpy(mdoc.get(), v, "artifact_sha256", art_sha.c_str());
        if (art_sz > 0) yyjson_mut_obj_add_uint(mdoc.get(), v, "artifact_size", art_sz);
        if (!mirror.empty()) yyjson_mut_obj_add_strcpy(mdoc.get(), v, "mirror_url", mirror.c_str());
        if (!sk_url.empty()) yyjson_mut_obj_add_strcpy(mdoc.get(), v, "skill_url", sk_url.c_str());
        if (!sk_sha.empty()) yyjson_mut_obj_add_strcpy(mdoc.get(), v, "skill_sha256", sk_sha.c_str());
        yyjson_mut_obj_add_strcpy(mdoc.get(), v, "date", date_str.c_str());
        yyjson_mut_arr_append(versions, v);
    };
    add_ver(sub.version, sub.commit_sha, sub.entry_path, sub.artifact_url, sha_upper, sub.artifact_size,
            "", trim_copy(sub.skill_url), skill_sha_upper, today);

    if (!existing_json.empty()) {
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> old_doc(
            yyjson_read(existing_json.data(), existing_json.size(), 0), yyjson_doc_free);
        if (old_doc) {
            yyjson_val* old_root = yyjson_doc_get_root(old_doc.get());
            yyjson_val* old_vers = yyjson_obj_get(old_root, "versions");
            if (yyjson_is_arr(old_vers)) {
                size_t idx = 0, max = 0;
                yyjson_val* item = nullptr;
                yyjson_arr_foreach(old_vers, idx, max, item) {
                    const std::string ov = json_str(item, "version");
                    if (ov.empty() || ov == sub.version) continue;
                    uint64_t osz = 0;
                    if (yyjson_val* sv = yyjson_obj_get(item, "artifact_size"); yyjson_is_uint(sv)) osz = yyjson_get_uint(sv);
                    add_ver(ov, json_str(item, "commit"), json_str(item, "entry"),
                            json_str(item, "artifact_url"), json_str(item, "artifact_sha256"),
                            osz, json_str(item, "mirror_url"),
                            json_str(item, "skill_url"), json_str(item, "skill_sha256"),
                            json_str(item, "date"));
                }
            }
        }
    }
    yyjson_mut_obj_add_val(mdoc.get(), root, "versions", versions);

    size_t len = 0;
    std::unique_ptr<char, decltype(&std::free)> out_ptr(
        yyjson_mut_write(mdoc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, &len), std::free);
    if (!out_ptr) return {};
    std::string res(out_ptr.get(), len);
    res.push_back('\n');
    return res;
}

bool submit_registry_pr(const GitHostAccount& account,
                        const GitRegistrySubmission& sub,
                        std::string& out_pr_url,
                        std::string& out_error,
                        const GitHttpTransportFn& transport) {
    out_pr_url.clear();
    out_error.clear();
    if (!account.connected || account.token.empty() || account.username.empty()) {
        out_error = "请先在「账号」中登录 GitHub 或 Gitee 账号";
        return false;
    }
    if (sub.id.empty() || sub.version.empty() || sub.repo_url.empty()) {
        out_error = "包标识、版本号与源仓库地址均不能为空";
        return false;
    }
    if (sub.kind == "compiled-module" && (sub.artifact_sha256.size() != 64 || sub.artifact_url.empty())) {
        out_error = "成品模块必须提供有效的下载链接与 64 位 SHA-256 校验值";
        return false;
    }
    if (sub.kind == "ai-skill" && sub.skill_url.empty() && sub.commit_sha.size() < 7) {
        out_error = "AI 技能包投稿必须提供 SKILL.md 直链或锁定 Git Commit SHA";
        return false;
    }
    if (sub.kind != "compiled-module" && sub.kind != "ai-skill" && sub.commit_sha.size() < 7) {
        out_error = "源码投稿必须锁定明确的 Git Commit SHA（请先提交并推送）";
        return false;
    }

    const std::string reg_owner = sub.registry_owner.empty() ? kDefaultRegistryOwner : sub.registry_owner;
    const std::string reg_repo  = sub.registry_repo.empty() ? kDefaultRegistryRepo : sub.registry_repo;
    const std::string sub_dir   = kind_subdir(sub.kind);
    const std::string owner_slug = sanitize_registry_pkg_id(account.username);
    const std::string pkg_slug   = sanitize_registry_pkg_id(sub.id);
    const std::string rel_path   = "packages/" + sub_dir + "/" +
                                   (owner_slug.empty() ? pkg_slug : (owner_slug + "--" + pkg_slug)) + ".json";
    const std::string stamp = std::to_string(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
    const std::string branch_name = "submit-" + pkg_slug + "-" + sanitize_registry_pkg_id(sub.version) + "-" +
                                    stamp.substr(stamp.size() > 6 ? stamp.size() - 6 : 0);

    GitRegistrySubmission effective = sub;
    effective.id = pkg_slug;
    effective.owner = account.username;
    effective.host = account.kind;

    const std::string pr_title = std::string("[投稿] ") + sub.display_name + " (" + pkg_slug + " v" + sub.version + ")";
    std::ostringstream pr_body;
    pr_body << "### 社区包管理审核投稿（由易镜 IDE 自动生成）\n\n"
            << "- **包标识**：`" << pkg_slug << "`\n"
            << "- **名称**：" << sub.display_name << "\n"
            << "- **类型**：" << kind_display_zh(sub.kind) << " (`" << sub.kind << "`)\n"
            << "- **版本**：`" << sub.version << "`\n"
            << "- **协议**：" << (sub.license.empty() ? "MIT" : sub.license) << "\n"
            << "- **源仓库**：" << sub.repo_url << "\n";
    if (!sub.commit_sha.empty()) pr_body << "- **锁定 Commit**：`" << sub.commit_sha << "`\n";
    if (!sub.entry_path.empty()) pr_body << "- **入口文件**：`" << sub.entry_path << "`\n";
    if (!sub.artifact_url.empty()) pr_body << "- **成品直链**：" << sub.artifact_url << "\n";
    if (!sub.artifact_sha256.empty()) pr_body << "- **SHA-256**：`" << upper_ascii(sub.artifact_sha256) << "`\n";
    if (!sub.skill_url.empty()) pr_body << "- **AI 技能说明 (`SKILL.md`)**：" << sub.skill_url << "\n";
    if (!sub.skill_sha256.empty()) pr_body << "- **SKILL SHA-256**：`" << upper_ascii(sub.skill_sha256) << "`\n";
    pr_body << "\n> " << sub.description << "\n";

    auto make_json_str = [](const std::function<void(yyjson_mut_doc*, yyjson_mut_val*)>& fn) -> std::string {
        std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> d(
            yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
        yyjson_mut_val* r = yyjson_mut_obj(d.get());
        yyjson_mut_doc_set_root(d.get(), r);
        fn(d.get(), r);
        size_t len = 0;
        std::unique_ptr<char, decltype(&std::free)> p(yyjson_mut_write(d.get(), 0, &len), std::free);
        return p ? std::string(p.get(), len) : std::string{};
    };

    if (account.kind == GitHostKind::GitHub) {
        // 1. 获取上游注册表仓默认分支
        GitHttpRequest r_repo{"GET", "https://api.github.com/repos/" + reg_owner + "/" + reg_repo,
                              github_headers(account.token), {}};
        const auto resp_repo = invoke_http(r_repo, transport);
        if (resp_repo.status_code != 200) {
            out_error = extract_api_error(resp_repo, "无法访问官方包管理注册表仓库 " + reg_owner + "/" + reg_repo);
            return false;
        }
        std::string base_branch = "main";
        {
            std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> d(
                yyjson_read(resp_repo.body.data(), resp_repo.body.size(), 0), yyjson_doc_free);
            if (d) {
                const std::string db = json_str(yyjson_doc_get_root(d.get()), "default_branch");
                if (!db.empty()) base_branch = db;
            }
        }

        // 2. 获取上游 base_branch 最新 SHA 与可能存在的旧包清单（用于更新版本保留历史）
        std::string existing_json;
        {
            GitHttpRequest r_old{"GET",
                "https://api.github.com/repos/" + reg_owner + "/" + reg_repo + "/contents/" + rel_path + "?ref=" + url_encode(base_branch),
                github_headers(account.token), {}};
            const auto resp_old = invoke_http(r_old, transport);
            if (resp_old.status_code == 200) {
                std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> d(
                    yyjson_read(resp_old.body.data(), resp_old.body.size(), 0), yyjson_doc_free);
                if (d) {
                    const std::string b64 = json_str(yyjson_doc_get_root(d.get()), "content");
                    const auto dec = base64_decode(b64);
                    existing_json.assign(reinterpret_cast<const char*>(dec.data()), dec.size());
                }
            }
        }
        const std::string manifest_text = build_registry_manifest_json(effective, existing_json);
        if (manifest_text.empty()) {
            out_error = "构造包清单 JSON 失败";
            return false;
        }

        // 3. Fork 官方注册表仓（若当前账号就是官方仓库 owner 则直接在同仓建分支）
        std::string fork_owner = account.username;
        std::string fork_repo = reg_repo;
        const bool is_same_owner = (upper_ascii(account.username) == upper_ascii(reg_owner));
        if (!is_same_owner) {
            GitHttpRequest r_fork{"POST", "https://api.github.com/repos/" + reg_owner + "/" + reg_repo + "/forks",
                                  github_headers(account.token, true), "{}"};
            const auto resp_fork = invoke_http(r_fork, transport);
            if (resp_fork.status_code != 200 && resp_fork.status_code != 201 && resp_fork.status_code != 202) {
                out_error = extract_api_error(resp_fork, "Fork 注册表仓库失败（请确认令牌勾选了 repo/public_repo 权限）");
                return false;
            }
            std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> d(
                yyjson_read(resp_fork.body.data(), resp_fork.body.size(), 0), yyjson_doc_free);
            if (d) {
                const std::string fn = json_str(yyjson_doc_get_root(d.get()), "name");
                if (!fn.empty()) fork_repo = fn;
            }
            // 若开发者之前已 Fork 过旧版本，顺手同步上游默认分支，避免后续发版更新产生陈旧基线冲突
            const std::string sync_body = make_json_str([&](yyjson_mut_doc* d, yyjson_mut_val* r) {
                yyjson_mut_obj_add_strcpy(d, r, "branch", base_branch.c_str());
            });
            GitHttpRequest r_sync{"POST",
                "https://api.github.com/repos/" + fork_owner + "/" + fork_repo + "/merge-upstream",
                github_headers(account.token, true), sync_body};
            (void)invoke_http(r_sync, transport);
        }

        // 4. 获取 fork 的 base_branch ref SHA（新 Fork 可能需要等待 1~4 秒就绪）
        std::string base_sha;
        for (int attempt = 0; attempt < 5; ++attempt) {
            GitHttpRequest r_ref{"GET",
                "https://api.github.com/repos/" + fork_owner + "/" + fork_repo + "/git/ref/heads/" + url_encode(base_branch),
                github_headers(account.token), {}};
            const auto resp_ref = invoke_http(r_ref, transport);
            if (resp_ref.status_code == 200) {
                std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> d(
                    yyjson_read(resp_ref.body.data(), resp_ref.body.size(), 0), yyjson_doc_free);
                if (d) {
                    yyjson_val* obj = yyjson_obj_get(yyjson_doc_get_root(d.get()), "object");
                    base_sha = json_str(obj, "sha");
                }
                if (!base_sha.empty()) break;
            }
            if (!transport) std::this_thread::sleep_for(std::chrono::milliseconds(1200));
        }
        if (base_sha.empty()) {
            out_error = "等待 Fork 分支就绪超时，请稍后重试";
            return false;
        }

        // 5. 在 Fork 中创建提交分支
        {
            const std::string body = make_json_str([&](yyjson_mut_doc* d, yyjson_mut_val* r) {
                const std::string ref = "refs/heads/" + branch_name;
                yyjson_mut_obj_add_strcpy(d, r, "ref", ref.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "sha", base_sha.c_str());
            });
            GitHttpRequest r_br{"POST", "https://api.github.com/repos/" + fork_owner + "/" + fork_repo + "/git/refs",
                                github_headers(account.token, true), body};
            const auto resp_br = invoke_http(r_br, transport);
            if (resp_br.status_code != 200 && resp_br.status_code != 201) {
                out_error = extract_api_error(resp_br, "创建投稿分支失败");
                return false;
            }
        }

        // 6. 检查分支上是否已有该文件以取得 file_sha，然后 PUT 写入包清单 JSON
        std::string existing_file_sha;
        {
            GitHttpRequest r_chk{"GET",
                "https://api.github.com/repos/" + fork_owner + "/" + fork_repo + "/contents/" + rel_path + "?ref=" + url_encode(branch_name),
                github_headers(account.token), {}};
            const auto resp_chk = invoke_http(r_chk, transport);
            if (resp_chk.status_code == 200) {
                std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> d(
                    yyjson_read(resp_chk.body.data(), resp_chk.body.size(), 0), yyjson_doc_free);
                if (d) existing_file_sha = json_str(yyjson_doc_get_root(d.get()), "sha");
            }
        }
        {
            const std::string content_b64 = base64_encode(
                reinterpret_cast<const uint8_t*>(manifest_text.data()), manifest_text.size());
            const std::string commit_msg = "registry: submit " + pkg_slug + " v" + sub.version;
            const std::string body = make_json_str([&](yyjson_mut_doc* d, yyjson_mut_val* r) {
                yyjson_mut_obj_add_strcpy(d, r, "message", commit_msg.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "content", content_b64.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "branch", branch_name.c_str());
                if (!existing_file_sha.empty()) {
                    yyjson_mut_obj_add_strcpy(d, r, "sha", existing_file_sha.c_str());
                }
            });
            GitHttpRequest r_put{"PUT",
                "https://api.github.com/repos/" + fork_owner + "/" + fork_repo + "/contents/" + rel_path,
                github_headers(account.token, true), body};
            const auto resp_put = invoke_http(r_put, transport);
            if (resp_put.status_code != 200 && resp_put.status_code != 201) {
                out_error = extract_api_error(resp_put, "写入包清单 JSON 失败");
                return false;
            }
        }

        // 7. 向官方注册表仓创建 Pull Request
        {
            const std::string head_spec = is_same_owner ? branch_name : (fork_owner + ":" + branch_name);
            const std::string pr_body_s = pr_body.str();
            const std::string body = make_json_str([&](yyjson_mut_doc* d, yyjson_mut_val* r) {
                yyjson_mut_obj_add_strcpy(d, r, "title", pr_title.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "head", head_spec.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "base", base_branch.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "body", pr_body_s.c_str());
            });
            GitHttpRequest r_pr{"POST", "https://api.github.com/repos/" + reg_owner + "/" + reg_repo + "/pulls",
                                github_headers(account.token, true), body};
            const auto resp_pr = invoke_http(r_pr, transport);
            if (resp_pr.status_code != 200 && resp_pr.status_code != 201) {
                out_error = extract_api_error(resp_pr, "创建审核 PR 失败");
                return false;
            }
            std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> d(
                yyjson_read(resp_pr.body.data(), resp_pr.body.size(), 0), yyjson_doc_free);
            if (d) out_pr_url = json_str(yyjson_doc_get_root(d.get()), "html_url");
            return !out_pr_url.empty();
        }
    }

    if (account.kind == GitHostKind::Gitee) {
        // Gitee v5 OpenAPI 对称流程：Fork -> 建分支 -> 写文件 -> 提 PR
        const std::vector<std::pair<std::string, std::string>> gitee_hdrs = {
            {"Accept", "application/json"},
            {"Content-Type", "application/json; charset=utf-8"},
            {"User-Agent", "EasyLens-IDE"},
        };
        const bool is_same_owner = (upper_ascii(account.username) == upper_ascii(reg_owner));
        std::string fork_owner = account.username;
        std::string fork_repo = reg_repo;
        std::string base_branch = "master";

        {
            GitHttpRequest r_repo{"GET",
                "https://gitee.com/api/v5/repos/" + reg_owner + "/" + reg_repo + "?access_token=" + url_encode(account.token),
                {{"Accept", "application/json"}, {"User-Agent", "EasyLens-IDE"}}, {}};
            const auto resp_repo = invoke_http(r_repo, transport);
            if (resp_repo.status_code != 200) {
                out_error = extract_api_error(resp_repo, "无法访问 Gitee 包管理注册表仓 " + reg_owner + "/" + reg_repo);
                return false;
            }
            std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> d(
                yyjson_read(resp_repo.body.data(), resp_repo.body.size(), 0), yyjson_doc_free);
            if (d) {
                const std::string db = json_str(yyjson_doc_get_root(d.get()), "default_branch");
                if (!db.empty()) base_branch = db;
            }
        }

        if (!is_same_owner) {
            const std::string body = make_json_str([&](yyjson_mut_doc* d, yyjson_mut_val* r) {
                yyjson_mut_obj_add_strcpy(d, r, "access_token", account.token.c_str());
            });
            GitHttpRequest r_fork{"POST", "https://gitee.com/api/v5/repos/" + reg_owner + "/" + reg_repo + "/forks",
                                  gitee_hdrs, body};
            const auto resp_fork = invoke_http(r_fork, transport);
            if (resp_fork.status_code != 200 && resp_fork.status_code != 201 && resp_fork.status_code != 202) {
                out_error = extract_api_error(resp_fork, "Gitee Fork 注册表仓库失败");
                return false;
            }
            if (!transport) std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        }

        // 建分支
        {
            const std::string body = make_json_str([&](yyjson_mut_doc* d, yyjson_mut_val* r) {
                yyjson_mut_obj_add_strcpy(d, r, "access_token", account.token.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "refs", base_branch.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "branch_name", branch_name.c_str());
            });
            GitHttpRequest r_br{"POST", "https://gitee.com/api/v5/repos/" + fork_owner + "/" + fork_repo + "/branches",
                                gitee_hdrs, body};
            const auto resp_br = invoke_http(r_br, transport);
            if (resp_br.status_code != 200 && resp_br.status_code != 201) {
                out_error = extract_api_error(resp_br, "Gitee 创建投稿分支失败");
                return false;
            }
        }

        // 读取旧清单并写入新清单
        std::string existing_json, existing_sha;
        {
            GitHttpRequest r_old{"GET",
                "https://gitee.com/api/v5/repos/" + fork_owner + "/" + fork_repo + "/contents/" + rel_path +
                "?ref=" + url_encode(branch_name) + "&access_token=" + url_encode(account.token),
                {{"Accept", "application/json"}, {"User-Agent", "EasyLens-IDE"}}, {}};
            const auto resp_old = invoke_http(r_old, transport);
            if (resp_old.status_code == 200) {
                std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> d(
                    yyjson_read(resp_old.body.data(), resp_old.body.size(), 0), yyjson_doc_free);
                if (d) {
                    existing_sha = json_str(yyjson_doc_get_root(d.get()), "sha");
                    const auto dec = base64_decode(json_str(yyjson_doc_get_root(d.get()), "content"));
                    existing_json.assign(reinterpret_cast<const char*>(dec.data()), dec.size());
                }
            }
        }
        const std::string manifest_text = build_registry_manifest_json(effective, existing_json);
        const std::string content_b64 = base64_encode(
            reinterpret_cast<const uint8_t*>(manifest_text.data()), manifest_text.size());
        {
            const std::string commit_msg = "registry: submit " + pkg_slug + " v" + sub.version;
            const std::string body = make_json_str([&](yyjson_mut_doc* d, yyjson_mut_val* r) {
                yyjson_mut_obj_add_strcpy(d, r, "access_token", account.token.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "content", content_b64.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "message", commit_msg.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "branch", branch_name.c_str());
                if (!existing_sha.empty()) yyjson_mut_obj_add_strcpy(d, r, "sha", existing_sha.c_str());
            });
            GitHttpRequest r_put{existing_sha.empty() ? "POST" : "PUT",
                "https://gitee.com/api/v5/repos/" + fork_owner + "/" + fork_repo + "/contents/" + rel_path,
                gitee_hdrs, body};
            const auto resp_put = invoke_http(r_put, transport);
            if (resp_put.status_code != 200 && resp_put.status_code != 201) {
                out_error = extract_api_error(resp_put, "Gitee 写入包清单失败");
                return false;
            }
        }

        // 创建 PR
        {
            const std::string head_spec = is_same_owner ? branch_name : (fork_owner + ":" + branch_name);
            const std::string pr_body_s = pr_body.str();
            const std::string body = make_json_str([&](yyjson_mut_doc* d, yyjson_mut_val* r) {
                yyjson_mut_obj_add_strcpy(d, r, "access_token", account.token.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "title", pr_title.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "head", head_spec.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "base", base_branch.c_str());
                yyjson_mut_obj_add_strcpy(d, r, "body", pr_body_s.c_str());
            });
            GitHttpRequest r_pr{"POST", "https://gitee.com/api/v5/repos/" + reg_owner + "/" + reg_repo + "/pulls",
                                gitee_hdrs, body};
            const auto resp_pr = invoke_http(r_pr, transport);
            if (resp_pr.status_code != 200 && resp_pr.status_code != 201) {
                out_error = extract_api_error(resp_pr, "Gitee 创建审核 PR 失败（请确认令牌勾选 pull_requests 权限）");
                return false;
            }
            std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> d(
                yyjson_read(resp_pr.body.data(), resp_pr.body.size(), 0), yyjson_doc_free);
            if (d) out_pr_url = json_str(yyjson_doc_get_root(d.get()), "html_url");
            return !out_pr_url.empty();
        }
    }

    out_error = "暂不支持该托管平台的自动 PR 投稿";
    return false;
}

bool fetch_community_registry_index(bool use_mirror,
                                    const std::string& local_fallback_json_path,
                                    std::vector<CommunityRegistryEntry>& out_entries,
                                    std::string& out_source_used,
                                    std::string& out_error,
                                    const GitHttpTransportFn& transport) {
    out_entries.clear();
    out_source_used.clear();
    out_error.clear();

    auto parse_index = [&](const std::string& raw) -> bool {
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
            yyjson_read(raw.data(), raw.size(), 0), yyjson_doc_free);
        if (!doc) return false;
        yyjson_val* root = yyjson_doc_get_root(doc.get());
        yyjson_val* arr = yyjson_obj_get(root, "packages");
        if (!yyjson_is_arr(arr)) return false;
        size_t i = 0, m = 0;
        yyjson_val* it = nullptr;
        yyjson_arr_foreach(arr, i, m, it) {
            if (!yyjson_is_obj(it)) continue;
            CommunityRegistryEntry e;
            e.id              = json_str(it, "id");
            e.display_name    = json_str(it, "display");
            if (e.display_name.empty()) e.display_name = e.id;
            e.kind            = json_str(it, "kind");
            if (e.kind.empty()) e.kind = "source-project";
            e.version         = json_str(it, "version");
            if (e.version.empty()) e.version = json_str(it, "latest");
            e.description     = json_str(it, "description");
            e.author          = json_str(it, "author");
            e.owner           = json_str(it, "owner");
            if (e.author.empty()) e.author = e.owner;
            e.license         = json_str(it, "license");
            e.category        = json_str(it, "category");
            e.repo_url        = json_str(it, "repo_url");
            e.commit_sha      = json_str(it, "commit");
            e.entry_path      = json_str(it, "entry");
            e.artifact_url    = json_str(it, "artifact_url");
            e.mirror_url      = json_str(it, "mirror_url");
            e.artifact_sha256 = upper_ascii(json_str(it, "artifact_sha256"));
            if (yyjson_val* szv = yyjson_obj_get(it, "artifact_size"); yyjson_is_uint(szv)) {
                e.artifact_size = yyjson_get_uint(szv);
            }
            e.skill_url       = json_str(it, "skill_url");
            e.skill_sha256    = upper_ascii(json_str(it, "skill_sha256"));
            e.updated_at      = json_str(it, "updated_at");
            e.yanked          = json_bool(it, "yanked", false);
            if (!e.id.empty() && !e.yanked) out_entries.push_back(std::move(e));
        }
        return true;
    };

    const std::string raw_url = std::string("https://raw.githubusercontent.com/") +
                                kDefaultRegistryOwner + "/" + kDefaultRegistryRepo + "/main/community-index.json";
    std::vector<std::pair<std::string, std::string>> candidates;
    if (use_mirror) {
        candidates.emplace_back("国内镜像 (gh-proxy)", "https://gh-proxy.com/" + raw_url);
        candidates.emplace_back("国内镜像 (ghfast)", "https://ghfast.top/" + raw_url);
    }
    candidates.emplace_back("GitHub 直连", raw_url);

    for (const auto& [label, url] : candidates) {
        GitHttpRequest req{"GET", url, {{"Accept", "application/json"}, {"User-Agent", "EasyLens-IDE"}}, {}};
        const auto resp = invoke_http(req, transport);
        if (resp.status_code == 200 && parse_index(resp.body)) {
            out_source_used = label;
            return true;
        }
    }

    // 在线注册表尚未创建或离线时，回退读取本地预览索引（便于本地验证）
    if (!local_fallback_json_path.empty()) {
        std::ifstream ifs(utf8_to_fs_path(local_fallback_json_path), std::ios::binary);
        if (ifs) {
            const std::string raw((std::istreambuf_iterator<char>(ifs)), {});
            if (parse_index(raw)) {
                out_source_used = "本地预览索引";
                return true;
            }
        }
    }

    out_error = "暂未拉取到社区包索引（请确认已创建或发布 " + std::string(kDefaultRegistryOwner) + "/" +
                kDefaultRegistryRepo + " 的 community-index.json）";
    return false;
}

bool download_file_verified_sha256(const std::string& url,
                                   const std::string& dest_path_utf8,
                                   const std::string& expected_sha256_upper,
                                   bool use_mirror,
                                   std::string& out_error) {
    out_error.clear();
    if (url.empty() || dest_path_utf8.empty()) {
        out_error = "下载地址或目标路径为空";
        return false;
    }
    std::vector<std::string> urls;
    const bool is_gh = url.starts_with("https://github.com/") || url.starts_with("https://raw.githubusercontent.com/");
    if (use_mirror && is_gh) {
        urls.push_back("https://gh-proxy.com/" + url);
        urls.push_back("https://ghfast.top/" + url);
    }
    urls.push_back(url);

    const fs::path dest = utf8_to_fs_path(dest_path_utf8);
    std::error_code ec;
    if (dest.has_parent_path()) fs::create_directories(dest.parent_path(), ec);
    const fs::path tmp = dest.parent_path() / (dest.filename().wstring() + L".download.tmp");

    bool downloaded = false;
    for (const auto& u : urls) {
        GitHttpRequest req{"GET", u, {{"User-Agent", "EasyLens-IDE"}}, {}};
        const auto resp = default_http_request(req);
        if (resp.status_code == 200 && !resp.body.empty()) {
            std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
            if (!ofs) {
                out_error = "无法创建临时下载文件";
                return false;
            }
            ofs.write(resp.body.data(), static_cast<std::streamsize>(resp.body.size()));
            if (ofs) {
                downloaded = true;
                break;
            }
        } else if (!resp.error.empty()) {
            out_error = resp.error;
        }
    }
    if (!downloaded) {
        fs::remove(tmp, ec);
        if (out_error.empty()) out_error = "下载成品文件失败，请检查网络或直链地址";
        return false;
    }

    const std::string want = upper_ascii(trim_copy(expected_sha256_upper));
    if (!want.empty()) {
        std::string actual;
        uint64_t sz = 0;
        std::string herr;
        if (!compute_file_sha256_hex(fs_path_to_utf8(tmp), actual, sz, herr)) {
            fs::remove(tmp, ec);
            out_error = "计算下载文件 SHA-256 失败：" + herr;
            return false;
        }
        if (actual != want) {
            fs::remove(tmp, ec);
            out_error = "安全校验失败：文件 SHA-256 不匹配（可能已被源仓库篡改），已拒绝并删除！";
            return false;
        }
    }

    fs::rename(tmp, dest, ec);
    if (ec) {
        ec.clear();
        fs::remove(dest, ec);
        ec.clear();
        fs::rename(tmp, dest, ec);
        if (ec) {
            fs::remove(tmp, ec);
            out_error = "保存下载文件失败：" + ec.message();
            return false;
        }
    }
    return true;
}

std::string derive_immutable_raw_url(std::string_view repo_url,
                                     std::string_view commit_sha,
                                     std::string_view rel_path) {
    std::string rurl = trim_copy(repo_url);
    const std::string csha = trim_copy(commit_sha);
    std::string rp = trim_copy(rel_path);
    if (rurl.empty() || csha.empty() || rp.empty()) return {};
    while (!rurl.empty() && rurl.back() == '/') rurl.pop_back();
    if (rurl.ends_with(".git")) rurl.resize(rurl.size() - 4);
    for (char& c : rp) if (c == '\\') c = '/';
    while (!rp.empty() && rp.front() == '/') rp.erase(rp.begin());
    if (rurl.starts_with("https://github.com/")) {
        return "https://raw.githubusercontent.com/" + rurl.substr(19) + "/" + csha + "/" + rp;
    }
    if (rurl.starts_with("https://gitee.com/")) {
        return rurl + "/raw/" + csha + "/" + rp;
    }
    return {};
}

namespace {

fs::path resolve_user_skills_root(const std::string& config_dir_override) {
    if (!config_dir_override.empty()) {
        return utf8_to_fs_path(config_dir_override) / "skills";
    }
    const fs::path sp = utf8_to_fs_path(resolve_ide_settings_path());
    if (sp.has_parent_path()) return sp.parent_path() / "skills";
    return {};
}

} // namespace

bool install_community_skill_md(const std::string& skill_url,
                                const std::string& skill_name,
                                const std::string& expected_sha256_upper,
                                bool use_mirror,
                                std::string& out_installed_path,
                                std::string& out_error,
                                const std::string& config_dir_override) {
    out_installed_path.clear();
    out_error.clear();
    const std::string slug = sanitize_registry_pkg_id(skill_name);
    if (slug.empty()) {
        out_error = "无效的 AI 技能标识";
        return false;
    }
    const fs::path skills_root = resolve_user_skills_root(config_dir_override);
    if (skills_root.empty()) {
        out_error = "无法定位易镜用户配置目录";
        return false;
    }
    const fs::path dest = skills_root / utf8_to_fs_path(slug) / "SKILL.md";
    const std::string dest_utf8 = fs_path_to_utf8(dest);
    if (!download_file_verified_sha256(skill_url, dest_utf8, expected_sha256_upper, use_mirror, out_error)) {
        return false;
    }
    out_installed_path = dest_utf8;
    return true;
}

bool install_local_skill_md(const std::string& local_skill_md_path,
                            const std::string& skill_name,
                            std::string& out_installed_path,
                            std::string& out_error,
                            const std::string& config_dir_override) {
    out_installed_path.clear();
    out_error.clear();
    const std::string slug = sanitize_registry_pkg_id(skill_name);
    if (slug.empty() || local_skill_md_path.empty()) {
        out_error = "技能名称或本地路径无效";
        return false;
    }
    std::error_code ec;
    const fs::path src = utf8_to_fs_path(local_skill_md_path);
    if (!fs::is_regular_file(src, ec) || ec) {
        out_error = "未找到本地 SKILL.md 文件";
        return false;
    }
    const fs::path skills_root = resolve_user_skills_root(config_dir_override);
    if (skills_root.empty()) {
        out_error = "无法定位易镜用户配置目录";
        return false;
    }
    const fs::path dest_dir = skills_root / utf8_to_fs_path(slug);
    fs::create_directories(dest_dir, ec);
    const fs::path dest = dest_dir / "SKILL.md";
    fs::copy_file(src, dest, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        out_error = "复制 SKILL.md 到用户技能目录失败：" + ec.message();
        return false;
    }
    out_installed_path = fs_path_to_utf8(dest);
    return true;
}

} // namespace easycore_ide::core
