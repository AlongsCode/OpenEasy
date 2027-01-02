#pragma once

#include "sqlite3_core.hpp"

#include <cstdint>

namespace edk_lib::sqlite3_lib {

// SqliteDataset（Sqlite记录集）命令接口（编号 180..224）
[[nodiscard]] bool query_open(Dataset& ds) noexcept;
[[nodiscard]] bool query_next(Dataset& ds) noexcept;
[[nodiscard]] std::int32_t query_resolve_column(
    edk_sqlite3_stmt* stmt, const abi::mdata_inf& selector_arg);

void query_set_sql(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_get_param_count(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_get_params(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_bind_param(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_is_open(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_open_cmd(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_close_cmd(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_next_cmd(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_bof(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_eof(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_get_record_count(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_get_content(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_get_field_count(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_get_fields(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_get_field_value(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void query_get_field_typed_value(
    abi::data_type_t ret_type,
    abi::mdata_inf* result,
    std::int32_t argc,
    abi::mdata_inf* args) noexcept;

} // namespace edk_lib::sqlite3_lib
