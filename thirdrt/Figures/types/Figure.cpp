#include "../components.hpp"

// 类型 1「图形」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59};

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
    { .m_szName = "类型", .m_szEgName = "Kind",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "自定义\0简单文本框\0曲线\0矩形\0平形四边形\0梯形\0菱形\0圆角矩形\0八边形\0等腰三角形\0右三角\0椭圆\0六边形\0十字形\0正五边形\0圆柱形\0圆锥形\0立方体\0棱台\0折角形\0笑脸\0同心圆\0禁止符\0闪电形\0缺角矩形\0弧\0饼\0弦\0尺寸线\0过程\0可选过程\0决策\0数据\0预定义过程\0内部存贮\0文档\0多文档\0终止\0准备\0人工输入\0人工操作\0联系\0离页连接符\0卡片\0资料带\0汇总连接\0或者\0对照\0排序\0摘录\0合并\0库存数据\0延期\0顺序访问存贮器\0磁盘\0直接访问存贮器\0显示\0矩形标注\0圆角矩形标注\0爆炸形1\0爆炸形2\0十字星\0五角星\0八角星\0左箭头\0右箭头\0上箭头\0下箭头\0左右箭头\0上下箭头\0十字箭头\0丁字箭头\0圆角右箭头\0直角上箭头\0虚尾箭头\0燕尾箭头\0五边形箭头\0燕尾\0横线\0竖线\0左箭头横线\0右箭头横线\0双向箭头横线\0上箭头竖线\0下箭头竖线\0双向箭头竖线\0左上直角线\0左下直角线\0右上直角线\0右下直角线\0左上箭头直角线\0左下箭头直角线\0右上箭头直角线\0右下箭头直角线\0左上箭头横环线\0左下箭头横环线\0右上箭头横环线\0右下箭头横环线\0左上箭头竖环线\0左下箭头竖环线\0右上箭头竖环线\0右下箭头竖环线\0左上箭头横折线\0左下箭头横折线\0右上箭头横折线\0右下箭头横折线\0左上箭头竖折线\0左下箭头竖折线\0右上箭头竖折线\0右下箭头竖折线\0" },
    { .m_szName = "基本属性", .m_szEgName = "Properties",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Customize,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "底色", .m_szEgName = "BackColor",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::ColorTrans,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "", .m_szExplain = "",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_text },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "", .m_szExplain = "",
      .m_dwState = abi::EventState::Hidden | abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "图形",
    .m_szEgName = "Figure",
    .m_szExplain = "",
    .m_nCmdCount = 20,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::Hidden | abi::DataTypeState::WindowUnit | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 311u,
    .m_nEventCount = 1,
    .m_pEventBegin = events,
    .m_nPropertyCount = 11,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &support_components::Type1::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(Figures, 1, dataType)
