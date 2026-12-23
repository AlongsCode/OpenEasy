#include "../library.hpp"

// 类型 5「BIOS信息」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "名称", .m_szEgName = "Name",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "制造商", .m_szEgName = "Vendor",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "版权信息", .m_szEgName = "CopyRight",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "日期", .m_szEgName = "ReleaseDate",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "序列号", .m_szEgName = "SerialNumber",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "OEM信息", .m_szEgName = "OEMInfo",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "BIOS信息",
    .m_szEgName = "BIOSInfo",
    .m_szExplain = "BIOS详细信息。",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = edk::dt_state_cross(),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 6,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(eAPI, 5, dataType)
