#pragma once

// 段 0x05（丢失程序段 LostProgram）：
//   - 历史符号名缓存表（id / 哈希键 / 名称），用于恢复已改名或已删除 ID 的符号引用
//   - 可选剪贴板尾部数据（剪贴板变量表、历史空 CBlockCollection、
//     lastFragmentIndex = clipboardHandlers.size() - 1 及无键剪贴板子程序列表）。
// 已对照原版 e.exe:0x458DD9..0x458EE0（保存）与 e.exe:0x45D336..0x45D62E（读取）核对。

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

struct SavedNameEntry {
    u32 id = 0;
    u32 key = 0;       // 原版 e.exe:0x40AA75 查表哈希键（ComputeSavedNameKey）
    std::string name;  // UTF-8 符号名
};

struct LostProgram {
    bool present = false;
    std::string header;
    std::vector<SavedNameEntry> savedNames;

    // 可选剪贴板尾部（标准 IDE 保存时位于 savedNames 表之后）。
    bool hasClipboardTail = false;
    u32 clipboardVariableCount = 0;
    bytes clipboardVariablesRaw;
    std::vector<Variable> clipboardVariables;

    // 原版 e.exe:0x458E56 处的历史空 CBlockCollection（写出时恒为 count=0、内容为空）。
    u32 legacyEmptyCollectionCount = 0;
    bytes legacyEmptyCollectionRaw;

    std::vector<Handler> clipboardHandlers;

    // 插入或更新一条历史符号名，并按原版 e.exe 算法计算规范哈希键。
    void SetSavedName(u32 id, std::string name, text::Charset keyCharset = text::Charset::Gbk);
    [[nodiscard]] const SavedNameEntry* FindSavedName(u32 id) const noexcept;
};

[[nodiscard]] std::expected<LostProgram, Diagnostic> ReadLostProgram(
    std::span<const u8> data, text::Charset charset);
[[nodiscard]] std::expected<LostProgram, Diagnostic> ReadLostProgram(
    const archive::Archive& archive, text::Charset charset);

[[nodiscard]] bytes WriteLostProgram(const LostProgram& lost, text::Charset charset,
                                     bool rebuildVariableTables = false);

} // namespace eobjparse::sections
