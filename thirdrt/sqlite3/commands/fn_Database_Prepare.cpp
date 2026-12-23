#include "../library.hpp"

// 命令 33「取记录集」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        auto ds = std::make_shared<sq::Dataset>();
        const auto db = sq::box_get<sq::Database>(args, argc, 0);
        const auto sql = sq::get_text_arg(args, argc, 1);
        if (db && db->is_open() && sql.has_value() && !sql->empty()) {
            (void)ds->prepare(db->shared, *sql);
        }
        (void)sq::set_box_result<sq::Dataset>(result, std::move(ds));
    } catch (...) {
        (void)sq::set_box_result<sq::Dataset>(result, {});
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "SQL语句",
        .m_szExplain = "SQL语句中可包含零到多个“SQL参数”，形如“?”“:n”“$v”等，其中n代表一个数值，v代表一个文本。所有“SQL参数”均需经过“Sqlite记录集.绑定参数()”进行值绑定，未经绑定的“SQL参数”其值将视为null。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取记录集",
    .m_szEgName = "GetDataset",
    .m_szExplain = "返回“Sqlite记录集”对象。本方法等效于“Sqlite记录集.置SQL语句()”。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::local_type(2),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sqlite3, 33, sqlite3_fn_Database_Prepare,
    implement, command)
