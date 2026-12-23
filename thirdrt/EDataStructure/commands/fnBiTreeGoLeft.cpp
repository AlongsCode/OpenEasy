#include "../library.hpp"

// 命令 59「到左子树」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) noexcept {
    auto* tree = eds::box_get<eds::EBiTree>(args, argc);
    eds::set_bool_result(result, tree ? tree->go_left() : eds::err::unknown);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "到左子树",
    .m_szEgName = "BiTreeGoLeft",
    .m_szExplain = "移动二叉树的当前节点到它的左子树节点上。成功返回真，如果失败或者二叉树的左子树为空，返回假",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 59, edatastructure_fnBiTreeGoLeft,
    implement, command)
