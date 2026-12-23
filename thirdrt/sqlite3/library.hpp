#pragma once

#include <edk.hpp>
#include "sqlite3_core.hpp"

namespace abi = edk::abi;
namespace sq  = edk_lib::sqlite3_lib;

namespace support_types {

// 类型 0「Sqlite数据库」
using SqliteDB = edk_lib::sqlite3_lib::Database;

// 类型 1「Sqlite表」
using SqliteTable = edk_lib::sqlite3_lib::Table;

// 类型 2「Sqlite记录集」
using SqliteDataset = edk_lib::sqlite3_lib::Dataset;

// 类型 9「Sqlite字段信息」
using SqliteFieldInfo = edk_lib::sqlite3_lib::FieldInfo;

} // namespace support_types
