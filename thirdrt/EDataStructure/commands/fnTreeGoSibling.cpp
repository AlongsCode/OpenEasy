#include "../library.hpp"

// 命令 78「到兄弟节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    auto* tree = eds::box_get<eds::ETree>(args, argc);
    eds::set_bool_result(result, tree ? tree->go_sibling() : eds::err::unknown);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "到兄弟节点",
    .m_szEgName = "TreeGoSibling",
    .m_szExplain = "移动当前节点到它的下一个兄弟节点。成功返回真，失败或者当前节点没有下一个兄弟节点返回假。父节点的所有子节点以链表的形态存在，该方法仅能向一个方向移动，在其中的一个子节点可以通过该方法移动到下一个兄弟节点，但是无法反向移动",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 78, edatastructure_fnTreeGoSibling,
    implement, command)
