#include "../library.hpp"

// 命令 37「是否为空」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    const auto* stack = eds::box_get<eds::EStack>(args, argc);
    eds::set_raw_bool(result, !stack || stack->is_empty());
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否为空",
    .m_szEgName = "StackIsEmpty",
    .m_szExplain = "判断栈中是否存有数据。如果栈为空返回真，如果栈非空返回假",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 37, edatastructure_fnStackIsEmpty,
    implement, command)
