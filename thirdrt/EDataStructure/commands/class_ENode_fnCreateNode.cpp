#include "../library.hpp"

// 命令 0「创建」
// 所属类 support_types::ENode

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "创建",
    .m_szEgName = "CreateNode",
    .m_szExplain = "在内存中创建一个节点的数据类型。该命令在进入变量的作用于后，系统会自动调用",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectConstruct | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 0, edatastructure_fnCreateNode,
    edk::detail::obj_construct_thunk<support_types::ENode>, command)
