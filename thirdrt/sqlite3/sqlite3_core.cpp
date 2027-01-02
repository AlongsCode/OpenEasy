#include "library.hpp"

#include <cstring>
#include <limits>

namespace edk_lib::sqlite3_lib {

namespace {

[[nodiscard]] constexpr unsigned char ascii_toupper(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') ? static_cast<unsigned char>(c - ('a' - 'A')) : c;
}

} // namespace

const edk_sqlite3_api& api() noexcept {
    return *::edk_lib_sqlite3_get_api();
}

std::string host_to_utf8(std::string_view sv) {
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

std::string utf8_to_host(std::string_view sv) {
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

bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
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

void set_bool_result(abi::mdata_inf* result, bool value) noexcept {
    if (result) {
        *result = {};
        result->m_bool = value ? 1 : 0;
    }
}

void set_int_result(abi::mdata_inf* result, std::int32_t value) noexcept {
    if (result) {
        *result = {};
        result->m_int = value;
    }
}

void set_int64_result(abi::mdata_inf* result, std::int64_t value) noexcept {
    if (result) {
        *result = {};
        result->m_int64 = value;
    }
}

void set_text_result(abi::mdata_inf* result, std::string_view sv) noexcept {
    if (result) {
        *result = {};
        result->m_pText = edk::host::clone_text(sv);
    }
}

void set_bin_result(abi::mdata_inf* result, std::span<const std::uint8_t> data) noexcept {
    if (result) {
        *result = {};
        result->m_pBin = edk::host::clone_bin(data);
    }
}

void init_typed_result_default(abi::mdata_inf* result, abi::data_type_t ret_type) noexcept {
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

std::optional<std::string_view> get_text_arg(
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

bool get_bool_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool default_val) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    if ((args[idx].m_dtDataType & abi::dt_is_var) != 0u) {
        return (args[idx].m_pBool != nullptr) ? (*args[idx].m_pBool != 0) : default_val;
    }
    return args[idx].m_bool != 0;
}

std::int32_t get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t default_val) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    if ((args[idx].m_dtDataType & abi::dt_is_var) != 0u) {
        return (args[idx].m_pInt != nullptr) ? *args[idx].m_pInt : default_val;
    }
    return args[idx].m_int;
}

void write_opt_bool_out(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool value) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return;
    }
    if ((args[idx].m_dtDataType & ~abi::dt_is_var) == abi::sdt_bool && args[idx].m_pBool) {
        *args[idx].m_pBool = value ? 1 : 0;
    }
}

void* make_text_2d_ary(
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

std::optional<FieldSelector> parse_field_selector(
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

std::int32_t find_stmt_column_index(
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

bool read_stmt_column(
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

bool bind_stmt_param(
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

void* query_table_content_ary(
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

void* get_raw_compound_ptr(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return nullptr;
    }
    auto& slot = args[idx];
    if ((slot.m_dtDataType & abi::dt_is_var) != 0u) {
        return (slot.m_ppCompoundData && *slot.m_ppCompoundData) ? *slot.m_ppCompoundData : nullptr;
    }
    return slot.m_pCompoundData;
}

} // namespace edk_lib::sqlite3_lib
