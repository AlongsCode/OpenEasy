#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 77「播放动画」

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
    p->frame = p->iterations = 0;
    p->loops = a.integer(2);
    p->destroy_after = a.integer(3);
    p->delay = a.integer(4);
    p->repeat_delay = a.integer(5);
    p->next_frame = p->loops < 0 ? 0 : GetTickCount64() + std::max(10, p->delay);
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
        .m_szName = "播放次数",
        .m_szExplain = "本参数指定欲播放动画的次数，-1:暂停播放；0:无限次播放；>0:播放指定次数",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "自动销毁",
        .m_szExplain = "本参数当指定次数播放完毕后，是否自动销毁。如果本参数被省略，默认值为假",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "每帧附加间隔时间",
        .m_szExplain = "本参数指定播放动画每帧时除了每帧本身设置的间隔时间外的附加间隔时间，单位为毫秒。如果本参数"
                       "被省略，默认值为0，即无附加间隔时间",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "每次播放间隔时间",
        .m_szExplain =
            "当播放次数参数不为-"
            "1时，本参数指定动画每次播放之间的间隔时间，单位为毫秒。如果本参数被省略，默认值为0，即无间隔时间",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "播放动画",
    .m_szEgName = "PlayGIF",
    .m_szExplain = "如果指定物体内的图片为GIF格式，则开始或停止播放其GIF动画",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 77, iext2_fnCartoonPlayGIF, iext2::run_command<implement>, command)
