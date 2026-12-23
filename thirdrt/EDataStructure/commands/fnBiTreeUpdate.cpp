#include "../library.hpp"

// 命令 67「修改节点」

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
    const eds::ENode* node = eds::get_node_param(args, argc, 1);
    std::int32_t key = 0;
    if (!node || !eds::get_int_arg(args, argc, 2, key)) {
        eds::set_bool_result(result, eds::err::invalid_param);
        return;
    }
    try {
        eds::set_bool_result(result, tree->update(*node, key));
    } catch (const std::exception& e) {
        eds::set_bool_result(result, eds::err::unknown);
        edk::host::report_error(e.what());
    } catch (...) {
        eds::set_bool_result(result, eds::err::unknown);
        edk::host::report_error("unhandled C++ exception in BiTreeUpdate");
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "节点值",
        .m_szExplain = "“修改节点”方法中修改后的节点值",
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "键值",
        .m_szExplain = "“修改节点”方法中欲修改节点的键值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "修改节点",
    .m_szEgName = "BiTreeUpdate",
    .m_szExplain = "修改二叉树中指定键值的节点。成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 67, edatastructure_fnBiTreeUpdate,
    implement, command)
