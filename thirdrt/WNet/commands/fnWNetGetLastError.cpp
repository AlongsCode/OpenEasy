#include "../library.hpp"

// 命令 11「取错误信息」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取错误信息",
    .m_szEgName = "GetLastError",
    .m_szExplain = "当调用“局域网操作”的成员命令失败后，可以立即调用该命令来取出相关的错误信息。注意：请仅在调用“局域网操作”的成员命令失败后调用本命令，否则取得的信息没有意义",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(WNet, 11, wnet_fnWNetGetLastError,
    wnet::invoke<wnet::Command::Error>, command)
