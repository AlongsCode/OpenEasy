#include "../library.hpp"

// 类型 10「算式解析」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {109};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "算式解析",
    .m_szEgName = "ExpressionParse",
    .m_szExplain = "本类型提供常用的算式解析方法",
    .m_nCmdCount = 1,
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

EDK_REG_TYPE_RECORD(eCalc, 10, dataType)
#endif
