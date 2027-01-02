#include "ide_updater.hpp"

#include "../../../branding/product.h"
#include "ide_project_store.hpp"

#include <yyjson.h>
#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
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
constexpr const char* kFallbackVer    = OE_VERSION;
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
        res.error = "拉取更新清单失败（尚未发布 Release 或无法连接网络）。\n" + last_err;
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
    res.latest_version          = get_str("version");
    res.min_incremental_version = get_str("min_incremental_version");
    res.reinstall_hint          = get_str("reinstall_hint");
    res.tag                     = get_str("tag");
    res.date                    = get_str("date");
    res.repo                    = get_str("repo");
    if (res.repo.empty()) res.repo = kDefaultRepo;
    res.notes          = get_str("notes");
    if (!res.min_incremental_version.empty() &&
        compare_semver(res.current_version, res.min_incremental_version) < 0) {
        res.requires_reinstall = true;
    }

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

            // 对比组件内每个文件的 SHA-256：先查 ert-manifest.json，不一致或无清单时回退为直接计算磁盘文件哈希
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

namespace {

uint16_t read_le16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u);
}

uint32_t read_le32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8u) |
           (static_cast<uint32_t>(p[2]) << 16u) |
           (static_cast<uint32_t>(p[3]) << 24u);
}

bool is_safe_zip_rel_path(std::string_view rel) noexcept {
    if (rel.empty()) return false;
    if (rel.front() == '/' || rel.front() == '\\') return false;
    for (char c : rel) {
        if (c == '\0' || c == ':') return false;
    }
    size_t pos = 0;
    while (pos < rel.size()) {
        size_t sep = rel.find_first_of("/\\", pos);
        const std::string_view seg = (sep == std::string_view::npos) ? rel.substr(pos) : rel.substr(pos, sep - pos);
        if (seg == "..") return false;
        if (sep == std::string_view::npos) break;
        pos = sep + 1;
    }
    return true;
}

#ifdef _WIN32
std::wstring quote_win_arg(const std::wstring& arg) {
    std::wstring out = L"\"";
    size_t bs = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') {
            ++bs;
        } else if (ch == L'"') {
            out.append(bs * 2 + 1, L'\\');
            out.push_back(L'"');
            bs = 0;
        } else {
            if (bs > 0) {
                out.append(bs, L'\\');
                bs = 0;
            }
            out.push_back(ch);
        }
    }
    if (bs > 0) out.append(bs * 2, L'\\');
    out.push_back(L'"');
    return out;
}

bool atomic_replace_file_with_retry(const std::filesystem::path& src,
                                    const std::filesystem::path& dst,
                                    std::string& out_error) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (dst.has_parent_path()) {
        fs::create_directories(dst.parent_path(), ec);
        if (ec) {
            out_error = "创建目标目录失败：" + from_fs_path(dst.parent_path()) + " (" + ec.message() + ")";
            return false;
        }
    }
    const fs::path tmp = dst.parent_path() / (dst.filename().wstring() + L".upd.tmp");
    DWORD last_err = 0;
    for (int attempt = 0; attempt < 24; ++attempt) {
        ::DeleteFileW(tmp.c_str());
        if (!::CopyFileW(src.c_str(), tmp.c_str(), FALSE)) {
            last_err = ::GetLastError();
            ::Sleep(250);
            continue;
        }
        if (::MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        last_err = ::GetLastError();
        ::DeleteFileW(tmp.c_str());
        ::Sleep(250);
    }
    out_error = "替换文件失败（Win32=" + std::to_string(last_err) + "）：" + from_fs_path(dst);
    return false;
}
#endif

} // namespace

bool extract_zip_file_native(
    const std::string& zip_path_utf8,
    const std::string& dest_dir_utf8,
    std::string& out_error) {
    namespace fs = std::filesystem;
    out_error.clear();
    const fs::path zip_fs = to_fs_path(zip_path_utf8);
    const fs::path dest_fs = to_fs_path(dest_dir_utf8);
    std::ifstream in(zip_fs, std::ios::binary | std::ios::ate);
    if (!in) {
        out_error = "无法打开更新包：" + zip_path_utf8;
        return false;
    }
    const std::streamoff total_off = in.tellg();
    if (total_off < 22) {
        out_error = "更新包尺寸异常：" + zip_path_utf8;
        return false;
    }
    const uint64_t file_size = static_cast<uint64_t>(total_off);

    // 定位 End of Central Directory (0x06054b50)
    const uint64_t search_len = std::min<uint64_t>(file_size, 65557ull);
    std::vector<uint8_t> tail(static_cast<size_t>(search_len));
    in.seekg(static_cast<std::streamoff>(file_size - search_len), std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(tail.data()), static_cast<std::streamsize>(tail.size()))) {
        out_error = "读取更新包尾部失败：" + zip_path_utf8;
        return false;
    }
    size_t eocd_rel = std::string::npos;
    for (size_t i = tail.size() - 22; ; --i) {
        if (read_le32(tail.data() + i) == 0x06054b50u) {
            const uint16_t cmt_len = read_le16(tail.data() + i + 20);
            if (i + 22u + cmt_len == tail.size()) {
                eocd_rel = i;
                break;
            }
        }
        if (i == 0) break;
    }
    if (eocd_rel == std::string::npos) {
        out_error = "无效 ZIP 文件（缺少 EOCD）：" + zip_path_utf8;
        return false;
    }

    const uint16_t entry_count = read_le16(tail.data() + eocd_rel + 10);
    const uint32_t cd_size     = read_le32(tail.data() + eocd_rel + 12);
    const uint32_t cd_offset   = read_le32(tail.data() + eocd_rel + 16);
    if (static_cast<uint64_t>(cd_offset) + static_cast<uint64_t>(cd_size) > file_size) {
        out_error = "无效 ZIP 中央目录越界：" + zip_path_utf8;
        return false;
    }

    std::vector<uint8_t> cd(cd_size);
    in.seekg(static_cast<std::streamoff>(cd_offset), std::ios::beg);
    if (cd_size > 0 && !in.read(reinterpret_cast<char*>(cd.data()), static_cast<std::streamsize>(cd_size))) {
        out_error = "读取 ZIP 中央目录失败：" + zip_path_utf8;
        return false;
    }

    std::error_code ec;
    fs::create_directories(dest_fs, ec);
    if (ec) {
        out_error = "无法创建解压目录：" + dest_dir_utf8;
        return false;
    }

    std::vector<uint8_t> in_buf(65536);
    std::vector<uint8_t> out_buf(65536);
    size_t pos = 0;
    for (uint16_t idx = 0; idx < entry_count; ++idx) {
        if (pos + 46 > cd.size() || read_le32(cd.data() + pos) != 0x02014b50u) {
            out_error = "ZIP 中央目录条目损坏：" + zip_path_utf8;
            return false;
        }
        const uint16_t method      = read_le16(cd.data() + pos + 10);
        const uint32_t expect_crc  = read_le32(cd.data() + pos + 16);
        const uint32_t comp_size   = read_le32(cd.data() + pos + 20);
        const uint32_t uncomp_size = read_le32(cd.data() + pos + 24);
        const uint16_t name_len    = read_le16(cd.data() + pos + 28);
        const uint16_t extra_len   = read_le16(cd.data() + pos + 30);
        const uint16_t cmt_len     = read_le16(cd.data() + pos + 32);
        const uint32_t lfh_offset  = read_le32(cd.data() + pos + 42);
        if (pos + 46u + name_len + extra_len + cmt_len > cd.size()) {
            out_error = "ZIP 条目元数据越界：" + zip_path_utf8;
            return false;
        }
        std::string entry_name(reinterpret_cast<const char*>(cd.data() + pos + 46), name_len);
        pos += 46u + name_len + extra_len + cmt_len;

        if (!is_safe_zip_rel_path(entry_name)) {
            out_error = "拒绝不安全的 ZIP 路径：" + entry_name;
            return false;
        }
        const bool is_dir = (!entry_name.empty() && (entry_name.back() == '/' || entry_name.back() == '\\'));
        const fs::path out_path = dest_fs / to_fs_path(entry_name);
        if (is_dir) {
            fs::create_directories(out_path, ec);
            continue;
        }
        if (out_path.has_parent_path()) {
            fs::create_directories(out_path.parent_path(), ec);
            if (ec) {
                out_error = "创建子目录失败：" + from_fs_path(out_path.parent_path());
                return false;
            }
        }

        // 读取 Local File Header (30 字节) 定位压缩流起点
        uint8_t lfh[30]{};
        if (static_cast<uint64_t>(lfh_offset) + 30ull > file_size) {
            out_error = "ZIP 本地文件头越界：" + entry_name;
            return false;
        }
        in.seekg(static_cast<std::streamoff>(lfh_offset), std::ios::beg);
        if (!in.read(reinterpret_cast<char*>(lfh), sizeof(lfh)) || read_le32(lfh) != 0x04034b50u) {
            out_error = "ZIP 本地文件头损坏：" + entry_name;
            return false;
        }
        const uint16_t lfh_name_len  = read_le16(lfh + 26);
        const uint16_t lfh_extra_len = read_le16(lfh + 28);
        const uint64_t data_off = static_cast<uint64_t>(lfh_offset) + 30ull + lfh_name_len + lfh_extra_len;
        if (data_off + comp_size > file_size) {
            out_error = "ZIP 文件体越界：" + entry_name;
            return false;
        }
        in.seekg(static_cast<std::streamoff>(data_off), std::ios::beg);

        std::ofstream out(out_path, std::ios::binary | std::ios::trunc);
        if (!out) {
            out_error = "无法写出解压文件：" + from_fs_path(out_path);
            return false;
        }

        uLong running_crc = ::crc32(0L, Z_NULL, 0);
        uint64_t written = 0;
        if (method == 0u) {
            uint64_t rem = comp_size;
            while (rem > 0) {
                const size_t chunk = static_cast<size_t>(std::min<uint64_t>(rem, in_buf.size()));
                if (!in.read(reinterpret_cast<char*>(in_buf.data()), static_cast<std::streamsize>(chunk))) {
                    out_error = "读取 STORE 条目失败：" + entry_name;
                    return false;
                }
                out.write(reinterpret_cast<const char*>(in_buf.data()), static_cast<std::streamsize>(chunk));
                if (!out) {
                    out_error = "写入文件失败：" + from_fs_path(out_path);
                    return false;
                }
                running_crc = ::crc32(running_crc, in_buf.data(), static_cast<uInt>(chunk));
                written += chunk;
                rem -= chunk;
            }
        } else if (method == 8u) {
            z_stream zs{};
            if (::inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
                out_error = "初始化 zlib 解压器失败：" + entry_name;
                return false;
            }
            uint64_t rem = comp_size;
            int zret = Z_OK;
            bool stream_err = false;
            while (zret != Z_STREAM_END) {
                if (zs.avail_in == 0) {
                    if (rem == 0) break;
                    const size_t chunk = static_cast<size_t>(std::min<uint64_t>(rem, in_buf.size()));
                    if (!in.read(reinterpret_cast<char*>(in_buf.data()), static_cast<std::streamsize>(chunk))) {
                        stream_err = true;
                        break;
                    }
                    rem -= chunk;
                    zs.next_in = in_buf.data();
                    zs.avail_in = static_cast<uInt>(chunk);
                }
                zs.next_out = out_buf.data();
                zs.avail_out = static_cast<uInt>(out_buf.size());
                zret = ::inflate(&zs, Z_NO_FLUSH);
                if (zret != Z_OK && zret != Z_STREAM_END) {
                    stream_err = true;
                    break;
                }
                const size_t produced = out_buf.size() - zs.avail_out;
                if (produced > 0) {
                    out.write(reinterpret_cast<const char*>(out_buf.data()), static_cast<std::streamsize>(produced));
                    if (!out) {
                        stream_err = true;
                        break;
                    }
                    running_crc = ::crc32(running_crc, out_buf.data(), static_cast<uInt>(produced));
                    written += produced;
                }
            }
            ::inflateEnd(&zs);
            if (stream_err || zret != Z_STREAM_END) {
                out_error = "DEFLATE 解压失败：" + entry_name;
                return false;
            }
        } else {
            out_error = "不支持的 ZIP 压缩方式 (" + std::to_string(method) + ")：" + entry_name;
            return false;
        }
        out.close();
        if (written != uncomp_size || static_cast<uint32_t>(running_crc) != expect_crc) {
            out_error = "解压校验失败（尺寸或 CRC-32 不匹配）：" + entry_name;
            return false;
        }
    }
    return true;
}

bool apply_staged_update_directory(
    const std::string& stage_dir_utf8,
    const std::string& app_dir_utf8,
    std::string& out_log,
    std::string& out_error) {
    namespace fs = std::filesystem;
    out_log.clear();
    out_error.clear();
    const fs::path stage_fs = to_fs_path(stage_dir_utf8);
    const fs::path app_fs   = to_fs_path(app_dir_utf8);
    const fs::path ext_fs   = stage_fs / "extracted";
    std::error_code ec;
    fs::remove_all(ext_fs, ec);
    fs::create_directories(ext_fs, ec);
    if (ec) {
        out_error = "无法创建临时解压目录：" + from_fs_path(ext_fs);
        out_log += "[ERROR] " + out_error + "\n";
        return false;
    }

    std::vector<fs::path> zips;
    for (const auto& entry : fs::directory_iterator(stage_fs, ec)) {
        if (!entry.is_regular_file()) continue;
        std::string ext = lower_ascii(from_fs_path(entry.path().extension()));
        if (ext == ".zip") zips.push_back(entry.path());
    }
    std::sort(zips.begin(), zips.end());
    if (zips.empty()) {
        out_error = "暂存目录中未找到任何更新包 (.zip)：" + stage_dir_utf8;
        out_log += "[ERROR] " + out_error + "\n";
        return false;
    }

    for (const auto& zp : zips) {
        out_log += "[EXTRACT] " + from_fs_path(zp.filename()) + "\n";
        if (!extract_zip_file_native(from_fs_path(zp), from_fs_path(ext_fs), out_error)) {
            out_log += "[ERROR] " + out_error + "\n";
            return false;
        }
    }

    size_t replaced = 0;
    for (const auto& entry : fs::recursive_directory_iterator(ext_fs, ec)) {
        if (!entry.is_regular_file()) continue;
        const fs::path rel = fs::relative(entry.path(), ext_fs, ec);
        if (ec || rel.empty()) continue;
        const fs::path dst = app_fs / rel;
#ifdef _WIN32
        if (!atomic_replace_file_with_retry(entry.path(), dst, out_error)) {
            out_log += "[ERROR] " + out_error + "\n";
            return false;
        }
#else
        if (dst.has_parent_path()) fs::create_directories(dst.parent_path(), ec);
        fs::copy_file(entry.path(), dst, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            out_error = "替换文件失败：" + from_fs_path(dst) + " (" + ec.message() + ")";
            out_log += "[ERROR] " + out_error + "\n";
            return false;
        }
#endif
        ++replaced;
    }
    out_log += "[OK] 已更新 " + std::to_string(replaced) + " 个文件。\n";
    return true;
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
    const fs::path stage_fs = to_fs_path(stage_dir_utf8);
    const fs::path src_exe  = to_fs_path(exe_path_utf8);
    const fs::path helper_exe = stage_fs / "EasyLens_updater.exe";
    const fs::path task_path  = stage_fs / "apply_task.json";

    // 复制当前静态链接主程序为独立原生更新器，彻底摆脱 PowerShell 签名策略与编码问题
    std::error_code ec;
    fs::copy_file(src_exe, helper_exe, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        out_error = "复制原生更新器失败：" + ec.message();
        return false;
    }

    yyjson_mut_doc* mdoc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val* root = yyjson_mut_obj(mdoc);
    yyjson_mut_doc_set_root(mdoc, root);
    yyjson_mut_obj_add_uint(mdoc, root, "pid", static_cast<uint64_t>(::GetCurrentProcessId()));
    yyjson_mut_obj_add_str(mdoc, root, "stage_dir", stage_dir_utf8.c_str());
    yyjson_mut_obj_add_str(mdoc, root, "app_dir", app_dir_utf8.c_str());
    yyjson_mut_obj_add_str(mdoc, root, "exe_path", exe_path_utf8.c_str());
    size_t json_len = 0;
    char* json_raw = yyjson_mut_write(mdoc, YYJSON_WRITE_PRETTY, &json_len);
    yyjson_mut_doc_free(mdoc);
    if (!json_raw) {
        out_error = "序列化更新任务清单失败";
        return false;
    }
    {
        std::ofstream tf(task_path, std::ios::binary | std::ios::trunc);
        if (!tf) {
            std::free(json_raw);
            out_error = "无法写出更新任务清单：" + from_fs_path(task_path);
            return false;
        }
        tf.write(json_raw, static_cast<std::streamsize>(json_len));
    }
    std::free(json_raw);

    std::wstring cmd = quote_win_arg(helper_exe.wstring()) + L" --apply-update " + quote_win_arg(task_path.wstring());
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!::CreateProcessW(helper_exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                          DETACHED_PROCESS, nullptr, stage_fs.c_str(), &si, &pi)) {
        out_error = "启动原生更新器失败（Win32=" + std::to_string(::GetLastError()) + "）";
        return false;
    }
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    return true;
#endif
}

int run_update_applier_worker(const std::string& task_json_utf8) {
#ifndef _WIN32
    (void)task_json_utf8;
    return 1;
#else
    namespace fs = std::filesystem;
    const fs::path task_fs = to_fs_path(task_json_utf8);
    std::ifstream in(task_fs, std::ios::binary);
    if (!in) return 2;
    std::string raw((std::istreambuf_iterator<char>(in)), {});
    in.close();

    yyjson_doc* doc = yyjson_read(raw.data(), raw.size(), 0);
    if (!doc) return 3;
    yyjson_val* root = yyjson_doc_get_root(doc);
    auto get_str = [&](const char* k) -> std::string {
        yyjson_val* v = yyjson_obj_get(root, k);
        return yyjson_is_str(v) ? std::string(yyjson_get_str(v)) : std::string{};
    };
    const uint64_t wait_pid = yyjson_is_uint(yyjson_obj_get(root, "pid"))
        ? yyjson_get_uint(yyjson_obj_get(root, "pid")) : 0ull;
    const std::string stage_dir = get_str("stage_dir");
    const std::string app_dir   = get_str("app_dir");
    const std::string exe_path  = get_str("exe_path");
    yyjson_doc_free(doc);

    if (stage_dir.empty() || app_dir.empty() || exe_path.empty()) return 4;

    if (wait_pid > 0) {
        if (HANDLE hp = ::OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(wait_pid))) {
            ::WaitForSingleObject(hp, 120000);
            ::CloseHandle(hp);
        }
        ::Sleep(300);
    }

    std::string log, err;
    const bool ok = apply_staged_update_directory(stage_dir, app_dir, log, err);
    const fs::path log_path = to_fs_path(stage_dir) / "apply_update.log";
    {
        std::ofstream lf(log_path, std::ios::binary | std::ios::trunc);
        if (lf) lf.write(log.data(), static_cast<std::streamsize>(log.size()));
    }

    if (!ok) {
        const std::string msg =
            "易镜自动更新未能完成：\n" + err +
            "\n\n若安装目录位于受保护位置或文件被占用，请关闭所有易镜进程后重试，或下载最新安装包覆盖安装。\n日志：" +
            from_fs_path(log_path);
        ::MessageBoxW(nullptr, to_wide(msg).c_str(), L"易镜更新失败", MB_OK | MB_ICONERROR);
        return 5;
    }

    const fs::path exe_fs = to_fs_path(exe_path);
    std::wstring cmd = quote_win_arg(exe_fs.wstring()) + L" --cleanup-update-stage " +
                       quote_win_arg(to_fs_path(stage_dir).wstring());
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (::CreateProcessW(exe_fs.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                         0, nullptr, to_fs_path(app_dir).c_str(), &si, &pi)) {
        ::CloseHandle(pi.hThread);
        ::CloseHandle(pi.hProcess);
    }
    return 0;
#endif
}

void schedule_cleanup_update_stage(const std::string& stage_dir_utf8) {
    if (stage_dir_utf8.empty()) return;
    std::thread([stage_dir_utf8]() {
        namespace fs = std::filesystem;
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        const fs::path stage_fs = to_fs_path(stage_dir_utf8);
        const std::string fname = from_fs_path(stage_fs.filename());
        if (fname.rfind("EasyLens_Update_", 0) != 0) return;
        std::error_code ec;
        for (int i = 0; i < 6; ++i) {
            fs::remove_all(stage_fs, ec);
            if (!fs::exists(stage_fs, ec)) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
    }).detach();
}

} // namespace ide::core
