#include "../library.hpp"

// 命令 1「停止」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    edk_lib::sock_lib::cmd_stop_server(result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "停止",
    .m_szEgName = "stop_server",
    .m_szExplain = "停止网络服务器，释放已绑定端口，成功真，失败返回假",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sock, 1, sock_elib_stop_server, implement, command)
