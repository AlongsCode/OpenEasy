#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 41「置文本」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    auto p = s.find(a.integer(1));
    if (!p)
        return;
    p->text = a.text(2);
    p->frames.clear();
    if (a.has(3)) {
        auto f = a.bytes(3);
        p->font = edk::bytes(f.data(), f.size());
    }
    p->color = a.integer(4);
    s.changed();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "物体标识值",
        .m_szExplain = "本参数提供欲操作物体的标识值，该标识值为创建或复制物体时所返回的数值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "欲设置文本",
        .m_szExplain = "本参数提供欲设置到物体上的文本内容，支持以换行符分隔的多行文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "文本字体",
        .m_szExplain = "本参数提供物体上文本的字体，如果被省略，表示不改变原有值",
        .m_dtType = 0x00010004u,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "文本颜色",
        .m_szExplain = "本参数提供物体上文本的颜色，如果被省略，表示不改变原有值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置文本",
    .m_szEgName = "SetText",
    .m_szExplain = "设置动画框中指定物体上将显示的文本内容",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 41, iext2_fnCartoonSetText, iext2::run_command<implement>, command)
