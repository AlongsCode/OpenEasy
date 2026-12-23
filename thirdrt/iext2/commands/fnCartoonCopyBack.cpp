#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 115「复制背景」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    Draw d(s);
    DWORD mode = a.integer(7, 1);
    constexpr DWORD rops[]{SRCCOPY, NOTSRCCOPY, SRCINVERT, SRCPAINT, SRCAND};
    if (mode >= 1 && mode <= 5)
        mode = rops[mode - 1];
    BitBlt(d.dc, a.integer(5), a.integer(6), a.integer(3, s.canvas.width), a.integer(4, s.canvas.height), d.dc,
           a.integer(1), a.integer(2), mode);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲复制区域的左边",
        .m_szExplain = "如果本参数被省略，默认值为 0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "欲复制区域的顶边",
        .m_szExplain = "如果本参数被省略，默认值为 0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "欲复制区域的宽度",
        .m_szExplain = "如果本参数被省略，默认等同于动画框的宽度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "欲复制区域的高度",
        .m_szExplain = "如果本参数被省略，默认等同于动画框的高度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "欲复制到位置左边",
        .m_szExplain = "如果本参数被省略，默认值为 0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "欲复制到位置顶边",
        .m_szExplain = "如果本参数被省略，默认值为 0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "复制方法",
        .m_szExplain =
            "本参数定义复制时对图像执行的位操作。可以为以下常量值之一或者其它自定义操作码：\r\n   1、#拷贝； "
            "2、#翻转拷贝； 3、#位异或； 4、#位或； 5、#位与。 \r\n如果省略本参数，默认为“#拷贝”",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "复制背景",
    .m_szEgName = "CopyBack",
    .m_szExplain = "将动画框背景中指定区域的内容复制到背景图上另一位置",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 115, iext2_fnCartoonCopyBack, iext2::run_command<implement>, command)
