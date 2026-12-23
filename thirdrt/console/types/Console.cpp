#include "../library.hpp"

// 类型 0「控制台对象」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};

const abi::lib_data_type_element elements[] = {
    {
        .m_dtType = edk_lib::console::kPtrSdt,
        .m_pArySpec = nullptr,
        .m_szName = "控制台句柄",
        .m_szEgName = "ConsoleHandle",
        .m_szExplain = "控制台句柄",
        .m_dwState = abi::ElementState::Hidden,
        .m_nDefault = 0,
    },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "控制台对象",
    .m_szEgName = "Console",
    .m_szExplain = nullptr,
    .m_nCmdCount = 12,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 1,
    .m_pElementBegin = elements,
};

} // namespace

EDK_REG_TYPE_RECORD(console, 0, dataType)
#endif
