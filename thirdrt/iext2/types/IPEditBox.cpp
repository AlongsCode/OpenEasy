#include "../components.hpp"

// 类型 6「IP编辑框」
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
    { .m_szName = "字体", .m_szEgName = "Font",
      .m_szExplain = "指定IP编辑框所使用的字体", .m_shtType = abi::PropertyKind::Font,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "地址", .m_szEgName = "IPAddress",
      .m_szExplain = "指定IP编辑框中的IP地址值", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
};

constexpr abi::event_info events[] = {
    { .m_szName = "地址被改变", .m_szExplain = "当IP编辑框内的地址被修改后即产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
};

const abi::lib_data_type_info dataType{
    .m_szName = "IP编辑框",
    .m_szEgName = "IPEditBox",
    .m_szExplain = "本编辑框支持对IP地址的输入和编辑",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = abi::DataTypeState::WindowUnit,
    .m_dwUnitBmpID = 11014u,
    .m_nEventCount = 1,
    .m_pEventBegin = reinterpret_cast<const abi::event_info2*>(events),
    .m_nPropertyCount = 10,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &iext2_GetInterface_IPEditBox,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(iext2, 6, dataType)
