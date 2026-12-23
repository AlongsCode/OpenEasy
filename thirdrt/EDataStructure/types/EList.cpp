#include "../library.hpp"

// 类型 1「链表」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = sizeof(void*) == 8 ? abi::sdt_ptr : abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "链表当前节点的指针", .m_szEgName = "CurrrentNodePointer",
      .m_szExplain = "无", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "链表中节点的数量", .m_szEgName = "ListNodeCount",
      .m_szExplain = "无", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "链表",
    .m_szEgName = "EList",
    .m_szExplain = "该数据类型是一种数据容器，其中可以保存“节点”型数据，在内存中以数据链形式存在",
    .m_nCmdCount = 21,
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

EDK_REG_TYPE_RECORD(EDataStructure, 1, dataType)
