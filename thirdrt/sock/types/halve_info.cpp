#include "../library.hpp"

// 类型 3「对方信息」
#ifndef __E_STATIC_LIB
namespace {

const abi::lib_data_type_element elements[] = {
    {
        .m_dtType = abi::sdt_text,
        .m_pArySpec = nullptr,
        .m_szName = "对方IP",
        .m_szEgName = "halve_ip",
        .m_szExplain = "对方IP",
        .m_dwState = abi::ElementState::None,
        .m_nDefault = 0,
    },
    {
        .m_dtType = abi::sdt_int,
        .m_pArySpec = nullptr,
        .m_szName = "对方端口",
        .m_szEgName = "halve_port",
        .m_szExplain = "对方端口",
        .m_dwState = abi::ElementState::None,
        .m_nDefault = 0,
    },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "对方信息",
    .m_szEgName = "halve_info",
    .m_szExplain = nullptr,
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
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

EDK_REG_TYPE_RECORD(sock, 3, dataType)
#endif
