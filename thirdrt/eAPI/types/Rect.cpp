#include "../library.hpp"

// 类型 1「矩形数据」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "左边", .m_szEgName = "Left",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "顶边", .m_szEgName = "Top",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "右边", .m_szEgName = "Right",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "底边", .m_szEgName = "Bottom",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "矩形数据",
    .m_szEgName = "Rect",
    .m_szExplain = "",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = edk::dt_state_cross(),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 4,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(eAPI, 1, dataType)
