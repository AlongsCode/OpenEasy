#include "../library.hpp"

// 命令 83「插入节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    const auto* node = eds::get_node_param(args, argc, 1);
    if (!node) {
        eds::set_bool_result(result, eds::err::invalid_param);
        return;
    }
    try {
        auto* tree = eds::box_ensure<eds::ETree>(args, argc);
        eds::set_bool_result(result, tree ? tree->insert(*node) : eds::err::unknown);
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
        eds::set_bool_result(result, eds::err::unknown);
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in TreeInsert");
        eds::set_bool_result(result, eds::err::unknown);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "节点值",
        .m_szExplain = "“插入节点”方法中欲插入到树中的节点值",
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "插入节点",
    .m_szEgName = "TreeInsert",
    .m_szExplain = "向树中插入节点，插入位置为当前节点的子节点链表的末端。成功返回真，失败返回假。如果树是一个空的树，则把插入的节点作为树的根节点",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 83, edatastructure_fnTreeInsert,
    implement, command)
