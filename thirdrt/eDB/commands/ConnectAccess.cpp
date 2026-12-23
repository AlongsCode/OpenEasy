#include "../components.hpp"

// 命令 1「连接Access」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(1, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "文件名",
        .m_szExplain = "本参数提供Access数据库文件的完整路径名",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "密码",
        .m_szExplain = "本参数提供Access数据库的访问密码。可以为空，若为空，表示Access数据库没有密码",
        .m_dtType = abi::sdt_text,
        .m_nDefault = reinterpret_cast<std::intptr_t>(""),
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "连接Access",
    .m_szEgName = "ConnectAccess",
    .m_szExplain = "连接Access数据库，如果连接成功返回真，失败返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eDB, 1, edb_ConnectAccess,
    implement, command)
