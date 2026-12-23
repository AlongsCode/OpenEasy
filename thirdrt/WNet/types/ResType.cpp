#include "../library.hpp"

// 类型 1「资源类型」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "全部", .m_szEgName = "Any",
      .m_szExplain = "共享文件夹和共享打印机", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "共享文件夹", .m_szEgName = "SharedFolder",
      .m_szExplain = "共享文件夹类型", .m_dwState = abi::ElementState::None, .m_nDefault = 1 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "共享打印机", .m_szEgName = "SharedPrinter",
      .m_szExplain = "共享打印机类型", .m_dwState = abi::ElementState::None, .m_nDefault = 2 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "资源类型",
    .m_szEgName = "ResType",
    .m_szExplain = "",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = abi::DataTypeState::Enum | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 3,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(WNet, 1, dataType)
