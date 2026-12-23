#include "../library.hpp"

// 命令 88「创建」
// 所属类 support_types::Map

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "创建",
    .m_szEgName = "CreateNode",
    .m_szExplain = "创建MAP。该命令在进入变量的作用于后，系统会自动调用",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectConstruct | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 88, edatastructure_fnMapCreate,
    edk::detail::obj_construct_thunk<support_types::Map>, command)
