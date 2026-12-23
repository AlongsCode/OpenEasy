#include "../library.hpp"

// 命令 77「到子节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    auto* tree = eds::box_get<eds::ETree>(args, argc);
    eds::set_bool_result(result, tree ? tree->go_child() : eds::err::unknown);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "到子节点",
    .m_szEgName = "TreeGoChild",
    .m_szExplain = "移动当前节点到它的第一个子节点。成功返回真，失败或者当前节点没有子节点返回假。树的一个节点可以有多个子节点，该方法仅能移动当前节点到它的第一个子节点，其他节点的遍历可以通过“到兄弟节点”方法实现",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 77, edatastructure_fnTreeGoChild,
    implement, command)
