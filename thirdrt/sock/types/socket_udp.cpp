#include "../library.hpp"

// 类型 2「网络数据报」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {12, 13, 14, 15, 22, 18};

const abi::lib_data_type_element elements[] = {
    {
        .m_dtType = edk_lib::sock_lib::kPtrSdt,
        .m_pArySpec = nullptr,
        .m_szName = "数据报句柄",
        .m_szEgName = "U_SOCKET",
        .m_szExplain = "数据报句柄",
        .m_dwState = abi::ElementState::Hidden,
        .m_nDefault = 0,
    },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "网络数据报",
    .m_szEgName = "socket_udp",
    .m_szExplain = nullptr,
    .m_nCmdCount = static_cast<std::int32_t>(std::size(methods)),
    .m_pnCmdsIndex = methods,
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

EDK_REG_TYPE_RECORD(sock, 2, dataType)
#endif
