#include "../library.hpp"

// 命令 24「修改节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    try {
        auto* list = eds::box_get<eds::EList>(args, argc);
        const auto* node = eds::get_node_param(args, argc, 1);
        std::int32_t key = 0;
        if (!list || !node || !eds::get_int_arg(args, argc, 2, key)) {
            eds::set_bool_result(result, eds::err::invalid_param);
            return;
        }
        eds::set_bool_result(result, list->update_by_key(*node, key));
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
        .m_szExplain = "“修改节点”方法中链表节点被更改后的新节点数据",
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "键值",
        .m_szExplain = "“修改节点”方法中欲更改的节点数据的键值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "修改节点",
    .m_szEgName = "ListUpdateNodeFromKey",
    .m_szExplain = "使用参数节点替换链表中指定键值的节点。该方法执行成功返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 24, edatastructure_fnListUpdateNodeFromKey,
    implement, command)
