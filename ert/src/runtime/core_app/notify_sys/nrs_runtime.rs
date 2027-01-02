//! 核心运行时 `NRS_*` 通知处理（数值转换、路径、文件句柄表、媒体、数组/COM 释放与错误退出）。

use crate::runtime::core_app::*;

fn convert_num_to_int(inf: &MDataInf) -> i32 {
    let real = unsafe {
        match inf.dt_data_type {
            SDT_BYTE => return inf.value.byte_val as i32,
            SDT_SHORT => return inf.value.short_val as i32,
            SDT_UINT16 => return inf.value.uint16_val as i32,
            SDT_INT => return inf.value.int_val,
            SDT_UINT32 => return inf.value.uint_val as i32,
            SDT_INT64 => return inf.value.int64_val as i32,
            SDT_UINT64 => return inf.value.uint64_val as i32,
            SDT_FLOAT => inf.value.float_val as f64,
            SDT_DOUBLE => inf.value.double_val,
            _ => {
                report_error("欲转换数据类型不是数值", 0, 0, 0);
                return 0;
            }
        }
    };
    const LIMIT: f64 = 9_223_372_036_854_775_808.0;
    if real >= -LIMIT && real < LIMIT {
        (real as i64) as i32
    } else {
        0
    }
}

pub(super) unsafe fn dispatch(
    msg: NotifySys,
    p1: NotifyParam,
    p2: NotifyParam,
) -> Option<NotifyRet> {
    let ret = match msg {
        NotifySys::NRS_CONVERT_NUM_TO_INT => {
            if p1 != 0 {
                convert_num_to_int(&*(p1 as *const MDataInf)) as isize as NotifyRet
            } else {
                0
            }
        }
        NotifySys::NRS_GET_EXE_PATH_STR => program_paths().run_dir().as_ptr() as NotifyRet,
        NotifySys::NRS_GET_EXE_NAME => program_paths().exe_name.as_ptr() as NotifyRet,
        NotifySys::NRS_GET_FILE_OPEN_MODE => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.open_files
                .iter()
                .find(|&&(k, _)| k == p1)
                .map(|&(_, mode)| mode as NotifyRet)
                .unwrap_or((!0usize) as NotifyRet)
        }
        NotifySys::NRS_REGISTER_OPEN_FILE => {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if !g.open_files.iter().any(|&(k, _)| k == p1) {
                g.open_files.push((p1, p2 as u8));
            }
            0
        }
        NotifySys::NRS_UNREGISTER_OPEN_FILE => {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if let Some(pos) = g.open_files.iter().position(|&(k, _)| k == p1) {
                g.open_files.remove(pos);
                1
            } else {
                0
            }
        }
        NotifySys::NRS_CLOSE_ALL_FILE => {
            {
                let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                g.open_files.clear();
            }
            file_io::close_all_files();
            0
        }
        NotifySys::NRS_PLAY_MUSIC => {
            if p1 != 0 {
                #[repr(C)]
                struct PlayReq {
                    data: *const u8,
                    size: i32,
                    repeat: i32,
                }
                let r = &*(p1 as *const PlayReq);
                if !r.data.is_null() && r.size > 0 {
                    let sl = core::slice::from_raw_parts(r.data, r.size as usize);
                    return Some(if file_io::media::play_music_bytes(sl, r.repeat != 0) {
                        1
                    } else {
                        0
                    });
                }
            }
            0
        }
        NotifySys::NRS_STOP_PLAY => {
            file_io::media::stop_all();
            0
        }
        NotifySys::NRS_FREE_ARY => {
            if p2 != 0 {
                let arr = p2 as *mut u8;
                let base_ty = (p1 as u32) & 0xDFFF_FFFF;
                if base_ty == SDT_TEXT || base_ty == SDT_BIN {
                    let dims = *(arr as *const i32);
                    if dims > 0 && dims <= 64 {
                        let mut count = 1usize;
                        for i in 0..dims as usize {
                            let d = *((arr as *const i32).add(1 + i));
                            if d <= 0 {
                                count = 0;
                                break;
                            }
                            count = count.saturating_mul(d as usize);
                        }
                        let items = arr.add(4 + (dims as usize) * 4) as *const *mut c_void;
                        for i in 0..count {
                            krnl_free(*items.add(i));
                        }
                    }
                }
                krnl_free(arr as *mut c_void);
            }
            0
        }
        NotifySys::NRS_RUNTIME_ERR => {
            let text = if p1 != 0 {
                CStr::from_ptr(p1 as *const c_char)
                    .to_string_lossy()
                    .into_owned()
            } else {
                String::new()
            };
            #[cfg(all(feature = "ert", any(test, target_os = "android")))]
            if host_call::record(&text, -1, 0, 0) {
                return Some(0);
            }
            report_error(&text, 0, 0, 0);
            0
        }
        NotifySys::NRS_EXIT_PROGRAM => exit_process(p1 as i32),
        NotifySys::NRS_GET_DATA_TYPE_KIND => {
            let ti = get_lib_data_type_info(p1 as DataType, None);
            if !ti.is_null() {
                let st = (*ti).state.raw();
                if (st & 0x4) != 0 {
                    return Some(2);
                }
                if (st & DataTypeState::WINDOW_UNIT.raw()) != 0 {
                    return Some(1);
                }
            }
            0
        }
        NotifySys::NRS_GET_PRG_TYPE => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.run_mode as NotifyRet
        }
        NotifySys::NRS_FREE_COM_OBJECT => {
            if p1 != 0 {
                #[repr(C)]
                struct ComRecord {
                    info: *mut *const usize, // IRecordInfo*
                    data: *mut c_void,
                }
                let rec = &mut *(p1 as *mut ComRecord);
                if !rec.info.is_null() {
                    let vtbl = *rec.info;
                    if !vtbl.is_null() {
                        if !rec.data.is_null() {
                            // IRecordInfo::RecordDestroy is vtable slot 18 (oaidl.h)
                            let destroy: unsafe extern "system" fn(*mut c_void, *mut c_void) -> i32 =
                                core::mem::transmute(*vtbl.add(18));
                            let _ = destroy(rec.info as *mut c_void, rec.data);
                            rec.data = ptr::null_mut();
                        }
                        // IUnknown::Release is vtable slot 2
                        let release: unsafe extern "system" fn(*mut c_void) -> u32 =
                            core::mem::transmute(*vtbl.add(2));
                        let _ = release(rec.info as *mut c_void);
                    }
                    rec.info = ptr::null_mut();
                } else if !rec.data.is_null() {
                    krnl_free(rec.data);
                    rec.data = ptr::null_mut();
                }
            }
            0
        }
        NotifySys::NRS_GET_COM_INTERFACE_IID => {
            if p2 != 0 && is_core_or_win32_type(p1 as DataType, 0x0030) {
                // IID_IUnknown = {00000000-0000-0000-C000-000000000046}
                const IID_IUNKNOWN: [u8; 16] = [
                    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                    0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46,
                ];
                ptr::copy_nonoverlapping(IID_IUNKNOWN.as_ptr(), p2 as *mut u8, 16);
                return Some(1);
            }
            let mut lib_ptr: *const LibInfo = ptr::null();
            if !get_lib_data_type_info(p1 as DataType, Some(&mut lib_ptr)).is_null()
                && !lib_ptr.is_null()
            {
                if let Some(notify_fn) = (*lib_ptr).notify {
                    let type_idx = ((p1 as u32) & 0xFFFF).saturating_sub(1) as NotifyParam;
                    return Some(notify_fn(NotifyLib::GET_COM_INTERFACE_IID, type_idx, p2));
                }
            }
            0
        }
        _ => return None,
    };
    Some(ret)
}
