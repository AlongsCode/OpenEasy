#pragma once

// 段 0x06（旧版编辑信息段 EditInfo）与段 0x09（新版编辑信息段 EditInfo2）：
//   外层布局完全相同：[u32 count] + count * DocumentTabRef + 可选末尾 activeDocument。
//   已逐字节对照原版 e.exe:0x409A70（BaseView::GetEditInfo）、0x409AE0（分发恢复）、
//   0x4E36D5/0x4E383E（代码页与表格页存取）、0x516F60/0x516FA0（窗口设计器存取）核对：
//     - kind == 0（StartPage）：[u32 1][u8 0]（无对象 ID，无视图状态）
//     - kind == 5（Form）：[u32 5+4*M][u8 5][u32 formId][u32 selectedUnitIds[M]]
//     - kind ∈ {2,3,4,6,7,8}（表格页，无 u32 对象 ID！）：
//         [u32 len][u8 kind][u32 rawRow][u8 cursorCol]
//         (+ 若 rawRow bit31==1 则跟 [u32 selectionAnchor][u32 caretFocus])
//         (+ 可选 K 组行级选区 {i32 startRow, i32 endRow}，每组 8B)
//     - kind == 1（代码页）：
//         [u32 len][u8 1][u32 assemblyId][i16 locationSelector][u32 rawLineOffset][u8 cursorCol]
//         (+ 若 rawLineOffset bit31==1 则跟 [u32 selectionAnchor][u32 caretFocus])
//         (+ 可选 K 组行级选区 {i16 startSel, u32 startOff, i16 endSel, u32 endOff}，每组 12B)
//   注意：WriteEditInfo 默认优先透传非空的 rawState 以保证字节级无损往返；
//   若修改了 codeState / tableState / selectedFormUnitIds，请清空 rawState 或传
//   WriteEditInfoOptions{.rebuildFromStructured = true}。

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

enum class DocumentPageKind : u8 {
    StartPage   = 0, // IDE 起始页（len == 1，无对象 ID）
    Code        = 1, // 程序集/类/窗口代码页（含 assemblyId；0x06 基长 12B，0x09 基长 20B）
    DataTypes   = 2, // 自定义数据类型表（无对象 ID；0x06 基长 6B，0x09 基长 14B）
    Globals     = 3, // 全局变量表（无对象 ID；0x06 基长 6B，0x09 基长 14B）
    DllCommands = 4, // DLL 命令表（无对象 ID；0x06 基长 6B，0x09 基长 14B）
    Form        = 5, // 窗口可视化设计器（含 formId + 0..M 个选中组件 ID）
    Constants   = 6, // 常量数据表（无对象 ID；0x06 基长 6B，0x09 基长 14B）
    Pictures    = 7, // 图片资源表（无对象 ID；0x06 基长 6B，0x09 基长 14B）
    Sounds      = 8, // 声音资源表（无对象 ID；0x06 基长 6B，0x09 基长 14B）
};

inline constexpr u32 kEditInfoHasCaretSelectionBit = 0x80000000u;

[[nodiscard]] inline constexpr bool PageKindHasObjectId(DocumentPageKind kind) noexcept {
    return kind == DocumentPageKind::Code || kind == DocumentPageKind::Form;
}

[[nodiscard]] inline constexpr bool PageKindIsTable(DocumentPageKind kind) noexcept {
    return kind == DocumentPageKind::DataTypes || kind == DocumentPageKind::Globals ||
           kind == DocumentPageKind::DllCommands || kind == DocumentPageKind::Constants ||
           kind == DocumentPageKind::Pictures || kind == DocumentPageKind::Sounds;
}

// 代码页行坐标（对应 e.exe:0x4E34FB / 0x4E35A3）：
//   locationSelector == -1：程序集顶部区域绝对行偏移；
//   locationSelector >= 0 ：第 locationSelector 个子程序的语句体偏移；
//   locationSelector <= -2：第 (-locationSelector - 2) 个子程序的声明头/局部变量区偏移。
struct CodeRowLocation {
    i16 locationSelector = -1;
    u32 lineOffset = 0;
};

struct CodeSelectedRowRange {
    CodeRowLocation start;
    CodeRowLocation end;
};

// 代码页视图状态（同时覆盖 0x06 旧版 hasCaretSelection=false 与 0x09 新版 hasCaretSelection=true）。
struct CodePageViewState {
    i16 locationSelector = -1;  // 见 CodeRowLocation 说明
    u32 lineOffset = 0;         // 低 31 位行偏移（磁盘 bit31 为 hasCaretSelection 标志）
    bool hasCaretSelection = true; // true(0x09): 紧跟 selectionAnchor + caretFocus；false(0x06): 无
    u8 cursorCol = 0;           // 当前列索引（e.exe: view+0x78）
    u32 selectionAnchor = 0;    // 单元格内选区起点字节偏移（e.exe: view+0x7C，仅 hasCaretSelection 时落盘）
    u32 caretFocus = 0;         // 单元格内光标/选区终点字节偏移（e.exe: view+0x80，仅 hasCaretSelection 时落盘）
    std::vector<CodeSelectedRowRange> selectedRowRanges; // 尾部多行选区列表（e.exe: view+0xB8，每条 12B）
};

struct TableSelectedRowRange {
    i32 startRow = 0;
    i32 endRow = 0;
};

// 表格类页面（kind ∈ {2,3,4,6,7,8}）视图状态（磁盘上不含 4 字节对象 ID）。
struct TablePageViewState {
    u32 cursorRow = 0;          // 当前行号（低 31 位；磁盘 bit31 为 hasCaretSelection 标志）
    bool hasCaretSelection = true; // true(0x09): 紧跟 selectionAnchor + caretFocus；false(0x06): 无
    u8 cursorCol = 0;           // 当前列索引（e.exe: view+0x78）
    u32 selectionAnchor = 0;    // 单元格内选区起点字节偏移（e.exe: view+0x7C）
    u32 caretFocus = 0;         // 单元格内光标/选区终点字节偏移（e.exe: view+0x80）
    std::vector<TableSelectedRowRange> selectedRowRanges; // 尾部多行选区列表（e.exe: view+0xB8，每条 8B）
};

struct DocumentTabRef {
    DocumentPageKind kind = DocumentPageKind::StartPage;
    bool hasId = false; // 仅 kind == Code (1) 与 Form (5) 为 true；StartPage (0) 及表格页为 false
    u32 id = 0;         // Code: assemblyId；Form: formId；其他页签为 0
    bytes rawState;     // 紧跟 kind（以及 hasId 时的 u32 id）之后的原始状态字节
    std::optional<CodePageViewState> codeState;
    std::optional<TablePageViewState> tableState;
    std::vector<u32> selectedFormUnitIds; // 当 kind == Form 时有效（支持 0..M 个多选组件 ID）
};

struct EditInfo {
    bool present = false;
    bool isLegacySection06 = false;
    std::vector<DocumentTabRef> documents;
    std::optional<DocumentTabRef> activeDocument;
    bytes extraTrailing; // 防御性保留字段（若存在非标准尾部字节）
};

struct WriteEditInfoOptions {
    bool rebuildFromStructured = false; // true：忽略 rawState，按结构化字段重新编码
};

[[nodiscard]] std::expected<EditInfo, Diagnostic> ReadEditInfo(
    std::span<const u8> data, bool isLegacySection06 = false);

// 优先读取 EditInfo2 (0x09)；若不存在则回退读取旧版 EditInfo (0x06)。
[[nodiscard]] std::expected<EditInfo, Diagnostic> ReadEditInfo(const archive::Archive& archive);

[[nodiscard]] bytes WriteEditInfo(const EditInfo& info, const WriteEditInfoOptions& options = {});

} // namespace eobjparse::sections
