#include "../library.hpp"

// 命令 2「清屏」

namespace {
void implement(
    [[maybe_unused]] abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    edk_lib::console::cmd_clear(args, argc);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "清屏",
    .m_szEgName = "Clear",
    .m_szExplain = "清空屏幕",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(console, 2, console_elib_Clear,
    implement, command)
