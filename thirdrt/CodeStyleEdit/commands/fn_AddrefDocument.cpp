#include "command.hpp"

// 命令 128「增加文档引用」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    if (const auto doc = document_pointer(args.integer(1))) editor.send(SCI_ADDREFDOCUMENT, 0, doc);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "文档指针",
        .m_szExplain = "文档指针。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "增加文档引用",
    .m_szEgName = "AddrefDocument",
    .m_szExplain = "增加文档的引用记数，返回增加后的引用记数",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(128, codestyleedit_fn_AddrefDocument)
