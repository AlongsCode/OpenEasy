#pragma once

#include <cstddef>
#include <cstdint>

namespace eobjparse::archive {

inline constexpr std::size_t kSignatureSize = 8u;
inline constexpr char kArchiveSignature[kSignatureSize + 1] = "CNWTEPRG";
inline constexpr char kEncryptedShellSignature[kSignatureSize] = {
    'W', 'T', 'L', 'E', '\x01', '\0', '\0', '\0'};
inline constexpr char kProtectedModuleSignature[kSignatureSize] = {
    'W', 'T', 'L', 'E', '\x01', '\0', '\x02', '\0'};
inline constexpr std::size_t kEncryptedShellHeaderSize = 40u;
inline constexpr std::uint32_t kSectionMarker = 0x15117319u;
inline constexpr std::uint32_t kClosingSectionId = 0x07007319u;
inline constexpr std::size_t kSectionNameSize = 30u;

// 磁盘上精确的 92 字节段头记录（已对照原版 e.exe:0x4597F0 核对）。
#pragma pack(push, 1)
struct SectionRecord {
    std::uint32_t id;                      // +0   段类型 ID（SectionKind）
    char name[kSectionNameSize];           // +4   GBK 段名，按 id 字节 [(i+1)&3] 逐字节异或加密（Closing 段全为 0）
    std::uint16_t align;                   // +34  2 字节对齐补零（不参与异或）
    std::uint32_t sequence;                // +36  从 1 开始严格递增的段序号
    std::uint32_t important;               // +40  重要/可选标记（0 或 1）
    std::uint32_t dataChecksum;            // +44  段体数据的 4 字节异或校验和 Xor4(data)
    std::uint32_t dataSize;                // +48  段体字节长度（受保护的 .ec 模块内会与 1 异或）
    std::uint8_t reserved[40];             // +52  40 字节纯补零保留区（原版 e.exe 从未读写）
};
#pragma pack(pop)

inline constexpr std::size_t kRecordSize = sizeof(SectionRecord);
static_assert(sizeof(SectionRecord) == 92u);
static_assert(offsetof(SectionRecord, id) == 0u);
static_assert(offsetof(SectionRecord, name) == 4u);
static_assert(offsetof(SectionRecord, align) == 34u);
static_assert(offsetof(SectionRecord, sequence) == 36u);
static_assert(offsetof(SectionRecord, important) == 40u);
static_assert(offsetof(SectionRecord, dataChecksum) == 44u);
static_assert(offsetof(SectionRecord, dataSize) == 48u);
static_assert(offsetof(SectionRecord, reserved) == 52u);

#pragma pack(push, 1)
struct SectionPrefix {
    std::uint32_t marker;          // 段魔数 0x15117319
    std::uint32_t recordChecksum;  // 92 字节段头记录的异或校验和 Xor4(SectionRecord[92])
};
#pragma pack(pop)

inline constexpr std::size_t kPrefixSize = sizeof(SectionPrefix);
inline constexpr std::size_t kHeaderSize = kPrefixSize + kRecordSize;
static_assert(sizeof(SectionPrefix) == 8u);
static_assert(kHeaderSize == 100u);

// 完整 100 字节段头（SectionPrefix + SectionRecord）内的各字段偏移。
inline constexpr std::size_t kHeaderMarkerOffset         = offsetof(SectionPrefix, marker);
inline constexpr std::size_t kHeaderRecordChecksumOffset = offsetof(SectionPrefix, recordChecksum);
inline constexpr std::size_t kHeaderIdOffset             = kPrefixSize + offsetof(SectionRecord, id);
inline constexpr std::size_t kHeaderNameOffset           = kPrefixSize + offsetof(SectionRecord, name);
inline constexpr std::size_t kHeaderAlignOffset          = kPrefixSize + offsetof(SectionRecord, align);
inline constexpr std::size_t kHeaderSequenceOffset       = kPrefixSize + offsetof(SectionRecord, sequence);
inline constexpr std::size_t kHeaderImportantOffset      = kPrefixSize + offsetof(SectionRecord, important);
inline constexpr std::size_t kHeaderDataChecksumOffset   = kPrefixSize + offsetof(SectionRecord, dataChecksum);
inline constexpr std::size_t kHeaderDataSizeOffset       = kPrefixSize + offsetof(SectionRecord, dataSize);
inline constexpr std::size_t kHeaderReservedOffset       = kPrefixSize + offsetof(SectionRecord, reserved);

static_assert(kHeaderIdOffset == 8u);
static_assert(kHeaderNameOffset == 12u);
static_assert(kHeaderAlignOffset == 42u);
static_assert(kHeaderSequenceOffset == 44u);
static_assert(kHeaderImportantOffset == 48u);
static_assert(kHeaderDataChecksumOffset == 52u);
static_assert(kHeaderDataSizeOffset == 56u);
static_assert(kHeaderReservedOffset == 60u);

// 易语言归档段类型 ID（规律为 (序号 << 24) | 0x007319；0x01..0x11 为原版 17 段，0x12+ 为扩展非关键段）。
enum class SectionKind : std::uint32_t {
    UserInfo           = 0x01007319u, // 用户信息段（程序名称、版本、作者等）
    SystemInfo         = 0x02007319u, // 系统信息段（固定 60 字节）
    Program            = 0x03007319u, // 程序段（支持库、程序集、子程序、常量、DLL 命令等）
    ProgramResource    = 0x04007319u, // 程序资源段（窗口、组件、菜单、常量与图片声音资源）
    LostProgram        = 0x05007319u, // 丢失程序段（历史保存名表 + IDE 剪贴板）
    EditInfo           = 0x06007319u, // 旧版编辑信息段（结构与 0x09 相同）
    Closing            = 0x07007319u, // 结束标记段（段体恒为空）
    InitialModule      = 0x08007319u, // 初始模块段
    EditInfo2          = 0x09007319u, // 新版编辑信息段（打开的标签页与当前活动文档）
    AuxInfo1           = 0x0A007319u, // 辅助信息段 1（16 字节事件绑定快照）
    AuxInfo2           = 0x0B007319u, // 辅助信息段 2（类模块公开状态）
    ModuleRecord       = 0x0C007319u, // 模块记录段（含文件名、文件大小与修改时间 FILETIME）
    PackageInfo1       = 0x0D007319u, // 程序包信息段 1（子程序所属包名表）
    EditFilter         = 0x0E007319u, // 文件夹分组段（工程树中的自定义目录夹）
    ModuleRecord2      = 0x0F007319u, // 模块记录段 2（每条 291 字节的模块凭据缓存）
    AuxInfo3           = 0x10007319u, // 辅助信息段 3（外部关联文件 + 模块保护密码与提示）
    CompileCondition   = 0x11007319u, // 条件编译宏段
    ExtendedAttributes = 0x12007319u, // 扩展属性段（非关键段 important=0，存放声明级 UTF-8 扩展属性）
};

[[nodiscard]] constexpr std::uint32_t SectionKindId(SectionKind kind) noexcept {
    return static_cast<std::uint32_t>(kind);
}

} // namespace eobjparse::archive
