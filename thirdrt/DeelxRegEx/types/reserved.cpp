#include "../library.hpp"

// 原库 2..4 号空保留类型槽。
namespace {
constexpr abi::lib_data_type_info reserved{
    .m_szName = "",
    .m_szEgName = "",
    .m_szExplain = "",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = abi::DataTypeState::Hidden,
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr,
};
} // namespace

EDK_REG_TYPE_RECORD(DeelxRegEx, 2, reserved)
EDK_REG_TYPE_RECORD(DeelxRegEx, 3, reserved)
EDK_REG_TYPE_RECORD(DeelxRegEx, 4, reserved)
