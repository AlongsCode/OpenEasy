#include "../library.hpp"

// 命令 242「置3d投射锥」

#ifndef __E_STATIC_LIB
namespace dx_meta_242 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "X方位",
        .m_szExplain = "声音投射锥的X方位。默认值为0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "Y方位",
        .m_szExplain = "声音投射锥的Y方位。默认值为1.0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "Z方位",
        .m_szExplain = "声音投射锥的Z方位。默认值为0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "内角",
        .m_szExplain = "声音投射锥的内角（范围：0 -- 360度）。默认值为360。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "外角",
        .m_szExplain = "声音投射锥的外角（范围：0 -- 360度）。默认值为360。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "外部声音",
        .m_szExplain = "声音投射锥的外部声音（范围：-10000 -- 0）。默认值为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置3d投射锥",
    .m_szEgName = "SetCone",
    .m_szExplain = "设置3d声音缓冲的声音投射锥、投射锥的角度、锥的外部声音。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 242, edirectx_fn_CDXSoundBuffer_SetCone, dx::entry<242>, dx_meta_242::command)
