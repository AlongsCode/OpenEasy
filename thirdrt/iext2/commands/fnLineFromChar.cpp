#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 5「取字符所在行」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    r->m_int = static_cast<int>(SendMessageW(w, EM_EXLINEFROMCHAR, 0, a.integer(1, -1)));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "字符位置",
        .m_szExplain = "字符位置为指定字符在编辑框全部内容中的索引位置，该索引位置从 0 开始。如果为 -1 "
                       "，则自动取当前光标所在字符位置。如果本参数被省略，则默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取字符所在行",
    .m_szEgName = "LineFromChar",
    .m_szExplain = "返回编辑框中指定位置字符所在行的行号，行号值从 0 开始",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 5, iext2_fnLineFromChar, iext2::run_command<implement>, command)
