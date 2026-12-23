#pragma once

// 窗口 / 组件 / 菜单二进制记录布局定义（对应原版 CWinForm / CWinUnitIDManger / MENU 布局，
// 供 .e/.ec 0x04 资源段、PE 窗体资源段、IDE 设计器与 Win32 运行时共用）。

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "edk/ids.hpp"

#if (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L) || (!defined(_MSVC_LANG) && __cplusplus >= 201703L)
#define EDK_FORM_INLINE_CONSTEXPR inline constexpr
#define EDK_FORM_NODISCARD [[nodiscard]]
#else
#define EDK_FORM_INLINE_CONSTEXPR static constexpr
#define EDK_FORM_NODISCARD
#endif

namespace edk {
namespace form {

// ============================================================================
// 1. 窗体记录头（位于每个 CWinForm 的名称/备注/组件表之前）
// ============================================================================
// 原版 CForm（sizeof = 0x54）：
//   +0x00  CProgram*（不落盘）
//   +0x04  legacyUninitializedWord0 —— 原版 CForm::CForm (e.exe:0x4EE780) 未初始化此成员，
//          IDE/编译器/运行时均不读写（官方样例中常见 0xCDCDCDCD 或旧堆指针残值），往返时原样保留。
//   +0x08  assemblyId               —— 所属窗口程序集 ID（0x19xxxxxx）
struct FormRecordHeader {
    std::uint32_t legacyUninitializedWord0 = 0;
    std::uint32_t assemblyId = 0;
};
static_assert(sizeof(FormRecordHeader) == 8, "FormRecordHeader 必须为 8 字节");
static_assert(offsetof(FormRecordHeader, legacyUninitializedWord0) == 0, "FormRecordHeader 偏移 0");
static_assert(offsetof(FormRecordHeader, assemblyId) == 4, "FormRecordHeader 偏移 4");

// ============================================================================
// 2. 组件 / 菜单公共 24 字节头（+0x00 .. +0x17）
// ============================================================================
//   +0x00  u32    dataType           （(支持库槽位 << 16) | 类型索引；菜单恒为 0x00010003）
//   +0x04  u32    cloneSourceUnitId  （运行时由“复制窗口组件”krnln_fnCopyWinUnit 写入模板源组件 ID；
//                                     BeginProcessEvent 沿此链上溯查找事件处理子程序；磁盘上恒为 0）
//   +0x08  u8[16] reservedPrefix     （16 字节全零保留区，原版代码不读写）
//   +0x18  char[] name\0             （以 NUL 结尾的组件/菜单名称）
EDK_FORM_INLINE_CONSTEXPR std::size_t kCommonHeaderSize        = 24u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kDataTypeOffset          = 0u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kCloneSourceUnitIdOffset = 4u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kReservedPrefixOffset    = 8u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kReservedPrefixSize      = 16u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kNameOffset              = 24u;

// ============================================================================
// 3. 普通/可视窗口组件记录布局（id != 0x26xxxxxx）
// ============================================================================
//   [+0x00..+0x17] 24 字节公共头
//   [name\0]       组件名（NUL 结尾）
//   [remark\0]     组件备注（NUL 结尾；窗口根单元该串为空，窗口备注存于 Form::remark）
//   bodyBase = remark\0 末尾：
//     bodyBase + 0x00  u32  runtimeWindowSlot  （运行时窗口句柄槽：x86 直接存 32 位 HUNIT/CWnd*，x64 存槽位索引；磁盘为 0）
//     bodyBase + 0x04  i32  left               （左边）
//     bodyBase + 0x08  i32  top                （顶边）
//     bodyBase + 0x0C  i32  width              （宽度）
//     bodyBase + 0x10  i32  height             （高度）
//     bodyBase + 0x14  u32  runtimeCursorSlot  （运行时鼠标指针缓存槽；磁盘为 0）
//     bodyBase + 0x18  u32  parentId           （父组件 ID；0 表示直属窗口）
//     bodyBase + 0x1C  u32  childCount         （子组件 ID 数量）
//     bodyBase + 0x20  u32[childCount]         （子组件 ID 列表；0 用作选择夹页分隔符）
//   cursorBase = bodyBase + 0x20 + 4 * childCount：
//     cursorBase + 0x00  u32  cursorBytes      （4 = 内置光标 ID；>4 = 自定义 .CUR 文件数据）
//     cursorBase + 0x04  u8[cursorBytes]       （光标数据体）
//   tagBase = cursorBase + 4 + cursorBytes：
//     [tag\0]            标记字符串（“标记”属性，NUL 结尾）
//   afterTag = tag\0 末尾：
//     afterTag + 0x00  u32  reservedTagWord    （4 字节全零保留，原版不读写）
//     afterTag + 0x04  u32  flags              （UnitFlag 标志位掩码）
//     afterTag + 0x08  i32  tabIndex           （停留顺序 / 选择夹页索引）
//     afterTag + 0x0C  u32  eventCount         （事件绑定条数）
//     afterTag + 0x10  { i32 eventIndex, u32 handlerIdOrOffset }[eventCount]
//   tailBase = afterTag + 0x10 + 8 * eventCount：
//     tailBase + 0x00  u8[20] reservedTail     （20 字节全零保留尾，原版不读写）
//   propsBase = tailBase + 20：
//     u8[...]          properties              （支持库自定义属性二进制块）
enum class UnitFlag : std::uint32_t {
    Visible       = 1u << 0, // 可视
    Disabled      = 1u << 1, // 禁止（WS_DISABLED）
    TabStop       = 1u << 2, // 可停留（WS_TABSTOP）
    OwnerDrawMenu = 1u << 3, // 仅窗口根单元有效：是否启用自绘菜单（RefrushMenu 读取）
};

EDK_FORM_NODISCARD constexpr bool HasUnitFlag(std::uint32_t flags, UnitFlag flag) noexcept {
    return (flags & static_cast<std::uint32_t>(flag)) != 0u;
}

EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitBodyWindowSlotOffset = 0x00u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitBodyLeftOffset       = 0x04u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitBodyTopOffset        = 0x08u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitBodyWidthOffset      = 0x0Cu;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitBodyHeightOffset     = 0x10u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitBodyCursorSlotOffset = 0x14u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitBodyParentOffset     = 0x18u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitBodyChildCountOffset = 0x1Cu;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitBodyChildIdsOffset   = 0x20u;

EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitAfterTagReservedOffset   = 0x00u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitAfterTagFlagsOffset      = 0x04u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitAfterTagTabIndexOffset   = 0x08u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitAfterTagEventCountOffset = 0x0Cu;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitAfterTagEventsOffset     = 0x10u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kUnitReservedTailSize         = 20u;

// ============================================================================
// 4. 菜单项记录布局（id == 0x26xxxxxx，dataType == 0x00010003）
// ============================================================================
//   [+0x00..+0x17] 24 字节公共头
//   [name\0]       菜单名（NUL 结尾）
//   [remark\0]     备注（NUL 结尾，通常为空）
//   bodyBase = remark\0 末尾：
//     bodyBase + 0x00  u32  hotKey             （快捷键索引 0..77）
//     bodyBase + 0x04  i32  level              （菜单缩进层级 / 排序值）
//     bodyBase + 0x08  u32  flags              （MenuFlag 位掩码）
//     bodyBase + 0x0C  char[] caption\0        （显示标题，"-" 表示分隔条）
//   tailBase = caption\0 末尾（共 20 字节）：
//     tailBase + 0x00  u32  clickEventHandler      （“被选择”事件处理器 ID 或编译后原生地址）
//     tailBase + 0x04  u32  runtimeSubMenuHandle   （运行时子菜单句柄槽：hMnu!=NULL 时写入）
//     tailBase + 0x08  u32  runtimePopupMenuHandle （运行时顶级弹出菜单句柄槽：hMnu==NULL 时写入）
//     tailBase + 0x0C  u8[8] reservedTail          （8 字节全零保留区）
enum class MenuFlag : std::uint32_t {
    Hidden   = 1u << 0, // 隐藏 / 跳过
    Disabled = 1u << 1, // 禁止（MF_GRAYED）
    Checked  = 1u << 2, // 选中（MF_CHECKED）
};

EDK_FORM_NODISCARD constexpr bool HasMenuFlag(std::uint32_t flags, MenuFlag flag) noexcept {
    return (flags & static_cast<std::uint32_t>(flag)) != 0u;
}

EDK_FORM_INLINE_CONSTEXPR std::size_t kMenuBodyHotKeyOffset     = 0x00u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kMenuBodyLevelOffset      = 0x04u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kMenuBodyFlagsOffset      = 0x08u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kMenuBodyCaptionOffset    = 0x0Cu;
EDK_FORM_INLINE_CONSTEXPR std::size_t kMenuTailSize             = 20u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kMenuTailHandlerOffset    = 0x00u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kMenuTailSubMenuOffset    = 0x04u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kMenuTailPopupMenuOffset  = 0x08u;
EDK_FORM_INLINE_CONSTEXPR std::size_t kMenuTailReservedOffset   = 0x0Cu;
EDK_FORM_INLINE_CONSTEXPR std::size_t kMenuTailReservedSize     = 8u;
// 在 CIDManger 连续存储区中，每条记录数据前还有 4 字节 int 长度头，
// 因此从本条菜单 Tail() 跳到下一条菜单记录数据起点需要前进 kMenuTailSize + 4（0x18 字节）。
EDK_FORM_INLINE_CONSTEXPR std::size_t kMenuPackedStrideAfterTail = kMenuTailSize + sizeof(std::uint32_t);

// ============================================================================
// 5. 小端读写辅助与零拷贝有界扫描器
// ============================================================================
namespace detail {

inline std::uint32_t ReadU32(const std::uint8_t* p) noexcept {
    std::uint32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

inline void WriteU32(std::uint8_t* p, std::uint32_t v) noexcept {
    std::memcpy(p, &v, sizeof(v));
}

// 从 pos 起查找 NUL 终止符，并输出串长 strLen 与越过 NUL 的下一偏移 nextPos。
inline bool ScanCString(const std::uint8_t* data, std::size_t size,
                        std::size_t pos, std::size_t& strLen, std::size_t& nextPos) noexcept {
    if (pos >= size)
        return false;
    std::size_t cur = pos;
    while (cur < size && data[cur] != 0u)
        ++cur;
    if (cur >= size)
        return false;
    strLen = cur - pos;
    nextPos = cur + 1u;
    return true;
}

} // namespace detail

struct UnitRecordSpans {
    std::size_t nameOffset = 0;
    std::size_t nameLength = 0;
    std::size_t remarkOffset = 0;
    std::size_t remarkLength = 0;
    std::size_t bodyOffset = 0;       // runtimeWindowSlot 起点
    std::uint32_t childCount = 0;
    std::size_t cursorLenOffset = 0;
    std::uint32_t cursorBytes = 0;
    std::size_t tagOffset = 0;
    std::size_t tagLength = 0;
    std::size_t afterTagOffset = 0;   // reservedTagWord(+0), flags(+4), tabIndex(+8), eventCount(+12)
    std::uint32_t eventCount = 0;
    std::size_t tailOffset = 0;       // 20 字节保留尾起点
    std::size_t propertiesOffset = 0; // 支持库属性数据块起点
    std::size_t propertiesLength = 0;
};

EDK_FORM_NODISCARD inline bool ParseUnitRecordSpans(const std::uint8_t* data, std::size_t size,
                                                    UnitRecordSpans& out) noexcept {
    if (!data || size < kCommonHeaderSize)
        return false;
    out = UnitRecordSpans{};
    out.nameOffset = kNameOffset;
    if (!detail::ScanCString(data, size, out.nameOffset, out.nameLength, out.remarkOffset))
        return false;
    if (!detail::ScanCString(data, size, out.remarkOffset, out.remarkLength, out.bodyOffset))
        return false;
    if (size - out.bodyOffset < kUnitBodyChildIdsOffset)
        return false;

    out.childCount = detail::ReadU32(data + out.bodyOffset + kUnitBodyChildCountOffset);
    const std::size_t childListStart = out.bodyOffset + kUnitBodyChildIdsOffset;
    if (out.childCount > (size - childListStart) / 4u)
        return false;

    out.cursorLenOffset = childListStart + static_cast<std::size_t>(out.childCount) * 4u;
    if (size - out.cursorLenOffset < 4u)
        return false;
    out.cursorBytes = detail::ReadU32(data + out.cursorLenOffset);
    const std::size_t cursorDataStart = out.cursorLenOffset + 4u;
    if (out.cursorBytes > size - cursorDataStart)
        return false;

    out.tagOffset = cursorDataStart + out.cursorBytes;
    if (!detail::ScanCString(data, size, out.tagOffset, out.tagLength, out.afterTagOffset))
        return false;
    if (size - out.afterTagOffset < kUnitAfterTagEventsOffset)
        return false;

    out.eventCount = detail::ReadU32(data + out.afterTagOffset + kUnitAfterTagEventCountOffset);
    const std::size_t eventsStart = out.afterTagOffset + kUnitAfterTagEventsOffset;
    if (out.eventCount > (size - eventsStart) / 8u)
        return false;

    out.tailOffset = eventsStart + static_cast<std::size_t>(out.eventCount) * 8u;
    if (size - out.tailOffset < kUnitReservedTailSize)
        return false;

    out.propertiesOffset = out.tailOffset + kUnitReservedTailSize;
    out.propertiesLength = size - out.propertiesOffset;
    return true;
}

struct MenuRecordSpans {
    std::size_t nameOffset = 0;
    std::size_t nameLength = 0;
    std::size_t remarkOffset = 0;
    std::size_t remarkLength = 0;
    std::size_t bodyOffset = 0;    // hotKey(+0), level(+4), flags(+8), caption(+12)
    std::size_t captionOffset = 0;
    std::size_t captionLength = 0;
    std::size_t tailOffset = 0;    // clickEventHandler(+0), subMenu(+4), popupMenu(+8), reserved[8](+12)
    std::size_t tailLength = 0;    // 标准记录恒为 20 字节
};

EDK_FORM_NODISCARD inline bool ParseMenuRecordSpans(const std::uint8_t* data, std::size_t size,
                                                    MenuRecordSpans& out) noexcept {
    if (!data || size < kCommonHeaderSize)
        return false;
    out = MenuRecordSpans{};
    out.nameOffset = kNameOffset;
    if (!detail::ScanCString(data, size, out.nameOffset, out.nameLength, out.remarkOffset))
        return false;
    if (!detail::ScanCString(data, size, out.remarkOffset, out.remarkLength, out.bodyOffset))
        return false;
    if (size - out.bodyOffset < kMenuBodyCaptionOffset)
        return false;
    out.captionOffset = out.bodyOffset + kMenuBodyCaptionOffset;
    if (!detail::ScanCString(data, size, out.captionOffset, out.captionLength, out.tailOffset))
        return false;
    out.tailLength = size - out.tailOffset;
    return out.tailLength >= 4u; // 至少包含 4 字节 clickEventHandler
}

// ============================================================================
// 6. 运行时原地可变视图（供运行时与窗体支持库无额外分配访问内存记录）
// ============================================================================
class UnitRecordMutView {
public:
    explicit UnitRecordMutView(std::uint8_t* data) noexcept : m_data(data) {}
    explicit operator bool() const noexcept { return m_data != nullptr; }

    std::uint8_t* Raw() const noexcept { return m_data; }
    std::uint32_t* DataTypePtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(m_data + kDataTypeOffset);
    }
    std::uint32_t* CloneSourceUnitIdPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(m_data + kCloneSourceUnitIdOffset);
    }
    char* Name() const noexcept {
        return reinterpret_cast<char*>(m_data + kNameOffset);
    }
    char* Remark() const noexcept {
        char* n = Name();
        return n + std::strlen(n) + 1u;
    }
    std::uint8_t* Body() const noexcept {
        char* r = Remark();
        return reinterpret_cast<std::uint8_t*>(r + std::strlen(r) + 1u);
    }
    std::uint32_t* WindowSlotPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(Body() + kUnitBodyWindowSlotOffset);
    }
    std::int32_t* LeftPtr() const noexcept {
        return reinterpret_cast<std::int32_t*>(Body() + kUnitBodyLeftOffset);
    }
    std::int32_t* TopPtr() const noexcept {
        return reinterpret_cast<std::int32_t*>(Body() + kUnitBodyTopOffset);
    }
    std::int32_t* WidthPtr() const noexcept {
        return reinterpret_cast<std::int32_t*>(Body() + kUnitBodyWidthOffset);
    }
    std::int32_t* HeightPtr() const noexcept {
        return reinterpret_cast<std::int32_t*>(Body() + kUnitBodyHeightOffset);
    }
    std::uint32_t* CursorSlotPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(Body() + kUnitBodyCursorSlotOffset);
    }
    std::uint32_t* ParentIdPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(Body() + kUnitBodyParentOffset);
    }
    std::uint32_t* ChildCountPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(Body() + kUnitBodyChildCountOffset);
    }
    std::uint32_t* ChildIdsPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(Body() + kUnitBodyChildIdsOffset);
    }
    std::uint32_t* CursorBytesPtr() const noexcept {
        return ChildIdsPtr() + *ChildCountPtr();
    }
    std::uint8_t* CursorData() const noexcept {
        return reinterpret_cast<std::uint8_t*>(CursorBytesPtr() + 1u);
    }
    char* Tag() const noexcept {
        std::uint32_t* lenPtr = CursorBytesPtr();
        return reinterpret_cast<char*>(reinterpret_cast<std::uint8_t*>(lenPtr + 1u) + *lenPtr);
    }
    std::uint8_t* AfterTag() const noexcept {
        char* t = Tag();
        return reinterpret_cast<std::uint8_t*>(t + std::strlen(t) + 1u);
    }
    std::uint32_t* FlagsPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(AfterTag() + kUnitAfterTagFlagsOffset);
    }
    std::int32_t* TabIndexPtr() const noexcept {
        return reinterpret_cast<std::int32_t*>(AfterTag() + kUnitAfterTagTabIndexOffset);
    }
    std::uint32_t* EventCountPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(AfterTag() + kUnitAfterTagEventCountOffset);
    }
    std::uint32_t* EventsPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(AfterTag() + kUnitAfterTagEventsOffset);
    }
    std::uint8_t* PropertiesPtr() const noexcept {
        std::uint32_t* cnt = EventCountPtr();
        return reinterpret_cast<std::uint8_t*>(cnt + 1u) + static_cast<std::size_t>(*cnt) * 8u + kUnitReservedTailSize;
    }

private:
    std::uint8_t* m_data;
};

class MenuRecordMutView {
public:
    explicit MenuRecordMutView(std::uint8_t* data) noexcept : m_data(data) {}
    explicit operator bool() const noexcept { return m_data != nullptr; }

    std::uint8_t* Raw() const noexcept { return m_data; }
    std::uint32_t* DataTypePtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(m_data + kDataTypeOffset);
    }
    std::uint32_t* CloneSourceUnitIdPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(m_data + kCloneSourceUnitIdOffset);
    }
    char* Name() const noexcept {
        return reinterpret_cast<char*>(m_data + kNameOffset);
    }
    char* Remark() const noexcept {
        char* n = Name();
        return n + std::strlen(n) + 1u;
    }
    std::uint8_t* Body() const noexcept {
        char* r = Remark();
        return reinterpret_cast<std::uint8_t*>(r + std::strlen(r) + 1u);
    }
    std::uint32_t* HotKeyPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(Body() + kMenuBodyHotKeyOffset);
    }
    std::int32_t* LevelPtr() const noexcept {
        return reinterpret_cast<std::int32_t*>(Body() + kMenuBodyLevelOffset);
    }
    std::uint32_t* FlagsPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(Body() + kMenuBodyFlagsOffset);
    }
    char* Caption() const noexcept {
        return reinterpret_cast<char*>(Body() + kMenuBodyCaptionOffset);
    }
    std::uint8_t* Tail() const noexcept {
        char* c = Caption();
        return reinterpret_cast<std::uint8_t*>(c + std::strlen(c) + 1u);
    }
    std::uint32_t* ClickEventHandlerPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(Tail() + kMenuTailHandlerOffset);
    }
    std::uint32_t* RuntimeSubMenuSlotPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(Tail() + kMenuTailSubMenuOffset);
    }
    std::uint32_t* RuntimePopupMenuSlotPtr() const noexcept {
        return reinterpret_cast<std::uint32_t*>(Tail() + kMenuTailPopupMenuOffset);
    }
    std::uint8_t* NextPackedRecord() const noexcept {
        return Tail() + kMenuPackedStrideAfterTail;
    }

private:
    std::uint8_t* m_data;
};

} // namespace form
} // namespace edk

#undef EDK_FORM_INLINE_CONSTEXPR
#undef EDK_FORM_NODISCARD
