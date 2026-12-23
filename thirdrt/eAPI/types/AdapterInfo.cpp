#include "../library.hpp"

// 类型 7「网卡信息」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "网卡名称", .m_szEgName = "AdapterName",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "序号", .m_szEgName = "Index",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "物理地址", .m_szEgName = "MacAddress",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "IP地址", .m_szEgName = "IPAddress",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "子网掩码", .m_szEgName = "MaskAddress",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "默认网关", .m_szEgName = "Gateway",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "Wins服务器地址", .m_szEgName = "WinsServerAddress",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "DHCP服务器地址", .m_szEgName = "DHCPServerAddress",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "网卡信息",
    .m_szEgName = "AdapterInfo",
    .m_szExplain = "网卡详细信息。",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = edk::dt_state_cross(),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 8,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(eAPI, 7, dataType)
