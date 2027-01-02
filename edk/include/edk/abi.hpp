#pragma once

// 易语言支持库 C ABI 定义（与 x86/x64 原版 lib2.h 及 edk/rust/crates/edk-abi 逐字节对齐）。
// 内部辅助宏在文件末尾 #undef，不向外部暴露。

#include <cstddef>
#include <cstdint>
#include <type_traits>

#if (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L) || (!defined(_MSVC_LANG) && __cplusplus >= 201703L)
#define EDK_ABI_INLINE_CONSTEXPR inline constexpr
#define EDK_ABI_NODISCARD [[nodiscard]]
#else
#define EDK_ABI_INLINE_CONSTEXPR static constexpr
#define EDK_ABI_NODISCARD
#endif

#ifdef _WIN32
#define EDK_ABI_STDCALL __stdcall
#define EDK_ABI_CDECL   __cdecl
#else
#define EDK_ABI_STDCALL
#define EDK_ABI_CDECL
#endif

namespace edk {
namespace abi {

using data_type_t    = std::uint32_t;
using dword_t        = std::uint32_t;
using word_t         = std::uint16_t;
using byte_t         = std::uint8_t;
using bool_t         = std::int32_t;   // Win32 BOOL
using handle_t       = void*;          // 平台宽度不透明句柄（HWND / HMENU / HGLOBAL / HICON）
using hunit_t        = std::uintptr_t; // 组件句柄（x86=4B / x64=8B，承载 CWnd* / 对象指针）
using notify_ret_t   = std::uintptr_t; // 通知回调返回值（x86=4B / x64=8B，可安全返回指针或状态码）
using notify_param_t = std::uintptr_t; // 通知回调参数（x86=4B / x64=8B，可安全传递指针或句柄）

// 指针安全转为通知返回值 / 参数（x86=32位、x64=64位无截断）
template <typename T>
EDK_ABI_NODISCARD inline notify_ret_t NotifyPtr(const T* ptr) noexcept {
    return reinterpret_cast<notify_ret_t>(ptr);
}

// ============================================================================
// 1. 固定尺寸强类型枚举（enum class）
// ============================================================================

// 将任意 enum class 安全转为其固定底层整数类型
template <typename E>
EDK_ABI_NODISCARD constexpr typename std::underlying_type<E>::type Raw(E value) noexcept {
    return static_cast<typename std::underlying_type<E>::type>(value);
}

// 检查原始位掩码中是否包含指定 enum class 标志位（任一位命中即返回 true）
template <typename Bits, typename E>
EDK_ABI_NODISCARD constexpr bool HasFlag(Bits bits, E flag) noexcept {
    using U = typename std::underlying_type<E>::type;
    return (static_cast<U>(bits) & static_cast<U>(flag)) != static_cast<U>(0);
}

// 检查原始位掩码中是否同时包含指定掩码的全部位
template <typename Bits, typename E>
EDK_ABI_NODISCARD constexpr bool HasAllFlags(Bits bits, E mask) noexcept {
    using U = typename std::underlying_type<E>::type;
    return (static_cast<U>(bits) & static_cast<U>(mask)) == static_cast<U>(mask);
}

// 语言版本（LIB_INFO::m_nLanguage，4 字节）
enum class lang : std::int32_t {
    gbk      = 1,
    english  = 2,
    big5     = 3,
    sjis_jp  = 4,
    utf8     = 5,
    Gbk      = gbk,
    English  = english,
    Big5     = big5,
    ShiftJis = sjis_jp,
    Utf8     = utf8,
};
using LibLanguage = lang;

// 操作系统标志位（__OS_*，4 字节）
enum class OsFlag : std::uint32_t {
    None    = 0u,
    Windows = 0x80000000u,
    Linux   = 0x40000000u,
    Unix    = 0x20000000u,
    Android = 0x10000000u,
    All     = Windows | Linux | Unix | Android,
};

EDK_ABI_NODISCARD constexpr OsFlag operator|(OsFlag a, OsFlag b) noexcept {
    return static_cast<OsFlag>(Raw(a) | Raw(b));
}
EDK_ABI_NODISCARD constexpr OsFlag operator&(OsFlag a, OsFlag b) noexcept {
    return static_cast<OsFlag>(Raw(a) & Raw(b));
}

// 系统数据类型 ID（SDT_*，4 字节）
EDK_ABI_NODISCARD constexpr data_type_t make_sdt(byte_t lo, byte_t hi) noexcept {
    return (0x8000u << 16) | (static_cast<dword_t>(hi) << 8) | static_cast<dword_t>(lo);
}

enum class SystemDataType : std::uint32_t {
    Null         = 0u,
    None         = 0u,
    All          = make_sdt(0, 0),
    Byte         = make_sdt(1, 1),
    Short        = make_sdt(1, 2),
    Int          = make_sdt(1, 3),
    Int64        = make_sdt(1, 4),
    Float        = make_sdt(1, 5),
    Double       = make_sdt(1, 6),
    UInt32       = make_sdt(1, 7),  // 正整数型 (uint32)
    UInt64       = make_sdt(1, 8),  // 长正整数型 (uint64)
    UInt16       = make_sdt(1, 9),  // 短正整数型 (uint16)
    PlatformInt  = make_sdt(1, 10), // 平台整数型 (intptr)
    PlatformUInt = make_sdt(1, 11), // 平台正整数型 (uintptr)
    Bool         = make_sdt(2, 0),
    DateTime     = make_sdt(3, 0),
    Text         = make_sdt(4, 0),
    Bin          = make_sdt(5, 0),
    SubPtr       = make_sdt(6, 0),
    Statement    = make_sdt(8, 0),
};

// 命令难度级别（LVL_*，2 字节）
enum class level : std::int16_t {
    simple    = 1,
    secondary = 2,
    high      = 3,
};
using CommandLevel = level;

// 参数状态标志（ARG_INFO::m_dwState / AS_*，4 字节）
enum class ArgState : std::uint32_t {
    None              = 0u,
    HasDefaultValue   = 1u << 0,
    DefaultValueEmpty = 1u << 1,
    ReceiveVar        = 1u << 2,
    ReceiveVarArray   = 1u << 3,
    ReceiveVarOrArray = 1u << 4,
    ReceiveArrayData  = 1u << 5,
    ReceiveAllType    = 1u << 6,
    ReceiveVarOrOther = 1u << 9,
    ReceiveStructDesc = 1u << 10, // AS_RECEIVE_STRUCT_DESC：编译器传入 edk::reflect::struct_arg*（含 ReflectStructDesc 与结构体/数组指针）
};

EDK_ABI_NODISCARD constexpr ArgState operator|(ArgState a, ArgState b) noexcept {
    return static_cast<ArgState>(Raw(a) | Raw(b));
}
EDK_ABI_NODISCARD constexpr ArgState operator&(ArgState a, ArgState b) noexcept {
    return static_cast<ArgState>(Raw(a) & Raw(b));
}

// 命令状态标志（CMD_INFO::m_wState / CT_*，2 字节）
enum class CommandState : std::uint16_t {
    None              = 0u,
    Hidden            = 1u << 2,
    Error             = 1u << 3,
    DisabledInRelease = 1u << 4,
    AllowAppendNewArg = 1u << 5,
    ReturnArray       = 1u << 6,
    ObjectCopy        = 1u << 7,
    ObjectFree        = 1u << 8,
    ObjectConstruct   = 1u << 9,
    Async             = 1u << 10, // 异步命令：返回异步任务句柄（i64），编译器按 m_dtRetValType 自动挂起/汇合
    Fallible          = 1u << 11, // 可错误命令：支持通过 AsyncVTable 传回错误信息，编译器强制 .尝试 或 @可错误 处理
};

EDK_ABI_NODISCARD constexpr CommandState operator|(CommandState a, CommandState b) noexcept {
    return static_cast<CommandState>(Raw(a) | Raw(b));
}
EDK_ABI_NODISCARD constexpr CommandState operator&(CommandState a, CommandState b) noexcept {
    return static_cast<CommandState>(Raw(a) & Raw(b));
}

// 数据类型状态标志（LIB_DATA_TYPE_INFO::m_dwState / LDT_*，4 字节）
enum class DataTypeState : std::uint32_t {
    None              = 0u,
    Hidden            = 1u << 0,  // LDT_IS_HIDED
    Error             = 1u << 1,  // LDT_IS_ERROR
    ExternalEvent     = 1u << 3,  // 组件箱分组：外部事件组件（原版 0x514F99）
    MsgFilterControl  = 1u << 5,  // LDT_MSG_FILTER_CONTROL
    WindowUnit        = 1u << 6,  // LDT_WIN_UNIT
    Container         = 1u << 7,  // LDT_IS_CONTAINER
    TabUnit           = 1u << 8,  // LDT_IS_TAB_UNIT
    ForceTabStop      = 1u << 13, // e.exe 0x4F6F93：强制显示停留焦点/顺序行
    FunctionProvider  = 1u << 15, // LDT_IS_FUNCTION_PROVIDER
    CannotGetFocus    = 1u << 16, // LDT_CANNOT_GET_FOCUS
    DefaultNoTabStop  = 1u << 17, // LDT_DEFAULT_NO_TABSTOP
    ExternalComponent    = 1u << 21, // 组件箱分组：外部组件（原版 0x514F99）
    Enum                 = 1u << 22, // LDT_ENUM
    NoElementTable       = 1u << 23, // e.exe 0x462DD0：无成员表标志
    HasPropertyConverter = 1u << 25, // 模块导入时需调用 NotifyLib::ConvertUnitProperty
    // 注：1u << 26 (0x04000000) 已被原版 krnln（标签/图片框/外形框/进度条/分组框等）占用
    UniversalUnit        = 1u << 27, // 全平台声明式界面组件（JSON + CSS + AlGUI 反射协议，独立于 WindowUnit）
};

EDK_ABI_NODISCARD constexpr DataTypeState operator|(DataTypeState a, DataTypeState b) noexcept {
    return static_cast<DataTypeState>(Raw(a) | Raw(b));
}
EDK_ABI_NODISCARD constexpr DataTypeState operator&(DataTypeState a, DataTypeState b) noexcept {
    return static_cast<DataTypeState>(Raw(a) & Raw(b));
}

// 数据类型成员状态标志（LIB_DATA_TYPE_ELEMENT::m_dwState / LES_*，4 字节）
enum class ElementState : std::uint32_t {
    None            = 0u,
    HasDefaultValue = 1u << 0, // LES_HAS_DEFAULT_VALUE
    Hidden          = 1u << 1, // LES_HIDED
};

EDK_ABI_NODISCARD constexpr ElementState operator|(ElementState a, ElementState b) noexcept {
    return static_cast<ElementState>(Raw(a) | Raw(b));
}

// 库常量类型（LIB_CONST_INFO::m_shtType / CT_*，2 字节）
enum class ConstType : std::int16_t {
    Null = 0,
    Num  = 1,
    Bool = 2,
    Text = 3,
};

// 支持库状态标志（LIB_INFO::m_dwState / LBS_*，4 字节）
enum class LibState : std::uint32_t {
    None             = 0u,
    FuncNoRunCode    = 1u << 2,
    NoEditInfo       = 1u << 3,
    IsDbLib          = 1u << 5,
    HasSuperTemplate = 1u << 6,
    LibInfo2         = 1u << 7,
    IdePlugin        = 1u << 8,
};

EDK_ABI_NODISCARD constexpr LibState operator|(LibState a, LibState b) noexcept {
    return static_cast<LibState>(Raw(a) | Raw(b));
}

// 组件接口编号（PFN_GET_INTERFACE 参数 / ITF_*，4 字节）
enum class InterfaceId : std::int32_t {
    CreateUnit            = 1,  // ITF_CREATE_UNIT
    PropertyUpdateUi      = 2,  // ITF_PROPERTY_UPDATE_UI
    DlgInitCustomizeData  = 3,  // ITF_DLG_INIT_CUSTOMIZE_DATA
    NotifyPropertyChanged = 4,  // ITF_NOTIFY_PROPERTY_CHANGED
    GetAllPropertyData    = 5,  // ITF_GET_ALL_PROPERTY_DATA
    GetPropertyData       = 6,  // ITF_GET_PROPERTY_DATA
    GetIconPropertyData   = 7,  // ITF_GET_ICON_PROPERTY_DATA
    IsNeedThisKey         = 8,  // ITF_IS_NEED_THIS_KEY
    LangCnv               = 9,  // ITF_LANG_CNV
    MsgFilter             = 11, // ITF_MSG_FILTER
    GetNotifyReceiver     = 12, // ITF_GET_NOTIFY_RECEIVER
};

// 组件属性类型（UNIT_PROPERTY::m_shtType / UD_BEGIN..UD_END = 1000..1024，2 字节）
enum class PropertyKind : std::int16_t {
    PickSpecInt  = 1000, // UD_PICK_SPEC_INT
    Int          = 1001, // UD_INT
    Double       = 1002, // UD_DOUBLE
    Bool         = 1003, // UD_BOOL
    DateTime     = 1004, // UD_DATE_TIME
    Text         = 1005, // UD_TEXT
    PickInt      = 1006, // UD_PICK_INT
    PickText     = 1007, // UD_PICK_TEXT
    EditPickText = 1008, // UD_EDIT_PICK_TEXT
    Pic          = 1009, // UD_PIC
    Icon         = 1010, // UD_ICON
    Cursor       = 1011, // UD_CURSOR
    Music        = 1012, // UD_MUSIC
    Font         = 1013, // UD_FONT
    Color        = 1014, // UD_COLOR
    ColorTrans   = 1015, // UD_COLOR_TRANS
    FileName     = 1016, // UD_FILE_NAME
    ColorBack    = 1017, // UD_COLOR_BACK
    DataSource   = 1018, // 数据源名
    DataProvider = 1019, // 数据提供者名
    DataColumn   = 1020, // 数据列名
    QueryText    = 1021, // ODBC 连接文本
    QuerySql     = 1022, // ODBC 查询 SQL
    ImageList    = 1023, // UD_IMAGE_LIST
    Customize    = 1024, // UD_CUSTOMIZE（使用对话框设置的定制数据）
};

// 组件属性状态标志（UNIT_PROPERTY::m_wState / UW_*，2 字节）
enum class PropertyState : std::uint16_t {
    None       = 0u,
    HasIndent  = 1u << 0, // UW_HAS_INDENT
    GroupLine  = 1u << 1, // UW_GROUP_LINE
    ReadOnly   = 1u << 2, // UW_ONLY_READ
    CannotInit = 1u << 3, // UW_CANNOT_INIT
    Hidden        = 1u << 4,  // UW_IS_HIDED
    OsWindows     = 0x8000u,  // _PROP_OS(__OS_WIN)
    FixedSlotMask = 0xE000u,  // 宿主 8 个固定槽位（左边..鼠标指针）标记掩码
};

EDK_ABI_NODISCARD constexpr PropertyState operator|(PropertyState a, PropertyState b) noexcept {
    return static_cast<PropertyState>(Raw(a) | Raw(b));
}
EDK_ABI_NODISCARD constexpr PropertyState operator&(PropertyState a, PropertyState b) noexcept {
    return static_cast<PropertyState>(Raw(a) & Raw(b));
}

// 事件状态标志（EVENT_INFO(2)::m_dwState / EV_*，4 字节）
enum class EventState : std::uint32_t {
    None       = 0u,
    Hidden     = 1u << 0,   // EV_IS_HIDED
    KeyEvent   = 1u << 2,   // EV_IS_KEY_EVENT
    ReturnInt  = 1u << 3,   // EV_RETURN_INT（v1）
    ReturnBool = 1u << 4,   // EV_RETURN_BOOL（v1）
    OsWindows  = 0x40000000u, // _EVENT_OS(__OS_WIN)
    Version2   = 1u << 31,  // EV_IS_VER2
};

EDK_ABI_NODISCARD constexpr EventState operator|(EventState a, EventState b) noexcept {
    return static_cast<EventState>(Raw(a) | Raw(b));
}
EDK_ABI_NODISCARD constexpr EventState operator&(EventState a, EventState b) noexcept {
    return static_cast<EventState>(Raw(a) & Raw(b));
}

// 事件参数状态标志（EVENT_ARG_INFO(2)::m_dwState / EAS_*，4 字节）
enum class EventArgState : std::uint32_t {
    None  = 0u,
    Bool  = 1u << 0, // EAS_IS_BOOL_ARG
    ByRef = 1u << 1, // EAS_BY_REF
};

EDK_ABI_NODISCARD constexpr EventArgState operator|(EventArgState a, EventArgState b) noexcept {
    return static_cast<EventArgState>(Raw(a) | Raw(b));
}
EDK_ABI_NODISCARD constexpr EventArgState operator&(EventArgState a, EventArgState b) noexcept {
    return static_cast<EventArgState>(Raw(a) & Raw(b));
}

// 语言文本转换回调标志（PFN_CNV::dwState / CNV_*，4 字节）
enum class LangCnvFlag : std::uint32_t {
    None     = 0u,
    FontName = 1u << 0, // CNV_FONTNAME
};

// 数据类型大类（GetDataTypeType 返回值 / DTT_*，4 字节）
enum class DataTypeKind : std::int32_t {
    Null    = 0, // DTT_IS_NULL_DATA_TYPE
    System  = 1, // DTT_IS_SYS_DATA_TYPE
    User    = 2, // DTT_IS_USER_DATA_TYPE
    Library = 3, // DTT_IS_LIB_DATA_TYPE
};

EDK_ABI_NODISCARD constexpr DataTypeKind GetDataTypeKind(data_type_t dt) noexcept {
    if (dt == 0u)
        return DataTypeKind::Null;
    const dword_t hi = dt & 0xC0000000u;
    if (hi == 0x80000000u)
        return DataTypeKind::System;
    if (hi == 0x40000000u)
        return DataTypeKind::User;
    return DataTypeKind::Library;
}

// 系统 → 支持库通知码（NL_*，4 字节）
enum class NotifyLib : std::int32_t {
    SysNotifyFunction           = 1,    // NL_SYS_NOTIFY_FUNCTION
    FreeLibData                 = 6,    // NL_FREE_LIB_DATA
    GetComInterfaceIid          = 8,    // NL_GET_COM_INTERFACE_IID
    ConvertUnitProperty         = 9,    // 模块导入组件属性 ID 重定位（原版未公开通知 9）
    GetCmdFuncNames             = 14,   // NL_GET_CMD_FUNC_NAMES
    GetNotifyLibFuncName        = 15,   // NL_GET_NOTIFY_LIB_FUNC_NAME
    GetDependentLibs            = 16,   // NL_GET_DEPENDENT_LIBS
    UnloadFromIde               = 17,   // NL_UNLOAD_FROM_IDE
    IdeReady                    = 18,   // NL_IDE_READY
    RightPopupMenuShow          = 19,   // NL_RIGHT_POPUP_MENU_SHOW
    AddNewElement               = 20,   // NL_ADD_NEW_ELEMENT
    // 核心库 m_pfnNotify 直接承接的宿主窗口与图像服务通知（与 NotifySys::Nas* 同号）
    NasGetHbitmap               = 1003,
    NasCreateCwndObjectFromHwnd = 1007,
    NasDeleteCwndObject         = 1008,
    NasDetachCwndObject         = 1009,
    NasGetHwndOfCwndObject      = 1010,
    NasAttachCwndObject         = 1011,
    // EDK 跨平台图像服务扩展通知码（预留区间 1030..1034）
    NasGetPicDataType           = 1030, // p1=const uint8_t* data, p2=bytes -> Format (0..8)
    NasDecodeImageRgba          = 1031, // p1=const image_decode_request*, p2=decoded_image_rgba* -> 1/0
    NasFreeDecodedImage         = 1032, // p1=decoded_image_rgba*, p2=0 -> 1/0
    // EDK 跨平台标准 JSON/字典服务扩展通知码（预留区间 1035..1039）
    NasGetJsonVTable            = 1035, // p1=0, p2=0 -> const json_vtable*
    // EDK 跨平台扩展属性 Schema 查询通知码（预留区间 1040..1044）
    NasGetAttrSchema            = 1040, // p1=0, p2=0 -> const edk::attrs::attr_schema_table*
    // EDK 跨平台异步协程运行时服务通知码（预留区间 1045..1049）
    NasGetAsyncVTable           = 1045, // p1=0, p2=0 -> const async_vtable*
    NasGetGuiVTable             = 1050, // p1=0, p2=0 -> const edk::gui::Table*
    RegisterUniversalWidgets    = 1051, // p1=const alg_plugin_host_ctx*, p2=0 -> 已注册自定义全平台控件数量
    // EDK 跨平台扩展目标平台声明表通知码（预留区间 1055..1059）
    NasGetPlatformTable         = 1055, // p1=0, p2=0 -> const edk::platform::platform_support_table*
    // ERT 命名服务注册广播通知码（1056）
    RegisterServices            = 1056, // p1=const lib_info* const* libraries, p2=count -> 已注册服务数
};

// 通知返回值（NR_*，平台指针宽度：x86=4B / x64=8B）
enum class NotifyResult : notify_ret_t {
    Ok        = 0u,
    Err       = ~notify_ret_t{0}, // x86=0xFFFFFFFF(-1)，x64=0xFFFFFFFFFFFFFFFF(-1)
    DelayFree = 2015u,
};

// 易语言程序运行形态（PT_*，4 字节）
enum class ProgramType : std::int32_t {
    EditVer       = 1, // PT_EDIT_VER
    DebugRunVer   = 2, // PT_DEBUG_RUN_VER
    ReleaseRunVer = 3, // PT_RELEASE_RUN_VER
};

// 支持库 → 系统通知码（NES_* / NAS_* / NRS_*，4 字节）
enum class NotifySys : std::int32_t {
    // NES_*（仅编辑环境处理）
    NesGetMainHwnd              = 1,
    NesRunFunc                  = 2,
    NesPickImageIndexDlg        = 7,
    // NAS_*（编辑环境与运行环境均处理）
    NasGetAppIcon               = 1000,
    NasGetFormObjectMap         = 1001, // NAS_GET_ID_DWORD_MANGER_PTR
    NasGetLibDataTypeInfo       = 1002,
    NasGetHbitmap               = 1003,
    NasGetLangId                = 1004,
    NasGetVer                   = 1005,
    NasGetPath                  = 1006,
    NasCreateCwndObjectFromHwnd = 1007,
    NasDeleteCwndObject         = 1008,
    NasDetachCwndObject         = 1009,
    NasGetHwndOfCwndObject      = 1010,
    NasAttachCwndObject         = 1011,
    NasRegisterIdleCallback     = 1012,
    NasUnregisterIdleCallback   = 1013,
    NasIsEwin                   = 1014,
    // EDK 跨平台图像服务扩展通知码（与 NotifyLib::Nas* 同号，预留区间 1030..1034）
    NasGetPicDataType           = 1030, // p1=const uint8_t* data, p2=bytes -> Format (0..8)
    NasDecodeImageRgba          = 1031, // p1=const image_decode_request*, p2=decoded_image_rgba* -> 1/0
    NasFreeDecodedImage         = 1032, // p1=decoded_image_rgba*, p2=0 -> 1/0
    // EDK 跨平台标准 JSON/字典服务扩展通知码（与 NotifyLib::Nas* 同号，预留区间 1035..1039）
    NasGetJsonVTable            = 1035, // p1=0, p2=0 -> const json_vtable*
    // EDK 跨平台扩展属性 Schema 查询通知码（与 NotifyLib::Nas* 同号，预留区间 1040..1044）
    NasGetAttrSchema            = 1040, // p1=0, p2=0 -> const edk::attrs::attr_schema_table*
    // EDK 跨平台异步协程运行时服务通知码（与 NotifyLib::Nas* 同号，预留区间 1045..1049）
    NasGetAsyncVTable           = 1045, // p1=0, p2=0 -> const async_vtable*
    NasGetGuiVTable              = 1050, // p1=0, p2=0 -> const edk::gui::Table*
    NasBroadcastUniversalWidgets = 1051, // p1=const alg_plugin_host_ctx*, p2=0 -> 向所有已载入支持库广播 RegisterUniversalWidgets，返回注册总数
    NasRegisterUiTimerHost       = 1052, // p1=const ui_timer_host_vtable* (0 注销), p2=0 -> 1=成功
    // EDK 跨平台扩展目标平台声明表通知码（与 NotifyLib::Nas* 同号，预留区间 1055..1059）
    NasGetPlatformTable          = 1055, // p1=0, p2=0 -> const edk::platform::platform_support_table*
    // ERT 命名服务注册表通知码（预留区间 1056..1058）
    NasRegisterService           = 1056, // p1=const edk::services::ServiceDesc*, p2=0 -> 1=成功, 0=失败
    NasUnregisterService         = 1057, // p1=const char* name_utf8, p2=0 -> 1=成功, 0=失败
    NasQueryService              = 1058, // p1=edk::services::ServiceQuery*, p2=0 -> const void* vtable
    // NRS_*（运行环境处理）
    NrsUnitDestroied            = 2000,
    NrsConvertNumToInt          = 2001,
    NrsGetCmdLineStr            = 2002,
    NrsGetExePathStr            = 2003,
    NrsGetExeName               = 2004,
    NrsLoadWinform              = 2005,
    NrsGetUnitPtr               = 2006,
    NrsGetAndCheckUnitPtr       = 2007,
    NrsEventNotify              = 2008,
    NrsDoEventsDisableEvent     = 2009,
    NrsDoEventsEnableEvent      = 2010,
    NrsGetFileOpenMode          = 2011,
    NrsRegisterOpenFile         = 2012,
    NrsUnregisterOpenFile       = 2013,
    NrsCloseAllFile             = 2014,
    NrsPlayMusic                = 2015,
    NrsStopPlay                 = 2016,
    NrsGetEventSourceId         = 2017,
    NrsDoEvents                 = 2018,
    NrsRegisterBackpicCache     = 2019,
    NrsFreeBackpicCache         = 2020,
    NrsIsBackpicCache           = 2021,
    NrsGetUnitDataType          = 2022,
    NrsFreeAry                  = 2023,
    NrsMalloc                   = 2024,
    NrsMfree                    = 2025,
    NrsMrealloc                 = 2026,
    NrsRuntimeErr               = 2027,
    NrsExitProgram              = 2028,
    NrsGetDataTypeKind          = 2029,
    NrsGetPrgType               = 2030,
    NrsEventNotify2             = 2031,
    NrsGetWinformCount          = 2032,
    NrsGetWinformHwnd           = 2033,
    NrsGetBitmapData            = 2034,
    NrsFreeComObject            = 2035,
    NrsGetComInterfaceIid       = 2036,
    NrsSetMenuChanged           = 2037,
    NrsGetMenuItemInfo          = 2038,
    NrsChkTabVisible            = 2039,
    NrsRefreshMenu              = 2040,
};

// 组件附加通知码（PFN_ON_NOTIFY_UNIT / NU_*，4 字节）
enum class NotifyUnit : std::int32_t {
    GetCreateSizeInDesigner = 0, // NU_GET_CREATE_SIZE_IN_DESIGNER
};

// NAS_GET_PATH 路径种类（dwParam1，平台字长）
enum class NasPathKind : notify_param_t {
    SystemDir   = 1u,
    SampleDir   = 1001u,
    ToolsDir    = 1002u,
    HelpDir     = 1003u,
    ModuleDir   = 1004u,
    LibDir      = 1005u,
    SetupDir    = 1006u,
    UserExeDir  = 2001u,
    UserExeName = 2002u,
};

// NL_ADD_NEW_ELEMENT 成员种类（4 字节）
enum class AddNewElementType : std::int32_t {
    NewVar      = 0, // NAN_NEW_VAR
    NewSub      = 1, // NAN_NEW_SUB
    NewConstRes = 2, // NAN_NEW_CONST_RES
};

// NL_ADD_NEW_ELEMENT 变量作用域（4 字节）
enum class NewVarExtentType : std::int32_t {
    GlobalVar = 0, // NVET_GLOBAL_VAR
    ModVar    = 1, // NVET_MOD_VAR
    LocalVar  = 2, // NVET_LOCAL_VAR
};

// 第二类事件参数值标志（EVENT_ARG_VALUE::m_dwState / EAV_*，4 字节）
enum class EventArgValueFlag : std::uint32_t {
    None      = 0u,
    IsPointer = 1u << 0, // EAV_IS_POINTER
    IsWinUnit = 1u << 1, // EAV_IS_WINUNIT
};

// ============================================================================
// 2. 常量与属性类型映射（由上述 enum class 派生）
// ============================================================================

EDK_ABI_INLINE_CONSTEXPR dword_t legacy_lib_format_ver = 20000101u;
EDK_ABI_INLINE_CONSTEXPR dword_t lib_format_ver        = 20260101u;
EDK_ABI_INLINE_CONSTEXPR std::int32_t kOpenEasySystemMajorVer = 6;
EDK_ABI_INLINE_CONSTEXPR std::int32_t kOpenEasySystemMinorVer = 0;

EDK_ABI_NODISCARD constexpr bool is_legacy_lib_format_ver(dword_t ver) noexcept {
    return ver != 0u && ver <= legacy_lib_format_ver;
}

EDK_ABI_NODISCARD constexpr bool is_supported_lib_format_ver(dword_t ver) noexcept {
    return ver == legacy_lib_format_ver || ver == lib_format_ver;
}
EDK_ABI_INLINE_CONSTEXPR char kFuncNameGetLibInfo[]  = "GetNewInf";
// 历史核心库 GUID，仅原版工具链与旧工程转换器使用。
EDK_ABI_INLINE_CONSTEXPR char kCoreLibraryGuid[]     = "d09f2340818511d396f6aaf844c7e325";
EDK_ABI_INLINE_CONSTEXPR char kErtLibraryGuid[]      = "87258059a3ac402492c639ed2c6c1fa3";
EDK_ABI_INLINE_CONSTEXPR char kWin32LibraryGuid[]    = "207b557719734aceb6554da832b44d7e";
EDK_ABI_INLINE_CONSTEXPR char kAlGuiLibraryGuid[]    = "3b5158792b1848d5ac8e6c358753ddd6";
EDK_ABI_INLINE_CONSTEXPR std::int32_t kHostDesignPropertyCount = 8;
EDK_ABI_INLINE_CONSTEXPR data_type_t kDataTypeSystemMask = 0x80000000u;
EDK_ABI_INLINE_CONSTEXPR data_type_t kFontDataType   = (1u << 16) | 4u;  // 核心库 DTP_FONT (0x00010004)
EDK_ABI_INLINE_CONSTEXPR data_type_t kJsonDataType      = (1u << 16) | 52u; // 核心库标准 JSON/字典 (0x00010034, type_id = 51)
EDK_ABI_INLINE_CONSTEXPR data_type_t kErrorInfoDataType = (1u << 16) | 53u; // 核心库标准 错误信息 (0x00010035, type_id = 52)
EDK_ABI_INLINE_CONSTEXPR data_type_t kTimerDataType     = (1u << 16) | 54u; // 核心库标准跨平台 定时器 (0x00010036, type_id = 53)
EDK_ABI_INLINE_CONSTEXPR std::int32_t kLibBitmapCx   = 16;
EDK_ABI_INLINE_CONSTEXPR std::int32_t kLibBitmapCy   = 13;

EDK_ABI_INLINE_CONSTEXPR dword_t os_win   = Raw(OsFlag::Windows);
EDK_ABI_INLINE_CONSTEXPR dword_t os_linux = Raw(OsFlag::Linux);
EDK_ABI_INLINE_CONSTEXPR dword_t os_unix  = Raw(OsFlag::Unix);
EDK_ABI_INLINE_CONSTEXPR dword_t os_android = Raw(OsFlag::Android);
EDK_ABI_INLINE_CONSTEXPR dword_t os_all   = Raw(OsFlag::All);

// 各目标平台独立，支持库在元数据中显式声明支持的 OS。
EDK_ABI_NODISCARD constexpr dword_t target_os_bits(OsFlag target) noexcept {
    return Raw(target);
}

EDK_ABI_NODISCARD constexpr word_t  cmd_os(dword_t os) noexcept   { return static_cast<word_t>(os >> 16); }
EDK_ABI_NODISCARD constexpr CommandState cmd_os(OsFlag os) noexcept { return static_cast<CommandState>(cmd_os(Raw(os))); }
EDK_ABI_NODISCARD constexpr word_t  prop_os(dword_t os) noexcept  { return static_cast<word_t>(os >> 16); }
EDK_ABI_NODISCARD constexpr PropertyState prop_os(OsFlag os) noexcept { return static_cast<PropertyState>(prop_os(Raw(os))); }
EDK_ABI_NODISCARD constexpr dword_t event_os(dword_t os) noexcept { return os >> 1; }
EDK_ABI_NODISCARD constexpr EventState event_os(OsFlag os) noexcept { return static_cast<EventState>(event_os(Raw(os))); }
EDK_ABI_NODISCARD constexpr dword_t dt_os(dword_t os) noexcept    { return os; }
EDK_ABI_NODISCARD constexpr DataTypeState dt_os(OsFlag os) noexcept { return static_cast<DataTypeState>(dt_os(Raw(os))); }
EDK_ABI_NODISCARD constexpr dword_t lib_os(dword_t os) noexcept   { return os; }
EDK_ABI_NODISCARD constexpr LibState lib_os(OsFlag os) noexcept   { return static_cast<LibState>(lib_os(Raw(os))); }

EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_null      = Raw(SystemDataType::Null);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_all       = Raw(SystemDataType::All);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_byte      = Raw(SystemDataType::Byte);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_short     = Raw(SystemDataType::Short);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_int       = Raw(SystemDataType::Int);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_int64     = Raw(SystemDataType::Int64);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_float     = Raw(SystemDataType::Float);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_double    = Raw(SystemDataType::Double);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_uint32    = Raw(SystemDataType::UInt32);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_uint64    = Raw(SystemDataType::UInt64);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_uint16    = Raw(SystemDataType::UInt16);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_int_ptr   = Raw(SystemDataType::PlatformInt);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_ptr       = Raw(SystemDataType::PlatformUInt);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_bool      = Raw(SystemDataType::Bool);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_date_time = Raw(SystemDataType::DateTime);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_text      = Raw(SystemDataType::Text);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_bin       = Raw(SystemDataType::Bin);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_sub_ptr   = Raw(SystemDataType::SubPtr);
EDK_ABI_INLINE_CONSTEXPR data_type_t sdt_statement = Raw(SystemDataType::Statement);

EDK_ABI_INLINE_CONSTEXPR data_type_t dt_is_ary     = 0x20000000u;
EDK_ABI_INLINE_CONSTEXPR data_type_t dt_is_var     = 0x20000000u;

EDK_ABI_NODISCARD constexpr data_type_t local_type(std::uint16_t zero_based_index) noexcept {
    return static_cast<data_type_t>(zero_based_index + 1u);
}

EDK_ABI_INLINE_CONSTEXPR dword_t as_none                   = Raw(ArgState::None);
EDK_ABI_INLINE_CONSTEXPR dword_t as_has_default_value      = Raw(ArgState::HasDefaultValue);
EDK_ABI_INLINE_CONSTEXPR dword_t as_default_value_is_empty = Raw(ArgState::DefaultValueEmpty);
EDK_ABI_INLINE_CONSTEXPR dword_t as_receive_var            = Raw(ArgState::ReceiveVar);
EDK_ABI_INLINE_CONSTEXPR dword_t as_receive_var_array      = Raw(ArgState::ReceiveVarArray);
EDK_ABI_INLINE_CONSTEXPR dword_t as_receive_var_or_array   = Raw(ArgState::ReceiveVarOrArray);
EDK_ABI_INLINE_CONSTEXPR dword_t as_receive_array_data     = Raw(ArgState::ReceiveArrayData);
EDK_ABI_INLINE_CONSTEXPR dword_t as_receive_all_type_data  = Raw(ArgState::ReceiveAllType);
EDK_ABI_INLINE_CONSTEXPR dword_t as_receive_var_or_other   = Raw(ArgState::ReceiveVarOrOther);

EDK_ABI_INLINE_CONSTEXPR word_t ct_none                = Raw(CommandState::None);
EDK_ABI_INLINE_CONSTEXPR word_t ct_is_hided            = Raw(CommandState::Hidden);
EDK_ABI_INLINE_CONSTEXPR word_t ct_is_error            = Raw(CommandState::Error);
EDK_ABI_INLINE_CONSTEXPR word_t ct_disabled_in_release = Raw(CommandState::DisabledInRelease);
EDK_ABI_INLINE_CONSTEXPR word_t ct_allow_append_arg    = Raw(CommandState::AllowAppendNewArg);
EDK_ABI_INLINE_CONSTEXPR word_t ct_return_ary          = Raw(CommandState::ReturnArray);
EDK_ABI_INLINE_CONSTEXPR word_t ct_obj_copy            = Raw(CommandState::ObjectCopy);
EDK_ABI_INLINE_CONSTEXPR word_t ct_obj_free            = Raw(CommandState::ObjectFree);
EDK_ABI_INLINE_CONSTEXPR word_t ct_obj_construct       = Raw(CommandState::ObjectConstruct);

EDK_ABI_INLINE_CONSTEXPR dword_t ldt_none     = Raw(DataTypeState::None);
EDK_ABI_INLINE_CONSTEXPR dword_t ldt_is_hided = Raw(DataTypeState::Hidden);
EDK_ABI_INLINE_CONSTEXPR dword_t ldt_is_error = Raw(DataTypeState::Error);
EDK_ABI_INLINE_CONSTEXPR dword_t ldt_win_unit       = Raw(DataTypeState::WindowUnit);
EDK_ABI_INLINE_CONSTEXPR dword_t ldt_universal_unit = Raw(DataTypeState::UniversalUnit);
EDK_ABI_INLINE_CONSTEXPR dword_t ldt_enum           = Raw(DataTypeState::Enum);

EDK_ABI_INLINE_CONSTEXPR dword_t les_has_default = Raw(ElementState::HasDefaultValue);
EDK_ABI_INLINE_CONSTEXPR dword_t les_hided       = Raw(ElementState::Hidden);

EDK_ABI_INLINE_CONSTEXPR ConstType const_null = ConstType::Null;
EDK_ABI_INLINE_CONSTEXPR ConstType const_num  = ConstType::Num;
EDK_ABI_INLINE_CONSTEXPR ConstType const_bool = ConstType::Bool;
EDK_ABI_INLINE_CONSTEXPR ConstType const_text = ConstType::Text;

EDK_ABI_INLINE_CONSTEXPR dword_t lbs_none             = Raw(LibState::None);
EDK_ABI_INLINE_CONSTEXPR dword_t lbs_func_no_run_code = Raw(LibState::FuncNoRunCode);
EDK_ABI_INLINE_CONSTEXPR dword_t lbs_no_edit_info     = Raw(LibState::NoEditInfo);
EDK_ABI_INLINE_CONSTEXPR dword_t lbs_is_db_lib        = Raw(LibState::IsDbLib);
EDK_ABI_INLINE_CONSTEXPR dword_t lbs_lib_info2        = Raw(LibState::LibInfo2);
EDK_ABI_INLINE_CONSTEXPR dword_t lbs_ide_plugin       = Raw(LibState::IdePlugin);

EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_sys_notify_function      = NotifyLib::SysNotifyFunction;
EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_free_lib_data            = NotifyLib::FreeLibData;
EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_get_com_interface_iid    = NotifyLib::GetComInterfaceIid;
EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_convert_unit_property    = NotifyLib::ConvertUnitProperty;
EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_get_cmd_func_names       = NotifyLib::GetCmdFuncNames;
EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_get_notify_lib_func_name = NotifyLib::GetNotifyLibFuncName;
EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_get_dependent_libs       = NotifyLib::GetDependentLibs;
EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_unload_from_ide          = NotifyLib::UnloadFromIde;
EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_ide_ready                = NotifyLib::IdeReady;
EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_right_popup_menu_show    = NotifyLib::RightPopupMenuShow;
EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_add_new_element          = NotifyLib::AddNewElement;
EDK_ABI_INLINE_CONSTEXPR NotifyLib nl_get_json_vtable          = NotifyLib::NasGetJsonVTable;

EDK_ABI_INLINE_CONSTEXPR notify_ret_t nr_ok         = Raw(NotifyResult::Ok);
EDK_ABI_INLINE_CONSTEXPR notify_ret_t nr_err        = Raw(NotifyResult::Err);
EDK_ABI_INLINE_CONSTEXPR notify_ret_t nr_delay_free = Raw(NotifyResult::DelayFree);

EDK_ABI_INLINE_CONSTEXPR NotifySys nas_get_lang_id      = NotifySys::NasGetLangId;
EDK_ABI_INLINE_CONSTEXPR NotifySys nas_get_ver          = NotifySys::NasGetVer;
EDK_ABI_INLINE_CONSTEXPR NotifySys nas_get_path         = NotifySys::NasGetPath;
EDK_ABI_INLINE_CONSTEXPR NotifySys nas_get_json_vtable  = NotifySys::NasGetJsonVTable;
EDK_ABI_INLINE_CONSTEXPR NotifySys nrs_get_cmd_line_str = NotifySys::NrsGetCmdLineStr;
EDK_ABI_INLINE_CONSTEXPR NotifySys nrs_get_exe_path_str = NotifySys::NrsGetExePathStr;
EDK_ABI_INLINE_CONSTEXPR NotifySys nrs_get_exe_name     = NotifySys::NrsGetExeName;
EDK_ABI_INLINE_CONSTEXPR NotifySys nrs_do_events        = NotifySys::NrsDoEvents;
EDK_ABI_INLINE_CONSTEXPR NotifySys nrs_free_ary         = NotifySys::NrsFreeAry;
EDK_ABI_INLINE_CONSTEXPR NotifySys nrs_malloc           = NotifySys::NrsMalloc;
EDK_ABI_INLINE_CONSTEXPR NotifySys nrs_mfree            = NotifySys::NrsMfree;
EDK_ABI_INLINE_CONSTEXPR NotifySys nrs_mrealloc         = NotifySys::NrsMrealloc;
EDK_ABI_INLINE_CONSTEXPR NotifySys nrs_runtime_err      = NotifySys::NrsRuntimeErr;
EDK_ABI_INLINE_CONSTEXPR NotifySys nrs_exit_program     = NotifySys::NrsExitProgram;
EDK_ABI_INLINE_CONSTEXPR NotifySys nrs_get_prg_type     = NotifySys::NrsGetPrgType;

// 属性类型（UD_BEGIN..UD_END）到易语言数据类型 ID 的共享映射
EDK_ABI_NODISCARD constexpr data_type_t UnitPropertyDataType(PropertyKind kind) noexcept {
    if (Raw(kind) < Raw(PropertyKind::PickSpecInt) || Raw(kind) > Raw(PropertyKind::Customize))
        return sdt_null;
    switch (kind) {
    case PropertyKind::PickSpecInt:
    case PropertyKind::Int:
    case PropertyKind::PickInt:
    case PropertyKind::Color:
    case PropertyKind::ColorTrans:
    case PropertyKind::ColorBack:
        return sdt_int;
    case PropertyKind::Double:
        return sdt_double;
    case PropertyKind::Bool:
        return sdt_bool;
    case PropertyKind::DateTime:
        return sdt_date_time;
    case PropertyKind::Text:
    case PropertyKind::PickText:
    case PropertyKind::EditPickText:
    case PropertyKind::FileName:
    case PropertyKind::DataSource:
    case PropertyKind::DataProvider:
    case PropertyKind::DataColumn:
    case PropertyKind::QueryText:
    case PropertyKind::QuerySql:
        return sdt_text;
    case PropertyKind::Font:
        return kFontDataType;
    default:
        return sdt_bin;
    }
}

EDK_ABI_NODISCARD constexpr data_type_t UnitPropertyDataType(int kind) noexcept {
    if (kind < Raw(PropertyKind::PickSpecInt) || kind > Raw(PropertyKind::Customize))
        return sdt_null;
    return UnitPropertyDataType(static_cast<PropertyKind>(kind));
}

EDK_ABI_NODISCARD constexpr bool IsUnitTextProperty(PropertyKind kind) noexcept {
    return UnitPropertyDataType(kind) == sdt_text;
}

EDK_ABI_NODISCARD constexpr bool IsUnitTextProperty(int kind) noexcept {
    return UnitPropertyDataType(kind) == sdt_text;
}

EDK_ABI_NODISCARD constexpr bool IsUnitBinaryProperty(PropertyKind kind) noexcept {
    const data_type_t dt = UnitPropertyDataType(kind);
    return (dt == sdt_bin || dt == kFontDataType) && kind != PropertyKind::Cursor;
}

EDK_ABI_NODISCARD constexpr bool IsUnitBinaryProperty(int kind) noexcept {
    const data_type_t dt = UnitPropertyDataType(kind);
    return (dt == sdt_bin || dt == kFontDataType) && kind != Raw(PropertyKind::Cursor);
}

// ============================================================================
// 3. 支持库 C ABI 结构体定义（与官方 lib2.h x86/x64 逐字节对齐）
// ============================================================================

struct munit {
    dword_t form_id;
    dword_t unit_id;
};

using pfn_statement_eval_t = std::int64_t (EDK_ABI_CDECL*)(void* frame, data_type_t* out_type);

struct statement_call_data {
    std::uintptr_t sub_code_adr; // pfn_statement_eval_t
    std::uintptr_t sub_ebp;      // 捕获的上下文；无捕获时为零。
};

struct json_handle;
struct json_box;
using hjson_t = json_box*; // 核心库标准 JSON 复合对象句柄（x86=4B / x64=8B，与 m_pCompoundData 同宽同位）

#pragma pack(push, 1)
// x86 下 12 字节紧挨着排，64 位扩到 20 字节；别顺手改字段顺序，旧 .fne 全按偏移硬读
struct mdata_inf {
    union {
        byte_t              m_byte;
        std::int16_t        m_short;
        std::int32_t        m_int;
        std::uint32_t       m_uint;
        std::int64_t        m_int64;
        std::uint16_t       m_uint16;
        std::uint64_t       m_uint64;
        std::intptr_t       m_intptr;        // SDT_PLATFORM_INT（x86=4B / x64=8B）
        std::uintptr_t      m_uintptr;       // SDT_PLATFORM_UINT（x86=4B / x64=8B）
        float               m_float;
        double              m_double;
        double              m_date;
        bool_t              m_bool;
        char*               m_pText;
        byte_t*             m_pBin;
        std::uintptr_t      m_dwSubCodeAdr;  // SDT_SUB_PTR（x86=4B / x64=8B）
        statement_call_data m_statment;
        munit               m_unit;
        void*               m_pCompoundData;
        hjson_t             m_pJson;         // kJsonDataType 传值 / 返回值（与 m_pCompoundData 同位）
        void*               m_pAryData;

        byte_t*              m_pByte;
        std::int16_t*        m_pShort;
        std::int32_t*        m_pInt;
        std::uint32_t*       m_pUInt;
        std::int64_t*        m_pInt64;
        std::uint16_t*       m_pUInt16;
        std::uint64_t*       m_pUInt64;
        std::intptr_t*       m_pIntptr;      // SDT_PLATFORM_INT*
        std::uintptr_t*      m_pUintptr;     // SDT_PLATFORM_UINT*
        float*               m_pFloat;
        double*              m_pDouble;
        double*              m_pDate;
        bool_t*              m_pBool;
        char**               m_ppText;
        byte_t**             m_ppBin;
        std::uintptr_t*      m_pdwSubCodeAdr; // SDT_SUB_PTR*
        statement_call_data* m_pStatment;
        munit*               m_pUnit;
        void**               m_ppCompoundData;
        hjson_t*             m_ppJson;       // kJsonDataType | dt_is_var 参考传递（与 m_ppCompoundData 同位）
        void**               m_ppAryData;
    };
    data_type_t m_dtDataType;
};
#pragma pack(pop)

struct arg_info {
    const char*   m_szName;
    const char*   m_szExplain;
    std::int16_t  m_shtBitmapIndex;
    std::int16_t  m_shtBitmapCount;
    data_type_t   m_dtType;
    std::intptr_t m_nDefault;
    ArgState      m_dwState;
};

struct cmd_info {
    const char*     m_szName;
    const char*     m_szEgName;
    const char*     m_szExplain;
    std::int16_t    m_shtCategory;
    CommandState    m_wState;
    data_type_t     m_dtRetValType;
    word_t          m_wReserved;
    level           m_shtUserLevel; // 固定 2 字节强类型枚举
    std::int16_t    m_shtBitmapIndex;
    std::int16_t    m_shtBitmapCount;
    std::int32_t    m_nArgCount;
    const arg_info* m_pBeginArgInfo;

    EDK_ABI_NODISCARD constexpr bool is_hidden() const noexcept { return HasFlag(m_wState, CommandState::Hidden); }
    EDK_ABI_NODISCARD constexpr bool is_error() const noexcept { return HasFlag(m_wState, CommandState::Error); }
    EDK_ABI_NODISCARD constexpr bool is_disabled_in_release() const noexcept { return HasFlag(m_wState, CommandState::DisabledInRelease); }
    EDK_ABI_NODISCARD constexpr bool returns_array() const noexcept { return HasFlag(m_wState, CommandState::ReturnArray); }
    EDK_ABI_NODISCARD constexpr bool accepts_extra_arguments() const noexcept { return HasFlag(m_wState, CommandState::AllowAppendNewArg); }
};

struct lib_data_type_element {
    data_type_t   m_dtType;
    const byte_t* m_pArySpec;
    const char*   m_szName;
    const char*   m_szEgName;
    const char*   m_szExplain;
    ElementState  m_dwState;
    std::intptr_t m_nDefault;
};

struct unit_property {
    const char*   m_szName;
    const char*   m_szEgName;
    const char*   m_szExplain;
    PropertyKind  m_shtType;
    PropertyState m_wState;
    const char*   m_szzPickStr;
};

// 组件属性值联合体（UNIT_PROPERTY_VALUE，x86 固定 8 字节）
union unit_property_value {
    std::int32_t  m_int;        // PickSpecInt / Int / PickInt
    double        m_double;     // Double
    bool_t        m_bool;       // Bool（Win32 BOOL）
    double        m_dtDateTime; // DateTime
    std::uint32_t m_clr;        // Color / ColorTrans / ColorBack（COLORREF）
    char*         m_szText;     // Text / PickText / EditPickText / Data* / Query*
    char*         m_szFileName; // FileName
    struct {
        byte_t*      m_pData;
        std::int32_t m_nDataSize;
    } m_data;                   // Pic / Icon / Cursor / Music / Font / Customize / ImageList
};

// 3.2 以前的事件参数 / 事件定义（EVENT_ARG_INFO / EVENT_INFO）
struct event_arg_info {
    const char*   m_szName;
    const char*   m_szExplain;
    EventArgState m_dwState;
};

struct event_info {
    const char*           m_szName;
    const char*           m_szExplain;
    EventState            m_dwState;
    std::int32_t          m_nArgCount;
    const event_arg_info* m_pEventArgInfo;
};

// 3.2 及以后的事件参数 / 事件定义（EVENT_ARG_INFO2 / EVENT_INFO2）
struct event_arg_info2 {
    const char*   m_szName;
    const char*   m_szExplain;
    EventArgState m_dwState;
    data_type_t   m_dtDataType;
};

// 老版 event_info 和新版 event_info2 得同时留着，原版 5.x 历史包袱
struct event_info2 {
    const char*            m_szName;
    const char*            m_szExplain;
    EventState             m_dwState;
    std::int32_t           m_nArgCount;
    const event_arg_info2* m_pEventArgInfo;
    data_type_t            m_dtRetDataType;
};

struct lib_info;

// 核心回调与接口函数指针（x86/x64 统一强类型 enum class + 平台字长参数/返回值）
using pfn_get_lib_info_t   = const lib_info* (EDK_ABI_STDCALL*)();
using pfn_interface_t      = void (EDK_ABI_STDCALL*)();
using pfn_get_interface_t  = pfn_interface_t (EDK_ABI_STDCALL*)(InterfaceId nInterfaceNo);
using pfn_execute_cmd_t    = void (EDK_ABI_CDECL*)(mdata_inf* pRetData, std::int32_t nArgCount, mdata_inf* pArgInf);
using pfn_notify_lib_t     = notify_ret_t (EDK_ABI_STDCALL*)(NotifyLib nMsg, notify_param_t dwParam1, notify_param_t dwParam2);
using pfn_notify_sys_t     = notify_ret_t (EDK_ABI_STDCALL*)(NotifySys nMsg, notify_param_t dwParam1, notify_param_t dwParam2);
using pfn_on_notify_unit_t = notify_ret_t (EDK_ABI_STDCALL*)(NotifyUnit nMsg, notify_param_t dwParam1, notify_param_t dwParam2);
using pfn_run_addin_t      = std::int32_t (EDK_ABI_STDCALL*)(std::int32_t nAddInFnIndex);
using pfn_super_tpl_t      = std::int32_t (EDK_ABI_STDCALL*)(std::int32_t nTemplateIndex);
using pfn_cnv_t            = void (EDK_ABI_STDCALL*)(char* ps, dword_t dwState, std::intptr_t nParam);
using pfn_lang_cnv_t       = handle_t (EDK_ABI_STDCALL*)(byte_t* pAllData, std::int32_t* pnAllDataSize,
                                                         pfn_cnv_t fnCnv, std::intptr_t nParam);

// 标准组件接口函数指针（ITF_*，x86/x64 统一，不依赖 <windows.h>）
using pfn_create_unit_t = hunit_t (EDK_ABI_STDCALL*)(
    byte_t* pAllData, std::int32_t nAllDataSize,
    dword_t dwStyle, handle_t hParentWnd, std::uint32_t uId, handle_t hMenu,
    std::int32_t x, std::int32_t y, std::int32_t cx, std::int32_t cy,
    dword_t dwWinFormId, dword_t dwUnitId,
    handle_t hDesignWnd, bool_t blInDesignMode);
using pfn_property_update_ui_t = bool_t (EDK_ABI_STDCALL*)(hunit_t hUnit, std::int32_t nPropertyIndex);
using pfn_dlg_init_customize_data_t = bool_t (EDK_ABI_STDCALL*)(
    hunit_t hUnit, std::int32_t nPropertyIndex, bool_t* pblModified, void* pResultExtraData);
using pfn_notify_property_changed_t = bool_t (EDK_ABI_STDCALL*)(
    hunit_t hUnit, std::int32_t nPropertyIndex, unit_property_value* pPropertyValue, char** ppszTipText);
using pfn_get_all_property_data_t = handle_t (EDK_ABI_STDCALL*)(hunit_t hUnit);
using pfn_get_property_data_t = bool_t (EDK_ABI_STDCALL*)(
    hunit_t hUnit, std::int32_t nPropertyIndex, unit_property_value* pPropertyValue);
using pfn_get_icon_property_data_t = handle_t (EDK_ABI_STDCALL*)(byte_t* pAllData, std::int32_t nAllDataSize);
using pfn_is_need_this_key_t = bool_t (EDK_ABI_STDCALL*)(hunit_t hUnit, word_t wKey);
using pfn_message_filter_t   = bool_t (EDK_ABI_STDCALL*)(void* pMsg);

struct lib_data_type_info {
    const char*                  m_szName;
    const char*                  m_szEgName;
    const char*                  m_szExplain;
    std::int32_t                 m_nCmdCount;
    const std::int32_t*          m_pnCmdsIndex;
    DataTypeState                m_dwState;
    dword_t                      m_dwUnitBmpID;
    std::int32_t                 m_nEventCount;
    const event_info2*           m_pEventBegin;
    std::int32_t                 m_nPropertyCount;
    const unit_property*         m_pPropertyBegin;
    pfn_get_interface_t          m_pfnGetInterface;
    std::int32_t                 m_nElementCount;
    const lib_data_type_element* m_pElementBegin;
};

// 按强类型 InterfaceId 查询组件接口并转换为对应函数指针
template <typename Fn>
EDK_ABI_NODISCARD inline Fn GetInterface(const lib_data_type_info* type, InterfaceId id) noexcept {
    if (!type || !type->m_pfnGetInterface)
        return nullptr;
    return reinterpret_cast<Fn>(type->m_pfnGetInterface(id));
}

struct lib_const_info {
    const char*  m_szName;
    const char*  m_szEgName;
    const char*  m_szExplain;
    std::int16_t m_shtLayout;
    ConstType    m_shtType; // 固定 2 字节强类型枚举
    const char*  m_szText;
    double       m_dbValue;
};

struct lib_info {
    dword_t                   m_dwLibFormatVer;
    const char*               m_szGuid;
    std::int32_t              m_nMajorVersion;
    std::int32_t              m_nMinorVersion;
    std::int32_t              m_nBuildNumber;
    std::int32_t              m_nRqSysMajorVer;
    std::int32_t              m_nRqSysMinorVer;
    std::int32_t              m_nRqSysKrnlLibMajorVer;
    std::int32_t              m_nRqSysKrnlLibMinorVer;
    const char*               m_szName;
    lang                      m_nLanguage; // 固定 4 字节强类型枚举
    const char*               m_szExplain;
    LibState                  m_dwState;
    const char*               m_szAuthor;
    const char*               m_szZipCode;
    const char*               m_szAddress;
    const char*               m_szPhoto;
    const char*               m_szFax;
    const char*               m_szEmail;
    const char*               m_szHomePage;
    const char*               m_szOther;
    std::int32_t              m_nDataTypeCount;
    const lib_data_type_info* m_pDataType;
    std::int32_t              m_nCategoryCount;
    const char*               m_szzCategory;
    std::int32_t              m_nCmdCount;
    const cmd_info*           m_pBeginCmdInfo;
    const pfn_execute_cmd_t*  m_pCmdsFunc;
    pfn_run_addin_t           m_pfnRunAddInFn;
    const char*               m_szzAddInFnInfo;
    pfn_notify_lib_t          m_pfnNotify;
    pfn_super_tpl_t           m_pfnSuperTemplate;
    const char*               m_szzSuperTemplateInfo;
    std::int32_t              m_nLibConstCount;
    const lib_const_info*     m_pLibConst;
    const char*               m_szzDependFiles;
};

struct lib_info2 {
    lib_info    m_infLib;
    const char* m_szHardwareCode;
    const char* m_szBuyingTips;
    const char* m_szBuyingUrl;
    const char* m_szLicenseToUserName;
};

struct mdata {
    byte_t*      m_pData;
    std::int32_t m_nDataSize;
};

struct event_notify {
    dword_t      m_dwFormId;
    dword_t      m_dwUnitId;
    std::int32_t m_nEventIndex;
    std::int32_t m_nArgCount;
    std::int32_t m_nArgValue[5];
    bool_t       m_blHasRetVal;
    std::int32_t m_nRetVal;
};

struct event_arg_value {
    mdata_inf         m_inf;
    EventArgValueFlag m_dwState;
};

EDK_ABI_INLINE_CONSTEXPR std::size_t kMaxEvent2ArgCount = 12u;

struct event_notify2 {
    dword_t         m_dwFormId;
    dword_t         m_dwUnitId;
    std::int32_t    m_nEventIndex;
    std::int32_t    m_nArgCount;
    event_arg_value m_arg[12];
    bool_t          m_blHasRetVal;
    mdata_inf       m_infRetData;
};

// EDK 跨平台图像解码 C-ABI 结构体（供 NasDecodeImageRgba / NasFreeDecodedImage 使用）
struct image_decode_request {
    const std::uint8_t* data;
    std::uint32_t       size;
    std::int32_t        desired_icon_size;
};

struct decoded_image_rgba {
    std::uint8_t* rgba;
    std::uint32_t width;
    std::uint32_t height;
    std::int32_t  format;
    std::uint8_t  has_alpha;
    std::uint8_t  reserved[3];
    std::uint16_t hotspot_x;
    std::uint16_t hotspot_y;
};

// EDK 跨支持库标准 JSON / 有序字典 C-ABI 接口定义（不跨模块共享 CRT 堆，x86/x64 统一）
// 约定：
//   - 核心库 JSON 对象的单槽位复合对象内存（m_pCompoundData）存储 `json_handle*`（允许 nullptr 代表空值）
//   - 每个非空 `json_handle` 首偏移必为 `const json_vtable* vtable`，任意第三方支持库可直接读写/拷贝/释放
//   - 所有写操作遵循 COW（写时复制）值语义：返回可能更新后的 `json_handle*`（若 refcount>1 则克隆并释放旧句柄）
enum class JsonKind : std::int32_t {
    Null   = 0,
    Bool   = 1,
    Int64  = 2,
    UInt64 = 3,
    Double = 4,
    String = 5,
    Bytes  = 6,
    Array  = 7,
    Object = 8,
};

struct json_vtable;
struct json_handle {
    const json_vtable* vtable;
};

// 核心库标准 JSON 单槽位复合对象布局（与 m_pCompoundData / hjson_t 逐字节对应）
struct json_box {
    json_handle* handle;
};

using pfn_json_sink_t = void (EDK_ABI_CDECL*)(const char* data, std::size_t size, void* ctx);

EDK_ABI_INLINE_CONSTEXPR std::uint32_t kJsonAbiVersion = 1u;

struct json_vtable {
    std::uint32_t abi_version;
    std::uint32_t struct_size;

    // 生命周期与所有权（线程安全引用计数 + COW）
    json_handle* (EDK_ABI_CDECL* create_null)();
    json_handle* (EDK_ABI_CDECL* retain)(json_handle* h);
    void         (EDK_ABI_CDECL* release)(json_handle* h);
    json_handle* (EDK_ABI_CDECL* deep_clone)(const json_handle* h);
    json_handle* (EDK_ABI_CDECL* detach)(json_handle* h); // 确保唯一所有权（refcount==1）

    // 查询与比较
    JsonKind     (EDK_ABI_CDECL* kind)(const json_handle* h);
    std::size_t  (EDK_ABI_CDECL* size)(const json_handle* h);
    bool_t       (EDK_ABI_CDECL* equals)(const json_handle* a, const json_handle* b);

    // JSON 文本解析与序列化（UTF-8）
    bool_t       (EDK_ABI_CDECL* parse)(json_handle** slot, const char* utf8, std::size_t len,
                                        pfn_json_sink_t err_cb, void* err_ctx);
    bool_t       (EDK_ABI_CDECL* stringify)(const json_handle* h, std::int32_t indent,
                                            pfn_json_sink_t out_cb, void* out_ctx);

    // 标量/容器类型重置（通过 json_handle** 自动执行 COW detach）
    void         (EDK_ABI_CDECL* set_null)(json_handle** slot);
    void         (EDK_ABI_CDECL* set_bool)(json_handle** slot, bool_t v);
    void         (EDK_ABI_CDECL* set_i64)(json_handle** slot, std::int64_t v);
    void         (EDK_ABI_CDECL* set_u64)(json_handle** slot, std::uint64_t v);
    void         (EDK_ABI_CDECL* set_double)(json_handle** slot, double v);
    void         (EDK_ABI_CDECL* set_string)(json_handle** slot, const char* utf8, std::size_t len);
    void         (EDK_ABI_CDECL* set_bytes)(json_handle** slot, const byte_t* data, std::size_t len);
    void         (EDK_ABI_CDECL* set_empty_array)(json_handle** slot);
    void         (EDK_ABI_CDECL* set_empty_object)(json_handle** slot);

    // 标量读取（返回 1 表示成功或完成合理转换，0 表示失败/类型不兼容）
    bool_t       (EDK_ABI_CDECL* get_bool)(const json_handle* h, bool_t* out);
    bool_t       (EDK_ABI_CDECL* get_i64)(const json_handle* h, std::int64_t* out);
    bool_t       (EDK_ABI_CDECL* get_u64)(const json_handle* h, std::uint64_t* out);
    bool_t       (EDK_ABI_CDECL* get_double)(const json_handle* h, double* out);
    bool_t       (EDK_ABI_CDECL* get_string)(const json_handle* h, pfn_json_sink_t out_cb, void* out_ctx);
    bool_t       (EDK_ABI_CDECL* get_bytes)(const json_handle* h, pfn_json_sink_t out_cb, void* out_ctx);

    // 有序对象操作（保持插入顺序 + O(1) 键查找；obj_get/obj_val_at 返回借用只读句柄）
    bool_t             (EDK_ABI_CDECL* obj_has)(const json_handle* h, const char* key, std::size_t klen);
    const json_handle* (EDK_ABI_CDECL* obj_get)(const json_handle* h, const char* key, std::size_t klen);
    bool_t             (EDK_ABI_CDECL* obj_set)(json_handle** slot, const char* key, std::size_t klen, const json_handle* val);
    bool_t             (EDK_ABI_CDECL* obj_remove)(json_handle** slot, const char* key, std::size_t klen);
    bool_t             (EDK_ABI_CDECL* obj_key_at)(const json_handle* h, std::size_t index, pfn_json_sink_t out_cb, void* out_ctx);
    const json_handle* (EDK_ABI_CDECL* obj_val_at)(const json_handle* h, std::size_t index);
    bool_t             (EDK_ABI_CDECL* obj_merge)(json_handle** slot, const json_handle* src, bool_t overwrite);

    // 动态数组操作（C-ABI 层统一 0 基索引；arr_get 返回借用只读句柄）
    const json_handle* (EDK_ABI_CDECL* arr_get)(const json_handle* h, std::size_t index);
    bool_t             (EDK_ABI_CDECL* arr_set)(json_handle** slot, std::size_t index, const json_handle* val);
    bool_t             (EDK_ABI_CDECL* arr_push)(json_handle** slot, const json_handle* val);
    bool_t             (EDK_ABI_CDECL* arr_insert)(json_handle** slot, std::size_t index, const json_handle* val);
    bool_t             (EDK_ABI_CDECL* arr_remove)(json_handle** slot, std::size_t index);

    // 路径操作（支持 "user.tags[1].name"；数组下标遵循易语言 1 基约定）
    const json_handle* (EDK_ABI_CDECL* path_get)(const json_handle* h, const char* path, std::size_t plen);
    bool_t             (EDK_ABI_CDECL* path_set)(json_handle** slot, const char* path, std::size_t plen, const json_handle* val);
    bool_t             (EDK_ABI_CDECL* path_remove)(json_handle** slot, const char* path, std::size_t plen);
};

// EDK 共享异步协程运行时 C-ABI（NotifySys::NasGetAsyncVTable = 1045，与 Rust edk-abi 逐字节对齐）
EDK_ABI_INLINE_CONSTEXPR std::uint32_t kAsyncAbiVersion = 1u;
using pfn_coro_resume_t   = void (EDK_ABI_CDECL*)(void* coro_hdl);
using pfn_task_complete_cb_t = void (EDK_ABI_CDECL*)(std::int64_t task_id, void* ctx);
using pfn_blocking_thunk_t = void (EDK_ABI_CDECL*)(void* env, mdata_inf* out_ret);

#pragma pack(push, 1)
struct error_info_data {
    std::int32_t code;
    char*        msg;
    char*        source;
    char*        trace;
};
#pragma pack(pop)

using pfn_blocking_fallible_thunk_t =
    void (EDK_ABI_CDECL*)(void* env, mdata_inf* out_ret, error_info_data* out_err);

struct async_vtable {
    std::uint32_t abi_version; // kAsyncAbiVersion (1)
    std::uint32_t struct_size; // sizeof(async_vtable)

    std::int64_t (EDK_ABI_CDECL* create_task)();
    void         (EDK_ABI_CDECL* retain_task)(std::int64_t task_id);
    void         (EDK_ABI_CDECL* release_task)(std::int64_t task_id);
    void         (EDK_ABI_CDECL* cancel_task)(std::int64_t task_id);
    bool_t       (EDK_ABI_CDECL* is_done)(std::int64_t task_id);

    void         (EDK_ABI_CDECL* complete_mdata)(std::int64_t task_id, const mdata_inf* val);
    void         (EDK_ABI_CDECL* complete_text_utf8)(std::int64_t task_id, const byte_t* ptr, std::size_t len);
    void         (EDK_ABI_CDECL* complete_bin)(std::int64_t task_id, const byte_t* ptr, std::size_t len);
    void         (EDK_ABI_CDECL* complete_i64)(std::int64_t task_id, std::int64_t val);

    bool_t       (EDK_ABI_CDECL* try_poll_coro)(std::int64_t awaited_task_id,
                                                pfn_coro_resume_t resume_fn,
                                                void* coro_hdl,
                                                mdata_inf* out_val);
    bool_t       (EDK_ABI_CDECL* take_result)(std::int64_t awaited_task_id, mdata_inf* out_val);
    bool_t       (EDK_ABI_CDECL* block_on)(std::int64_t task_id, mdata_inf* out_val);
    bool_t       (EDK_ABI_CDECL* on_complete)(std::int64_t task_id,
                                              pfn_task_complete_cb_t cb,
                                              void* ctx);

    void         (EDK_ABI_CDECL* spawn_coro)(pfn_coro_resume_t resume_fn, void* coro_hdl);
    std::int64_t (EDK_ABI_CDECL* spawn_blocking)(pfn_blocking_thunk_t run_fn, void* env);
    std::int64_t (EDK_ABI_CDECL* sleep_ms)(std::int32_t ms);
    std::int64_t (EDK_ABI_CDECL* join_all)(const std::int64_t* task_ids, std::int32_t count);

    void         (EDK_ABI_CDECL* complete_error)(std::int64_t task_id,
                                                 std::int32_t code,
                                                 const byte_t* msg_ptr, std::size_t msg_len,
                                                 const byte_t* src_ptr, std::size_t src_len);
    bool_t       (EDK_ABI_CDECL* take_error)(std::int64_t task_id, error_info_data* out_err);
    std::int64_t (EDK_ABI_CDECL* join_all_timeout)(const std::int64_t* task_ids,
                                                   std::int32_t count,
                                                   std::int32_t timeout_ms);
    std::int64_t (EDK_ABI_CDECL* spawn_blocking_fallible)(pfn_blocking_fallible_thunk_t run_fn,
                                                          void* env);
    void         (EDK_ABI_CDECL* complete_error_trace)(std::int64_t task_id,
                                                       std::int32_t code,
                                                       const byte_t* msg_ptr, std::size_t msg_len,
                                                       const byte_t* src_ptr, std::size_t src_len,
                                                       const byte_t* trace_ptr, std::size_t trace_len);
};

// EDK 跨平台 UI 线程定时器派发宿主协议（NotifySys::NasRegisterUiTimerHost = 1052）
// 约定：
//   - UI 支持库（如 AlGUI）在启动主事件循环前通过 NasRegisterUiTimerHost 注册，退出循环前传 0 注销
//   - post_ex 必须线程安全；若返回非 0，则保证最终在 UI 线程调用 exec(ctx)（或退出时跳过），
//     并且无论是否执行，均保证调用 release(ctx) 释放 ctx；若返回 0，调用方自行释放 ctx
EDK_ABI_INLINE_CONSTEXPR std::uint32_t kUiTimerHostAbiVersion = 1u;
using pfn_ui_timer_callback_t = void (EDK_ABI_CDECL*)(void* ctx);

struct ui_timer_host_vtable {
    std::uint32_t abi_version; // kUiTimerHostAbiVersion (1)
    std::uint32_t struct_size; // sizeof(ui_timer_host_vtable)
    bool_t (EDK_ABI_CDECL* post_ex)(pfn_ui_timer_callback_t exec,
                                    pfn_ui_timer_callback_t release,
                                    void* ctx);
    bool_t (EDK_ABI_CDECL* is_ui_thread)();
};

// 结构体尺寸与字段偏移校验统一放在 edk/tests/test_edk_abi_layout.cpp，不堆在头文件里。

} // namespace abi
} // namespace edk

#undef EDK_ABI_INLINE_CONSTEXPR
#undef EDK_ABI_NODISCARD
#undef EDK_ABI_STDCALL
#undef EDK_ABI_CDECL
