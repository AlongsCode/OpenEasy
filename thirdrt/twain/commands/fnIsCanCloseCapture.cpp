#include "../components.hpp"

// 命令 16「是否可销毁」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    // args[0] 是接收者。
    twain_components::call(16,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否可销毁",
    .m_szEgName = "IsCanDestroy",
    .m_szExplain = "是否可销毁本数据类型。注：一般在主程序结束时调用，如果此函数返回假，不可结束主程序否则会发生死机现象。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(twain, 16, twain_fnIsCanCloseCapture,
    implement, command)
