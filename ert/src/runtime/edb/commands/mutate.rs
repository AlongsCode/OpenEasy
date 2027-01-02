use super::super::*;
use super::*;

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

pub(in crate::runtime::edb) fn raw_field_to_calc_val(ft: i32, raw: &[u8]) -> CalcVal {
    let mut cv = CalcVal {
        data_type: field_type_to_sdt(ft),
        ..CalcVal::default()
    };
    match ft {
        1 => cv.raw_i64 = raw.first().copied().unwrap_or(0) as i64,
        2 if raw.len() >= 2 => cv.raw_i64 = rd_i16(raw, 0) as i64,
        3 if raw.len() >= 4 => cv.raw_i64 = rd_i32(raw, 0) as i64,
        4 if raw.len() >= 8 => cv.raw_i64 = rd_i64(raw, 0),
        5 if raw.len() >= 4 => cv.raw_i64 = rd_u32(raw, 0) as i64,
        6 | 8 if raw.len() >= 8 => cv.raw_i64 = rd_i64(raw, 0),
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
