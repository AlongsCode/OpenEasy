#include "../library.hpp"

// 命令 19「限制上传速度」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "上传速度",
        .m_szExplain = "本参数表示要限制的速度，单位为字节数/每秒。如 1024/s,表示1k/s。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "限制上传速度",
    .m_szEgName = "SetUploadRate",
    .m_szExplain = "限制上传速度。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 19, btdownload_fnBTSetUploadRate,
    bt::command<19>, command)
