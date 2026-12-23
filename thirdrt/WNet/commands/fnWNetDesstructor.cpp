#include "../library.hpp"

// 命令 1「析构函数」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "析构函数",
    .m_szEgName = "Desstructor",
    .m_szExplain = "“局域网操作”类型的析构函数。隐藏",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectFree | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(WNet, 1, wnet_fnWNetDesstructor,
    wnet::invoke<wnet::Command::Destruct>, command)
