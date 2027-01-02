use crate::runtime::{edb, value};
use edk::abi::*;

pub(crate) fn seek_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let err = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return -67;
        };
        let Some(desc) = db.cur_index_desc().cloned() else {
            ws.set_error(-69);
            return -69;
        };
        if args.len() != desc.field_count as usize {
            ws.set_error(-73);
            return -73;
        }
        let mut kbuf = Vec::with_capacity(desc.key_bytes as usize);
        for (i, arg) in args.iter().enumerate() {
            let Some(fi) = db.get_field(desc.field_indexes[i] as usize) else {
                ws.set_error(-73);
                return -73;
            };
            if !edb::encode_key_arg(fi, arg, &mut kbuf) {
                ws.set_error(-73);
                return -73;
            }
        }
        let st = db.seek_current_index(&kbuf);
        ws.set_error(st);
        st
    });
    value::write_bool(ret, err == 0);
}

pub(crate) fn locate_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_locate(ret, args);
}

pub(crate) fn go_top() {
    edb::with_workspace(|ws| {
        if let Some(db) = ws.cur_db_mut() {
            db.go_top();
            ws.set_error(0);
        } else {
            ws.set_error(-67);
        }
    });
}

pub(crate) fn go_bottom() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.go_bottom()).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

pub(crate) fn skip(arg1: Option<i32>) -> bool {
    edb::with_workspace(|ws| {
        let delta = arg1.unwrap_or(1);
        let err = ws.cur_db_mut().map(|db| db.skip(delta)).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

pub(crate) fn rec_no() -> i32 {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return 0;
        };
        let cnt = db.record_count();
        let cur = db.current_record();
        ws.set_error(0);
        if cnt == 0 || cur < 0 {
            0
        } else if cur >= cnt {
            cnt + 1
        } else {
            cur + 1
        }
    })
}

pub(crate) fn goto_rec(arg1: i32) -> bool {
    edb::with_workspace(|ws| {
        let err = ws
            .cur_db_mut()
            .map(|db| db.goto_rec(arg1 - 1))
            .unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

pub(crate) fn get_bookmark() -> i32 {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return 0;
        };
        match db.read_bookmark() {
            Ok(bm) => {
                ws.set_error(0);
                bm
            }
            Err(e) => {
                ws.set_error(e);
                0
            }
        }
    })
}

pub(crate) fn is_rec_exist(arg1: i32) -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        let found = db.find_bookmark(arg1).is_some();
        ws.set_error(0);
        found
    })
}

pub(crate) fn goto_bookmark(arg1: i32) -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        if let Some(rec) = db.find_bookmark(arg1) {
            db.set_current_record(rec);
            ws.set_error(0);
            true
        } else {
            ws.set_error(-70);
            false
        }
    })
}

pub(crate) fn is_bof() -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return true;
        };
        let v = db.is_bof();
        ws.set_error(0);
        v
    })
}

pub(crate) fn is_eof() -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return true;
        };
        let v = db.is_eof();
        ws.set_error(0);
        v
    })
}

pub(crate) fn flush() {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        if let Some(db) = ws.cur_db_mut() {
            db.flush();
        }
    });
}

pub(crate) fn flush_all() {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        ws.flush_all();
    });
}

pub(crate) fn set_password(arg1: Option<&str>) -> bool {
    edb::with_workspace(|ws| {
        let pwd = arg1.unwrap_or("");
        let err = ws.cur_db_mut().map(|db| db.set_password(pwd)).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

pub(crate) fn copy_password(arg1: &str) -> bool {
    edb::with_workspace(|ws| {
        let err = ws.copy_password_from_name(arg1);
        ws.set_error(err);
        err == 0
    })
}
