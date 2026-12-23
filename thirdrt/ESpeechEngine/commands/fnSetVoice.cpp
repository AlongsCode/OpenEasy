#include "../components.hpp"

// 命令 10「设置语音库」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(10, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "语音库名称",
        .m_szExplain = "本参数应提供由“设置语音库”命令所要求的语音库的名称",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "设置语音库",
    .m_szEgName = "SetVoice",
    .m_szExplain = "设置当前发音的语音库为参数名称的语音库，成功返回真，失败返回假。在本对象创建时，已自动设置了一个“可能”为中文的语音库（通过名称猜测）。",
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

EDK_DEFINE_NAMED_RAW_CMD(ESpeechEngine, 10, espeechengine_fnSetVoice,
    implement, command)
