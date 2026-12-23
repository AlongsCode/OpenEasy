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
        4 => {
            let v = if raw.len() >= 8 {
                i64::from_le_bytes(raw[..8].try_into().unwrap())
            } else {
                0
            };
            value::write_int64(ret, v);
        }
        5 => {
            let v = if raw.len() >= 4 {
                f32::from_le_bytes(raw[..4].try_into().unwrap())
            } else {
                0.0
            };
            value::write_float(ret, v);
        }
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

pub fn run_calc_sort(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let dst_path = value::arg_text(args, 0).to_owned();
    if dst_path.is_empty() || args.len() < 2 {
        with_workspace(|ws| ws.set_error(-3));
        return;
    }
    let expr_arg = value::copy_slot(&args[1]);
    let asc = value::arg_bool(args, 2, true);
    let where_arg = value::arg_at(args, 3).filter(|s| s.dt_data_type != SDT_NULL);

    let Some((db_id, saved, total, fids)) = with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return None;
        };
        let fids = collect_selected_fields(db, args, 4);
        Some((db.id(), db.current_record(), db.record_count(), fids))
    }) else {
        return;
    };

    struct RowKey {
        rec: i32,
        is_text: bool,
        num: f64,
        txt: String,
    }
    let mut rows = Vec::new();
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
        let cv = eval_calc(Some(expr_arg)).unwrap_or_default();
        rows.push(RowKey {
            rec: r,
            is_text: cv.data_type == SDT_TEXT,
            num: cv.as_f64(),
            txt: cv.text,
        });
    }

    rows.sort_by(|a, b| {
        let ord = if a.is_text && b.is_text {
            a.txt.cmp(&b.txt)
        } else {
            a.num.partial_cmp(&b.num).unwrap_or(Ordering::Equal)
        };
        if asc {
            ord
        } else {
            ord.reverse()
        }
    });
    let order: Vec<i32> = rows.into_iter().map(|rk| rk.rec).collect();

    let err = with_workspace(|ws| {
        let Some(db) = ws.db_by_id_mut(db_id) else {
            ws.set_error(-67);
            return -67;
        };
        db.set_current_record(saved);
        let st = copy_selected_records(db, &dst_path, &fids, &order);
        ws.set_error(st);
        st
    });
    value::write_bool(ret, err == 0);
}

pub fn run_sort(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let dst_path = value::arg_text(args, 0).to_owned();
    if dst_path.is_empty() || args.len() < 2 {
        with_workspace(|ws| ws.set_error(-3));
        return;
    }

    let setup = with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return Err(-67);
        };
        let s1 = value::copy_slot(&args[1]);
        let mut sort_fids = Vec::new();
        if (s1.dt_data_type & DT_IS_ARY) != 0 {
            for name in read_text_array(unsafe { s1.value.ary_data }) {
                let Some(fi) = db.find_field(&name) else {
                    ws.set_error(-40);
                    return Err(-40);
                };
                sort_fids.push(fi);
            }
        } else {
            let Some(fi) = db.resolve_field(&s1) else {
                ws.set_error(-40);
                return Err(-40);
            };
            sort_fids.push(fi);
        }
        if sort_fids.is_empty() {
            ws.set_error(-40);
            return Err(-40);
        }

        let mut dirs = vec![true; sort_fids.len()];
        if let Some(s2) = value::arg_at(args, 2).filter(|s| s.dt_data_type != SDT_NULL) {
            if (s2.dt_data_type & DT_IS_ARY) != 0 {
                let av = read_bool_array(unsafe { s2.value.ary_data });
                for (k, &v) in av.iter().enumerate().take(dirs.len()) {
                    dirs[k] = v;
                }
            } else {
                dirs.fill(value::read_bool(&s2));
            }
        }

        let out_fids = collect_selected_fields(db, args, 4);
        let sort_defs: Vec<FieldInf> = sort_fids
            .iter()
            .map(|&fi| db.get_field(fi).unwrap().clone())
            .collect();
        Ok((
            db.id(),
            db.current_record(),
            db.record_count(),
            sort_fids,
            sort_defs,
            dirs,
            out_fids,
        ))
    });

    let Ok((db_id, saved, total, sort_fids, sort_defs, dirs, out_fids)) = setup else {
        return;
    };
    let where_arg = value::arg_at(args, 3).filter(|s| s.dt_data_type != SDT_NULL);

    struct RowData {
        rec: i32,
        keys: Vec<Vec<u8>>,
    }
    let mut rows = Vec::new();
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
        let keys = with_workspace(|ws| {
            let mut ks = Vec::with_capacity(sort_fids.len());
            if let Some(db) = ws.db_by_id_mut(db_id) {
                for &fi in &sort_fids {
                    ks.push(db.read_field_raw(fi, Some(r)).unwrap_or_default());
                }
            }
            ks
        });
        rows.push(RowData { rec: r, keys });
    }

    rows.sort_by(|a, b| {
        for k in 0..sort_defs.len() {
            let fi = &sort_defs[k];
            let ord = if fi.field_type == 11 {
                Ordering::Equal
            } else if fi.field_type == 10 || fi.field_type == 12 {
                a.keys[k].cmp(&b.keys[k])
            } else if !a.keys[k].is_empty() && !b.keys[k].is_empty() {
                compare_field_bytes(fi, &a.keys[k], &b.keys[k])
            } else {
                Ordering::Equal
            };
            if ord != Ordering::Equal {
                return if dirs[k] { ord } else { ord.reverse() };
            }
        }
        Ordering::Equal
    });

    let order: Vec<i32> = rows.into_iter().map(|rd| rd.rec).collect();
    let err = with_workspace(|ws| {
        let Some(db) = ws.db_by_id_mut(db_id) else {
            ws.set_error(-67);
            return -67;
        };
        db.set_current_record(saved);
        let st = copy_selected_records(db, &dst_path, &out_fids, &order);
        ws.set_error(st);
        st
    });
    value::write_bool(ret, err == 0);
}

pub fn run_total(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let dst_path = value::arg_text(args, 0).to_owned();
    if dst_path.is_empty() || args.len() < 2 {
        with_workspace(|ws| ws.set_error(-3));
        return;
    }

    // Official Easy Language constants (`src/constants.rs`):
    // 1 = #取平均值, 2 = #求和 (default when omitted), 3 = #取最大值, 4 = #取最小值
    let method = value::arg_i32(args, 2, 2);
    let where_arg = value::arg_at(args, 3).filter(|s| s.dt_data_type != SDT_NULL);

    let setup = with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return Err(-67);
        };
        let s1 = value::copy_slot(&args[1]);
        let mut key_fids = Vec::new();
        if (s1.dt_data_type & DT_IS_ARY) != 0 {
            for name in read_text_array(unsafe { s1.value.ary_data }) {
                let Some(fi) = db.find_field(&name) else {
                    ws.set_error(-40);
                    return Err(-40);
                };
                key_fids.push(fi);
            }
        } else {
            let Some(fi) = db.resolve_field(&s1) else {
                ws.set_error(-40);
                return Err(-40);
            };
            key_fids.push(fi);
        }
        if key_fids.is_empty() {
            ws.set_error(-40);
            return Err(-40);
        }

        let agg_fids = collect_selected_fields(db, args, 4);
        let mut out_fids = key_fids.clone();
        let mut is_key = vec![true; key_fids.len()];
        for f in agg_fids {
            if !out_fids.contains(&f) {
                out_fids.push(f);
                is_key.push(false);
            }
        }
        let out_defs: Vec<FieldInf> = out_fids
            .iter()
            .map(|&fi| db.get_field(fi).unwrap().clone())
            .collect();
        Ok((
            db.id(),
            db.current_record(),
            db.record_count(),
            key_fids,
            out_fids,
            is_key,
            out_defs,
        ))
    });

    let Ok((db_id, saved, total, key_fids, out_fids, is_key, out_defs)) = setup else {
        return;
    };

    fn read_as_double(ft: i32, raw: &[u8]) -> f64 {
        if raw.is_empty() {
            return 0.0;
        }
        match ft {
            1 => raw[0] as f64,
            2 if raw.len() >= 2 => rd_i16(raw, 0) as f64,
            3 if raw.len() >= 4 => rd_i32(raw, 0) as f64,
            4 if raw.len() >= 8 => i64::from_le_bytes(raw[..8].try_into().unwrap()) as f64,
            5 if raw.len() >= 4 => f32::from_le_bytes(raw[..4].try_into().unwrap()) as f64,
            6 if raw.len() >= 8 => rd_f64(raw, 0),
            _ => 0.0,
        }
    }

    struct GroupAcc {
        first_rec: i32,
        count: i64,
        vals: Vec<f64>,
    }
    let mut groups: BTreeMap<Vec<u8>, GroupAcc> = BTreeMap::new();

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
        let row_info = with_workspace(|ws| {
            let db = ws.db_by_id_mut(db_id)?;
            let mut gkey = Vec::new();
            for &kf in &key_fids {
                let raw = db.read_field_raw(kf, Some(r)).unwrap_or_default();
                gkey.extend_from_slice(&(raw.len() as u32).to_le_bytes());
                gkey.extend_from_slice(&raw);
            }
            let mut vals = vec![0.0f64; out_fids.len()];
            for (k, &fidx) in out_fids.iter().enumerate() {
                if is_key[k] {
                    continue;
                }
                let ft = out_defs[k].field_type;
                if (1..=6).contains(&ft) {
                    let raw = db.read_field_raw(fidx, Some(r)).unwrap_or_default();
                    vals[k] = read_as_double(ft, &raw);
                }
            }
            Some((gkey, vals))
        });
        let Some((gkey, row_vals)) = row_info else {
            break;
        };

        let acc = groups.entry(gkey).or_insert_with(|| GroupAcc {
            first_rec: r,
            count: 0,
            vals: vec![0.0; out_fids.len()],
        });
        for k in 0..out_fids.len() {
            if is_key[k] || !(1..=6).contains(&out_defs[k].field_type) {
                continue;
            }
            let v = row_vals[k];
            if acc.count == 0 {
                acc.vals[k] = v;
            } else if method == 1 || method == 2 {
                acc.vals[k] += v;
            } else if method == 3 {
                acc.vals[k] = acc.vals[k].max(v);
            } else if method == 4 {
                acc.vals[k] = acc.vals[k].min(v);
            }
        }
        acc.count += 1;
    }

    let err = with_workspace(|ws| {
        if let Some(db) = ws.db_by_id_mut(db_id) {
            db.set_current_record(saved);
        }
        let mut defs = Vec::with_capacity(out_defs.len());
        for (k, fi) in out_defs.iter().enumerate() {
            let t = if !is_key[k] && method == 1 && (1..=6).contains(&fi.field_type) {
                6 // promote to double when averaging
            } else {
                fi.field_type
            };
            defs.push(CreateFieldInf {
                name: fi.name_str().to_owned(),
                field_type: t,
                width: fi.width,
            });
        }
        let st = Database::create(&dst_path, &defs);
        if st != 0 {
            ws.set_error(st);
            return st;
        }
        let mut dst = Database::default();
        let st = dst.open(&dst_path, "", false, 1, "", &[]);
        if st != 0 {
            ws.set_error(st);
            return st;
        }

        let Some(db) = ws.db_by_id_mut(db_id) else {
            ws.set_error(-67);
            return -67;
        };
        for acc in groups.values() {
            let st = dst.append_blank();
            if st != 0 {
                ws.set_error(st);
                return st;
            }
            for k in 0..out_fids.len() {
                let ft = out_defs[k].field_type;
                if is_key[k] || !(1..=6).contains(&ft) {
                    // Note: official doc says memo/bin fields are not copied in total,
                    // but copying non-numeric non-memo fields (text/bool/date) keeps key & metadata intact.
                    if ft == 11 || ft == 12 {
                        continue;
                    }
                    let raw = db.read_field_raw(out_fids[k], Some(acc.first_rec)).unwrap_or_default();
                    let _ = dst.write_field_raw(k, &raw, None);
                } else {
                    let final_v = if method == 1 && acc.count > 0 {
                        acc.vals[k] / (acc.count as f64)
                    } else {
                        acc.vals[k]
                    };
                    let mut m = MDataInf::zeroed();
                    m.dt_data_type = SDT_DOUBLE;
                    m.value.double_val = final_v;
                    let _ = write_mdata_to_field(&mut dst, k, &m);
                }
            }
        }
        dst.flush();
        ws.set_error(0);
        0
    });
    value::write_bool(ret, err == 0);
}

pub fn run_append_from(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let src_name = value::arg_text(args, 0).to_owned();
    if src_name.is_empty() {
        with_workspace(|ws| ws.set_error(-3));
        return;
    }
    let where_arg = value::arg_at(args, 1).filter(|s| s.dt_data_type != SDT_NULL);

    let setup = with_workspace(|ws| {
        let Some(dst_idx) = ws.current else {
            ws.set_error(-67);
            return Err(-67);
        };
        let dst_id = ws.dbs[dst_idx].id();
        let dst_fids = collect_selected_fields(&ws.dbs[dst_idx], args, 2);
        let dst_names: Vec<(usize, String)> = dst_fids
            .iter()
            .filter_map(|&df| {
                ws.dbs[dst_idx]
                    .get_field(df)
                    .map(|f| (df, f.name_str().to_owned()))
            })
            .collect();

        if let Some(src_idx) = ws.find_db_index(&src_name) {
            let src_id = ws.dbs[src_idx].id();
            let saved = ws.dbs[src_idx].current_record();
            let total = ws.dbs[src_idx].record_count();
            let mut pairs = Vec::new();
            for (df, dname) in &dst_names {
                if let Some(sf) = ws.dbs[src_idx].find_field(dname) {
                    pairs.push((sf, *df));
                }
            }
            Ok((dst_id, Some(src_id), saved, total, pairs, None))
        } else {
            let mut temp = Database::default();
            let st = temp.open(&src_name, "", true, 1, "", &[]);
            if st != 0 {
                ws.set_error(st);
                return Err(st);
            }
            let total = temp.record_count();
            let mut pairs = Vec::new();
            for (df, dname) in &dst_names {
                if let Some(sf) = temp.find_field(dname) {
                    pairs.push((sf, *df));
                }
            }
            Ok((dst_id, None, 0, total, pairs, Some(temp)))
        }
    });

    let Ok((dst_id, src_id_opt, saved, total, pairs, mut temp_src)) = setup else {
        return;
    };

    for r in 0..total {
        if let Some(src_id) = src_id_opt {
            let alive = with_workspace(|ws| {
                if let Some(s) = ws.db_by_id_mut(src_id) {
                    s.set_current_record(r);
                    true
                } else {
                    false
                }
            });
            if !alive {
                break;
            }
        } else if let Some(s) = temp_src.as_mut() {
            s.set_current_record(r);
        }

        if where_arg.is_some() && !eval_where(where_arg) {
            continue;
        }

        // Read all paired source field values into CalcVal/MDataInf and write into dst
        let err = with_workspace(|ws| {
            let mut values: Vec<(usize, i32, Vec<u8>)> = Vec::with_capacity(pairs.len());
            if let Some(src_id) = src_id_opt {
                if let Some(src) = ws.db_by_id_mut(src_id) {
                    for &(sf, df) in &pairs {
                        if let Some(ft) = src.get_field(sf).map(|f| f.field_type) {
                            if let Ok(raw) = src.read_field_raw(sf, Some(r)) {
                                values.push((df, ft, raw));
                            }
                        }
                    }
                }
            } else if let Some(src) = temp_src.as_mut() {
                for &(sf, df) in &pairs {
                    if let Some(ft) = src.get_field(sf).map(|f| f.field_type) {
                        if let Ok(raw) = src.read_field_raw(sf, Some(r)) {
                            values.push((df, ft, raw));
                        }
                    }
                }
            }

            let Some(dst) = ws.db_by_id_mut(dst_id) else {
                return -67;
            };
            let st = dst.append_blank();
            if st != 0 {
                return st;
            }
            for (df, src_ft, raw) in values {
                let dst_ft = dst.get_field(df).map(|f| f.field_type).unwrap_or(0);
                if src_ft == dst_ft {
                    let _ = dst.write_field_raw(df, &raw, None);
                } else {
                    let cv = raw_field_to_calc_val(src_ft, &raw);
                    let _ = write_calc_to_field(dst, df, &cv);
                }
            }
            0
        });
        if err != 0 {
            with_workspace(|ws| {
                if let Some(src_id) = src_id_opt {
                    if let Some(s) = ws.db_by_id_mut(src_id) {
                        s.set_current_record(saved);
                    }
                }
                ws.set_error(err);
            });
            return;
        }
    }

    with_workspace(|ws| {
        if let Some(src_id) = src_id_opt {
            if let Some(s) = ws.db_by_id_mut(src_id) {
                s.set_current_record(saved);
            }
        }
        ws.set_error(0);
    });
    value::write_bool(ret, true);
}

pub(super) fn raw_field_to_calc_val(ft: i32, raw: &[u8]) -> CalcVal {
    let mut cv = CalcVal {
        data_type: field_type_to_sdt(ft),
        ..CalcVal::default()
    };
    match ft {
        1 => cv.raw_i64 = raw.first().copied().unwrap_or(0) as i64,
        2 if raw.len() >= 2 => cv.raw_i64 = rd_i16(raw, 0) as i64,
        3 if raw.len() >= 4 => cv.raw_i64 = rd_i32(raw, 0) as i64,
        4 if raw.len() >= 8 => cv.raw_i64 = i64::from_le_bytes(raw[..8].try_into().unwrap()),
        5 if raw.len() >= 4 => {
            cv.raw_i64 = u32::from_le_bytes(raw[..4].try_into().unwrap()) as i64
        }
        6 | 8 if raw.len() >= 8 => cv.raw_i64 = i64::from_le_bytes(raw[..8].try_into().unwrap()),
        7 => cv.raw_i64 = if raw.first().copied().unwrap_or(0) != 0 { 1 } else { 0 },
        9 if raw.len() >= 4 => cv.raw_i64 = rd_u32(raw, 0) as i64,
        10 | 12 => cv.text = String::from_utf8_lossy(raw).into_owned(),
        11 => cv.bin = raw.to_vec(),
        _ => {}
    }
    cv
}

pub fn run_replace(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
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

    // Official spec: if where_arg is omitted (`SDT_NULL`), replace ONLY current record;
    // otherwise scan all records matching `where_arg` (pass `真` to replace all).
    let range: Vec<i32> = if where_arg.is_none() {
        vec![saved]
    } else {
        (0..total).collect()
    };

    for r in range {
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

        let mut i = 1usize;
        while i + 1 < args.len() {
            let f_arg = value::copy_slot(&args[i]);
            let v_arg = value::copy_slot(&args[i + 1]);
            // Evaluate value expression with lock released if it is SDT_STATEMENT
            let evaled = if v_arg.dt_data_type == SDT_STATEMENT {
                eval_calc(Some(v_arg))
            } else {
                None
            };
            let err = with_workspace(|ws| {
                let Some(db) = ws.db_by_id_mut(db_id) else {
                    return -67;
                };
                let Some(fidx) = db.resolve_field(&f_arg) else {
                    return -61;
                };
                if let Some(cv) = evaled.as_ref() {
                    write_calc_to_field(db, fidx, cv)
                } else {
                    write_mdata_to_field(db, fidx, &v_arg)
                }
            });
            if err != 0 {
                with_workspace(|ws| {
                    if let Some(db) = ws.db_by_id_mut(db_id) {
                        db.set_current_record(saved);
                    }
                    ws.set_error(err);
                });
                return;
            }
            i += 2;
        }
    }

    with_workspace(|ws| {
        if let Some(db) = ws.db_by_id_mut(db_id) {
            db.set_current_record(saved);
        }
        ws.set_error(0);
    });
    value::write_bool(ret, true);
}

pub fn run_delete_or_recall(ret: *mut MDataInf, args: &[MDataInf], delete: bool) {
    value::write_bool(ret, false);
    let where_arg = value::arg_at(args, 0).filter(|s| s.dt_data_type != SDT_NULL);

    if where_arg.is_none() {
        let err = with_workspace(|ws| {
            let Some(db) = ws.cur_db_mut() else {
                ws.set_error(-67);
                return -67;
            };
            let r = db.current_record();
            let st = db.set_record_deleted(r, delete);
            ws.set_error(st);
            st
        });
        value::write_bool(ret, err == 0);
        return;
    }

    let Some((db_id, saved, total)) = with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return None;
        };
        Some((db.id(), db.current_record(), db.record_count()))
    }) else {
        return;
    };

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
        if eval_where(where_arg) {
            let err = with_workspace(|ws| {
                if let Some(db) = ws.db_by_id_mut(db_id) {
                    db.set_record_deleted(r, delete)
                } else {
                    -67
                }
            });
            if err != 0 {
                with_workspace(|ws| {
                    if let Some(db) = ws.db_by_id_mut(db_id) {
                        db.set_current_record(saved);
                    }
                    ws.set_error(err);
                });
                return;
            }
        }
    }

    with_workspace(|ws| {
        if let Some(db) = ws.db_by_id_mut(db_id) {
            db.set_current_record(saved);
        }
        ws.set_error(0);
    });
    value::write_bool(ret, true);
}

pub fn run_locate(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    let Some(cond_arg) = value::arg_at(args, 0) else {
        with_workspace(|ws| ws.set_error(-1));
        return;
    };

    let Some((db_id, saved, total)) = with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return None;
        };
        Some((db.id(), db.current_record(), db.record_count()))
    }) else {
        return;
    };

    let start = saved.max(0);
    for r in start..total {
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
        if eval_where(Some(cond_arg)) {
            with_workspace(|ws| ws.set_error(0));
            value::write_bool(ret, true);
            return;
        }
    }

    with_workspace(|ws| {
        if let Some(db) = ws.db_by_id_mut(db_id) {
            db.set_current_record(saved);
        }
        ws.set_error(0);
    });
}

pub fn run_use_or_ruse(ret: *mut MDataInf, args: &[MDataInf], replace_current: bool) {
    value::write_bool(ret, false);
    let path = value::arg_text(args, 0);
    if path.is_empty() {
        with_workspace(|ws| ws.set_error(-3));
        return;
    }
    let alias = value::arg_text(args, 1);
    let read_only = value::arg_bool(args, 2, false);
    let share_mode = value::arg_i32(args, 3, 1);
    let password = value::arg_text(args, 5);
    let idx_paths = collect_text_or_array_args(args, 6);

    let err = with_workspace(|ws| {
        let st = ws.open_db(
            path,
            alias,
            read_only,
            share_mode,
            password,
            &idx_paths,
            replace_current,
        );
        ws.set_error(st);
        st
    });
    value::write_bool(ret, err == 0);
}
