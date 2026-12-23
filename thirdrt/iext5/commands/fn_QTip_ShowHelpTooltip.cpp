#include "arguments.hpp"
#include "../units/html.hpp"

// 命令 26「弹出提示框」

namespace {
void implement(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace iext5;
    Arguments a{args, argc};
    auto tip = a.unit<Tip>();
    if (!tip)
        return;
    result->m_bool = tip->show(nullptr, {a.integer(1), a.integer(2)}, std::string(a.text(3)), a.integer(4, -1),
                               a.integer(5) != 0);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "横向坐标",
        .m_szExplain = "相对屏幕左上角而言，单位为象素。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "纵向坐标",
        .m_szExplain = "相对屏幕左上角而言，单位为象素。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "提示文本",
        .m_szExplain =
            "可以使用经过简化后的HTML语言，如“简单HTML演示：<font "
            "color=red>红色</font><b>加粗</b><i>倾斜</i>，超链接：<a "
            "href=www.dywt.com.cn>易语言网站</a>。”更详细内容，请参考易语言“工具”菜单中的“扩展界面支持库五: "
            "关于简单超文本(HTML)的说明文档。”",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "图标索引",
        .m_szExplain =
            "指定图标在“图标图片组”属性中的索引，-1表示不使用图标。如果指定了图标，该图标将显示于提示文本的左边。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = -1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "自动关闭",
        .m_szExplain = "如果为“真”，则提示框在一段时间（由“自动停留时间”属性决定）后自动关闭；如果为“假”，则只有用"
                       "户点击鼠标或按下键盘任意键后才关闭。如果本参数被省略，默认为“假”。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "弹出提示框",
    .m_szEgName = "ShowTooltip",
    .m_szExplain = "在屏幕指定位置显示信息提示框。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext5, 26, iext5_fn_QTip_ShowHelpTooltip, iext5::run_command<&implement>, command)
