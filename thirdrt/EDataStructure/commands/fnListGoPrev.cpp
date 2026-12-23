#include "../library.hpp"

// 命令 27「向上移动」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    auto* list = eds::box_get<eds::EList>(args, argc);
    eds::set_raw_bool(result, list != nullptr && list->go_prev());
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "向上移动",
    .m_szEgName = "ListGoPrev",
    .m_szExplain = "链表中的当前节点向上移动一个节点。该方法执行成功返回真，执行失败返回假。如果是链表首节点执行“向上移动”，返回假",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 27, edatastructure_fnListGoPrev,
    implement, command)
