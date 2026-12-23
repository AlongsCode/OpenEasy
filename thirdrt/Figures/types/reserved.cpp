#include "../library.hpp"

// 原库保留空类型槽位。
namespace {
constexpr abi::lib_data_type_info dataType{
    .m_szName = "",
    .m_szEgName = "",
    .m_szExplain = nullptr,
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = abi::DataTypeState::None,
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

EDK_REG_TYPE_RECORD(Figures, 2, dataType)
EDK_REG_TYPE_RECORD(Figures, 3, dataType)
EDK_REG_TYPE_RECORD(Figures, 4, dataType)
