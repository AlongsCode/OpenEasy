#pragma once

#include <edk.hpp>
#include "third_party/sqlite3/edk_sqlite3_bridge.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace edk_lib::sqlite3_lib {

namespace abi = edk::abi;

// ============================================================================
// 1. Platform ABI Constants & Isolated SQLite 3.54.1 Engine Handle
// ============================================================================

// On x86 (4B), slot 0 of the 10-element hidden struct stays `abi::sdt_int` for
// x86 沿用原版 32 位句柄槽位，x64 扩展为 abi::sdt_ptr。
inline constexpr abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? abi::sdt_ptr : abi::sdt_int;

// Packed byte size of the 10-element hidden compound struct:
// elements[0] = kPtrSdt (sizeof(void*)), elements[1..9] = 9 * sdt_int (36B).
// x86 = 40 bytes (0x28), x64 = 44 bytes (no tail padding assumption).
inline constexpr std::size_t kObjectStorageBytes =
    sizeof(std::uintptr_t) + 9u * sizeof(std::int32_t);

[[nodiscard]] inline const edk_sqlite3_api& api() noexcept {
    return *::edk_lib_sqlite3_get_api();
}

// ============================================================================
// 2. Host <-> UTF-8 Encoding & ASCII Case-Insensitive Comparison
// ============================================================================

[[nodiscard]] inline std::string host_to_utf8(std::string_view sv) {
    if (sv.empty()) {
        return {};
    }
#ifdef _WIN32
    if (edk::os::runtime_code_page() == edk::os::utf8_code_page) {
        return std::string(sv);
    }
    const std::wstring wide = edk::os::to_wide(sv);
    if (wide.empty()) {
        return {};
    }
    const std::u16string u16 = edk::os::os_string_to_u16(wide);
    return edk::text::u16_to_u8(u16);
#else
    return std::string(sv);
#endif
}

[[nodiscard]] inline std::string utf8_to_host(std::string_view sv) {
    if (sv.empty()) {
        return {};
    }
#ifdef _WIN32
    if (edk::os::runtime_code_page() == edk::os::utf8_code_page) {
        return std::string(sv);
    }
    const std::u16string u16 = edk::text::u8_to_u16(sv);
    const std::wstring wide  = edk::os::u16_to_os_string(u16);
    return edk::os::from_wide(wide);
#else
    return std::string(sv);
#endif
}

[[nodiscard]] constexpr unsigned char ascii_toupper(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') ? static_cast<unsigned char>(c - ('a' - 'A')) : c;
}

[[nodiscard]] inline bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_toupper(static_cast<unsigned char>(a[i])) !=
            ascii_toupper(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

// ============================================================================
// 3. ABI Argument, Result & 2D Array Helpers
// ============================================================================

inline void set_bool_result(abi::mdata_inf* result, bool value) noexcept {
    if (result) {
        *result = {};
        result->m_bool = value ? 1 : 0;
    }
}

inline void set_int_result(abi::mdata_inf* result, std::int32_t value) noexcept {
    if (result) {
        *result = {};
        result->m_int = value;
    }
}

inline void set_int64_result(abi::mdata_inf* result, std::int64_t value) noexcept {
    if (result) {
        *result = {};
        result->m_int64 = value;
    }
}

inline void set_text_result(abi::mdata_inf* result, std::string_view sv) noexcept {
    if (result) {
        *result = {};
        result->m_pText = edk::host::clone_text(sv);
    }
}

inline void set_bin_result(abi::mdata_inf* result, std::span<const std::uint8_t> data) noexcept {
    if (result) {
        *result = {};
        result->m_pBin = edk::host::clone_bin(data);
    }
}

inline void init_typed_result_default(abi::mdata_inf* result, abi::data_type_t ret_type) noexcept {
    if (!result) {
        return;
    }
    *result = {};
    if (ret_type == abi::sdt_text) {
        result->m_pText = edk::host::clone_text({});
    } else if (ret_type == abi::sdt_bin) {
        result->m_pBin = edk::host::clone_bin({});
    }
}

[[nodiscard]] inline std::optional<std::string_view> get_text_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return std::nullopt;
    }
    if ((args[idx].m_dtDataType & ~abi::dt_is_var) != abi::sdt_text) {
        return std::nullopt;
    }
    const char* p = ((args[idx].m_dtDataType & abi::dt_is_var) != 0u)
        ? (args[idx].m_ppText ? *args[idx].m_ppText : nullptr)
        : args[idx].m_pText;
    if (!p) {
        return std::nullopt;
    }
    return std::string_view(p);
}

[[nodiscard]] inline bool get_bool_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool default_val = false) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    if ((args[idx].m_dtDataType & abi::dt_is_var) != 0u) {
        return (args[idx].m_pBool != nullptr) ? (*args[idx].m_pBool != 0) : default_val;
    }
    return args[idx].m_bool != 0;
}

[[nodiscard]] inline std::int32_t get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t default_val = 0) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    if ((args[idx].m_dtDataType & abi::dt_is_var) != 0u) {
        return (args[idx].m_pInt != nullptr) ? *args[idx].m_pInt : default_val;
    }
    return args[idx].m_int;
}

inline void write_opt_bool_out(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool value) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return;
    }
    if ((args[idx].m_dtDataType & ~abi::dt_is_var) == abi::sdt_bool && args[idx].m_pBool) {
        *args[idx].m_pBool = value ? 1 : 0;
    }
}

// Easy Language 2D text array: [int32 dims=2][int32 dim1=rows][int32 dim2=cols][char* cells[rows*cols]]
// Row-major order: cell(r, c) == cells[r * cols + c]. Returns empty 1D array [1, 0] if empty.
[[nodiscard]] inline void* make_text_2d_ary(
    std::int32_t rows, std::int32_t cols, const std::vector<std::string>& cells) noexcept {
    if (rows <= 0 || cols <= 0) {
        return edk::make_empty_ary();
    }
    const std::size_t r = static_cast<std::size_t>(rows);
    const std::size_t c = static_cast<std::size_t>(cols);
    constexpr std::size_t header_size = 3u * sizeof(std::int32_t);
    if (r > (std::numeric_limits<std::size_t>::max)() / c) {
        return edk::make_empty_ary();
    }
    const std::size_t total = r * c;
    if (total > cells.size() ||
        total > ((std::numeric_limits<std::size_t>::max)() - header_size) / sizeof(char*)) {
        return edk::make_empty_ary();
    }
    auto* raw = static_cast<abi::byte_t*>(edk::host::alloc(header_size + total * sizeof(char*)));
    if (!raw) {
        return edk::make_empty_ary();
    }
    const std::int32_t dims = 2;
    std::memcpy(raw, &dims, sizeof(dims));
    std::memcpy(raw + sizeof(std::int32_t), &rows, sizeof(rows));
    std::memcpy(raw + 2u * sizeof(std::int32_t), &cols, sizeof(cols));

    for (std::size_t i = 0; i < total; ++i) {
        char* s = edk::host::clone_text(cells[i]);
        if (!s) {
            for (std::size_t j = 0; j < i; ++j) {
                char* prev = nullptr;
                std::memcpy(&prev, raw + header_size + j * sizeof(char*), sizeof(char*));
                edk::host::free(prev);
            }
            edk::host::free(raw);
            return edk::make_empty_ary();
        }
        std::memcpy(raw + header_size + i * sizeof(char*), &s, sizeof(char*));
    }
    return raw;
}

// ============================================================================
// 4. Field Selector, Statement Column Read & Parameter Bind Helpers
// ============================================================================

struct FieldSelector {
    bool             is_name = false;
    std::string_view name{};
    std::int32_t     index1 = -1; // 1-based field/column position
};

// Matches original `sqlite3__DoFieldNameIndex`:
// Accepts non-empty sdt_text OR numeric (byte/short/int/int64/float/double) >= 1.
[[nodiscard]] inline std::optional<FieldSelector> parse_field_selector(
    const abi::mdata_inf& arg) noexcept {
    const abi::data_type_t base = arg.m_dtDataType & ~abi::dt_is_var;
    const bool is_var = (arg.m_dtDataType & abi::dt_is_var) != 0u;

    if (base == abi::sdt_text) {
        const char* p = is_var ? (arg.m_ppText ? *arg.m_ppText : nullptr) : arg.m_pText;
        if (!p || *p == '\0') {
            return std::nullopt;
        }
        return FieldSelector{true, std::string_view(p), -1};
    }

    std::int32_t idx1 = -1;
    switch (base) {
    case abi::sdt_byte:
        idx1 = static_cast<std::int32_t>(is_var ? (arg.m_pByte ? *arg.m_pByte : 0u) : arg.m_byte);
        break;
    case abi::sdt_short:
        idx1 = static_cast<std::int32_t>(is_var ? (arg.m_pShort ? *arg.m_pShort : 0) : arg.m_short);
        break;
    case abi::sdt_int:
        idx1 = is_var ? (arg.m_pInt ? *arg.m_pInt : 0) : arg.m_int;
        break;
    case abi::sdt_int64:
        idx1 = static_cast<std::int32_t>(is_var ? (arg.m_pInt64 ? *arg.m_pInt64 : 0) : arg.m_int64);
        break;
    case abi::sdt_float:
        idx1 = static_cast<std::int32_t>(is_var ? (arg.m_pFloat ? *arg.m_pFloat : 0.0f) : arg.m_float);
        break;
    case abi::sdt_double:
        idx1 = static_cast<std::int32_t>(is_var ? (arg.m_pDouble ? *arg.m_pDouble : 0.0) : arg.m_double);
        break;
    default:
        return std::nullopt;
    }

    if (idx1 < 1) {
        return std::nullopt;
    }
    return FieldSelector{false, {}, idx1};
}

// Case-insensitive UTF-8 column lookup on a prepared statement (0-based or -1).
[[nodiscard]] inline std::int32_t find_stmt_column_index(
    edk_sqlite3_stmt* stmt, std::string_view host_name) {
    if (!stmt || host_name.empty()) {
        return -1;
    }
    const std::string target_utf8 = host_to_utf8(host_name);
    if (target_utf8.empty()) {
        return -1;
    }
    const int count = api().column_count(stmt);
    for (int i = 0; i < count; ++i) {
        const char* col_name = api().column_name(stmt, i);
        if (col_name && ascii_iequals(col_name, target_utf8)) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

// Matches original `sqlite3__GetStmtFieldValue` with safe exact-width writes.
// When `is_var == true`, writes through target's `m_p*` / `m_pp*` pointers (freeing previous text/bin).
// When `is_var == false`, writes directly into `target` (return value MDATA_INF; caller sets `target->m_dtDataType`).
[[nodiscard]] inline bool read_stmt_column(
    edk_sqlite3_stmt* stmt, std::int32_t col0, abi::mdata_inf* target, bool is_var) noexcept {
    if (!stmt || !target || col0 < 0 || col0 >= api().column_count(stmt)) {
        return false;
    }
    const abi::data_type_t base = target->m_dtDataType & ~abi::dt_is_var;
    try {
        switch (base) {
        case abi::sdt_text: {
            const unsigned char* raw = api().column_text(stmt, col0);
            const std::string text = raw ? utf8_to_host(reinterpret_cast<const char*>(raw)) : std::string{};
            char* cloned = edk::host::clone_text(text);
            if (is_var) {
                if (!target->m_ppText) {
                    edk::host::free(cloned);
                    return false;
                }
                edk::host::free(*target->m_ppText);
                *target->m_ppText = cloned;
            } else {
                edk::host::free(target->m_pText);
                target->m_pText = cloned;
            }
            return true;
        }
        case abi::sdt_bin: {
            const void* blob = api().column_blob(stmt, col0);
            const int nbytes = api().column_bytes(stmt, col0);
            const std::span<const std::uint8_t> sp = (blob && nbytes > 0)
                ? std::span<const std::uint8_t>(static_cast<const std::uint8_t*>(blob), static_cast<std::size_t>(nbytes))
                : std::span<const std::uint8_t>{};
            abi::byte_t* cloned = edk::host::clone_bin(sp);
            if (is_var) {
                if (!target->m_ppBin) {
                    edk::host::free(cloned);
                    return false;
                }
                edk::host::free(*target->m_ppBin);
                *target->m_ppBin = cloned;
            } else {
                edk::host::free(target->m_pBin);
                target->m_pBin = cloned;
            }
            return true;
        }
        case abi::sdt_byte: {
            const auto v = static_cast<std::uint8_t>(api().column_int(stmt, col0));
            if (is_var) {
                if (!target->m_pByte) return false;
                *target->m_pByte = v;
            } else {
                target->m_int = 0;
                target->m_byte = v;
            }
            return true;
        }
        case abi::sdt_short: {
            const auto v = static_cast<std::int16_t>(api().column_int(stmt, col0));
            if (is_var) {
                if (!target->m_pShort) return false;
                *target->m_pShort = v;
            } else {
                target->m_int = 0;
                target->m_short = v;
            }
            return true;
        }
        case abi::sdt_int: {
            const std::int32_t v = api().column_int(stmt, col0);
            if (is_var) {
                if (!target->m_pInt) return false;
                *target->m_pInt = v;
            } else {
                target->m_int = v;
            }
            return true;
        }
        case abi::sdt_bool: {
            const abi::bool_t v = (api().column_int(stmt, col0) != 0) ? 1 : 0;
            if (is_var) {
                if (!target->m_pBool) return false;
                *target->m_pBool = v;
            } else {
                target->m_bool = v;
            }
            return true;
        }
        case abi::sdt_int64: {
            const std::int64_t v = api().column_int64(stmt, col0);
            if (is_var) {
                if (!target->m_pInt64) return false;
                *target->m_pInt64 = v;
            } else {
                target->m_int64 = v;
            }
            return true;
        }
        case abi::sdt_float: {
            const auto v = static_cast<float>(api().column_double(stmt, col0));
            if (is_var) {
                if (!target->m_pFloat) return false;
                *target->m_pFloat = v;
            } else {
                target->m_float = v;
            }
            return true;
        }
        case abi::sdt_double:
        case abi::sdt_date_time: {
            const double v = api().column_double(stmt, col0);
            if (is_var) {
                if (!target->m_pDouble) return false;
                *target->m_pDouble = v;
            } else {
                target->m_double = v;
            }
            return true;
        }
        default:
            return false;
        }
    } catch (...) {
        return false;
    }
}

// Binds an Easy Language MDATA_INF value to 1-based SQLite parameter index `idx1`.
[[nodiscard]] inline bool bind_stmt_param(
    edk_sqlite3_stmt* stmt, std::int32_t idx1, const abi::mdata_inf& val) noexcept {
    if (!stmt || idx1 <= 0) {
        return false;
    }
    const abi::data_type_t base = val.m_dtDataType & ~abi::dt_is_var;
    const bool is_var = (val.m_dtDataType & abi::dt_is_var) != 0u;
    try {
        int rc = EDK_SQLITE_ERROR;
        switch (base) {
        case abi::sdt_null:
            rc = api().bind_null(stmt, idx1);
            break;
        case abi::sdt_bool: {
            const abi::bool_t b = is_var ? (val.m_pBool ? *val.m_pBool : 0) : val.m_bool;
            rc = api().bind_int(stmt, idx1, b != 0 ? 1 : 0);
            break;
        }
        case abi::sdt_byte: {
            const auto v = is_var ? (val.m_pByte ? *val.m_pByte : std::uint8_t{0}) : val.m_byte;
            rc = api().bind_int(stmt, idx1, static_cast<int>(v));
            break;
        }
        case abi::sdt_short: {
            const auto v = is_var ? (val.m_pShort ? *val.m_pShort : std::int16_t{0}) : val.m_short;
            rc = api().bind_int(stmt, idx1, static_cast<int>(v));
            break;
        }
        case abi::sdt_int: {
            const auto v = is_var ? (val.m_pInt ? *val.m_pInt : 0) : val.m_int;
            rc = api().bind_int(stmt, idx1, static_cast<int>(v));
            break;
        }
        case abi::sdt_int64: {
            const auto v = is_var ? (val.m_pInt64 ? *val.m_pInt64 : 0) : val.m_int64;
            rc = api().bind_int64(stmt, idx1, v);
            break;
        }
        case abi::sdt_float: {
            const float v = is_var ? (val.m_pFloat ? *val.m_pFloat : 0.0f) : val.m_float;
            rc = api().bind_double(stmt, idx1, static_cast<double>(v));
            break;
        }
        case abi::sdt_double:
        case abi::sdt_date_time: {
            const double v = is_var ? (val.m_pDouble ? *val.m_pDouble : 0.0) : val.m_double;
            rc = api().bind_double(stmt, idx1, v);
            break;
        }
        case abi::sdt_text: {
            const char* p = is_var ? (val.m_ppText ? *val.m_ppText : nullptr) : val.m_pText;
            if (!p) {
                return false;
            }
            const std::string utf8 = host_to_utf8(p);
            rc = api().bind_text_copy(stmt, idx1, utf8.data(), static_cast<int>(utf8.size()));
            break;
        }
        case abi::sdt_bin: {
            const abi::byte_t* raw = is_var ? (val.m_ppBin ? *val.m_ppBin : nullptr) : val.m_pBin;
            if (!raw) {
                return false;
            }
            const edk::bytes_view sp = edk::bin_to_span(raw);
            rc = api().bind_blob_copy(stmt, idx1, sp.data(), static_cast<int>(sp.size()));
            break;
        }
        default:
            return false;
        }
        return rc == EDK_SQLITE_OK;
    } catch (...) {
        return false;
    }
}

// Shared implementation for `Database.GetTableContent` (cmd 52) & `Table.GetContent` (cmd 151).
// Matches original `_db_GetTableContent`: if `table_or_sql_host` contains ' ' or ';', treats it
// as raw SQL; otherwise executes `SELECT * FROM <name> ORDER BY _ROWID_ `.
[[nodiscard]] inline void* query_table_content_ary(
    edk_sqlite3* db_raw, std::string_view table_or_sql_host, bool include_header) noexcept {
    if (!db_raw || table_or_sql_host.empty()) {
        return edk::make_empty_ary();
    }
    try {
        const bool is_raw_sql =
            (table_or_sql_host.find(' ') != std::string_view::npos) ||
            (table_or_sql_host.find(';') != std::string_view::npos);

        std::string sql_utf8;
        if (is_raw_sql) {
            sql_utf8 = host_to_utf8(table_or_sql_host);
        } else {
            sql_utf8 = "SELECT * FROM ";
            sql_utf8.append(host_to_utf8(table_or_sql_host));
            sql_utf8.append(" ORDER BY _ROWID_ ");
        }
        if (sql_utf8.empty()) {
            return edk::make_empty_ary();
        }

        char** table_data = nullptr;
        int nrow = 0;
        int ncol = 0;
        const int rc = api().get_table(db_raw, sql_utf8.c_str(), &table_data, &nrow, &ncol, nullptr);
        struct TableGuard {
            char** ptr = nullptr;
            ~TableGuard() noexcept {
                if (ptr) api().free_table(ptr);
            }
        } guard{table_data};

        if (rc != EDK_SQLITE_OK || !table_data || nrow <= 0 || ncol <= 0) {
            return edk::make_empty_ary();
        }

        const std::int32_t out_rows = include_header ? (nrow + 1) : nrow;
        const std::size_t start_idx = include_header ? 0u : static_cast<std::size_t>(ncol);
        const std::size_t total = static_cast<std::size_t>(out_rows) * static_cast<std::size_t>(ncol);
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

// ============================================================================
// 5. Core Domain Types (FieldInfo, DbShared, Database, Table, Dataset)
// ============================================================================

// ABI struct matching type 9 `SqliteFieldInfo` (名称, 类型, 最大文本长度).
struct FieldInfo {
    char*        name            = nullptr;
    std::int32_t data_type       = 0;
    std::int32_t max_text_length = 0;
};

static_assert(std::is_trivially_copyable_v<FieldInfo>, "FieldInfo must be trivially copyable");

// Shared owner of an open SQLite database connection.
// Held by Database, Table, and Dataset via std::shared_ptr so closing/destroying
// a Database while a Table or Dataset is still alive never causes UAF.
struct DbShared {
    edk_sqlite3* raw = nullptr;

    explicit DbShared(edk_sqlite3* handle = nullptr) noexcept : raw(handle) {}
    DbShared(const DbShared&)            = delete;
    DbShared& operator=(const DbShared&) = delete;

    ~DbShared() noexcept {
        if (raw) {
            (void)api().close_v2(raw);
            raw = nullptr;
        }
    }
};

struct Database {
    std::shared_ptr<DbShared> shared;

    [[nodiscard]] bool is_open() const noexcept {
        return shared && shared->raw != nullptr;
    }

    [[nodiscard]] edk_sqlite3* raw() const noexcept {
        return shared ? shared->raw : nullptr;
    }

    bool close() noexcept {
        if (!shared || !shared->raw) {
            shared.reset();
            return true;
        }
        const int rc = api().close(shared->raw);
        if (rc == EDK_SQLITE_BUSY) {
            // Keep `shared->raw` alive for any open Dataset/Table holding `shared`;
            // detach this Database so `IsOpen()` becomes false (exact original parity),
            // and `~DbShared()` will call `close_v2` once the last Dataset closes.
            shared.reset();
            return false;
        }
        shared->raw = nullptr;
        shared.reset();
        return true;
    }

    bool open(std::optional<std::string_view> path_host, bool allow_create) {
        (void)close();

        const bool is_memory =
            !path_host.has_value() ||
            path_host->empty() ||
            ascii_iequals(*path_host, ":memory:");

        edk_sqlite3* handle = nullptr;
        int rc = EDK_SQLITE_ERROR;

        if (is_memory) {
            if (!allow_create) {
                return false;
            }
            rc = api().open(":memory:", &handle);
        } else {
            if (!allow_create) {
#ifdef _WIN32
                const std::wstring wpath = edk::os::to_wide(*path_host);
                if (wpath.empty()) {
                    return false;
                }
                const DWORD attrs = ::GetFileAttributesW(wpath.c_str());
                if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0u) {
                    return false;
                }
                HANDLE fh = ::CreateFileW(
                    wpath.c_str(), GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (fh == INVALID_HANDLE_VALUE) {
                    return false;
                }
                ::CloseHandle(fh);
#else
                std::FILE* fp = std::fopen(std::string(*path_host).c_str(), "rb");
                if (!fp) {
                    return false;
                }
                std::fclose(fp);
#endif
            }
            const std::string utf8_path = host_to_utf8(*path_host);
            if (utf8_path.empty()) {
                return false;
            }
            rc = api().open(utf8_path.c_str(), &handle);
        }

        if (rc != EDK_SQLITE_OK || !handle) {
            if (handle) {
                (void)api().close_v2(handle);
            }
            return false;
        }
        shared = std::make_shared<DbShared>(handle);
        return true;
    }

    bool exec_sql(std::string_view sql_host) {
        edk_sqlite3* h = raw();
        if (!h || sql_host.empty()) {
            return false;
        }
        const std::string utf8 = host_to_utf8(sql_host);
        if (utf8.empty()) {
            return false;
        }
        return api().exec(h, utf8.c_str(), nullptr, nullptr, nullptr) == EDK_SQLITE_OK;
    }

    bool set_busy_timeout_sec(std::int32_t seconds) noexcept {
        edk_sqlite3* h = raw();
        if (!h) {
            return false;
        }
        const std::int64_t ms64 = static_cast<std::int64_t>(seconds) * 1000;
        const int ms = static_cast<int>(std::clamp<std::int64_t>(
            ms64, (std::numeric_limits<int>::min)(), (std::numeric_limits<int>::max)()));
        return api().busy_timeout(h, ms) == EDK_SQLITE_OK;
    }

    [[nodiscard]] std::int32_t errcode() const noexcept {
        edk_sqlite3* h = raw();
        return h ? static_cast<std::int32_t>(api().errcode(h)) : 0;
    }

    [[nodiscard]] std::string errmsg_host() const {
        edk_sqlite3* h = raw();
        if (!h) {
            return {};
        }
        const char* msg = api().errmsg(h);
        if (!msg || ascii_iequals(msg, "not an error")) {
            return {};
        }
        return utf8_to_host(msg);
    }

    [[nodiscard]] std::int64_t last_insert_rowid() const noexcept {
        edk_sqlite3* h = raw();
        return h ? api().last_insert_rowid(h) : 0;
    }

    bool perform_transaction(std::string_view verb, std::optional<std::string_view> name_host) {
        if (!is_open()) {
            return false;
        }
        std::string sql(verb);
        sql.append(" TRANSACTION ");
        if (name_host.has_value() && !name_host->empty()) {
            sql.append(*name_host);
        }
        return exec_sql(sql);
    }

    [[nodiscard]] bool is_table_exist(std::string_view name_host) {
        edk_sqlite3* h = raw();
        if (!h || name_host.empty()) {
            return false;
        }
        const std::string name_utf8 = host_to_utf8(name_host);
        if (name_utf8.empty()) {
            return false;
        }
        static constexpr const char* kSql =
            "SELECT name FROM sqlite_master WHERE name = ?1 COLLATE NOCASE AND type IN ('table','view') "
            "UNION ALL "
            "SELECT name FROM sqlite_temp_master WHERE name = ?1 COLLATE NOCASE AND type IN ('table','view')";
        edk_sqlite3_stmt* stmt = nullptr;
        if (api().prepare_v2(h, kSql, -1, &stmt, nullptr) != EDK_SQLITE_OK || !stmt) {
            return false;
        }
        const int brc = api().bind_text_copy(stmt, 1, name_utf8.data(), static_cast<int>(name_utf8.size()));
        const bool found = (brc == EDK_SQLITE_OK) && (api().step(stmt) == EDK_SQLITE_ROW);
        (void)api().finalize(stmt);
        return found;
    }

    [[nodiscard]] std::vector<std::string> get_tables(
        bool include_tables, bool include_views, bool include_temp) {
        std::vector<std::string> out;
        edk_sqlite3* h = raw();
        if (!h || (!include_tables && !include_views)) {
            return out;
        }
        std::string_view type_filter;
        if (include_tables && include_views) {
            type_filter = "type IN ('table','view')";
        } else if (include_tables) {
            type_filter = "type IN ('table')";
        } else {
            type_filter = "type IN ('view')";
        }

        std::string sql = "SELECT name FROM sqlite_master WHERE ";
        sql.append(type_filter);
        if (include_temp) {
            sql.append(" UNION ALL SELECT name FROM sqlite_temp_master WHERE ");
            sql.append(type_filter);
        }
        sql.append(" ORDER BY name");

        edk_sqlite3_stmt* stmt = nullptr;
        if (api().prepare_v2(h, sql.c_str(), -1, &stmt, nullptr) != EDK_SQLITE_OK || !stmt) {
            return out;
        }
        while (api().step(stmt) == EDK_SQLITE_ROW) {
            const unsigned char* nm = api().column_text(stmt, 0);
            out.push_back(nm ? utf8_to_host(reinterpret_cast<const char*>(nm)) : std::string{});
        }
        (void)api().finalize(stmt);
        return out;
    }

    [[nodiscard]] std::string get_table_sql(std::string_view name_host) {
        edk_sqlite3* h = raw();
        if (!h || name_host.empty()) {
            return {};
        }
        const std::string name_utf8 = host_to_utf8(name_host);
        if (name_utf8.empty()) {
            return {};
        }
        static constexpr const char* kSql =
            "SELECT sql FROM sqlite_master WHERE name=?1 AND type IN ('table','view') "
            "UNION ALL "
            "SELECT sql FROM sqlite_temp_master WHERE name=?1 AND type IN ('table','view')";
        edk_sqlite3_stmt* stmt = nullptr;
        if (api().prepare_v2(h, kSql, -1, &stmt, nullptr) != EDK_SQLITE_OK || !stmt) {
            return {};
        }
        std::string res;
        if (api().bind_text_copy(stmt, 1, name_utf8.data(), static_cast<int>(name_utf8.size())) == EDK_SQLITE_OK &&
            api().step(stmt) == EDK_SQLITE_ROW) {
            const unsigned char* s = api().column_text(stmt, 0);
            if (s) {
                res = utf8_to_host(reinterpret_cast<const char*>(s));
            }
        }
        (void)api().finalize(stmt);
        return res;
    }

    [[nodiscard]] bool get_field_value(
        std::string_view table_host,
        const abi::mdata_inf& field_arg,
        std::optional<std::string_view> where_host,
        abi::mdata_inf* out_var) {
        edk_sqlite3* h = raw();
        if (!h || table_host.empty() || !out_var) {
            return false;
        }
        const auto sel = parse_field_selector(field_arg);
        if (!sel.has_value()) {
            return false;
        }

        std::string sql = "select * from ";
        sql.append(table_host);
        if (where_host.has_value() && !where_host->empty()) {
            sql.append(" where ");
            sql.append(*where_host);
        }
        const std::string sql_utf8 = host_to_utf8(sql);
        if (sql_utf8.empty()) {
            return false;
        }

        edk_sqlite3_stmt* stmt = nullptr;
        if (api().prepare_v2(h, sql_utf8.c_str(), -1, &stmt, nullptr) != EDK_SQLITE_OK || !stmt) {
            return false;
        }
        if (api().step(stmt) != EDK_SQLITE_ROW) {
            (void)api().finalize(stmt);
            return false;
        }
        const std::int32_t col0 = sel->is_name
            ? find_stmt_column_index(stmt, sel->name)
            : (sel->index1 - 1);
        const bool ok = read_stmt_column(stmt, col0, out_var, true);
        const int fin_rc = api().finalize(stmt);
        return ok && (fin_rc == EDK_SQLITE_OK);
    }

    [[nodiscard]] static std::string format_field_def(const FieldInfo& fi) {
        if (!fi.name || *fi.name == '\0') {
            return {};
        }
        std::string type_str;
        switch (fi.data_type) {
        case -1:
            type_str = "INTEGER PRIMARY KEY";
            break;
        case 0:
            break;
        case 1:
        case 2:
        case 3:
        case 4:
        case 7:
            type_str = "INTEGER";
            break;
        case 5:
        case 6:
            type_str = "NUMERIC";
            break;
        case 8:
        case 10:
        case 12:
            if (fi.max_text_length > 0) {
                type_str = "TEXT(" + std::to_string(fi.max_text_length) + ")";
            } else {
                type_str = "TEXT";
            }
            break;
        case 11:
            type_str = "BLOB";
            break;
        default:
            type_str = "NONE";
            break;
        }
        std::string out(fi.name);
        if (!type_str.empty()) {
            out.push_back(' ');
            out.append(type_str);
        }
        return out;
    }

    [[nodiscard]] bool create_table(std::string_view table_host, const abi::mdata_inf& fields_arg) {
        if (!is_open() || table_host.empty()) {
            return false;
        }
        std::string cols_sql;
        const bool is_ary = (fields_arg.m_dtDataType & abi::dt_is_ary) != 0u;
        if (is_ary) {
            const void* raw_ary = fields_arg.m_pAryData;
            if (!raw_ary) {
                return false;
            }
            const auto* hdr = static_cast<const std::int32_t*>(raw_ary);
            const std::int32_t dims = hdr[0];
            if (dims <= 0 || dims > 16) {
                return false;
            }
            std::size_t count = 1;
            for (std::int32_t d = 0; d < dims; ++d) {
                if (hdr[1 + d] <= 0) {
                    return false;
                }
                const auto dim_len = static_cast<std::size_t>(hdr[1 + d]);
                if (dim_len > (std::numeric_limits<std::size_t>::max)() / count) {
                    return false;
                }
                count *= dim_len;
            }
            const auto* elem_bytes = reinterpret_cast<const abi::byte_t*>(hdr + 1 + dims);
            for (std::size_t i = 0; i < count; ++i) {
                const FieldInfo* fi = nullptr;
                std::memcpy(&fi, elem_bytes + i * sizeof(FieldInfo*), sizeof(FieldInfo*));
                if (!fi || !fi->name) {
                    continue;
                }
                const std::string def = format_field_def(*fi);
                if (!def.empty()) {
                    if (!cols_sql.empty()) {
                        cols_sql.append(", ");
                    }
                    cols_sql.append(def);
                }
            }
        } else {
            const FieldInfo* fi = edk::get_compound_param<FieldInfo>(fields_arg);
            if (!fi || !fi->name) {
                return false;
            }
            cols_sql = format_field_def(*fi);
        }

        if (cols_sql.empty()) {
            return false;
        }
        std::string sql = "CREATE TABLE ";
        sql.append(table_host);
        sql.append(" (");
        sql.append(cols_sql);
        sql.push_back(')');
        return exec_sql(sql);
    }

    bool drop_table(std::string_view table_host) {
        if (!is_open() || table_host.empty()) {
            return false;
        }
        std::string sql = "DROP TABLE ";
        sql.append(table_host);
        return exec_sql(sql);
    }

    bool clear_table(std::string_view table_host) {
        if (!is_open() || table_host.empty()) {
            return false;
        }
        std::string sql = "DELETE FROM ";
        sql.append(table_host);
        return exec_sql(sql);
    }

    bool shrink_db() {
        return is_open() && exec_sql("VACUUM");
    }
};

struct Table {
    enum class Mode : std::int32_t {
        Closed = 0,
        Browse = 1,
        Insert = 2,
        Edit   = 3,
    };

    using PendingValue = std::variant<
        std::monostate,
        std::int32_t,
        std::int64_t,
        double,
        std::string,
        std::vector<std::uint8_t>>;

    std::shared_ptr<DbShared>  db;
    std::string                table_name_utf8;
    std::int32_t               record_no = 0; // 1-based (0=BOF, >count=EOF)
    Mode                       mode      = Mode::Closed;
    std::vector<std::string>   field_names_utf8;
    std::vector<std::int64_t>  rowids;
    std::vector<PendingValue>  bind_values;

    ~Table() noexcept {
        close();
    }

    [[nodiscard]] bool is_open() const noexcept {
        return mode != Mode::Closed && db && db->raw != nullptr;
    }

    [[nodiscard]] edk_sqlite3* db_raw() const noexcept {
        return db ? db->raw : nullptr;
    }

    void close() noexcept {
        db.reset();
        table_name_utf8.clear();
        record_no = 0;
        mode = Mode::Closed;
        field_names_utf8.clear();
        rowids.clear();
        bind_values.clear();
    }
};

struct Dataset {
    std::shared_ptr<DbShared> db;
    edk_sqlite3_stmt*         stmt         = nullptr;
    std::int32_t              record_count = 0;
    bool                      bof          = true;
    bool                      eof          = true;
    bool                      is_open      = false;
    bool                      has_row      = false;

    ~Dataset() noexcept {
        close();
    }

    [[nodiscard]] bool is_valid() const noexcept {
        return db && db->raw != nullptr && stmt != nullptr;
    }

    bool close() noexcept {
        if (stmt) {
            (void)api().finalize(stmt);
            stmt = nullptr;
        }
        db.reset();
        record_count = 0;
        bof = true;
        eof = true;
        is_open = false;
        has_row = false;
        return true;
    }

    bool prepare(std::shared_ptr<DbShared> db_shared, std::string_view sql_host) {
        if (!db_shared || !db_shared->raw || sql_host.empty()) {
            return false;
        }
        const std::string sql_utf8 = host_to_utf8(sql_host);
        if (sql_utf8.empty()) {
            return false;
        }
        edk_sqlite3_stmt* new_stmt = nullptr;
        const int rc = api().prepare_v2(
            db_shared->raw, sql_utf8.c_str(), static_cast<int>(sql_utf8.size()), &new_stmt, nullptr);
        (void)close();
        if (rc != EDK_SQLITE_OK || !new_stmt) {
            if (new_stmt) {
                (void)api().finalize(new_stmt);
            }
            return false;
        }
        db = std::move(db_shared);
        stmt = new_stmt;
        has_row = false;
        return true;
    }
};

// ============================================================================
// 6. ObjectBox Lifecycle Helpers (Slot 0 of 10-Element Compound Buffer)
// ============================================================================

template <typename T>
struct ObjectBox {
    std::shared_ptr<T> ptr;
};

[[nodiscard]] inline void* get_raw_compound_ptr(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx = 0) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return nullptr;
    }
    auto& slot = args[idx];
    if ((slot.m_dtDataType & abi::dt_is_var) != 0u) {
        return (slot.m_ppCompoundData && *slot.m_ppCompoundData) ? *slot.m_ppCompoundData : nullptr;
    }
    return slot.m_pCompoundData;
}

template <typename T>
[[nodiscard]] inline ObjectBox<T>* read_box_ptr(void* compound) noexcept {
    if (!compound) {
        return nullptr;
    }
    std::uintptr_t raw = 0;
    std::memcpy(&raw, compound, sizeof(raw));
    return reinterpret_cast<ObjectBox<T>*>(raw);
}

template <typename T>
inline void write_box_ptr(void* compound, ObjectBox<T>* box) noexcept {
    if (!compound) {
        return;
    }
    const auto raw = reinterpret_cast<std::uintptr_t>(box);
    std::memcpy(compound, &raw, sizeof(raw));
}

template <typename T>
inline void box_construct(abi::mdata_inf* args, std::int32_t argc) noexcept {
    void* compound = get_raw_compound_ptr(args, argc, 0);
    if (!compound) {
        return;
    }
    std::memset(compound, 0, kObjectStorageBytes);
    try {
        auto* box = new ObjectBox<T>{std::make_shared<T>()};
        write_box_ptr<T>(compound, box);
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in sqlite3 constructor");
    }
}

template <typename T>
inline void box_copy(abi::mdata_inf* args, std::int32_t argc) noexcept {
    void* dst = get_raw_compound_ptr(args, argc, 0);
    void* src = get_raw_compound_ptr(args, argc, 1);
    if (!dst || dst == src) {
        return;
    }
    std::memset(dst, 0, kObjectStorageBytes);
    try {
        auto* src_box = read_box_ptr<T>(src);
        auto shared = (src_box && src_box->ptr) ? src_box->ptr : std::make_shared<T>();
        auto* dst_box = new ObjectBox<T>{std::move(shared)};
        write_box_ptr<T>(dst, dst_box);
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in sqlite3 copy constructor");
    }
}

template <typename T>
inline void box_destruct(abi::mdata_inf* args, std::int32_t argc) noexcept {
    void* compound = get_raw_compound_ptr(args, argc, 0);
    if (!compound) {
        return;
    }
    auto* box = read_box_ptr<T>(compound);
    delete box;
    std::memset(compound, 0, kObjectStorageBytes);
}

template <typename T>
[[nodiscard]] inline std::shared_ptr<T> box_get(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx = 0) noexcept {
    void* compound = get_raw_compound_ptr(args, argc, idx);
    auto* box = read_box_ptr<T>(compound);
    return box ? box->ptr : std::shared_ptr<T>{};
}

template <typename T>
[[nodiscard]] inline std::shared_ptr<T> box_ensure(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx = 0) noexcept {
    void* compound = get_raw_compound_ptr(args, argc, idx);
    if (!compound) {
        return {};
    }
    auto* box = read_box_ptr<T>(compound);
    if (box && box->ptr) {
        return box->ptr;
    }
    try {
        auto obj = std::make_shared<T>();
        if (box) {
            box->ptr = obj;
        } else {
            std::memset(compound, 0, kObjectStorageBytes);
            write_box_ptr<T>(compound, new ObjectBox<T>{obj});
        }
        return obj;
    } catch (...) {
        return {};
    }
}

template <typename T>
inline bool set_box_result(abi::mdata_inf* result, std::shared_ptr<T> obj) noexcept {
    if (!result) {
        return false;
    }
    *result = {};
    void* raw = edk::host::alloc(kObjectStorageBytes);
    if (!raw) {
        return false;
    }
    std::memset(raw, 0, kObjectStorageBytes);
    try {
        if (!obj) {
            obj = std::make_shared<T>();
        }
        write_box_ptr<T>(raw, new ObjectBox<T>{std::move(obj)});
        result->m_pCompoundData = raw;
        return true;
    } catch (...) {
        edk::host::free(raw);
        return false;
    }
}

} // namespace edk_lib::sqlite3_lib
