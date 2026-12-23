#include "arguments.hpp"
#include "../units/html.hpp"

// 命令 20「关联组件」

namespace {
void implement(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace iext5;
    Arguments a{args, argc};
    auto tip = a.unit<Tip>();
    if (!tip)
        return;
    auto target = a.hwnd(1);
    Tip::Binding binding{std::string(a.text(2)), a.integer(3, -1)};
    if (a.has(4) && a.has(5) && a.has(6) && a.has(7))
        binding.rect = RECT{a.integer(4), a.integer(5), a.integer(4) + a.integer(6), a.integer(5) + a.integer(7)};
    result->m_bool = tip->bind(target, std::move(binding));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "窗口组件",
        .m_szExplain = "目前已知不支持“分组框”组件。",
        .m_dtType = abi::sdt_all,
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
        .m_szName = "热点区域横坐标",
        .m_szExplain = "相对第一个参数“窗口组件”客户区左上角而言，单位为象素。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "热点区域纵坐标",
        .m_szExplain = "相对第一个参数“窗口组件”客户区左上角而言，单位为象素。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "热点区域宽度",
        .m_szExplain = "单位为象素",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "热点区域高度",
        .m_szExplain = "单位为象素",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "关联组件",
    .m_szEgName = "AssociateWindow",
    .m_szExplain = "为指定组件添加提示信息。调用本方法后，当鼠标移动到组件客户区域（或热点区域）时，提示框将自动弹"
                   "出。本方法的后四个参数为可选参数，用于指定热点区域，如果提供这四个参数，则只有鼠标移动到该区域"
                   "之上时，提示框才会弹出。\r\n    "
                   "注意：按钮控件的“图片”属性变化后，会导致按钮的窗口句柄改变，从而导致气球提示框先前记录的按钮窗"
                   "口句柄失效，进而导致提示框不能正确弹出。要解决此问题，必须在修改按钮“图片”属性后再次调用“关联"
                   "组件()”方法。其它控件如有可能导致自身窗口句柄改变，也应类似处理。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext5, 20, iext5_fn_QTip_AddTip, iext5::run_command<&implement>, command)
