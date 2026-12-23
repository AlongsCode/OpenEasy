#include "../library.hpp"

// 命令 82「取子节点数」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    const auto* tree = eds::box_get<eds::ETree>(args, argc);
    eds::set_raw_int(result, tree ? tree->get_child_count() : 0);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取子节点数",
    .m_szEgName = "TreeGetChildCount",
    .m_szExplain = "取当前节点的子节点数量",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 82, edatastructure_fnTreeGetChildCount,
    implement, command)
