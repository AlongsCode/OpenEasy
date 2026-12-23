#include "../components.hpp"

// 类型 0「数据库连接」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 53, 3, 4, 5, 6, 7, 8, 54, 55, 9, 10, 11};

constexpr abi::unit_property properties[] = {
    { .m_szName = "左边", .m_szEgName = "left",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "顶边", .m_szEgName = "top",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "宽度", .m_szEgName = "width",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "高度", .m_szEgName = "height",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "标记", .m_szEgName = "tag",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "可视", .m_szEgName = "visible",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "禁止", .m_szEgName = "disable",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "鼠标指针", .m_szEgName = "MousePointer",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Cursor,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "最后错误", .m_szEgName = "LastError",
      .m_szExplain = "获取最后错误文本", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "是否已连接", .m_szEgName = "IsConnect",
      .m_szExplain = "是否已经连接", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "对象提供者", .m_szEgName = "ProviderName",
      .m_szExplain = "对象提供者名称", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "引擎版本", .m_szEgName = "Version",
      .m_szExplain = "数据引擎版本", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "数据库连接",
    .m_szEgName = "DBConnection",
    .m_szExplain = "本类型用来连接大多数数据库，起到数据库连接的作用。连接后，请使用“记录集”类型绑定连接（记录集.置连接()）后读写数据库数据。",
    .m_nCmdCount = 15,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider,
    .m_dwUnitBmpID = 105u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 12,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &support_components::Type0::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(eDB, 0, dataType)
