#pragma once

// 本地 .meta-cache.json 指纹缓存读写与校验：
// 按架构记录支持库二进制文件的 {guid, file_size, sha256}，独立存放于本地目录，
// 不污染跨平台共享的 lib.meta.json；二进制指纹未变化时直接命中缓存跳过重新提取。

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace easy_libmeta {

inline constexpr std::uint32_t   kMetaCacheSchemaVersion = 1u;
inline constexpr std::string_view kMetaCacheFileName     = ".meta-cache.json";

struct ArchBinaryFingerprint {
    std::string   guid;
    std::uint64_t file_size = 0u;
    std::string   sha256;       // 64 位小写十六进制 SHA-256 摘要
    std::string   source_file;  // 可选来源文件名（如 "internet.fne"）

    [[nodiscard]] bool empty() const noexcept {
        return file_size == 0u && sha256.empty() && guid.empty();
    }

    [[nodiscard]] bool operator==(const ArchBinaryFingerprint&) const = default;
};

struct MetaCacheDocument {
    std::uint32_t                                schema_version = kMetaCacheSchemaVersion;
    std::string                                  file_stem;
    std::string                                  guid;
    std::map<std::string, ArchBinaryFingerprint> arches; // 键如 "win32"、"win64"、"x86"、"x64"

    [[nodiscard]] bool empty() const noexcept { return arches.empty(); }

    [[nodiscard]] bool operator==(const MetaCacheDocument&) const = default;
};

// 计算内存字节串的小写 64 位十六进制 SHA-256 摘要（零外部依赖，跨平台）。
[[nodiscard]] std::string compute_sha256_hex(std::string_view bytes);

// 流式读取磁盘文件并计算其小写 64 位十六进制 SHA-256 摘要与字节大小。
[[nodiscard]] bool compute_file_sha256_hex(
    const std::filesystem::path& path,
    std::string& sha256_hex_out,
    std::uint64_t* file_size_out = nullptr,
    std::string* err = nullptr);

// 为单个支持库二进制文件计算架构指纹（file_size + sha256 + guid + source_file）。
[[nodiscard]] bool compute_binary_fingerprint(
    const std::filesystem::path& binary_path,
    std::string_view guid,
    ArchBinaryFingerprint& out,
    std::string* err = nullptr);

// 推导与目标元数据文件对应的默认本地缓存路径：
//   - `<pkg>/lib.meta.json`  -> `<pkg>/.meta-cache.json`
//   - `<dir>/foo.meta.json`  -> `<dir>/.foo.meta-cache.json`
[[nodiscard]] std::filesystem::path default_meta_cache_path(
    const std::filesystem::path& meta_json_path);

// 解析 .meta-cache.json 文本（支持 JSONC 注释、尾逗号与 UTF-8 BOM）。
[[nodiscard]] bool parse_meta_cache_json(
    std::string_view json_utf8,
    MetaCacheDocument& out,
    std::string* err = nullptr);

// 将 MetaCacheDocument 序列化为规范 UTF-8 JSON 文本。
[[nodiscard]] std::string write_meta_cache_json(
    const MetaCacheDocument& doc,
    bool pretty = true);

// 从磁盘读取并解析 .meta-cache.json 文件。
[[nodiscard]] bool load_meta_cache_file(
    const std::filesystem::path& path,
    MetaCacheDocument& out,
    std::string* err = nullptr);

// 将 MetaCacheDocument 写入磁盘（先写临时文件再替换，避免部分写入）。
[[nodiscard]] bool save_meta_cache_file(
    const std::filesystem::path& path,
    const MetaCacheDocument& doc,
    bool pretty = true,
    std::string* err = nullptr);

// 校验两条二进制指纹是否一致（比较 file_size、大小写不敏感的 sha256，以及可选的规范化 GUID）。
[[nodiscard]] bool fingerprint_matches(
    const ArchBinaryFingerprint& cached,
    const ArchBinaryFingerprint& current,
    bool check_guid = true) noexcept;

// 查询指定架构（ASCII 大小写不敏感）是否命中缓存。
[[nodiscard]] bool is_arch_cache_hit(
    const MetaCacheDocument& cache,
    std::string_view arch,
    const ArchBinaryFingerprint& current,
    bool check_guid = true) noexcept;

// 端到端校验目标元数据文件及本地 .meta-cache.json 是否与当前磁盘上各架构二进制文件完全一致：
// - 要求 `meta_json_path` 存在且 `arch_binaries` 非空；
// - 要求缓存中的架构集合与 `arch_binaries` 完全一致，且每个架构的 {file_size, sha256[, guid]} 均命中；
// - 若传入 `computed_out`，无论命中与否都会回填最新计算出的各架构指纹，避免调用方重复哈希。
[[nodiscard]] bool is_meta_cache_fresh(
    const std::filesystem::path& cache_path,
    const std::filesystem::path& meta_json_path,
    const std::map<std::string, std::filesystem::path>& arch_binaries,
    std::string_view expected_guid = {},
    std::map<std::string, ArchBinaryFingerprint>* computed_out = nullptr,
    std::string* err = nullptr);

} // namespace easy_libmeta
