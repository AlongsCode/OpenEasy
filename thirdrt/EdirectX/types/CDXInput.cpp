#include "../components.hpp"

// 类型 0「输入设备」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "有边界横向位置", .m_szExplain = "参数值表示横向的有边界位置",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "有边界纵向位置", .m_szExplain = "参数值表示有边界纵向位置",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "无边界横向位置", .m_szExplain = "参数值表示横向的无边界位置",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "无边界纵向位置", .m_szExplain = "参数值表示无边界纵向位置",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "横向位置偏移", .m_szExplain = "参数值表示横向位置的偏移,与上一次位置之差",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "纵向位置偏移", .m_szExplain = "参数值表示纵向位置的偏移,与上一次位置之差",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event1Arguments[] = {
    { .m_szName = "键值", .m_szExplain = "参数值是“键值常量”数据类型中从“键控制器0”到“键控制器9”。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "键状态", .m_szExplain = "参数值 0表示无状态，1表示此键被放开, 2表示此键被第一次被按下, 3表示此键一直按着。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event2Arguments[] = {
    { .m_szName = "有边界横向位置", .m_szExplain = "参数值表示横向的有边界位置",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "有边界纵向位置", .m_szExplain = "参数值表示有边界纵向位置",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "无边界横向位置", .m_szExplain = "参数值表示横向的无边界位置",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "无边界纵向位置", .m_szExplain = "参数值表示无边界纵向位置",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "横向位置偏移", .m_szExplain = "参数值表示横向位置的偏移,与上一次位置之差",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "纵向位置偏移", .m_szExplain = "参数值表示纵向位置的偏移,与上一次位置之差",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event3Arguments[] = {
    { .m_szName = "键值", .m_szExplain = "参数值是“键值常量”数据类型中从“鼠标左击”到“鼠标中键击”。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "键状态", .m_szExplain = "参数值 0表示无状态，1表示此键被放开, 2表示此键被第一次被按下, 3表示此键一直按着。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event4Arguments[] = {
    { .m_szName = "滚动方向", .m_szExplain = "参数值是0表示向上滚动，1表示向下滚动。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "滚动距离", .m_szExplain = "参数值表示滚动的距离。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_arg_info2 event5Arguments[] = {
    { .m_szName = "键值", .m_szExplain = "参数值是“键值常量”数据类型中和键盘按键相关的值。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "键状态", .m_szExplain = "参数值 0表示无状态，1表示此键被放开, 2表示此键被第一次被按下, 3表示此键一直按着。",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "控制器位置改变", .m_szExplain = "当控制器位置改变触发此事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 6,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "控制器按钮改变", .m_szExplain = "当控制器按钮的状态改变时触发此事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event1Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "鼠标位置改变", .m_szExplain = "当鼠标位置改变时触发此事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 6,
      .m_pEventArgInfo = event2Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "鼠标按键被改变", .m_szExplain = "鼠标按键被改变时触发此事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event3Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "鼠标被滚动", .m_szExplain = "鼠标滚轮被滚动后触发此事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event4Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "键盘按键状态被改变", .m_szExplain = "键盘按键状态被改变后触发此事件。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 2,
      .m_pEventArgInfo = event5Arguments, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "输入设备",
    .m_szEgName = "CDXInput",
    .m_szExplain = "管理各种输入设备，如鼠标，键盘，手柄等。",
    .m_nCmdCount = 49,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 101u,
    .m_nEventCount = 6,
    .m_pEventBegin = events,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = &support_components::Type0::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(EdirectX, 0, dataType)
