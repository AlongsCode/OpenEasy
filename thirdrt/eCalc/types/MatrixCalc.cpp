#include "../library.hpp"

// 类型 1「矩阵运算」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "矩阵运算",
    .m_szEgName = "MatrixCalc",
    .m_szExplain = "本类型用来处理常见的矩阵运算",
    .m_nCmdCount = 11,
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

EDK_REG_TYPE_RECORD(eCalc, 1, dataType)
#endif
