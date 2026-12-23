#include "../library.hpp"

// 类型 1「搜索结果」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {8, 9, 10, 11, 12, 14};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = rx::kPtrSdt, .m_pArySpec = nullptr,
      .m_szName = "this", .m_szEgName = nullptr,
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "搜索结果",
    .m_szEgName = "SearchResult",
    .m_szExplain = "该类型的变量一般用来接收和分析“正则表达式.搜索（）”的返回值",
    .m_nCmdCount = static_cast<std::int32_t>(std::size(methods)),
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = static_cast<std::int32_t>(std::size(elements)),
    .m_pElementBegin = elements,
};

} // namespace

EDK_REG_TYPE_RECORD(RegEx, 1, dataType)
#endif
