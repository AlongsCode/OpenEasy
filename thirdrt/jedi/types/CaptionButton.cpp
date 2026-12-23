#include "../components.hpp"

// 类型 0「鼠标手势框」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2};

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
    { .m_szName = "接收组合手势", .m_szEgName = "CustumGesture",
      .m_szExplain = "如果此属性为真，则该组件的“组合手势”事件有效；如果此属性为假，则“上”、“下”、“左”、“右”，“左上”、“左下”、“右上”、“右下”等事件有效。", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "检测单位", .m_szEgName = "GridSize",
      .m_szExplain = "获取或设定本组件在检测鼠标手势时所用的检测单位。最小值为15。此值越大，产生鼠标手势所需的鼠标移动量就越大；反之越小", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "正在检测", .m_szEgName = "TrailActive",
      .m_szExplain = "如果本组件正在跟踪鼠标移动并试图生成鼠标手势，本属性为真；否则为假", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "底色", .m_szEgName = "BackColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "边框", .m_szEgName = "Border",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0自定义式\0" },
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "手势文本", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "组合手势", .m_szExplain = "当“结束”被调用且从调用“开始”起到此刻当时产生了有效的鼠标手势，此事件被触发。参数中各字符含义如下：U（上），D（下），L（左），R（右），1（左下），3（右下），7（左上），9（右上）。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "上", .m_szExplain = "本组件检测到一个“向上移动”的鼠标手势",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "下", .m_szExplain = "本组件检测到一个“向下移动”的鼠标手势",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "左", .m_szExplain = "本组件检测到一个“向左移动”的鼠标手势",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "右", .m_szExplain = "本组件检测到一个“向右移动”的鼠标手势",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "左上", .m_szExplain = "本组件检测到一个“向左上移动”的鼠标手势",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "左下", .m_szExplain = "本组件检测到一个“向左下移动”的鼠标手势",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "右上", .m_szExplain = "本组件检测到一个“向右上移动”的鼠标手势",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "右下", .m_szExplain = "本组件检测到一个“向右下移动”的鼠标手势",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "鼠标手势框",
    .m_szEgName = "CaptionButton",
    .m_szExplain = "",
    .m_nCmdCount = 3,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 108u,
    .m_nEventCount = 9,
    .m_pEventBegin = events,
    .m_nPropertyCount = 13,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &jedi_GetInterface_CaptionButton,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(jedi, 0, dataType)
