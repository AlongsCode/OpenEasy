#include "command.hpp"

// 命令 33「插入行」

namespace {
void fnInsertRow(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    result->m_int = -1;
    auto list = a.unit<ValueList>();
    if (!list)
        return;
    ValueListItem item;
    item.key = a.text(1);
    item.value = a.text(2);
    auto empty =
        std::find_if(list->rows.begin(), list->rows.end(), [](const auto &row) { return row.key.empty(); });
    if (empty != list->rows.end()) {
        result->m_int = static_cast<int>(empty - list->rows.begin());
        *empty = std::move(item);
    } else {
        int index = a.integer(3) ? static_cast<int>(list->rows.size())
                                 : std::clamp(list->selTop, 0, static_cast<int>(list->rows.size()));
        list->rows.insert(list->rows.begin() + index, std::move(item));
        result->m_int = index;
    }
    list->redraw();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "键名称",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "值",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "添加",
        .m_szExplain = "如果为真，则插入到最后。否则插入到当前行。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "插入行",
    .m_szEgName = "InsertRow",
    .m_szExplain = "如果存在空键值，则自动填充到空键值处。成功返回新插入行的索引，失败返回-1。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 33, vclbase_InsertRow, vclbase::run_command<&fnInsertRow>, command)
