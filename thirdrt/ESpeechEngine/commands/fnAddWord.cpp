#include "../components.hpp"

// 命令 14「加入常用」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(14, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "字词句数组",
        .m_szExplain = "本参数提供由“加入常用”命令所要求的字词句数组。该数组是字符型的数组，其中的元素可以是单个的字或者是词汇，也可以是较长的句子",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入常用",
    .m_szEgName = "AddWord",
    .m_szExplain = "该方法在识别系统中加入常用的字词或者句子，在识别的过程中，这些字词或者句子更加容易被系统识别。该方法的执行结果仅仅对该识别程序有效,如果要重新设置常用的字词或者句子,直接再次调用该方法即可。成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(ESpeechEngine, 14, espeechengine_fnAddWord,
    implement, command)
