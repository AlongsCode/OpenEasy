#include "command.hpp"

// 命令 129「释放文档引用」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    if (const auto doc = document_pointer(args.integer(1))) editor.send(SCI_RELEASEDOCUMENT, 0, doc);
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
    .m_szName = "释放文档引用",
    .m_szEgName = "ReleaseDocument",
    .m_szExplain = "释放文档的引用记数，返回释放后的引用记数，注意：当文档的引用记数为0时文档资源会被释放",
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

CODESTYLEEDIT_COMMAND(129, codestyleedit_fn_ReleaseDocument)
