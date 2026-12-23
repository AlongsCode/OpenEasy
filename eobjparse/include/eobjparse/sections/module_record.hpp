#pragma once

// 段 0x0C（模块记录段 ModuleRecord）与段 0x0F（模块记录段 2 ModuleRecord2）。
// 已对照原版 e.exe:0x460EC0..0x4610FF（保存/读取）核对。

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

inline constexpr std::size_t kModuleCredentialStreamBytes = 258u;
inline constexpr std::size_t kModuleCredentialVerifyBytes = 33u;
inline constexpr std::size_t kModuleCredentialTotalBytes  = 291u; // 0x123

struct ModuleIdRange {
    u32 id = 0;    // 起始元素 ID
    u32 count = 0; // 跨度数量
};

struct FileStamp {
    u32 fileSizeLow = 0;
    u32 lastWriteTimeLow = 0;  // Windows FILETIME dwLowDateTime（自 1601-01-01 UTC 起的 100ns 计数）
    u32 lastWriteTimeHigh = 0; // Windows FILETIME dwHighDateTime
};

// 跨平台 C++20 文件大小与时间戳读取函数（零 <windows.h> 依赖）。
[[nodiscard]] std::optional<FileStamp> ReadFileStamp(const std::filesystem::path& path);

struct ModuleRecord {
    u32 version = 2;              // 版本号 0、1 或 2（version >= 2 时包含 flags 字段）
    u32 fileSizeLow = 0;          // 原 .ec 模块文件大小（低 32 位）
    u32 lastWriteTimeLow = 0;     // 原 .ec 文件修改时间 FILETIME 低 32 位
    u32 lastWriteTimeHigh = 0;    // 原 .ec 文件修改时间 FILETIME 高 32 位
    u32 flags = 0;                // bit0 = 再次编译模块时是否继续公开/隐藏标志
    bool hidden = false;
    bool legacy = false;          // 是否由旧版模块程序集合成而来（并非来自 0x0C 段）
    std::string name;
    std::string path;
    std::vector<ModuleIdRange> rawRanges; // 完整保留原始 (id, count) 区间列表以支持无损往返
    std::vector<ModuleIdRange> ranges;    // 过滤后的有效区间（0 < count <= 0x10000）
    std::size_t idSpan = 0;
};

struct ModuleRecords {
    bool present = false;
    std::vector<ModuleRecord> modules;
    u32 spanHighWater = 0;
    bytes extraTrailing;
};

// 当 ModuleRecord2::hasCredentialRecord != 0 时紧随其后的 291 字节（0x123）凭据块
// （对应原版 e.exe:0x460FE0：缓存的 WTLE 流密码状态 + 33 字节校验文本）。
struct ModuleCredentialRecord {
    std::array<u8, kModuleCredentialStreamBytes> streamState{};
    std::array<char, kModuleCredentialVerifyBytes> verifyText{};
};

struct ModuleRecord2 {
    u32 hasCredentialRecord = 0; // 0 = 无凭据，非 0 = 紧跟 291 字节凭据记录
    ModuleCredentialRecord credential{};
    std::string deadTrailingString; // 原版 e.exe 写出为空串 ""，读取时丢弃（e.exe:0x461095）
};

struct ModuleRecords2 {
    bool present = false;
    std::vector<ModuleRecord2> records;
    bool countMatchesPrimary = true;
    bytes extraTrailing;
};

[[nodiscard]] std::expected<ModuleRecords, Diagnostic> ReadModuleRecords(
    std::span<const u8> data, text::Charset charset);
[[nodiscard]] std::expected<ModuleRecords, Diagnostic> ReadModuleRecords(
    const archive::Archive& archive, text::Charset charset);
[[nodiscard]] std::expected<ModuleRecords, Diagnostic> ReadProjectModules(
    const archive::Archive& archive, text::Charset charset, const Program& program);

[[nodiscard]] bool ModuleCoversId(const ModuleRecords& records, u32 id) noexcept;
[[nodiscard]] bytes WriteModuleRecords(const ModuleRecords& records, text::Charset charset);

[[nodiscard]] std::expected<ModuleRecords2, Diagnostic> ReadModuleRecords2(
    std::span<const u8> data, u32 primaryCount, text::Charset charset);
[[nodiscard]] std::expected<ModuleRecords2, Diagnostic> ReadModuleRecords2(
    const archive::Archive& archive, u32 primaryCount, text::Charset charset);

// 保持 0x0F 记录数量与 0x0C 模块数量同步（防止原版 e.exe 加载时因条数不一致而报错）。
void SyncModuleRecords2(ModuleRecords2& records2, std::size_t primaryCount);

[[nodiscard]] bytes WriteModuleRecords2(const ModuleRecords2& records2, text::Charset charset);

} // namespace eobjparse::sections
