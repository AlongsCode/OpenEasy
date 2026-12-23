#include "../components.hpp"

// 类型 8「掩码编辑框」
namespace {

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
    { .m_szName = "掩码", .m_szEgName = "EditMask",
      .m_szExplain = "输入掩码格式,如:\r\nl(L):l表示该位置只可能是一个字母,可用光标键跳过,但不能是其他类型的字符;L表示该位置必须有一个字母.\r\na(A):a表示该位置只可能是一个字母或数字;A表示该位置必须有一个字母或数字.\r\nc(C):c表示该位置只可能是一个字符;C表示该位置必须有一个字符.\r\n<(>):<表示随后的字母均以小写显示,直到遇到\">\"格式字符或者\"<>\"格式符;\">\"则与\"<\"正好相反.\r\n<>:表示不做大小写的转换,以输入时的形式为准.\r\n\\:该格式符之后的那个掩码格式符将被作为数据中的普通字符对待,即作为数据中的一部分.\r\n#:该位置可能是一个数字或正负号.\r\n!:表示输入数据前的空格部分将不被保存在数据中,无\"!\"表示数据后的空格不被保存,\"!\"只能放在掩码格式的第一个字符处.\r\n;(/):标准的分隔符,可以作为数据的一部分保存起来,其中\"/\"号在显示的时候是\"-\"形式.", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "底色", .m_szEgName = "BkColor",
      .m_szExplain = "背景颜色", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "边缘倾斜", .m_szEgName = "BevelEdges",
      .m_szExplain = "编辑框边缘倾斜风格", .m_shtType = static_cast<abi::PropertyKind>(0),
      .m_wState = abi::PropertyState::ReadOnly | abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "左边", .m_szEgName = "beLeft",
      .m_szExplain = "为真则左边缘有倾斜风格", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "顶边", .m_szEgName = "beTop",
      .m_szExplain = "为真则顶边缘有倾斜风格", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "右边", .m_szEgName = "beRight",
      .m_szExplain = "为真则右边缘有倾斜风格", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "底边", .m_szEgName = "beBottom",
      .m_szExplain = "为真则底边缘有倾斜风格", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "边框", .m_szEgName = "Border",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0自定义式\0" },
    { .m_szName = "英文大小写", .m_szEgName = "CharCase",
      .m_szExplain = "英文的大小写", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "正常\0小写\0大写\0" },
    { .m_szName = "只读", .m_szEgName = "ReadOnly",
      .m_szExplain = "为真则不可编辑", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "内容", .m_szEgName = "Text",
      .m_szExplain = "启动时显示的文本内容", .m_shtType = abi::PropertyKind::PickText,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "字体", .m_szEgName = "TxtFont",
      .m_szExplain = "内容字体", .m_shtType = abi::PropertyKind::Font,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "文本颜色", .m_szEgName = "TextColor",
      .m_szExplain = "内容颜色", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "键", .m_szExplain = nullptr,
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "数据被录入", .m_szExplain = "当在掩码编辑框录入任何单个字符时触发该事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "数据被修改", .m_szExplain = "当在掩码编辑框录入符合掩码要求的单个字符时触发该事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "数据格式错误", .m_szExplain = "当被提交数据不符合掩码要求时触发该事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "掩码编辑框",
    .m_szEgName = "MaskEdit",
    .m_szExplain = "",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = abi::DataTypeState::WindowUnit | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 108u,
    .m_nEventCount = 3,
    .m_pEventBegin = events,
    .m_nPropertyCount = 21,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &vclbase_GetInterface_MaskEdit,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(vclbase, 8, dataType)
