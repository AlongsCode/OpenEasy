#include "manager.h"
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <winhttp.h>
#include <fstream>
#include <memory>

namespace tc {
std::string utf8(std::wstring_view s) {
    auto n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}
std::wstring wide(std::string_view s) {
    auto n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}

namespace {
[[noreturn]] void fail(const char *action) {
    auto error = GetLastError();
    throw std::runtime_error(std::string(action) + " (Win32 " + std::to_string(error) + ")");
}
std::wstring quote(const std::wstring &s) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (auto c : s) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        out.append(c == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    return out + L"\"";
}

void verify_signer(const fs::path &path, const std::wstring &expected) {
    WINTRUST_FILE_INFO file{sizeof(file)};
    file.pcwszFilePath = path.c_str();
    WINTRUST_DATA data{sizeof(data)};
    data.dwUIChoice = WTD_UI_NONE;
    data.dwUnionChoice = WTD_CHOICE_FILE;
    data.pFile = &file;
    data.dwStateAction = WTD_STATEACTION_VERIFY;
    data.fdwRevocationChecks = WTD_REVOKE_WHOLECHAIN;
    data.dwProvFlags = WTD_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    wchar_t name[256]{};
    if (WinVerifyTrust(nullptr, &action, &data) == ERROR_SUCCESS) {
        auto provider = WTHelperProvDataFromStateData(data.hWVTStateData);
        auto signer = provider ? WTHelperGetProvSignerFromChain(provider, 0, FALSE, 0) : nullptr;
        if (signer && signer->csCertChain)
            CertGetNameStringW(signer->pasCertChain[0].pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name,
                               DWORD(std::size(name)));
    }
    data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &action, &data);
    if (expected != name)
        throw std::runtime_error("无法验证 " + utf8(expected) + " 的数字签名，请检查网络和系统证书。");
}

struct Digest {
    BCRYPT_HASH_HANDLE h{};
    explicit Digest(size_t size) {
        if (!size) return;
        if (size != 64 ||
            BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h, nullptr, 0,
                             nullptr, 0, 0) < 0)
            throw std::runtime_error("无法初始化文件校验。");
    }
    ~Digest() {
        if (h) BCryptDestroyHash(h);
    }
    void update(BYTE *p, DWORD count) {
        if (h && BCryptHashData(h, p, count, 0) < 0) throw std::runtime_error("无法校验下载内容。");
    }
    void verify(const std::wstring &hash) {
        if (!h) return;
        BYTE bytes[32]{};
        if (BCryptFinishHash(h, bytes, DWORD(hash.size() / 2), 0) < 0)
            throw std::runtime_error("无法读取校验值。");
        constexpr wchar_t digits[] = L"0123456789abcdef";
        for (size_t i = 0; i < hash.size(); ++i)
            if (digits[(bytes[i / 2] >> (i % 2 ? 0 : 4)) & 15] != towlower(hash[i]))
                throw std::runtime_error("下载内容与官方校验值不符，已停止安装。");
    }
};
using Http = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
void check_cancel(const Context &ctx) {
    if (ctx.cancelled && ctx.cancelled()) throw std::runtime_error("已取消下载。");
}

struct ParsedUrl {
    std::wstring host;
    std::wstring resource;
    INTERNET_PORT port{};
};

ParsedUrl parse_https_url(const std::wstring &url, bool rejectUserInfo = false) {
    URL_COMPONENTS parts{sizeof(parts)};
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = DWORD(-1);
    parts.dwUserNameLength = parts.dwPasswordLength = DWORD(-1);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS ||
        parts.dwHostNameLength == 0)
        throw std::runtime_error("下载地址必须为 HTTPS。");
    if (rejectUserInfo && (parts.dwUserNameLength != 0 || parts.dwPasswordLength != 0))
        throw std::runtime_error("下载地址不允许包含凭据信息。");
    ParsedUrl out;
    out.host.assign(parts.lpszHostName, parts.dwHostNameLength);
    if (parts.dwUrlPathLength) out.resource.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.dwExtraInfoLength) out.resource.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    if (out.resource.empty()) out.resource = L"/";
    out.port = parts.nPort;
    return out;
}

bool allowed_ms_host(std::wstring_view host, bool allowAkaMs) {
    if (_wcsicmp(std::wstring(host).c_str(), L"download.visualstudio.microsoft.com") == 0) return true;
    if (allowAkaMs && _wcsicmp(std::wstring(host).c_str(), L"aka.ms") == 0) return true;
    return false;
}

Http open_http_session() {
    wchar_t env[2048]{};
    auto proxySize = GetEnvironmentVariableW(L"HTTPS_PROXY", env, DWORD(std::size(env)));
    std::wstring proxy;
    if (proxySize && proxySize < std::size(env) && std::wstring_view(env).starts_with(L"http://") &&
        !wcschr(env, L'@')) {
        proxy = env + 7;
        if (proxy.ends_with(L'/')) proxy.pop_back();
    }
    Http session(
        WinHttpOpen(L"OpenEasy-Toolchain/1",
                    proxy.empty() ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NAMED_PROXY,
                    proxy.empty() ? WINHTTP_NO_PROXY_NAME : proxy.c_str(), WINHTTP_NO_PROXY_BYPASS, 0),
        WinHttpCloseHandle);
    if (!session) fail("无法初始化 WinHTTP");
    WinHttpSetTimeouts(session.get(), 12000, 15000, 30000, 45000);
    return session;
}

std::wstring query_final_url(HINTERNET request) {
    DWORD bytes = 0;
    WinHttpQueryOption(request, WINHTTP_OPTION_URL, nullptr, &bytes);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes < sizeof(wchar_t))
        fail("无法获取最终下载 URL");
    std::wstring out(bytes / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryOption(request, WINHTTP_OPTION_URL, out.data(), &bytes))
        fail("无法读取最终下载 URL");
    while (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

void receive(const Context &ctx, const std::wstring &url, const fs::path &dest, const std::wstring &hash,
             const std::wstring &publisher) {
    check_cancel(ctx);
    const auto parsed = parse_https_url(url);
    if (ctx.log) ctx.log(L"正在连接 " + parsed.host);
    if (ctx.progress) ctx.progress(-1.0f);
    auto session = open_http_session();
    Http connection(WinHttpConnect(session.get(), parsed.host.c_str(), parsed.port, 0), WinHttpCloseHandle);
    if (!connection) fail("无法连接下载源");
    Http request(WinHttpOpenRequest(connection.get(), L"GET", parsed.resource.c_str(), nullptr, WINHTTP_NO_REFERER,
                                    WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE),
                 WinHttpCloseHandle);
    if (!request) fail("无法创建请求");
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy)) ||
        !WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
        fail("无法下载，请检查网络或代理设置");
    DWORD code{}, len = sizeof(code);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                             &code, &len, nullptr))
        fail("没有收到 HTTP 状态");
    if (code != 200) throw std::runtime_error(utf8(parsed.host) + " 返回 HTTP " + std::to_string(code));
    wchar_t header[32]{};
    len = sizeof(header);
    WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_LENGTH, nullptr, header, &len, nullptr);
    const uint64_t total = _wcstoui64(header, nullptr, 10), mb = 1 << 20;
    auto reserve = [&](uint64_t bytes) {
        if (fs::space(dest.parent_path()).available < bytes + 256 * mb)
            throw std::runtime_error("临时目录磁盘空间不足，已停止下载。");
    };
    if (total > 4ULL << 30) throw std::runtime_error("下载文件过大。");
    reserve(total);
    std::ofstream output(dest, std::ios::binary);
    if (!output) throw std::runtime_error("无法写入临时目录。");
    Digest digest(hash.size());
    uint64_t size = 0, next = 0;
    std::vector<BYTE> buf(256 * 1024);
    for (;;) {
        check_cancel(ctx);
        DWORD n{};
        if (!WinHttpReadData(request.get(), buf.data(), DWORD(buf.size()), &n)) fail("下载中断");
        if (!n) break;
        if (size >= next) {
            if (!total) reserve(8 * mb);
            auto progress = std::to_wstring(size / mb);
            if (total) progress += L" / " + std::to_wstring((total + mb - 1) / mb);
            if (ctx.log) ctx.log(parsed.host + L"    " + progress + L" MiB");
            if (ctx.progress) ctx.progress(total ? float(double(size) / double(total)) : -1.0f);
            next = size + (mb / 2);
        }
        size += n;
        if (size > (total ? total : 4ULL << 30)) throw std::runtime_error("下载超出预期大小。");
        digest.update(buf.data(), n);
        if (!output.write(reinterpret_cast<const char *>(buf.data()), n))
            throw std::runtime_error("下载写入失败，请检查磁盘空间。");
    }
    output.close();
    if (!size || !output || (total && total != size)) throw std::runtime_error("下载文件不完整。");
    if (ctx.progress) ctx.progress(1.0f);
    if (ctx.log) ctx.log(L"正在校验 " + dest.filename().wstring());
    digest.verify(hash);
    if (!publisher.empty()) verify_signer(dest, publisher);
    check_cancel(ctx);
}
} // namespace

bool is_microsoft_download_url(const std::wstring &url, bool allowAkaMs) {
    try {
        const auto parsed = parse_https_url(url, true);
        return parsed.port == INTERNET_DEFAULT_HTTPS_PORT && allowed_ms_host(parsed.host, allowAkaMs);
    } catch (...) {
        return false;
    }
}

std::string download_microsoft_json(const Context &ctx, const std::wstring &url, size_t maxBytes,
                                    const std::wstring &expectedSha256) {
    check_cancel(ctx);
    const auto parsed = parse_https_url(url, true);
    const bool allowAka = _wcsicmp(parsed.host.c_str(), L"aka.ms") == 0;
    if (parsed.port != INTERNET_DEFAULT_HTTPS_PORT || !allowed_ms_host(parsed.host, allowAka))
        throw std::runtime_error("微软清单下载地址不在允许的官方域名范围内。");
    Digest digest(expectedSha256.size());
    if (ctx.log) ctx.log(L"正在获取微软官方清单 " + parsed.host);
    if (ctx.progress) ctx.progress(-1.0f);
    auto session = open_http_session();
    Http connection(WinHttpConnect(session.get(), parsed.host.c_str(), parsed.port, 0), WinHttpCloseHandle);
    if (!connection) fail("无法连接微软下载源");
    Http request(WinHttpOpenRequest(connection.get(), L"GET", parsed.resource.c_str(), nullptr, WINHTTP_NO_REFERER,
                                    WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE),
                 WinHttpCloseHandle);
    if (!request) fail("无法创建请求");
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy)) ||
        !WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
        fail("无法获取微软官方清单，请检查网络或代理设置");
    const auto finalParsed = parse_https_url(query_final_url(request.get()), true);
    if (finalParsed.port != INTERNET_DEFAULT_HTTPS_PORT || !allowed_ms_host(finalParsed.host, allowAka))
        throw std::runtime_error("微软清单重定向目标不在允许的官方域名范围内。");
    DWORD code{}, len = sizeof(code);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                             &code, &len, nullptr))
        fail("没有收到 HTTP 状态");
    if (code != 200) throw std::runtime_error(utf8(finalParsed.host) + " 返回 HTTP " + std::to_string(code));
    wchar_t header[32]{};
    len = sizeof(header);
    WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_LENGTH, nullptr, header, &len, nullptr);
    const uint64_t contentLength = _wcstoui64(header, nullptr, 10);
    if (contentLength > maxBytes) throw std::runtime_error("微软官方清单超出允许大小。");
    std::string out;
    if (contentLength) out.reserve(size_t(contentLength));
    std::vector<char> buf(64 * 1024);
    constexpr size_t mb = 1 << 20;
    size_t nextLog = mb / 2;
    for (;;) {
        check_cancel(ctx);
        DWORD n{};
        if (!WinHttpReadData(request.get(), buf.data(), DWORD(buf.size()), &n)) fail("清单下载中断");
        if (!n) break;
        if (out.size() + n > maxBytes) throw std::runtime_error("微软官方清单超出允许大小。");
        digest.update(reinterpret_cast<BYTE *>(buf.data()), n);
        out.append(buf.data(), n);
        if (out.size() >= nextLog) {
            if (ctx.log) {
                auto progress = std::to_wstring(out.size() / mb);
                if (contentLength) progress += L" / " + std::to_wstring((contentLength + mb - 1) / mb);
                ctx.log(finalParsed.host + L"    " + progress + L" MiB");
            }
            if (ctx.progress) ctx.progress(contentLength ? float(double(out.size()) / double(contentLength)) : -1.0f);
            nextLog = out.size() + (mb / 2);
        }
    }
    if (ctx.progress) ctx.progress(1.0f);
    if (out.empty() || (contentLength && out.size() != contentLength))
        throw std::runtime_error("微软官方清单下载不完整。");
    digest.verify(expectedSha256);
    check_cancel(ctx);
    return out;
}

int run_hidden(const fs::path &exe, const std::vector<std::wstring> &args,
               const std::function<bool()> &cancelled) {
    if (!exe.is_absolute() || _wcsicmp(exe.extension().c_str(), L".exe") != 0)
        throw std::runtime_error("辅助工具路径无效。");
    std::wstring cmd = quote(exe.wstring());
    for (const auto &arg : args) {
        cmd += L' ';
        cmd += quote(arg);
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si,
                        &pi))
        fail("无法启动辅助解压程序");
    using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
    Handle proc(pi.hProcess, CloseHandle), thread(pi.hThread, CloseHandle);
    for (;;) {
        const DWORD wait = WaitForSingleObject(pi.hProcess, 100);
        if (wait == WAIT_OBJECT_0) break;
        if (wait != WAIT_TIMEOUT) fail("等待辅助解压程序失败");
        if (cancelled && cancelled()) {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 2000);
            throw std::runtime_error("已取消安装。");
        }
    }
    DWORD code = 1;
    if (!GetExitCodeProcess(pi.hProcess, &code)) fail("无法读取辅助解压程序退出码");
    return int(code);
}

int run(const fs::path &exe, const std::vector<std::wstring> &args, bool elevate) {
    if (!exe.is_absolute() || _wcsicmp(exe.extension().c_str(), L".exe"))
        throw std::runtime_error("安装程序路径无效。");
    std::wstring params;
    for (auto &arg : args) {
        if (!params.empty()) params += L' ';
        params += quote(arg);
    }
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = elevate ? L"runas" : L"open";
    info.lpFile = exe.c_str();
    info.lpParameters = params.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info) || !info.hProcess) fail("安装程序未启动或已取消");
    DWORD code = 1;
    if (WaitForSingleObject(info.hProcess, INFINITE) == WAIT_OBJECT_0) GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    return int(code);
}

void download(const Context &ctx, const std::wstring &url, const fs::path &dest, const std::wstring &hash,
              const std::wstring &publisher) {
    if (hash.empty() && publisher.empty()) throw std::runtime_error("缺少下载校验信息。");
    std::wstring mirror;
    if (ctx.preferMirror && hash.size() == 64 &&
        url.starts_with(L"https://github.com/adoptium/temurin17-binaries/"))
        mirror = L"https://mirrors.tuna.tsinghua.edu.cn/Adoptium/17/jdk/x64/windows/" +
                 url.substr(url.rfind(L'/') + 1);
    auto attempt = [&](const std::wstring &source) {
        try {
            receive(ctx, source, dest, hash, publisher);
        } catch (...) {
            std::error_code ec;
            fs::remove(dest, ec);
            throw;
        }
    };
    if (!mirror.empty()) {
        try {
            return attempt(mirror);
        } catch (const std::exception &) {
            check_cancel(ctx);
            ctx.log(L"镜像下载或校验失败，重试官方源…");
        }
    }
    attempt(url);
}
} // namespace tc
