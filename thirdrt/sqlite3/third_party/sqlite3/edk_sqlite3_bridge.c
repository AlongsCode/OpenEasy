/*
 * Zero-leak isolated SQLite 3.54.1 amalgamation compilation unit.
 * Every sqlite3_* symbol is compiled with internal linkage (`static`) so that
 * linking `sqlite3_static.lib` / `.a` alongside any other SQLite build causes
 * zero duplicate-symbol (`LNK2005` / multiple definition) conflicts.
 *
 * The sole public symbol emitted by this translation unit is:
 *     const edk_sqlite3_api* edk_lib_sqlite3_get_api(void);
 */

#include "edk_sqlite3_bridge.h"

#ifndef SQLITE_THREADSAFE
#define SQLITE_THREADSAFE 1
#endif
#ifndef SQLITE_DQS
#define SQLITE_DQS 3
#endif
#ifndef SQLITE_ENABLE_FTS5
#define SQLITE_ENABLE_FTS5 1
#endif
#ifndef SQLITE_ENABLE_RTREE
#define SQLITE_ENABLE_RTREE 1
#endif
#ifndef SQLITE_ENABLE_MATH_FUNCTIONS
#define SQLITE_ENABLE_MATH_FUNCTIONS 1
#endif
#ifndef SQLITE_DEFAULT_MEMSTATUS
#define SQLITE_DEFAULT_MEMSTATUS 0
#endif

#ifdef SQLITE_API
#undef SQLITE_API
#endif
#define SQLITE_API static

#ifdef SQLITE_EXTERN
#undef SQLITE_EXTERN
#endif
#define SQLITE_EXTERN static

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-const-variable"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif

#include "sqlite3.c"

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

static const char* wrap_libversion(void) {
    return sqlite3_libversion();
}

static int wrap_open(const char* filename, edk_sqlite3** ppDb) {
    return sqlite3_open(filename, ppDb);
}

static int wrap_open_v2(const char* filename, edk_sqlite3** ppDb, int flags, const char* zVfs) {
    return sqlite3_open_v2(filename, ppDb, flags, zVfs);
}

static int wrap_close(edk_sqlite3* db) {
    return sqlite3_close(db);
}

static int wrap_close_v2(edk_sqlite3* db) {
    return sqlite3_close_v2(db);
}

static int wrap_busy_timeout(edk_sqlite3* db, int ms) {
    return sqlite3_busy_timeout(db, ms);
}

static int wrap_errcode(edk_sqlite3* db) {
    return sqlite3_errcode(db);
}

static const char* wrap_errmsg(edk_sqlite3* db) {
    return sqlite3_errmsg(db);
}

static int64_t wrap_last_insert_rowid(edk_sqlite3* db) {
    return (int64_t)sqlite3_last_insert_rowid(db);
}

static int wrap_changes(edk_sqlite3* db) {
    return sqlite3_changes(db);
}

static int wrap_exec(
    edk_sqlite3* db, const char* sql, edk_sqlite3_exec_callback cb, void* arg, char** errmsg) {
    return sqlite3_exec(db, sql, cb, arg, errmsg);
}

static void wrap_free_mem(void* ptr) {
    sqlite3_free(ptr);
}

static int wrap_get_table(
    edk_sqlite3* db, const char* sql, char*** pazResult, int* pnRow, int* pnCol, char** pzErrmsg) {
    return sqlite3_get_table(db, sql, pazResult, pnRow, pnCol, pzErrmsg);
}

static void wrap_free_table(char** result) {
    sqlite3_free_table(result);
}

static int wrap_prepare_v2(
    edk_sqlite3* db, const char* zSql, int nByte, edk_sqlite3_stmt** ppStmt, const char** pzTail) {
    return sqlite3_prepare_v2(db, zSql, nByte, ppStmt, pzTail);
}

static int wrap_step(edk_sqlite3_stmt* stmt) {
    return sqlite3_step(stmt);
}

static int wrap_reset(edk_sqlite3_stmt* stmt) {
    return sqlite3_reset(stmt);
}

static int wrap_clear_bindings(edk_sqlite3_stmt* stmt) {
    return sqlite3_clear_bindings(stmt);
}

static int wrap_finalize(edk_sqlite3_stmt* stmt) {
    return sqlite3_finalize(stmt);
}

static int wrap_bind_parameter_count(edk_sqlite3_stmt* stmt) {
    return sqlite3_bind_parameter_count(stmt);
}

static const char* wrap_bind_parameter_name(edk_sqlite3_stmt* stmt, int idx) {
    return sqlite3_bind_parameter_name(stmt, idx);
}

static int wrap_bind_parameter_index(edk_sqlite3_stmt* stmt, const char* zName) {
    return sqlite3_bind_parameter_index(stmt, zName);
}

static int wrap_bind_null(edk_sqlite3_stmt* stmt, int idx) {
    return sqlite3_bind_null(stmt, idx);
}

static int wrap_bind_int(edk_sqlite3_stmt* stmt, int idx, int val) {
    return sqlite3_bind_int(stmt, idx, val);
}

static int wrap_bind_int64(edk_sqlite3_stmt* stmt, int idx, int64_t val) {
    return sqlite3_bind_int64(stmt, idx, (sqlite3_int64)val);
}

static int wrap_bind_double(edk_sqlite3_stmt* stmt, int idx, double val) {
    return sqlite3_bind_double(stmt, idx, val);
}

static int wrap_bind_text_copy(edk_sqlite3_stmt* stmt, int idx, const char* val, int nByte) {
    return sqlite3_bind_text(stmt, idx, val ? val : "", nByte, SQLITE_TRANSIENT);
}

static int wrap_bind_blob_copy(edk_sqlite3_stmt* stmt, int idx, const void* val, int nByte) {
    return sqlite3_bind_blob(stmt, idx, val ? val : (const void*)"", nByte, SQLITE_TRANSIENT);
}

static int wrap_column_count(edk_sqlite3_stmt* stmt) {
    return sqlite3_column_count(stmt);
}

static const char* wrap_column_name(edk_sqlite3_stmt* stmt, int col) {
    return sqlite3_column_name(stmt, col);
}

static int wrap_column_type(edk_sqlite3_stmt* stmt, int col) {
    return sqlite3_column_type(stmt, col);
}

static int wrap_column_int(edk_sqlite3_stmt* stmt, int col) {
    return sqlite3_column_int(stmt, col);
}

static int64_t wrap_column_int64(edk_sqlite3_stmt* stmt, int col) {
    return (int64_t)sqlite3_column_int64(stmt, col);
}

static double wrap_column_double(edk_sqlite3_stmt* stmt, int col) {
    return sqlite3_column_double(stmt, col);
}

static const unsigned char* wrap_column_text(edk_sqlite3_stmt* stmt, int col) {
    return sqlite3_column_text(stmt, col);
}

static const void* wrap_column_blob(edk_sqlite3_stmt* stmt, int col) {
    return sqlite3_column_blob(stmt, col);
}

static int wrap_column_bytes(edk_sqlite3_stmt* stmt, int col) {
    return sqlite3_column_bytes(stmt, col);
}

static const edk_sqlite3_api kEdkSqlite3Api = {
    wrap_libversion,
    wrap_open,
    wrap_open_v2,
    wrap_close,
    wrap_close_v2,
    wrap_busy_timeout,
    wrap_errcode,
    wrap_errmsg,
    wrap_last_insert_rowid,
    wrap_changes,
    wrap_exec,
    wrap_free_mem,
    wrap_get_table,
    wrap_free_table,
    wrap_prepare_v2,
    wrap_step,
    wrap_reset,
    wrap_clear_bindings,
    wrap_finalize,
    wrap_bind_parameter_count,
    wrap_bind_parameter_name,
    wrap_bind_parameter_index,
    wrap_bind_null,
    wrap_bind_int,
    wrap_bind_int64,
    wrap_bind_double,
    wrap_bind_text_copy,
    wrap_bind_blob_copy,
    wrap_column_count,
    wrap_column_name,
    wrap_column_type,
    wrap_column_int,
    wrap_column_int64,
    wrap_column_double,
    wrap_column_text,
    wrap_column_blob,
    wrap_column_bytes
};

const edk_sqlite3_api* edk_lib_sqlite3_get_api(void) {
    return &kEdkSqlite3Api;
}
