#include "../components.hpp"

// 类型 0「超级菜单」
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
    { .m_szName = "配色方案", .m_szEgName = "ColorScheme",
      .m_szExplain = "本属性指定超级菜单所使用的配色方案。选择“自定义”可以自行设置相关颜色", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "自定义\0蓝色\0灰色\0雅绿\0粉红\0青春\0古朴\0" },
    { .m_szName = "底色", .m_szEgName = "MenuBkColor",
      .m_szExplain = "本属性指定菜单的背景颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "文本颜色", .m_szEgName = "TextColor",
      .m_szExplain = "本属性指定菜单的文本颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "禁止文本颜色", .m_szEgName = "DisableTextColor",
      .m_szExplain = "本属性指定菜单项为禁止状态时的文本颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "点燃颜色", .m_szEgName = "FocusColor",
      .m_szExplain = "本属性指定当菜单项被选定（高亮显示）时所用的颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "渐变条颜色1", .m_szEgName = "GradBarColor1",
      .m_szExplain = "本属性指定显示在每个菜单左边的渐变条最左边的颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "渐变条颜色2", .m_szEgName = "GradBarColor2",
      .m_szExplain = "本属性指定显示在每个菜单左边的渐变条最右边的颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "菜单条点燃颜色1", .m_szEgName = "BarFocusColor1",
      .m_szExplain = "本属性指定当菜单条上的项目被点燃（高亮显示）时渐变区域最上边的颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "菜单条点燃颜色2", .m_szEgName = "BarFocusColor2",
      .m_szExplain = "本属性指定当菜单条上的项目被点燃（高亮显示）时渐变区域最下边的颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "点燃区边框颜色", .m_szEgName = "FocusBorderColor",
      .m_szExplain = "本属性指定菜单项被点燃时，渐变区域的边框颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "分割条颜色", .m_szEgName = "SeparatorColor",
      .m_szExplain = "本属性指定菜单分割条的颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::GroupLine | abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "菜单项图片组", .m_szEgName = "ImageList",
      .m_szExplain = "本属性为各个菜单项提供标志图片。\r\n    菜单在显示时会根据本图片组中的图片大小和“菜单项字体”属性所设置的字体自动调整高度和宽度。注意：菜单项的高度取决于两者中的较大值。", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "菜单项图片索引", .m_szEgName = "ImgIndex",
      .m_szExplain = "本属性分别指定每个菜单项所使用的标志图片", .m_shtType = abi::PropertyKind::Customize,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "菜单条背景色", .m_szEgName = "MenuBarBkColor",
      .m_szExplain = "本属性指定菜单条的背景颜色", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "菜单条底图", .m_szEgName = "MenuBarBkPic",
      .m_szExplain = "本属性指定菜单条的背景图片", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = "" },
    { .m_szName = "菜单项字体", .m_szEgName = "MenuItemFont",
      .m_szExplain = "\r\n    注意:本属性在Windows ME及以前的系统中(Windows98等)不被支持!\r\n    本属性指定菜单项在显示时所用的字体。本属性的设置不影响菜单条上的文本，菜单条在显示时将使用系统默认字体。\r\n    菜单项在显示时会根据本参数所设置的字体和“图片组”属性中的图片大小自动调整高度和宽度。注意：菜单项的高度取决于两者中的较大值。", .m_shtType = abi::PropertyKind::Font,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "" },
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "被点燃的菜单项", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = 0x00010003u },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "被点燃", .m_szExplain = "当一个菜单项被点燃时引发该事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "被关闭", .m_szExplain = "当所有弹出的菜单被关闭（从屏幕上消失）时引发该事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "超级菜单",
    .m_szEgName = "SupperMenu",
    .m_szExplain = "该组件实现了对菜单的美化和增强",
    .m_nCmdCount = 3,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | abi::DataTypeState::HasPropertyConverter | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 4008u,
    .m_nEventCount = 2,
    .m_pEventBegin = events,
    .m_nPropertyCount = 24,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &extmenu_GetInterface_SupperMenu,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(ExtMenu, 0, dataType)
