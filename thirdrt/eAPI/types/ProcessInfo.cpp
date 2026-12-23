#include "../library.hpp"

// 类型 8「进程信息」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "进程标识符", .m_szEgName = "ProcessID",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "进程名称", .m_szEgName = "ExeName",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "进程模块标识符", .m_szEgName = "th32ModuleID",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "父进程标识符", .m_szEgName = "th32ParentProcessID",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "线程优先权", .m_szEgName = "pcPriClassBase",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "线程数", .m_szEgName = "cntThreads",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "进程信息",
    .m_szEgName = "ProcessInfo",
    .m_szExplain = "进程详细信息。",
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

EDK_REG_TYPE_RECORD(eAPI, 8, dataType)
