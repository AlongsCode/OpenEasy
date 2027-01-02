#pragma once

#include "ide_app.hpp"

#include <easy_libmeta/meta_cache.hpp>
#include <easy_libmeta/meta_model.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>

namespace easycore_ide::support_libs_detail {

// 单个支持库二进制对应的离线元数据与指纹缓存布局（包目录 libs/<pkg>/ 或扁平目录）
struct LibraryMetaLayout {
    bool                                        is_package = false;
    std::string                                 stem;
    std::filesystem::path                       pkg_dir;
    std::filesystem::path                       meta_json_path;
    std::filesystem::path                       cache_path;
    std::map<std::string, std::filesystem::path> arch_binaries;
};

// 路径比较（Windows 下忽略 ASCII 大小写）
bool paths_same_lib(const std::string& a, const std::string& b);

// 判断是否为移动原生虚拟库名（mobile_core / mobile_ui / mobile_stdlib / miniert）
bool is_mobile_virtual_lib_stem(std::string_view file_or_stem);

// 同步属性栏与事件下拉在当前平台目标下的可见性
void sync_design_property_visibility(const IdeApp& app);

// 非阻塞取消当前后台支持库探测任务
void cancel_async_probe_nonblocking(IdeApp& app);

// 记录每个 IdeApp 实例各槽位最近一次注入 SdkMetadataIndex 时使用的工程字符集
std::unordered_map<uint16_t, eobjparse::text::Charset>& slot_meta_charset_map(const IdeApp& app);

// 根据扫描到的支持库文件路径解析对应的 lib.meta.json 与 .meta-cache.json 布局
LibraryMetaLayout resolve_library_meta_layout(const std::string& path_utf8,
                                              std::string_view file_name,
                                              uint8_t bitness);

// 定位独立离线元数据提取器 sdkprobe.exe（支持 EASYC_SDKPROBE 与工具链/安装目录自动发现）
std::filesystem::path find_sdkprobe_executable(const std::string& lib_dir_utf8);

// 优先校验 .meta-cache.json 指纹（guid / file_size / sha256），命中直接复用既有 lib.meta.json；
// 未命中或缺失时按需调用独立 sdkprobe.exe --emit-pkg --use-cache（或 --emit-meta --use-cache）提取。
bool sync_library_meta_via_cache_or_sdkprobe(const LibraryMetaLayout& layout,
                                             const std::string& primary_bin_utf8,
                                             std::string_view expected_guid,
                                             const std::filesystem::path& sdkprobe_exe,
                                             bool allow_sdkprobe,
                                             bool force_extract,
                                             easy_libmeta::LibraryMeta& out_meta,
                                             std::string& out_sha256,
                                             bool& out_from_cache,
                                             std::string& out_error,
                                             const std::atomic<bool>* cancel_flag = nullptr);

// 将 easy_libmeta::LibraryMeta 摘要字段回填到 FneLibrarySummary（不加载 .fne 进进程）
void apply_library_meta_to_summary(const easy_libmeta::LibraryMeta& meta,
                                   const std::string& sha256_hex,
                                   FneLibrarySummary& dst);

// 同步指定支持库包目录的 lib.meta.json 与 .meta-cache.json，并更新 app.meta_catalog
bool sync_package_offline_meta(IdeApp& app,
                               const std::filesystem::path& pkg_dir,
                               std::string_view pkg_stem,
                               bool allow_sdkprobe,
                               bool force_extract,
                               std::string* out_detail = nullptr);

// 利用磁盘上已通过 .meta-cache.json 校验的 lib.meta.json 直接补充未加载支持库摘要（零子进程、零 DLL 加载）
size_t enrich_scanned_from_verified_meta_cache(IdeApp& app);

// 仅在 lib_dir 变化或工程目录出现/移除本地离线元数据时重建 app.meta_catalog
void refresh_offline_meta_catalog_if_needed(IdeApp& app, const std::string& proj_dir);

} // namespace easycore_ide::support_libs_detail
