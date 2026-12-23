#include "../components.hpp"

// 命令 17「取格式」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(17, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "线路数",
        .m_szExplain = "本参数为录音的线路数，为以下常量值之一：1、#单声道；2、立体声双声道",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "采样率",
        .m_szExplain = "本参数为每秒采样率(hertz)，为以下常量值之一：11025、#11025HZ；22050、#22050HZ；44100、#44100HZ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "采样大小",
        .m_szExplain = "本参数为采样大小，以位为单位，为以下常量值之一：8、#8位；16、#16位",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取格式",
    .m_szEgName = "GetWaveFormat",
    .m_szExplain = "获取录音格式",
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

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 17, emmedia_fnWaveRecGetWaveFormat,
    implement, command)
