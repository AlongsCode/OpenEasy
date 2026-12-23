#include "../library.hpp"

// 类型 2「栈」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {34, 35, 36, 37, 38, 39, 40, 41, 42};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = sizeof(void*) == 8 ? abi::sdt_ptr : abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "栈顶指针", .m_szEgName = "StackTopPointer",
      .m_szExplain = "无", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "栈中节点的数量", .m_szEgName = "StackNodeCount",
      .m_szExplain = "无", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "栈",
    .m_szEgName = "EStack",
    .m_szExplain = "该数据类型是一种数据容器，其中可以保存“节点”型数据，该容器以“后进先出”的顺序存取数据",
    .m_nCmdCount = 9,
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

EDK_REG_TYPE_RECORD(EDataStructure, 2, dataType)
