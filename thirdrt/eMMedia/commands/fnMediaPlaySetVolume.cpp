#include "../components.hpp"

// 命令 79「置音量」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(79, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "左声道音量",
        .m_szExplain = "范围为0-100，0为静音，100为最大音量。如果本参数被省略或超出范围，则不修改此声道音量。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "右声道音量",
        .m_szExplain = "范围为0-100，0为静音，100为最大音量。如果本参数被省略或超出范围，则不修改此声道音量。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置音量",
    .m_szEgName = "SetVolume",
    .m_szExplain = "设置当前播放媒体的音量，不影响系统音量。左右声道中只要有一个设置失败，就会返回假。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 79, emmedia_fnMediaPlaySetVolume,
    implement, command)
