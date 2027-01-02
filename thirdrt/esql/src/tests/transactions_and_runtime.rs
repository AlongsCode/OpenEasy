use core::ffi::c_void;
use core::ptr;

use edk::abi::*;

use crate::{commands, runtime};

use super::mock_host::{mk_text_arg, mock_notify_sys, take_ret_text, HOST_TEST_LOCK};

// ----------------------------------------------------------------------------
// Transactions: Commit, Explicit Rollback & Drop Auto-Rollback
// ----------------------------------------------------------------------------

#[test]
fn transaction_commit_rollback_and_drop_auto_rollback_via_edk_abi() {
    let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));

    let mut pool_slot: *mut c_void = ptr::null_mut();
    let mut pool_box: *mut c_void = (&mut pool_slot as *mut *mut c_void) as *mut c_void;
    let mut pool_self = MDataInf::zeroed();
    pool_self.dt_data_type = DT_IS_VAR | local_type(0);
    pool_self.value.pp_compound_data = &mut pool_box as *mut *mut c_void;

    let mut ret = MDataInf::zeroed();
    unsafe {
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut pool_self);
        let dsn = std::ffi::CString::new("sqlite::memory:").unwrap();
        let mut c_args = [pool_self, mk_text_arg(&dsn)];
        (commands::COMMANDS[3].func)(&mut ret, c_args.len() as i32, c_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        let ddl = std::ffi::CString::new(
            "CREATE TABLE ledger (id INTEGER PRIMARY KEY AUTOINCREMENT, note TEXT)",
        )
        .unwrap();
        let mut ddl_args = [pool_self, mk_text_arg(&ddl)];
        (commands::COMMANDS[10].func)(&mut ret, ddl_args.len() as i32, ddl_args.as_mut_ptr());
        assert!({ ret.value.int64_val } >= 0);

        let ins = std::ffi::CString::new("INSERT INTO ledger (note) VALUES (?)").unwrap();
        let cnt_sql = std::ffi::CString::new("SELECT COUNT(*) FROM ledger").unwrap();

        // A. Transaction COMMIT -> persists!
        (commands::COMMANDS[25].func)(&mut ret, 1, &mut pool_self);
        assert_eq!({ ret.dt_data_type }, local_type(1));
        let tx1_box = { ret.value.compound_data };
        assert!(!tx1_box.is_null());
        let mut tx1_self = MDataInf::zeroed();
        tx1_self.dt_data_type = local_type(1);
        tx1_self.value.compound_data = tx1_box;

        let p_commit = std::ffi::CString::new(r#"["committed"]"#).unwrap();
        let mut tx_ins = [tx1_self, mk_text_arg(&ins), mk_text_arg(&p_commit)];
        (commands::COMMANDS[29].func)(&mut ret, tx_ins.len() as i32, tx_ins.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 1);

        // Query inside tx sees row before commit
        let q_tx = std::ffi::CString::new("SELECT note FROM ledger").unwrap();
        let mut tx_q = [tx1_self, mk_text_arg(&q_tx)];
        (commands::COMMANDS[30].func)(&mut ret, tx_q.len() as i32, tx_q.as_mut_ptr());
        let tx_json = take_ret_text(&ret);
        assert!(tx_json.contains("committed"));

        // Commit (slot 31) & destroy tx1
        (commands::COMMANDS[31].func)(&mut ret, 1, &mut tx1_self);
        assert_eq!({ ret.value.bool_val }, 1);
        (commands::COMMANDS[27].func)(&mut ret, 1, &mut tx1_self);
        edk::host::free(tx1_box);

        let mut cnt_args = [pool_self, mk_text_arg(&cnt_sql)];
        (commands::COMMANDS[18].func)(&mut ret, cnt_args.len() as i32, cnt_args.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 1);

        // B. Transaction EXPLICIT ROLLBACK -> undone!
        (commands::COMMANDS[25].func)(&mut ret, 1, &mut pool_self);
        let tx2_box = { ret.value.compound_data };
        let mut tx2_self = MDataInf::zeroed();
        tx2_self.dt_data_type = local_type(1);
        tx2_self.value.compound_data = tx2_box;

        let p_rb = std::ffi::CString::new(r#"["rolled-back"]"#).unwrap();
        let mut tx2_ins = [tx2_self, mk_text_arg(&ins), mk_text_arg(&p_rb)];
        (commands::COMMANDS[29].func)(&mut ret, tx2_ins.len() as i32, tx2_ins.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 1);

        (commands::COMMANDS[32].func)(&mut ret, 1, &mut tx2_self);
        assert_eq!({ ret.value.bool_val }, 1);
        (commands::COMMANDS[27].func)(&mut ret, 1, &mut tx2_self);
        edk::host::free(tx2_box);

        (commands::COMMANDS[18].func)(&mut ret, cnt_args.len() as i32, cnt_args.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 1);

        // C. Transaction UNCOMMITTED DROP -> automatic rollback!
        (commands::COMMANDS[25].func)(&mut ret, 1, &mut pool_self);
        let tx3_box = { ret.value.compound_data };
        let mut tx3_self = MDataInf::zeroed();
        tx3_self.dt_data_type = local_type(1);
        tx3_self.value.compound_data = tx3_box;

        let p_drop = std::ffi::CString::new(r#"["uncommitted-drop"]"#).unwrap();
        let mut tx3_ins = [tx3_self, mk_text_arg(&ins), mk_text_arg(&p_drop)];
        (commands::COMMANDS[29].func)(&mut ret, tx3_ins.len() as i32, tx3_ins.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 1);

        // Destroy without committing -> Drop rolls back deterministically!
        (commands::COMMANDS[27].func)(&mut ret, 1, &mut tx3_self);
        edk::host::free(tx3_box);

        (commands::COMMANDS[18].func)(&mut ret, cnt_args.len() as i32, cnt_args.as_mut_ptr());
        assert_eq!(
            { ret.value.int64_val },
            1,
            "uncommitted tx must auto-rollback on drop"
        );

        // Destroy pool
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut pool_self);
        assert!(pool_slot.is_null());
    }
}

// ----------------------------------------------------------------------------
// Tokio Singleton, Rustls Idempotency & OBJECT_COPY Reference Counting
// ----------------------------------------------------------------------------

#[test]
fn runtime_idempotency_and_object_copy_refcounting() {
    let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));

    let rt1 = runtime::tokio_rt();
    let rt2 = runtime::tokio_rt();
    assert!(core::ptr::eq(rt1, rt2));
    runtime::ensure_rustls_provider();
    runtime::ensure_rustls_provider();

    // Pool OBJECT_COPY shares underlying Arc; destroying one copy keeps connection alive!
    let mut p1_slot: *mut c_void = ptr::null_mut();
    let mut p1_box: *mut c_void = (&mut p1_slot as *mut *mut c_void) as *mut c_void;
    let mut p1 = MDataInf::zeroed();
    p1.dt_data_type = DT_IS_VAR | local_type(0);
    p1.value.pp_compound_data = &mut p1_box as *mut *mut c_void;

    let mut p2_slot: *mut c_void = ptr::null_mut();
    let mut p2_box: *mut c_void = (&mut p2_slot as *mut *mut c_void) as *mut c_void;
    let mut p2 = MDataInf::zeroed();
    p2.dt_data_type = DT_IS_VAR | local_type(0);
    p2.value.pp_compound_data = &mut p2_box as *mut *mut c_void;

    let mut ret = MDataInf::zeroed();
    unsafe {
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut p1);
        let dsn = std::ffi::CString::new("sqlite::memory:").unwrap();
        let mut c_args = [p1, mk_text_arg(&dsn)];
        (commands::COMMANDS[3].func)(&mut ret, c_args.len() as i32, c_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // Simulate easycl shallow memcpy before OBJECT_COPY
        p2_slot = p1_slot;
        let mut copy_args = [p2, p1];
        (commands::COMMANDS[2].func)(&mut ret, 2, copy_args.as_mut_ptr());
        assert_eq!(p2_slot, p1_slot);

        // Destroy p1; p2 must remain connected and responsive!
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut p1);
        assert!(p1_slot.is_null());

        (commands::COMMANDS[8].func)(&mut ret, 1, &mut p2); // Ping
        assert_eq!({ ret.value.bool_val }, 1);
        (commands::COMMANDS[7].func)(&mut ret, 1, &mut p2); // GetDriver
        assert_eq!(take_ret_text(&ret), "sqlite");

        // Test Tx OBJECT_COPY too
        (commands::COMMANDS[25].func)(&mut ret, 1, &mut p2);
        let tx_box = { ret.value.compound_data };
        let mut tx1 = MDataInf::zeroed();
        tx1.dt_data_type = local_type(1);
        tx1.value.compound_data = tx_box;

        let mut tx2_slot: *mut c_void = *(tx_box as *const *mut c_void);
        let mut tx2_box: *mut c_void = (&mut tx2_slot as *mut *mut c_void) as *mut c_void;
        let mut tx2 = MDataInf::zeroed();
        tx2.dt_data_type = DT_IS_VAR | local_type(1);
        tx2.value.pp_compound_data = &mut tx2_box as *mut *mut c_void;

        let mut tx_copy_args = [tx2, tx1];
        (commands::COMMANDS[28].func)(&mut ret, 2, tx_copy_args.as_mut_ptr());
        // Drop tx1 first -> tx2 still holds active transaction and can commit!
        (commands::COMMANDS[27].func)(&mut ret, 1, &mut tx1);
        edk::host::free(tx_box);
        (commands::COMMANDS[31].func)(&mut ret, 1, &mut tx2);
        assert_eq!({ ret.value.bool_val }, 1);
        (commands::COMMANDS[27].func)(&mut ret, 1, &mut tx2);

        (commands::COMMANDS[1].func)(&mut ret, 1, &mut p2);
        assert!(p2_slot.is_null());
    }
}
