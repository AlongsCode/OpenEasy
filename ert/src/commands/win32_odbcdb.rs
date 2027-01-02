use crate::types::type_ids::OWNER_ODBCDB;
use edk::abi::*;

#[edk::edk_cmd(
    name = "打开", eg = "open", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCOpenDB", const_name = CLASS_ODBCDB_FN_ODBC_OPEN_DB,
    explain = "打开指定的ODBC数据源以供以后操作。成功返回真，失败返回假"
)]
pub fn class_odbcdb_fn_odbc_open_db(
    unit: edk::UnitRef,
    #[arg(name = "ODBC数据源连接文本", explain = "指定指向ODBC数据源的连接文本，如果为空，则激活ODBC数据源选择对话框。如果参数被省略，默认值为空")] arg1: Option<&str>,
    #[arg(name = "是否只读", explain = "指定是否以只读方式打开。如果参数被省略，默认值为假")] arg2: Option<bool>,
    #[arg(name = "不显示ODBC连接对话框", explain = "指定当数据源连接失败的时候，是否自动显示ODBC的数据源连接对话框。如果参数被省略，默认值为假")] arg3: Option<bool>,
) -> bool {
    crate::types::odbcdb::odbc_open_db(unit, arg1, arg2, arg3)
}

#[edk::edk_cmd(
    name = "关闭", eg = "close", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCCloseDB", const_name = CLASS_ODBCDB_FN_ODBC_CLOSE_DB,
    explain = "关闭当前被打开的数据库"
)]
pub fn class_odbcdb_fn_odbc_close_db(unit: edk::UnitRef) { crate::types::odbcdb::odbc_close_db(unit); }

#[edk::edk_cmd(
    name = "取连接文本", eg = "GetConnect", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCGetConnect", const_name = CLASS_ODBCDB_FN_ODBC_GET_CONNECT,
    explain = "返回当前被打开数据库的ODBC数据源连接文本。失败返回空文本"
)]
pub fn class_odbcdb_fn_odbc_get_connect(unit: edk::UnitRef) -> String { crate::types::odbcdb::odbc_get_connect(unit) }

#[edk::edk_cmd(
    name = "启动事务", eg = "BeginTrans", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCBeginTrans", const_name = CLASS_ODBCDB_FN_ODBC_BEGIN_TRANS,
    explain = "启动当前被打开数据库的事务，成功返回真，失败返回假"
)]
pub fn class_odbcdb_fn_odbc_begin_trans(unit: edk::UnitRef) -> bool { crate::types::odbcdb::odbc_begin_trans(unit) }

#[edk::edk_cmd(
    name = "回滚事务", eg = "RollbackTrans", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCRollbackTrans", const_name = CLASS_ODBCDB_FN_ODBC_ROLLBACK_TRANS,
    explain = "回滚当前被打开数据库的事务，所有在上一次事务提交前对数据库所作的修改均被取消"
)]
pub fn class_odbcdb_fn_odbc_rollback_trans(unit: edk::UnitRef) { crate::types::odbcdb::odbc_rollback_trans(unit); }

#[edk::edk_cmd(
    name = "提交事务", eg = "CommitTrans", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCCommitTrans", const_name = CLASS_ODBCDB_FN_ODBC_COMMIT_TRANS,
    explain = "提交当前被打开数据库的事务"
)]
pub fn class_odbcdb_fn_odbc_commit_trans(unit: edk::UnitRef) { crate::types::odbcdb::odbc_commit_trans(unit); }

#[edk::edk_cmd(
    name = "查询", eg = "query", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCQuery", const_name = CLASS_ODBCDB_FN_ODBC_QUERY,
    explain = "对当前被打开数据库进行数据查询，成功返回结果记录集句柄，失败返回0。注意当不再使用此记录集时，必须使用“关闭记录集”命令将其关闭"
)]
pub fn class_odbcdb_fn_odbc_query(
    unit: edk::UnitRef,
    #[arg(name = "查询类SQL语句", explain = "本参数提供用作查询的SELECT语句")] arg1: &str,
) -> edk::IntPtr {
    crate::types::odbcdb::odbc_query(unit, arg1)
}

#[edk::edk_cmd(
    name = "重新查询", eg = "Requery", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCRequery", const_name = CLASS_ODBCDB_FN_ODBC_REQUERY,
    explain = "对指定的记录集进行重新查询，并将其当前记录指针重定位到首记录。成功返回真，失败返回假"
)]
pub fn class_odbcdb_fn_odbc_requery(
    unit: edk::UnitRef,
    #[arg(name = "记录集句柄", explain = "指定欲操作记录集的句柄。记录集句柄由“查询”命令返回")] arg1: edk::IntPtr,
) -> bool {
    crate::types::odbcdb::odbc_requery(unit, arg1)
}

#[edk::edk_cmd(
    name = "关闭记录集", eg = "CloseRecordset", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCCloseRecordset", const_name = CLASS_ODBCDB_FN_ODBC_CLOSE_RECORDSET,
    explain = "关闭指定的记录集"
)]
pub fn class_odbcdb_fn_odbc_close_recordset(
    unit: edk::UnitRef,
    #[arg(name = "记录集句柄", explain = "指定欲关闭记录集的句柄，记录集句柄由“查询”命令返回。如果参数值为0，则关闭所有记录集。如果参数被省略，默认值为0")] arg1: Option<edk::IntPtr>,
) {
    crate::types::odbcdb::odbc_close_recordset(unit, arg1);
}

#[edk::edk_cmd(
    name = "首记录前", eg = "bof", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCBof", const_name = CLASS_ODBCDB_FN_ODBC_BOF,
    explain = "如果指定记录集的当前记录指针已在首记录的前面，返回真，否则返回假"
)]
pub fn class_odbcdb_fn_odbc_bof(
    unit: edk::UnitRef,
    #[arg(name = "记录集句柄", explain = "指定欲操作记录集的句柄。记录集句柄由“查询”命令返回")] arg1: edk::IntPtr,
) -> bool {
    crate::types::odbcdb::odbc_bof(unit, arg1)
}

#[edk::edk_cmd(
    name = "尾记录后", eg = "eof", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCEof", const_name = CLASS_ODBCDB_FN_ODBC_EOF,
    explain = "如果指定记录集的当前记录指针已在尾记录的后面，返回真，否则返回假"
)]
pub fn class_odbcdb_fn_odbc_eof(
    unit: edk::UnitRef,
    #[arg(name = "记录集句柄", explain = "指定欲操作记录集的句柄。记录集句柄由“查询”命令返回")] arg1: edk::IntPtr,
) -> bool {
    crate::types::odbcdb::odbc_eof(unit, arg1)
}

#[edk::edk_cmd(
    name = "到首记录", eg = "GoTop", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCGoTop", const_name = CLASS_ODBCDB_FN_ODBC_GO_TOP,
    explain = "将指定记录集的当前记录指针移动到第一条记录上"
)]
pub fn class_odbcdb_fn_odbc_go_top(
    unit: edk::UnitRef,
    #[arg(name = "记录集句柄", explain = "指定欲操作记录集的句柄。记录集句柄由“查询”命令返回")] arg1: edk::IntPtr,
) {
    crate::types::odbcdb::odbc_go_top(unit, arg1);
}

#[edk::edk_cmd(
    name = "到尾记录", eg = "GoBottom", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCGoBottom", const_name = CLASS_ODBCDB_FN_ODBC_GO_BOTTOM,
    explain = "将指定记录集的当前记录指针移动到最后一条记录上"
)]
pub fn class_odbcdb_fn_odbc_go_bottom(
    unit: edk::UnitRef,
    #[arg(name = "记录集句柄", explain = "指定欲操作记录集的句柄。记录集句柄由“查询”命令返回")] arg1: edk::IntPtr,
) {
    crate::types::odbcdb::odbc_go_bottom(unit, arg1);
}

#[edk::edk_cmd(
    name = "到前一记录", eg = "GoPrev", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCGoPrev", const_name = CLASS_ODBCDB_FN_ODBC_GO_PREV,
    explain = "将指定记录集的当前记录指针向前移动一条记录"
)]
pub fn class_odbcdb_fn_odbc_go_prev(
    unit: edk::UnitRef,
    #[arg(name = "记录集句柄", explain = "指定欲操作记录集的句柄。记录集句柄由“查询”命令返回")] arg1: edk::IntPtr,
) {
    crate::types::odbcdb::odbc_go_prev(unit, arg1);
}

#[edk::edk_cmd(
    name = "到后一记录", eg = "GoNext", owner_type = OWNER_ODBCDB, symbol = "krnln_fnODBCGoNext", const_name = CLASS_ODBCDB_FN_ODBC_GO_NEXT,
    explain = "将指定记录集的当前记录指针向后移动一条记录"
)]
pub fn class_odbcdb_fn_odbc_go_next(
    unit: edk::UnitRef,
    #[arg(name = "记录集句柄", explain = "指定欲操作记录集的句柄。记录集句柄由“查询”命令返回")] arg1: edk::IntPtr,
) {
    crate::types::odbcdb::odbc_go_next(unit, arg1);
}

edk::edk_raw_cmd! {
    const_name: CLASS_ODBCDB_FN_ODBC_READ, entry_name: class_odbcdb_fn_odbc_read, name: "读", eg: "r",
    explain: "返回指定记录集的当前记录处指定字段的数据内容，所返回数据的类型与字段SQL类型对照表如下：\r\n  返回数据类型   字段SQL类型\r\n  -------------------------------------------------\r\n  逻辑型         BIT\r\n  字节型         TINYINT\r\n  短整数型       SMALLINT\r\n  整数型         INTEGER\r\n  单精度型       REAL\r\n  双精度型       FLOAT、DOUBLE\r\n  日期时间型     DATE、TIME、TIMESTAMP\r\n  文本型         NUMERIC、DECIMAL、BIGINT、CHAR、VARCHAR、LONGVARCHAR\r\n  字节集型       BINARY、VARBINARY、LONGVARBINARY\r\n  如果因为找不到指定字段而导致读入失败将返回空文本，如果因为其他原因而读入失败将返回对应该字段类型的空数据，即：逻辑型返回假，日期时间型返回100年1月1日，文本型返回空文本，字节集型返回空字节集，其它所有数值型返回0。\r\n  另外，由于ODBC的支持特性，如果不移动记录指针，只能对当前记录上各字段的内容读入一次。因此，如果需要持续使用所读出的数据，请使用变量将其保存。\r\n  注：写入字段数据请用“UPDATE”SQL语句实现",
    owner_type: OWNER_ODBCDB, ret: SDT_ALL, symbol: "krnln_fnODBCRead",
    args: [
        edk::edk_arg!("记录集句柄", SDT_INT_PTR, ArgState::NONE, "指定欲操作记录集的句柄。记录集句柄由“查询”命令返回"),
        edk::edk_arg!("字段名称或位置", SDT_ALL, ArgState::NONE, "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从 1 开始"),
    ],
    body: |ret, args| { crate::types::odbcdb::odbc_read_raw(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_ODBCDB_FN_ODBC_EXECUTE_SQL, entry_name: class_odbcdb_fn_odbc_execute_sql, name: "执行",
    eg: "ExecuteSql",
    explain: "执行指定的非查询类SQL语句，SQL语句中的列名（尤其是中文列名）可用中括号括住。如果SQL语句中涉及到备注或者字节集型字段，请在相应位置加上问号，然后再加上对应的文本型或字节集型数据参数，参数数目必须与问号的数目一致。例如，修改数据表student中编号为100的学生像片的语句为：  外部数据库1.执行 (“update student set picture = ? where no = 100”, 像片数据)。 成功返回真，失败返回假",
    owner_type: OWNER_ODBCDB, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_BOOL, symbol: "krnln_fnODBCExecuteSql",
    args: [
        edk::edk_arg!("非查询类SQL语句", SDT_TEXT, ArgState::NONE, "本参数提供非查询类SQL语句（无结果集返回），如修改、删除、添加等等"),
        edk::edk_arg!("文本或字节集", SDT_ALL, ArgState::OPTIONAL, "本参数仅用作为SQL语句中的备注或字节集型SQL参数（用问号标识其位置）提供相应数据，必须为文本或者字节集型（与SQL参数类型对应）。如果SQL语句中没有包含SQL参数，则应该省略本参数"),
    ],
    body: |ret, args| { crate::types::odbcdb::odbc_execute_sql_raw(ret, args); },
}

#[edk::edk_cmd(
    name = "打开MDB数据库", eg = "OpenMDB", owner_type = OWNER_ODBCDB, symbol = "krnln_fnOpenMDB", const_name = CLASS_ODBCDB_FN_OPEN_MDB,
    explain = "本命令是针对 ACCESS MDB 数据库的特定打开方法，通过自建 ODBC 连接文本来打开 MDB 数据库。调用本命令后无需再调用“打开”命令。成功返回真，失败返回假"
)]
pub fn class_odbcdb_fn_open_mdb(
    unit: edk::UnitRef,
    #[arg(name = "MDB数据库文件名", explain = "本参数提供即将打开数据库的文件名")] arg1: &str,
    #[arg(name = "用户名", explain = "本参数提供打开数据库所需要的用户名，如果省略本参数，默认为不需要")] arg2: Option<&str>,
    #[arg(name = "密码", explain = "本参数提供打开数据库所需要的密码，如果省略本参数，默认为不需要")] arg3: Option<&str>,
    #[arg(name = "是否只读", explain = "指定是否以只读方式打开。如果参数被省略，默认值为假")] arg4: Option<bool>,
    #[arg(name = "不显示ODBC连接对话框", explain = "指定当数据源连接失败的时候，是否自动显示ODBC的数据源连接对话框。如果参数被省略，默认值为假")] arg5: Option<bool>,
) -> bool {
    crate::types::odbcdb::odbc_open_mdb(unit, arg1, arg2, arg3, arg4, arg5)
}

#[edk::edk_cmd(
    name = "打开SQL数据库", eg = "OpenSqlServerDB", owner_type = OWNER_ODBCDB, symbol = "krnln_fnOpenSqlServerDB", const_name = CLASS_ODBCDB_FN_OPEN_SQL_SERVER_DB,
    explain = "本命令是针对 SQL SERVER 数据库的特定打开方法，通过自建 ODBC 连接文本来打开 SQL SERVER 数据库。调用本命令后无需再调用“打开”命令。成功返回真，失败返回假"
)]
pub fn class_odbcdb_fn_open_sql_server_db(
    unit: edk::UnitRef,
    #[arg(name = "服务器名称", explain = "本参数提供 SQL SERVER 服务器的名称或其客户端别名")] arg1: &str,
    #[arg(name = "用户名", explain = "本参数提供登录服务器所需要的用户名，如果省略本参数，默认为不需要")] arg2: Option<&str>,
    #[arg(name = "密码", explain = "本参数提供登录服务器所需要的密码，如果省略本参数，默认为不需要")] arg3: Option<&str>,
    #[arg(name = "数据库名称", explain = "本参数提供即将打开数据库的名称。如果省略本参数，则使用该用户的默认数据库")] arg4: Option<&str>,
    #[arg(name = "是否只读", explain = "指定是否以只读方式打开。如果参数被省略，默认值为假")] arg5: Option<bool>,
    #[arg(name = "不显示ODBC连接对话框", explain = "指定当数据源连接失败的时候，是否自动显示ODBC的数据源连接对话框。如果参数被省略，默认值为假")] arg6: Option<bool>,
) -> bool {
    crate::types::odbcdb::odbc_open_sql_server_db(unit, arg1, arg2, arg3, arg4, arg5, arg6)
}
