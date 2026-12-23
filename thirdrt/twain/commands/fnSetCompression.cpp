#include "../components.hpp"

// 命令 10「设置压缩格式」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    // args[0] 是接收者。
    twain_components::call(10,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "设置压缩格式",
    .m_szEgName = "SetVideoCompression",
    .m_szExplain = "显示视频压缩对话框对当前来源进行设置。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(twain, 10, twain_fnSetCompression,
    implement, command)
