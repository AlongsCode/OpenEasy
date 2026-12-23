#pragma once

#include "sqlite3_core.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace edk_lib::sqlite3_lib {

// ============================================================================
// SqliteDataset (`Sqlite记录集`) Query Operations (Commands 180..224)
// ============================================================================

[[nodiscard]] inline bool query_open(Dataset& ds) noexcept {
    if (!ds.is_valid()) {
        ds.has_row = false;
        return false;
    }
    ds.record_count = 0;
    ds.bof = true;
    ds.eof = true;
    ds.is_open = false;
    ds.has_row = false;

    (void)api().reset(ds.stmt);
    const int rc = api().step(ds.stmt);
    std::int32_t count = 0;
    bool ok = false;
    if (rc == EDK_SQLITE_ROW) {
        count = 1;
        while (api().step(ds.stmt) == EDK_SQLITE_ROW) {
            ++count;
        }
        ok = true;
    } else {
        ok = (rc == EDK_SQLITE_DONE);
    }

    (void)api().reset(ds.stmt);
    ds.record_count = count;
    ds.bof = true;
    ds.eof = (count == 0);
    ds.is_open = true;
    ds.has_row = false;
    return ok;
}

[[nodiscard]] inline bool query_next(Dataset& ds) noexcept {
    if (!ds.is_valid()) {
        ds.has_row = false;
        return false;
    }
    const int rc = api().step(ds.stmt);
    ds.bof = false;
    ds.eof = (rc == EDK_SQLITE_DONE);
    ds.has_row = (rc == EDK_SQLITE_ROW);
    return ds.has_row;
}

[[nodiscard]] inline std::int32_t query_resolve_column(
    edk_sqlite3_stmt* stmt, const abi::mdata_inf& selector_arg) {
    if (!stmt) {
        return -1;
    }
    const auto sel = parse_field_selector(selector_arg);
    if (!sel.has_value()) {
        return -1;
    }
    const std::int32_t col0 = sel->is_name
        ? find_stmt_column_index(stmt, sel->name)
        : (sel->index1 - 1);
    if (col0 < 0 || col0 >= api().column_count(stmt)) {
        return -1;
    }
    return col0;
}

inline void query_set_sql(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    set_bool_result(result, false);
    if (!args || argc < 3) {
        return;
    }
    try {
        const auto ds = box_ensure<Dataset>(args, argc, 0);
        const auto sql = get_text_arg(args, argc, 1);
        const auto db = box_get<Database>(args, argc, 2);
        if (!ds || !db || !db->is_open() || !sql.has_value() || sql->empty()) {
            return;
        }
        set_bool_result(result, ds->prepare(db->shared, *sql));
    } catch (...) {
        set_bool_result(result, false);
    }
}

inline void query_get_param_count(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    set_int_result(result, 0);
    try {
        const auto ds = box_get<Dataset>(args, argc, 0);
        if (!ds || !ds->is_valid()) {
            return;
        }
        set_int_result(result, static_cast<std::int32_t>(api().bind_parameter_count(ds->stmt)));
    } catch (...) {
        set_int_result(result, 0);
    }
}

inline void query_get_params(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!result) {
        return;
    }
    *result = {};
    try {
        const auto ds = box_get<Dataset>(args, argc, 0);
        if (!ds || !ds->is_valid()) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }
        const int count = api().bind_parameter_count(ds->stmt);
        if (count <= 0) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }
        std::vector<std::string> params;
        params.reserve(static_cast<std::size_t>(count));
        for (int i = 1; i <= count; ++i) {
            const char* name = api().bind_parameter_name(ds->stmt, i);
            params.push_back((name && *name != '\0') ? utf8_to_host(name) : std::string{});
        }
        result->m_pAryData = edk::make_text_ary(params);
    } catch (...) {
        result->m_pAryData = edk::make_empty_ary();
    }
}

inline void query_bind_param(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    set_bool_result(result, false);
    if (!args || argc < 2) {
        return;
    }
    try {
        const auto ds = box_get<Dataset>(args, argc, 0);
        if (!ds || !ds->is_valid()) {
            return;
        }
        const auto sel = parse_field_selector(args[1]);
        if (!sel.has_value()) {
            return;
        }
        std::int32_t idx1 = -1;
        if (sel->is_name) {
            const std::string name_utf8 = host_to_utf8(sel->name);
            if (name_utf8.empty()) {
                return;
            }
            idx1 = static_cast<std::int32_t>(
                api().bind_parameter_index(ds->stmt, name_utf8.c_str()));
        } else {
            idx1 = sel->index1;
        }
        if (idx1 <= 0) {
            return;
        }
        bool ok = false;
        if (argc < 3 || args[2].m_dtDataType == abi::sdt_null) {
            ok = (api().bind_null(ds->stmt, idx1) == EDK_SQLITE_OK);
        } else {
            ok = bind_stmt_param(ds->stmt, idx1, args[2]);
        }
        set_bool_result(result, ok);
    } catch (...) {
        set_bool_result(result, false);
    }
}

inline void query_is_open(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto ds = box_get<Dataset>(args, argc, 0);
    set_bool_result(result, ds && ds->is_open && ds->is_valid());
}

inline void query_open_cmd(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    set_bool_result(result, false);
    try {
        const auto ds = box_get<Dataset>(args, argc, 0);
        if (!ds || !ds->is_valid()) {
            return;
        }
        set_bool_result(result, query_open(*ds));
    } catch (...) {
        set_bool_result(result, false);
    }
}

inline void query_close_cmd(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const auto ds = box_get<Dataset>(args, argc, 0);
        set_bool_result(result, ds ? ds->close() : true);
    } catch (...) {
        set_bool_result(result, false);
    }
}

inline void query_next_cmd(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    set_bool_result(result, false);
    try {
        const auto ds = box_get<Dataset>(args, argc, 0);
        if (!ds || !ds->is_valid()) {
            return;
        }
        set_bool_result(result, query_next(*ds));
    } catch (...) {
        set_bool_result(result, false);
    }
}

inline void query_bof(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto ds = box_get<Dataset>(args, argc, 0);
    set_bool_result(result, (!ds || !ds->is_open) ? true : ds->bof);
}

inline void query_eof(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto ds = box_get<Dataset>(args, argc, 0);
    set_bool_result(result, (!ds || !ds->is_open) ? true : ds->eof);
}

inline void query_get_record_count(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto ds = box_get<Dataset>(args, argc, 0);
    set_int_result(result, (!ds || !ds->is_open) ? 0 : ds->record_count);
}

inline void query_get_content(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!result) {
        return;
    }
    *result = {};
    try {
        const auto ds = box_get<Dataset>(args, argc, 0);
        if (!ds || !ds->is_valid() || !ds->is_open || ds->record_count <= 0) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }
        const int col_count = api().column_count(ds->stmt);
        if (col_count <= 0) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }
        const bool include_header = get_bool_arg(args, argc, 1, false);
        if (!query_open(*ds) || ds->record_count <= 0) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }

        std::vector<std::string> cells;
        const std::size_t reserve_rows =
            static_cast<std::size_t>(ds->record_count) + (include_header ? 1u : 0u);
        cells.reserve(reserve_rows * static_cast<std::size_t>(col_count));

        if (include_header) {
            for (int c = 0; c < col_count; ++c) {
                const char* col_name = api().column_name(ds->stmt, c);
                cells.push_back(col_name ? utf8_to_host(col_name) : std::string{});
            }
        }

        std::int32_t data_rows = 0;
        while (api().step(ds->stmt) == EDK_SQLITE_ROW) {
            ++data_rows;
            for (int c = 0; c < col_count; ++c) {
                const unsigned char* txt = api().column_text(ds->stmt, c);
                cells.push_back(
                    txt ? utf8_to_host(reinterpret_cast<const char*>(txt)) : std::string{});
            }
        }

        // Reset cursor back to BOF (matching original _query_Open at end).
        (void)query_open(*ds);

        if (data_rows <= 0) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }
        const std::int32_t total_rows = data_rows + (include_header ? 1 : 0);
        result->m_pAryData = make_text_2d_ary(
            total_rows, static_cast<std::int32_t>(col_count), cells);
    } catch (...) {
        result->m_pAryData = edk::make_empty_ary();
    }
}

inline void query_get_field_count(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    set_int_result(result, 0);
    try {
        const auto ds = box_get<Dataset>(args, argc, 0);
        if (!ds || !ds->is_valid()) {
            return;
        }
        set_int_result(result, static_cast<std::int32_t>(api().column_count(ds->stmt)));
    } catch (...) {
        set_int_result(result, 0);
    }
}

inline void query_get_fields(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!result) {
        return;
    }
    *result = {};
    try {
        const auto ds = box_get<Dataset>(args, argc, 0);
        if (!ds || !ds->is_valid()) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }
        const int col_count = api().column_count(ds->stmt);
        if (col_count <= 0) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }
        std::vector<std::string> fields;
        fields.reserve(static_cast<std::size_t>(col_count));
        for (int c = 0; c < col_count; ++c) {
            const char* col_name = api().column_name(ds->stmt, c);
            fields.push_back(col_name ? utf8_to_host(col_name) : std::string{});
        }
        result->m_pAryData = edk::make_text_ary(fields);
    } catch (...) {
        result->m_pAryData = edk::make_empty_ary();
    }
}

inline void query_get_field_value(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    set_bool_result(result, false);
    if (!args || argc < 3) {
        return;
    }
    try {
        const auto ds = box_get<Dataset>(args, argc, 0);
        if (!ds || !ds->is_valid() || !ds->has_row) {
            return;
        }
        const std::int32_t col0 = query_resolve_column(ds->stmt, args[1]);
        if (col0 < 0) {
            return;
        }
        set_bool_result(result, read_stmt_column(ds->stmt, col0, &args[2], true));
    } catch (...) {
        set_bool_result(result, false);
    }
}

inline void query_get_field_typed_value(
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
        const auto ds = box_get<Dataset>(args, argc, 0);
        if (!ds || !ds->is_valid() || !ds->has_row) {
            return;
        }
        const std::int32_t col0 = query_resolve_column(ds->stmt, args[1]);
        if (col0 < 0) {
            return;
        }
        result->m_dtDataType = ret_type;
        const bool ok = read_stmt_column(ds->stmt, col0, result, false);
        write_opt_bool_out(args, argc, 2, ok);
    } catch (...) {
        write_opt_bool_out(args, argc, 2, false);
    }
}

} // namespace edk_lib::sqlite3_lib
