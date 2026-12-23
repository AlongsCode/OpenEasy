#include "../components.hpp"

// 类型 14「打开图片文件对话框」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {34};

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
    { .m_szName = "文件名", .m_szEgName = "FileName",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "过滤器", .m_szEgName = "Filter",
      .m_szExplain = "过滤器文本由单个或多个成对的文本串组成，每对文本串的第一个描述显示形式，如：“文本文件（*.txt）”；第二个指定实际的过滤匹配符，如：“*.txt”，所有各文本串之间用“|”号隔开。如果为空，组件将提供默认过滤器。", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "初始过滤器", .m_szEgName = "FilterIndex",
      .m_szExplain = "指定初始的过滤器，0为第一个过滤器。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::HasIndent | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "初始目录", .m_szEgName = "InitalDir",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "默认文件后缀", .m_szEgName = "DefaultExt",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "创建时提示", .m_szEgName = "CrteatePrompt",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "文件必须存在", .m_szEgName = "FileMustExist",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "目录必须存在", .m_szEgName = "PathMustExist",
      .m_szExplain = "", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::Hidden | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "打开图片文件对话框",
    .m_szEgName = "OpenPictureDialog",
    .m_szExplain = "",
    .m_nCmdCount = 1,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 112u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 16,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &vclbase_GetInterface_OpenPictureDialog,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(vclbase, 14, dataType)
