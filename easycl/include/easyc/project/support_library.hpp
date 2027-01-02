#pragma once

// 支持库依赖与元数据探测：候选路径查找（e.exe 4602E0）、LIB_INFO 与用量范围校验（sub_45DAC0）。
// 通过回调隔离进程外探测（Windows 由 sdkprobe.exe 或离线元数据文件 lib.meta.json 提供）。

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include "easyc/program/model.hpp"
#include "easyc/types.hpp"

namespace easyc::project {

using LibraryConstantValue = std::variant<double, bool, std::string>;

// 32 位 .fne 里 GetNewInf 返回的 LIB_INFO 中本项目要用的字段（字符串已转 UTF-8）。
struct InstalledLibraryInfo {
    std::string path;
    std::string guid;
    std::string name;
    u32 formatVersion = 0;
    i32 major = 0;
    i32 minor = 0;
    i32 build = 0;
    i32 language = 0;
    u32 state = 0;
    i32 commandCount = 0;     // m_nCmdCount
    i32 dataTypeCount = 0;    // m_nDataTypeCount
    i32 constantCount = 0;    // m_nLibConstCount
    i32 requiredSystemMajor = 0;
    i32 requiredSystemMinor = 0;
    i32 requiredCoreMajor = 0;
    i32 requiredCoreMinor = 0;
    bool notifyPresent = false;  // m_pfnNotify != nullptr
};

struct LibraryEventArgument {
    u32 type;
    u32 flags;
};
struct LibraryUnitEvent {
    std::string name;
    u32 resultType;
    std::vector<LibraryEventArgument> arguments;
};
using UnitEventLookup = std::function<std::span<const LibraryUnitEvent>(u16 library, u16 type)>;

struct LibraryUnitProperty {
    edk::abi::PropertyKind type = edk::abi::PropertyKind::PickSpecInt;
    edk::abi::PropertyState state = edk::abi::PropertyState::None;
    std::string unitTypeName;
    std::string propertyName;
};

struct LibraryObjectField {
    u32 offset;
    u32 type;
    std::optional<i32> scalarDefault;
    std::optional<std::string> textDefault;  // 按支持库语言解码的 UTF-8 文本，不含 NUL。
};

struct LibraryObjectLayout {
    u32 storageDwords;
    std::optional<u32> constructor;
    std::optional<u32> destructor;
    std::vector<LibraryObjectField> fields;
    std::optional<u32> copy = {};
};

// 从 32 位支持库复制 ARG_INFO 和 CMD_INFO，供独立编译器绑定实参。
struct LibraryCommandArgument {
    u32 type;
    u32 flags;
    std::string name;
};

struct LibraryCommandInfo {
    i16 category = 0;
    u16 state = 0;
    u32 returnType = 0;
    u16 reserved = 0;
    i32 argumentCount = 0;
    std::vector<u16> ownerTypes;  // 该命令所属的 SDK 类型序号，从一开始。
    std::vector<LibraryCommandArgument> arguments;
    std::string name;
    bool bindsMemberEvent = false;
};

// 支持库通过 NotifyLib::NasGetAttrSchema (1040) 声明的扩展属性 Schema（UTF-8）。
struct LibraryAttrSchema {
    std::string name;
    std::string alias;
    std::string defaultValue;
    std::string enumOptions;
    u32 targetMask = 0;
    u8 valueKind = 0;
    u16 flags = 0;
    i32 hookCmdSlot = edk::attrs::kNoHookCmdSlot;
    u32 hookFlags = 0;
    u32 libraryIndex = 0xFFFFFFFFu;
};

// 成员事件接收 EVENT_NOTIFY2 适配器地址，普通子程序地址仍须满足原生导出签名。
inline constexpr std::string_view kMemberEventPrefix = "easy_event_";
inline bool BindsMemberEvent(const edk::abi::cmd_info& cmd) {
    return cmd.m_shtCategory == -1 && cmd.m_nArgCount == 1 && cmd.m_pBeginArgInfo &&
           cmd.m_pBeginArgInfo->m_dtType == edk::abi::sdt_sub_ptr && cmd.m_szEgName &&
           std::string_view(cmd.m_szEgName).starts_with(kMemberEventPrefix);
}

// 直接复用 edk::abi 中的支持库格式号与系统核心支持库 GUID。
inline constexpr u32 kLibraryFormatVersion = edk::abi::lib_format_ver;
using edk::abi::kCoreLibraryGuid;

// 原版 ECodeCompareVersion 的结果。
enum class VersionCompare : u8 {
    Equal = 1,
    Greater = 2,
    Less = 3,
};

[[nodiscard]] VersionCompare CompareLibraryVersion(i32 actualMajor, i32 actualMinor,
                                                   i32 requiredMajor, i32 requiredMinor);

enum class SupportLibraryState : u8 {
    NotProbed,          // 找到文件但没有 .fne 加载通道（缺 32 位助手/非 Windows）
    Loaded,             // 加载成功，校验通过，用量不超出容量
    DescriptorInvalid,  // 描述符字段不足
    FileMissing,        // 所有候选路径都不存在
    LoadFailed,         // LoadLibrary/GetNewInf 失败（原因见 detail）
    HeaderInvalid,      // 库头字段不合法或格式号不是 LIB_FORMAT_VER
    GuidMismatch,       // 与描述符里的 GUID 不一致
    LanguageInvalid,    // 库语言不受支持
    SystemInvalid,      // 库状态/要求的易语言系统版本不兼容
    CoreVersionInvalid, // 要求更高版本的系统核心支持库
    TooOld,             // 本工程用量超出该库容量（原版"支持库版本过旧"）
    UnsupportedFormat,  // .npk/.opk（COM 包装库，当前不检查）
};

[[nodiscard]] std::string_view SupportLibraryStateName(SupportLibraryState state);

struct SupportLibraryStatus {
    std::size_t index = 0;  // 程序段 libraries[] 下标
    std::string fileName;   // 规范化后的库名（无目录、无扩展名）
    std::vector<std::string> candidates;
    std::string resolvedPath;  // 命中的文件；空 = 没找到
    SupportLibraryState state = SupportLibraryState::NotProbed;
    InstalledLibraryInfo installed;
    program::LibraryRequirement requirement;
    std::string detail;  // 失败原因 / 版本差异说明（UTF-8）
};

struct SupportLibraryReport {
    std::vector<SupportLibraryStatus> libraries;
    bool requirementsKnown = true;  // 三个需求向量长度与库数一致
    bool probed = false;            // 至少尝试加载过一个库文件
    std::string libraryDirectory;   // 使用的支持库目录（空 = 没找到安装目录）
    std::string libraryDirectorySource;  // 目录来源（环境变量/注册表/回退路径，供 -v 显示）
    std::string probeError;         // 加载通道不可用的原因（第一处即可）

    [[nodiscard]] std::size_t Loaded() const;
    [[nodiscard]] std::size_t MissingFiles() const;  // FileMissing
    [[nodiscard]] std::size_t Failed() const;        // 其余非 Loaded/FileMissing/NotProbed
    [[nodiscard]] std::vector<std::size_t> Problems() const;
};

// 库名规范化：取描述符第一段，去目录、去扩展名。
[[nodiscard]] std::string SupportLibraryFileName(const program::LibraryDescriptor& descriptor);
// 是否是 .npk/.opk（COM 包装库，加载通道不同）。
[[nodiscard]] bool SupportLibraryUsesComWrapper(const program::LibraryDescriptor& descriptor);
// 候选路径（顺序即原版尝试顺序）：安装目录 .fnl/.fne，然后工程目录 .fnl/.fne。
// 两个目录都可以为空（空目录不产生候选）。
[[nodiscard]] std::vector<std::string> SupportLibraryCandidates(
    const program::LibraryDescriptor& descriptor, const std::string& libraryDirectory,
    const std::string& projectDirectory);
// 对照已安装 LIB_INFO 校验描述符（原版 ECodeValidateLoadedLibrary）。空串 = 通过。
[[nodiscard]] std::string ValidateInstalledLibrary(const program::LibraryDescriptor& descriptor,
                                                   const InstalledLibraryInfo& installed,
                                                   const InstalledLibraryInfo* core);
// 原版 ECodeLibraryCountsValid：已安装容量 >= 本工程用量；不满足时 detail 给出数字差异。
[[nodiscard]] bool LibraryRequirementSatisfied(const InstalledLibraryInfo& installed,
                                               const program::LibraryRequirement& requirement,
                                               std::string& detail);

// 加载一个 .fne 并返回 LIB_INFO 子集；失败返回 nullopt 并用 error 说明原因。
using SupportLibraryProbe =
    std::function<std::optional<InstalledLibraryInfo>(const std::string& path, std::string& error)>;

// 读取一个工程的库依赖：候选解析（文件存在性）→ 按需加载（probe）→ 校验 → 用量判断。
// probe 允许为空函数（= 没有加载通道，只查文件）。
[[nodiscard]] SupportLibraryReport InspectSupportLibraries(
    const program::ProgramModel& model, const std::string& libraryDirectory,
    const std::string& projectDirectory, const SupportLibraryProbe& probe);

}  // namespace easyc::project
