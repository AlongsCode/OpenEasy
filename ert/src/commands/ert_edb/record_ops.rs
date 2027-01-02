use crate::runtime::{edb, value};
use edk::abi::*;

pub(crate) fn avg_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_aggregate(edb::AggMode::Avg, ret, args);
}

pub(crate) fn sum_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_aggregate(edb::AggMode::Sum, ret, args);
}

pub(crate) fn max_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_aggregate(edb::AggMode::Max, ret, args);
}

pub(crate) fn min_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_aggregate(edb::AggMode::Min, ret, args);
}

pub(crate) fn max_time_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_aggregate(edb::AggMode::MaxTime, ret, args);
}

pub(crate) fn min_time_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_aggregate(edb::AggMode::MinTime, ret, args);
}

pub(crate) fn count_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_count(ret, args);
}

pub(crate) fn copy_struct_to_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_copy_struct_to(ret, args);
}

pub(crate) fn copy_to_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_copy_to(ret, args);
}

pub(crate) fn calc_sort_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_calc_sort(ret, args);
}

pub(crate) fn sort_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_sort(ret, args);
}

pub(crate) fn total_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_total(ret, args);
}

pub(crate) fn append_from_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_append_from(ret, args);
}

pub(crate) fn append_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let err = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return -67;
        };
        let st = db.append_blank();
        if st != 0 {
            ws.set_error(st);
            return st;
        }
        let n = args.len().min(db.field_count());
        for (i, arg) in args.iter().enumerate().take(n) {
            if value::arg_type(arg) == SDT_NULL {
                continue;
            }
            let st = edb::write_mdata_to_field(db, i, arg);
            if st != 0 {
                ws.set_error(st);
                return st;
            }
        }
        ws.set_error(0);
        0
    });
    value::write_bool(ret, err == 0);
}

pub(crate) fn append_blank() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.append_blank()).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

pub(crate) fn replace_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_replace(ret, args);
}

pub(crate) fn modify_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let err = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return -67;
        };
        let n = args.len().min(db.field_count());
        for (i, arg) in args.iter().enumerate().take(n) {
            if value::arg_type(arg) == SDT_NULL {
                continue;
            }
            let st = edb::write_mdata_to_field(db, i, arg);
            if st != 0 {
                ws.set_error(st);
                return st;
            }
        }
        ws.set_error(0);
        0
    });
    value::write_bool(ret, err == 0);
}

pub(crate) fn delete_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_delete_or_recall(ret, args, true);
}

pub(crate) fn is_deleted() -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        match db.is_deleted() {
            Ok(del) => {
                ws.set_error(0);
                del
            }
            Err(e) => {
                ws.set_error(e);
                false
            }
        }
    })
}

pub(crate) fn recall_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_delete_or_recall(ret, args, false);
}

pub(crate) fn pack() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.pack()).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

pub(crate) fn zap() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.zap()).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

pub(crate) fn rd_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return;
        };
        let Some(arg0) = args.first() else {
            ws.set_error(-61);
            return;
        };
        let Some(fidx) = db.resolve_field(arg0) else {
            ws.set_error(-61);
            return;
        };
        let err = edb::read_field_to_mdata(db, fidx, ret);
        ws.set_error(err);
    });
}

pub(crate) fn wrt_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let err = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return -67;
        };
        let Some(arg0) = args.first() else {
            ws.set_error(-61);
            return -61;
        };
        let Some(fidx) = db.resolve_field(arg0) else {
            ws.set_error(-61);
            return -61;
        };
        let null_val = MDataInf::zeroed();
        let val = args.get(1).unwrap_or(&null_val);
        let st = edb::write_mdata_to_field(db, fidx, val);
        ws.set_error(st);
        st
    });
    value::write_bool(ret, err == 0);
}

pub(crate) fn read_field_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    let db_name = value::arg_text(args, 1);
    edb::with_workspace(|ws| {
        let db = if !db_name.is_empty() {
            ws.find_db_mut(db_name)
        } else {
            ws.cur_db_mut()
        };
        let Some(db) = db else {
            ws.set_error(if !db_name.is_empty() { -66 } else { -67 });
            return;
        };
        let Some(arg0) = args.first() else {
            ws.set_error(-61);
            return;
        };
        let Some(fidx) = db.resolve_field(arg0) else {
            ws.set_error(-61);
            return;
        };
        let err = edb::read_field_to_mdata(db, fidx, ret);
        ws.set_error(err);
    });
}

pub(crate) fn write_field_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let db_name = value::arg_text(args, 1);
    let err = edb::with_workspace(|ws| {
        let db = if !db_name.is_empty() {
            ws.find_db_mut(db_name)
        } else {
            ws.cur_db_mut()
        };
        let Some(db) = db else {
            let e = if !db_name.is_empty() { -66 } else { -67 };
            ws.set_error(e);
            return e;
        };
        let Some(arg0) = args.first() else {
            ws.set_error(-61);
            return -61;
        };
        let Some(fidx) = db.resolve_field(arg0) else {
            ws.set_error(-61);
            return -61;
        };
        let null_val = MDataInf::zeroed();
        let val = args.get(2).unwrap_or(&null_val);
        let st = edb::write_mdata_to_field(db, fidx, val);
        ws.set_error(st);
        st
    });
    value::write_bool(ret, err == 0);
}

pub(crate) fn append_bin_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let err = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return -67;
        };
        let Some(arg0) = args.first() else {
            ws.set_error(-61);
            return -61;
        };
        let Some(fidx) = db.resolve_field(arg0) else {
            ws.set_error(-61);
            return -61;
        };
        for chunk in args.iter().skip(1) {
            let bytes = unsafe { value::read_bytes(chunk) };
            let st = db.append_memo_or_bin(fidx, bytes, false);
            if st != 0 {
                ws.set_error(st);
                return st;
            }
        }
        ws.set_error(0);
        0
    });
    value::write_bool(ret, err == 0);
}

pub(crate) fn append_memo_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let err = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return -67;
        };
        let Some(arg0) = args.first() else {
            ws.set_error(-61);
            return -61;
        };
        let Some(fidx) = db.resolve_field(arg0) else {
            ws.set_error(-61);
            return -61;
        };
        for chunk in args.iter().skip(1) {
            let text = unsafe { value::read_text(chunk) };
            let st = db.append_memo_or_bin(fidx, text.as_bytes(), true);
            if st != 0 {
                ws.set_error(st);
                return st;
            }
        }
        ws.set_error(0);
        0
    });
    value::write_bool(ret, err == 0);
}
