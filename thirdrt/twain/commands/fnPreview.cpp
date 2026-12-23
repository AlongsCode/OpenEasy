#include "../components.hpp"

// 命令 7「预览」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    // args[0] 是接收者。
    twain_components::call(7,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "预览或取消预览",
        .m_szExplain = "本参数为真表示预览，为假表示取消预览",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "预览速率",
        .m_szExplain = "本参数表示要预览的速率，单位为毫秒, -1代表取设备默认值。比如设为60,说明60毫秒捕获一帧。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = -1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "预览",
    .m_szEgName = "Preview",
    .m_szExplain = "预览视频。",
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

EDK_DEFINE_NAMED_RAW_CMD(twain, 7, twain_fnPreview,
    implement, command)
