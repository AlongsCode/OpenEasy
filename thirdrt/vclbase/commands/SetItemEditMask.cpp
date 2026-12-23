#include "command.hpp"

// 命令 20「置掩码」

namespace {
void fnSetItemEditMask(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto list = a.unit<ValueList>();
    if (!list)
        return;
    if (auto row = editable_row(*list, a.integer(1))) {
        row->editMask = a.text(2);
        result->m_bool = TRUE;
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "索引",
        .m_szExplain = "从0开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "掩码",
        .m_szExplain =
            "输入掩码格式,如:\r\nl(L):l表示该位置只可能是一个字母,可用光标键跳过,但不能是其他类型的字符;"
            "L表示该位置必须有一个字母.\r\na(A):a表示该位置只可能是一个字母或数字;A表示该位置必须有一个字母或数字."
            "\r\nc(C):c表示该位置只可能是一个字符;C表示该位置必须有一个字符.\r\n<(>):<表示随后的字母均以小写显示,"
            "直到遇到\">\"格式字符或者\"<>\"格式符;\">\"则与\"<\"正好相反.\r\n<>:表示不做大小写的转换,"
            "以输入时的形式为准.\r\n\\:该格式符之后的那个掩码格式符将被作为数据中的普通字符对待,"
            "即作为数据中的一部分.\r\n#:该位置可能是一个数字或正负号.\r\n!:"
            "表示输入数据前的空格部分将不被保存在数据中,无\"!\"表示数据后的空格不被保存期,\"!"
            "\"只能放在掩码格式的第一个字符处.\r\n;(/):标准的分隔符,可以作为数据的一部分保存起来,其中\"/"
            "\"号在显示的时候是\"-\"形式.",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置掩码",
    .m_szEgName = "SetItemEditMask",
    .m_szExplain = "成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 20, vclbase_SetItemEditMask, vclbase::run_command<&fnSetItemEditMask>, command)
