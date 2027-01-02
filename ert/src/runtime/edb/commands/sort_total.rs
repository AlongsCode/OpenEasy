use super::super::*;
use super::*;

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
        let Some(sort_defs) = sort_fids
            .iter()
            .map(|&fi| db.get_field(fi).cloned())
            .collect::<Option<Vec<FieldInf>>>()
        else {
            ws.set_error(-61);
            return Err(-61);
        };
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
        let Some(out_defs) = out_fids
            .iter()
            .map(|&fi| db.get_field(fi).cloned())
            .collect::<Option<Vec<FieldInf>>>()
        else {
            ws.set_error(-61);
            return Err(-61);
        };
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
            4 if raw.len() >= 8 => rd_i64(raw, 0) as f64,
            5 if raw.len() >= 4 => rd_f32(raw, 0) as f64,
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
