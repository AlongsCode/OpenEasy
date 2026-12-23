#include "../library.hpp"

// 类型 5「树」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = sizeof(void*) == 8 ? abi::sdt_ptr : abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "树当前节点指针", .m_szEgName = "TreeCurNodePtr",
      .m_szExplain = "无", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = sizeof(void*) == 8 ? abi::sdt_ptr : abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "树根节点指针", .m_szEgName = "TreeRootPtr",
      .m_szExplain = "无", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "树",
    .m_szEgName = "ETree",
    .m_szExplain = "该数据类型是一种数据容器，其中可以保存“节点”型数据，该容器以普通树结构存取数据",
    .m_nCmdCount = 16,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 2,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(EDataStructure, 5, dataType)
