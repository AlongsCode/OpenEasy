#pragma once

// 段 0x03（程序段 Program）—— 程序集、子程序、全局变量、自定义数据类型、DLL 命令、
// 支持库描述符、支持库最低版本需求块、程序 GUID、程序图标、调试命令行、
// 显式 40 字节尾部保留区（reservedTail）以及受保护 .ec 模块的混淆布局字段。
// 已对照原版 e.exe:0x458400 / 0x4592BE（保存）与 e.exe:0x45C4A0（读取）核对。

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

#include "edk/ids.hpp"
#include "eobjparse/archive/format.hpp"
#include "eobjparse/binary_io.hpp"
#include "eobjparse/program/handler_blocks.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

inline constexpr u32 kProgramMagic = 0x030BEF3Fu; // 小端字节序：3F EF 0B 03
inline constexpr std::size_t kProgramReservedTailBytes = 40u;

// 三个支持库最低容量需求原始块（在程序段 0x03 中分别以独立 CFreqMem 序列化，
// 在 WTLE 受保护 .ec 混淆布局中三者甚至并不连续排列；分别对照 edk::abi::lib_info
// 的 m_nCmdCount / m_nDataTypeCount / m_nLibConstCount）。
struct LibraryRequirementBlobs {
    bytes commandCounts;  // u32[N]：各支持库最低命令数需求
    bytes typeCounts;     // u16[N]：各支持库最低数据类型数需求
    bytes constantCounts; // u16[N]：各支持库最低常量数需求
};

struct LibraryRequirement {
    u32 commands = 0;
    u32 types = 0;
    u32 constants = 0;

    [[nodiscard]] bool Any() const noexcept {
        return commands != 0 || types != 0 || constants != 0;
    }
};

// 支持库描述符格式："文件名\rGUID\r主版本\r次版本\r中文名[\r附加字段]"
// 原版 e.exe:0x501300 (ParseLibraryDescriptor) 严格按 '\r' 切分至多 6 段（索引 0..5，超出索引 5 直接忽略）：
//   [0] file  [1] guid  [2] major  [3] minor  [4] name  [5] extra
// 其中第 6 段 extra（见 e.exe:0x4316C4..0x43186C）：
//   - 普通 .fne 支持库：存放 LIB_INFO.m_szExplain（支持库说明文本）；
//   - .opk / .npk（OCX/COM 类型库封装包）：存放 COM 接口导出映射（kind,{IID},InterfaceName,{DispIDs}...）。
struct LibraryDescriptor {
    std::string raw;   // 原始解码文本（用于往返写回时保留尾部 NUL 或附加段）
    std::string file;
    std::string guid;
    std::string name;
    std::string extra; // 第 6 段（.fne 为 LIB_INFO.m_szExplain；.opk/.npk 为 COM/OCX 接口导出描述符）
    u32 major = 0;
    u32 minor = 0;
    bool wellFormed = false;
};

struct Variable {
    u32 id = 0;
    u32 type = 0;
    u16 flags = 0;
    u8 dimensions = 0;
    std::vector<u32> arrayBounds;   // 当 dimensions <= 200 时有效（各维数组上界；e.exe:0x4E8AC0 实际限制维数上限为 127）
    u32 rawDimensionSpec = 0;       // 当 dimensions > 200 时有效（历史保留 5 字节哨兵分支：e.exe:0x4E8A10 跳过 1+4=5B，0x4E8CF0 判为非数组，0x4E8A30 返回空串，5.93 无任何消费该 4B 的逻辑）
    std::string name;               // UTF-8 变量名
    std::string remark;             // UTF-8 备注
    bool hadRemarkField = true;     // name\0 之后是否包含第二个 ZText 备注字段
    bool suspiciousRecord = false;
    u32 recordBytes = 0;
    bytes rawBody;                  // 保留原始记录体，确保畸形或特殊记录也能字节级无损往返
    bool decoded = false;
};

struct HandlerCode : program::HandlerBlocks<bytes> {
    std::vector<u32> offsets; // 从 statementOffsets 解析出的每行语句偏移表
};

struct Handler {
    u32 id = 0;
    u32 pointerSlot = 0;            // PointerFrame 中序列化的指针槽（干净保存时为 0）
    u32 assembly = 0;
    u32 flags = 0;                  // bit3 (0x08) = 公开；bit2 (0x04) = 窗口事件子程序
    u32 resultType = 0;
    std::string name;
    std::string remark;
    u32 localCount = 0;
    bytes localsRaw;
    std::vector<Variable> localVariables;
    u32 argumentCount = 0;
    bytes argumentsRaw;
    std::vector<Variable> argumentVariables;
    HandlerCode code;
    text::Charset sourceCharset = text::Charset::Unknown; // 非 Unknown 时覆盖宿主字符集（跨字符集模块合并）

    [[nodiscard]] bool IsPublic() const noexcept { return (flags & 0x08u) != 0; }
};

struct Assembly {
    u32 id = 0;
    u32 pointerSlot = 0;
    u32 classFlags = 0;             // 来自 AuxInfo2 (0x0B) 合并的标志：bit0=公开，bit1=隐藏
    u32 owner = 0;                  // 窗口程序集所关联的窗口 ID，非窗口程序集为 0
    u32 baseClass = 0;              // 类模块基类 ID（0 或 0xFFFFFFFF 表示无基类）
    std::string name;
    std::string remark;
    bytes memberIdsRaw;
    std::vector<u32> members;       // 归属此程序集的子程序 ID 列表
    u32 variableCount = 0;
    bytes variablesRaw;
    std::vector<Variable> variableList;

    [[nodiscard]] bool IsClass() const noexcept {
        return edk::ids::AssemblyKindOf(id) == edk::ids::AssemblyKind::Class;
    }
    [[nodiscard]] bool IsPublicClass() const noexcept {
        return IsClass() && (classFlags & 1u) != 0;
    }
    [[nodiscard]] bool IsWindow() const noexcept {
        return edk::ids::AssemblyKindOf(id) == edk::ids::AssemblyKind::Window;
    }
    [[nodiscard]] bool IsOrdinary() const noexcept {
        return edk::ids::AssemblyKindOf(id) == edk::ids::AssemblyKind::Ordinary;
    }
};

struct DataType {
    u32 id = 0;
    u32 pointerSlot = 0;
    u32 flags = 0;                  // bit0 = 公开
    std::string name;
    std::string remark;
    u32 memberCount = 0;
    bytes membersRaw;
    std::vector<Variable> memberList;
};

inline constexpr u32 kDllCommandPublicFlag = 0x02u;
inline constexpr u32 kDllCommandHiddenFlag = 0x04u;

struct DllCommand {
    u32 id = 0;
    u32 pointerSlot = 0;
    u32 flags = 0;                  // bit1 (0x02) = 公开，bit2 (0x04) = 隐藏（模块签名桩）
    u32 returnType = 0;
    std::string name;
    std::string remark;
    std::string library;
    std::string api;
    u32 parameterCount = 0;
    bytes parametersRaw;
    std::vector<Variable> parameterList;

    [[nodiscard]] bool IsPublic() const noexcept {
        // 原版易语言公开 DLL 位为 bit1 (0x02)；读取时兼容早期草稿写入的 bit3 (0x08)。
        return (flags & (kDllCommandPublicFlag | 0x08u)) != 0u;
    }
    [[nodiscard]] bool IsHidden() const noexcept {
        return (flags & kDllCommandHiddenFlag) != 0u;
    }
};

struct Program {
    u32 allocatedId = 0;
    u32 magic = kProgramMagic;
    u32 flags = 0;                  // bit0 = 含 16 字节程序 GUID（hasProgramGuid）
    u32 mainMethod = 0;
    bool hasProgramGuid = false;
    std::array<u8, 16> programGuid{};

    bytes libMinCmdCountsRaw;   // 支持库最低命令数需求原始块（u32[N]，对照 LIB_INFO.m_nCmdCount）
    bytes libMinTypeCountsRaw;  // 支持库最低数据类型数需求原始块（u16[N]，对照 LIB_INFO.m_nDataTypeCount）
    bytes libMinConstCountsRaw; // 支持库最低常量数需求原始块（u16[N]，对照 LIB_INFO.m_nLibConstCount）
    std::vector<LibraryRequirement> libraryRequirements;
    bool libraryRequirementsValid = true;
    std::vector<LibraryDescriptor> libraries;

    bytes programIcon;
    std::string debugCommand;

    std::vector<Assembly> assemblies;
    std::vector<Handler> handlers;

    u32 storedGlobalVariableCount = 0;
    bytes globalVariablesRaw;
    std::vector<Variable> globals;

    std::vector<DataType> dataTypes;
    std::vector<DllCommand> dllCommands;

    // 程序段 0x03 末尾的 40 字节保留区（对应 e.exe:0x45CF8D, CProgram+0x310）。
    std::array<u8, kProgramReservedTailBytes> reservedTail{};

    // WTLE 0x00020001 受保护 .ec 模块的 0x03 段专用混淆布局字段。
    bool protectedLayout = false;
    u32 protectedDecoyAllocId = 0;
    u32 protectedDecoyMainMethod = 0;
    std::array<u8, 12> protectedDecoyPrefix{};

    [[nodiscard]] const Assembly* FindAssembly(u32 id) const noexcept {
        for (const auto& a : assemblies)
            if (a.id == id)
                return &a;
        return nullptr;
    }
    [[nodiscard]] const Handler* FindHandler(u32 id) const noexcept {
        for (const auto& h : handlers)
            if (h.id == id)
                return &h;
        return nullptr;
    }
};

struct WriteProgramOptions {
    bool protectedLayout = false;         // 按 WTLE 受保护 .ec 混淆布局写出
    bool zeroPointerSlots = false;        // 将全部 PointerFrame 指针槽清零（干净保存）
    bool rebuildVariableTables = false;   // 强制重编码全部变量。默认仅重编码已修改的记录。
    bool rebuildRequirementBlobs = false; // 从 libraryRequirements 重新编码三个库容量需求原始块
};

[[nodiscard]] LibraryDescriptor ParseLibraryDescriptor(std::string raw);
[[nodiscard]] std::string FormatLibraryDescriptor(const LibraryDescriptor& desc);

[[nodiscard]] std::vector<LibraryRequirement> ParseLibraryRequirements(
    std::span<const u8> commandCounts, std::span<const u8> typeCounts,
    std::span<const u8> constantCounts, std::size_t libraryCount, bool* validOut = nullptr);
[[nodiscard]] LibraryRequirementBlobs EncodeLibraryRequirements(
    const std::vector<LibraryRequirement>& requirements);

[[nodiscard]] std::vector<Variable> DecodeVariables(u32 count, std::span<const u8> block,
                                                    text::Charset charset);
[[nodiscard]] bytes EncodeVariables(const std::vector<Variable>& variables,
                                    text::Charset charset,
                                    bool preserveRawBodies = false);

struct SourceStatementIssue {
    u32 handlerId;
    u32 statementOffset;
    Diagnostic diagnostic;
};

// 检查未转码、未重建行索引的源码程序段。
[[nodiscard]] std::vector<SourceStatementIssue> CheckSourceStatementIndices(const Program& source);

// 供段 0x03（程序段）与段 0x05（丢失程序段/剪贴板子程序）共同复用。
[[nodiscard]] std::expected<Handler, Diagnostic> ReadHandlerBody(
    ByteReader& reader, u32 id, u32 pointerSlot, text::Charset charset);
void WriteHandlerBody(ByteWriter& writer, const Handler& handler,
                      text::Charset charset, bool rebuildVariableTables = false);

[[nodiscard]] std::expected<Program, Diagnostic> ReadProgram(
    std::span<const u8> data, text::Charset charset,
    std::span<const u8> auxInfo2 = {}, bool protectedLayout = false);

[[nodiscard]] std::expected<Program, Diagnostic> ReadProgram(
    const archive::Archive& archive, text::Charset charset);

[[nodiscard]] bytes WriteProgram(const Program& program, text::Charset charset,
                                 const WriteProgramOptions& options = {});

} // namespace eobjparse::sections
