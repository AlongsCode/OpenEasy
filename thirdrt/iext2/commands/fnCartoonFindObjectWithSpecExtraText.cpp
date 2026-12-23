#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 87「寻找物体」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    r->m_int = -1;
    for (auto &[id, p] : s.objects)
        if (p->extra == a.text(1)) {
            r->m_int = id;
            break;
        }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲寻找的附加文本数据",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "寻找物体",
    .m_szEgName = "FindObjectWithSpecExtraText",
    .m_szExplain = "寻找具有指定附加文本数据的第一个物体，找到后返回该物体的标识值，未找到返回-1",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 87, iext2_fnCartoonFindObjectWithSpecExtraText, iext2::run_command<implement>,
                         command)
