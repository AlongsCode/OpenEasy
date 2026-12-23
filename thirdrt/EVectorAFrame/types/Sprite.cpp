#include "../library.hpp"

// 类型 1「精灵」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {44, 45, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "handle", .m_szEgName = "handle",
      .m_szExplain = "handle", .m_dwState = abi::ElementState::HasDefaultValue | abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "精灵",
    .m_szEgName = "Sprite",
    .m_szExplain = "实现了对精灵的控制。",
    .m_nCmdCount = 49,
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

EDK_REG_TYPE_RECORD(EVectorAFrame, 1, dataType)
