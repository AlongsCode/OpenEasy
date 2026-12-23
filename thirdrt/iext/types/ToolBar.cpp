#include "../components.hpp"

// 类型 2「工具条」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 86};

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
      .m_szExplain = "本属性指定工具条的显示位置", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = "顶边\0底边\0自由\0" },
    { .m_szName = "平面", .m_szEgName = "Flat",
      .m_szExplain = "本属性指定按钮是否为平面方式", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "上边线", .m_szEgName = "Divider",
      .m_szExplain = "本属性指定是否在工具条的顶部显示上边分隔线", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "列表方式", .m_szEgName = "List",
      .m_szExplain = "本属性指定在显示按钮时是否将标题文本显示在图片的右边", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "允许多行", .m_szEgName = "Wrapable",
      .m_szExplain = "本属性指定是否允许多行显示按钮", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "起始空白", .m_szEgName = "Indent",
      .m_szExplain = "本属性指定在工具条首部所预留空白的尺寸，单位为像素", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "字体", .m_szEgName = "font",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Font,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "图片组", .m_szEgName = "ImageList",
      .m_szExplain = "为工具条各按钮提供标志图片", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "热点图片组", .m_szEgName = "HotImageList",
      .m_szExplain = "为工具条各按钮提供当鼠标移动到此按钮上时所显示的标志图片，仅当“平面”属性为真时才有效", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "禁止图片组", .m_szEgName = "DisabledImageList",
      .m_szExplain = "为工具条各按钮提供当此按钮被禁止时所显示的标志图片", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "工具条按钮", .m_szEgName = nullptr,
      .m_szExplain = "本属性设置工具条各按钮的信息", .m_shtType = abi::PropertyKind::Customize,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info event0Arguments[] = {
    { .m_szName = "按钮索引", .m_szExplain = "提供被单击或被下拉按钮的索引。0 为按钮一，1 为按钮二，如此类推",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event1Arguments[] = {
    { .m_szName = "按钮索引", .m_szExplain = "提供被单击或被下拉按钮的索引。0 为按钮一，1 为按钮二，如此类推",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "下拉横座标", .m_szExplain = "提供按钮被下拉的屏幕座标位置，如果在事件处理子程序中需要弹出菜单或弹出子窗口，可以直接使用此座标。具体请见本支持库附带的工具条相关例程",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "下拉纵座标", .m_szExplain = "提供按钮被下拉的屏幕座标位置，如果在事件处理子程序中需要弹出菜单或弹出子窗口，可以直接使用此座标。具体请见本支持库附带的工具条相关例程",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_info events[] = {
    { .m_szName = "被单击", .m_szExplain = "当工具条按钮被单击时即产生此事件",
      .m_dwState = abi::EventState::None, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments },
    { .m_szName = "被下拉", .m_szExplain = "当下拉型按钮右侧向下箭头被单击时即产生此事件",
      .m_dwState = abi::EventState::None, .m_nArgCount = 3,
      .m_pEventArgInfo = event1Arguments },
};

const abi::lib_data_type_info dataType{
    .m_szName = "工具条",
    .m_szEgName = "ToolBar",
    .m_szExplain = nullptr,
    .m_nCmdCount = 12,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::CannotGetFocus | static_cast<abi::DataTypeState>(0x100000u),
    .m_dwUnitBmpID = 2018u,
    .m_nEventCount = 2,
    .m_pEventBegin = reinterpret_cast<const abi::event_info2*>(events),
    .m_nPropertyCount = 20,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &iext_GetInterface_ToolBar,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(iext, 2, dataType)
