#include "../library.hpp"

// 命令 80「到父节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    auto* tree = eds::box_get<eds::ETree>(args, argc);
    eds::set_bool_result(result, tree ? tree->go_parent() : eds::err::unknown);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "到父节点",
    .m_szEgName = "TreeGoParent",
    .m_szExplain = "移动当前节点到其父节点。成功返回真，失败返回假。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 80, edatastructure_fnTreeGoParent,
    implement, command)
