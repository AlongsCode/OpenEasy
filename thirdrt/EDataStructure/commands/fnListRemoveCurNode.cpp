#include "../library.hpp"

// 命令 22「删除当前节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    auto* list = eds::box_get<eds::EList>(args, argc);
    eds::set_bool_result(result, list ? list->remove_cur() : eds::err::invalid_param);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "删除当前节点",
    .m_szEgName = "ListRemoveCurNode",
    .m_szExplain = "删除链表的当前节点。该方法执行成功返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 22, edatastructure_fnListRemoveCurNode,
    implement, command)
