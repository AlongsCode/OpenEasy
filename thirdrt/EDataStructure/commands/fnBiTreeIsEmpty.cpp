#include "../library.hpp"

// 命令 55「是否为空」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) noexcept {
    const auto* tree = eds::box_get<eds::EBiTree>(args, argc);
    eds::set_raw_bool(result, !tree || tree->is_empty());
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否为空",
    .m_szEgName = "BiTreeIsEmpty",
    .m_szExplain = "判断二叉树中是否存有数据。如果二叉树为空返回真，如果二叉树非空返回假",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 55, edatastructure_fnBiTreeIsEmpty,
    implement, command)
