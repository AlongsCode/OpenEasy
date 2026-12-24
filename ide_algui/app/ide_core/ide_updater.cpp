#include "ide_updater.hpp"

#include "ide_project_store.hpp"

#include <yyjson.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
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
#include <winhttp.h>
#include <bcrypt.h>
#endif

namespace ide::core {

namespace {

// 源码正式开源前走独立的公开内测发布仓（仅存放发行包与清单）
constexpr const char* kDefaultRepo    = "AlongsCode/OpenEasy-Releases";
constexpr const char* kFallbackVer    = "0.0.24";
constexpr const char* kMirrorBases[]  = {
    "https://gh-proxy.com/",
    "https://ghfast.top/",
};

std::string trim_copy(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s;
}

std::string upper_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return s;
}

std::string lower_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::vector<std::pair<std::string, std::string>> build_candidate_urls(
    const std::string& raw_github_url,
    UpdateSource source,
    const std::string& custom_prefix) {
    std::vector<std::pair<std::string, std::string>> out;
    if (source == UpdateSource::Custom) {
        std::string p = trim_copy(custom_prefix);
        if (!p.empty()) {
            if (p.back() != '/') p.push_back('/');
            out.push_back({"自定义镜像", p + raw_github_url});
        }
        out.push_back({"GitHub 直连", raw_github_url});
        return out;
    }
    if (source == UpdateSource::Mirror) {
        for (const char* base : kMirrorBases) {
            out.push_back({std::string("国内镜像 (") + base + ")", std::string(base) + raw_github_url});
        }
        out.push_back({"GitHub 直连（回退）", raw_github_url});
        return out;
    }
    out.push_back({"GitHub 直连", raw_github_url});
    return out;
}

std::filesystem::path to_fs_path(const std::string& utf8) {
#ifdef _WIN32
    if (utf8.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), w.data(), n);
    return std::filesystem::path(std::move(w));
#else
    return std::filesystem::path(utf8);
#endif
}

std::string from_fs_path(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

// 读取本地 bin/ert-manifest.json 里的相对路径 -> SHA256 映射。
std::unordered_map<std::string, std::string> load_local_hashes(const std::string& app_dir_utf8) {
    std::unordered_map<std::string, std::string> map;
    if (app_dir_utf8.empty()) return map;
    const auto p = to_fs_path(app_dir_utf8) / "ert-manifest.json";
    std::ifstream in(p, std::ios::binary);
    if (!in) return map;
    std::string raw((std::istreambuf_iterator<char>(in)), {});
    yyjson_doc* doc = yyjson_read(raw.data(), raw.size(), 0);
    if (!doc) return map;
    yyjson_val* root = yyjson_doc_get_root(doc);
    if (yyjson_is_arr(root)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(root, idx, max, item) {
            yyjson_val* vp = yyjson_obj_get(item, "path");
            yyjson_val* vh = yyjson_obj_get(item, "sha256");
            if (yyjson_is_str(vp) && yyjson_is_str(vh)) {
                map[lower_ascii(yyjson_get_str(vp))] = upper_ascii(yyjson_get_str(vh));
            }
        }
    }
    yyjson_doc_free(doc);
    return map;
}

#ifdef _WIN32

std::wstring to_wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

struct WinHttpHandle {
    HINTERNET h = nullptr;
    ~WinHttpHandle() { if (h) WinHttpCloseHandle(h); }
};

bool sha256_file_win(const std::filesystem::path& path, std::string& out_hex) {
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
            const auto got = in.gcount();
            if (got > 0) {
                if (BCryptHashData(hash, buf, static_cast<ULONG>(got), 0) != 0) {
                    BCryptDestroyHash(hash);
                    BCryptCloseAlgorithmProvider(alg, 0);
                    return false;
                }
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

bool http_get_stream(
    const std::string& url,
    const std::atomic<bool>* cancel,
    const std::function<bool(const char* data, size_t len, uint64_t total_len)>& on_chunk,
    std::string& out_error) {
    std::wstring wurl = to_wide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{};
    wchar_t path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        out_error = "无效的下载地址";
        return false;
    }

    WinHttpHandle sess{WinHttpOpen(L"EasyLens-Updater/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!sess.h) {
        out_error = "WinHTTP 初始化失败";
        return false;
    }
    WinHttpSetTimeouts(sess.h, 8000, 10000, 15000, 20000);

    WinHttpHandle conn{WinHttpConnect(sess.h, host, uc.nPort, 0)};
    if (!conn.h) {
        out_error = "无法连接服务器";
        return false;
    }
    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle req{WinHttpOpenRequest(conn.h, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                         WINHTTP_DEFAULT_ACCEPT_TYPES, flags)};
    if (!req.h) {
        out_error = "创建请求失败";
        return false;
    }
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(req.h, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));

    if (!WinHttpSendRequest(req.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(req.h, nullptr)) {
        out_error = "网络请求超时或连接失败";
        return false;
    }

    DWORD status = 0, slen = sizeof(status);
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &slen, WINHTTP_NO_HEADER_INDEX);
    if (status < 200 || status >= 300) {
        out_error = "HTTP " + std::to_string(status);
        return false;
    }

    uint64_t content_len = 0;
    wchar_t clen_buf[64]{};
    DWORD clen_sz = sizeof(clen_buf);
    if (WinHttpQueryHeaders(req.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                            clen_buf, &clen_sz, WINHTTP_NO_HEADER_INDEX)) {
        content_len = std::wcstoull(clen_buf, nullptr, 10);
    }

    char buf[32768];
    for (;;) {
        if (cancel && cancel->load()) {
            out_error = "已取消";
            return false;
        }
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.h, &avail)) {
            out_error = "读取响应失败";
            return false;
        }
        if (avail == 0) break;
        const DWORD to_read = (avail < sizeof(buf)) ? avail : static_cast<DWORD>(sizeof(buf));
        DWORD read_n = 0;
        if (!WinHttpReadData(req.h, buf, to_read, &read_n)) {
            out_error = "下载中断";
            return false;
        }
        if (read_n == 0) break;
        if (!on_chunk(buf, read_n, content_len)) {
            out_error = "已取消或写入失败";
            return false;
        }
    }
    return true;
}

#endif // _WIN32

} // namespace

std::string read_local_changelog(const std::string& app_dir_utf8) {
    namespace fs = std::filesystem;
    std::vector<fs::path> candidates;
    if (!app_dir_utf8.empty()) {
        const fs::path base = to_fs_path(app_dir_utf8);
        candidates.push_back(base / "CHANGELOG.md");
        candidates.push_back(base.parent_path() / "CHANGELOG.md");
    }
    candidates.push_back(fs::path("CHANGELOG.md"));
    for (const auto& p : candidates) {
        std::error_code ec;
        if (!fs::is_regular_file(p, ec)) continue;
        std::ifstream in(p, std::ios::binary);
        if (!in) continue;
        return std::string((std::istreambuf_iterator<char>(in)), {});
    }
    return {};
}

std::string current_ide_version(const std::string& app_dir_utf8) {
    const std::string log = read_local_changelog(app_dir_utf8);
    std::istringstream ss(log);
    std::string line;
    while (std::getline(ss, line)) {
        if (line.rfind("## ", 0) == 0) {
            // 取类似 "Beta 0.0.20" 中的数字版本段
            for (size_t i = 3; i < line.size(); ++i) {
                if (std::isdigit(static_cast<unsigned char>(line[i]))) {
                    size_t j = i;
                    while (j < line.size() &&
                           (std::isdigit(static_cast<unsigned char>(line[j])) || line[j] == '.')) {
                        ++j;
                    }
                    if (j > i) return line.substr(i, j - i);
                }
            }
            break;
        }
    }
    return kFallbackVer;
}

int compare_semver(const std::string& a, const std::string& b) {
    auto parse = [](const std::string& s) {
        std::vector<int> parts;
        int cur = 0;
        bool has = false;
        for (char c : s) {
            if (std::isdigit(static_cast<unsigned char>(c))) {
                cur = cur * 10 + (c - '0');
                has = true;
            } else if (c == '.') {
                parts.push_back(cur);
                cur = 0;
                has = false;
            } else if (has) {
                break;
            }
        }
        if (has) parts.push_back(cur);
        while (parts.size() < 3) parts.push_back(0);
        return parts;
    };
    const auto va = parse(a);
    const auto vb = parse(b);
    const size_t n = std::max(va.size(), vb.size());
    for (size_t i = 0; i < n; ++i) {
        const int x = i < va.size() ? va[i] : 0;
        const int y = i < vb.size() ? vb[i] : 0;
        if (x < y) return -1;
        if (x > y) return 1;
    }
    return 0;
}

UpdateCheckResult check_for_updates(
    UpdateSource source,
    const std::string& custom_mirror_prefix,
    const std::string& app_dir_utf8,
    const std::atomic<bool>* cancel) {
    UpdateCheckResult res;
    res.current_version = current_ide_version(app_dir_utf8);
#ifndef _WIN32
    (void)source;
    (void)custom_mirror_prefix;
    (void)cancel;
    res.error = "当前平台暂未接入在线更新";
    return res;
#else
    const std::string raw_url = std::string("https://github.com/") + kDefaultRepo +
                                "/releases/latest/download/update-manifest.json";
    const auto candidates = build_candidate_urls(raw_url, source, custom_mirror_prefix);

    std::string body;
    std::string last_err;
    bool fetched = false;
    for (const auto& [label, url] : candidates) {
        if (cancel && cancel->load()) {
            res.error = "已取消检查";
            return res;
        }
        body.clear();
        std::string err;
        if (http_get_stream(url, cancel, [&](const char* d, size_t n, uint64_t) {
                if (body.size() + n > 4 * 1024 * 1024) return false;
                body.append(d, n);
                return true;
            }, err)) {
            res.used_mirror = label;
            fetched = true;
            break;
        }
        last_err = label + ": " + err;
    }
    if (!fetched) {
        res.error = "拉取更新清单失败（尚未发布 Release 或网络不可达）。\n" + last_err;
        return res;
    }

    yyjson_doc* doc = yyjson_read(body.data(), body.size(), 0);
    if (!doc) {
        res.error = "更新清单 JSON 解析失败";
        return res;
    }
    yyjson_val* root = yyjson_doc_get_root(doc);
    auto get_str = [&](const char* k) -> std::string {
        yyjson_val* v = yyjson_obj_get(root, k);
        return yyjson_is_str(v) ? std::string(yyjson_get_str(v)) : std::string{};
    };
    res.latest_version = get_str("version");
    res.tag            = get_str("tag");
    res.date           = get_str("date");
    res.repo           = get_str("repo");
    if (res.repo.empty()) res.repo = kDefaultRepo;
    res.notes          = get_str("notes");

    const auto local_hashes = load_local_hashes(app_dir_utf8);
    yyjson_val* pkgs = yyjson_obj_get(root, "packages");
    if (yyjson_is_arr(pkgs)) {
        size_t idx = 0, max = 0;
        yyjson_val* p = nullptr;
        yyjson_arr_foreach(pkgs, idx, max, p) {
            UpdatePackage pkg;
            if (auto* v = yyjson_obj_get(p, "id"); yyjson_is_str(v)) pkg.id = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(p, "name"); yyjson_is_str(v)) pkg.name = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(p, "file"); yyjson_is_str(v)) pkg.file = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(p, "size"); yyjson_is_uint(v)) pkg.size = yyjson_get_uint(v);
            if (auto* v = yyjson_obj_get(p, "sha256"); yyjson_is_str(v)) pkg.sha256 = upper_ascii(yyjson_get_str(v));

            // 对比组件内每个文件的 SHA-256：先查 ert-manifest.json，不一致或无清单时直接算磁盘文件兜底
            bool changed = false;
            const auto base_dir = to_fs_path(app_dir_utf8);
            yyjson_val* files = yyjson_obj_get(p, "files");
            if (yyjson_is_obj(files)) {
                size_t fi = 0, fm = 0;
                yyjson_val *fk = nullptr, *fv = nullptr;
                yyjson_obj_foreach(files, fi, fm, fk, fv) {
                    if (!yyjson_is_str(fk) || !yyjson_is_str(fv)) continue;
                    const std::string rel = yyjson_get_str(fk);
                    const std::string want = upper_ascii(yyjson_get_str(fv));
                    auto it = local_hashes.find(lower_ascii(rel));
                    if (it != local_hashes.end() && it->second == want) {
                        continue;
                    }
                    std::string disk_sha;
                    if (!app_dir_utf8.empty() && sha256_file_win(base_dir / to_fs_path(rel), disk_sha) &&
                        disk_sha == want) {
                        continue;
                    }
                    changed = true;
                    break;
                }
            } else {
                changed = true;
            }

            if (changed) {
                res.download_bytes += pkg.size;
                res.pending_packages.push_back(std::move(pkg));
            } else {
                ++res.skipped_packages;
            }
        }
    }
    yyjson_doc_free(doc);

    res.ok = true;
    res.has_update = (compare_semver(res.current_version, res.latest_version) < 0) ||
                     !res.pending_packages.empty();
    return res;
#endif
}

bool download_update_packages(
    const UpdateCheckResult& info,
    UpdateSource source,
    const std::string& custom_mirror_prefix,
    const std::atomic<bool>& cancel,
    const std::function<void(const UpdateProgress&)>& on_progress,
    std::string& out_stage_dir_utf8,
    std::string& out_error) {
#ifndef _WIN32
    (void)info; (void)source; (void)custom_mirror_prefix; (void)cancel;
    (void)on_progress; (void)out_stage_dir_utf8;
    out_error = "当前平台暂未接入在线更新";
    return false;
#else
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path stage = fs::temp_directory_path(ec) / ("EasyLens_Update_" + info.latest_version);
    fs::create_directories(stage, ec);
    if (ec) {
        out_error = "创建临时下载目录失败";
        return false;
    }

    uint64_t total_all = 0;
    for (const auto& p : info.pending_packages) total_all += p.size;
    uint64_t done_before = 0;
    const auto t_start = std::chrono::steady_clock::now();

    for (size_t i = 0; i < info.pending_packages.size(); ++i) {
        const auto& pkg = info.pending_packages[i];
        const fs::path dst = stage / to_fs_path(pkg.file);

        // 断点复用：如果临时目录里已有完整且 SHA 匹配的包，直接跳过
        std::string existing_sha;
        if (fs::is_regular_file(dst, ec) && !pkg.sha256.empty() &&
            sha256_file_win(dst, existing_sha) && existing_sha == pkg.sha256) {
            done_before += pkg.size;
            if (on_progress) {
                on_progress({i + 1, info.pending_packages.size(), pkg.name, done_before, total_all, 0.0});
            }
            continue;
        }

        const std::string raw_url = "https://github.com/" + info.repo + "/releases/download/" +
                                    info.tag + "/" + pkg.file;
        const auto candidates = build_candidate_urls(raw_url, source, custom_mirror_prefix);

        bool got = false;
        std::string last_err;
        for (const auto& [label, url] : candidates) {
            if (cancel.load()) {
                out_error = "已取消下载";
                return false;
            }
            std::ofstream out(dst, std::ios::binary | std::ios::trunc);
            if (!out) {
                out_error = "无法写入临时文件：" + pkg.file;
                return false;
            }
            uint64_t pkg_done = 0;
            auto last_tick = std::chrono::steady_clock::now();
            std::string err;
            const bool ok = http_get_stream(url, &cancel, [&](const char* d, size_t n, uint64_t) {
                out.write(d, static_cast<std::streamsize>(n));
                if (!out) return false;
                pkg_done += n;
                const auto now = std::chrono::steady_clock::now();
                if (on_progress && std::chrono::duration_cast<std::chrono::milliseconds>(now - last_tick).count() >= 80) {
                    last_tick = now;
                    const double sec = std::max(0.05, std::chrono::duration<double>(now - t_start).count());
                    const uint64_t cur = done_before + pkg_done;
                    on_progress({i + 1, info.pending_packages.size(), pkg.name, cur,
                                 std::max(total_all, cur), static_cast<double>(cur) / sec});
                }
                return true;
            }, err);
            out.close();
            if (ok) {
                got = true;
                break;
            }
            last_err = label + ": " + err;
        }
        if (!got) {
            out_error = "下载失败（" + pkg.file + "）：" + last_err;
            return false;
        }
        if (!pkg.sha256.empty()) {
            std::string got_sha;
            if (!sha256_file_win(dst, got_sha) || got_sha != pkg.sha256) {
                fs::remove(dst, ec);
                out_error = "SHA-256 校验失败：" + pkg.file;
                return false;
            }
        }
        done_before += pkg.size;
        if (on_progress) {
            const double sec = std::max(0.05, std::chrono::duration<double>(std::chrono::steady_clock::now() - t_start).count());
            on_progress({i + 1, info.pending_packages.size(), pkg.name, done_before,
                         std::max(total_all, done_before), static_cast<double>(done_before) / sec});
        }
    }

    out_stage_dir_utf8 = from_fs_path(stage);
    return true;
#endif
}

bool launch_update_applier(
    const std::string& stage_dir_utf8,
    const std::string& app_dir_utf8,
    const std::string& exe_path_utf8,
    std::string& out_error) {
#ifndef _WIN32
    (void)stage_dir_utf8; (void)app_dir_utf8; (void)exe_path_utf8;
    out_error = "当前平台暂未接入静默安装";
    return false;
#else
    namespace fs = std::filesystem;
    const fs::path script_path = to_fs_path(stage_dir_utf8) / "apply_update.ps1";
    const DWORD pid = GetCurrentProcessId();
    std::ofstream f(script_path, std::ios::binary | std::ios::trunc);
    if (!f) {
        out_error = "无法写出更新脚本";
        return false;
    }
    f << "$ErrorActionPreference = 'Stop'\n"
      << "$pidToWait = " << pid << "\n"
      << "for ($i = 0; $i -lt 60; $i++) {\n"
      << "    if (-not (Get-Process -Id $pidToWait -ErrorAction SilentlyContinue)) { break }\n"
      << "    Start-Sleep -Milliseconds 250\n"
      << "}\n"
      << "$stage = '" << stage_dir_utf8 << "'\n"
      << "$dest  = '" << app_dir_utf8 << "'\n"
      << "foreach ($z in Get-ChildItem -LiteralPath $stage -Filter '*.zip') {\n"
      << "    Expand-Archive -LiteralPath $z.FullName -DestinationPath $dest -Force\n"
      << "}\n"
      << "Start-Process -FilePath '" << exe_path_utf8 << "'\n"
      << "Start-Sleep -Seconds 2\n"
      << "Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue\n";
    f.close();

    std::wstring cmd = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"" +
                       script_path.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
        out_error = "启动更新器失败";
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#endif
}

} // namespace ide::core
