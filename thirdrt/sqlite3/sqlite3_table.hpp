#pragma once

#include "sqlite3_core.hpp"

#include <cstdint>
#include <memory>
#include <string_view>

namespace edk_lib::sqlite3_lib {

[[nodiscard]] bool table_refresh(Table& table, bool reset_binds = false);
[[nodiscard]] bool table_open(
    Table& table, std::string_view table_name_host, const std::shared_ptr<Database>& db_obj);
[[nodiscard]] bool table_goto_record(Table& table, std::int64_t target) noexcept;
[[nodiscard]] bool table_bof(const Table* table) noexcept;
[[nodiscard]] bool table_eof(const Table* table) noexcept;
[[nodiscard]] bool table_edit(Table& table);
[[nodiscard]] bool table_insert(Table& table);
[[nodiscard]] bool table_cancel(Table& table);
[[nodiscard]] bool table_delete(Table& table);
[[nodiscard]] bool table_post(Table& table);
[[nodiscard]] bool table_locate(Table& table, std::string_view where_host);
[[nodiscard]] std::int32_t table_resolve_field_index(
    const Table& table, const abi::mdata_inf& selector_arg);
[[nodiscard]] bool table_get_value_by_index(
    const Table& table, std::int32_t field_idx1, abi::mdata_inf* target, bool is_var);
[[nodiscard]] bool table_set_value_by_index(
    Table& table, std::int32_t field_idx1, const abi::mdata_inf& val);
void table_get_field_typed_value(
    abi::data_type_t ret_type,
    abi::mdata_inf* result,
    std::int32_t argc,
    abi::mdata_inf* args) noexcept;
[[nodiscard]] void* table_get_content_ary(
    const Table& table, bool include_header) noexcept;

} // namespace edk_lib::sqlite3_lib
