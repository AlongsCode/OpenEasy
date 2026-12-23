#include "../library.hpp"

// 命令 21「复制构造函数」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    co::cmd_StrObj_CopyConstructor(result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "复制构造函数",
    .m_szEgName = "CopyConstructor",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectCopy | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(commobj, 21, commobj_fn_StrObj_CopyConstructor,
    implement, command)
