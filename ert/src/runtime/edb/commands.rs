mod mutate;
mod sort_total;

pub use mutate::*;
pub use sort_total::*;

use super::*;

// 10. High-Level `MDataInf` Field Conversion & Command Helpers

pub fn write_mdata_to_field(db: &mut Database, fidx: usize, val: &MDataInf) -> i32 {
    let Some(ft) = db.get_field(fidx).map(|f| f.field_type) else {
        return -61;
    };
    let slot = value::copy_slot(val);
    if slot.dt_data_type == SDT_NULL {
        return db.write_field_raw(fidx, &[], None);
    }

    match ft {
        1 => {
            let v = value::read_i64(&slot) as u8;
            db.write_field_raw(fidx, &[v], None)
        }
        2 => {
            let v = value::read_i64(&slot) as i16;
            db.write_field_raw(fidx, &v.to_le_bytes(), None)
        }
        3 => {
            let v = value::read_i64(&slot) as i32;
            db.write_field_raw(fidx, &v.to_le_bytes(), None)
        }
        4 => {
            let v = value::read_i64(&slot);
            db.write_field_raw(fidx, &v.to_le_bytes(), None)
        }
        5 => {
            let v = value::read_numeric_f64(&slot) as f32;
            db.write_field_raw(fidx, &v.to_le_bytes(), None)
        }
        6 => {
            let v = value::read_numeric_f64(&slot);
            db.write_field_raw(fidx, &v.to_le_bytes(), None)
        }
        7 => {
            let b = if slot.dt_data_type == SDT_BOOL {
                unsafe { slot.value.bool_val != 0 }
            } else {
                value::read_i64(&slot) != 0
            };
            db.write_field_raw(fidx, &[if b { 1 } else { 0 }], None)
        }
        8 => {
            let d = value::read_date(&slot);
            db.write_field_raw(fidx, &d.to_le_bytes(), None)
        }
        9 => {
            let v = if slot.dt_data_type == SDT_SUB_PTR {
                unsafe { slot.value.sub_code_adr as u32 }
            } else {
                value::read_i64(&slot) as u32
            };
            db.write_field_raw(fidx, &v.to_le_bytes(), None)
        }
        10 | 12 => {
            let s = arg_to_text(&slot);
            db.write_field_raw(fidx, s.as_bytes(), None)
        }
        11 => {
            if slot.dt_data_type == SDT_BIN {
                let bytes = unsafe { value::read_bytes(&slot) };
                db.write_field_raw(fidx, bytes, None)
            } else {
                let s = arg_to_text(&slot);
                db.write_field_raw(fidx, s.as_bytes(), None)
            }
        }
        _ => -17,
    }
}

pub fn write_calc_to_field(db: &mut Database, fidx: usize, cv: &CalcVal) -> i32 {
    let Some(ft) = db.get_field(fidx).map(|f| f.field_type) else {
        return -61;
    };
    if cv.data_type == SDT_NULL {
        return db.write_field_raw(fidx, &[], None);
    }
    match ft {
        1 => db.write_field_raw(fidx, &[cv.as_i64() as u8], None),
        2 => db.write_field_raw(fidx, &(cv.as_i64() as i16).to_le_bytes(), None),
        3 => db.write_field_raw(fidx, &(cv.as_i64() as i32).to_le_bytes(), None),
        4 => db.write_field_raw(fidx, &cv.as_i64().to_le_bytes(), None),
        5 => db.write_field_raw(fidx, &(cv.as_f64() as f32).to_le_bytes(), None),
        6 => db.write_field_raw(fidx, &cv.as_f64().to_le_bytes(), None),
        7 => db.write_field_raw(fidx, &[if cv.as_i64() != 0 { 1 } else { 0 }], None),
        8 => {
            let d = if cv.data_type == SDT_DATE_TIME {
                f64::from_bits(cv.raw_i64 as u64)
            } else if cv.data_type == SDT_TEXT {
                datetime::parse_datetime_utf8(&cv.text).unwrap_or(datetime::MIN_OLE_DATE)
            } else {
                cv.as_f64()
            };
            db.write_field_raw(fidx, &d.to_le_bytes(), None)
        }
        9 => db.write_field_raw(fidx, &(cv.as_i64() as u32).to_le_bytes(), None),
        10 | 12 => {
            let s = cv.as_text();
            db.write_field_raw(fidx, s.as_bytes(), None)
        }
        11 => {
            if cv.data_type == SDT_BIN {
                db.write_field_raw(fidx, &cv.bin, None)
            } else {
                let s = cv.as_text();
                db.write_field_raw(fidx, s.as_bytes(), None)
            }
        }
        _ => -17,
    }
}

pub fn read_field_to_mdata(db: &mut Database, fidx: usize, ret: *mut MDataInf) -> i32 {
    let Some(ft) = db.get_field(fidx).map(|f| f.field_type) else {
        return -61;
    };
    let raw = match db.read_field_raw(fidx, None) {
        Ok(v) => v,
        Err(e) => return e,
    };
    match ft {
        1 => value::write_byte(ret, raw.first().copied().unwrap_or(0)),
        2 => value::write_short(ret, if raw.len() >= 2 { rd_i16(&raw, 0) } else { 0 }),
        3 => value::write_int(ret, if raw.len() >= 4 { rd_i32(&raw, 0) } else { 0 }),
        4 => value::write_int64(ret, if raw.len() >= 8 { rd_i64(&raw, 0) } else { 0 }),
        5 => value::write_float(ret, if raw.len() >= 4 { rd_f32(&raw, 0) } else { 0.0 }),
        6 => value::write_double(ret, if raw.len() >= 8 { rd_f64(&raw, 0) } else { 0.0 }),
        7 => value::write_bool(ret, raw.first().copied().unwrap_or(0) != 0),
        8 => value::write_date(
            ret,
            if raw.len() >= 8 {
                rd_f64(&raw, 0)
            } else {
                datetime::MIN_OLE_DATE
            },
        ),
        9 => {
            let adr = if raw.len() >= 4 { rd_u32(&raw, 0) as usize } else { 0 };
            if !ret.is_null() {
                let mut m = MDataInf::zeroed();
                m.dt_data_type = SDT_SUB_PTR;
                m.value.sub_code_adr = adr;
                unsafe { ptr::write_unaligned(ret, m) };
            }
        }
        10 | 12 => {
            let s = String::from_utf8_lossy(&raw);
            value::write_text(ret, &s);
        }
        11 => value::write_bytes(ret, &raw),
        _ => value::write_null(ret),
    }
    0
}

pub fn encode_key_arg(fi: &FieldInf, arg: &MDataInf, out: &mut Vec<u8>) -> bool {
    let slot = value::copy_slot(arg);
    let base = out.len();
    let fsz = edb_field_size(fi.field_type, fi.width);
    if fsz <= 0 {
        return false;
    }
    out.resize(base + (fsz as usize), 0);
    let dst = &mut out[base..];
    match fi.field_type {
        1 => dst[0] = value::read_i64(&slot) as u8,
        2 => dst.copy_from_slice(&(value::read_i64(&slot) as i16).to_le_bytes()),
        3 => dst.copy_from_slice(&(value::read_i64(&slot) as i32).to_le_bytes()),
        4 => dst.copy_from_slice(&value::read_i64(&slot).to_le_bytes()),
        5 => dst.copy_from_slice(&(value::read_numeric_f64(&slot) as f32).to_le_bytes()),
        6 => dst.copy_from_slice(&value::read_numeric_f64(&slot).to_le_bytes()),
        7 => {
            let b = if slot.dt_data_type == SDT_BOOL {
                unsafe { slot.value.bool_val != 0 }
            } else {
                value::read_i64(&slot) != 0
            };
            dst[0] = if b { 1 } else { 0 };
        }
        8 => {
            let d = value::read_date(&slot);
            dst.copy_from_slice(&d.to_le_bytes());
        }
        9 => dst.copy_from_slice(&(value::read_i64(&slot) as u32).to_le_bytes()),
        10 => {
            let s = arg_to_text(&slot);
            let sb = s.as_bytes();
            let cp = sb.len().min(dst.len());
            dst[..cp].copy_from_slice(&sb[..cp]);
        }
        _ => return false,
    }
    true
}

pub(super) fn read_text_array(ary_ptr: *mut c_void) -> Vec<String> {
    let mut out = Vec::new();
    unsafe {
        let Some(hdr) = value::parse_array_header(ary_ptr) else {
            return out;
        };
        let ptrs = hdr.data_ptr as *const *const c_char;
        for k in 0..hdr.total_elems {
            let p = ptr::read_unaligned(ptrs.add(k));
            if !p.is_null() {
                let s = CStr::from_ptr(p).to_string_lossy().into_owned();
                if !s.is_empty() {
                    out.push(s);
                }
            }
        }
    }
    out
}

pub(super) fn read_bool_array(ary_ptr: *mut c_void) -> Vec<bool> {
    let mut out = Vec::new();
    unsafe {
        let Some(hdr) = value::parse_array_header(ary_ptr) else {
            return out;
        };
        let ptrs = hdr.data_ptr as *const i32;
        for k in 0..hdr.total_elems {
            out.push(ptr::read_unaligned(ptrs.add(k)) != 0);
        }
    }
    out
}

pub fn collect_text_or_array_args(args: &[MDataInf], start_idx: usize) -> Vec<String> {
    let mut out = Vec::new();
    for arg in args.iter().skip(start_idx) {
        let slot = value::copy_slot(arg);
        if slot.dt_data_type == SDT_NULL {
            continue;
        }
        if (slot.dt_data_type & DT_IS_ARY) != 0 {
            out.extend(read_text_array(unsafe { slot.value.ary_data }));
        } else if slot.dt_data_type == SDT_TEXT {
            let s = value::read_text_lossy(&slot);
            if !s.is_empty() {
                out.push(s);
            }
        }
    }
    out
}

pub fn collect_selected_fields(
    db: &Database,
    args: &[MDataInf],
    start_idx: usize,
) -> Vec<usize> {
    let mut out = Vec::new();
    let mut specified = false;
    for arg in args.iter().skip(start_idx) {
        let slot = value::copy_slot(arg);
        if slot.dt_data_type == SDT_NULL {
            continue;
        }
        specified = true;
        if (slot.dt_data_type & DT_IS_ARY) != 0 {
            for name in read_text_array(unsafe { slot.value.ary_data }) {
                if let Some(fidx) = db.find_field(&name) {
                    out.push(fidx);
                }
            }
        } else if let Some(fidx) = db.resolve_field(&slot) {
            out.push(fidx);
        }
    }
    if !specified {
        out.extend(0..db.field_count());
    }
    out
}

pub fn copy_selected_records(
    src: &mut Database,
    dst_path: &str,
    field_indices: &[usize],
    record_order: &[i32],
) -> i32 {
    let mut defs = Vec::with_capacity(field_indices.len());
    for &fidx in field_indices {
        if let Some(fi) = src.get_field(fidx) {
            defs.push(CreateFieldInf {
                name: fi.name_str().to_owned(),
                field_type: fi.field_type,
                width: fi.width,
            });
        }
    }
    let st = Database::create(dst_path, &defs);
    if st != 0 {
        return st;
    }
    if record_order.is_empty() {
        return 0;
    }
    let mut dst = Database::default();
    let st = dst.open(dst_path, "", false, 1, "", &[]);
    if st != 0 {
        return st;
    }
    for &r in record_order {
        let st = dst.append_blank();
        if st != 0 {
            return st;
        }
        for (k, &src_fidx) in field_indices.iter().enumerate() {
            let raw = match src.read_field_raw(src_fidx, Some(r)) {
                Ok(v) => v,
                Err(e) => return e,
            };
            let st = dst.write_field_raw(k, &raw, None);
            if st != 0 {
                return st;
            }
        }
    }
    dst.flush();
    0
}

// 11. Re-entrancy-Safe High-Level Command Implementations
//     (Mutex is ALWAYS released across `eval_where` / `eval_calc` callbacks!)

#[derive(Copy, Clone, PartialEq, Eq)]
pub enum AggMode {
    Avg,
    Sum,
    Max,
    Min,
    MaxTime,
    MinTime,
}

pub fn run_aggregate(mode: AggMode, ret: *mut MDataInf, args: &[MDataInf]) {
    let is_time = matches!(mode, AggMode::MaxTime | AggMode::MinTime);
    if is_time {
        value::write_date(ret, datetime::MIN_OLE_DATE);
    } else {
        value::write_double(ret, 0.0);
    }

    let Some(calc_arg) = value::arg_at(args, 0) else {
        with_workspace(|ws| ws.set_error(-1));
        return;
    };
    let where_arg = value::arg_at(args, 1).filter(|s| s.dt_data_type != SDT_NULL);

    let Some((db_id, saved, total)) = with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return None;
        };
        let id = db.id();
        let saved = db.current_record();
        let total = db.record_count();
        Some((id, saved, total))
    }) else {
        return;
    };

    let mut acc = 0.0f64;
    let mut best = 0.0f64;
    let mut best_rec: Option<i32> = None;
    let mut matched = 0i64;

    for r in 0..total {
        let alive = with_workspace(|ws| {
            if let Some(db) = ws.db_by_id_mut(db_id) {
                db.set_current_record(r);
                true
            } else {
                false
            }
        });
        if !alive {
            break;
        }
        if where_arg.is_some() && !eval_where(where_arg) {
            continue;
        }
        let Some(cv) = eval_calc(Some(calc_arg)) else {
            continue;
        };
        let v = cv.as_f64();
        if matched == 0 {
            best = v;
            best_rec = Some(r);
        } else {
            match mode {
                AggMode::Max if v > best => {
                    best = v;
                    best_rec = Some(r);
                }
                AggMode::Min if v < best => {
                    best = v;
                    best_rec = Some(r);
                }
                AggMode::MaxTime
                    if datetime::ole_to_linear(v) > datetime::ole_to_linear(best) =>
                {
                    best = v;
                    best_rec = Some(r);
                }
                AggMode::MinTime
                    if datetime::ole_to_linear(v) < datetime::ole_to_linear(best) =>
                {
                    best = v;
                    best_rec = Some(r);
                }
                _ => {}
            }
        }
        acc += v;
        matched += 1;
    }

    with_workspace(|ws| {
        if let Some(db) = ws.db_by_id_mut(db_id) {
            let final_rec = match mode {
                AggMode::Max | AggMode::Min | AggMode::MaxTime | AggMode::MinTime => {
                    best_rec.unwrap_or(saved)
                }
                AggMode::Avg | AggMode::Sum => saved,
            };
            db.set_current_record(final_rec);
        }
        ws.set_error(0);
    });

    if matched == 0 {
        return;
    }
    match mode {
        AggMode::Avg => value::write_double(ret, acc / (matched as f64)),
        AggMode::Sum => value::write_double(ret, acc),
        AggMode::Max | AggMode::Min => value::write_double(ret, best),
        AggMode::MaxTime | AggMode::MinTime => value::write_date(ret, best),
    }
}

pub fn run_count(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_int(ret, 0);
    let where_arg = value::arg_at(args, 0).filter(|s| s.dt_data_type != SDT_NULL);

    let Some((db_id, saved, total)) = with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return None;
        };
        Some((db.id(), db.current_record(), db.record_count()))
    }) else {
        return;
    };

    let mut matched = 0i32;
    for r in 0..total {
        let alive = with_workspace(|ws| {
            if let Some(db) = ws.db_by_id_mut(db_id) {
                db.set_current_record(r);
                true
            } else {
                false
            }
        });
        if !alive {
            break;
        }
        if where_arg.is_none() || eval_where(where_arg) {
            matched += 1;
        }
    }

    with_workspace(|ws| {
        if let Some(db) = ws.db_by_id_mut(db_id) {
            db.set_current_record(saved);
        }
        ws.set_error(0);
    });
    value::write_int(ret, matched);
}

pub fn run_copy_struct_to(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let dst_path = value::arg_text(args, 0);
    if dst_path.is_empty() {
        with_workspace(|ws| ws.set_error(-3));
        return;
    }
    let err = with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return -67;
        };
        let fids = collect_selected_fields(db, args, 1);
        let st = copy_selected_records(db, dst_path, &fids, &[]);
        ws.set_error(st);
        st
    });
    value::write_bool(ret, err == 0);
}

pub fn run_copy_to(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let dst_path = value::arg_text(args, 0).to_owned();
    if dst_path.is_empty() {
        with_workspace(|ws| ws.set_error(-3));
        return;
    }
    let where_arg = value::arg_at(args, 1).filter(|s| s.dt_data_type != SDT_NULL);

    let Some((db_id, saved, total, fids)) = with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return None;
        };
        let fids = collect_selected_fields(db, args, 2);
        Some((db.id(), db.current_record(), db.record_count(), fids))
    }) else {
        return;
    };

    let mut recs = Vec::new();
    for r in 0..total {
        let alive = with_workspace(|ws| {
            if let Some(db) = ws.db_by_id_mut(db_id) {
                db.set_current_record(r);
                true
            } else {
                false
            }
        });
        if !alive {
            break;
        }
        if where_arg.is_none() || eval_where(where_arg) {
            recs.push(r);
        }
    }

    let err = with_workspace(|ws| {
        let Some(db) = ws.db_by_id_mut(db_id) else {
            ws.set_error(-67);
            return -67;
        };
        db.set_current_record(saved);
        let st = copy_selected_records(db, &dst_path, &fids, &recs);
        ws.set_error(st);
        st
    });
    value::write_bool(ret, err == 0);
}
