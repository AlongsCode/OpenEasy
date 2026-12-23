#include "../library.hpp"

// 类型 7「曲线拟合」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {36, 37, 38};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "曲线拟合",
    .m_szEgName = "CurveFit",
    .m_szExplain = "本类型提供方法计算曲线拟合",
    .m_nCmdCount = 3,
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

EDK_REG_TYPE_RECORD(eCalc, 7, dataType)
#endif
