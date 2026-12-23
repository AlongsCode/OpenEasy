#include "../library.hpp"

// 命令 31「取当前节点键值」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    const auto* list = eds::box_get<eds::EList>(args, argc);
    std::int32_t key = 0;
    if (!list) {
        eds::set_bool_result(result, eds::err::invalid_param);
        return;
    }
    const auto status = list->get_cur_key(key);
    if (status != eds::err::ok) {
        eds::set_bool_result(result, status);
        return;
    }
    eds::set_bool_result(
        result,
        eds::write_int_out(args, argc, 1, key) ? eds::err::ok : eds::err::invalid_param);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "键值",
        .m_szExplain = "“取当前节点键值”方法的填充参数。方法成功执行，该参数的内容为链表中当前节点的键值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取当前节点键值",
    .m_szEgName = "ListGetCurNodeKey",
    .m_szExplain = "取链表中当前节点的键值。该方法执行成功返回真，执行失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 31, edatastructure_fnListGetCurNodeKey,
    implement, command)
