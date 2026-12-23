#include "../components.hpp"

// 类型 0「超文本浏览框」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};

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
    { .m_szName = "字体大小", .m_szEgName = "FontSize",
      .m_szExplain = "指定浏览页面时所使用的字体尺寸", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = "最小\0较小\0中等\0较大\0最大\0" },
    { .m_szName = "离线浏览", .m_szEgName = "Offline",
      .m_szExplain = "指定浏览器是否从缓存里面读取超文本页面数据", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "静默", .m_szEgName = "Silent",
      .m_szExplain = "本属性如果为真，则浏览过程中不允许浏览器显示自己的对话框", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "地址", .m_szEgName = "url",
      .m_szExplain = "指定欲显示的网络或本机超文本页面地址。出于安全目的（避免打开别人恶意设定的不安全网页），默认在设计期间仅显示网页地址，运行时才正常显示网页内容。如果确实需要在设计期间预览网页，可临时设置“允许设计时预览”属性为真。", .m_shtType = abi::PropertyKind::FileName,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = "请输入网页文件的名称：\0网页文件 (*.htm;*.html)|*.htm;*.html\0html\0" "0" },
    { .m_szName = "状态条文本", .m_szEgName = "StatusText",
      .m_szExplain = "用作在运行时提供浏览器的当前状态条文本", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "标题", .m_szEgName = "Caption",
      .m_szExplain = "用作在运行时提供浏览器的当前标题文本", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "允许设计时预览", .m_szEgName = "PreviewInDesignMode",
      .m_szExplain = "本属性仅在当前设计期间有效，且每次创建组件或打开易语言源码文件时都默认还原为假。此举既可方便用户在设计期间实时预览网页（以便调整组件大小等属性），又能有效阻止预览别人设定的不安全网页。", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info event3Arguments[] = {
    { .m_szName = "进度百分比", .m_szExplain = "参数值指示当前文档已经被载入的百分比",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event8Arguments[] = {
    { .m_szName = "命令", .m_szExplain = "参数值指示允许状态被改变的命令类型，为以下常量值之一：0: #前进； 1: #后退",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "是否被允许", .m_szExplain = "参数值指示该命令当前是否被允许",
      .m_dwState = abi::EventArgState::Bool },
};

constexpr abi::event_info events[] = {
    { .m_szName = "即将跳转", .m_szExplain = "在浏览器即将跳转到另一个页面之前产生此事件，在事件处理子程序中读取“地址”属性即可得知即将跳转到的地址，返回假不允许跳转，返回真或不返回值允许跳转",
      .m_dwState = abi::EventState::ReturnBool, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
    { .m_szName = "跳转完毕", .m_szExplain = "当浏览器已跳转到另一个页面之后产生此事件，在事件处理子程序中读取“地址”属性即可得知已跳转到的地址",
      .m_dwState = abi::EventState::None, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
    { .m_szName = "载入开始", .m_szExplain = "本事件在“即将跳转”事件之后触发，表示浏览器已开始载入将要显示的文档。注意文档可能会被分批载入。",
      .m_dwState = abi::EventState::None, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
    { .m_szName = "载入进度改变", .m_szExplain = "在浏览器载入文档的过程中，每当文档被载入一部分即触发本事件，用作通知载入进度",
      .m_dwState = abi::EventState::None, .m_nArgCount = 1,
      .m_pEventArgInfo = event3Arguments },
    { .m_szName = "载入完毕", .m_szExplain = "当将要显示在浏览器内的文档被载入完毕后触发本事件。注意文档可能会被分批载入，此事件发生时并不一定意味着整个文档被已载入完毕。另请参考“已就绪”事件。",
      .m_dwState = abi::EventState::None, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
    { .m_szName = "已就绪", .m_szExplain = "当浏览器已经将所需显示的文档处理完毕后发送本事件，在事件处理子程序中读取“地址”属性即可得知已就绪文档的地址",
      .m_dwState = abi::EventState::None, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
    { .m_szName = "状态文本被改变", .m_szExplain = "当浏览器的状态条文本被改变后发送本事件，在事件处理子程序中读取“状态条文本”属性即可得知其内容",
      .m_dwState = abi::EventState::None, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
    { .m_szName = "标题被改变", .m_szExplain = "当浏览器的标题文本被改变后发送本事件，在事件处理子程序中读取“标题”属性即可得知其内容",
      .m_dwState = abi::EventState::None, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
    { .m_szName = "命令状态被改变", .m_szExplain = "当“前进”、“后退”等命令的允许状态被改变后发送此事件，用户程序应该根据状态值允许或禁止对应的按钮或菜单项。",
      .m_dwState = abi::EventState::None, .m_nArgCount = 2,
      .m_pEventArgInfo = event8Arguments },
    { .m_szName = "即将打开新窗口", .m_szExplain = "在浏览器即将打开新窗口浏览另一个页面之前产生此事件，此时属性“状态条文本”里应该包含了即将打开的页面地址，事件处理子程序返回假不允许打开，返回真或不返回值允许打开",
      .m_dwState = abi::EventState::ReturnBool, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
};

const abi::lib_data_type_info dataType{
    .m_szName = "超文本浏览框",
    .m_szEgName = "HtmlViewer",
    .m_szExplain = "提供对HTML页面的浏览支持",
    .m_nCmdCount = 13,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit,
    .m_dwUnitBmpID = 1000u,
    .m_nEventCount = 10,
    .m_pEventBegin = reinterpret_cast<const abi::event_info2*>(events),
    .m_nPropertyCount = 15,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &support_components::HtmlViewerControl::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(HtmlView, 0, dataType)
