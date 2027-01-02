#pragma once

#include "migration.hpp"
#include "easy_libmeta/meta_catalog.hpp"

#include <expected>
#include <string>
#include <vector>

namespace migrate {

struct EzExportOptions {
    std::string fallback_project_name;
    bool upgraded_from_legacy = false;
};

struct EzExportSummary {
    fs::path manifest_path;                 // Emitted *.eproj path
    std::vector<std::string> files;         // All emitted relative POSIX paths (sorted)
    std::vector<std::string> ui_files;      // Emitted <src_dir>/*.ui.ez paths
    std::vector<std::string> sidecar_blobs; // Emitted <forms_dir>/*.win32.bin paths
    std::vector<std::string> assets;        // Emitted <assets_dir>/* paths
};

// 用离线 EDK v2 LibraryMeta 填充 SdkMetadataIndex 指定槽位
void populate_sdk_from_libmeta(u16 slot,
                               const easy_libmeta::LibraryMeta& meta,
                               core::SdkMetadataIndex& sdk);

// 从离线 LibraryMetaCatalog 填充 sdk 中尚未加载的库槽位，返回加载数量
size_t load_libmeta_catalog_into_sdk(const Project& project,
                                     const easy_libmeta::LibraryMetaCatalog& catalog,
                                     core::SdkMetadataIndex& sdk,
                                     Report* report = nullptr);

// 通过已启动的 FNE 宿主，在 search_dirs（如 target_dir / 工程目录 / 旧库目录）中加载尚未解析的扩展 .fne/.fnl
// 支持库元数据（例如未携带 lib.meta.json 的第三方闭源库），填充到 sdk 并记录至转换报告，返回成功加载数量。
size_t load_unresolved_extension_fne_metadata(const Project& project,
                                              const std::vector<fs::path>& search_dirs,
                                              app::EdkFneHost& host,
                                              core::SdkMetadataIndex& sdk,
                                              Report& report);

// 从受信任目录加载已使用 ERT 工程的元数据：优先离线扫描 *.meta.json，未命中且存在 ert.fne 时回退宿主
Result load_ert_target_metadata(const Project& project,
                                const fs::path& target_dir,
                                core::SdkMetadataIndex& sdk,
                                Report& report,
                                const fs::path& extra_search_dir = {});

// 导出内存中的 UTF-8/ERT 工程为 Easy 文本工程（暂存目录原子提交，不覆盖已有目标）：
// out_path 以 .eproj 结尾时生成同目录 <stem>.eproj + <stem>.src/，否则生成独立目录结构
std::expected<EzExportSummary, std::string> export_project_to_ez(
    const Project& project,
    const fs::path& out_path,
    const core::SdkMetadataIndex* sdk,
    Report* report = nullptr,
    const EzExportOptions& opts = {});

} // namespace migrate
