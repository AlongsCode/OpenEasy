#include "../library.hpp"

// 类型 2「Sqlite记录集」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {
    180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 199,
    200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219,
    220, 221, 222, 223, 224, 225, 226, 227, 228, 229,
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
    .m_szName = "Sqlite记录集",
    .m_szEgName = "SqliteDataset",
    .m_szExplain = "主要用于处理查询，对应于一个查询结果记录集；同时也可用于执行“非查询类”SQL语句（可含“SQL参数”）",
    .m_nCmdCount = 50,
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

EDK_REG_TYPE_RECORD(sqlite3, 2, dataType)
#endif
