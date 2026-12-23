#include "../library.hpp"

// 命令 19「取本机端口」

namespace {
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) noexcept {
    edk_lib::sock_lib::cmd_get_local_port_old(result);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取本机端口",
    .m_szEgName = "get_local_port_old",
    .m_szExplain = "本命令已经被“网络客户端”对象内的取本机端口本命令所取代，所以本已经作废.如果执行则返回-1",
    .m_shtCategory = 1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sock, 19, sock_elib_get_local_port_old, implement, command)
