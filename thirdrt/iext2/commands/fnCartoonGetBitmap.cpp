#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 83「取区域图片」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    auto data = s.capture(a.integer(1), a.integer(2), a.integer(3), a.integer(4), a.integer(5, default_color));
    r->m_pBin = edk::host::clone_bin(data);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "左边",
        .m_szExplain = "本参数指定矩形区域左边的横坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "顶边",
        .m_szExplain = "本参数指定矩形区域顶边的纵坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "宽度",
        .m_szExplain = "本参数指定矩形区域的宽度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "高度",
        .m_szExplain = "本参数指定矩形区域的高度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "背景替代色",
        .m_szExplain = "本参数指定如何将动画框背景加入到输出图像中去。如果参数值为“#"
                       "默认色”，则背景部分被原样加入到输出图像中，否则背景部分将被指定颜色所替换。如果本参数被省"
                       "略，默认值为“#默认色”",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取区域图片",
    .m_szEgName = "GetRegionBitmap",
    .m_szExplain = "返回动画框中指定区域的图片内容，如果指定区域为空，将返回空字节集",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bin,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 83, iext2_fnCartoonGetBitmap, iext2::run_command<implement>, command)
