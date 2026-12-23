#include "../components.hpp"

// 类型 1「语音识别」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {11, 12, 13, 14};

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
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "识别文本", .m_szExplain = "参数值指示当前识别系统识别到的文本",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "识别到语音", .m_szExplain = "在外部发出一段语音后,如果系统识别到当前的语音,则触发该事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "语音识别",
    .m_szEgName = "ESpeechReco",
    .m_szExplain = "该控件提供语音识别功能",
    .m_nCmdCount = 4,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 14001u,
    .m_nEventCount = 1,
    .m_pEventBegin = events,
    .m_nPropertyCount = 8,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &support_components::Type1::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(ESpeechEngine, 1, dataType)
