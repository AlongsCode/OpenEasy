#include "workspace.h"

using workspace::Kind;
using namespace workspace;
#define UNIT_INTERFACE(type, kind) \
extern "C" abi::pfn_interface_t EDK_WINAPI winworkspace_GetInterface_##type(abi::InterfaceId id) { \
    return workspace::query(Kind::kind, id); \
}
UNIT_INTERFACE(MDIClient, Client)
UNIT_INTERFACE(MDIChild, Document)
UNIT_INTERFACE(DockManager, Dock)
UNIT_INTERFACE(DockPane, Pane)

extern "C" abi::notify_ret_t EDK_WINAPI winworkspace_ProcessNotifyLib(
    abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {
template<Op op>
void EDK_CDECL invoke(abi::mdata_inf* result, int count, abi::mdata_inf* args) noexcept {
    abi::mdata_inf tmp{};
    if (!result) result = &tmp;
    result->m_int64 = 0;
    if (args && count > 0) execute(op, result, count, args);
}
#ifndef __E_STATIC_LIB
using P = abi::PropertyKind;
constexpr auto standard = abi::PropertyState::FixedSlotMask;
constexpr auto win = abi::PropertyState::OsWindows;
#define STANDARD_PROPS \
    {"左边","Left","",P::Int,standard}, {"顶边","Top","",P::Int,standard}, \
    {"宽度","Width","",P::Int,standard}, {"高度","Height","",P::Int,standard}, \
    {"标记","Tag","",P::Text,standard}, {"可视","Visible","",P::Bool,standard}, \
    {"禁止","Disabled","",P::Bool,standard}, {"鼠标指针","MousePointer","",P::Cursor,standard}
constexpr abi::unit_property client_props[]{STANDARD_PROPS,
    {"自动充满","Fill","在普通窗口中自动占满父窗口客户区。",P::Bool,win},
    {"文档标签条","DocTabs","底部共享多文档切换标签条：自动（超过1个文档显示）/始终显示/隐藏。",P::PickInt,win,"自动\0始终显示\0隐藏\0"}};
constexpr abi::unit_property dock_props[]{STANDARD_PROPS,
    {"自动充满","Fill","在普通窗口中自动占满父窗口客户区。",P::Bool,win},
    {"可拖动菜单","DockMenu","将所属窗口的菜单放入可四边停靠和浮动的经典菜单条。",P::Bool,win}};
constexpr abi::unit_property document_props[]{STANDARD_PROPS,
    {"标题","Title","创建时未指定标题则采用样板标题。",P::Text,win},
    {"自动充满","Fill","仅有一个直接子组件时自动铺满文档。",P::Bool,win},
    {"初始最大化","Maximized","创建时占满 MDI 客户区。",P::Bool,win}};
constexpr abi::unit_property pane_props[]{STANDARD_PROPS,
    {"标题","Title","双击标题栏切换浮动与停靠。",P::Text,win},
    {"停靠位置","Side","自动按设计位置判断最近的边。",P::PickInt,win,"自动\0左侧\0右侧\0顶部\0底部\0"},
    {"自动充满","Fill","仅有一个直接子组件时自动铺满面板。",P::Bool,win},
    {"标题栏","CaptionStyle","仅影响停靠状态，浮动时恢复系统标题栏；设为工具条时支持同行并排停靠。",P::PickInt,win,"普通\0紧凑\0隐藏\0工具条\0"}};
constexpr auto ev = abi::EventState::OsWindows | abi::EventState::Version2;
constexpr abi::event_info2 doc_events[]{
    {"创建完毕","已创建全部子组件。",ev,0,nullptr,abi::sdt_null},
    {"尺寸被改变","客户区大小改变。",ev,0,nullptr,abi::sdt_null},
    {"可否被关闭","返回假取消关闭。",ev,0,nullptr,abi::sdt_bool},
    {"将被销毁","文档即将销毁。",ev,0,nullptr,abi::sdt_null},
    {"被激活","文档成为活动子窗口。",ev,0,nullptr,abi::sdt_null}};
constexpr abi::event_info2 pane_events[]{
    {"浮动状态改变","面板已浮动或重新停靠。",ev,0,nullptr,abi::sdt_null},
    {"尺寸被改变","面板可用大小已改变。",ev,0,nullptr,abi::sdt_null}};
constexpr int client_cmds[]{Create,CreateFromTemplate,Current,DocumentCount,Cascade,Horizontal,Vertical,Icons,Next,Previous};
constexpr int document_cmds[]{Close,Activate,FindControl,Size,SetTabColor};
constexpr int pane_cmds[]{Float,Dock,DockBeside,CombineWith,Uncombine,IsFloating,DockSide,PaneClientSize};
constexpr int manager_cmds[]{Arrange,FloatMenu,DockMenu,RefreshMenu,AttachStatusBar,SaveLayout,LoadLayout,SetClassicTheme};
constexpr int dyn_menubar_cmds[]{DynBindWindow,DynUnbind,DynFloat,DynDock,DynRefresh,DynIsFloating,DynDockSide};
constexpr auto flags = abi::DataTypeState::WindowUnit | abi::DataTypeState::Container |
    abi::DataTypeState::CannotGetFocus | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win));
template<size_t N, size_t M>
constexpr abi::lib_data_type_info component(const char* name, const char* en, const char* description,
        const int (&methods)[N], const abi::unit_property (&props)[M], abi::pfn_get_interface_t fn,
        const abi::event_info2* events = nullptr, int count = 0) {
    return {name,en,description,int(N),methods,flags,0,count,events,int(M),props,fn};
}
constexpr auto client = component("MDI客户区","MDIClient","可放置一个或多个 MDI子窗口样板，内置 5.9 经典底部文档标签条。",
    client_cmds,client_props,winworkspace_GetInterface_MDIClient);
constexpr auto document = component("MDI子窗口","MDIChild","设计时放入组件，新建文档时自动复制整棵组件树。",
    document_cmds,document_props,winworkspace_GetInterface_MDIChild,doc_events,int(std::size(doc_events)));
constexpr auto manager = component("停靠管理器","DockManager","容纳停靠面板、同行并排工具条与组合夹，支持布局保存和状态栏让位。",
    manager_cmds,dock_props,winworkspace_GetInterface_DockManager);
constexpr auto pane = component("停靠面板","DockPane","支持 5.9 经典紧凑标题栏、拖边缩放、同行工具条与双区组合停靠。",
    pane_cmds,pane_props,winworkspace_GetInterface_DockPane,pane_events,int(std::size(pane_events)));
constexpr abi::lib_data_type_info dyn_menubar{
    .m_szName = "动态菜单条",
    .m_szEgName = "DynamicMenuBar",
    .m_szExplain = "非可视控制对象：通过窗口句柄动态接管任意窗口的原生菜单，渲染为经典 5.9 可四边停靠、竖排与浮动的菜单条；重复绑定同一窗口自动幂等复用。",
    .m_nCmdCount = int(std::size(dyn_menubar_cmds)),
    .m_pnCmdsIndex = dyn_menubar_cmds,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 1,
    .m_pElementBegin = &edk::object_handle_element
};
constexpr abi::arg_info caption[]{{"标题","文档标题",0,0,abi::sdt_text,0,abi::ArgState::DefaultValueEmpty}};
constexpr abi::arg_info tmpl_args[]{
    {"文档样板","设计时放在本 MDI客户区内的某一个 MDI子窗口样板",0,0,2},
    {"标题","文档标题，省略则沿用样板标题",0,0,abi::sdt_text,0,abi::ArgState::DefaultValueEmpty}};
constexpr abi::arg_info find_args[]{
    {"样板组件","设计时放在 MDI子窗口内的组件",0,0,abi::sdt_all},
    {"当前组件","接收同类型的实例组件",0,0,abi::sdt_all,0,abi::ArgState::ReceiveVar}};
constexpr abi::arg_info size_args[]{
    {"宽度","客户区宽度",0,0,abi::sdt_int,0,abi::ArgState::ReceiveVar},
    {"高度","客户区高度",0,0,abi::sdt_int,0,abi::ArgState::ReceiveVar}};
constexpr abi::arg_info color_arg[]{
    {"颜色值","RGB 颜色值；传 -1 恢复系统默认标签颜色。",0,0,abi::sdt_int}};
constexpr abi::arg_info dock_side_opt[]{
    {"停靠位置","可选：1=左侧、2=右侧、3=顶部、4=底部；省略则沿用上次位置。",0,0,abi::sdt_int,0,abi::ArgState::DefaultValueEmpty}};
constexpr abi::arg_info beside_args[]{
    {"目标面板","要与其同行的另一个停靠面板（工具条模式）",0,0,4},
    {"在右侧","为真放在目标右侧，为假放在目标左侧，默认真。",0,0,abi::sdt_bool,1,abi::ArgState::HasDefaultValue}};
constexpr abi::arg_info combine_args[]{
    {"主面板","要合并到同一停靠区的目标停靠面板（如工作夹与信息面板组合）",0,0,4},
    {"分隔比例","主面板占比千分比（150～850，默认 500 即各占一半）",0,0,abi::sdt_int,500,abi::ArgState::HasDefaultValue}};
constexpr abi::arg_info bind_args[]{
    {"窗口或句柄","目标窗口句柄（整数型/长整数型）或窗口组件本身",0,0,abi::sdt_all},
    {"允许浮动","允许拖出为浮动菜单窗，默认真。",0,0,abi::sdt_bool,1,abi::ArgState::HasDefaultValue},
    {"允许竖排停靠","允许停靠到左侧或右侧并竖排显示，默认真。",0,0,abi::sdt_bool,1,abi::ArgState::HasDefaultValue}};
constexpr abi::arg_info layout_arg[]{
    {"布局数据","由 保存布局() 返回的布局文本",0,0,abi::sdt_text}};
constexpr abi::arg_info statusbar_arg[]{
    {"状态栏或句柄","底部状态栏组件或窗口句柄；传 0 解除绑定。",0,0,abi::sdt_all}};
constexpr abi::arg_info classic_arg[]{
    {"启用经典外观","为真关闭子控件现代扁平主题以呈现 5.95 经典 3D 立体风格；为假恢复系统默认主题。",0,0,abi::sdt_bool,1,abi::ArgState::HasDefaultValue}};
constexpr abi::cmd_info method(const char* name,const char* en,const char* help,abi::data_type_t ret,
                               int count = 0,const abi::arg_info* args = nullptr) {
    return {.m_szName=name,.m_szEgName=en,.m_szExplain=help,.m_shtCategory=-1,
        .m_wState=static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),.m_dtRetValType=ret,
        .m_shtUserLevel=abi::level::simple,.m_nArgCount=count,.m_pBeginArgInfo=args};
}
constexpr abi::lib_info library{
    .m_dwLibFormatVer=abi::lib_format_ver,.m_szGuid="c69fdc09aeab4a8fb13e98a64189b77b",
    .m_nMajorVersion=1,.m_nMinorVersion=4,.m_nRqSysMajorVer=6,.m_nRqSysKrnlLibMajorVer=1,
    .m_szName="Windows 工作区支持库",.m_nLanguage=abi::lang::utf8,
    .m_szExplain="原生多文档窗口（含经典底部文档标签条）、停靠面板、同行并排工具条、双区组合夹与可停靠动态菜单条。",
    .m_dwState=static_cast<abi::LibState>(abi::lib_os(abi::os_win)),
    .m_szAuthor="OpenEasy contributors",.m_nDataTypeCount=5,.m_nCmdCount=38,
    .m_pfnNotify=winworkspace_ProcessNotifyLib};
#endif
}
EDK_REG_TYPE_RECORD(winworkspace, 0, client)
EDK_REG_TYPE_RECORD(winworkspace, 1, document)
EDK_REG_TYPE_RECORD(winworkspace, 2, manager)
EDK_REG_TYPE_RECORD(winworkspace, 3, pane)
EDK_REG_TYPE_RECORD(winworkspace, 4, dyn_menubar)

#define MEMBER(i, op, ...) EDK_DEFINE_NAMED_RAW_CMD(winworkspace, i, winworkspace_##op, invoke<op>, method(__VA_ARGS__))
MEMBER(0, Create, "创建MDI子窗口","CreateDocument","从首个样板新建文档，失败返回空组件。",2,1,caption)
MEMBER(1, Current, "取活动MDI子窗口","ActiveDocument","没有活动文档时返回空组件。",2)
MEMBER(2, Cascade, "层叠","Cascade","层叠排列文档。",abi::sdt_null)
MEMBER(3, Horizontal, "水平平铺","TileHorizontal","上下平铺文档。",abi::sdt_null)
MEMBER(4, Vertical, "垂直平铺","TileVertical","左右平铺文档。",abi::sdt_null)
MEMBER(5, Icons, "排列图标","ArrangeIcons","排列最小化的文档。",abi::sdt_null)
MEMBER(6, Next, "下一窗口","NextDocument","切换至下一文档。",abi::sdt_null)
MEMBER(7, Previous, "上一窗口","PreviousDocument","切换至上一文档。",abi::sdt_null)
MEMBER(8, Close, "关闭","Close","请求关闭，允许事件取消。",abi::sdt_null)
MEMBER(9, Activate, "激活文档","ActivateDocument","激活文档。",abi::sdt_null)
MEMBER(10, FindControl, "取组件","GetControl","通过样板组件取得本窗口内的对应组件。",abi::sdt_bool,2,find_args)
MEMBER(11, Size, "取客户区尺寸","ClientSize","取得可用区域尺寸。",abi::sdt_null,2,size_args)
MEMBER(12, Float, "浮动","Float","浮动为独立工具窗口。",abi::sdt_null)
MEMBER(13, Dock, "停靠","Dock","恢复到停靠位置。",abi::sdt_null)
MEMBER(14, Arrange, "重新布局","Arrange","重新计算停靠面板、工具条和中心区域。",abi::sdt_null)
MEMBER(15, FloatMenu, "菜单浮动","FloatMenu","将托管的可拖动菜单条浮动为独立窗口。",abi::sdt_null)
MEMBER(16, DockMenu, "菜单停靠","DockMenu","将托管的可拖动菜单条恢复停靠到指定边。",abi::sdt_null,1,dock_side_opt)
MEMBER(17, RefreshMenu, "刷新菜单","RefreshMenu","重新读取所属窗口菜单并刷新菜单条。",abi::sdt_null)
MEMBER(18, DockBeside, "并排停靠","DockBeside","将本工具条面板停靠到目标工具条面板的同一行左侧或右侧。",abi::sdt_null,2,beside_args)
MEMBER(19, IsFloating, "是否浮动","IsFloating","返回当前面板是否处于浮动状态。",abi::sdt_bool)
MEMBER(20, DockSide, "取停靠位置","DockSide","返回当前停靠边：1=左侧、2=右侧、3=顶部、4=底部。",abi::sdt_int)
MEMBER(21, DynBindWindow, "绑定窗口","BindWindow","接管目标窗口的原生菜单并安装可停靠菜单条；重复绑定同一窗口自动复用并返回真。",abi::sdt_bool,3,bind_args)
MEMBER(22, DynUnbind, "解绑","Unbind","卸载动态菜单条并将原生菜单完整归还给窗口。",abi::sdt_null)
MEMBER(23, DynFloat, "浮动","Float","将菜单条浮动为独立窗口。",abi::sdt_null)
MEMBER(24, DynDock, "停靠","Dock","将菜单条停靠到指定边（1左/2右/3顶/4底）。",abi::sdt_null,1,dock_side_opt)
MEMBER(25, DynRefresh, "刷新","Refresh","重新读取目标窗口菜单并刷新显示。",abi::sdt_null)
MEMBER(26, DynIsFloating, "是否浮动","IsFloating","返回菜单条当前是否处于浮动状态。",abi::sdt_bool)
MEMBER(27, DynDockSide, "取停靠位置","DockSide","返回菜单条当前停靠边：1=左侧、2=右侧、3=顶部、4=底部。",abi::sdt_int)
MEMBER(28, CreateFromTemplate, "按样板创建MDI子窗口","CreateDocumentFromTemplate","按指定的 MDI子窗口样板新建文档，支持同一客户区多种文档类型。",2,2,tmpl_args)
MEMBER(29, DocumentCount, "取文档数量","DocumentCount","返回当前已打开的 MDI 文档数量。",abi::sdt_int)
MEMBER(30, SetTabColor, "置标签颜色","SetTabColor","设置本子文档在底部文档标签条上的文字颜色；传 -1 恢复默认。",abi::sdt_null,1,color_arg)
MEMBER(31, CombineWith, "组合停靠","CombineWith","将本面板与主面板组合到同一停靠侧，中间提供可拖动分割条。",abi::sdt_null,2,combine_args)
MEMBER(32, Uncombine, "拆分组合","Uncombine","解除双区组合停靠，恢复为独立停靠面板。",abi::sdt_null)
MEMBER(33, SaveLayout, "保存布局","SaveLayout","导出当前菜单条、工具条与停靠面板的完整布局文本。",abi::sdt_text)
MEMBER(34, LoadLayout, "载入布局","LoadLayout","从保存的布局文本一键还原全部停靠与浮动状态。",abi::sdt_bool,1,layout_arg)
MEMBER(35, AttachStatusBar, "绑定状态栏","AttachStatusBar","将底部状态栏纳入停靠管理器底边占位（标准状态条会自动识别）。",abi::sdt_null,1,statusbar_arg)
MEMBER(36, PaneClientSize, "取客户区尺寸","ClientSize","取得停靠面板内部可用客户区尺寸（自动扣除分隔边与紧凑标题栏）。",abi::sdt_null,2,size_args)
MEMBER(37, SetClassicTheme, "置经典外观","SetClassicTheme","一键关闭或恢复托管子控件的 Win10/11 现代主题，呈现易语言 5.95 经典 3D 立体样式。",abi::sdt_null,1,classic_arg)
EDK_DEFINE_SCANNED_GETNEWINF(winworkspace, library)

extern "C" abi::notify_ret_t EDK_WINAPI winworkspace_ProcessNotifyLib(
    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));
        return abi::nr_ok;
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_winworkspace::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("winworkspace_ProcessNotifyLib");
#endif
    default: return abi::nr_err;
    }
}
