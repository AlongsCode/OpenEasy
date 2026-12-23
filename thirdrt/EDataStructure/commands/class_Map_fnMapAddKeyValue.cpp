#include "../library.hpp"

// 命令 91「加入键值对」
// 所属类 support_types::Map

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) noexcept {
    eds::set_raw_bool(result, false);
    if (!args || argc < 3) {
        return;
    }
    try {
        auto* map = eds::box_get<support_types::Map>(args, argc);
        const auto* node = eds::get_node_param(args, argc, 2);
        if (!map || !node) {
            return;
        }
        eds::set_raw_bool(result, map->add_key_value(edk::bin_to_span(args[1].m_pBin), *node));
    } catch (...) {
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "键",
        .m_szExplain = "",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "值",
        .m_szExplain = "",
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入键值对",
    .m_szEgName = "AddKeyValue",
    .m_szExplain = "将“键”和“值”两者配对加入到对象中。如果已存在相同的“键”，则新“值”将覆盖旧“值”。执行成功返回真，失败返回假。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 91, edatastructure_fnMapAddKeyValue,
    implement, command)
