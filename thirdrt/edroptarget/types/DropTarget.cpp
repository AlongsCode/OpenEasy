#include "../components.hpp"

// 类型 0「拖放对象」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1};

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
    { .m_szName = "接收文本", .m_szEgName = "Text",
      .m_szExplain = "是否接收拖入的文本", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "接收超文本", .m_szEgName = "Html",
      .m_szExplain = "是否接收拖入的HTML 片段", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "接收URL", .m_szEgName = "Url",
      .m_szExplain = "是否接收拖入的URL", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "接收文件", .m_szEgName = "File",
      .m_szExplain = "是否接收文件拖收，真为接收，假为不接收", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "接收到的文本", .m_szExplain = "参数值为接收到的文本",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event1Arguments[] = {
    { .m_szName = "接收到的超文本", .m_szExplain = "参数值为接收到的超文本",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event2Arguments[] = {
    { .m_szName = "接收到的URL", .m_szExplain = "参数值为接收到的URL",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event3Arguments[] = {
    { .m_szName = "接收到的文件路径", .m_szExplain = "参数值为接收到的文件名文本，如果拖放多个文件，那么每个文件路径通过“#换行符”分隔",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "得到文本", .m_szExplain = "接收到拖入的文本时触发",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "得到超文本", .m_szExplain = "接收到拖入的HTML 片段时触发",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event1Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "得到URL", .m_szExplain = "接收到拖入的URL时触发",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event2Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "得到文件", .m_szExplain = "当文件被拖放到已注册的窗口或控件，且“接收文件”属性为真时触发",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event3Arguments, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "拖放对象",
    .m_szEgName = "DropTarget",
    .m_szExplain = "接收拖入窗口或控件的文本、超文本、URL 和文件路径。每个拖放对象只能注册一个目标",
    .m_nCmdCount = 2,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 2000u,
    .m_nEventCount = 4,
    .m_pEventBegin = events,
    .m_nPropertyCount = 12,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &support_components::Type0::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(edroptarget, 0, dataType)
