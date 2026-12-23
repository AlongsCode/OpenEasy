#include "../library.hpp"

// 命令 33「取节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    try {
        const auto* list = eds::box_get<eds::EList>(args, argc);
        std::int32_t key = 0;
        if (!list || !eds::get_node_out_box(args, argc, 1) || !eds::get_int_arg(args, argc, 2, key)) {
            eds::set_bool_result(result, eds::err::invalid_param);
            return;
        }
        const eds::ENode* node = nullptr;
        const auto status = list->get_node_by_key(key, node);
        if (status != eds::err::ok || !node) {
            eds::set_bool_result(result, status != eds::err::ok ? status : eds::err::invalid_param);
            return;
        }
        eds::set_bool_result(
            result,
            eds::write_node_param(args, argc, 1, *node) ? eds::err::ok : eds::err::invalid_param);
    } catch (...) {
        eds::set_bool_result(result, eds::err::unknown);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "节点值",
        .m_szExplain = "“取节点”方法的填充参数。方法成功执行，该参数的内容为链表中的节点数据。如果方法执行失败，该参数内容无意义",
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "键值",
        .m_szExplain = "“取节点”方法中欲取得节点数据的键值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取节点",
    .m_szEgName = "CListGetNode",
    .m_szExplain = "根据参数键值取链表中的节点。该方法执行成功返回真，执行失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 33, edatastructure_fnCListGetNode,
    implement, command)
