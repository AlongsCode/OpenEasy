#include "../library.hpp"

// 命令 52「创建」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    [[maybe_unused]] abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) noexcept {
    eds::box_construct<eds::EBiTree>(args, argc);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "创建",
    .m_szEgName = "BiTreeCreate",
    .m_szExplain = "二叉树的构造函数，默认调用",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectConstruct | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 52, edatastructure_fnBiTreeCreate,
    implement, command)
