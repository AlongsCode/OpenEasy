#include "../library.hpp"

// 命令 153「取所有字段」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!result) {
        return;
    }
    *result = {};
    try {
        const auto table = sq::box_get<sq::Table>(args, argc, 0);
        if (!table || !table->is_open() || table->field_names_utf8.empty()) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }
        std::vector<std::string> host_names;
        host_names.reserve(table->field_names_utf8.size());
        for (const auto& name_utf8 : table->field_names_utf8) {
            host_names.push_back(sq::utf8_to_host(name_utf8));
        }
        result->m_pAryData = edk::make_text_ary(host_names);
    } catch (...) {
        result->m_pAryData = edk::make_empty_ary();
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "取所有字段",
    .m_szEgName = "GetFields",
    .m_szExplain = "返回一个一维文本型数组，其中包含了当前表中的所有字段名称。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::ReturnArray |
                static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 153, sqlite3_fn_Table_GetFields,
    implement, command)
