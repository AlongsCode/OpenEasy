#include "../components.hpp"

// 命令 2「文本到语音」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(2, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "数据类别",
        .m_szExplain = "本参数应提供由“文本到语音”命令所要求的数据类别常量。0 为字符串；1 为文本文件名；2 为XML文件名",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "发音数据",
        .m_szExplain = "本参数提供“文本到语音”命令所要求的发声数据。该参数的内容以第一个参数的值来确定，对应关系参见参数“数据类别”的详细解释",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "等待超时",
        .m_szExplain = "如果大于0，本方法将等待直到语音输出完毕或超时才返回；如果小于0，表示不设超时时间，等待直到语音输出完毕；如果等于0，或参数被省略，本方法将在启动语音输出后立刻返回，不等待语音输出完毕（语音在后台线程播放，不影响程序执行）。单位为毫秒。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "事件反馈标签",
        .m_szExplain = "如果提供了本参数，可通过该标签的“反馈事件”得到语音输出过程中的相关通知。反馈事件的第一个参数指定了通知类型：1: 开始播放语音；2: 结束播放语音。注意1：如果与上一次调用本方法指定的不是同一个标签，会导致之前的标签不再接收通知。注意2：因为等待超时会阻塞主线程的执行，导致标签反馈事件被延迟处理，所以最好不要同时使用超时等待和反馈标签。",
        .m_dtType = 0x0001000au,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "文本到语音",
    .m_szEgName = "Speek",
    .m_szExplain = "通过已经启动的发音引擎，把文本或者文件转换成为语音输出，成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(ESpeechEngine, 2, espeechengine_fnSpeek,
    implement, command)
