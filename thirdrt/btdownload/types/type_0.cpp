#include "../library.hpp"

// 类型 0「BT下载」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 18, 19, 21, 23, 24, 26, 27};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int_ptr, .m_pArySpec = nullptr,
      .m_szName = "BT对象句柄", .m_szEgName = nullptr,
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "BT下载",
    .m_szEgName = "BT download",
    .m_szExplain = "",
    .m_nCmdCount = 17,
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

EDK_REG_TYPE_RECORD(btdownload, 0, dataType)
