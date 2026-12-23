#include "../components.hpp"

// 类型 0「代码编辑框」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183};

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
    { .m_szName = "只读模式", .m_szEgName = "ReadOnly",
      .m_szExplain = "只读模式为“真”是代码风格编辑框只能读，不可以编辑。为“假”时可以编辑", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "滚动条", .m_szEgName = "Scroll",
      .m_szExplain = "设置滚动条模式", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "无\0横向滚动条\0纵向滚动条\0横向及纵向滚动条\0" },
    { .m_szName = "空白区域填充模式", .m_szEgName = "WhiteSpace",
      .m_szExplain = "设置空白区域填充模式，空白区域指输入的空格字符或是Tab字符所造成的无可视字符区域，使用点填充空格字符，使用尖头填充Tab字符", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "无\0总是填充\0首字符使用后填充\0" },
    { .m_szName = "空白区域前景颜色", .m_szEgName = "WhiteSpaceFore",
      .m_szExplain = "设置空白区域前景颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "空白区域背景颜色", .m_szEgName = "WhiteSpaceBack",
      .m_szExplain = "设置空白区域前景颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "光标类型", .m_szEgName = "CursorType",
      .m_szExplain = "光标类型", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "普通\0忙\0" },
    { .m_szName = "行结束标志", .m_szEgName = "EolMode",
      .m_szExplain = "设置行结束标志，注：Mac使用\\r，Unix使用\\n，DOS，WINDOWS使用\\r\\n", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "CRLF模式\0CR模式\0LF模式\0" },
    { .m_szName = "显示行结束标志", .m_szEgName = "ViewEol",
      .m_szExplain = "显示行结束标志", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "选择文本前景色", .m_szEgName = "SelForeColor",
      .m_szExplain = "选择文本后，文本的前景色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "选择文本背景色", .m_szEgName = "SelBackColor",
      .m_szExplain = "选择文本后，文本的背景色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "光标颜色", .m_szEgName = "CaretForeColor",
      .m_szExplain = "光标的颜色", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "光标所在行颜色模式", .m_szEgName = "CaretLineVisible",
      .m_szExplain = "是否使用光标所在行的背景颜色", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "光标所在行背景颜色", .m_szEgName = "CaretLineBackColor",
      .m_szExplain = "光标所在行背景颜色，“光标所在行颜色模式”为真时有效", .m_shtType = abi::PropertyKind::Color,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "光标闪烁间隔", .m_szEgName = "CaretPeriod",
      .m_szExplain = "光标闪烁的间隔周期", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "光标宽度", .m_szEgName = "CaretWidth",
      .m_szExplain = "光标的宽度，单位为像素", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = " 0像素\0 1像素\0 2像素\0 3像素\0" },
    { .m_szName = "编码", .m_szEgName = "SetCodePage",
      .m_szExplain = "设置字符编码", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "ANSI\0UNICODE\0" },
    { .m_szName = "显示缩进向导", .m_szEgName = "SetIndentationGuides",
      .m_szExplain = "显示缩进向导，缩进向导是缩进边缘的一条虚线", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "自动换行", .m_szEgName = "SetWrapMode",
      .m_szExplain = "自动换行", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info2 event1Arguments[] = {
    { .m_szName = "接收到的字符", .m_szExplain = "参数值为接收到的字符",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event5Arguments[] = {
    { .m_szName = "功能键状态", .m_szExplain = "用于查看各功能键是否被同时按下。可以为以下常量值或其和： 1、#Ctrl键状态； 2、#Shift键状态； 4、#Alt键状态。要判断是否同时按下了某个功能键，在此参数的值与想要得知的功能键的状态常量值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示同时按下了此功能键",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "单击位置", .m_szExplain = "与旁注栏被单击处相关联的行的开始位置",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "旁注号", .m_szExplain = "被单击旁注的旁注号",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event7Arguments[] = {
    { .m_szName = "列表类型", .m_szExplain = "显示列表命令中所指定的类型",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "文本", .m_szExplain = "被选择的文本",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_arg_info2 event8Arguments[] = {
    { .m_szName = "位置", .m_szExplain = "返回1，表示在上箭头处单击， 返回2，表示在下箭头处单击， 返回0，表示在其它位置单击",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event9Arguments[] = {
    { .m_szName = "位置", .m_szExplain = "在被匹配的文本中的开始位置",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "文本", .m_szExplain = "被选择的文本",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "更新界面", .m_szExplain = "系统允许更新界面时，触发本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "处理新字符", .m_szExplain = "系统处理输入字符后触发本事件，一般使用本事件处理自动完成或提示块",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event1Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "保存点开始", .m_szExplain = "保存点开始时触发本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "保存点结束", .m_szExplain = "保存点结束时触发本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "错误写操作", .m_szExplain = "只读模式下，试图改变编辑框中内容时触发本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "旁注栏被单击", .m_szExplain = "旁注栏被单击时触发本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 3,
      .m_pEventArgInfo = event5Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "显示完成", .m_szExplain = "系统显示完成时触发本事件，用于选择性的更新一些其它的相关窗口",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "用户列表被选择", .m_szExplain = "用户定义列表中的某项被选择时触发本事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event7Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "提示块被单击", .m_szExplain = "提示块被单击时触发，本事件主要用于在函数名过载或函数不同时显示下一个函数原形",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event8Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "自动完成项被选择", .m_szExplain = "自动完成列表中某项被选择时触发本事件，本事件在被选择的文本插入到文档之前被触发，可以使用“取消自动完成”命令在事件处理子程序返回之前取消被选择文本插入到文档中",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event9Arguments, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "代码编辑框",
    .m_szEgName = "CodeStyleEdit",
    .m_szExplain = nullptr,
    .m_nCmdCount = 184,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 7000u,
    .m_nEventCount = 10,
    .m_pEventBegin = events,
    .m_nPropertyCount = 26,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &support_components::CodeStyleEditControl::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(CodeStyleEdit, 0, dataType)
