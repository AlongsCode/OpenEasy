#include "../library.hpp"

// 命令 75「取大小」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    const auto* tree = eds::box_get<eds::ETree>(args, argc);
    eds::set_raw_int(result, tree ? tree->count() : 0);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取大小",
    .m_szEgName = "TreeGetCount",
    .m_szExplain = "取出树中节点的数量",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 75, edatastructure_fnTreeGetCount,
    implement, command)
