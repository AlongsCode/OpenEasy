#include "../library.hpp"

// 命令 62「屏幕析构函数」

#ifndef __E_STATIC_LIB
namespace dx_meta_62 {
constexpr abi::cmd_info command{
    .m_szName = "屏幕析构函数",
    .m_szEgName = "ScreenDestruct",
    .m_szExplain = "默认调用",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectFree | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 62, edirectx_fn_CDXScreen_ScreenDestruct, dx::entry<62>, dx_meta_62::command)
