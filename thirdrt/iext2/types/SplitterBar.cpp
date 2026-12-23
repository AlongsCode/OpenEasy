#include "../components.hpp"

// 类型 2「分隔条」
namespace {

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
    { .m_szName = "背景颜色", .m_szEgName = "BackColor",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "方向", .m_szEgName = "Orientation",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = "横向\0纵向\0" },
};

constexpr abi::event_arg_info event0Arguments[] = {
    { .m_szName = "原位置", .m_szExplain = "本参数值提供分隔条被拖动前的原位置坐标，单位为像素。该坐标值相对于其所在窗口用户区的左上角。如果分隔条的方向为横向，则本参数提供分隔条顶边纵坐标值，否则为分隔条左边横坐标值",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "目的位置", .m_szExplain = "本参数值提供分隔条被拖动到的目的位置坐标，单位为像素。该坐标值相对于其所在窗口用户区的左上角。如果分隔条的方向为横向，则本参数提供分隔条顶边纵坐标值，否则为分隔条左边横坐标值",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_info events[] = {
    { .m_szName = "被拖动", .m_szExplain = "当分隔条被拖动到一个新的位置后即产生此事件",
      .m_dwState = abi::EventState::None, .m_nArgCount = 2,
      .m_pEventArgInfo = event0Arguments },
};

const abi::lib_data_type_info dataType{
    .m_szName = "分隔条",
    .m_szEgName = "SplitterBar",
    .m_szExplain = "可以用作动态调整窗口布局",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = abi::DataTypeState::WindowUnit,
    .m_dwUnitBmpID = 11016u,
    .m_nEventCount = 1,
    .m_pEventBegin = reinterpret_cast<const abi::event_info2*>(events),
    .m_nPropertyCount = 10,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &iext2_GetInterface_SplitterBar,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(iext2, 2, dataType)
