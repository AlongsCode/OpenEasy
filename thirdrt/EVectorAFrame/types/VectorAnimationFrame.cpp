#include "../components.hpp"

// 类型 0「矢量动画框」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {34, 35, 36, 37, 38, 39, 40, 41, 42, 43};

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
    { .m_szName = "动画文件名", .m_szEgName = "AnimationData",
      .m_szExplain = "指定动画数据文件名，可以为EVA或SWF文件。", .m_shtType = abi::PropertyKind::FileName,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "选择动画文件名\0易动画文件 (*.eva)|*.eva|SWF文件 (*.swf)|*.swf||\0eva\0" },
    { .m_szName = "时钟周期", .m_szEgName = "TimerCycle",
      .m_szExplain = "指定播放动画的时钟周期。-1表示系统自动设置。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "横向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的横向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "纵向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的纵向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件类型", .m_szExplain = "指示鼠标在当前所处矢量组件的类型。可以为“矢量组件类型”数据类型中的常量值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = 0x00000009u },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示鼠标在当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示鼠标在当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event1Arguments[] = {
    { .m_szName = "横向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的横向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "纵向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的纵向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件类型", .m_szExplain = "指示鼠标在当前所处矢量组件的类型。可以为“矢量组件类型”数据类型中的常量值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = 0x00000009u },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示鼠标在当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示鼠标在当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event2Arguments[] = {
    { .m_szName = "横向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的横向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "纵向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的纵向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件类型", .m_szExplain = "指示鼠标在当前所处矢量组件的类型。可以为“矢量组件类型”数据类型中的常量值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = 0x00000009u },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示鼠标在当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示鼠标在当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event3Arguments[] = {
    { .m_szName = "横向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的横向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "纵向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的纵向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件类型", .m_szExplain = "指示鼠标在当前所处矢量组件的类型。可以为“矢量组件类型”数据类型中的常量值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = 0x00000009u },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示鼠标在当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示鼠标在当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event4Arguments[] = {
    { .m_szName = "横向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的横向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "纵向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的纵向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件类型", .m_szExplain = "指示鼠标在当前所处矢量组件的类型。可以为“矢量组件类型”数据类型中的常量值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = 0x00000009u },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示鼠标在当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示鼠标在当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event5Arguments[] = {
    { .m_szName = "滚动距离", .m_szExplain = "表明鼠标滚轮所滚动的距离，大于零表示向前滚动，小于零表示向后滚动。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event6Arguments[] = {
    { .m_szName = "横向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的横向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "纵向位置", .m_szExplain = "指示鼠标在当前所处窗口组件中的纵向位置。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件类型", .m_szExplain = "指示鼠标在当前所处矢量组件的类型。可以为“矢量组件类型”数据类型中的常量值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = 0x00000009u },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示鼠标在当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示鼠标在当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event7Arguments[] = {
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件类型", .m_szExplain = "指示鼠标在当前所处矢量组件的类型。可以为“矢量组件类型”数据类型中的常量值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = 0x00000009u },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示鼠标在当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event8Arguments[] = {
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件类型", .m_szExplain = "指示鼠标在当前所处矢量组件的类型。可以为“矢量组件类型”数据类型中的常量值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = 0x00000009u },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示鼠标在当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event9Arguments[] = {
    { .m_szName = "矢量组件类型", .m_szExplain = "指示鼠标在当前所处矢量组件的类型。可以为“矢量组件类型”数据类型中的常量值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = 0x00000009u },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示鼠标在当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示鼠标在当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event10Arguments[] = {
    { .m_szName = "矢量组件类型", .m_szExplain = "指示鼠标在当前所处矢量组件的类型。可以为“矢量组件类型”数据类型中的常量值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = 0x00000009u },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示鼠标在当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示鼠标在当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event11Arguments[] = {
    { .m_szName = "键代码", .m_szExplain = "为键常量值，如：“#F1键”、“#回车键” 等等。具体所有的键常量见库常量表。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event12Arguments[] = {
    { .m_szName = "键代码", .m_szExplain = "为键常量值，如：“#F1键”、“#回车键” 等等。具体所有的键常量见库常量表。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event13Arguments[] = {
    { .m_szName = "字符代码", .m_szExplain = "输入的字符代码值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件索引", .m_szExplain = "指示当前所处矢量组件的索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "矢量组件名称", .m_szExplain = "指示当前所处矢量组件的实例名称。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event14Arguments[] = {
    { .m_szName = "精灵索引", .m_szExplain = "指示当前被加载的精灵索引。-1表示根精灵。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "帧索引", .m_szExplain = "指示被加载的帧索引。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "组件鼠标左键被按下", .m_szExplain = "当鼠标左键被按下时触发此事件。如果返回真，系统将继续产生左键被按下事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 6,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件鼠标左键被放开", .m_szExplain = "当鼠标左键被放开时触发此事件。如果返回真，系统将继续产生左键被放开事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 6,
      .m_pEventArgInfo = event1Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件鼠标左键被双击", .m_szExplain = "当鼠标左键被双击时触发此事件。如果返回真，系统将继续产生左键被双击事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 6,
      .m_pEventArgInfo = event2Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件鼠标右键被按下", .m_szExplain = "当鼠标右键被按下时触发此事件。如果返回真，系统将继续产生右键被按下事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 6,
      .m_pEventArgInfo = event3Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件鼠标右键被放开", .m_szExplain = "当鼠标右键被放开时触发此事件。如果返回真，系统将继续产生右键被放开事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 6,
      .m_pEventArgInfo = event4Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件鼠标滚轮被滚动", .m_szExplain = "当鼠标滚轮被滚动时触发此事件。本事件只对“矢量编辑框”有效。如果返回真，系统将继续产生滚轮被滚动事件。",
      .m_dwState = abi::EventState::Hidden | abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event5Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件鼠标被移动", .m_szExplain = "当鼠标移动时触发此事件。如果返回真，系统将继续产生被移动事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 6,
      .m_pEventArgInfo = event6Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件鼠标进入", .m_szExplain = "当鼠标指针进入组件后触发此事件。本事件只对“矢量按钮”有效。如果返回真，系统将继续产生进入事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 4,
      .m_pEventArgInfo = event7Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件鼠标离开", .m_szExplain = "当鼠标指针离开组件后触发此事件。本事件只对“矢量按钮”有效。如果返回真，系统将继续产生离开事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 4,
      .m_pEventArgInfo = event8Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件获得焦点", .m_szExplain = "当获得焦点时触发此事件。本事件只对“矢量编辑框”有效。如果返回真，系统将继续产生获得焦点事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 3,
      .m_pEventArgInfo = event9Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件失去焦点", .m_szExplain = "当失去焦点时触发此事件。本事件只对“矢量编辑框”有效。如果返回真，系统将继续产生失去焦点事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 3,
      .m_pEventArgInfo = event10Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件按下某键", .m_szExplain = "当按下某键时触发此事件。本事件只对“矢量编辑框”有效。如果返回真，系统将继续产生按下某键事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 4,
      .m_pEventArgInfo = event11Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件放开某键", .m_szExplain = "当放开某键时触发此事件。本事件只对“矢量编辑框”有效。如果返回真，系统将继续产生放开某键事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 4,
      .m_pEventArgInfo = event12Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "组件字符输入", .m_szExplain = "当在编辑框中输入字符时触发此事件。本事件只对“矢量编辑框”有效。如果返回真，系统将继续产生字符输入事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 3,
      .m_pEventArgInfo = event13Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "一帧被加载后", .m_szExplain = "当一帧被加载后触发此事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event14Arguments, .m_dtRetDataType = abi::sdt_bool },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "矢量动画框",
    .m_szEgName = "VectorAnimationFrame",
    .m_szExplain = "实现了对矢量动画的控制。",
    .m_nCmdCount = 10,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 2000u,
    .m_nEventCount = 15,
    .m_pEventBegin = events,
    .m_nPropertyCount = 10,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &support_components::Type0::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(EVectorAFrame, 0, dataType)
