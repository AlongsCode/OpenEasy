#include "../library.hpp"

// 命令 36「拷贝构造函数」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (result) *result = {};
    eds::box_copy<eds::EStack>(args, argc);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "源栈",
        .m_szExplain = "“拷贝构造”方法中欲拷贝的源栈",
        .m_dtType = abi::local_type(2),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "拷贝构造函数",
    .m_szEgName = "StackCopy",
    .m_szExplain = "拷贝构造。该命令在系统调用“=”时，系统会自动调用该方法",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectCopy | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 36, edatastructure_fnStackCopy,
    implement, command)
