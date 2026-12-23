#include "../library.hpp"

// 命令 23「删除节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    auto* list = eds::box_get<eds::EList>(args, argc);
    std::int32_t key = 0;
    if (!list || !eds::get_int_arg(args, argc, 1, key)) {
        eds::set_bool_result(result, eds::err::invalid_param);
        return;
    }
    eds::set_bool_result(result, list->remove_by_key(key));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "键值",
        .m_szExplain = "“删除节点”方法中欲删除节点数据的键值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "删除节点",
    .m_szEgName = "ListRemoveNodeFromKey",
    .m_szExplain = "删除链表中指定键值的节点。该方法执行成功返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 23, edatastructure_fnListRemoveNodeFromKey,
    implement, command)
