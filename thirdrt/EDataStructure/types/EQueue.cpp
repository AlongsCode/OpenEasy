#include "../library.hpp"

// 类型 3「队列」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {43, 44, 45, 46, 47, 48, 49, 50, 51};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = sizeof(void*) == 8 ? abi::sdt_ptr : abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "队列首指针", .m_szEgName = "QueueTopPointer",
      .m_szExplain = "无", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = sizeof(void*) == 8 ? abi::sdt_ptr : abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "队列尾指针", .m_szEgName = "QueueTailPointer",
      .m_szExplain = "无", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "队列中节点的数量", .m_szEgName = "QueueNodeCount",
      .m_szExplain = "无", .m_dwState = abi::ElementState::HasDefaultValue | abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "队列",
    .m_szEgName = "EQueue",
    .m_szExplain = "该数据类型是一种数据容器，其中可以保存“节点”型数据，该容器以“先进先出”的顺序存取数据",
    .m_nCmdCount = 9,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 3,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(EDataStructure, 3, dataType)
