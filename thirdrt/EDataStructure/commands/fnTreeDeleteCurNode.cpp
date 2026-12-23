#include "../library.hpp"

// 命令 85「删除当前节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    auto* tree = eds::box_get<eds::ETree>(args, argc);
    const bool with_children = eds::get_opt_bool(args, argc, 1, false);
    eds::set_bool_result(
        result, tree ? tree->delete_cur(with_children) : eds::err::unknown);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "删除标记",
        .m_szExplain = "该标记为真时表示删除节点及其所有的子节点，为假时表示仅删除单个节点。如果该节点有子节点，该参数同时为假，该方法不执行删除操作，返回假。该参数可以省略，默认为假",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "删除当前节点",
    .m_szEgName = "TreeDeleteCurNode",
    .m_szExplain = "删除树中当前节点。成功删除后，树的当前节点值恢复为根节点值。成功返回真，失败返回假",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 85, edatastructure_fnTreeDeleteCurNode,
    implement, command)
