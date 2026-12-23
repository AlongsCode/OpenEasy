#include "../library.hpp"

// 命令 92「取键值」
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
        const auto* map = eds::box_get<support_types::Map>(args, argc);
        if (!map || !eds::get_node_out_box(args, argc, 2)) {
            return;
        }
        const auto* found = map->find(edk::bin_to_span(args[1].m_pBin));
        if (found) {
            eds::set_raw_bool(result, eds::write_node_param(args, argc, 2, *found));
        } else {
            (void)eds::clear_node_param(args, argc, 2);
        }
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
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取键值",
    .m_szEgName = "GetKeyValue",
    .m_szExplain = "如果对象中没有指定的键，则返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 92, edatastructure_fnMapGetKeyValue,
    implement, command)
