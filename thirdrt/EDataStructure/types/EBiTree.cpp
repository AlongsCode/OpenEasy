#include "../library.hpp"

// 类型 4「二叉树」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = sizeof(void*) == 8 ? abi::sdt_ptr : abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "二叉树当前节点指针", .m_szEgName = "BiTreeCurNodePtr",
      .m_szExplain = "无", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = sizeof(void*) == 8 ? abi::sdt_ptr : abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "二叉树根节点指针", .m_szEgName = "BiTreeRootPtr",
      .m_szExplain = "无", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "二叉树",
    .m_szEgName = "EBiTree",
    .m_szExplain = "该数据类型是一种数据容器，其中可以保存“节点”型数据，该容器以二叉树结构存取数据。该二叉树是根据每个节点的键值组织成为二叉排序树，该二叉树的上的任何一个节点的键值一定大于它的左子树节点的键值并且小于右子树节点的键值",
    .m_nCmdCount = 19,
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

EDK_REG_TYPE_RECORD(EDataStructure, 4, dataType)
