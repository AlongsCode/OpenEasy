#include "../components.hpp"

// 类型 5「选择颜色对话框」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {9};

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
    { .m_szName = "颜色", .m_szEgName = "Color",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "选择颜色对话框",
    .m_szEgName = "ColorDialog",
    .m_szExplain = "",
    .m_nCmdCount = 1,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 105u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 9,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &vclbase_GetInterface_ColorDialog,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(vclbase, 5, dataType)
