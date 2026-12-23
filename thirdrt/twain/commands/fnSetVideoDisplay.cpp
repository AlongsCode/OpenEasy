#include "../components.hpp"

// 命令 6「设置视频显示」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    // args[0] 是接收者。
    twain_components::call(6,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "设置视频显示",
    .m_szEgName = "SetVideoDisplay",
    .m_szExplain = "显示视频显示对话框对当前来源进行设置。注：此对话框是由硬件厂商实现的。有些硬件有可能不支持。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(twain, 6, twain_fnSetVideoDisplay,
    implement, command)
