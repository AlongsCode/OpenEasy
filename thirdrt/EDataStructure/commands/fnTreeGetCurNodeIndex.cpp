#include "../library.hpp"

// 命令 86「取节点索引」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    const auto* tree = eds::box_get<eds::ETree>(args, argc);
    const std::int32_t index = tree ? tree->get_cur_index() : -1;
    if (index < 0) {
        eds::set_last_error(eds::err::unknown);
    }
    eds::set_raw_int(result, index);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取节点索引",
    .m_szEgName = "TreeGetCurNodeIndex",
    .m_szExplain = "取当前节点在其父节点的所有子节点数组中的索引。如果失败将返回-1",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 86, edatastructure_fnTreeGetCurNodeIndex,
    implement, command)
