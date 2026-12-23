#include "../library.hpp"

// 命令 26「清除文本」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    co::cmd_StrObj_EmptyText(result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "清除文本",
    .m_szEgName = "EmptyText",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(commobj, 26, commobj_fn_StrObj_EmptyText,
    implement, command)
