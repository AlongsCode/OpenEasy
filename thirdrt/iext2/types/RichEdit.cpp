#include "../components.hpp"

// 类型 5「超级编辑框」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22};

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
    { .m_szName = "内容格式", .m_szEgName = "ContextType",
      .m_szExplain = "本属性指定对编辑框的内容进行读写时所使用的文本格式", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = "纯文本\0RTF丰富文本\0" },
    { .m_szName = "内容", .m_szEgName = "context",
      .m_szExplain = "本属性所使用的文本格式由“内容格式”属性决定", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "边框", .m_szEgName = "border",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0" },
    { .m_szName = "背景颜色", .m_szEgName = "BackColor",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "是否允许多行", .m_szEgName = "AllowMultiLines",
      .m_szExplain = "本属性设置编辑框是否允许输入多行文本", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "自动换行", .m_szEgName = "AutoNextLine",
      .m_szExplain = "本属性设置编辑框是否支持自动换行", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "只读", .m_szEgName = "ReadOnly",
      .m_szExplain = "本属性设置编辑框是否只能读取而不能写入", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "隐藏选择", .m_szEgName = "HideSel",
      .m_szExplain = "本属性指定失去输入焦点后是否还显示当前被选择的区域", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "最大允许长度", .m_szEgName = "MaxAllowLength",
      .m_szExplain = "本属性设置最大允许输入到编辑框中的字符数目，如为0则输入字符数目不受限制。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "起始选择位置", .m_szEgName = "SelStart",
      .m_szExplain = "返回或设置所选择文本的起始点；0 为位置 1 ，1 为位置 2，如此类推。如果没有文本被选中，则提供当前光标位置", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "被选择字符数", .m_szEgName = "SelLength",
      .m_szExplain = "返回或设置所选择的字符数。如果设置字符数时使用值 -1，则选择编辑框内的所有字符", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "被选择文本", .m_szEgName = "SelText",
      .m_szExplain = "返回或替换当前所选择的文本，文本格式由“内容格式”属性决定", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::CannotInit, .m_szzPickStr = nullptr },
    { .m_szName = "是否已更改", .m_szEgName = "Modified",
      .m_szExplain = "读取本属性可获知编辑框的内容是否已被用户手工更改，运行时写入本属性可以设置其值", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::CannotInit, .m_szzPickStr = nullptr },
};

constexpr abi::event_info events[] = {
    { .m_szName = "内容被改变", .m_szExplain = "当编辑框的内容被修改后即产生此事件",
      .m_dwState = abi::EventState::None, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
    { .m_szName = "选择区被改变", .m_szExplain = "当编辑框的当前选择区被改变后即产生此事件",
      .m_dwState = abi::EventState::None, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr },
};

const abi::lib_data_type_info dataType{
    .m_szName = "超级编辑框",
    .m_szEgName = "RichEdit",
    .m_szExplain = "具有对丰富格式文本的编排和处理支持",
    .m_nCmdCount = 23,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit,
    .m_dwUnitBmpID = 11015u,
    .m_nEventCount = 2,
    .m_pEventBegin = reinterpret_cast<const abi::event_info2*>(events),
    .m_nPropertyCount = 21,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &iext2_GetInterface_RichEdit,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(iext2, 5, dataType)
