#include "../library.hpp"

// 命令 27「拷贝构造函数」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "拷贝构造函数",
    .m_szEgName = "copy",
    .m_szExplain = nullptr,
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectCopy | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 27, btdownload_fnBtDownCopy,
    bt::command<27>, command)
