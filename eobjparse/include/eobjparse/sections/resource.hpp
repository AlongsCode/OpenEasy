#pragma once

// 段 0x04（程序资源段 ProgramResource）—— 窗口（完整解析的组件与菜单，与
// edk/form_layout.hpp 1:1 对齐）、资源常量（支持常量/图片/声音的强类型编解码）
// 以及 legacyTemporaryFrame（历史空指针帧）。
// 已对照原版 e.exe:0x45D2D7 / 0x4F4B30 / 0x4F47A0 与 krnln_static.lib 核对。

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

#include "edk/form_layout.hpp"
#include "edk/ids.hpp"
#include "eobjparse/archive/format.hpp"
#include "eobjparse/binary_io.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

inline constexpr u16 kConstantPublicFlag = 1u << 1;
inline constexpr u16 kConstantHiddenFlag = 1u << 2;
inline constexpr u16 kConstantLongTextFlag = 1u << 4;

[[nodiscard]] inline constexpr bool IsConstantPublic(u16 type) noexcept {
    // 原版易语言公开常量位为 bit1 (0x02)；读取时兼容早期草稿写入的 bit0 (0x01)。
    return (type & (kConstantPublicFlag | 0x01u)) != 0u;
}

struct UnitEventBinding {
    i32 eventIndex = 0;  // <0 表示内置窗口事件，>=0 表示支持库组件事件索引
    u32 handlerId = 0;   // 源码子程序 ID（编译后 PE 中为机器码偏移）
};

// 可视/非菜单组件记录（每个字段均与 edk/form_layout.hpp 严格对应）。
struct FormUnit {
    u32 id = 0;
    u32 dataType = 0;                              // +0x00：(库槽号 << 16) | 类型索引
    u32 cloneSourceUnitId = 0;                     // +0x04：运行期复制窗口组件的模板 ID（磁盘常为 0）
    std::array<u8, 16> reservedPrefix{};           // +0x08..+0x17：16 字节补零保留前缀
    std::string name;                              // +0x18：以 NUL 结尾的文本（ZText）
    std::string remark;                            // ZText 备注（窗口根节点该项为空，窗口备注存于 form.remark）
    u32 runtimeWindowSlot = 0;                     // body+0x00：持久化的 CWnd* 运行期槽（干净保存时为 0）
    i32 left = 0;                                  // body+0x04：左边
    i32 top = 0;                                   // body+0x08：顶边
    i32 width = 0;                                 // body+0x0C：宽度
    i32 height = 0;                                // body+0x10：高度
    u32 runtimeCursorSlot = 0;                     // body+0x14：持久化的 HCURSOR 运行期槽（干净保存时为 0）
    u32 parent = 0;                                // body+0x18：父组件 ID
    std::vector<u32> childIds;                     // body+0x1C：子组件 ID 数组（0 用作选择夹子夹分隔符）
    bytes cursorData;                              // u32 长度 + 鼠标指针编号或 .CUR 原始文件字节
    std::string tag;                               // ZText 标记文本（"标记"）
    u32 reservedTagWord = 0;                       // afterTag+0x00：保留字（恒为 0）
    u32 flags = 0;                                 // afterTag+0x04：组件标志（edk::form::UnitFlag）
    i32 tabIndex = 0;                              // afterTag+0x08：停留顺序
    std::vector<UnitEventBinding> events;          // afterTag+0x0C：事件数量 + 8 字节事件绑定项数组
    std::array<u8, 20> reservedTail{};             // tail+0x00..+0x13：20 字节补零保留尾部
    bytes properties;                              // 支持库私有的组件属性数据块

    bool complete = false;
    std::size_t remarkOffset = 0;                  // 相对 rawPayload 的备注起点（打包器切分用）
    std::size_t windowOffset = 0;                  // 相对 rawPayload 的运行期窗口槽起点
    std::size_t eventsOffset = 0;                  // 相对 rawPayload 的事件表 [u32 count][...] 起点
    std::size_t eventsEnd = 0;                     // 相对 rawPayload 的事件表终点
    bytes rawPayload;                              // 原始记录体字节（当 !complete 时作为回退原样写回）
};

// 菜单项记录（id == 0x26xxxxxx，dataType == 0x00010003）。
struct FormMenu {
    u32 id = 0;
    u32 dataType = edk::ids::kFormMenuDataType;    // +0x00：菜单数据类型固定值
    u32 cloneSourceUnitId = 0;                     // +0x04：克隆源 ID
    std::array<u8, 16> reservedPrefix{};           // +0x08..+0x17：16 字节保留前缀
    std::string name;                              // +0x18：ZText 菜单名称
    std::string remark;                            // ZText 菜单备注
    u32 hotKey = 0;                                // body+0x00：快捷键
    i32 level = 0;                                 // body+0x04：层级缩进
    u32 flags = 0;                                 // body+0x08：菜单标志（edk::form::MenuFlag）
    std::string caption;                           // body+0x0C：ZText 标题（"-" 表示分隔条）
    u32 clickEventHandler = 0;                     // tail+0x00：被选择事件子程序 ID
    u32 runtimeSubMenuHandle = 0;                  // tail+0x04：运行期子菜单 HMENU 槽
    u32 runtimePopupMenuHandle = 0;                // tail+0x08：运行期弹出菜单 HMENU 槽
    std::array<u8, 8> reservedTail{};              // tail+0x0C..+0x13：8 字节尾部保留区
    std::size_t tailLength = edk::form::kMenuTailSize; // 通常为 20 字节
    bytes extraTail;                               // 仅当 tailLength > 20 时保存多出的尾部字节

    bool complete = false;
    bytes rawPayload;                              // 原始记录体字节（当 !complete 时作为回退原样写回）
};

struct FormItemRef {
    bool isMenu = false;
    std::size_t index = 0;
};

struct Form {
    u32 id = 0;
    u32 pointerSlot = 0;
    edk::form::FormRecordHeader record{};
    std::string name;                              // 磁盘存储的原始窗口名称
    std::string remark;                            // 窗口备注（即窗口自身的备注）
    std::vector<FormUnit> units;
    std::vector<FormMenu> menus;
    // 记录组件与菜单在 RecordTable 中原始的交错顺序。
    // 写出时若为空，则依次先写出全部 units，再写出全部 menus。
    std::vector<FormItemRef> itemOrder;
    bytes rawUnitTable;                            // 原始组件 RecordTable 字节

    [[nodiscard]] std::string_view DisplayName() const noexcept {
        return name.empty() ? std::string_view("\xEF\xBC\x88\xE6\x9C\xAA\xE5\x91\xBD\xE5\x90\x8D\xE7\xAA\x97\xE5\x8F\xA3\xEF\xBC\x89") : std::string_view(name);
    }
};

struct ConstantValue {
    enum class Kind : u8 {
        Raw      = 0,
        Empty    = 0x16,
        Number   = 0x17,
        Boolean  = 0x18,
        DateTime = 0x19,
        Text     = 0x1A,
        UInt64   = 0x24,
        Binary   = 0xFF, // 图片 / 声音二进制资源载荷
    };

    Kind kind = Kind::Raw;
    double number = 0.0;
    i16 booleanRaw = 0;
    double dateTime = 0.0;
    std::string text;                              // UTF-8 文本值（不含末尾 NUL）
    bool textHasNul = true;                        // 对应磁盘上的 [u32 len] 是否包含末尾 NUL 字节
    bool textLengthZero = false;                   // 磁盘上是否存为 [0x1A][u32 0]
    u64 uint64Value = 0;
    bytes binary;                                  // 图片 / 声音或无法解析时的原始回退字节
};

struct ResourceConstant {
    u32 id = 0;
    u16 type = 0;                                  // 标志位：bit1=公开(0x02)，bit2=隐藏(0x04)，bit4=长文本(0x10)
    bool hidden = false;
    edk::ids::ResourceKind kind = edk::ids::ResourceKind::Constant;
    std::string name;
    std::string remark;
    ConstantValue decodedValue;
    bytes rawValue;                                // 原始常量值字节
    bool complete = false;
    bytes rawBody;                                 // 若记录头解析失败，保留原始记录体
};

struct ProgramResource {
    bool present = false;
    std::vector<Form> forms;
    std::vector<ResourceConstant> constants;
    bytes rawConstantCollection;                   // 资源常量集合整帧 `[u32 count][u32 blockBytes][RecordTable]`
    // 段 0x04 末尾的第 3 个 CCollection 指针帧（原版 e.exe 保存时恒为空）。
    std::vector<PointerFrameEntry> legacyTemporaryFrame;
    bytes rawTemporaryFrame;                       // 第 3 个指针帧原始体字节（不含前置 u32 字节数）
    std::vector<Diagnostic> warnings;

    [[nodiscard]] std::size_t TotalUnits() const noexcept;
    [[nodiscard]] std::size_t TotalMenus() const noexcept;
};

struct WriteResourceOptions {
    bool zeroPointerSlots = false;      // 清零窗口 PointerFrame 指针槽
    bool zeroRuntimeHandles = false;    // 清零组件 runtimeWindowSlot/runtimeCursorSlot 及菜单 HMENU 槽
    bool rebuildConstantValues = false; // 由 ConstantValue 重新编码常量值（GBK <-> UTF-8 转码时需开启）
};

[[nodiscard]] ConstantValue DecodeConstantValue(edk::ids::ResourceKind kind,
                                                std::span<const u8> raw,
                                                text::Charset charset);
[[nodiscard]] bytes EncodeConstantValue(const ConstantValue& value, text::Charset charset);

[[nodiscard]] bytes WriteFormUnit(const FormUnit& unit, text::Charset charset,
                                  bool zeroRuntimeHandles = false);
[[nodiscard]] bytes WriteFormMenu(const FormMenu& menu, text::Charset charset,
                                  bool zeroRuntimeHandles = false);

[[nodiscard]] std::expected<ProgramResource, Diagnostic> ReadProgramResource(
    std::span<const u8> data, text::Charset charset);
[[nodiscard]] std::expected<ProgramResource, Diagnostic> ReadProgramResource(
    const archive::Archive& archive, text::Charset charset);

[[nodiscard]] bytes WriteConstantCollection(const std::vector<ResourceConstant>& constants,
                                            text::Charset charset,
                                            bool rebuildConstantValues = false);

[[nodiscard]] bytes WriteProgramResource(const ProgramResource& resource,
                                         text::Charset charset,
                                         const WriteResourceOptions& options = {});

} // namespace eobjparse::sections
