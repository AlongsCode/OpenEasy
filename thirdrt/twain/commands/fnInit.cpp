#include "../components.hpp"

// 命令 3「初始化」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    // args[0] 是接收者。
    twain_components::call(3,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "初始化",
    .m_szEgName = "Init",
    .m_szExplain = "初始化外部设备",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(twain, 3, twain_fnInit,
    implement, command)
