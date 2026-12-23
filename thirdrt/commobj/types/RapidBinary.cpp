#include "../library.hpp"

#ifndef __E_STATIC_LIB
// 类型 1「快速字节集对象」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {
    80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99,
    100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119,
    120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139
};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = co::kPtrSdt, .m_pArySpec = nullptr,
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
    .m_szName = "快速字节集对象",
    .m_szEgName = "RapidBinary",
    .m_szExplain = "提供对字节集数据的相关操作。在大批量数据操作时，相对于“字节集”有较高的执行效率。",
    .m_nCmdCount = 60,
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

EDK_REG_TYPE_RECORD(commobj, 1, dataType)
#endif
