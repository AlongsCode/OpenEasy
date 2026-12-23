#include "../components.hpp"

// 命令 3「输出声音文件」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(3, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "数据类别",
        .m_szExplain = "本参数应提供由“输出声音文件”命令所要求的数据类别常量。0 为字符串；1 为文本文件名；2 为XML文件名",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "发音数据",
        .m_szExplain = "本参数提供“输出声音文件”命令所要求的发声数据。该参数的内容以第一个参数的值来确定，对应关系参见参数“数据类别”的详细解释",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "保存文件名",
        .m_szExplain = "本参数提供“输出声音文件”命令所要求的保存声音文件的全名称",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "输出声音文件",
    .m_szEgName = "SpeekToWav",
    .m_szExplain = "通过已经启动的发音引擎，把文本或者文件转换成为语音输出到指定WAV文件，成功返回真，失败返回假。该方法采用同步执行方式，即执行完毕后才返回。",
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

EDK_DEFINE_NAMED_RAW_CMD(ESpeechEngine, 3, espeechengine_fnSpeekToWav,
    implement, command)
