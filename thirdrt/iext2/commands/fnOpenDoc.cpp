#include "../units/arguments.hpp"
#include "../units/rich.hpp"

// 命令 22「读入文档」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto editor = a.unit<RichEdit>();
    if (!editor)
        return;
    HWND w = editor->window;
    std::string content;
    bool rtf{};
    auto path = choose_document(w, content, rtf);
    if (!path.empty())
        rich_write(w, content, rtf);
    r->m_pText = edk::host::clone_text(path);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "读入文档",
    .m_szEgName = "OpenDoc",
    .m_szExplain =
        "显示对话框打开指定文档并读入到编辑框中，成功返回所读入文档的文件名，失败或被用户中止返回空文本。本命令可"
        "以自动调用当前Windows系统中已登记的所有文档转换器以读入各种其它类型文档，譬如Word文档、Excel表格等等",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 22, iext2_fnOpenDoc, iext2::run_command<implement>, command)
