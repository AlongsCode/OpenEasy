#include "../components.hpp"

// 类型 6「寻找文本对话框」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {10, 11};

constexpr abi::unit_property properties[] = {
    { .m_szName = "左边", .m_szEgName = "left",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "顶边", .m_szEgName = "top",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "宽度", .m_szEgName = "width",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "高度", .m_szEgName = "height",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "标记", .m_szEgName = "tag",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "可视", .m_szEgName = "visible",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "禁止", .m_szEgName = "disable",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "鼠标指针", .m_szEgName = "MousePointer",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Cursor,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "寻找文本", .m_szEgName = "FindText",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "向下查找", .m_szEgName = "Down",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "全字匹配", .m_szEgName = "WholeWord",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "区分大小写", .m_szEgName = "MatchCase",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "禁止查找方向", .m_szEgName = "DisableUpDown",
      .m_szExplain = "选项变灰", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "禁止全字匹配", .m_szEgName = "DisableWholeWord",
      .m_szExplain = "选项变灰", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "禁止区分大小写", .m_szEgName = "DisableMatchCase",
      .m_szExplain = "选项变灰", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "隐藏查找方向", .m_szEgName = "HideUpDown",
      .m_szExplain = "隐藏选项", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "隐藏全字匹配", .m_szEgName = "HideWholeWord",
      .m_szExplain = "隐藏选项", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "隐藏区分大小写", .m_szEgName = "HideMatchCase",
      .m_szExplain = "隐藏选项", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "继续查找", .m_szEgName = "FindNext",
      .m_szExplain = "对话框显示后初始值为假，用户第一次单击“查找下一个”按钮后，值变为真。", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "查找下一个", .m_szExplain = "用户点击寻找文本对话框中的“查找下一个”按钮时将触发本事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "被显示", .m_szExplain = "寻找文本对话框被显示时触发本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "被关闭", .m_szExplain = "寻找文本对话框被关闭时触发本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "寻找文本对话框",
    .m_szEgName = "FindDialog",
    .m_szExplain = "只提供对话框界面显示部分，不提供文本寻找功能。",
    .m_nCmdCount = 2,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 106u,
    .m_nEventCount = 3,
    .m_pEventBegin = events,
    .m_nPropertyCount = 19,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &vclbase_GetInterface_FindDialog,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(vclbase, 6, dataType)
