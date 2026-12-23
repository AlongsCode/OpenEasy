#include "../components.hpp"

// 类型 7「动画框」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117};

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
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0" },
    { .m_szName = "背景颜色", .m_szEgName = "BackColor",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "背景图片", .m_szEgName = "pic",
      .m_szExplain = "本属性指定显示在动画框上的背景图片", .m_shtType = abi::PropertyKind::Pic,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "显示方式", .m_szEgName = "PicDrawMode",
      .m_szExplain = "如果设定了背景图片，本属性指定其起始显示方式", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::GroupLine | abi::PropertyState::OsWindows, .m_szzPickStr = "图片居左上\0缩放图片\0图片居中\0图片平铺\0" },
    { .m_szName = "画笔类型", .m_szEgName = "PenStyle",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "空笔\0直线\0划线\0点线\0点划线\0双点划线\0内直线\0" },
    { .m_szName = "画出方式", .m_szEgName = "DrawRop2",
      .m_szExplain = "有关各种画出方式的说明为： 0、黑色：始终画出黑色；1、非或笔：或笔的相反；2、与非笔：背景色以及画笔反相二者共有颜色的组合；3、非复制笔：复制笔的相反；4、与笔非：画笔以及已有颜色反相二者共有颜色的组合；5、反转：已有颜色的反相；6、异或笔：画笔的颜色以及已有颜色的组合，只取其一；7、非与笔：与笔的相反；8、与笔：画笔和已有二者共有颜色的组合；9、非异或笔：异或笔的相反；10、无操作：原有保持不变。该设置实际上关闭画笔；11、或非笔：已有颜色与画笔颜色反相的组合；12、复制笔（缺省值）：画笔颜色；13、或笔非：画笔颜色与已有颜色的反相的组合；14、或笔：画笔颜色与已有颜色的组合；15、白色：始终画出白色", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "黑色\0非或笔\0与非笔\0非复制笔\0与笔非\0反转\0异或笔\0非与笔\0与笔\0非异或笔\0无操作\0或非笔\0复制笔\0或笔非\0或笔\0白色\0" },
    { .m_szName = "画笔粗细", .m_szEgName = "PenWidth",
      .m_szExplain = "单位为像素，如果为0，表示画笔的粗细为一个像素点。注意：当画笔类型为划线、点线、点划线、双点划线时，本属性无效，画笔宽度始终为一个像素点", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "画笔颜色", .m_szEgName = "PenColor",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "刷子类型", .m_szEgName = "BrushStyle",
      .m_szExplain = "各种格式刷子将使用当前文本背景颜色作为刷子背景颜色", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "空刷子\0颜色刷子\0右斜线\0直交叉线\0斜交叉线\0左斜线\0横线\0竖线\0 5%色点\0 10%色点\0 20%色点\0 25%色点\0 30%色点\0 40%色点\0 50%色点\0 60%色点\0 70%色点\0 75%色点\0 80%色点\0 90%色点\0浅色上对角线\0浅色下对角线\0深色上对角线\0深色下对角线\0宽上对角线\0宽下对角线\0浅色竖线\0浅色横线\0窄竖线\0窄横线\0深色竖线\0深色横线\0上对角虚线\0下对角虚线\0横虚线\0竖虚线\0小纸屑\0大纸屑\0之字形\0波浪线\0对角砖形\0横向砖形\0纺织物\0方格呢\0草皮\0虚格线\0点式菱形\0瓦形\0棚架\0球体\0小网格\0大网格\0小棋盘\0大棋盘\0空心菱形\0实心菱形\0" },
    { .m_szName = "刷子颜色", .m_szEgName = "BrushColor",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "文本颜色", .m_szEgName = "TextColor",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "文本背景颜色", .m_szEgName = "TextBackColor",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::ColorTrans,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "字体", .m_szEgName = "font",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Font,
      .m_wState = abi::PropertyState::GroupLine | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info event0Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供鼠标事件发生位置所在相关物体的标识值，小于等于0表示无相关物体",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event1Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供鼠标事件发生位置所在相关物体的标识值，小于等于0表示无相关物体",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event2Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供鼠标事件发生位置所在相关物体的标识值，小于等于0表示无相关物体",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "已被按下物体", .m_szExplain = "如果当前鼠标左键已经被按下，且鼠标左键按下时位置处于某物体上，则本参数提供该物体的标识值; 如果当前鼠标左键已经被按下，且鼠标左键按下时位置不处于任何物体上，则本参数值为-1; 如果当前鼠标左键未被按下，则本参数值为0",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event3Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供鼠标事件发生位置所在相关物体的标识值，小于等于0表示无相关物体",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event4Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供鼠标事件发生位置所在相关物体的标识值，小于等于0表示无相关物体",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event5Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供鼠标事件发生位置所在相关物体的标识值，小于等于0表示无相关物体",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "已被按下物体", .m_szExplain = "如果当前鼠标左键已经被按下，且鼠标左键按下时位置处于某物体上，则本参数提供该物体的标识值; 如果当前鼠标左键已经被按下，且鼠标左键按下时位置不处于任何物体上，则本参数值为-1; 如果当前鼠标左键未被按下，则本参数值为0",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event6Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供鼠标事件发生位置所在相关物体的标识值，小于等于0表示无相关物体",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "已被按下物体", .m_szExplain = "如果当前鼠标左键已经被按下，且鼠标左键按下时位置处于某物体上，则本参数提供该物体的标识值; 如果当前鼠标左键已经被按下，且鼠标左键按下时位置不处于任何物体上，则本参数值为-1; 如果当前鼠标左键未被按下，则本参数值为0",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event7Arguments[] = {
    { .m_szName = "横坐标", .m_szExplain = "本参数提供当前鼠标的横坐标位置，相对于所处动画框左边框",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "纵坐标", .m_szExplain = "本参数提供当前鼠标的纵坐标位置，相对于所处动画框上边框",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "已被按下物体", .m_szExplain = "如果当前鼠标左键已经被按下，且鼠标左键按下时位置处于某物体上，则本参数提供该物体的标识值; 如果当前鼠标左键已经被按下，且鼠标左键按下时位置不处于任何物体上，则本参数值为-1; 如果当前鼠标左键未被按下，则本参数值为0",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event8Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供相关物体的标识值",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "横坐标", .m_szExplain = "本参数提供相关物体左边移动到的横坐标位置，相对于所处动画框左边框",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "纵坐标", .m_szExplain = "本参数提供相关物体顶边移动到的纵坐标位置，相对于所处动画框上边框",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event9Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供相关物体的标识值",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "横坐标", .m_szExplain = "本参数提供相关物体左边移动到的横坐标位置，相对于所处动画框左边框",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "纵坐标", .m_szExplain = "本参数提供相关物体顶边移动到的纵坐标位置，相对于所处动画框上边框",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event10Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供相关物体的标识值",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event11Arguments[] = {
    { .m_szName = "碰撞物体标识值", .m_szExplain = "本参数提供主动碰撞方物体的标识值",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "碰撞前横坐标", .m_szExplain = "本参数提供碰撞前主动碰撞方物体的横坐标位置，相对于所处动画框左边框",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "碰撞前纵坐标", .m_szExplain = "本参数提供碰撞前主动碰撞方物体的纵坐标位置，相对于所处动画框左边框",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "被碰撞物体标识值", .m_szExplain = "本参数提供被碰撞物体的标识值",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event12Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供相关物体的标识值",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "碰撞前横坐标", .m_szExplain = "本参数提供碰撞前该物体的横坐标位置，相对于所处动画框左边框",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "碰撞前纵坐标", .m_szExplain = "本参数提供碰撞前该物体的纵坐标位置，相对于所处动画框左边框",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "边界类型", .m_szExplain = "本参数提供碰撞到边界的类型：1:左边界; 2:上边界; 4:右边界; 8:下边界。注意有可能同时碰撞到几个边界，所以应该通过检测相应位来查看具体碰撞到了哪些边界",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event13Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供相关物体的标识值",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event14Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供相关物体的标识值",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event15Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供相关物体的标识值",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event16Arguments[] = {
    { .m_szName = "物体标识值", .m_szExplain = "本参数提供相关物体的标识值",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_arg_info event17Arguments[] = {
    { .m_szName = "键代码", .m_szExplain = "为键常量值，如：“#F1键”、“#回车键” 等等。具体所有的键常量见核心库常量表",
      .m_dwState = abi::EventArgState::None },
    { .m_szName = "功能键状态", .m_szExplain = "用于查看在按下本键的同时各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键",
      .m_dwState = abi::EventArgState::None },
};

constexpr abi::event_info events[] = {
    { .m_szName = "物体左键被按下", .m_szExplain = "当在物体上按下鼠标左键后产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments },
    { .m_szName = "物体右键被按下", .m_szExplain = "当在物体上按下鼠标右键后产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 1,
      .m_pEventArgInfo = event1Arguments },
    { .m_szName = "物体左键被放开", .m_szExplain = "当在物体上放开鼠标左键后产生此事件。如果事件的两个参数值大于0且相同，则可以确认在该物体上发生了左键单击事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 2,
      .m_pEventArgInfo = event2Arguments },
    { .m_szName = "物体右键被放开", .m_szExplain = "当在物体上放开鼠标右键后产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 1,
      .m_pEventArgInfo = event3Arguments },
    { .m_szName = "双击物体", .m_szExplain = "物体被鼠标左键双击后产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 1,
      .m_pEventArgInfo = event4Arguments },
    { .m_szName = "进入物体", .m_szExplain = "当鼠标位置移动进入到某物体内时产生此事件。如果该事件的“已被按下物体”参数值大于0且不等于“物体标识值”参数值，则可以确认有另外物体被鼠标拖曳进了当前物体",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 2,
      .m_pEventArgInfo = event5Arguments },
    { .m_szName = "离开物体", .m_szExplain = "当鼠标位置离开某物体时产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 2,
      .m_pEventArgInfo = event6Arguments },
    { .m_szName = "动画框鼠标位置改变", .m_szExplain = "当在动画框上移动鼠标位置时产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 3,
      .m_pEventArgInfo = event7Arguments },
    { .m_szName = "物体位置将改变", .m_szExplain = "当物体位置即将被改变时产生此事件，返回真允许此改变，返回假不允许",
      .m_dwState = abi::EventState::ReturnBool | abi::EventState::OsWindows, .m_nArgCount = 3,
      .m_pEventArgInfo = event8Arguments },
    { .m_szName = "物体位置已改变", .m_szExplain = "当物体位置已经被改变后产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 3,
      .m_pEventArgInfo = event9Arguments },
    { .m_szName = "物体将销毁", .m_szExplain = "某物体将被销毁前产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 1,
      .m_pEventArgInfo = event10Arguments },
    { .m_szName = "碰撞到物体", .m_szExplain = "某物体前进第一次碰撞到另一同层不同类型值物体时产生此事件。注意只有当物体进行前进动作时(“前进”或“自动前进”命令引发)才会进行碰撞检测，其它情况下不会去检测碰撞",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 4,
      .m_pEventArgInfo = event11Arguments },
    { .m_szName = "碰撞到边界", .m_szExplain = "当某物体前进碰撞到动画框边框后产生此事件。注意只有当物体进行前进动作时(“前进”或“自动前进”命令引发)才会进行碰撞检测，其它情况下不会去检测碰撞",
      .m_dwState = abi::EventState::ReturnBool | abi::EventState::OsWindows, .m_nArgCount = 4,
      .m_pEventArgInfo = event12Arguments },
    { .m_szName = "越出边界", .m_szExplain = "当某物体前进越出动画框边框外后产生此事件。注意只有当物体进行前进动作时(“前进”或“自动前进”命令引发)才会进行此检测",
      .m_dwState = abi::EventState::ReturnBool | abi::EventState::OsWindows, .m_nArgCount = 1,
      .m_pEventArgInfo = event13Arguments },
    { .m_szName = "自动前进停止", .m_szExplain = "当物体自动前进被停止后产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 1,
      .m_pEventArgInfo = event14Arguments },
    { .m_szName = "自动旋转停止", .m_szExplain = "当物体自动旋转被停止后产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 1,
      .m_pEventArgInfo = event15Arguments },
    { .m_szName = "动画播放完毕", .m_szExplain = "当某物体上由“播放动画”命令所指定次数的动画被播放完毕后，产生此事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 1,
      .m_pEventArgInfo = event16Arguments },
    { .m_szName = "监视键被按下", .m_szExplain = "此事件当用户按下一个监视键后发生。监视键被按下事件与普通的按下某键事件相比有以下不同：假设你在按下A键后再同时按下B键，然后放开B键但仍然保持A键的按下状态，那么普通的按下某键事件将不会再发送A键被按下事件，但此时如果A键已被设置为监视键，那么将继续发送A监视键被按下事件",
      .m_dwState = abi::EventState::OsWindows, .m_nArgCount = 2,
      .m_pEventArgInfo = event17Arguments },
};

const abi::lib_data_type_info dataType{
    .m_szName = "动画框",
    .m_szEgName = "CartoonBox",
    .m_szExplain = "提供对动画的支持，可以很方便地用作制作类似游戏或展示等软件",
    .m_nCmdCount = 83,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | static_cast<abi::DataTypeState>(0x4000000u),
    .m_dwUnitBmpID = 11012u,
    .m_nEventCount = 18,
    .m_pEventBegin = reinterpret_cast<const abi::event_info2*>(events),
    .m_nPropertyCount = 21,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &iext2_GetInterface_CartoonBox,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(iext2, 7, dataType)
