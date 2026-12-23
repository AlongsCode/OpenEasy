#include "../library.hpp"

// 命令 18「加入节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    try {
        const auto* node = eds::get_node_param(args, argc, 1);
        if (!node) {
            eds::set_bool_result(result, eds::err::invalid_param);
            return;
        }
        auto* list = eds::box_ensure<eds::EList>(args, argc);
        if (!list) {
            eds::set_bool_result(result, eds::err::invalid_param);
            return;
        }
        const auto key_opt = eds::get_opt_int(args, argc, 2);
        eds::set_bool_result(result, list->add_node(*node, key_opt));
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
        .m_szExplain = "“加入节点”方法中欲加入到链表中的节点数据",
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "键值",
        .m_szExplain = "“加入节点”方法中欲加入到链表中的节点数据的键值。这个值也是节点在链表中的唯一标识，节点在链表中存在的过程中键值是不允许改变的。该键值必须大于等于0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入节点",
    .m_szEgName = "ListAddNode",
    .m_szExplain = "在链表中加入新的节点。加入链表中自动根据键值参数进行从小到大的排序。键值参数可以省略，如果省略，默认键值为链表中最大的键值加一。该方法执行成功返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 18, edatastructure_fnListAddNode,
    implement, command)
