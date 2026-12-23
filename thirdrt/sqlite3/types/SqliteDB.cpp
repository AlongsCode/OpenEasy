#include "../library.hpp"

// 类型 0「Sqlite数据库」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {
    20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
    40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59,
    60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
    80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99,
};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = sq::kPtrSdt, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "Sqlite数据库",
    .m_szEgName = "SqliteDB",
    .m_szExplain = "对应于一个Sqlite数据库，用于数据库的打开/关闭，执行SQL语句，查询，及其它基本操作。",
    .m_nCmdCount = 80,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 10,
    .m_pElementBegin = elements,
};

} // namespace

EDK_REG_TYPE_RECORD(sqlite3, 0, dataType)
#endif
