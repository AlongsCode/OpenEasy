#include "../components.hpp"

// 类型 0「Logo对象」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37};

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
    { .m_szName = "画笔颜色", .m_szEgName = "pencolor",
      .m_szExplain = "画笔使用的颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "背景颜色", .m_szEgName = "backcolor",
      .m_szExplain = "背景使用的颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "填充颜色", .m_szEgName = "fillcolor",
      .m_szExplain = "填充时使用的颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "画笔尺寸", .m_szEgName = "pensize",
      .m_szExplain = "画笔的尺寸，最大65535", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "绘图模式", .m_szEgName = "drawmode",
      .m_szExplain = "环绕模式：围绕对象窗口作图，围绕模式：围绕对象窗口作图，窗口模式：在对象窗口范围内作图，切换到“围绕”模式时，系统会清屏", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "环绕\0围绕\0窗口\0" },
    { .m_szName = "底图", .m_szEgName = "pic",
      .m_szExplain = "本属性指定显示在画板背景上的图片", .m_shtType = abi::PropertyKind::Pic,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "底图方式", .m_szEgName = "BackPicMode",
      .m_szExplain = "如果设定了底图，本属性指定画板背景上底图的显示方式", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = "图片拉伸\0图片居中\0图片平铺\0" },
    { .m_szName = "系统内部对象图片组索引", .m_szEgName = "sysimagelist",
      .m_szExplain = "本属性指定系统内部对象头部使用的图片组索引", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "自定义\0海龟\0蝴蝶\0坦克\0红飞机\0蓝飞机\0汽车\0机器人\0蓝机器人\0瓢虫\0轻气球\0" },
    { .m_szName = "自定义对象图片组", .m_szEgName = "userimagelist",
      .m_szExplain = "如果“系统内部对象图片组索引”为“自定义”，本属性指定自定义对象图片组", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "播放间隔", .m_szEgName = "playspace",
      .m_szExplain = "播放对象图片组中图片的间隔时间，单位为毫秒，为0时表示停止播放", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "指定对象图片索引", .m_szEgName = "imagelistindex",
      .m_szExplain = "显示对象图片组中本属性所指定的图片，当“播放间隔”为0时本属性有意义", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "置当前对象", .m_szEgName = "setturtle",
      .m_szExplain = "设计时作用为，只显示被选择对象的变化，运行时作用为，选择指定对象为当前使用的对象，范围与“激活对象”所指定范围相同，如果所置的对象没有激活则使用“激活对象”命令的方式激活，唯一不同的是不会立即刷新显示，注意：设计时只选择对象，而不激活", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "第0个对象\0第1个对象\0第2个对象\0第3个对象\0第4个对象\0第5个对象\0第6个对象\0第7个对象\0第8个对象\0第9个对象\0第10个对象\0第11个对象\0第12个对象\0第13个对象\0第14个对象\0第15个对象\0第16个对象\0第17个对象\0第18个对象\0第19个对象\0" },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "Logo对象",
    .m_szEgName = "logo",
    .m_szExplain = nullptr,
    .m_nCmdCount = 38,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 4000u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 20,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &support_components::Type0::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(ELogoPanel, 0, dataType)
