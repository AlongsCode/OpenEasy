#include "../components.hpp"

// 命令 16「置格式」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(16, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "线路数",
        .m_szExplain = "本参数为录音的线路数，为以下常量值之一：1、#单声道；2、立体声双声道",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "采样率",
        .m_szExplain = "本参数为每秒采样率(hertz)，为以下常量值之一：8000、#8000HZ；11025、#11025HZ；22050、#22050HZ；44100、#44100HZ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 8000,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "采样大小",
        .m_szExplain = "本参数为采样大小，以位为单位，为以下常量值之一：8、#8位；16、#16位",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 16,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置格式",
    .m_szEgName = "SetWaveFormat",
    .m_szExplain = "设置录音的格式，注意参数的正确性，成功返回真，失败返回假。注意：本方法必须在使用\"录音\"方法前使用",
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

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 16, emmedia_fnWaveRecSetWaveFormat,
    implement, command)
