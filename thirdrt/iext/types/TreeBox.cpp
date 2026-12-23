#include "../components.hpp"

// 类型 0「树型框」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 87, 12, 13, 14, 15, 16, 17, 18, 83, 84, 85, 88, 89};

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
    { .m_szName = "边框", .m_szEgName = "border",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0" },
    { .m_szName = "文本颜色", .m_szEgName = "TextColor",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "背景颜色", .m_szEgName = "BackColor",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "显示加减框", .m_szEgName = "button",
      .m_szExplain = "本属性指定是否显示加减框", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "显示连线", .m_szEgName = "line",
      .m_szExplain = "本属性指定是否显示连接线", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "显示根部线", .m_szEgName = "RootLine",
      .m_szExplain = "本属性指定是否从根部显示连接线", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "允许编辑", .m_szEgName = "Editable",
      .m_szExplain = "本属性指定是否允许编辑标签内容", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "始终显示选择项", .m_szEgName = "ShowSelAlways",
      .m_szExplain = "本属性指定是否始终显示当前被选择项目，即使树型框失去焦点", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "现行选中项", .m_szEgName = "CurSel",
      .m_szExplain = "本属性指定树型框中现行被选中项目的位置，位置值从 0 开始， -1 表示现行没有被选中的项目", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "行高", .m_szEgName = "ItemHeight",
      .m_szExplain = "本属性指定树型框中项目行的显示高度，单位为像素， -1 表示使用系统默认值", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "字体", .m_szEgName = "font",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Font,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "图片组", .m_szEgName = "ImageList",
      .m_szExplain = "为树型框提供标志图片", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "项目", .m_szEgName = nullptr,
      .m_szExplain = "本属性指定各树型框项目", .m_shtType = abi::PropertyKind::Customize,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "结束编辑文本", .m_szEgName = nullptr,
      .m_szExplain = "本属性仅在运行时有效，用作为“结束编辑”事件的处理子程序提供标题被编辑后的内容", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "是否有检查框", .m_szEgName = nullptr,
      .m_szExplain = "本属性指定是否在各树型框项目标题前添加检查框", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "检查框图片组", .m_szEgName = "StateImageList",
      .m_szExplain = "为检查框提供标志图片，仅在“是否有检查框”属性为真时有效。图片个数不能多于15，通常前三幅图片分别表示检查框的未选中、选中、半选中状态。默认情况下有三幅图片，在本属性为空时生效。", .m_shtType = abi::PropertyKind::ImageList,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "检查框状态数", .m_szEgName = nullptr,
      .m_szExplain = "指定检查框有几个状态。检查框将在各状态之间循环切换，每个状态分别使用“检查框图片组”中相应位置的图片。此属性值应大于零并小于等于“检查框图片组”中的图片个数，否则以图片个数为准。仅在“是否有检查框”属性为真时有效。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info event0Arguments[] = {
    { .m_szName = "选择方式", .m_szExplain = "指示是如何操作导致当前选择项目被改变的： 0：键盘； 1：鼠标； 2：未知",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event2Arguments[] = {
    { .m_szName = "项目索引", .m_szExplain = "指示即将进入或结束编辑状态的项目的索引，从 0 开始",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event3Arguments[] = {
    { .m_szName = "项目索引", .m_szExplain = "指示即将进入或结束编辑状态的项目的索引，从 0 开始",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event4Arguments[] = {
    { .m_szName = "项目索引", .m_szExplain = "指示即将扩展或收缩显示下属子项目的项目索引，从 0 开始",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event5Arguments[] = {
    { .m_szName = "项目索引", .m_szExplain = "指示即将扩展或收缩显示下属子项目的项目索引，从 0 开始",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event7Arguments[] = {
    { .m_szName = "表项索引", .m_szExplain = "指示其检查框状态发生变化的表项索引，从 0 开始",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "检查框状态", .m_szExplain = "默认情况下，0：未选中，1：选中，2：半选中。",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_info events[] = {
    { .m_szName = "项目被选择", .m_szExplain = "如果当前选择项目被改变即产生此事件",
      .m_dwState = abi::EventState::None, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments },
    { .m_szName = "双击项目", .m_szExplain = "当使用鼠标左键在某项目上双击时产生此事件",
      .m_dwState = abi::EventState::None, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
    { .m_szName = "开始编辑", .m_szExplain = "当项目进入标题编辑状态前产生此事件，要产生本事件“允许编辑”属性必须为真。事件处理子程序返回假则不允许进入编辑状态，返回真或不返回值允许进入",
      .m_dwState = abi::EventState::ReturnBool, .m_nArgCount = 1,
      .m_pEventArgInfo = event2Arguments },
    { .m_szName = "结束编辑", .m_szExplain = "当项目结束标题编辑状态前产生此事件，要产生本事件“允许编辑”属性必须为真。在事件处理子程序中读取“结束编辑文本”属性可以得知标题被编辑后的内容，事件处理子程序返回假不允许使用编辑后的内容替换原有标题，返回真或不返回值则允许替换",
      .m_dwState = abi::EventState::ReturnBool, .m_nArgCount = 1,
      .m_pEventArgInfo = event3Arguments },
    { .m_szName = "即将扩展", .m_szExplain = "当某项目即将被扩展以显示出下属子项目时产生本事件，返回真或不返回值允许扩展，否则将中止扩展",
      .m_dwState = abi::EventState::ReturnBool, .m_nArgCount = 1,
      .m_pEventArgInfo = event4Arguments },
    { .m_szName = "即将收缩", .m_szExplain = "当某项目即将被收缩以隐藏下属子项目时产生本事件，返回真或不返回值允许收缩，否则将中止收缩",
      .m_dwState = abi::EventState::ReturnBool, .m_nArgCount = 1,
      .m_pEventArgInfo = event5Arguments },
    { .m_szName = "右键单击项目", .m_szExplain = "当使用鼠标右键在某项目上单击时产生此事件",
      .m_dwState = abi::EventState::None, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
    { .m_szName = "检查框状态被改变", .m_szExplain = "当用户操作（如被鼠标单击或按下键盘空格键）导致检查框选中状态被改变时产生此事件。仅在属性“是否有检查框”值为真的情况下才可能产生此事件。通过代码设置检查框状态不会触发此事件。",
      .m_dwState = abi::EventState::None, .m_nArgCount = 2,
      .m_pEventArgInfo = event7Arguments },
};

const abi::lib_data_type_info dataType{
    .m_szName = "树型框",
    .m_szEgName = "TreeBox",
    .m_szExplain = nullptr,
    .m_nCmdCount = 25,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit,
    .m_dwUnitBmpID = 1131u,
    .m_nEventCount = 8,
    .m_pEventBegin = reinterpret_cast<const abi::event_info2*>(events),
    .m_nPropertyCount = 25,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &iext_GetInterface_TreeBox,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(iext, 0, dataType)
