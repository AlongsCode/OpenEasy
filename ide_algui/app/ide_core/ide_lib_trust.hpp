#pragma once

#include "ide_core/ide_settings.hpp"

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide::core {

enum class LibTrustStatus {
    OfficialManifest,  // SHA-256 命中安装目录 ert-manifest.json 官方支持库清单
    UserTrusted,       // SHA-256 命中本地信任清单（包管理校验安装或用户显式同意）
    UntrustedModified, // 属于官方支持库名，但 SHA-256 与官方清单不一致（疑似修改或非官方替换）
    UntrustedUnknown,  // 未知第三方支持库（工程目录携带或手动放入支持库目录）
};

inline bool is_lib_trust_allowed(LibTrustStatus s) noexcept {
    return s == LibTrustStatus::OfficialManifest || s == LibTrustStatus::UserTrusted;
}

struct OfficialLibManifest {
    // 全部官方支持库原生二进制（.fne/.fnl/.fnr/.so）的规范小写 64 位 SHA-256
    std::unordered_set<std::string> hashes;
    // 规范小写库基名 -> 该库在官方发行清单中的全部合法 SHA-256（涵盖 win32/win64 等平台）
    std::unordered_map<std::string, std::unordered_set<std::string>> stem_hashes;

    bool empty() const noexcept { return hashes.empty(); }
};

struct UntrustedLibCandidate {
    std::string    stem;
    std::string    file_name;
    std::string    display_name;
    std::string    path_utf8;
    std::string    sha256;
    std::string    guid;
    bool           from_project_dir = false;
    LibTrustStatus status = LibTrustStatus::UntrustedUnknown;
};

// 将 64 位十六进制 SHA-256 规范化为小写；格式无效返回空串。
std::string normalize_sha256_lower(std::string_view hex);

// 从 <app_dir>/ert-manifest.json（或显式清单文件路径）读取官方支持库 SHA-256 基准表。
// 可同时传入 lib_dir_utf8 作为回退定位（如开发构建目录指向 bin/libs 时查找其上级 ert-manifest.json）。
OfficialLibManifest load_official_lib_manifest(const std::string& app_dir_or_manifest_utf8,
                                               const std::string& fallback_lib_dir_utf8 = {});

// 单一真相源：按内容 SHA-256 判定原生支持库是否可信。
LibTrustStatus evaluate_library_trust(
    std::string_view stem_or_filename,
    std::string_view sha256_hex,
    const OfficialLibManifest& official,
    const std::unordered_map<std::string, IdeLibCacheEntry>& cache);

// 显式授信指定 SHA-256（仅由官方包管理校验安装或用户显式确认调用），保留既有元数据缓存。
bool grant_library_sha256_trust(
    std::unordered_map<std::string, IdeLibCacheEntry>& cache,
    std::string_view sha256_hex,
    std::string_view file_name = {},
    std::string_view display_name = {},
    std::string_view guid = {});

} // namespace easycore_ide::core
