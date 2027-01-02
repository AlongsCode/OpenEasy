use core::ffi::{c_char, CStr};
use core::ptr;
use crate::runtime::{datetime, edb, value};
use edk::abi::*;

pub(crate) fn create_db_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        edb::with_workspace(|ws| ws.set_error(-16));
        return;
    }
    let path = value::arg_text(args, 0);
    let ary_ptr = value::read_array_data_ptr(&args[1]);
    if path.is_empty() || ary_ptr.is_null() {
        edb::with_workspace(|ws| ws.set_error(-16));
        return;
    }

    #[repr(C)]
    struct EFieldStruct {
        name: *const c_char,
        field_type: i32,
        width: i32,
    }

    let mut defs = Vec::new();
    unsafe {
        let Some(hdr) = value::parse_array_header(ary_ptr) else {
            edb::with_workspace(|ws| ws.set_error(-16));
            return;
        };
        let elems = hdr.data_ptr as *const *const EFieldStruct;
        defs.reserve(hdr.total_elems);
        for i in 0..hdr.total_elems {
            let e = ptr::read_unaligned(elems.add(i));
            if e.is_null() {
                defs.push(edb::CreateFieldInf {
                    name: String::new(),
                    field_type: 0,
                    width: 0,
                });
            } else {
                let ef = ptr::read_unaligned(e);
                let name = if ef.name.is_null() {
                    String::new()
                } else {
                    CStr::from_ptr(ef.name).to_string_lossy().into_owned()
                };
                defs.push(edb::CreateFieldInf {
                    name,
                    field_type: ef.field_type,
                    width: ef.width,
                });
            }
        }
    }

    let err = edb::Database::create(path, &defs);
    edb::with_workspace(|ws| ws.set_error(err));
    value::write_bool(ret, err == 0);
}

pub(crate) fn use_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_use_or_ruse(ret, args, false);
}

pub(crate) fn ruse_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    edb::run_use_or_ruse(ret, args, true);
}

pub(crate) fn select_db(arg1: &str) -> bool {
    edb::with_workspace(|ws| {
        let err = ws.select_db(arg1);
        ws.set_error(err);
        err == 0
    })
}

pub(crate) fn cur_dbf() -> String {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        ws.cur_db()
            .map(|d| d.display_name().to_owned())
            .unwrap_or_default()
    })
}

pub(crate) fn close_dbf(arg1: Option<&str>) {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        ws.close_db(arg1.unwrap_or(""));
    });
}

pub(crate) fn close_all() {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        ws.close_all();
    });
}

pub(crate) fn get_dbf_path() -> String {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        ws.cur_db()
            .map(|d| d.file_path().to_owned())
            .unwrap_or_default()
    })
}

pub(crate) fn rec_count() -> i32 {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return 0;
        };
        match db.read_counts() {
            Ok((cnt, _)) => {
                ws.set_error(0);
                cnt
            }
            Err(e) => {
                ws.set_error(e);
                0
            }
        }
    })
}

pub(crate) fn date_created() -> edk::DateTime {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return edk::DateTime(datetime::MIN_OLE_DATE);
        };
        let d = db.created_date();
        ws.set_error(0);
        edk::DateTime(d)
    })
}

pub(crate) fn field_count() -> i32 {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return 0;
        };
        let n = db.field_count() as i32;
        ws.set_error(0);
        n
    })
}

pub(crate) fn get_field_name_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    let name = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return String::new();
        };
        let Some(arg0) = args.first() else {
            ws.set_error(-61);
            return String::new();
        };
        let Some(idx) = db.resolve_field(arg0) else {
            ws.set_error(-61);
            return String::new();
        };
        let Some(fi) = db.get_field(idx) else {
            ws.set_error(-61);
            return String::new();
        };
        let s = fi.name_str().to_owned();
        ws.set_error(0);
        s
    });
    value::write_text(ret, &name);
}

pub(crate) fn modi_field_name_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let new_name = value::arg_text(args, 1);
    let err = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return -67;
        };
        let Some(arg0) = args.first() else {
            ws.set_error(-61);
            return -61;
        };
        let Some(idx) = db.resolve_field(arg0) else {
            ws.set_error(-61);
            return -61;
        };
        let st = db.modify_field_name(idx, new_name);
        ws.set_error(st);
        st
    });
    value::write_bool(ret, err == 0);
}

pub(crate) fn get_field_type_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    let ft = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return 0;
        };
        let Some(arg0) = args.first() else {
            ws.set_error(-61);
            return 0;
        };
        let Some(idx) = db.resolve_field(arg0) else {
            ws.set_error(-61);
            return 0;
        };
        let Some(fi) = db.get_field(idx) else {
            ws.set_error(-61);
            return 0;
        };
        let ft = fi.field_type;
        ws.set_error(0);
        ft
    });
    value::write_int(ret, ft);
}

pub(crate) fn field_size_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    let sz = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return 0;
        };
        let Some(arg0) = args.first() else {
            ws.set_error(-61);
            return 0;
        };
        let Some(idx) = db.resolve_field(arg0) else {
            ws.set_error(-61);
            return 0;
        };
        let Some(fi) = db.get_field(idx) else {
            ws.set_error(-61);
            return 0;
        };
        let sz = edb::edb_field_size(fi.field_type, fi.width);
        ws.set_error(0);
        sz
    });
    value::write_int(ret, sz);
}

pub(crate) fn create_index_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 5 {
        edb::with_workspace(|ws| ws.set_error(-16));
        return;
    }
    let path = value::arg_text(args, 0);
    if path.is_empty() {
        edb::with_workspace(|ws| ws.set_error(-16));
        return;
    }
    let key_type = value::arg_i32(args, 1, 1);
    let key_opts = value::arg_i32(args, 2, 0) as u32;
    let page_units = value::arg_i32(args, 3, 1);
    let fields = edb::collect_text_or_array_args(args, 4);
    let err = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return -67;
        };
        let st = db.create_and_open_index(path, &fields, key_type, key_opts, page_units);
        ws.set_error(st);
        st
    });
    value::write_bool(ret, err == 0);
}

pub(crate) fn set_index_to(arg1: &str) -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        let ok = db.set_current_index(arg1);
        ws.set_error(if ok { 0 } else { -68 });
        ok
    })
}

pub(crate) fn cur_ndx() -> String {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return String::new();
        };
        let n = db.current_index_name();
        ws.set_error(0);
        n
    })
}

pub(crate) fn reindex() -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        let ci = db.current_index();
        let err = if ci < 0 {
            -69
        } else {
            db.recreate_index(ci as usize, false)
        };
        ws.set_error(err);
        err == 0
    })
}

pub(crate) fn get_index_count() -> i32 {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return 0;
        };
        let n = db.index_count() as i32;
        ws.set_error(0);
        n
    })
}

pub(crate) fn get_index_name(arg1: i32) -> String {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return String::new();
        };
        let name = if arg1 <= 0 {
            String::new()
        } else {
            db.get_index_name((arg1 - 1) as usize)
        };
        ws.set_error(if name.is_empty() { -68 } else { 0 });
        name
    })
}

pub(crate) fn get_index_field(arg1: i32) -> Vec<String> {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return Vec::new();
        };
        let fields = if arg1 <= 0 {
            Vec::new()
        } else {
            db.get_index_fields((arg1 - 1) as usize)
        };
        ws.set_error(0);
        fields
    })
}

pub(crate) fn set_lock_timeout(arg1: Option<i32>) {
    edb::with_workspace(|ws| {
        let sec = arg1.unwrap_or(0);
        let ms = if sec < 0 {
            -1
        } else {
            sec.saturating_mul(1000)
        };
        ws.set_lock_timeout_ms(ms);
    });
}

pub(crate) fn unlock_dbf() -> bool {
    edb::with_workspace(|ws| {
        let err = ws
            .cur_db_mut()
            .map(|db| db.unlock(edb::LockTarget::Database))
            .unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

pub(crate) fn unlock_count() -> bool {
    edb::with_workspace(|ws| {
        let err = ws
            .cur_db_mut()
            .map(|db| db.unlock(edb::LockTarget::RecordCount))
            .unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

pub(crate) fn lock_rec(arg1: edk::Variadic<'_, i32>) -> bool {
    edb::lock_current(arg1.iter().map(edb::LockTarget::Record))
}

pub(crate) fn unlock_rec(arg1: edk::Variadic<'_, i32>) -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        for rec_1based in arg1.iter() {
            let err = db.unlock(edb::LockTarget::Record(rec_1based));
            if err != 0 {
                ws.set_error(err);
                return false;
            }
        }
        ws.set_error(0);
        true
    })
}

pub(crate) fn unlock_all() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.unlock_all()).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}
