#include "../library.hpp"

// 命令 21「全部删除」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    auto* list = eds::box_get<eds::EList>(args, argc);
    eds::set_bool_result(result, list ? list->remove_all() : eds::err::invalid_param);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "全部删除",
    .m_szEgName = "ListRemoveAll",
    .m_szExplain = "删除链表的全部节点。该方法执行成功返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 21, edatastructure_fnListRemoveAll,
    implement, command)
