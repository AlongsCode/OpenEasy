#include "../components.hpp"

// 类型 1「记录集」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {12, 13, 14, 15, 48, 16, 17, 18, 19, 20, 21, 22, 23, 51, 24, 25, 49, 26, 27, 28, 29, 52, 30, 31, 50, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47};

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
    { .m_szName = "是否已打开", .m_szEgName = "IsConnect",
      .m_szExplain = "判断是否已经打开", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "操作状态", .m_szEgName = "Status",
      .m_szExplain = "取得当前操作状态，更新成功", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "记录数量", .m_szEgName = "RecordsCount",
      .m_szExplain = "取得记录的数量。如果为-1，表示ADO当前无法判断记录的数量，或者数据提供者不支持这个属性。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "字段数量", .m_szEgName = "FieldsCount",
      .m_szExplain = "取得字段的数量", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "首记录前", .m_szEgName = "BOF",
      .m_szExplain = "判断当前记录指针是否已在首记录前", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "尾记录后", .m_szEgName = "EOF",
      .m_szExplain = "判断当前记录指针是否已在记录尾后", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
    { .m_szName = "当前位置", .m_szEgName = "Pos",
      .m_szExplain = "当前记录在记录集中的位置，0为第一条记录。如果为-2表示位置未知（多数由于数据提供者 (Provider)不支持IRowsetScroll接口），如为-3表示处于文件开头，如为-4表示文件结尾", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "记录集",
    .m_szEgName = "RecordSet",
    .m_szExplain = "本类型用来打开并操作记录集，与“数据库连接”对象配合使用。操作记录集前应调用“记录集.置连接()”设置关联的数据库连接对象。",
    .m_nCmdCount = 41,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider,
    .m_dwUnitBmpID = 101u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 15,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &support_components::Type1::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(eDB, 1, dataType)
