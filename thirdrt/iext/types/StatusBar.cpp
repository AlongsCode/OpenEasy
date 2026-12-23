#include "../components.hpp"

// 类型 1「状态条」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36};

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
    { .m_szName = "位置", .m_szEgName = "position",
      .m_szExplain = "本属性指定状态条的显示位置", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = "底边\0顶边\0自由\0" },
    { .m_szName = "尺寸调节器", .m_szEgName = "SizeGrip",
      .m_szExplain = "本属性指定是否在状态条右边提供用于调节窗口尺寸的调节器，注意尺寸调节器仅当窗口的边框可调（即为非固定边框）并且状态条位置在底边时才有效", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "字体", .m_szEgName = "font",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Font,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "图片组", .m_szEgName = "ImageList",
      .m_szExplain = "为状态条各栏目提供标志图片", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "项目", .m_szEgName = nullptr,
      .m_szExplain = "本属性设置状态条各栏目的信息", .m_shtType = abi::PropertyKind::Customize,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "状态条",
    .m_szEgName = "StatusBar",
    .m_szExplain = nullptr,
    .m_nCmdCount = 18,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::CannotGetFocus | static_cast<abi::DataTypeState>(0x100000u),
    .m_dwUnitBmpID = 2000u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 14,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &iext_GetInterface_StatusBar,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(iext, 1, dataType)
