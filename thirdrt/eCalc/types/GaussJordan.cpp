#include "../library.hpp"

// 类型 5「联立方程」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {33, 34};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "联立方程",
    .m_szEgName = "GaussJordan",
    .m_szExplain = "本类型用来求解联立方程",
    .m_nCmdCount = 2,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(eCalc, 5, dataType)
#endif
