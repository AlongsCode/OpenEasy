#include "../library.hpp"

// 类型 2「CPU信息」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "制造商", .m_szEgName = "Vendor",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "名称", .m_szEgName = "ProcessorName",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "时钟频率", .m_szEgName = "ClockFrequency",
      .m_szExplain = "单位：MHz", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "描述", .m_szEgName = "Description",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "一级缓存大小", .m_szEgName = "L1 Size",
      .m_szExplain = "单位：KB", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "二级缓存大小", .m_szEgName = "L2 Size",
      .m_szExplain = "单位：KB", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "序列号", .m_szEgName = "SerialNumber",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "数据宽度", .m_szEgName = "bit",
      .m_szExplain = "单位：位", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "CPU信息",
    .m_szEgName = "CPUInfo",
    .m_szExplain = "CPU详细信息。",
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

EDK_REG_TYPE_RECORD(eAPI, 2, dataType)
