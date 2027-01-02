#include "library.hpp"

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
#include <cstdio>
#include <cstring>
#include <exception>
#include <limits>
#include <utility>

namespace edk_lib::sqlite3_lib {

namespace {

template <typename T>
[[nodiscard]] ObjectBox<T>* read_box_ptr(void* compound) noexcept {
    if (!compound) {
        return nullptr;
    }
    std::uintptr_t raw = 0;
    std::memcpy(&raw, compound, sizeof(raw));
    return reinterpret_cast<ObjectBox<T>*>(raw);
}

template <typename T>
void write_box_ptr(void* compound, ObjectBox<T>* box) noexcept {
    if (!compound) {
        return;
    }
    const auto raw = reinterpret_cast<std::uintptr_t>(box);
    std::memcpy(compound, &raw, sizeof(raw));
}

} // namespace

DbShared::DbShared(edk_sqlite3* handle) noexcept : raw(handle) {}

DbShared::~DbShared() noexcept {
    if (raw) {
        (void)api().close_v2(raw);
        raw = nullptr;
    }
}

bool Database::is_open() const noexcept {
    return shared && shared->raw != nullptr;
}

edk_sqlite3* Database::raw() const noexcept {
    return shared ? shared->raw : nullptr;
}

bool Database::close() noexcept {
    if (!shared || !shared->raw) {
        shared.reset();
        return true;
    }
    const int rc = api().close(shared->raw);
    if (rc == EDK_SQLITE_BUSY) {
        // 仍有活跃 Dataset/Table 持有 shared，仅断开当前 Database，待最后一个引用释放时由 ~DbShared() 调用 close_v2。
        shared.reset();
        return false;
    }
    shared->raw = nullptr;
    shared.reset();
    return true;
}

bool Database::open(std::optional<std::string_view> path_host, bool allow_create) {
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

bool Database::exec_sql(std::string_view sql_host) {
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

bool Database::set_busy_timeout_sec(std::int32_t seconds) noexcept {
    edk_sqlite3* h = raw();
    if (!h) {
        return false;
    }
    const std::int64_t ms64 = static_cast<std::int64_t>(seconds) * 1000;
    const int ms = static_cast<int>(std::clamp<std::int64_t>(
        ms64, (std::numeric_limits<int>::min)(), (std::numeric_limits<int>::max)()));
    return api().busy_timeout(h, ms) == EDK_SQLITE_OK;
}

std::int32_t Database::errcode() const noexcept {
    edk_sqlite3* h = raw();
    return h ? static_cast<std::int32_t>(api().errcode(h)) : 0;
}

std::string Database::errmsg_host() const {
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

std::int64_t Database::last_insert_rowid() const noexcept {
    edk_sqlite3* h = raw();
    return h ? api().last_insert_rowid(h) : 0;
}

bool Database::perform_transaction(std::string_view verb, std::optional<std::string_view> name_host) {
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

bool Database::is_table_exist(std::string_view name_host) {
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

std::vector<std::string> Database::get_tables(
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

std::string Database::get_table_sql(std::string_view name_host) {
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

bool Database::get_field_value(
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

std::string Database::format_field_def(const FieldInfo& fi) {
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

bool Database::create_table(std::string_view table_host, const abi::mdata_inf& fields_arg) {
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

bool Database::drop_table(std::string_view table_host) {
    if (!is_open() || table_host.empty()) {
        return false;
    }
    std::string sql = "DROP TABLE ";
    sql.append(table_host);
    return exec_sql(sql);
}

bool Database::clear_table(std::string_view table_host) {
    if (!is_open() || table_host.empty()) {
        return false;
    }
    std::string sql = "DELETE FROM ";
    sql.append(table_host);
    return exec_sql(sql);
}

bool Database::shrink_db() {
    return is_open() && exec_sql("VACUUM");
}

Table::~Table() noexcept {
    close();
}

bool Table::is_open() const noexcept {
    return mode != Mode::Closed && db && db->raw != nullptr;
}

edk_sqlite3* Table::db_raw() const noexcept {
    return db ? db->raw : nullptr;
}

void Table::close() noexcept {
    db.reset();
    table_name_utf8.clear();
    record_no = 0;
    mode = Mode::Closed;
    field_names_utf8.clear();
    rowids.clear();
    bind_values.clear();
}

Dataset::~Dataset() noexcept {
    close();
}

bool Dataset::is_valid() const noexcept {
    return db && db->raw != nullptr && stmt != nullptr;
}

bool Dataset::close() noexcept {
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

bool Dataset::prepare(std::shared_ptr<DbShared> db_shared, std::string_view sql_host) {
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

template <typename T>
void box_construct(abi::mdata_inf* args, std::int32_t argc) noexcept {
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
void box_copy(abi::mdata_inf* args, std::int32_t argc) noexcept {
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
void box_destruct(abi::mdata_inf* args, std::int32_t argc) noexcept {
    void* compound = get_raw_compound_ptr(args, argc, 0);
    if (!compound) {
        return;
    }
    auto* box = read_box_ptr<T>(compound);
    delete box;
    std::memset(compound, 0, kObjectStorageBytes);
}

template <typename T>
std::shared_ptr<T> box_get(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    void* compound = get_raw_compound_ptr(args, argc, idx);
    auto* box = read_box_ptr<T>(compound);
    return box ? box->ptr : std::shared_ptr<T>{};
}

template <typename T>
std::shared_ptr<T> box_ensure(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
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
bool set_box_result(abi::mdata_inf* result, std::shared_ptr<T> obj) noexcept {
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

#define EDK_SQLITE3_INSTANTIATE_BOX(TYPE)                                                       \
    template void box_construct<TYPE>(abi::mdata_inf*, std::int32_t) noexcept;                  \
    template void box_copy<TYPE>(abi::mdata_inf*, std::int32_t) noexcept;                       \
    template void box_destruct<TYPE>(abi::mdata_inf*, std::int32_t) noexcept;                   \
    template std::shared_ptr<TYPE> box_get<TYPE>(abi::mdata_inf*, std::int32_t, std::int32_t) noexcept; \
    template std::shared_ptr<TYPE> box_ensure<TYPE>(abi::mdata_inf*, std::int32_t, std::int32_t) noexcept; \
    template bool set_box_result<TYPE>(abi::mdata_inf*, std::shared_ptr<TYPE>) noexcept;

EDK_SQLITE3_INSTANTIATE_BOX(Database)
EDK_SQLITE3_INSTANTIATE_BOX(Table)
EDK_SQLITE3_INSTANTIATE_BOX(Dataset)

#undef EDK_SQLITE3_INSTANTIATE_BOX

} // namespace edk_lib::sqlite3_lib
