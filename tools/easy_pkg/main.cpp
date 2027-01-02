// 独立命令行支持库包管理器（easy_pkg）
// 从 OpenEasy-Releases 拉取 packages-index.json，按需下载支持库并做 SHA-256 校验，
// 同时对接 .meta-cache.json 指纹缓存与 sdkprobe.exe 离线元数据提取钩子。

#include "meta_sync.hpp"
#include <yyjson.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr const char* kDefaultRepo = "AlongsCode/OpenEasy-Releases";
constexpr const char* kMirrorBases[] = {
    "https://gh-proxy.com/",
    "https://ghfast.top/",
};

enum class SourceMode { Mirror, GitHub, Custom };

struct PkgEntry {
    std::string id;
    std::string name;
    std::string display;
    std::string version;
    std::string file;
    std::string sha256;
    std::string description;
    std::string license;
    std::string author;
    std::string platforms;
    uint64_t    size = 0;
    bool        reviewed = true;
    bool        installed = false;
};

std::string lower_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string upper_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return s;
}

std::wstring to_wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

fs::path detect_install_root() {
    wchar_t buf[MAX_PATH * 4]{};
    DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (n == 0) return fs::current_path();
    fs::path dir = fs::path(buf).parent_path();
    // 平时放在 bin/tools/easy_pkg.exe，上一级就是安装根目录
    if (lower_ascii(to_utf8(dir.filename().wstring())) == "tools") {
        return dir.parent_path();
    }
    return dir;
}

bool is_lib_installed(const fs::path& root, const std::string& name) {
    std::error_code ec;
    const fs::path native = root / L"libs" / to_wide(name) / L"native";
    if (!fs::is_directory(native, ec)) return false;
    for (auto it = fs::recursive_directory_iterator(native, ec); !ec && it != fs::recursive_directory_iterator(); ++it) {
        if (!it->is_regular_file(ec)) continue;
        const std::string ext = lower_ascii(to_utf8(it->path().extension().wstring()));
        if (ext == ".fne" || ext == ".lib" || ext == ".a" || ext == ".so") return true;
    }
    return false;
}

bool sha256_file(const fs::path& path, std::string& out_hex) {
    out_hex.clear();
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
    bool ok = false;
    if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        unsigned char buf[65536];
        while (in) {
            in.read(reinterpret_cast<char*>(buf), sizeof(buf));
            auto got = in.gcount();
            if (got > 0 && BCryptHashData(hash, buf, static_cast<ULONG>(got), 0) != 0) {
                BCryptDestroyHash(hash);
                BCryptCloseAlgorithmProvider(alg, 0);
                return false;
            }
        }
        unsigned char digest[32]{};
        if (BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
            static constexpr char kHex[] = "0123456789ABCDEF";
            out_hex.reserve(64);
            for (unsigned char b : digest) {
                out_hex.push_back(kHex[b >> 4]);
                out_hex.push_back(kHex[b & 0x0F]);
            }
            ok = true;
        }
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

struct WinHttpCloser {
    HINTERNET h = nullptr;
    ~WinHttpCloser() { if (h) WinHttpCloseHandle(h); }
};

bool http_get_stream(
    const std::string& url_utf8,
    const std::function<bool(const char*, size_t, uint64_t)>& on_chunk,
    std::string& out_err) {
    const std::wstring wurl = to_wide(url_utf8);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        out_err = "URL 格式不对";
        return false;
    }

    WinHttpCloser session{WinHttpOpen(L"OpenEasyPkg/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.h) {
        out_err = "WinHTTP 初始化失败";
        return false;
    }
    WinHttpSetTimeouts(session.h, 12000, 12000, 20000, 30000);

    WinHttpCloser conn{WinHttpConnect(session.h, host, uc.nPort, 0)};
    if (!conn.h) {
        out_err = "连接失败";
        return false;
    }
    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    WinHttpCloser req{WinHttpOpenRequest(conn.h, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                         WINHTTP_DEFAULT_ACCEPT_TYPES, flags)};
    if (!req.h) {
        out_err = "创建请求失败";
        return false;
    }
    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(req.h, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    if (!WinHttpSendRequest(req.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(req.h, nullptr)) {
        out_err = "网络请求失败 (err=" + std::to_string(GetLastError()) + ")";
        return false;
    }

    DWORD status = 0;
    DWORD slen = sizeof(status);
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &slen, WINHTTP_NO_HEADER_INDEX);
    if (status < 200 || status >= 300) {
        out_err = "HTTP " + std::to_string(status);
        return false;
    }

    uint64_t total_len = 0;
    wchar_t clen[64]{};
    DWORD clen_sz = sizeof(clen);
    if (WinHttpQueryHeaders(req.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                            clen, &clen_sz, WINHTTP_NO_HEADER_INDEX)) {
        total_len = std::wcstoull(clen, nullptr, 10);
    }

    char buf[65536];
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.h, &avail)) {
            out_err = "读取响应失败";
            return false;
        }
        if (avail == 0) break;
        DWORD want = (avail < sizeof(buf)) ? avail : static_cast<DWORD>(sizeof(buf));
        DWORD got = 0;
        if (!WinHttpReadData(req.h, buf, want, &got)) {
            out_err = "下载中断";
            return false;
        }
        if (got == 0) break;
        if (!on_chunk(buf, got, total_len)) {
            out_err = "写入失败或已中止";
            return false;
        }
    }
    return true;
}

std::vector<std::pair<std::string, std::string>> candidate_urls(
    const std::string& raw_url, SourceMode mode, const std::string& custom_prefix) {
    std::vector<std::pair<std::string, std::string>> out;
    if (mode == SourceMode::Custom) {
        std::string p = custom_prefix;
        while (!p.empty() && std::isspace(static_cast<unsigned char>(p.back()))) p.pop_back();
        if (!p.empty()) {
            if (p.back() != '/') p.push_back('/');
            out.push_back({"自定义镜像", p + raw_url});
        }
        out.push_back({"GitHub 直连", raw_url});
        return out;
    }
    if (mode == SourceMode::Mirror) {
        for (const char* base : kMirrorBases) {
            out.push_back({std::string("国内镜像 (") + base + ")", std::string(base) + raw_url});
        }
        out.push_back({"GitHub 直连（回退）", raw_url});
        return out;
    }
    out.push_back({"GitHub 直连", raw_url});
    return out;
}

bool fetch_index(
    const std::string& repo, SourceMode mode, const std::string& custom_prefix,
    const fs::path& root, std::string& out_tag, std::string& out_mirror,
    std::vector<PkgEntry>& out_pkgs, std::string& out_err) {
    const std::string raw_url = "https://github.com/" + repo + "/releases/latest/download/packages-index.json";
    std::string body;
    std::string last_err;
    bool ok = false;
    for (const auto& [label, url] : candidate_urls(raw_url, mode, custom_prefix)) {
        body.clear();
        std::string err;
        if (http_get_stream(url, [&](const char* d, size_t n, uint64_t) {
                if (body.size() + n > 4 * 1024 * 1024) return false;
                body.append(d, n);
                return true;
            }, err)) {
            out_mirror = label;
            ok = true;
            break;
        }
        last_err = label + ": " + err;
    }
    if (!ok) {
        out_err = "拉取包索引失败：" + last_err;
        return false;
    }

    yyjson_doc* doc = yyjson_read(body.data(), body.size(), 0);
    if (!doc) {
        out_err = "包索引 JSON 格式不对";
        return false;
    }
    yyjson_val* jroot = yyjson_doc_get_root(doc);
    auto get_s = [](yyjson_val* obj, const char* k) -> std::string {
        yyjson_val* v = yyjson_obj_get(obj, k);
        return yyjson_is_str(v) ? std::string(yyjson_get_str(v)) : std::string{};
    };
    out_tag = get_s(jroot, "tag");
    yyjson_val* arr = yyjson_obj_get(jroot, "packages");
    if (yyjson_is_arr(arr)) {
        size_t i = 0, m = 0;
        yyjson_val* it = nullptr;
        yyjson_arr_foreach(arr, i, m, it) {
            PkgEntry e;
            e.id          = get_s(it, "id");
            e.name        = get_s(it, "name");
            e.display     = get_s(it, "display");
            e.version     = get_s(it, "version");
            e.file        = get_s(it, "file");
            e.sha256      = upper_ascii(get_s(it, "sha256"));
            e.description = get_s(it, "description");
            e.license     = get_s(it, "license");
            e.author      = get_s(it, "author");
            e.platforms   = get_s(it, "platforms");
            if (auto* v = yyjson_obj_get(it, "size"); yyjson_is_uint(v)) e.size = yyjson_get_uint(v);
            if (auto* v = yyjson_obj_get(it, "reviewed"); yyjson_is_bool(v)) e.reviewed = yyjson_get_bool(v);
            if (e.name.empty()) e.name = e.id;
            if (e.display.empty()) e.display = e.name;
            e.installed = is_lib_installed(root, e.name);
            out_pkgs.push_back(std::move(e));
        }
    }
    yyjson_doc_free(doc);
    return true;
}

bool extract_zip_ps(const fs::path& zip_path, const fs::path& dest_dir, std::string& out_err) {
    // 借 PowerShell 自带的 Expand-Archive 解压，省掉再引一份 minizip 依赖
    std::wstring cmd = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -Command \""
                       L"Expand-Archive -LiteralPath '" + zip_path.wstring() +
                       L"' -DestinationPath '" + dest_dir.wstring() + L"' -Force\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        out_err = "无法调用 PowerShell 解压";
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (code != 0) {
        out_err = "解压失败 (exit=" + std::to_string(code) + ")";
        return false;
    }
    return true;
}

void print_usage() {
    std::cout
        << "OpenEasy 支持库包管理器 (easy_pkg)\n"
        << "用法:\n"
        << "  easy_pkg list [--json] [--source mirror|github|custom] [--mirror URL]\n"
        << "  easy_pkg install <库名...> [--json] [--source mirror|github|custom] [--mirror URL]\n"
        << "  easy_pkg remove <库名> [--json]\n"
        << "  easy_pkg sync-meta [<库名...>] [--force] [--sdkprobe <路径>] [--json]\n"
        << "选项:\n"
        << "  --root <目录>       指定安装目录（默认自动按程序位置推导）\n"
        << "  --repo <o/r>        包仓库（默认 AlongsCode/OpenEasy-Releases）\n"
        << "  --source <模式>     mirror（默认国内镜像）/ github / custom\n"
        << "  --mirror <前缀>     自定义反代前缀\n"
        << "  --sdkprobe <路径>   指定独立 .fne 提取工具 sdkprobe.exe 路径\n"
        << "  --force             忽略 .meta-cache.json 指纹缓存强制重新提取\n"
        << "  --json              输出 JSON（供 IDE 界面调用）\n";
}

} // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    if (argc < 2) {
        print_usage();
        return 1;
    }

    std::string cmd = argv[1];
    std::string repo = kDefaultRepo;
    std::string custom_mirror;
    SourceMode mode = SourceMode::Mirror;
    fs::path root = detect_install_root();
    fs::path sdkprobe_path;
    bool as_json = false;
    bool force_meta = false;
    std::vector<std::string> targets;

    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--json") {
            as_json = true;
        } else if (a == "--force") {
            force_meta = true;
        } else if (a == "--root" && i + 1 < argc) {
            root = fs::path(to_wide(argv[++i]));
        } else if (a == "--sdkprobe" && i + 1 < argc) {
            sdkprobe_path = fs::path(to_wide(argv[++i]));
        } else if (a == "--repo" && i + 1 < argc) {
            repo = argv[++i];
        } else if (a == "--mirror" && i + 1 < argc) {
            custom_mirror = argv[++i];
        } else if (a == "--source" && i + 1 < argc) {
            std::string m = lower_ascii(argv[++i]);
            if (m == "github") mode = SourceMode::GitHub;
            else if (m == "custom") mode = SourceMode::Custom;
            else mode = SourceMode::Mirror;
        } else if (!a.empty() && a[0] != '-') {
            targets.push_back(a);
        }
    }

    if (cmd == "-h" || cmd == "--help" || cmd == "help") {
        print_usage();
        return 0;
    }

    if (cmd == "list") {
        std::string tag, mirror, err;
        std::vector<PkgEntry> pkgs;
        if (!fetch_index(repo, mode, custom_mirror, root, tag, mirror, pkgs, err)) {
            if (as_json) {
                std::cout << "{\"ok\":false,\"error\":\"" << json_escape(err) << "\"}\n";
            } else {
                std::cerr << "错误: " << err << "\n";
            }
            return 2;
        }
        if (as_json) {
            std::cout << "{\"ok\":true,\"tag\":\"" << json_escape(tag)
                      << "\",\"mirror\":\"" << json_escape(mirror) << "\",\"packages\":[";
            for (size_t i = 0; i < pkgs.size(); ++i) {
                const auto& p = pkgs[i];
                if (i) std::cout << ",";
                std::cout << "{\"id\":\"" << json_escape(p.id)
                          << "\",\"name\":\"" << json_escape(p.name)
                          << "\",\"display\":\"" << json_escape(p.display)
                          << "\",\"version\":\"" << json_escape(p.version)
                          << "\",\"file\":\"" << json_escape(p.file)
                          << "\",\"size\":" << p.size
                          << ",\"sha256\":\"" << json_escape(p.sha256)
                          << "\",\"platforms\":\"" << json_escape(p.platforms)
                          << "\",\"license\":\"" << json_escape(p.license)
                          << "\",\"author\":\"" << json_escape(p.author)
                          << "\",\"description\":\"" << json_escape(p.description)
                          << "\",\"reviewed\":" << (p.reviewed ? "true" : "false")
                          << ",\"installed\":" << (p.installed ? "true" : "false") << "}";
            }
            std::cout << "]}\n";
        } else {
            std::cout << "包索引版本: " << tag << "（来源: " << mirror << "）\n";
            for (const auto& p : pkgs) {
                const double mb = static_cast<double>(p.size) / (1024.0 * 1024.0);
                std::printf("  %-18s %-8s %6.1f MB  [%s]  %s\n",
                            p.name.c_str(), p.version.c_str(), mb,
                            p.installed ? "已安装" : "未安装",
                            p.display.c_str());
            }
        }
        return 0;
    }

    if (cmd == "remove") {
        if (targets.empty()) {
            std::cerr << "请指定要卸载的支持库名\n";
            return 1;
        }
        const std::string name = targets[0];
        const std::string low = lower_ascii(name);
        if (low == "ert" || low == "win32") {
            const std::string msg = "核心支持库 " + name + " 不能卸载";
            if (as_json) std::cout << "{\"ok\":false,\"error\":\"" << json_escape(msg) << "\"}\n";
            else std::cerr << msg << "\n";
            return 2;
        }
        std::error_code ec;
        const fs::path native_dir = root / L"libs" / to_wide(name) / L"native";
        if (!fs::exists(native_dir, ec)) {
            const std::string msg = "未找到已安装的支持库：" + name;
            if (as_json) std::cout << "{\"ok\":false,\"error\":\"" << json_escape(msg) << "\"}\n";
            else std::cerr << msg << "\n";
            return 2;
        }
        fs::remove_all(native_dir, ec);
        if (ec) {
            const std::string msg = "卸载失败（可能有程序正在占用该支持库）";
            if (as_json) std::cout << "{\"ok\":false,\"error\":\"" << json_escape(msg) << "\"}\n";
            else std::cerr << msg << "\n";
            return 2;
        }
        std::error_code cache_ec;
        fs::remove(root / L"libs" / to_wide(name) / L".meta-cache.json", cache_ec);
        if (as_json) {
            std::cout << "{\"ok\":true,\"removed\":\"" << json_escape(name) << "\"}\n";
        } else {
            std::cout << "已卸载支持库二进制：" << name << "（保留了离线元数据便于以后重新识别）\n";
        }
        return 0;
    }

    if (cmd == "sync-meta") {
        std::error_code ec;
        std::vector<std::string> names = targets;
        if (names.empty()) {
            const fs::path libs_dir = root / L"libs";
            if (fs::is_directory(libs_dir, ec)) {
                for (const auto& entry : fs::directory_iterator(libs_dir, ec)) {
                    if (ec) break;
                    std::error_code dec;
                    if (!entry.is_directory(dec) || dec) continue;
                    names.push_back(to_utf8(entry.path().filename().wstring()));
                }
            }
            std::sort(names.begin(), names.end());
        }
        std::size_t hits = 0, extracted = 0, skipped = 0, failed = 0;
        if (as_json) std::cout << "{\"ok\":true,\"items\":[";
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto res = easy_pkg_meta::sync_package_meta(root, names[i], sdkprobe_path, force_meta);
            switch (res.status) {
                case easy_pkg_meta::MetaSyncStatus::CacheHit:           ++hits; break;
                case easy_pkg_meta::MetaSyncStatus::Extracted:
                case easy_pkg_meta::MetaSyncStatus::CachedExistingMeta: ++extracted; break;
                case easy_pkg_meta::MetaSyncStatus::NoBinary:           ++skipped; break;
                case easy_pkg_meta::MetaSyncStatus::MissingExtractor:
                case easy_pkg_meta::MetaSyncStatus::Error:              ++failed; break;
            }
            if (as_json) {
                if (i) std::cout << ",";
                std::cout << "{\"pkg\":\"" << json_escape(names[i])
                          << "\",\"status\":\"" << easy_pkg_meta::status_code_name(res.status)
                          << "\",\"detail\":\"" << json_escape(res.detail) << "\"}";
            } else {
                std::cout << "  [" << easy_pkg_meta::status_code_name(res.status) << "] "
                          << names[i] << ": " << res.detail << "\n";
            }
        }
        if (as_json) {
            std::cout << "],\"cache_hits\":" << hits << ",\"updated\":" << extracted
                      << ",\"skipped\":" << skipped << ",\"failed\":" << failed << "}\n";
        } else {
            std::cout << "元数据同步完成：命中缓存 " << hits << "，更新 " << extracted
                      << "，跳过 " << skipped << "，失败 " << failed << "。\n";
        }
        return failed == 0 ? 0 : 2;
    }

    if (cmd == "install") {
        if (targets.empty()) {
            std::cerr << "请指定要安装的支持库名，例如: easy_pkg install btdownload\n";
            return 1;
        }
        std::string tag, mirror, err;
        std::vector<PkgEntry> pkgs;
        if (!fetch_index(repo, mode, custom_mirror, root, tag, mirror, pkgs, err)) {
            if (as_json) std::cout << "{\"type\":\"error\",\"error\":\"" << json_escape(err) << "\"}\n";
            else std::cerr << "错误: " << err << "\n";
            return 2;
        }

        std::vector<PkgEntry> to_install;
        for (const auto& t : targets) {
            const std::string low = lower_ascii(t);
            auto it = std::find_if(pkgs.begin(), pkgs.end(), [&](const PkgEntry& p) {
                return lower_ascii(p.name) == low || lower_ascii(p.id) == low;
            });
            if (it == pkgs.end()) {
                const std::string msg = "包索引中找不到支持库：" + t;
                if (as_json) std::cout << "{\"type\":\"error\",\"error\":\"" << json_escape(msg) << "\"}\n";
                else std::cerr << msg << "\n";
                return 2;
            }
            to_install.push_back(*it);
        }

        std::error_code ec;
        const fs::path cache_dir = fs::temp_directory_path(ec) / L"openeasy_pkg_cache";
        fs::create_directories(cache_dir, ec);

        for (size_t idx = 0; idx < to_install.size(); ++idx) {
            const auto& pkg = to_install[idx];
            const fs::path dst_zip = cache_dir / to_wide(pkg.file);

            bool need_dl = true;
            if (fs::is_regular_file(dst_zip, ec) && !pkg.sha256.empty()) {
                std::string got;
                if (sha256_file(dst_zip, got) && got == pkg.sha256) need_dl = false;
            }

            if (need_dl) {
                const std::string raw_url = "https://github.com/" + repo + "/releases/download/" +
                                            tag + "/" + pkg.file;
                bool dl_ok = false;
                std::string last_err;
                const auto t0 = std::chrono::steady_clock::now();
                auto last_emit = t0;

                for (const auto& [label, url] : candidate_urls(raw_url, mode, custom_mirror)) {
                    fs::path part = dst_zip;
                    part += L".part";
                    std::ofstream out(part, std::ios::binary | std::ios::trunc);
                    if (!out) {
                        last_err = "无法创建临时文件";
                        break;
                    }
                    uint64_t got_bytes = 0;
                    std::string dl_err;
                    const bool ok = http_get_stream(url, [&](const char* d, size_t n, uint64_t clen) {
                        out.write(d, static_cast<std::streamsize>(n));
                        if (!out) return false;
                        got_bytes += n;
                        const auto now = std::chrono::steady_clock::now();
                        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last_emit).count() >= 150) {
                            last_emit = now;
                            const uint64_t tot = clen ? clen : pkg.size;
                            const double sec = std::max(0.05, std::chrono::duration<double>(now - t0).count());
                            const double bps = static_cast<double>(got_bytes) / sec;
                            if (as_json) {
                                std::cout << "{\"type\":\"progress\",\"pkg\":\"" << json_escape(pkg.name)
                                          << "\",\"done\":" << got_bytes << ",\"total\":" << tot
                                          << ",\"bps\":" << static_cast<uint64_t>(bps) << "}\n" << std::flush;
                            } else {
                                const double pct = tot ? (100.0 * got_bytes / tot) : 0.0;
                                std::printf("\r下载 %s: %.1f%% (%.1f/%.1f MB, %.1f MB/s)   ",
                                            pkg.name.c_str(), pct, got_bytes / 1048576.0, tot / 1048576.0,
                                            bps / 1048576.0);
                                std::fflush(stdout);
                            }
                        }
                        return true;
                    }, dl_err);
                    out.close();
                    if (ok) {
                        fs::rename(part, dst_zip, ec);
                        if (ec) {
                            fs::copy_file(part, dst_zip, fs::copy_options::overwrite_existing, ec);
                            fs::remove(part, ec);
                        }
                        dl_ok = true;
                        break;
                    }
                    fs::remove(part, ec);
                    last_err = label + ": " + dl_err;
                }
                if (!as_json) std::cout << "\n";
                if (!dl_ok) {
                    const std::string msg = "下载 " + pkg.name + " 失败：" + last_err;
                    if (as_json) std::cout << "{\"type\":\"error\",\"error\":\"" << json_escape(msg) << "\"}\n";
                    else std::cerr << msg << "\n";
                    return 2;
                }
            }

            if (!pkg.sha256.empty()) {
                std::string got;
                if (!sha256_file(dst_zip, got) || got != pkg.sha256) {
                    fs::remove(dst_zip, ec);
                    const std::string msg = "SHA-256 校验未通过：" + pkg.file;
                    if (as_json) std::cout << "{\"type\":\"error\",\"error\":\"" << json_escape(msg) << "\"}\n";
                    else std::cerr << msg << "\n";
                    return 2;
                }
            }

            if (as_json) {
                std::cout << "{\"type\":\"extracting\",\"pkg\":\"" << json_escape(pkg.name) << "\"}\n" << std::flush;
            } else {
                std::cout << "正在解压 " << pkg.name << " 到 " << to_utf8(root.wstring()) << " ...\n";
            }
            std::string ex_err;
            if (!extract_zip_ps(dst_zip, root, ex_err)) {
                if (as_json) std::cout << "{\"type\":\"error\",\"error\":\"" << json_escape(ex_err) << "\"}\n";
                else std::cerr << "错误: " << ex_err << "\n";
                return 2;
            }
            fs::remove(dst_zip, ec);

            const auto meta_res = easy_pkg_meta::sync_package_meta(root, pkg.name, sdkprobe_path, force_meta);
            if (as_json) {
                std::cout << "{\"type\":\"meta\",\"pkg\":\"" << json_escape(pkg.name)
                          << "\",\"status\":\"" << easy_pkg_meta::status_code_name(meta_res.status)
                          << "\",\"detail\":\"" << json_escape(meta_res.detail) << "\"}\n" << std::flush;
            } else if (meta_res.status == easy_pkg_meta::MetaSyncStatus::Error ||
                       meta_res.status == easy_pkg_meta::MetaSyncStatus::MissingExtractor) {
                std::cerr << "提示 (" << pkg.name << "): " << meta_res.detail << "\n";
            } else if (meta_res.status != easy_pkg_meta::MetaSyncStatus::NoBinary) {
                std::cout << "元数据 (" << pkg.name << "): " << meta_res.detail << "\n";
            }
        }

        if (as_json) {
            std::cout << "{\"type\":\"done\",\"ok\":true,\"count\":" << to_install.size() << "}\n" << std::flush;
        } else {
            std::cout << "安装完成。\n";
        }
        return 0;
    }

    print_usage();
    return 1;
}
