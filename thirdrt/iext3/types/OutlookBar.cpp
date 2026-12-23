#include "../components.hpp"

// 类型 0「卷帘式菜单」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110};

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
    { .m_szName = "项目", .m_szEgName = "Items",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Customize,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "项目图标图片组", .m_szEgName = "BigImageList",
      .m_szExplain = "当“排列方式”属性为“0.图标方式”时项目使用的图标", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "项目列表图片组", .m_szEgName = "SmallImageList",
      .m_szExplain = "当“排列方式”属性为“1.列表方式”时项目使用的图标", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "背景颜色", .m_szEgName = "BackColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "前景颜色", .m_szEgName = "FrontColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "排列方式", .m_szEgName = "RangeStyle",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "图标方式\0列表方式\0" },
    { .m_szName = "现行选中菜单", .m_szEgName = "FolderIndex",
      .m_szExplain = "序号从0开始。如果没有现行选中菜单，该属性值为-1。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "现行选中项目", .m_szEgName = "ItemIndex",
      .m_szExplain = "序号从0开始。如果没有现行选中项目，该属性值为-1。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::GroupLine | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单底色", .m_szEgName = "FolderBgColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单下按色", .m_szEgName = "FolderBgDownColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单悬停色", .m_szEgName = "FolderBgHoverColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单选中色", .m_szEgName = "FolderSelBgColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单文本色", .m_szEgName = "FolderTextColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单下按文本色", .m_szEgName = "FolderTextDownColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单悬停文本色", .m_szEgName = "FolderTextHoverColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单选中文本色", .m_szEgName = "FolderSelTextColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "项目文本色", .m_szEgName = "ItemTextColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "项目悬停文本色", .m_szEgName = "ItemTextHoverColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "项目选中文本色", .m_szEgName = "ItemSelTextColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "亮边框色", .m_szEgName = "HilightBorder",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "暗边框色", .m_szEgName = "DarkBorder",
      .m_szExplain = "如果“平面”属性为“真”，使用该颜色作为边框色。", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "", .m_szEgName = "",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::GroupLine | abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单字体", .m_szEgName = "FolderFont",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Font,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "项目字体", .m_szEgName = "ItemFont",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Font,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单高度", .m_szEgName = "FolderHeight",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单滚动速度", .m_szEgName = "FolderScrollSpeed",
      .m_szExplain = "值越大滚动越快，0表示没有滚动效果。此值如果不为0，必须大于菜单高度。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "平面", .m_szEgName = "FlatStyle",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "XP风格", .m_szEgName = "XPStyle",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "无\0蓝色XP风格\0绿色XP风格\0银色XP风格\0自定义\0" },
    { .m_szName = "闪烁选中项目", .m_szEgName = "IsFlashItem",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::GroupLine | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单图标图片组", .m_szEgName = "FolderIcon",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "菜单背景图片组", .m_szEgName = "FolerBackImage",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "显示菜单文本", .m_szEgName = "IsShowTextOnImage",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "显示菜单图标", .m_szEgName = "IsShowIconOnImage",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "菜单索引", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "项目索引", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event1Arguments[] = {
    { .m_szName = "菜单索引", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event2Arguments[] = {
    { .m_szName = "项目文本", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event3Arguments[] = {
    { .m_szName = "菜单文本", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event4Arguments[] = {
    { .m_szName = "菜单索引", .m_szExplain = "指定被拖动项目所在菜单",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "项目索引", .m_szExplain = "指定被拖动的项目",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event5Arguments[] = {
    { .m_szName = "菜单索引", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event6Arguments[] = {
    { .m_szName = "菜单索引", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event7Arguments[] = {
    { .m_szName = "菜单索引", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "项目索引", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event8Arguments[] = {
    { .m_szName = "菜单索引", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "项目索引", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "项目被选择", .m_szExplain = "当用户单击项目时产生本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "菜单被改变", .m_szExplain = "当菜单被改变时产生本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event1Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "项目名称被改变", .m_szExplain = "当修改项目名称时产生本事件。返回假表示不允许修改，返回真或不返回值表示允许修改。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event2Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "菜单名称被改变", .m_szExplain = "当修改菜单名称时产生本事件。返回假表示不允许修改，返回真或不返回值表示允许修改。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event3Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "项目被拖动", .m_szExplain = "当用户在菜单内部拖动项目时产生本事件。返回假表示不允许调整，返回真或不返回值表示允许调整。",
      .m_dwState = abi::EventState::Hidden | abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event4Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "菜单被单击", .m_szExplain = "当用户单击菜单时产生本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event5Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "菜单被右击", .m_szExplain = "当用户用鼠标右键单击菜单时产生本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event6Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "项目被右击", .m_szExplain = "当用户用鼠标右键单击项目时产生本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event7Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "项目被双击", .m_szExplain = "当用户用鼠标左键双击项目时产生本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event8Arguments, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "卷帘式菜单",
    .m_szEgName = "OutlookBar",
    .m_szExplain = "",
    .m_nCmdCount = 50,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 300u,
    .m_nEventCount = 9,
    .m_pEventBegin = events,
    .m_nPropertyCount = 41,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &iext3_GetInterface_OutlookBar,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(iext3, 0, dataType)
