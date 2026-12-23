#include "../components.hpp"

// 命令 11「创建」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(11, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "识别引擎",
        .m_szExplain = "本参数应提供由“创建”命令所要求的识别引擎常量。该参数为0代表创建中文识别引擎,为1代表创建英文识别引擎",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "作用域",
        .m_szExplain = "本参数提供由“创建”命令所要创建的识别系统的作用范围常量。该参数为0代表系统作用域，指的是无论识别程序是否拥有系统焦点该识别程序都能进行语音识别。该参数为1代表程序作用域，指的是只有在识别程序拥有系统焦点的时候该识别程序才能进行语音识别",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "创建",
    .m_szEgName = "SetUpSR",
    .m_szExplain = "创建语音识别引擎，该引擎提供语音识别的功能.成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(ESpeechEngine, 11, espeechengine_fnSetUpSR,
    implement, command)
