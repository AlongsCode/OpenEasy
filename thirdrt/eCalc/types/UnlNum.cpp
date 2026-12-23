#include "../library.hpp"

// 类型 9「大数」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 110};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = edk_lib::ecalc::kPtrSdt, .m_pArySpec = nullptr,
      .m_szName = "大数运算句柄", .m_szEgName = "UnlNumHandle",
      .m_szExplain = "", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "大数",
    .m_szEgName = "UnlNum",
    .m_szExplain = "本类型提供对无限精度大数运算的支持",
    .m_nCmdCount = 48,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 1,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(eCalc, 9, dataType)
#endif
