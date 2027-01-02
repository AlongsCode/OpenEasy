#pragma once

#include <edk.hpp>
#include "third_party/sqlite3/edk_sqlite3_bridge.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace edk_lib::sqlite3_lib {

namespace abi = edk::abi;

// x86 沿用原版 32 位句柄槽位，x64 扩展为 abi::sdt_ptr。
inline constexpr abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? abi::sdt_ptr : abi::sdt_int;

// 10 成员隐藏复合结构体的紧凑字节长度：
// elements[0] = kPtrSdt (sizeof(void*)), elements[1..9] = 9 * sdt_int (36B)。
inline constexpr std::size_t kObjectStorageBytes =
    sizeof(std::uintptr_t) + 9u * sizeof(std::int32_t);

[[nodiscard]] const edk_sqlite3_api& api() noexcept;

// 宿主编码与 UTF-8 互转及 ASCII 忽略大小写比较
[[nodiscard]] std::string host_to_utf8(std::string_view sv);
[[nodiscard]] std::string utf8_to_host(std::string_view sv);
[[nodiscard]] bool ascii_iequals(std::string_view a, std::string_view b) noexcept;

// ABI 参数解析、返回值写入与二维文本数组构造
void set_bool_result(abi::mdata_inf* result, bool value) noexcept;
void set_int_result(abi::mdata_inf* result, std::int32_t value) noexcept;
void set_int64_result(abi::mdata_inf* result, std::int64_t value) noexcept;
void set_text_result(abi::mdata_inf* result, std::string_view sv) noexcept;
void set_bin_result(abi::mdata_inf* result, std::span<const std::uint8_t> data) noexcept;
void init_typed_result_default(abi::mdata_inf* result, abi::data_type_t ret_type) noexcept;

[[nodiscard]] std::optional<std::string_view> get_text_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept;
[[nodiscard]] bool get_bool_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool default_val = false) noexcept;
[[nodiscard]] std::int32_t get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t default_val = 0) noexcept;
void write_opt_bool_out(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool value) noexcept;

[[nodiscard]] void* make_text_2d_ary(
    std::int32_t rows, std::int32_t cols, const std::vector<std::string>& cells) noexcept;

// 字段选择器、预编译语句列读取与参数绑定
struct FieldSelector {
    bool             is_name = false;
    std::string_view name{};
    std::int32_t     index1 = -1; // 1-based 字段/列序号
};

[[nodiscard]] std::optional<FieldSelector> parse_field_selector(
    const abi::mdata_inf& arg) noexcept;
[[nodiscard]] std::int32_t find_stmt_column_index(
    edk_sqlite3_stmt* stmt, std::string_view host_name);
[[nodiscard]] bool read_stmt_column(
    edk_sqlite3_stmt* stmt, std::int32_t col0, abi::mdata_inf* target, bool is_var) noexcept;
[[nodiscard]] bool bind_stmt_param(
    edk_sqlite3_stmt* stmt, std::int32_t idx1, const abi::mdata_inf& val) noexcept;
[[nodiscard]] void* query_table_content_ary(
    edk_sqlite3* db_raw, std::string_view table_or_sql_host, bool include_header) noexcept;

// 核心领域类型
struct FieldInfo {
    char*        name            = nullptr;
    std::int32_t data_type       = 0;
    std::int32_t max_text_length = 0;
};

static_assert(std::is_trivially_copyable_v<FieldInfo>, "FieldInfo must be trivially copyable");

struct DbShared {
    edk_sqlite3* raw = nullptr;

    explicit DbShared(edk_sqlite3* handle = nullptr) noexcept;
    DbShared(const DbShared&)            = delete;
    DbShared& operator=(const DbShared&) = delete;
    ~DbShared() noexcept;
};

struct Database {
    std::shared_ptr<DbShared> shared;

    [[nodiscard]] bool is_open() const noexcept;
    [[nodiscard]] edk_sqlite3* raw() const noexcept;
    bool close() noexcept;
    bool open(std::optional<std::string_view> path_host, bool allow_create);
    bool exec_sql(std::string_view sql_host);
    bool set_busy_timeout_sec(std::int32_t seconds) noexcept;
    [[nodiscard]] std::int32_t errcode() const noexcept;
    [[nodiscard]] std::string errmsg_host() const;
    [[nodiscard]] std::int64_t last_insert_rowid() const noexcept;
    bool perform_transaction(std::string_view verb, std::optional<std::string_view> name_host);
    [[nodiscard]] bool is_table_exist(std::string_view name_host);
    [[nodiscard]] std::vector<std::string> get_tables(
        bool include_tables, bool include_views, bool include_temp);
    [[nodiscard]] std::string get_table_sql(std::string_view name_host);
    [[nodiscard]] bool get_field_value(
        std::string_view table_host,
        const abi::mdata_inf& field_arg,
        std::optional<std::string_view> where_host,
        abi::mdata_inf* out_var);
    [[nodiscard]] static std::string format_field_def(const FieldInfo& fi);
    [[nodiscard]] bool create_table(std::string_view table_host, const abi::mdata_inf& fields_arg);
    bool drop_table(std::string_view table_host);
    bool clear_table(std::string_view table_host);
    bool shrink_db();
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

    ~Table() noexcept;
    [[nodiscard]] bool is_open() const noexcept;
    [[nodiscard]] edk_sqlite3* db_raw() const noexcept;
    void close() noexcept;
};

struct Dataset {
    std::shared_ptr<DbShared> db;
    edk_sqlite3_stmt*         stmt         = nullptr;
    std::int32_t              record_count = 0;
    bool                      bof          = true;
    bool                      eof          = true;
    bool                      is_open      = false;
    bool                      has_row      = false;

    ~Dataset() noexcept;
    [[nodiscard]] bool is_valid() const noexcept;
    bool close() noexcept;
    bool prepare(std::shared_ptr<DbShared> db_shared, std::string_view sql_host);
};

// 复合类型句柄生命周期封装（显式实例化于 Database / Table / Dataset）
template <typename T>
struct ObjectBox {
    std::shared_ptr<T> ptr;
};

[[nodiscard]] void* get_raw_compound_ptr(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx = 0) noexcept;

template <typename T>
void box_construct(abi::mdata_inf* args, std::int32_t argc) noexcept;

template <typename T>
void box_copy(abi::mdata_inf* args, std::int32_t argc) noexcept;

template <typename T>
void box_destruct(abi::mdata_inf* args, std::int32_t argc) noexcept;

template <typename T>
[[nodiscard]] std::shared_ptr<T> box_get(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx = 0) noexcept;

template <typename T>
[[nodiscard]] std::shared_ptr<T> box_ensure(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx = 0) noexcept;

template <typename T>
bool set_box_result(abi::mdata_inf* result, std::shared_ptr<T> obj) noexcept;

} // namespace edk_lib::sqlite3_lib
