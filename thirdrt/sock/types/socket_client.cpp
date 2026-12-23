#include "../library.hpp"

// 类型 1「网络客户端」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {8, 9, 10, 11, 21, 18};

const abi::lib_data_type_element elements[] = {
    {
        .m_dtType = edk_lib::sock_lib::kPtrSdt,
        .m_pArySpec = nullptr,
        .m_szName = "连接句柄",
        .m_szEgName = "C_SOCKET",
        .m_szExplain = "连接句柄",
        .m_dwState = abi::ElementState::Hidden,
        .m_nDefault = 0,
    },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "网络客户端",
    .m_szEgName = "socket_client",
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

EDK_REG_TYPE_RECORD(sock, 1, dataType)
#endif
