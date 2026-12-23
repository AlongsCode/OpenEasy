#include "../library.hpp"

// 类型 6「多重回归」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {35};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "多重回归",
    .m_szEgName = "MultipleReg",
    .m_szExplain = "本类型提供方法计算多重回归",
    .m_nCmdCount = 1,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::Hidden | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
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

EDK_REG_TYPE_RECORD(eCalc, 6, dataType)
#endif
