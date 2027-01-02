#pragma once

// 跨架构支持库离线元数据加载器：
// 1. 优先读取磁盘已有 lib.meta.json / <stem>.meta.json 并通过 easy_libmeta 解析；
// 2. 若第三方老库缺失元数据且 Windows 环境存在外部提取器（sdkprobe.exe / sdkprobe64.exe），
//    通过独立子进程提取并结合 easy_libmeta::meta_cache 进行 SHA-256 指纹缓存复用；
// 3. easycl 主进程自身全程零 LoadLibrary 加载 .fne DLL。

#include <easy_libmeta/meta_model.hpp>

#include <filesystem>
#include <string>
#include <string_view>

namespace easyc::rt {

struct OfflineMetaResolveOptions {
    std::filesystem::path libraryDir;
    std::filesystem::path toolchainRoot;
    std::filesystem::path projectDir;
    bool allowProjectLibraries = true;
    std::string fileName;
    std::string expectedGuid;
    bool acceptErtGuidFallback = false;
    bool allowExternalProbe = true;
};

struct OfflineMetaLoadResult {
    easy_libmeta::LibraryMeta meta;
    std::filesystem::path metaPath;
    std::filesystem::path fne32Path;
    std::filesystem::path fne64Path;
    bool fromDiskMeta = false;
    bool extractedViaProbe = false;
    std::string error;
};

// 查找外部 32 位元数据提取器 sdkprobe.exe（支持 EASYC_SDKPROBE 与安装目录）。
[[nodiscard]] std::filesystem::path FindSdkProbeExe(
    const std::filesystem::path& toolchainRoot = {},
    const std::filesystem::path& installRoot = {});

// 查找外部 64 位元数据提取器 sdkprobe64.exe（支持 EASYC_SDKPROBE64 与安装目录）。
[[nodiscard]] std::filesystem::path FindSdkProbe64Exe(
    const std::filesystem::path& toolchainRoot = {},
    const std::filesystem::path& installRoot = {});

// 仅检查磁盘上是否存在该支持库的离线元数据文件或 .fne/.fnl 二进制（不触发子进程提取）。
[[nodiscard]] bool HasLibraryMetadataOrBinary(const OfflineMetaResolveOptions& opts);

// 加载支持库离线元数据（优先磁盘 lib.meta.json，缺失时在 Windows 下按需调用外部提取子进程）。
[[nodiscard]] bool LoadOfflineLibraryMeta(
    const OfflineMetaResolveOptions& opts,
    OfflineMetaLoadResult& out);

// 纯字节解析 Windows PE 导出表，判断目标架构 DLL 是否导出指定 ASCII 符号（零 LoadLibrary）。
[[nodiscard]] bool PeExportsSymbol(
    const std::filesystem::path& pePath,
    std::string_view symbolName,
    bool expectX64,
    std::string* errorOut = nullptr);

}  // namespace easyc::rt
