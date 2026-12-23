#include "../library.hpp"

// 类型 0「节点」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = sizeof(void*) == 8 ? abi::sdt_ptr : abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "节点的指针", .m_szEgName = "NodePointer",
      .m_szExplain = "无", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "节点",
    .m_szEgName = "ENode",
    .m_szExplain = "该数据类型是一种带有属性数据的节点数据类型，一个节点可以拥有零个或多个属性数据",
    .m_nCmdCount = 13,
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

EDK_REG_TYPE_RECORD(EDataStructure, 0, dataType)
