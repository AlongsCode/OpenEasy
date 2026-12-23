#ifndef EDK_SQLITE3_BRIDGE_H
#define EDK_SQLITE3_BRIDGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sqlite3      edk_sqlite3;
typedef struct sqlite3_stmt edk_sqlite3_stmt;

enum {
    EDK_SQLITE_OK       = 0,
    EDK_SQLITE_ERROR    = 1,
    EDK_SQLITE_BUSY     = 5,
    EDK_SQLITE_ROW      = 100,
    EDK_SQLITE_DONE     = 101
};

enum {
    EDK_SQLITE_OPEN_READONLY  = 0x00000001,
    EDK_SQLITE_OPEN_READWRITE = 0x00000002,
    EDK_SQLITE_OPEN_CREATE    = 0x00000004
};

enum {
    EDK_SQLITE_INTEGER = 1,
    EDK_SQLITE_FLOAT   = 2,
    EDK_SQLITE_TEXT    = 3,
    EDK_SQLITE_BLOB    = 4,
    EDK_SQLITE_NULL    = 5
};

typedef int (*edk_sqlite3_exec_callback)(void*, int, char**, char**);

typedef struct edk_sqlite3_api {
    const char* (*libversion)(void);

    int (*open)(const char* filename, edk_sqlite3** ppDb);
    int (*open_v2)(const char* filename, edk_sqlite3** ppDb, int flags, const char* zVfs);
    int (*close)(edk_sqlite3* db);
    int (*close_v2)(edk_sqlite3* db);

    int (*busy_timeout)(edk_sqlite3* db, int ms);
    int (*errcode)(edk_sqlite3* db);
    const char* (*errmsg)(edk_sqlite3* db);
    int64_t (*last_insert_rowid)(edk_sqlite3* db);
    int (*changes)(edk_sqlite3* db);

    int (*exec)(edk_sqlite3* db, const char* sql, edk_sqlite3_exec_callback cb, void* arg, char** errmsg);
    void (*free_mem)(void* ptr);
    int (*get_table)(edk_sqlite3* db, const char* sql, char*** pazResult, int* pnRow, int* pnCol, char** pzErrmsg);
    void (*free_table)(char** result);

    int (*prepare_v2)(edk_sqlite3* db, const char* zSql, int nByte, edk_sqlite3_stmt** ppStmt, const char** pzTail);
    int (*step)(edk_sqlite3_stmt* stmt);
    int (*reset)(edk_sqlite3_stmt* stmt);
    int (*clear_bindings)(edk_sqlite3_stmt* stmt);
    int (*finalize)(edk_sqlite3_stmt* stmt);

    int (*bind_parameter_count)(edk_sqlite3_stmt* stmt);
    const char* (*bind_parameter_name)(edk_sqlite3_stmt* stmt, int idx);
    int (*bind_parameter_index)(edk_sqlite3_stmt* stmt, const char* zName);

    int (*bind_null)(edk_sqlite3_stmt* stmt, int idx);
    int (*bind_int)(edk_sqlite3_stmt* stmt, int idx, int val);
    int (*bind_int64)(edk_sqlite3_stmt* stmt, int idx, int64_t val);
    int (*bind_double)(edk_sqlite3_stmt* stmt, int idx, double val);
    int (*bind_text_copy)(edk_sqlite3_stmt* stmt, int idx, const char* val, int nByte);
    int (*bind_blob_copy)(edk_sqlite3_stmt* stmt, int idx, const void* val, int nByte);

    int (*column_count)(edk_sqlite3_stmt* stmt);
    const char* (*column_name)(edk_sqlite3_stmt* stmt, int col);
    int (*column_type)(edk_sqlite3_stmt* stmt, int col);
    int (*column_int)(edk_sqlite3_stmt* stmt, int col);
    int64_t (*column_int64)(edk_sqlite3_stmt* stmt, int col);
    double (*column_double)(edk_sqlite3_stmt* stmt, int col);
    const unsigned char* (*column_text)(edk_sqlite3_stmt* stmt, int col);
    const void* (*column_blob)(edk_sqlite3_stmt* stmt, int col);
    int (*column_bytes)(edk_sqlite3_stmt* stmt, int col);
} edk_sqlite3_api;

const edk_sqlite3_api* edk_lib_sqlite3_get_api(void);

#ifdef __cplusplus
}
#endif

#endif /* EDK_SQLITE3_BRIDGE_H */
