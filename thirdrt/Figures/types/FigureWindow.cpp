#include "../components.hpp"

// 类型 0「图形窗口」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39};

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
    { .m_szName = "文档属性", .m_szEgName = "DocProperties",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Customize,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "文档索引", .m_szEgName = "DocIndex",
      .m_szExplain = "指定当前显示的文档，索引从0开始。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "文档个数", .m_szEgName = "DocCount",
      .m_szExplain = "本控件中可能包含多个文档，但同一时刻只能显示其中之一。本属性为只读属性。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "图形个数", .m_szEgName = "DocCount",
      .m_szExplain = "当前文档中的图形个数。本属性为只读属性。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "背景颜色", .m_szEgName = "BackColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "边框", .m_szEgName = "Border",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0" },
    { .m_szName = "允许滚动", .m_szEgName = "AllowScroll",
      .m_szExplain = "如果本属性为真，则视需要显示滚动条，并允许滚动显示文档内容；否则不显示滚动条，超出控件区域的文档内容将被剪切。", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "显示比例", .m_szEgName = "Rate",
      .m_szExplain = "本属性值为100时，表示按正常比例显示。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "允许编辑", .m_szEgName = "AllowEdit",
      .m_szExplain = "如果本属性为真，则允许用户在运行时对本控件中的图形进行各种编辑操作。", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "允许编辑文本", .m_szEgName = "AllowEditText",
      .m_szExplain = "本属性指定是否允许用户在运行时通过双击图形修改其显示文本。", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "允许右键菜单", .m_szEgName = "AllowContextMenu",
      .m_szExplain = "本属性决定了用户在运行时用鼠标右键单击控件时是否显示内置的右键操作菜单。", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "图形索引", .m_szExplain = "表示触发事件的图形。索引值从0开始。该图形必然位于当前文档中。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event1Arguments[] = {
    { .m_szName = "图形索引", .m_szExplain = "表示触发事件的图形。索引值从0开始。该图形必然位于当前文档中。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event2Arguments[] = {
    { .m_szName = "图形索引", .m_szExplain = "表示触发事件的图形。索引值从0开始。该图形必然位于当前文档中。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event3Arguments[] = {
    { .m_szName = "图形索引", .m_szExplain = "表示触发事件的图形。索引值从0开始。该图形必然位于当前文档中。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event4Arguments[] = {
    { .m_szName = "图形索引", .m_szExplain = "表示触发事件的图形。索引值从0开始。该图形必然位于当前文档中。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "图形鼠标位置被移动", .m_szExplain = "当鼠标指针在某个图形区域内移动时产生本事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "图形鼠标进入", .m_szExplain = "当鼠标指针进入某个图形区域内时产生本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event1Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "图形鼠标离开", .m_szExplain = "当鼠标指针离开某个图形区域内时产生本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event2Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "图形鼠标左键被单击", .m_szExplain = "当在某个图形区域内按下鼠标左键时产生本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event3Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "图形鼠标左键被放开", .m_szExplain = "当在某个图形区域内放开鼠标左键时产生本事件",
      .m_dwState = abi::EventState::Hidden | abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event4Arguments, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "图形窗口",
    .m_szEgName = "FigureWindow",
    .m_szExplain = "",
    .m_nCmdCount = 20,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 305u,
    .m_nEventCount = 5,
    .m_pEventBegin = events,
    .m_nPropertyCount = 19,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &support_components::Type0::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(Figures, 0, dataType)
