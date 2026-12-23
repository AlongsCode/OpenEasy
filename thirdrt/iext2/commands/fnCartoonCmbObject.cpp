#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 84「合并物体」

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
    if (auto second = s.find(a.integer(2)))
        s.merge(*p, *second, a.integer(3), a.integer(4));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "被合并到物体标识值",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "合并物体标识值",
        .m_szExplain = "本参数提供合并物体的标识值，此物体的当前外形(包括角度、缩放比等等)"
                       "将被合并到前一参数所指定的被合并物体中去",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "横向偏移位置",
        .m_szExplain =
            "本参数指定合并物体欲合并到被合并物体中的横向偏移位置，此位置相对于被合并物体的左边。如果参数值为负值"
            "，此时被合并物体的左边将被自动扩展，如果参数值超出被合并物体的宽度，被合并物体的右边将被自动扩展",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "纵向偏移位置",
        .m_szExplain =
            "本参数指定合并物体欲合并到被合并物体中的纵向偏移位置，此位置相对于被合并物体的顶边。如果参数值为负值"
            "，此时被合并物体的顶边将被自动扩展，如果参数值超出被合并物体的高度，被合并物体的底边将被自动扩展",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "合并物体",
    .m_szEgName = "CmbObject",
    .m_szExplain = "将一个物体的外形合并到另一个物体里面去，如果欲合并物体为动画外形，将仅使用其第一帧",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 84, iext2_fnCartoonCmbObject, iext2::run_command<implement>, command)
