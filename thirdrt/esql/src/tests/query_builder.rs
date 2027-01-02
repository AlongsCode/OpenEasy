use core::ffi::c_void;
use core::ptr;
use std::collections::HashMap;
use std::sync::Mutex;

use edk::abi::*;

use crate::commands;

use super::mock_host::{
    free_ret_qb_chain, mk_i32_arg, mk_text_arg, mock_notify_sys, take_ret_json, take_ret_text,
    wait_task, HOST_TEST_LOCK, MOCK_HEAP,
};

// ----------------------------------------------------------------------------
// Safe Dynamic Query Builder (SQL查询构造器)
// ----------------------------------------------------------------------------

#[test]
fn query_builder_dynamic_filters_sqlite_execution_postgres_rendering_and_injection_guard() {
    let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));

    let heap_before = MOCK_HEAP
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap()
        .len();

    // Prepare in-memory SQLite pool + sample admin users table
    let mut pool_slot: *mut c_void = ptr::null_mut();
    let mut pool_box: *mut c_void = (&mut pool_slot as *mut *mut c_void) as *mut c_void;
    let mut pool_self = MDataInf::zeroed();
    pool_self.dt_data_type = DT_IS_VAR | local_type(0);
    pool_self.value.pp_compound_data = &mut pool_box as *mut *mut c_void;

    let mut qb_slot: *mut c_void = ptr::null_mut();
    let mut qb_box: *mut c_void = (&mut qb_slot as *mut *mut c_void) as *mut c_void;
    let mut qb_self = MDataInf::zeroed();
    qb_self.dt_data_type = DT_IS_VAR | local_type(2);
    qb_self.value.pp_compound_data = &mut qb_box as *mut *mut c_void;

    let mut ret = MDataInf::zeroed();
    unsafe {
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut pool_self);
        let dsn = std::ffi::CString::new("sqlite::memory:").unwrap();
        let mut c_args = [pool_self, mk_text_arg(&dsn)];
        (commands::COMMANDS[3].func)(&mut ret, c_args.len() as i32, c_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        let ddl = std::ffi::CString::new(
            "CREATE TABLE orders (id INTEGER PRIMARY KEY, customer TEXT, status INTEGER, amount INTEGER, dept_id INTEGER)",
        )
        .unwrap();
        let mut ddl_args = [pool_self, mk_text_arg(&ddl)];
        (commands::COMMANDS[10].func)(&mut ret, ddl_args.len() as i32, ddl_args.as_mut_ptr());

        let seed = [
            (1, "张伟", 1, 120, 10),
            (2, "张敏", 1, 350, 10),
            (3, "张强", 1, 500, 10),
            (4, "张丽", 0, 200, 10),
            (5, "李明", 1, 300, 20),
        ];
        let ins = std::ffi::CString::new(
            "INSERT INTO orders (id, customer, status, amount, dept_id) VALUES (?, ?, ?, ?, ?)",
        )
        .unwrap();
        for (id, cust, st, amt, dept) in seed {
            let p =
                std::ffi::CString::new(serde_json::json!([id, cust, st, amt, dept]).to_string())
                    .unwrap();
            let mut ia = [pool_self, mk_text_arg(&ins), mk_text_arg(&p)];
            (commands::COMMANDS[10].func)(&mut ret, ia.len() as i32, ia.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, 1);
        }

        // Construct SQL查询构造器 (slot 41)
        (commands::COMMANDS[41].func)(&mut ret, 1, &mut qb_self);
        assert!(!qb_slot.is_null());

        // 表名 (slot 44)
        let tbl = std::ffi::CString::new("orders").unwrap();
        let mut a_tbl = [qb_self, mk_text_arg(&tbl)];
        (commands::COMMANDS[44].func)(&mut ret, a_tbl.len() as i32, a_tbl.as_mut_ptr());
        free_ret_qb_chain(&ret);

        // 选择列 (slot 45)
        let cols = std::ffi::CString::new("id, customer, amount").unwrap();
        let mut a_cols = [qb_self, mk_text_arg(&cols)];
        (commands::COMMANDS[45].func)(&mut ret, a_cols.len() as i32, a_cols.as_mut_ptr());
        free_ret_qb_chain(&ret);

        // 条件 (slot 46): status = ? with scalar 1
        let cond1 = std::ffi::CString::new("status = ?").unwrap();
        let mut a_cond1 = [qb_self, mk_text_arg(&cond1), mk_i32_arg(1)];
        (commands::COMMANDS[46].func)(&mut ret, a_cond1.len() as i32, a_cond1.as_mut_ptr());
        free_ret_qb_chain(&ret);

        // 可选条件 (slot 47): skipped for empty text "", skipped for 0, skipped for SDT_NULL, APPLIED for 10!
        let opt_empty_c = std::ffi::CString::new("customer = ?").unwrap();
        let empty_s = std::ffi::CString::new("").unwrap();
        let mut a_opt1 = [qb_self, mk_text_arg(&opt_empty_c), mk_text_arg(&empty_s)];
        (commands::COMMANDS[47].func)(&mut ret, a_opt1.len() as i32, a_opt1.as_mut_ptr());
        free_ret_qb_chain(&ret);

        let opt_zero_c = std::ffi::CString::new("dept_id = ?").unwrap();
        let mut a_opt2 = [qb_self, mk_text_arg(&opt_zero_c), mk_i32_arg(0)];
        (commands::COMMANDS[47].func)(&mut ret, a_opt2.len() as i32, a_opt2.as_mut_ptr());
        free_ret_qb_chain(&ret);

        let mut a_opt3 = [qb_self, mk_text_arg(&opt_zero_c), MDataInf::zeroed()];
        (commands::COMMANDS[47].func)(&mut ret, a_opt3.len() as i32, a_opt3.as_mut_ptr());
        free_ret_qb_chain(&ret);

        let mut a_opt4 = [qb_self, mk_text_arg(&opt_zero_c), mk_i32_arg(10)];
        (commands::COMMANDS[47].func)(&mut ret, a_opt4.len() as i32, a_opt4.as_mut_ptr());
        free_ret_qb_chain(&ret);

        // 模糊条件 (slot 48): customer LIKE "%张%" (and empty keyword skipped)
        let col_cust = std::ffi::CString::new("customer").unwrap();
        let kw = std::ffi::CString::new("张").unwrap();
        let mut a_like_skip = [qb_self, mk_text_arg(&col_cust), mk_text_arg(&empty_s)];
        (commands::COMMANDS[48].func)(&mut ret, a_like_skip.len() as i32, a_like_skip.as_mut_ptr());
        free_ret_qb_chain(&ret);

        let mut a_like = [qb_self, mk_text_arg(&col_cust), mk_text_arg(&kw)];
        (commands::COMMANDS[48].func)(&mut ret, a_like.len() as i32, a_like.as_mut_ptr());
        free_ret_qb_chain(&ret);

        // 范围条件 (slot 49): amount >= 100 AND amount <= 450
        let col_amt = std::ffi::CString::new("amount").unwrap();
        let mut a_range = [
            qb_self,
            mk_text_arg(&col_amt),
            mk_i32_arg(100),
            mk_i32_arg(450),
        ];
        (commands::COMMANDS[49].func)(&mut ret, a_range.len() as i32, a_range.as_mut_ptr());
        free_ret_qb_chain(&ret);

        // 排序 (slot 50) + 分页 (slot 51): page 1, page_size 1 (should return id=2, amount=350)
        let ord = std::ffi::CString::new("amount DESC, id ASC").unwrap();
        let mut a_ord = [qb_self, mk_text_arg(&ord)];
        (commands::COMMANDS[50].func)(&mut ret, a_ord.len() as i32, a_ord.as_mut_ptr());
        free_ret_qb_chain(&ret);

        let mut a_page = [qb_self, mk_i32_arg(1), mk_i32_arg(1)];
        (commands::COMMANDS[51].func)(&mut ret, a_page.len() as i32, a_page.as_mut_ptr());
        free_ret_qb_chain(&ret);

        // 生成SQL (slot 53) default (sqlite)
        (commands::COMMANDS[53].func)(&mut ret, 1, &mut qb_self);
        let sqlite_sql = take_ret_text(&ret);
        assert_eq!(
            sqlite_sql,
            "SELECT \"id\", \"customer\", \"amount\" FROM \"orders\" \
             WHERE (status = ?) AND (dept_id = ?) AND (\"customer\" LIKE ?) AND (\"amount\" >= ?) AND (\"amount\" <= ?) \
             ORDER BY \"amount\" DESC, \"id\" ASC LIMIT 1 OFFSET 0"
        );

        // 生成计数SQL (slot 54) default (sqlite)
        (commands::COMMANDS[54].func)(&mut ret, 1, &mut qb_self);
        let sqlite_count_sql = take_ret_text(&ret);
        assert_eq!(
            sqlite_count_sql,
            "SELECT COUNT(*) FROM \"orders\" \
             WHERE (status = ?) AND (dept_id = ?) AND (\"customer\" LIKE ?) AND (\"amount\" >= ?) AND (\"amount\" <= ?)"
        );

        // 生成SQL("postgres") & 生成计数SQL("postgres") -> $1, $2, $3, $4, $5!
        let pg_cs = std::ffi::CString::new("postgres").unwrap();
        let mut a_pg = [qb_self, mk_text_arg(&pg_cs)];
        (commands::COMMANDS[53].func)(&mut ret, a_pg.len() as i32, a_pg.as_mut_ptr());
        let pg_sql = take_ret_text(&ret);
        assert_eq!(
            pg_sql,
            "SELECT \"id\", \"customer\", \"amount\" FROM \"orders\" \
             WHERE (status = $1) AND (dept_id = $2) AND (\"customer\" LIKE $3) AND (\"amount\" >= $4) AND (\"amount\" <= $5) \
             ORDER BY \"amount\" DESC, \"id\" ASC LIMIT 1 OFFSET 0"
        );

        (commands::COMMANDS[54].func)(&mut ret, a_pg.len() as i32, a_pg.as_mut_ptr());
        let pg_cnt_sql = take_ret_text(&ret);
        assert_eq!(
            pg_cnt_sql,
            "SELECT COUNT(*) FROM \"orders\" \
             WHERE (status = $1) AND (dept_id = $2) AND (\"customer\" LIKE $3) AND (\"amount\" >= $4) AND (\"amount\" <= $5)"
        );

        // 生成SQL("mysql") -> backticks
        let my_cs = std::ffi::CString::new("mysql").unwrap();
        let mut a_my = [qb_self, mk_text_arg(&my_cs)];
        (commands::COMMANDS[53].func)(&mut ret, a_my.len() as i32, a_my.as_mut_ptr());
        let my_sql = take_ret_text(&ret);
        assert!(my_sql.starts_with("SELECT `id`, `customer`, `amount` FROM `orders` WHERE "));

        // 取参数JSON (slot 55) -> pass native JSON_DATA_TYPE DIRECTLY into 查询JSON, 异步查询JSON & 查询标量整数!
        let mut params_ret = MDataInf::zeroed();
        (commands::COMMANDS[55].func)(&mut params_ret, 1, &mut qb_self);
        assert_eq!({ params_ret.dt_data_type }, JSON_DATA_TYPE);

        // Execute count SQL with native JSON params directly
        let cnt_cs = std::ffi::CString::new(sqlite_count_sql.as_str()).unwrap();
        let mut exec_cnt_args = [pool_self, mk_text_arg(&cnt_cs), params_ret];
        (commands::COMMANDS[18].func)(
            &mut ret,
            exec_cnt_args.len() as i32,
            exec_cnt_args.as_mut_ptr(),
        );
        assert_eq!({ ret.value.int64_val }, 2); // id=1 (120) and id=2 (350)

        // Execute paginated SELECT with native JSON params directly via 查询JSON (slot 13)
        let sql_cs = std::ffi::CString::new(sqlite_sql.as_str()).unwrap();
        let mut exec_q_args = [pool_self, mk_text_arg(&sql_cs), params_ret];
        (commands::COMMANDS[13].func)(
            &mut ret,
            exec_q_args.len() as i32,
            exec_q_args.as_mut_ptr(),
        );
        let rows_val: serde_json::Value = serde_json::from_str(&take_ret_text(&ret)).unwrap();
        assert_eq!(rows_val.as_array().unwrap().len(), 1);
        assert_eq!(rows_val[0]["id"], 2);
        assert_eq!(rows_val[0]["customer"], "张敏");
        assert_eq!(rows_val[0]["amount"], 350);

        // Execute paginated SELECT directly via 异步查询JSON (slot 14) with native JSON params!
        (commands::COMMANDS[14].func)(
            &mut ret,
            exec_q_args.len() as i32,
            exec_q_args.as_mut_ptr(),
        );
        let t = wait_task(ret.value.int64_val);
        assert!(t.error.is_none());
        let async_rows: serde_json::Value =
            serde_json::from_str(t.text_val.as_deref().unwrap()).unwrap();
        assert_eq!(async_rows[0]["id"], 2);

        // Verify exact params JSON content and release params_ret
        let params_txt = take_ret_json(&params_ret);
        assert_eq!(params_txt, r#"[1,10,"%张%",100,450]"#);

        // Test 重置 (slot 52) + SQL injection rejection
        (commands::COMMANDS[52].func)(&mut ret, 1, &mut qb_self);
        free_ret_qb_chain(&ret);
        (commands::COMMANDS[53].func)(&mut ret, 1, &mut qb_self);
        assert_eq!(take_ret_text(&ret), "");

        // Injection attempt in table name -> MUST be rejected (build_sql returns "")
        let bad_tbl = std::ffi::CString::new("orders; DROP TABLE orders --").unwrap();
        let mut a_bad_tbl = [qb_self, mk_text_arg(&bad_tbl)];
        (commands::COMMANDS[44].func)(&mut ret, a_bad_tbl.len() as i32, a_bad_tbl.as_mut_ptr());
        free_ret_qb_chain(&ret);
        (commands::COMMANDS[53].func)(&mut ret, 1, &mut qb_self);
        assert_eq!(take_ret_text(&ret), "");

        // Reset & test injection attempt in ORDER BY -> MUST be rejected
        (commands::COMMANDS[52].func)(&mut ret, 1, &mut qb_self);
        free_ret_qb_chain(&ret);
        (commands::COMMANDS[44].func)(&mut ret, a_tbl.len() as i32, a_tbl.as_mut_ptr());
        free_ret_qb_chain(&ret);
        let bad_ord = std::ffi::CString::new("id DESC; DROP TABLE orders").unwrap();
        let mut a_bad_ord = [qb_self, mk_text_arg(&bad_ord)];
        (commands::COMMANDS[50].func)(&mut ret, a_bad_ord.len() as i32, a_bad_ord.as_mut_ptr());
        free_ret_qb_chain(&ret);
        (commands::COMMANDS[53].func)(&mut ret, 1, &mut qb_self);
        assert_eq!(take_ret_text(&ret), "");

        // Destroy qb and pool
        (commands::COMMANDS[42].func)(&mut ret, 1, &mut qb_self);
        assert!(qb_slot.is_null());
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut pool_self);
        assert!(pool_slot.is_null());
    }

    let heap_after = MOCK_HEAP
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap()
        .len();
    assert_eq!(
        heap_after, heap_before,
        "detected host heap memory leak in QueryBuilder!"
    );
}
