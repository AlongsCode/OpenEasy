#include "../library.hpp"

// 类型 2「傅立叶变换」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {24, 25, 26, 27, 28};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "傅立叶变换",
    .m_szEgName = "FourierTransform",
    .m_szExplain = "本类型用来计算傅立叶变换",
    .m_nCmdCount = 5,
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

EDK_REG_TYPE_RECORD(eCalc, 2, dataType)
#endif
