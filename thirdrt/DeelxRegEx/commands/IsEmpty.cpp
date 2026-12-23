#include "../library.hpp"

// 命令 6「是否为空」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    deelx::invoke(6, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否为空",
    .m_szEgName = "IsEmpty",
    .m_szExplain = "如果本对象的内容为空，返回真；否则返回假。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(DeelxRegEx, 6, DeelxRegEx_IsEmpty,
    implement, command)
