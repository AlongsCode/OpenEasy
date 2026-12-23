#include "../library.hpp"

// 命令 89「释放」
// 所属类 support_types::Map

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "释放",
    .m_szEgName = "FreeNode",
    .m_szExplain = "释放已经创建的MAP。该命令在离开变量的作用域后，系统会自动调用该方法",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectFree | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 89, edatastructure_fnMapRelease,
    edk::detail::obj_free_thunk<support_types::Map>, command)
