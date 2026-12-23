#include "../library.hpp"

// 类型 3「微积分」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {29, 30, 31};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "微积分",
    .m_szEgName = "Calculous",
    .m_szExplain = "本类型用来处理常见的微积分计算",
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

EDK_REG_TYPE_RECORD(eCalc, 3, dataType)
#endif
