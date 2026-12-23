#include "../library.hpp"

// 类型 11「调色板单元」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "红色值", .m_szEgName = "red",
      .m_szExplain = "调色板单元颜色中红色的值", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "绿色值", .m_szEgName = "green",
      .m_szExplain = "调色板单元颜色中绿色的值", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "兰色值", .m_szEgName = "blue",
      .m_szExplain = "调色板单元颜色中兰色的值", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "透明值", .m_szEgName = "alpha",
      .m_szExplain = "调色板单元颜色中透明值", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "调色板单元",
    .m_szEgName = "PaletteEntry",
    .m_szExplain = "调色板中的一个单元",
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

EDK_REG_TYPE_RECORD(EdirectX, 11, dataType)
