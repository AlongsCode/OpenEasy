#include "../library.hpp"

// 命令 81「取当前节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    const auto* tree = eds::box_get<eds::ETree>(args, argc);
    const eds::ENode* cur_node = nullptr;
    const std::int32_t status = tree ? tree->get_cur_node(cur_node) : eds::err::unknown;
    if (status != eds::err::ok || !cur_node) {
        eds::set_bool_result(result, status != eds::err::ok ? status : eds::err::unknown);
        return;
    }
    try {
        eds::set_bool_result(result,
            eds::write_node_param(args, argc, 1, *cur_node)
                ? eds::err::ok
                : eds::err::invalid_param);
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
        eds::set_bool_result(result, eds::err::unknown);
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in TreeGetCurNode");
        eds::set_bool_result(result, eds::err::unknown);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "节点值",
        .m_szExplain = "“取当前节点”方法的填充参数，该方法执行完毕，该参数的内容为树的当前节点值",
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取当前节点",
    .m_szEgName = "TreeGetCurNode",
    .m_szExplain = "取树的当前节点。成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 81, edatastructure_fnTreeGetCurNode,
    implement, command)
