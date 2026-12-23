#include "command.hpp"

// 命令 126「置文档指针」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    const int id = args.integer(1);
    const auto pointer = document_pointer(id);
    if (!id || pointer) editor.send(SCI_SETDOCPOINTER, 0, pointer);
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
    .m_szName = "置文档指针",
    .m_szEgName = "SetDocPointer",
    .m_szExplain = "设置当前文档的文档指针，原有文档的引用记数会被减1，新置入的文档的引用记数会被加1，注意：当文档的引用记数为0时文档资源会被释放，如果文档指针设置错误容易导致内存访问异常",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(126, codestyleedit_fn_SetDocPointer)
