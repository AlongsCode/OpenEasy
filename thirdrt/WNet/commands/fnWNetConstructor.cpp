#include "../library.hpp"

// 命令 0「构造函数」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "构造函数",
    .m_szEgName = "Constructor",
    .m_szExplain = "“局域网操作”类型的构造函数。隐藏",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectConstruct | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(WNet, 0, wnet_fnWNetConstructor,
    wnet::invoke<wnet::Command::Construct>, command)
