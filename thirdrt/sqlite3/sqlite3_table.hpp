#pragma once

#include "sqlite3_core.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace edk_lib::sqlite3_lib {

struct TableStmtGuard {
    edk_sqlite3_stmt* stmt = nullptr;

    TableStmtGuard() noexcept = default;
    explicit TableStmtGuard(edk_sqlite3_stmt* s) noexcept : stmt(s) {}
    TableStmtGuard(const TableStmtGuard&)            = delete;
    TableStmtGuard& operator=(const TableStmtGuard&) = delete;

    ~TableStmtGuard() noexcept {
        reset();
    }

    void reset() noexcept {
        if (stmt) {
            (void)api().finalize(stmt);
            stmt = nullptr;
        }
    }
};

[[nodiscard]] inline std::string quote_sql_ident(std::string_view ident_utf8) {
    std::string out;
    out.reserve(ident_utf8.size() + 2u);
    out.push_back('"');
    for (const char ch : ident_utf8) {
        if (ch == '"') {
            out.push_back('"');
        }
        out.push_back(ch);
    }
    out.push_back('"');
    return out;
}

[[nodiscard]] inline bool is_already_quoted_sql_ident(std::string_view s) noexcept {
    if (s.size() < 2u) {
        return false;
    }
    if (s.front() == '[' && s.back() == ']') {
        return s.substr(1u, s.size() - 2u).find(']') == std::string_view::npos;
    }
    if ((s.front() == '"' && s.back() == '"') || (s.front() == '`' && s.back() == '`')) {
        const char q = s.front();
        const std::string_view inner = s.substr(1u, s.size() - 2u);
        for (std::size_t i = 0; i < inner.size(); ++i) {
            if (inner[i] == q) {
                if (i + 1u >= inner.size() || inner[i + 1u] != q) {
                    return false;
                }
                ++i;
            }
        }
        return true;
    }
    return false;
}

[[nodiscard]] inline std::string format_single_sql_ident(std::string_view ident_utf8) {
    return is_already_quoted_sql_ident(ident_utf8)
        ? std::string(ident_utf8)
        : quote_sql_ident(ident_utf8);
}

[[nodiscard]] inline std::string resolve_table_sql_ident(
    edk_sqlite3* db_raw, std::string_view table_name_utf8) {
    if (is_already_quoted_sql_ident(table_name_utf8)) {
        return std::string(table_name_utf8);
    }
    const std::size_t dot = table_name_utf8.find('.');
    if (dot == std::string_view::npos) {
        return quote_sql_ident(table_name_utf8);
    }

    const std::string literal = quote_sql_ident(table_name_utf8);
    if (db_raw) {
        std::string probe = "SELECT * FROM ";
        probe.append(literal);
        probe.append(" LIMIT 0");
        edk_sqlite3_stmt* stmt = nullptr;
        if (api().prepare_v2(db_raw, probe.c_str(), static_cast<int>(probe.size()), &stmt, nullptr) == EDK_SQLITE_OK && stmt) {
            (void)api().finalize(stmt);
            return literal;
        }
        if (stmt) {
            (void)api().finalize(stmt);
        }
    }

    const std::string_view schema = table_name_utf8.substr(0u, dot);
    const std::string_view tbl    = table_name_utf8.substr(dot + 1u);
    if (!schema.empty() && !tbl.empty() && tbl.find('.') == std::string_view::npos) {
        std::string qualified = format_single_sql_ident(schema);
        qualified.push_back('.');
        qualified.append(format_single_sql_ident(tbl));
        return qualified;
    }
    return literal;
}

[[nodiscard]] inline bool table_is_valid_record_no(
    const Table& table, std::int32_t rec_no) noexcept {
    return table.is_open() &&
           !table.rowids.empty() &&
           rec_no >= 1 &&
           static_cast<std::size_t>(rec_no) <= table.rowids.size();
}

[[nodiscard]] inline bool table_is_valid_field_index(
    const Table& table, std::int32_t field_idx1) noexcept {
    return table.is_open() &&
           !table.field_names_utf8.empty() &&
           field_idx1 >= 1 &&
           static_cast<std::size_t>(field_idx1) <= table.field_names_utf8.size();
}

inline void table_reset_bind_values(Table& table) {
    table.bind_values.assign(table.field_names_utf8.size(), std::monostate{});
}

[[nodiscard]] inline bool table_refresh(Table& table, bool reset_binds = false) {
    edk_sqlite3* h = table.db_raw();
    if (!table.is_open() || !h || table.table_name_utf8.empty()) {
        return false;
    }

    const std::string tbl_ident = resolve_table_sql_ident(h, table.table_name_utf8);

    std::vector<std::string> new_fields;
    {
        std::string sql = "SELECT * FROM ";
        sql.append(tbl_ident);
        sql.append(" LIMIT 0");
        TableStmtGuard guard;
        if (api().prepare_v2(h, sql.c_str(), static_cast<int>(sql.size()), &guard.stmt, nullptr) != EDK_SQLITE_OK ||
            !guard.stmt) {
            return false;
        }
        const int col_count = api().column_count(guard.stmt);
        if (col_count <= 0) {
            return false;
        }
        new_fields.reserve(static_cast<std::size_t>(col_count));
        for (int i = 0; i < col_count; ++i) {
            const char* nm = api().column_name(guard.stmt, i);
            new_fields.emplace_back(nm ? nm : "");
        }
        const int step_rc = api().step(guard.stmt);
        if (step_rc != EDK_SQLITE_DONE && step_rc != EDK_SQLITE_ROW) {
            return false;
        }
    }

    std::vector<std::int64_t> new_rowids;
    {
        std::string sql = "SELECT _ROWID_ FROM ";
        sql.append(tbl_ident);
        sql.append(" ORDER BY _ROWID_");
        TableStmtGuard guard;
        if (api().prepare_v2(h, sql.c_str(), static_cast<int>(sql.size()), &guard.stmt, nullptr) != EDK_SQLITE_OK ||
            !guard.stmt) {
            return false;
        }
        int step_rc = EDK_SQLITE_OK;
        while ((step_rc = api().step(guard.stmt)) == EDK_SQLITE_ROW) {
            new_rowids.push_back(api().column_int64(guard.stmt, 0));
        }
        if (step_rc != EDK_SQLITE_DONE) {
            return false;
        }
    }

    table.field_names_utf8 = std::move(new_fields);
    table.rowids           = std::move(new_rowids);
    if (reset_binds || table.bind_values.size() != table.field_names_utf8.size()) {
        table_reset_bind_values(table);
    }
    return true;
}

[[nodiscard]] inline bool table_open(
    Table& table, std::string_view table_name_host, const std::shared_ptr<Database>& db_obj) {
    if (table_name_host.empty() || !db_obj || !db_obj->is_open()) {
        return false;
    }
    std::string name_utf8 = host_to_utf8(table_name_host);
    if (name_utf8.empty()) {
        return false;
    }

    table.close();
    table.db              = db_obj->shared;
    table.table_name_utf8 = std::move(name_utf8);
    table.record_no       = 0;
    table.mode            = Table::Mode::Browse;

    if (!table_refresh(table, true)) {
        table.close();
        return false;
    }
    return true;
}

[[nodiscard]] inline bool table_goto_record(Table& table, std::int64_t target) noexcept {
    if (!table.is_open()) {
        return false;
    }
    const std::int64_t count = static_cast<std::int64_t>(table.rowids.size());
    if (target <= 0) {
        table.record_no = 0;
        return false;
    }
    if (target > count) {
        table.record_no = static_cast<std::int32_t>(count + 1);
        return false;
    }
    table.record_no = static_cast<std::int32_t>(target);
    return true;
}

[[nodiscard]] inline bool table_bof(const Table* table) noexcept {
    if (!table || !table->is_open() || table->rowids.empty()) {
        return true;
    }
    return table->record_no <= 0;
}

[[nodiscard]] inline bool table_eof(const Table* table) noexcept {
    if (!table || !table->is_open() || table->rowids.empty()) {
        return true;
    }
    return static_cast<std::int64_t>(table->record_no) > static_cast<std::int64_t>(table->rowids.size());
}

[[nodiscard]] inline bool table_edit(Table& table) {
    if (!table_is_valid_record_no(table, table.record_no)) {
        return false;
    }
    table_reset_bind_values(table);
    table.mode = Table::Mode::Edit;
    return true;
}

[[nodiscard]] inline bool table_insert(Table& table) {
    if (!table.is_open()) {
        return false;
    }
    table_reset_bind_values(table);
    table.mode = Table::Mode::Insert;
    return true;
}

[[nodiscard]] inline bool table_cancel(Table& table) {
    if (!table.is_open()) {
        return false;
    }
    table_reset_bind_values(table);
    table.mode = Table::Mode::Browse;
    return true;
}

[[nodiscard]] inline bool table_delete(Table& table) {
    edk_sqlite3* h = table.db_raw();
    if (!h || !table_is_valid_record_no(table, table.record_no) || table.table_name_utf8.empty()) {
        return false;
    }
    const std::int64_t rowid = table.rowids[static_cast<std::size_t>(table.record_no - 1)];
    const std::string tbl_ident = resolve_table_sql_ident(h, table.table_name_utf8);
    std::string sql = "DELETE FROM ";
    sql.append(tbl_ident);
    sql.append(" WHERE _ROWID_ = ?1");

    int step_rc = EDK_SQLITE_ERROR;
    {
        TableStmtGuard guard;
        if (api().prepare_v2(h, sql.c_str(), static_cast<int>(sql.size()), &guard.stmt, nullptr) != EDK_SQLITE_OK ||
            !guard.stmt) {
            return false;
        }
        if (api().bind_int64(guard.stmt, 1, rowid) != EDK_SQLITE_OK) {
            return false;
        }
        step_rc = api().step(guard.stmt);
    }

    if (step_rc != EDK_SQLITE_DONE) {
        return false;
    }
    table.mode = Table::Mode::Browse;
    (void)table_refresh(table, true);
    table.record_no = 0;
    return true;
}

[[nodiscard]] inline bool table_bind_pending_value(
    edk_sqlite3_stmt* stmt, int param_idx, const Table::PendingValue& pv) noexcept {
    return std::visit(
        [stmt, param_idx](const auto& val) noexcept -> bool {
            using T = std::decay_t<decltype(val)>;
            if constexpr (std::is_same_v<T, std::monostate>) {
                return false;
            } else if constexpr (std::is_same_v<T, std::int32_t>) {
                return api().bind_int(stmt, param_idx, static_cast<int>(val)) == EDK_SQLITE_OK;
            } else if constexpr (std::is_same_v<T, std::int64_t>) {
                return api().bind_int64(stmt, param_idx, val) == EDK_SQLITE_OK;
            } else if constexpr (std::is_same_v<T, double>) {
                return api().bind_double(stmt, param_idx, val) == EDK_SQLITE_OK;
            } else if constexpr (std::is_same_v<T, std::string>) {
                return api().bind_text_copy(
                           stmt, param_idx, val.c_str(), static_cast<int>(val.size())) == EDK_SQLITE_OK;
            } else if constexpr (std::is_same_v<T, std::vector<std::uint8_t>>) {
                const void* ptr = val.empty()
                    ? static_cast<const void*>("")
                    : static_cast<const void*>(val.data());
                return api().bind_blob_copy(
                           stmt, param_idx, ptr, static_cast<int>(val.size())) == EDK_SQLITE_OK;
            }
        },
        pv);
}

[[nodiscard]] inline bool table_post(Table& table) {
    edk_sqlite3* h = table.db_raw();
    if (!table.is_open() || !h || table.table_name_utf8.empty()) {
        return false;
    }
    if (table.mode != Table::Mode::Edit && table.mode != Table::Mode::Insert) {
        return false;
    }
    if (table.field_names_utf8.empty() || table.bind_values.size() != table.field_names_utf8.size()) {
        return false;
    }
    if (table.mode == Table::Mode::Edit && !table_is_valid_record_no(table, table.record_no)) {
        return false;
    }

    std::vector<std::size_t> set_cols;
    set_cols.reserve(table.bind_values.size());
    for (std::size_t i = 0; i < table.bind_values.size(); ++i) {
        if (!std::holds_alternative<std::monostate>(table.bind_values[i])) {
            set_cols.push_back(i);
        }
    }
    if (set_cols.empty()) {
        return false;
    }

    const std::string tbl_ident = resolve_table_sql_ident(h, table.table_name_utf8);
    std::string sql;
    if (table.mode == Table::Mode::Edit) {
        sql = "UPDATE ";
        sql.append(tbl_ident);
        sql.append(" SET ");
        for (std::size_t j = 0; j < set_cols.size(); ++j) {
            if (j > 0u) {
                sql.push_back(',');
            }
            sql.append(quote_sql_ident(table.field_names_utf8[set_cols[j]]));
            sql.append("=?");
        }
        sql.append(" WHERE _ROWID_=?");
    } else {
        sql = "INSERT INTO ";
        sql.append(tbl_ident);
        sql.append(" (");
        for (std::size_t j = 0; j < set_cols.size(); ++j) {
            if (j > 0u) {
                sql.push_back(',');
            }
            sql.append(quote_sql_ident(table.field_names_utf8[set_cols[j]]));
        }
        sql.append(") VALUES (");
        for (std::size_t j = 0; j < set_cols.size(); ++j) {
            if (j > 0u) {
                sql.push_back(',');
            }
            sql.push_back('?');
        }
        sql.push_back(')');
    }

    int step_rc = EDK_SQLITE_ERROR;
    {
        TableStmtGuard guard;
        if (api().prepare_v2(h, sql.c_str(), static_cast<int>(sql.size()), &guard.stmt, nullptr) != EDK_SQLITE_OK ||
            !guard.stmt) {
            return false;
        }
        for (std::size_t j = 0; j < set_cols.size(); ++j) {
            if (!table_bind_pending_value(
                    guard.stmt, static_cast<int>(j + 1u), table.bind_values[set_cols[j]])) {
                return false;
            }
        }
        if (table.mode == Table::Mode::Edit) {
            const std::int64_t rowid = table.rowids[static_cast<std::size_t>(table.record_no - 1)];
            if (api().bind_int64(guard.stmt, static_cast<int>(set_cols.size() + 1u), rowid) != EDK_SQLITE_OK) {
                return false;
            }
        }
        step_rc = api().step(guard.stmt);
    }

    if (step_rc != EDK_SQLITE_DONE) {
        return false;
    }
    table.mode = Table::Mode::Browse;
    (void)table_refresh(table, true);
    return true;
}

[[nodiscard]] inline bool table_locate(Table& table, std::string_view where_host) {
    edk_sqlite3* h = table.db_raw();
    if (!table.is_open() || !h || table.table_name_utf8.empty() || where_host.empty()) {
        return false;
    }
    const std::int64_t count = static_cast<std::int64_t>(table.rowids.size());
    if (count <= 0 || static_cast<std::int64_t>(table.record_no) > count) {
        return false;
    }
    const std::string where_utf8 = host_to_utf8(where_host);
    if (where_utf8.empty()) {
        return false;
    }

    const std::string tbl_ident = resolve_table_sql_ident(h, table.table_name_utf8);
    std::string sql = "SELECT _ROWID_ FROM ";
    sql.append(tbl_ident);
    if (table.record_no >= 1) {
        const std::int64_t start_rowid = table.rowids[static_cast<std::size_t>(table.record_no - 1)];
        sql.append(" WHERE _ROWID_>=");
        sql.append(std::to_string(start_rowid));
        sql.append(" AND (");
        sql.append(where_utf8);
        sql.append(") ORDER BY _ROWID_ LIMIT 1");
    } else {
        sql.append(" WHERE (");
        sql.append(where_utf8);
        sql.append(") ORDER BY _ROWID_ LIMIT 1");
    }

    TableStmtGuard guard;
    if (api().prepare_v2(h, sql.c_str(), static_cast<int>(sql.size()), &guard.stmt, nullptr) != EDK_SQLITE_OK ||
        !guard.stmt) {
        return false;
    }
    if (api().step(guard.stmt) != EDK_SQLITE_ROW) {
        return false;
    }
    const std::int64_t found_rowid = api().column_int64(guard.stmt, 0);
    const auto it = std::lower_bound(table.rowids.begin(), table.rowids.end(), found_rowid);
    if (it != table.rowids.end() && *it == found_rowid) {
        table.record_no = static_cast<std::int32_t>(std::distance(table.rowids.begin(), it) + 1);
        return true;
    }
    return false;
}

[[nodiscard]] inline std::int32_t table_resolve_field_index(
    const Table& table, const abi::mdata_inf& selector_arg) {
    if (!table.is_open() || table.field_names_utf8.empty()) {
        return -1;
    }
    const auto sel = parse_field_selector(selector_arg);
    if (!sel.has_value()) {
        return -1;
    }
    if (!sel->is_name) {
        return table_is_valid_field_index(table, sel->index1) ? sel->index1 : -1;
    }
    const std::string target_utf8 = host_to_utf8(sel->name);
    if (target_utf8.empty()) {
        return -1;
    }
    for (std::size_t i = 0; i < table.field_names_utf8.size(); ++i) {
        if (ascii_iequals(table.field_names_utf8[i], target_utf8)) {
            return static_cast<std::int32_t>(i + 1u);
        }
    }
    return -1;
}

[[nodiscard]] inline bool table_get_value_by_index(
    const Table& table, std::int32_t field_idx1, abi::mdata_inf* target, bool is_var) {
    edk_sqlite3* h = table.db_raw();
    if (!h || !target || table.table_name_utf8.empty()) {
        return false;
    }
    if (!table_is_valid_field_index(table, field_idx1) ||
        !table_is_valid_record_no(table, table.record_no)) {
        return false;
    }

    const std::string col_ident = quote_sql_ident(
        table.field_names_utf8[static_cast<std::size_t>(field_idx1 - 1)]);
    const std::string tbl_ident = resolve_table_sql_ident(h, table.table_name_utf8);
    const std::int64_t rowid    = table.rowids[static_cast<std::size_t>(table.record_no - 1)];

    std::string sql = "SELECT ";
    sql.append(col_ident);
    sql.append(" FROM ");
    sql.append(tbl_ident);
    sql.append(" WHERE _ROWID_ = ?1");

    TableStmtGuard guard;
    if (api().prepare_v2(h, sql.c_str(), static_cast<int>(sql.size()), &guard.stmt, nullptr) != EDK_SQLITE_OK ||
        !guard.stmt) {
        return false;
    }
    if (api().bind_int64(guard.stmt, 1, rowid) != EDK_SQLITE_OK) {
        return false;
    }
    if (api().step(guard.stmt) != EDK_SQLITE_ROW) {
        return false;
    }
    return read_stmt_column(guard.stmt, 0, target, is_var);
}

[[nodiscard]] inline bool table_set_value_by_index(
    Table& table, std::int32_t field_idx1, const abi::mdata_inf& val) {
    if (!table_is_valid_field_index(table, field_idx1)) {
        return false;
    }
    if (table.bind_values.size() != table.field_names_utf8.size()) {
        table.bind_values.resize(table.field_names_utf8.size());
    }
    auto& slot = table.bind_values[static_cast<std::size_t>(field_idx1 - 1)];
    slot = std::monostate{};

    const abi::data_type_t base = val.m_dtDataType & ~abi::dt_is_var;
    const bool is_var = (val.m_dtDataType & abi::dt_is_var) != 0u;

    switch (base) {
    case abi::sdt_bool: {
        const abi::bool_t b = is_var ? (val.m_pBool ? *val.m_pBool : 0) : val.m_bool;
        slot = std::int32_t{b != 0 ? 1 : 0};
        return true;
    }
    case abi::sdt_byte: {
        const auto v = is_var ? (val.m_pByte ? *val.m_pByte : std::uint8_t{0}) : val.m_byte;
        slot = static_cast<std::int32_t>(v);
        return true;
    }
    case abi::sdt_short: {
        const auto v = is_var ? (val.m_pShort ? *val.m_pShort : std::int16_t{0}) : val.m_short;
        slot = static_cast<std::int32_t>(v);
        return true;
    }
    case abi::sdt_int: {
        const auto v = is_var ? (val.m_pInt ? *val.m_pInt : 0) : val.m_int;
        slot = static_cast<std::int32_t>(v);
        return true;
    }
    case abi::sdt_int64: {
        const auto v = is_var ? (val.m_pInt64 ? *val.m_pInt64 : 0) : val.m_int64;
        slot = static_cast<std::int64_t>(v);
        return true;
    }
    case abi::sdt_float: {
        const float v = is_var ? (val.m_pFloat ? *val.m_pFloat : 0.0f) : val.m_float;
        slot = static_cast<double>(v);
        return true;
    }
    case abi::sdt_double:
    case abi::sdt_date_time: {
        const double v = is_var ? (val.m_pDouble ? *val.m_pDouble : 0.0) : val.m_double;
        slot = v;
        return true;
    }
    case abi::sdt_text: {
        const char* p = is_var ? (val.m_ppText ? *val.m_ppText : nullptr) : val.m_pText;
        if (!p) {
            return false;
        }
        slot = host_to_utf8(p);
        return true;
    }
    case abi::sdt_bin: {
        const abi::byte_t* raw = is_var ? (val.m_ppBin ? *val.m_ppBin : nullptr) : val.m_pBin;
        if (!raw) {
            return false;
        }
        const edk::bytes_view sp = edk::bin_to_span(raw);
        slot = std::vector<std::uint8_t>(sp.begin(), sp.end());
        return true;
    }
    default:
        return false;
    }
}

inline void table_get_field_typed_value(
    abi::data_type_t ret_type,
    abi::mdata_inf* result,
    std::int32_t argc,
    abi::mdata_inf* args) noexcept {
    init_typed_result_default(result, ret_type);
    write_opt_bool_out(args, argc, 2, false);
    if (!result || !args || argc < 2) {
        return;
    }
    try {
        const auto table = box_get<Table>(args, argc, 0);
        if (!table) {
            return;
        }
        const std::int32_t field_idx1 = table_resolve_field_index(*table, args[1]);
        if (field_idx1 < 1) {
            return;
        }
        result->m_dtDataType = ret_type;
        const bool ok = table_get_value_by_index(*table, field_idx1, result, false);
        write_opt_bool_out(args, argc, 2, ok);
    } catch (...) {
        write_opt_bool_out(args, argc, 2, false);
    }
}

[[nodiscard]] inline void* table_get_content_ary(
    const Table& table, bool include_header) noexcept {
    edk_sqlite3* h = table.db_raw();
    if (!table.is_open() || !h || table.table_name_utf8.empty()) {
        return edk::make_empty_ary();
    }
    try {
        std::string sql_utf8 = "SELECT * FROM ";
        sql_utf8.append(resolve_table_sql_ident(h, table.table_name_utf8));
        sql_utf8.append(" ORDER BY _ROWID_ ");

        char** table_data = nullptr;
        int nrow = 0;
        int ncol = 0;
        const int rc = api().get_table(h, sql_utf8.c_str(), &table_data, &nrow, &ncol, nullptr);
        struct GetTableGuard {
            char** ptr = nullptr;
            ~GetTableGuard() noexcept {
                if (ptr) {
                    api().free_table(ptr);
                }
            }
        } guard{table_data};

        if (rc != EDK_SQLITE_OK || !table_data || nrow <= 0 || ncol <= 0) {
            return edk::make_empty_ary();
        }

        const std::int32_t out_rows = include_header ? (nrow + 1) : nrow;
        const std::size_t start_idx = include_header ? 0u : static_cast<std::size_t>(ncol);
        const std::size_t total =
            static_cast<std::size_t>(out_rows) * static_cast<std::size_t>(ncol);
        std::vector<std::string> cells;
        cells.reserve(total);
        for (std::size_t i = 0; i < total; ++i) {
            const char* cell = table_data[start_idx + i];
            cells.push_back(cell ? utf8_to_host(cell) : std::string{});
        }
        return make_text_2d_ary(out_rows, static_cast<std::int32_t>(ncol), cells);
    } catch (...) {
        return edk::make_empty_ary();
    }
}

} // namespace edk_lib::sqlite3_lib
