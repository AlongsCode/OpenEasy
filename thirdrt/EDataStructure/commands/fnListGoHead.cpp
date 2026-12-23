#include "../library.hpp"

// 命令 28「到首节点」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (result) *result = {};
    if (auto* list = eds::box_get<eds::EList>(args, argc)) {
        list->go_head();
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "到首节点",
    .m_szEgName = "ListGoHead",
    .m_szExplain = "链表中的当前节点移动到首节点",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 28, edatastructure_fnListGoHead,
    implement, command)
