#include "../library.hpp"

// 命令 66「插入节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) noexcept {
    const eds::ENode* node = eds::get_node_param(args, argc, 1);
    if (!node) {
        eds::set_bool_result(result, eds::err::invalid_param);
        return;
    }
    try {
        auto* tree = eds::box_ensure<eds::EBiTree>(args, argc);
        if (!tree) {
            eds::set_bool_result(result, eds::err::unknown);
            return;
        }
        const auto key_opt = eds::get_opt_int(args, argc, 2);
        eds::set_bool_result(result, tree->insert(*node, key_opt));
    } catch (const std::exception& e) {
        eds::set_bool_result(result, eds::err::unknown);
        edk::host::report_error(e.what());
    } catch (...) {
        eds::set_bool_result(result, eds::err::unknown);
        edk::host::report_error("unhandled C++ exception in BiTreeInsert");
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "节点值",
        .m_szExplain = "“插入节点”方法中欲插入到二叉树中的节点值",
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "键值",
        .m_szExplain = "“插入节点”方法中欲插入到二叉树中的节点的键值。该键值不能为负数。该参数可以省略，如果省略，则新插入节点的键值为二叉树中的最大键值加一",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "插入节点",
    .m_szEgName = "BiTreeInsert",
    .m_szExplain = "向二叉树中插入节点。成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 66, edatastructure_fnBiTreeInsert,
    implement, command)
