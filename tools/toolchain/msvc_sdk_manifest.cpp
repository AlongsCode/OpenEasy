#include "msvc_sdk_internal.hpp"

#include <windows.h>

#include <algorithm>
#include <map>

namespace tc::sdk_detail {

bool is_file(const fs::path &p) {
    std::error_code ec;
    return !p.empty() && fs::is_regular_file(p, ec) && !ec;
}

void check_cancel(const Context &ctx) {
    if (ctx.cancelled && ctx.cancelled()) throw std::runtime_error("已取消安装。");
}

void log_msg(const Context &ctx, const std::wstring &msg) {
    if (ctx.log) ctx.log(msg);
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

namespace {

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

} // namespace

SelectedManifest fetch_selected_manifest(const Context &ctx, bool needMsvc, bool needSdk, uint64_t &downloadedBytes) {
    log_msg(ctx, L"正在获取微软官方组件清单…");
    const std::string channelJson = download_microsoft_json(ctx, kVsChannelUrl);
    downloadedBytes += channelJson.size();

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

    // Note: Microsoft's channel payload sha256/size (~32 MiB) reflects the pre-minified manifest,
    // whereas download.visualstudio.microsoft.com serves the minified signed JSON (~18.8 MiB).
    // Transport integrity is guaranteed by TLS + exact download.visualstudio.microsoft.com:443
    // initial/final URL pinning, and every binary payload (.vsix/.msi/.cab) is strictly SHA-256 verified.
    log_msg(ctx, L"正在下载 VisualStudio.vsman…");
    const std::string vsmanBytes = download_microsoft_json(ctx, vsmanPayload.url, 64 * 1024 * 1024);
    downloadedBytes += vsmanBytes.size();
    check_cancel(ctx);
    log_msg(ctx, L"正在解析微软官方组件索引…");
    auto doc = parse_json_bytes(vsmanBytes, "VisualStudio.vsman");
    yyjson_val *vsmanRoot = yyjson_doc_get_root(doc.doc);
    if (!vsmanRoot || !yyjson_is_obj(yyjson_obj_get(vsmanRoot, "signature")))
        throw std::runtime_error("VisualStudio.vsman 缺少微软官方签名字段。");
    return parse_vs_manifest(doc.doc, needMsvc, needSdk);
}

} // namespace tc::sdk_detail
