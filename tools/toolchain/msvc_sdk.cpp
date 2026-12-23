#include "manager.h"

#include <windows.h>
#include <msi.h>
#include <msiquery.h>
#include <setupapi.h>
#include <shellapi.h>
#include <yyjson.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace tc {
namespace {

constexpr const wchar_t *kRequiredMsvcLibs[] = {
    L"libcmt.lib",
    L"libvcruntime.lib",
    L"libcpmt.lib",
    L"oldnames.lib",
};

constexpr const wchar_t *kRequiredWinSdkLibs[] = {
    L"kernel32.lib",
    L"user32.lib",
    L"gdi32.lib",
    L"advapi32.lib",
    L"ole32.lib",
    L"shell32.lib",
    L"ws2_32.lib",
    L"bcrypt.lib",
    L"libucrt.lib",
};

constexpr const wchar_t *kVsChannelUrl = L"https://aka.ms/vs/stable/channel";
constexpr const wchar_t *kMsLicenseUrl = L"https://visualstudio.microsoft.com/license-terms/";

bool is_file(const fs::path &p) {
    std::error_code ec;
    return !p.empty() && fs::is_regular_file(p, ec) && !ec;
}

template <size_t N>
bool has_all_libs_in_base(const fs::path &libBase, const wchar_t *const (&names)[N]) {
    for (const wchar_t *arch : {L"x86", L"x64"}) {
        const auto dir = libBase / arch;
        for (const wchar_t *name : names) {
            if (!is_file(dir / name)) return false;
        }
    }
    return true;
}

void check_cancel(const Context &ctx) {
    if (ctx.cancelled && ctx.cancelled()) throw std::runtime_error("已取消安装。");
}

void log_msg(const Context &ctx, const std::wstring &msg) {
    if (ctx.log) ctx.log(msg);
}

void check_capacity(fs::path target, uintmax_t mib) {
    std::error_code ec;
    while (!fs::exists(target, ec) && target.has_relative_path())
        target = target.parent_path();
    const auto info = fs::space(target, ec);
    if (ec || info.available < (mib << 20))
        throw std::runtime_error(
            utf8(target.wstring() + L" 至少需保留 " + std::to_wstring(mib) + L" MiB 可用空间"));
}

std::string ascii_lower(std::string_view s) {
    std::string out(s.size(), '\0');
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        out[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
    }
    return out;
}

std::wstring ascii_lower_w(std::wstring_view s) {
    std::wstring out(s.size(), L'\0');
    for (size_t i = 0; i < s.size(); ++i) {
        const wchar_t c = s[i];
        out[i] = (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c - L'A' + L'a') : c;
    }
    return out;
}

std::string normalize_rel_path(std::string_view s) {
    std::string out = ascii_lower(s);
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

bool is_hex_sha256(std::string_view s) {
    if (s.size() != 64) return false;
    for (char c : s) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!ok) return false;
    }
    return true;
}

bool is_safe_leaf_name(std::wstring_view name) {
    if (name.empty() || name == L"." || name == L"..") return false;
    for (wchar_t c : name) {
        if (c == L'/' || c == L'\\' || c == L':' || c == L'\0' || c < 32) return false;
    }
    return true;
}

bool ends_with_ci(std::wstring_view text, std::wstring_view suffix) {
    if (text.size() < suffix.size()) return false;
    return ascii_lower_w(text.substr(text.size() - suffix.size())) == ascii_lower_w(suffix);
}

std::vector<uint64_t> parse_version(std::string_view s) {
    std::vector<uint64_t> parts;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] < '0' || s[i] > '9') break;
        uint64_t v = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
            v = v * 10 + uint64_t(s[i] - '0');
            ++i;
        }
        parts.push_back(v);
        if (i < s.size() && s[i] == '.')
            ++i;
        else
            break;
    }
    return parts;
}

void move_file_safe(const fs::path &src, const fs::path &dst) {
    if (!MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        const DWORD err = GetLastError();
        throw std::runtime_error("移动文件失败: " + utf8(dst.filename().wstring()) + " (Win32 " +
                                 std::to_string(err) + ")");
    }
}

struct DirCleanupGuard {
    fs::path dir;
    bool active = true;
    explicit DirCleanupGuard(fs::path p) : dir(std::move(p)) {}
    ~DirCleanupGuard() {
        if (active && !dir.empty()) {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    }
    void release() { active = false; }
};

struct JsonDoc {
    yyjson_doc *doc{};
    explicit JsonDoc(yyjson_doc *d) : doc(d) {}
    ~JsonDoc() {
        if (doc) yyjson_doc_free(doc);
    }
    JsonDoc(const JsonDoc &) = delete;
    JsonDoc &operator=(const JsonDoc &) = delete;
};

JsonDoc parse_json_bytes(std::string_view raw, const char *label) {
    if (raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB && static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.remove_prefix(3);
    }
    yyjson_read_err err{};
    yyjson_doc *doc = yyjson_read_opts(const_cast<char *>(raw.data()), raw.size(), 0, nullptr, &err);
    if (!doc)
        throw std::runtime_error(std::string("解析 ") + label + " 失败: " +
                                 (err.msg ? err.msg : "无效 JSON"));
    return JsonDoc(doc);
}

std::string_view json_str(yyjson_val *obj, const char *key) {
    yyjson_val *val = yyjson_obj_get(obj, key);
    if (!val || !yyjson_is_str(val)) return {};
    return std::string_view(yyjson_get_str(val), yyjson_get_len(val));
}

struct PayloadInfo {
    std::wstring url;
    std::wstring sha256;
    std::string fileName;
    uint64_t size{};
};

bool read_payload(yyjson_val *payloadObj, PayloadInfo &out) {
    if (!payloadObj || !yyjson_is_obj(payloadObj)) return false;
    const auto urlUtf8 = json_str(payloadObj, "url");
    const auto shaUtf8 = json_str(payloadObj, "sha256");
    const auto fnUtf8 = json_str(payloadObj, "fileName");
    if (urlUtf8.empty() || !is_hex_sha256(shaUtf8) || fnUtf8.empty()) return false;
    const auto urlW = wide(urlUtf8);
    if (!is_microsoft_download_url(urlW, false)) return false;
    out.url = urlW;
    out.sha256 = wide(shaUtf8);
    out.fileName.assign(fnUtf8.begin(), fnUtf8.end());
    if (yyjson_val *sz = yyjson_obj_get(payloadObj, "size"); sz && yyjson_is_uint(sz))
        out.size = yyjson_get_uint(sz);
    return true;
}

void download_verified(const Context &ctx, const PayloadInfo &payload, const fs::path &dest,
                       uint64_t &totalBytes) {
    if (!is_microsoft_download_url(payload.url, false))
        throw std::runtime_error("拒绝从非微软官方域名下载组件包。");
    if (payload.sha256.size() != 64)
        throw std::runtime_error("组件包缺少 64 位 SHA-256 校验值。");
    download(ctx, payload.url, dest, payload.sha256);
    std::error_code ec;
    const auto sz = fs::file_size(dest, ec);
    if (!ec) totalBytes += sz;
}

void confirm_microsoft_license(const Context &ctx) {
    const std::wstring destDir = (ctx.root / L"tools/sdk/lib").lexically_normal().make_preferred().wstring();
    const std::wstring body =
        L"Windows 单文件静态编译需要 MSVC CRT 与 Windows SDK 静态链接库（.lib）。\n\n"
        L"工具链管理器将直接从微软官方服务器（download.visualstudio.microsoft.com）精简下载所需 .lib"
        L"（约 300 MiB，无需管理员权限、不安装 Visual Studio）到：\n" +
        destDir +
        L"\n\n请先阅读微软官方 Visual Studio Build Tools 与 Windows SDK 许可协议：\n" +
        kMsLicenseUrl +
        L"\n\n选择“是”表示已阅读、同意协议并开始下载。\n"
        L"选择“否”在浏览器中打开微软许可协议页面。\n"
        L"选择“取消”停止安装。";
    for (;;) {
        check_cancel(ctx);
        const int reply = MessageBoxW(nullptr, body.c_str(), L"Microsoft Visual Studio / Windows SDK 许可协议",
                                      MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON3 | MB_SETFOREGROUND);
        if (reply == IDYES) return;
        if (reply != IDNO) throw std::runtime_error("已取消 MSVC / Windows SDK 下载");
        ShellExecuteW(nullptr, L"open", kMsLicenseUrl, nullptr, nullptr, SW_SHOW);
        check_cancel(ctx);
    }
}

struct SelectedManifest {
    PayloadInfo crtX86;
    PayloadInfo crtX64;
    PayloadInfo crtStoreX86;
    PayloadInfo crtStoreX64;
    std::wstring msvcVersion;
    bool hasCrt{};

    PayloadInfo msiX86;
    PayloadInfo msiX64;
    PayloadInfo msiStore;
    PayloadInfo msiUcrt;
    std::unordered_map<std::string, PayloadInfo> cabByPath;
    std::unordered_map<std::string, PayloadInfo> cabByName;
    std::wstring sdkVersion;
    bool hasSdk{};
};

bool is_numeric_dotted(std::string_view s) {
    if (s.empty() || s.front() == '.' || s.back() == '.') return false;
    bool prevDot = false;
    for (char c : s) {
        if (c == '.') {
            if (prevDot) return false;
            prevDot = true;
        } else if (c >= '0' && c <= '9') {
            prevDot = false;
        } else {
            return false;
        }
    }
    return true;
}

SelectedManifest parse_vs_manifest(yyjson_doc *doc, bool needMsvc, bool needSdk) {
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *packages = root ? yyjson_obj_get(root, "packages") : nullptr;
    if (!packages || !yyjson_is_arr(packages))
        throw std::runtime_error("微软官方清单缺少 packages 列表。");

    struct CrtCandidate {
        std::vector<uint64_t> version;
        std::string versionStr;
        PayloadInfo payload;
        bool present{};
    };
    struct CrtPair {
        std::vector<uint64_t> prefixVer;
        CrtCandidate x86;
        CrtCandidate x64;
        CrtCandidate storeX86;
        CrtCandidate storeX64;
    };
    std::map<std::string, CrtPair> crtPairs;

    struct SdkCandidate {
        int tier{};
        std::vector<uint64_t> version;
        std::vector<uint64_t> idVer;
        std::string versionStr;
        yyjson_val *payloads{};
        PayloadInfo msiX86, msiX64, msiStore, msiUcrt;
    };
    SdkCandidate bestSdk;
    bool foundSdk = false;

    constexpr std::string_view kVcPrefix = "Microsoft.VC.";
    constexpr std::string_view kX86Suffix = ".CRT.x86.Desktop.base";
    constexpr std::string_view kX64Suffix = ".CRT.x64.Desktop.base";
    constexpr std::string_view kStoreX86Suffix = ".CRT.x86.Store.base";
    constexpr std::string_view kStoreX64Suffix = ".CRT.x64.Store.base";
    constexpr std::string_view kMsiX86 = "installers/windows sdk desktop libs x86-x86_en-us.msi";
    constexpr std::string_view kMsiX64 = "installers/windows sdk desktop libs x64-x86_en-us.msi";
    constexpr std::string_view kMsiStore = "installers/windows sdk for windows store apps libs-x86_en-us.msi";
    constexpr std::string_view kMsiUcrt = "installers/universal crt headers libraries and sources-x86_en-us.msi";

    size_t idx = 0, max = 0;
    yyjson_val *pkg = nullptr;
    yyjson_arr_foreach(packages, idx, max, pkg) {
        if (!yyjson_is_obj(pkg)) continue;
        const auto id = json_str(pkg, "id");
        if (id.empty()) continue;
        yyjson_val *payloads = yyjson_obj_get(pkg, "payloads");
        if (!payloads || !yyjson_is_arr(payloads) || yyjson_arr_size(payloads) == 0) continue;

        if (needMsvc && id.starts_with(kVcPrefix)) {
            int crtKind = 0; // 1=x86 Desktop, 2=x64 Desktop, 3=x86 Store, 4=x64 Store
            size_t suffixLen = 0;
            if (id.ends_with(kX86Suffix)) {
                crtKind = 1;
                suffixLen = kX86Suffix.size();
            } else if (id.ends_with(kX64Suffix)) {
                crtKind = 2;
                suffixLen = kX64Suffix.size();
            } else if (id.ends_with(kStoreX86Suffix)) {
                crtKind = 3;
                suffixLen = kStoreX86Suffix.size();
            } else if (id.ends_with(kStoreX64Suffix)) {
                crtKind = 4;
                suffixLen = kStoreX64Suffix.size();
            }
            if (crtKind != 0 && id.size() > kVcPrefix.size() + suffixLen) {
                const auto middle = id.substr(kVcPrefix.size(), id.size() - kVcPrefix.size() - suffixLen);
                if (is_numeric_dotted(middle)) {
                    PayloadInfo chosen;
                    bool foundVsix = false;
                    size_t pi = 0, pm = 0;
                    yyjson_val *pv = nullptr;
                    yyjson_arr_foreach(payloads, pi, pm, pv) {
                        PayloadInfo info;
                        if (read_payload(pv, info) && ascii_lower(info.fileName).ends_with(".vsix")) {
                            chosen = std::move(info);
                            foundVsix = true;
                            break;
                        }
                    }
                    if (foundVsix) {
                        const auto verStr = json_str(pkg, "version");
                        const auto ver = parse_version(verStr);
                        auto &pair = crtPairs[std::string(middle)];
                        if (pair.prefixVer.empty()) pair.prefixVer = parse_version(middle);
                        auto &slot = (crtKind == 1)   ? pair.x86
                                     : (crtKind == 2) ? pair.x64
                                     : (crtKind == 3) ? pair.storeX86
                                                      : pair.storeX64;
                        if (!slot.present || ver > slot.version) {
                            slot.version = ver;
                            slot.versionStr.assign(verStr.begin(), verStr.end());
                            slot.payload = std::move(chosen);
                            slot.present = true;
                        }
                    }
                }
            }
        }

        if (needSdk && (id.starts_with("Win11SDK_10.0.") || id.starts_with("Win10SDK_10.0."))) {
            const int tier = id.starts_with("Win11SDK_10.0.") ? 2 : 1;
            const auto idSuffix = id.substr(id.find('_') + 1);
            PayloadInfo msiX86, msiX64, msiStore, msiUcrt;
            bool hasX86 = false, hasX64 = false, hasStore = false, hasUcrt = false;
            size_t pi = 0, pm = 0;
            yyjson_val *pv = nullptr;
            yyjson_arr_foreach(payloads, pi, pm, pv) {
                PayloadInfo info;
                if (!read_payload(pv, info)) continue;
                const auto norm = normalize_rel_path(info.fileName);
                if (norm == kMsiX86) {
                    msiX86 = std::move(info);
                    hasX86 = true;
                } else if (norm == kMsiX64) {
                    msiX64 = std::move(info);
                    hasX64 = true;
                } else if (norm == kMsiStore) {
                    msiStore = std::move(info);
                    hasStore = true;
                } else if (norm == kMsiUcrt) {
                    msiUcrt = std::move(info);
                    hasUcrt = true;
                }
            }
            if (hasX86 && hasX64 && hasStore && hasUcrt) {
                const auto verStr = json_str(pkg, "version");
                const auto ver = parse_version(verStr);
                const auto idVer = parse_version(idSuffix);
                const bool better = !foundSdk || tier > bestSdk.tier ||
                                    (tier == bestSdk.tier &&
                                     (ver > bestSdk.version || (ver == bestSdk.version && idVer > bestSdk.idVer)));
                if (better) {
                    bestSdk.tier = tier;
                    bestSdk.version = ver;
                    bestSdk.idVer = idVer;
                    bestSdk.versionStr.assign(verStr.begin(), verStr.end());
                    bestSdk.payloads = payloads;
                    bestSdk.msiX86 = std::move(msiX86);
                    bestSdk.msiX64 = std::move(msiX64);
                    bestSdk.msiStore = std::move(msiStore);
                    bestSdk.msiUcrt = std::move(msiUcrt);
                    foundSdk = true;
                }
            }
        }
    }

    SelectedManifest selected;
    if (needMsvc) {
        const CrtPair *bestPair = nullptr;
        std::vector<uint64_t> bestVer;
        for (const auto &[prefix, pair] : crtPairs) {
            if (!pair.x86.present || !pair.x64.present || !pair.storeX86.present || !pair.storeX64.present) continue;
            const auto &pairVer = std::min({pair.x86.version, pair.x64.version,
                                            pair.storeX86.version, pair.storeX64.version});
            if (!bestPair || pairVer > bestVer ||
                (pairVer == bestVer && pair.prefixVer > bestPair->prefixVer)) {
                bestPair = &pair;
                bestVer = pairVer;
            }
        }
        if (!bestPair) throw std::runtime_error("微软官方清单中未找到成对的 MSVC CRT x86/x64 组件。");
        selected.crtX86 = bestPair->x86.payload;
        selected.crtX64 = bestPair->x64.payload;
        selected.crtStoreX86 = bestPair->storeX86.payload;
        selected.crtStoreX64 = bestPair->storeX64.payload;
        selected.msvcVersion = wide(bestPair->x64.versionStr);
        selected.hasCrt = true;
    }

    if (needSdk) {
        if (!foundSdk) throw std::runtime_error("微软官方清单中未找到可用的 Windows SDK 静态库组件。");
        selected.msiX86 = std::move(bestSdk.msiX86);
        selected.msiX64 = std::move(bestSdk.msiX64);
        selected.msiStore = std::move(bestSdk.msiStore);
        selected.msiUcrt = std::move(bestSdk.msiUcrt);
        selected.sdkVersion = wide(bestSdk.versionStr);
        size_t pi = 0, pm = 0;
        yyjson_val *pv = nullptr;
        yyjson_arr_foreach(bestSdk.payloads, pi, pm, pv) {
            PayloadInfo info;
            if (!read_payload(pv, info)) continue;
            const auto norm = normalize_rel_path(info.fileName);
            if (!norm.ends_with(".cab")) continue;
            selected.cabByPath[norm] = info;
            const size_t slash = norm.rfind('/');
            const std::string base = (slash == std::string::npos) ? norm : norm.substr(slash + 1);
            selected.cabByName.try_emplace(base, std::move(info));
        }
        selected.hasSdk = true;
    }

    return selected;
}

fs::path system_tar_exe() {
    wchar_t sysDir[MAX_PATH]{};
    const UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (!n || n >= MAX_PATH) throw std::runtime_error("无法定位 Windows System32 目录。");
    const fs::path tar = fs::path(sysDir) / L"tar.exe";
    if (!is_file(tar)) throw std::runtime_error("需要 Windows 自带的 tar.exe 来解压 MSVC CRT 包。");
    return tar;
}

size_t extract_crt_vsix(const Context &ctx, const PayloadInfo &payload, const wchar_t *arch,
                        const wchar_t *tag, const fs::path &stagingArchDir, uint64_t &totalBytes) {
    check_cancel(ctx);
    const fs::path vsixPath = ctx.temp / (std::wstring(L"msvc-crt-") + tag + L".vsix");
    const fs::path unpackDir = ctx.temp / (std::wstring(L"vsix-") + tag);
    DirCleanupGuard unpackGuard(unpackDir);
    std::error_code ec;
    fs::remove(vsixPath, ec);
    fs::remove_all(unpackDir, ec);
    fs::create_directories(unpackDir);

    log_msg(ctx, std::wstring(L"正在下载 MSVC CRT (") + tag + L")…");
    download_verified(ctx, payload, vsixPath, totalBytes);
    check_cancel(ctx);

    log_msg(ctx, std::wstring(L"正在解压 MSVC CRT (") + tag + L")…");
    const int rc = run_hidden(system_tar_exe(), {L"-xf", vsixPath.wstring(), L"-C", unpackDir.wstring()},
                              ctx.cancelled);
    fs::remove(vsixPath, ec);
    if (rc != 0) throw std::runtime_error("解压 MSVC CRT 包失败，退出码 " + std::to_string(rc));
    check_cancel(ctx);

    const fs::path msvcRoot = unpackDir / L"Contents/VC/Tools/MSVC";
    if (!fs::is_directory(msvcRoot, ec))
        throw std::runtime_error("MSVC CRT 包缺少 Contents/VC/Tools/MSVC 目录。");

    fs::path bestLibDir;
    std::vector<uint64_t> bestVer;
    ec.clear();
    for (fs::directory_iterator it(msvcRoot, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code itemEc;
        if (it->is_symlink(itemEc)) continue;
        if (itemEc) throw std::runtime_error("检查 MSVC 版本目录属性失败: " + itemEc.message());
        if (!it->is_directory(itemEc)) {
            if (itemEc) throw std::runtime_error("检查 MSVC 版本目录失败: " + itemEc.message());
            continue;
        }
        const fs::path candidate = it->path() / L"lib" / arch;
        if (!fs::is_directory(candidate, itemEc)) {
            if (itemEc) throw std::runtime_error("检查 MSVC lib 目录失败: " + itemEc.message());
            continue;
        }
        const auto ver = parse_version(utf8(it->path().filename().wstring()));
        if (bestLibDir.empty() || ver > bestVer) {
            bestLibDir = candidate;
            bestVer = ver;
        }
    }
    if (ec) throw std::runtime_error("遍历 MSVC 版本目录失败: " + ec.message());
    if (bestLibDir.empty())
        throw std::runtime_error("MSVC CRT 包中未找到 lib/" + utf8(arch) + " 目录。");

    size_t count = 0;
    ec.clear();
    for (fs::directory_iterator it(bestLibDir, ec), end; !ec && it != end; it.increment(ec)) {
        check_cancel(ctx);
        std::error_code itemEc;
        if (it->is_symlink(itemEc)) continue;
        if (itemEc) throw std::runtime_error("检查 MSVC CRT 文件属性失败: " + itemEc.message());
        if (!it->is_regular_file(itemEc)) {
            if (itemEc) throw std::runtime_error("检查 MSVC CRT 文件失败: " + itemEc.message());
            continue;
        }
        const std::wstring name = it->path().filename().wstring();
        if (!is_safe_leaf_name(name) || !ends_with_ci(name, L".lib")) continue;
        const std::wstring lowerName = ascii_lower_w(name);
        move_file_safe(it->path(), stagingArchDir / lowerName);
        ++count;
    }
    if (ec) throw std::runtime_error("遍历 MSVC CRT 静态库目录失败: " + ec.message());
    if (!count) throw std::runtime_error("未能从 MSVC CRT 包中提取到任何 .lib 文件。");
    return count;
}

struct MsiHandle {
    MSIHANDLE h{};
    ~MsiHandle() {
        if (h) MsiCloseHandle(h);
    }
    MsiHandle() = default;
    MsiHandle(const MsiHandle &) = delete;
    MsiHandle &operator=(const MsiHandle &) = delete;
};

std::wstring msi_record_string(MSIHANDLE rec, UINT field) {
    DWORD len = 256;
    std::wstring buf(len, L'\0');
    UINT st = MsiRecordGetStringW(rec, field, buf.data(), &len);
    if (st == ERROR_MORE_DATA) {
        buf.resize(len + 1);
        ++len;
        st = MsiRecordGetStringW(rec, field, buf.data(), &len);
    }
    if (st != ERROR_SUCCESS) return {};
    buf.resize(len);
    return buf;
}

std::wstring msi_long_name(std::wstring_view raw) {
    const size_t bar = raw.find(L'|');
    return std::wstring(bar == std::wstring_view::npos ? raw : raw.substr(bar + 1));
}

struct MsiWantedFile {
    std::wstring arch;
    std::wstring destName;
    std::string cabinet;
};

struct MsiPlan {
    std::unordered_map<std::wstring, MsiWantedFile> wantedByKey;
    std::vector<std::string> orderedCabs;
};

MsiPlan inspect_msi(const fs::path &msiPath) {
    MsiHandle db;
    if (const UINT st = MsiOpenDatabaseW(msiPath.c_str(), MSIDBOPEN_READONLY, &db.h); st != ERROR_SUCCESS)
        throw std::runtime_error("无法打开 MSI 数据库: " + utf8(msiPath.filename().wstring()) + " (Win32 " +
                                 std::to_string(st) + ")");

    struct MediaRow {
        int lastSequence{};
        std::string cabinet;
    };
    std::vector<MediaRow> media;
    {
        MsiHandle view;
        if (MsiDatabaseOpenViewW(db.h, L"SELECT `LastSequence`, `Cabinet` FROM `Media`", &view.h) != ERROR_SUCCESS ||
            MsiViewExecute(view.h, 0) != ERROR_SUCCESS)
            throw std::runtime_error("无法读取 MSI Media 表。");
        for (;;) {
            MsiHandle rec;
            const UINT st = MsiViewFetch(view.h, &rec.h);
            if (st == ERROR_NO_MORE_ITEMS) break;
            if (st != ERROR_SUCCESS) throw std::runtime_error("读取 MSI Media 记录失败。");
            const int lastSeq = MsiRecordGetInteger(rec.h, 1);
            std::wstring cab = msi_record_string(rec.h, 2);
            if (lastSeq == MSI_NULL_INTEGER || cab.empty()) continue;
            if (cab.front() == L'#') cab.erase(cab.begin());
            media.push_back({lastSeq, ascii_lower(utf8(cab))});
        }
    }
    std::sort(media.begin(), media.end(),
              [](const MediaRow &a, const MediaRow &b) { return a.lastSequence < b.lastSequence; });

    struct DirRow {
        std::wstring parent;
        std::wstring segment;
    };
    std::unordered_map<std::wstring, DirRow> dirs;
    {
        MsiHandle view;
        if (MsiDatabaseOpenViewW(db.h, L"SELECT `Directory`, `Directory_Parent`, `DefaultDir` FROM `Directory`",
                                 &view.h) != ERROR_SUCCESS ||
            MsiViewExecute(view.h, 0) != ERROR_SUCCESS)
            throw std::runtime_error("无法读取 MSI Directory 表。");
        for (;;) {
            MsiHandle rec;
            const UINT st = MsiViewFetch(view.h, &rec.h);
            if (st == ERROR_NO_MORE_ITEMS) break;
            if (st != ERROR_SUCCESS) throw std::runtime_error("读取 MSI Directory 记录失败。");
            std::wstring id = msi_record_string(rec.h, 1);
            std::wstring parent = msi_record_string(rec.h, 2);
            std::wstring defDir = msi_record_string(rec.h, 3);
            const size_t colon = defDir.find(L':');
            std::wstring_view targetPart = (colon == std::wstring::npos) ? std::wstring_view(defDir)
                                                                         : std::wstring_view(defDir).substr(0, colon);
            std::wstring seg = msi_long_name(targetPart);
            if (seg == L".") seg.clear();
            dirs[id] = {std::move(parent), ascii_lower_w(seg)};
        }
    }

    std::unordered_map<std::wstring, std::wstring> dirPathCache;
    auto resolve_dir = [&](const std::wstring &id) -> std::wstring {
        if (auto it = dirPathCache.find(id); it != dirPathCache.end()) return it->second;
        std::vector<std::wstring> segments;
        std::wstring cur = id;
        for (int depth = 0; depth < 64 && !cur.empty(); ++depth) {
            auto it = dirs.find(cur);
            if (it == dirs.end()) break;
            if (!it->second.segment.empty()) segments.push_back(it->second.segment);
            if (it->second.parent == cur) break;
            cur = it->second.parent;
        }
        std::wstring joined;
        for (auto it = segments.rbegin(); it != segments.rend(); ++it) {
            joined += L'/';
            joined += *it;
        }
        dirPathCache[id] = joined;
        return joined;
    };

    std::unordered_map<std::wstring, std::wstring> compToDir;
    {
        MsiHandle view;
        if (MsiDatabaseOpenViewW(db.h, L"SELECT `Component`, `Directory_` FROM `Component`", &view.h) !=
                ERROR_SUCCESS ||
            MsiViewExecute(view.h, 0) != ERROR_SUCCESS)
            throw std::runtime_error("无法读取 MSI Component 表。");
        for (;;) {
            MsiHandle rec;
            const UINT st = MsiViewFetch(view.h, &rec.h);
            if (st == ERROR_NO_MORE_ITEMS) break;
            if (st != ERROR_SUCCESS) throw std::runtime_error("读取 MSI Component 记录失败。");
            compToDir[msi_record_string(rec.h, 1)] = msi_record_string(rec.h, 2);
        }
    }

    MsiPlan plan;
    std::unordered_set<std::string> seenCabs;
    std::vector<std::pair<int, std::string>> cabOrder;
    {
        MsiHandle view;
        if (MsiDatabaseOpenViewW(db.h, L"SELECT `File`, `Component_`, `FileName`, `Sequence` FROM `File`",
                                 &view.h) != ERROR_SUCCESS ||
            MsiViewExecute(view.h, 0) != ERROR_SUCCESS)
            throw std::runtime_error("无法读取 MSI File 表。");
        for (;;) {
            MsiHandle rec;
            const UINT st = MsiViewFetch(view.h, &rec.h);
            if (st == ERROR_NO_MORE_ITEMS) break;
            if (st != ERROR_SUCCESS) throw std::runtime_error("读取 MSI File 记录失败。");
            const std::wstring fileKey = msi_record_string(rec.h, 1);
            const std::wstring comp = msi_record_string(rec.h, 2);
            const std::wstring rawName = msi_record_string(rec.h, 3);
            const int seq = MsiRecordGetInteger(rec.h, 4);
            if (fileKey.empty() || comp.empty() || rawName.empty() || seq == MSI_NULL_INTEGER) continue;

            const std::wstring longName = msi_long_name(rawName);
            if (!is_safe_leaf_name(longName) || !ends_with_ci(longName, L".lib")) continue;

            const auto compIt = compToDir.find(comp);
            if (compIt == compToDir.end()) continue;
            const std::wstring dirPath = resolve_dir(compIt->second);
            std::wstring arch;
            if (dirPath.ends_with(L"/um/x86") || dirPath.ends_with(L"/ucrt/x86"))
                arch = L"x86";
            else if (dirPath.ends_with(L"/um/x64") || dirPath.ends_with(L"/ucrt/x64"))
                arch = L"x64";
            else
                continue;

            const auto mediaIt = std::find_if(media.begin(), media.end(),
                                              [&](const MediaRow &m) { return seq <= m.lastSequence; });
            if (mediaIt == media.end() || mediaIt->cabinet.empty())
                throw std::runtime_error("MSI File 序号未匹配到有效 CAB: " + utf8(longName));

            plan.wantedByKey[ascii_lower_w(fileKey)] = {arch, ascii_lower_w(longName), mediaIt->cabinet};
            if (seenCabs.insert(mediaIt->cabinet).second)
                cabOrder.push_back({mediaIt->lastSequence, mediaIt->cabinet});
        }
    }
    std::sort(cabOrder.begin(), cabOrder.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    for (auto &[_, cab] : cabOrder) plan.orderedCabs.push_back(std::move(cab));
    return plan;
}

constexpr size_t kMaxCabContinuations = 32;

struct CabExtractState {
    const Context *ctx{};
    const SelectedManifest *manifest{};
    const std::unordered_map<std::wstring, MsiWantedFile> *wanted{};
    fs::path cabDir;
    fs::path extractBase;
    std::unordered_set<std::string> *downloadedCabs{};
    std::unordered_set<std::string> visitedCabs;
    size_t continuationCount{};
    std::unordered_set<std::wstring> extractedKeys;
    std::wstring pendingKey;
    uint64_t *totalBytes{};
    size_t *cabCount{};
    bool cancelled{};
    std::string error;
};

fs::path ensure_cab_file(const Context &ctx, const SelectedManifest &manifest, const fs::path &cabDir,
                         const std::string &cabLower, std::unordered_set<std::string> &downloadedCabs,
                         uint64_t &totalBytes, size_t &cabCount) {
    const std::wstring cabW = wide(cabLower);
    if (!is_safe_leaf_name(cabW))
        throw std::runtime_error("无效的 CAB 文件名: " + cabLower);
    const fs::path dest = cabDir / cabW;
    if (downloadedCabs.contains(cabLower) && is_file(dest)) return dest;

    const PayloadInfo *payload = nullptr;
    if (auto it = manifest.cabByPath.find("installers/" + cabLower); it != manifest.cabByPath.end())
        payload = &it->second;
    else if (auto it2 = manifest.cabByName.find(cabLower); it2 != manifest.cabByName.end())
        payload = &it2->second;
    if (!payload) throw std::runtime_error("微软官方清单中缺少所需 CAB 包: " + cabLower);

    log_msg(ctx, L"正在下载 Windows SDK 数据包 " + cabW + L"…");
    download_verified(ctx, *payload, dest, totalBytes);
    downloadedCabs.insert(cabLower);
    ++cabCount;
    return dest;
}

UINT CALLBACK cabinet_callback(PVOID context, UINT notification, UINT_PTR param1, UINT_PTR param2) {
    auto *st = static_cast<CabExtractState *>(context);
    if (!st || !st->ctx) return NO_ERROR;

    if (notification == SPFILENOTIFY_CABINETINFO) return NO_ERROR;

    if (notification == SPFILENOTIFY_FILEINCABINET) {
        if (st->ctx->cancelled && st->ctx->cancelled()) {
            st->cancelled = true;
            SetLastError(ERROR_CANCELLED);
            return FILEOP_ABORT;
        }
        auto *info = reinterpret_cast<PFILE_IN_CABINET_INFO_W>(param1);
        if (!info || !info->NameInCabinet) return FILEOP_SKIP;
        const std::wstring key = ascii_lower_w(info->NameInCabinet);
        const auto it = st->wanted->find(key);
        if (it == st->wanted->end() || st->extractedKeys.contains(key)) return FILEOP_SKIP;

        const std::wstring target = (st->extractBase / it->second.arch / it->second.destName).wstring();
        if (target.size() >= MAX_PATH) {
            st->error = "CAB 解压目标路径超过 MAX_PATH 限制。";
            SetLastError(ERROR_FILENAME_EXCED_RANGE);
            return FILEOP_ABORT;
        }
        std::copy(target.begin(), target.end(), info->FullTargetName);
        info->FullTargetName[target.size()] = L'\0';
        st->pendingKey = key;
        return FILEOP_DOIT;
    }

    if (notification == SPFILENOTIFY_FILEEXTRACTED) {
        const auto *fp = reinterpret_cast<PFILEPATHS_W>(param1);
        if (fp && fp->Win32Error != NO_ERROR) {
            st->error = "提取 Windows SDK 文件失败 (Win32 " + std::to_string(fp->Win32Error) + ")";
            return fp->Win32Error;
        }
        if (!st->pendingKey.empty()) {
            st->extractedKeys.insert(st->pendingKey);
            st->pendingKey.clear();
        }
        if (st->ctx->cancelled && st->ctx->cancelled()) {
            st->cancelled = true;
            return ERROR_CANCELLED;
        }
        return NO_ERROR;
    }

    if (notification == SPFILENOTIFY_NEEDNEWCABINET) {
        if (st->ctx->cancelled && st->ctx->cancelled()) {
            st->cancelled = true;
            return ERROR_CANCELLED;
        }
        const auto *cabInfo = reinterpret_cast<PCABINET_INFO_W>(param1);
        auto *newPath = reinterpret_cast<PWSTR>(param2);
        if (!cabInfo || !cabInfo->CabinetFile || !newPath) return ERROR_INVALID_PARAMETER;
        const std::wstring_view rawCab(cabInfo->CabinetFile);
        if (!is_safe_leaf_name(rawCab)) {
            st->error = "CAB 续包文件名包含非法路径字符。";
            return ERROR_INVALID_NAME;
        }
        const std::string nextLower = ascii_lower(utf8(rawCab));
        if (st->continuationCount >= kMaxCabContinuations || !st->visitedCabs.insert(nextLower).second) {
            st->error = "检测到重复或过多的 CAB 续包请求: " + nextLower;
            return ERROR_INVALID_DATA;
        }
        ++st->continuationCount;
        std::wstring dir = st->cabDir.wstring();
        if (!dir.empty() && dir.back() != L'\\') dir.push_back(L'\\');
        if (dir.size() >= MAX_PATH || dir.size() + rawCab.size() >= MAX_PATH) {
            st->error = "CAB 续包目录路径超过 MAX_PATH 限制。";
            return ERROR_FILENAME_EXCED_RANGE;
        }
        try {
            ensure_cab_file(*st->ctx, *st->manifest, st->cabDir, nextLower, *st->downloadedCabs, *st->totalBytes,
                            *st->cabCount);
        } catch (const std::exception &e) {
            if (st->ctx->cancelled && st->ctx->cancelled()) {
                st->cancelled = true;
                return ERROR_CANCELLED;
            }
            st->error = e.what();
            return ERROR_FILE_NOT_FOUND;
        }
        std::copy(dir.begin(), dir.end(), newPath);
        newPath[dir.size()] = L'\0';
        return NO_ERROR;
    }

    return NO_ERROR;
}

fs::path prepare_short_cab_base(const fs::path &tempDir) {
    fs::path base = tempDir / L"c";
    fs::create_directories(base / L"d");
    fs::create_directories(base / L"x86");
    fs::create_directories(base / L"x64");
    if (base.wstring().size() > 160) {
        wchar_t shortBuf[MAX_PATH]{};
        const DWORD n = GetShortPathNameW(base.c_str(), shortBuf, MAX_PATH);
        if (n > 0 && n < MAX_PATH) base = fs::path(shortBuf);
    }
    if (base.wstring().size() > 180)
        throw std::runtime_error("临时目录路径过长，无法满足 Windows CAB 解压路径限制。");
    return base;
}

size_t extract_sdk_msi(const Context &ctx, const SelectedManifest &manifest, const PayloadInfo &msiPayload,
                       const std::wstring &tag, const fs::path &shortBase, const fs::path &stagingRoot,
                       std::unordered_set<std::string> &downloadedCabs, uint64_t &totalBytes, size_t &cabCount) {
    check_cancel(ctx);
    const fs::path msiPath = shortBase / (tag + L".msi");
    log_msg(ctx, L"正在下载 Windows SDK 索引 (" + tag + L")…");
    download_verified(ctx, msiPayload, msiPath, totalBytes);
    check_cancel(ctx);

    const MsiPlan plan = inspect_msi(msiPath);
    std::error_code ec;
    fs::remove(msiPath, ec);
    if (plan.wantedByKey.empty())
        throw std::runtime_error("MSI 索引中未找到任何 x86/x64 静态库条目: " + utf8(tag));

    const fs::path cabDir = shortBase / L"d";
    CabExtractState state;
    state.ctx = &ctx;
    state.manifest = &manifest;
    state.wanted = &plan.wantedByKey;
    state.cabDir = cabDir;
    state.extractBase = shortBase;
    state.downloadedCabs = &downloadedCabs;
    state.totalBytes = &totalBytes;
    state.cabCount = &cabCount;

    for (const auto &cab : plan.orderedCabs) {
        check_cancel(ctx);
        const bool hasRemaining = std::ranges::any_of(plan.wantedByKey, [&](const auto &kv) {
            return kv.second.cabinet == cab && !state.extractedKeys.contains(kv.first);
        });
        if (!hasRemaining) continue;

        const fs::path cabPath =
            ensure_cab_file(ctx, manifest, cabDir, cab, downloadedCabs, totalBytes, cabCount);
        log_msg(ctx, L"正在提取 Windows SDK .lib (" + tag + L")…");
        state.pendingKey.clear();
        state.visitedCabs.clear();
        state.visitedCabs.insert(cab);
        state.continuationCount = 0;
        const BOOL ok = SetupIterateCabinetW(cabPath.c_str(), 0, cabinet_callback, &state);
        if (state.cancelled) throw std::runtime_error("已取消安装。");
        if (!ok || !state.error.empty()) {
            const DWORD err = GetLastError();
            if (!state.error.empty()) throw std::runtime_error(state.error);
            throw std::runtime_error("解压 Windows SDK CAB 失败: " + cab + " (Win32 " + std::to_string(err) + ")");
        }
    }

    if (state.extractedKeys.size() != plan.wantedByKey.size())
        throw std::runtime_error("Windows SDK 静态库提取不完整 (" + utf8(tag) + ": " +
                                 std::to_string(state.extractedKeys.size()) + "/" +
                                 std::to_string(plan.wantedByKey.size()) + ")");

    size_t moved = 0;
    for (const wchar_t *arch : {L"x86", L"x64"}) {
        const fs::path srcDir = shortBase / arch;
        const fs::path dstDir = stagingRoot / arch;
        ec.clear();
        for (fs::directory_iterator it(srcDir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code itemEc;
            if (!it->is_regular_file(itemEc)) {
                if (itemEc) throw std::runtime_error("检查已提取的 Windows SDK 文件失败: " + itemEc.message());
                continue;
            }
            move_file_safe(it->path(), dstDir / it->path().filename());
            ++moved;
        }
        if (ec) throw std::runtime_error("遍历临时 CAB 解压目录失败: " + ec.message());
    }
    return moved;
}

} // namespace

void commit_sdk_staging(const fs::path &staging, const fs::path &libRoot) {
    static std::atomic<uint64_t> swapSeq{0};
    std::error_code ec;
    if (!fs::is_directory(staging, ec) || ec)
        throw std::runtime_error("暂存静态库目录无效，无法落盘。");
    const bool existed = fs::exists(libRoot, ec);
    if (ec) throw std::runtime_error("检查目标静态库目录失败: " + ec.message());
    if (!existed) {
        if (!MoveFileExW(staging.c_str(), libRoot.c_str(), 0)) {
            const DWORD err = GetLastError();
            throw std::runtime_error("落盘静态库目录失败 (Win32 " + std::to_string(err) + ")。");
        }
        return;
    }
    if (!fs::is_directory(libRoot, ec) || ec)
        throw std::runtime_error("目标静态库路径不是有效目录，无法更新。");

    // Incremental update: copy untouched existing .lib files into staging before atomic directory swap.
    for (const wchar_t *arch : {L"x86", L"x64"}) {
        const fs::path existingArch = libRoot / arch;
        const fs::path stagingArch = staging / arch;
        fs::create_directories(stagingArch);
        ec.clear();
        if (!fs::is_directory(existingArch, ec)) {
            if (ec) throw std::runtime_error("检查已有静态库子目录失败: " + ec.message());
            continue;
        }
        ec.clear();
        for (fs::directory_iterator it(existingArch, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code itemEc;
            if (it->is_symlink(itemEc)) continue;
            if (itemEc) throw std::runtime_error("读取已有静态库属性失败: " + itemEc.message());
            if (!it->is_regular_file(itemEc)) {
                if (itemEc) throw std::runtime_error("读取已有静态库属性失败: " + itemEc.message());
                continue;
            }
            const std::wstring name = it->path().filename().wstring();
            if (!is_safe_leaf_name(name) || !ends_with_ci(name, L".lib")) continue;
            const fs::path dst = stagingArch / ascii_lower_w(name);
            const bool alreadyStaged = fs::exists(dst, itemEc);
            if (itemEc) throw std::runtime_error("检查暂存静态库失败: " + itemEc.message());
            if (!alreadyStaged) fs::copy_file(it->path(), dst, fs::copy_options::none);
        }
        if (ec) throw std::runtime_error("遍历已有静态库目录失败: " + ec.message());
    }

    const fs::path backup = libRoot.parent_path() /
                            (L".backup-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                             std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(++swapSeq));
    if (!MoveFileExW(libRoot.c_str(), backup.c_str(), 0)) {
        const DWORD err = GetLastError();
        throw std::runtime_error("无法备份已有静态库目录（文件可能正被占用，Win32 " + std::to_string(err) + "）。");
    }
    if (!MoveFileExW(staging.c_str(), libRoot.c_str(), 0)) {
        const DWORD err = GetLastError();
        MoveFileExW(backup.c_str(), libRoot.c_str(), 0);
        throw std::runtime_error("原子切换静态库目录失败，已回滚原目录 (Win32 " + std::to_string(err) + ")。");
    }
    std::error_code rmEc;
    fs::remove_all(backup, rmEc);
}

bool local_msvc_ready(const fs::path &root) {
    if (root.empty()) return false;
    return has_all_libs_in_base(root / L"tools/sdk/lib", kRequiredMsvcLibs);
}

bool local_winsdk_ready(const fs::path &root) {
    if (root.empty()) return false;
    return has_all_libs_in_base(root / L"tools/sdk/lib", kRequiredWinSdkLibs);
}

SdkInstallStats install_msvc_sdk(const Context &ctx, bool needMsvc, bool needSdk, bool skipPrompt) {
    SdkInstallStats stats;
    if (!needMsvc && !needSdk) return stats;
    if (ctx.root.empty() || ctx.temp.empty())
        throw std::runtime_error("缺少工具链安装目录或临时目录。");

    if (!skipPrompt) confirm_microsoft_license(ctx);
    check_cancel(ctx);

    check_capacity(ctx.temp, 1024);
    check_capacity(ctx.root, 1024);

    log_msg(ctx, L"正在获取微软官方组件清单…");
    const std::string channelJson = download_microsoft_json(ctx, kVsChannelUrl);
    stats.downloadedBytes += channelJson.size();

    PayloadInfo vsmanPayload;
    {
        auto doc = parse_json_bytes(channelJson, "VS channel 清单");
        yyjson_val *root = yyjson_doc_get_root(doc.doc);
        yyjson_val *items = root ? yyjson_obj_get(root, "channelItems") : nullptr;
        if (!items || !yyjson_is_arr(items))
            throw std::runtime_error("微软官方 channel 清单缺少 channelItems。");
        bool found = false;
        size_t i = 0, m = 0;
        yyjson_val *item = nullptr;
        yyjson_arr_foreach(items, i, m, item) {
            if (!yyjson_is_obj(item)) continue;
            if (json_str(item, "id") != "Microsoft.VisualStudio.Manifests.VisualStudio") continue;
            yyjson_val *payloads = yyjson_obj_get(item, "payloads");
            if (payloads && yyjson_is_arr(payloads) && yyjson_arr_size(payloads) > 0) {
                if (read_payload(yyjson_arr_get_first(payloads), vsmanPayload)) {
                    found = true;
                    break;
                }
            }
        }
        if (!found) throw std::runtime_error("微软官方 channel 清单中未找到有效的 VisualStudio.vsman。");
    }

    if (!is_microsoft_download_url(vsmanPayload.url, false))
        throw std::runtime_error("VisualStudio.vsman 地址不在微软官方域名范围内。");

    SelectedManifest selected;
    {
        // Note: Microsoft's channel payload sha256/size (~32 MiB) reflects the pre-minified manifest,
        // whereas download.visualstudio.microsoft.com serves the minified signed JSON (~18.8 MiB).
        // Transport integrity is guaranteed by TLS + exact download.visualstudio.microsoft.com:443
        // initial/final URL pinning, and every binary payload (.vsix/.msi/.cab) is strictly SHA-256 verified.
        log_msg(ctx, L"正在下载 VisualStudio.vsman…");
        const std::string vsmanBytes = download_microsoft_json(ctx, vsmanPayload.url, 64 * 1024 * 1024);
        stats.downloadedBytes += vsmanBytes.size();
        check_cancel(ctx);
        log_msg(ctx, L"正在解析微软官方组件索引…");
        auto doc = parse_json_bytes(vsmanBytes, "VisualStudio.vsman");
        yyjson_val *vsmanRoot = yyjson_doc_get_root(doc.doc);
        if (!vsmanRoot || !yyjson_is_obj(yyjson_obj_get(vsmanRoot, "signature")))
            throw std::runtime_error("VisualStudio.vsman 缺少微软官方签名字段。");
        selected = parse_vs_manifest(doc.doc, needMsvc, needSdk);
    }
    stats.msvcVersion = selected.msvcVersion;
    stats.sdkVersion = selected.sdkVersion;
    check_cancel(ctx);

    const fs::path sdkRoot = ctx.root / L"tools/sdk";
    const fs::path libRoot = sdkRoot / L"lib";
    fs::create_directories(sdkRoot);
    const fs::path staging =
        sdkRoot / (L".staging-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    DirCleanupGuard stagingGuard(staging);
    fs::create_directories(staging / L"x86");
    fs::create_directories(staging / L"x64");

    if (needMsvc) {
        stats.crtLibCount +=
            extract_crt_vsix(ctx, selected.crtX86, L"x86", L"x86", staging / L"x86", stats.downloadedBytes);
        stats.crtLibCount +=
            extract_crt_vsix(ctx, selected.crtStoreX86, L"x86", L"x86-compat", staging / L"x86", stats.downloadedBytes);
        stats.crtLibCount +=
            extract_crt_vsix(ctx, selected.crtX64, L"x64", L"x64", staging / L"x64", stats.downloadedBytes);
        stats.crtLibCount +=
            extract_crt_vsix(ctx, selected.crtStoreX64, L"x64", L"x64-compat", staging / L"x64", stats.downloadedBytes);
        if (!has_all_libs_in_base(staging, kRequiredMsvcLibs))
            throw std::runtime_error("提取的 MSVC CRT 静态库不完整，缺少必需 .lib 文件。");
    }

    if (needSdk) {
        const fs::path shortBase = prepare_short_cab_base(ctx.temp);
        DirCleanupGuard cabGuard(shortBase);
        std::unordered_set<std::string> downloadedCabs;
        stats.sdkLibCount += extract_sdk_msi(ctx, selected, selected.msiX86, L"sdk-x86", shortBase, staging,
                                             downloadedCabs, stats.downloadedBytes, stats.cabCount);
        stats.sdkLibCount += extract_sdk_msi(ctx, selected, selected.msiX64, L"sdk-x64", shortBase, staging,
                                             downloadedCabs, stats.downloadedBytes, stats.cabCount);
        stats.sdkLibCount += extract_sdk_msi(ctx, selected, selected.msiStore, L"sdk-core", shortBase, staging,
                                             downloadedCabs, stats.downloadedBytes, stats.cabCount);
        stats.sdkLibCount += extract_sdk_msi(ctx, selected, selected.msiUcrt, L"ucrt", shortBase, staging,
                                             downloadedCabs, stats.downloadedBytes, stats.cabCount);
        if (!has_all_libs_in_base(staging, kRequiredWinSdkLibs))
            throw std::runtime_error("提取的 Windows SDK 静态库不完整，缺少必需 .lib 文件。");
    }

    check_cancel(ctx);
    log_msg(ctx, L"正在写入 " + libRoot.wstring());
    commit_sdk_staging(staging, libRoot);
    stagingGuard.release();

    if ((needMsvc && !local_msvc_ready(ctx.root)) || (needSdk && !local_winsdk_ready(ctx.root)))
        throw std::runtime_error("静态库写入后校验未通过。");

    log_msg(ctx, L"MSVC / Windows SDK 静态链接库已就绪");
    return stats;
}

} // namespace tc
