#include "../library.hpp"

// 类型 6「表」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {88, 89, 90, 91, 92, 93, 94, 95, 96};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = sizeof(void*) == 8 ? abi::sdt_ptr : abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "", .m_szEgName = "Map",
      .m_szExplain = "", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "表",
    .m_szEgName = "Map",
    .m_szExplain = "该数据类型是一种数据容器，其数据为多个“键-值”对，其中“键”为字节集类型，“值”为“节点”数据。表（Map）的主要用途是在大批量数据中快速查找相应的数据（根据“键”查找“值”）。",
    .m_nCmdCount = 9,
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

EDK_REG_TYPE_RECORD(EDataStructure, 6, dataType)
