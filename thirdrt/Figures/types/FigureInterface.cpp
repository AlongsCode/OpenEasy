#include "../library.hpp"

// 类型 5「图形操作接口」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "图形操作接口",
    .m_szEgName = "FigureInterface",
    .m_szExplain = "本对象用于提供设置或读取图形属性值以及其它操作的接口。请通过“图形窗口.取操作接口()”获取本对象。本对象中可能包含一个或多个图形对象的引用，设置属性时针对所有图形，读取属性时只针对第一个图形。",
    .m_nCmdCount = 60,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 10,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(Figures, 5, dataType)
