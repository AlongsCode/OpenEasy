#include "../library.hpp"

// 类型 12「矩形」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "左边", .m_szEgName = "left",
      .m_szExplain = "矩形的左边X坐标值", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "顶边", .m_szEgName = "top",
      .m_szExplain = "矩形的顶边Y坐标值", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "右边", .m_szEgName = "right",
      .m_szExplain = "矩形的右边X坐标值", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "底边", .m_szEgName = "bottom",
      .m_szExplain = "矩形的底边Y坐标值", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "矩形",
    .m_szEgName = "rect",
    .m_szExplain = "矩形的区域",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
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

EDK_REG_TYPE_RECORD(EdirectX, 12, dataType)
