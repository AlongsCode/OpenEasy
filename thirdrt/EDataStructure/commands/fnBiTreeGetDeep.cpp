#include "../library.hpp"

// 命令 57「取二叉树深度」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) noexcept {
    const auto* tree = eds::box_get<eds::EBiTree>(args, argc);
    try {
        eds::set_raw_int(result, tree ? tree->depth() : 0);
    } catch (const std::exception& e) {
        eds::set_raw_int(result, 0);
        edk::host::report_error(e.what());
    } catch (...) {
        eds::set_raw_int(result, 0);
        edk::host::report_error("unhandled C++ exception in BiTreeGetDeep");
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取二叉树深度",
    .m_szEgName = "BiTreeGetDeep",
    .m_szExplain = "取出二叉树的深度",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 57, edatastructure_fnBiTreeGetDeep,
    implement, command)
