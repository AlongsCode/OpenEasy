use core::ffi::{c_char, CStr};
#[cfg(target_os = "linux")]
use crate::runtime::file_io::linux_audio::{self, Source};
#[cfg(not(target_os = "linux"))]
use crate::runtime::file_io::disk;
use crate::runtime::{file_io::media, image, value};
use edk::abi::*;

pub(crate) fn play_music_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    let Some(first) = args.first() else {
        value::write_bool(ret, false);
        return;
    };
    let loop_play = value::arg_bool(args, 1, false);
    let dt = value::arg_type(first);
    let ok = if dt == SDT_TEXT {
        media::play_music_file(value::arg_text(args, 0), loop_play)
    } else if dt == SDT_BIN {
        media::play_music_bytes(value::arg_bytes(args, 0), loop_play)
    } else {
        false
    };
    value::write_bool(ret, ok);
}

pub(crate) fn play_midi_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    let count = value::arg_i32(args, 0, 1);
    if count == 0 || args.len() < 3 {
        return;
    }
    #[cfg(not(target_os = "linux"))]
    let mut items: Vec<String> = Vec::new();
    #[cfg(target_os = "linux")]
    let mut items: Vec<Source> = Vec::new();
    for a in &args[2..] {
        let slot = value::copy_slot(a);
        let is_ary = value::is_array_dt(slot.dt_data_type);
        let dt = value::base_data_type(slot.dt_data_type);
        unsafe {
            if is_ary {
                if let Some(hdr) = value::parse_array_header(slot.value.ary_data) {
                    if dt == SDT_TEXT {
                        let ptrs = hdr.data_ptr as *const *const c_char;
                        for i in 0..hdr.total_elems {
                            let p = core::ptr::read_unaligned(ptrs.add(i));
                            if !p.is_null() {
                                let s = CStr::from_ptr(p).to_string_lossy();
                                if !s.is_empty() {
                                    items.push(s.into_owned().into());
                                }
                            }
                        }
                    } else if dt == SDT_BIN {
                        let ptrs = hdr.data_ptr as *const *const Byte;
                        for i in 0..hdr.total_elems {
                            let p = core::ptr::read_unaligned(ptrs.add(i));
                            let b = edk::marshal::bin_to_slice(p);
                            if b.len() >= 4 && &b[..4] == b"MThd" {
                                #[cfg(target_os = "linux")]
                                items.push(Source::Memory(b.to_vec()));
                                #[cfg(not(target_os = "linux"))]
                                {
                                    let tmp = disk::get_temp_file_name(None);
                                    if !tmp.is_empty() && std::fs::write(&tmp, b).is_ok() {
                                        items.push(tmp);
                                    }
                                }
                            }
                        }
                    }
                }
            } else if dt == SDT_TEXT {
                let s = value::read_text(&slot);
                if !s.is_empty() {
                    items.push(s.to_string().into());
                }
            } else if dt == SDT_BIN {
                let b = value::read_bytes(&slot);
                if b.len() >= 4 && &b[..4] == b"MThd" {
                    #[cfg(target_os = "linux")]
                    items.push(Source::Memory(b.to_vec()));
                    #[cfg(not(target_os = "linux"))]
                    {
                        let tmp = disk::get_temp_file_name(None);
                        if !tmp.is_empty() && std::fs::write(&tmp, b).is_ok() {
                            items.push(tmp);
                        }
                    }
                }
            }
        }
    }
    #[cfg(not(target_os = "linux"))]
    media::play_midi_items(count, &items);
    #[cfg(target_os = "linux")]
    {
        let delay = value::arg_i32(args, 1, 0).max(0) as u64 * 100;
        linux_audio::play(items, count, delay, false);
    }
}

pub(crate) fn play_mp3_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    let count = value::arg_i32(args, 0, 1);
    if count == 0 || args.len() < 2 {
        media::stop_mp3();
        return;
    }
    let mut files: Vec<String> = Vec::new();
    for a in &args[1..] {
        let slot = value::copy_slot(a);
        let is_ary = value::is_array_dt(slot.dt_data_type);
        let dt = value::base_data_type(slot.dt_data_type);
        if dt != SDT_TEXT {
            continue;
        }
        unsafe {
            if is_ary {
                if let Some(hdr) = value::parse_array_header(slot.value.ary_data) {
                    let ptrs = hdr.data_ptr as *const *const c_char;
                    for i in 0..hdr.total_elems {
                        let p = core::ptr::read_unaligned(ptrs.add(i));
                        if !p.is_null() {
                            let s = CStr::from_ptr(p).to_string_lossy();
                            if !s.is_empty() {
                                files.push(s.into_owned());
                            }
                        }
                    }
                }
            } else {
                let s = value::read_text(&slot);
                if !s.is_empty() {
                    files.push(s.to_string());
                }
            }
        }
    }
    media::play_mp3(count, &files);
}

pub(crate) fn sync_play_mp3_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    media::sync_play_mp3(value::arg_text(args, 0), value::arg_i32(args, 1, 0));
}

pub(crate) fn load_pic_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    let id = match args.first() {
        None => 0,
        Some(a) => match value::arg_type(a) {
            SDT_BIN => image::load_picture_bytes(unsafe { value::read_bytes(a) }),
            SDT_TEXT => image::load_picture_file(unsafe { value::read_text(a) }),
            _ => 0,
        },
    };
    value::write_intptr(ret, id as isize);
}
