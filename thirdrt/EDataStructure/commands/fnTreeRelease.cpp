#include "../library.hpp"

// 命令 72「释放」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    [[maybe_unused]] abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    eds::box_destroy<eds::ETree>(args, argc);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "释放",
    .m_szEgName = "TreeRelease",
    .m_szExplain = "树的析构函数，默认调用",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectFree | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 72, edatastructure_fnTreeRelease,
    implement, command)
