#include "../library.hpp"

// 命令 61「搜索节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) noexcept {
    auto* tree = eds::box_get<eds::EBiTree>(args, argc);
    if (!tree || tree->is_empty()) {
        eds::set_bool_result(result, eds::err::unknown);
        return;
    }
    std::int32_t key = 0;
    if (!eds::get_int_arg(args, argc, 1, key)) {
        eds::set_bool_result(result, eds::err::invalid_param);
        return;
    }
    eds::set_bool_result(result, tree->find(key));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "节点键值",
        .m_szExplain = "欲搜索二叉树中节点的键值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "搜索节点",
    .m_szEgName = "BiTreeFind",
    .m_szExplain = "移动二叉树的当前节点到指定键值的节点上。成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 61, edatastructure_fnBiTreeFind,
    implement, command)
