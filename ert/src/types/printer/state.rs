//! Pure-Rust `PrinterState` GDI drawing resource & document lifecycle.

use core::ffi::{c_void, CStr};
use core::mem::size_of;
use core::ptr;

use edk::abi::*;
use edk::ui::{from_wide as from_utf16, to_wide_nul as to_utf16};

use crate::runtime::ui_common::{
    decode_utf8_or_gbk, w32, ScopedHBrush, ScopedHDC, ScopedHFont, ScopedHPen, CLR_DEFAULT,
};
use crate::runtime::value;
use crate::types::draw_panel::draw_common::{
    create_draw_brush, create_draw_pen, create_scaled_draw_font, gdi, set_draw_unit,
};

use super::dyn_print;
use super::props::{cstr_bytes_with_nul, PrinterProps};

pub(super) struct PrinterState {
    pub(super) hwnd: Handle,
    pub(super) in_design_mode: bool,
    pub(super) props: PrinterProps,
    pub(super) title_cache: Vec<u8>,
    pub(super) print_dc: ScopedHDC,
    pub(super) page_active: bool,
    pub(super) write_x: i32, // device pixels
    pub(super) write_y: i32, // device pixels
    pub(super) device_name_w: Vec<u16>,
    pub(super) device_name_u8: String,
    pub(super) pen_handle: ScopedHPen,
    pub(super) brush_handle: ScopedHBrush,
    pub(super) font_handle: ScopedHFont,
}

impl PrinterState {
    pub(super) fn new(in_design_mode: bool, props: PrinterProps) -> Self {
        let title_cache = cstr_bytes_with_nul(&props.title);
        Self {
            hwnd: ptr::null_mut(),
            in_design_mode,
            props,
            title_cache,
            print_dc: ScopedHDC::new(ptr::null_mut()),
            page_active: false,
            write_x: 0,
            write_y: 0,
            device_name_w: Vec::new(),
            device_name_u8: String::new(),
            pen_handle: ScopedHPen::new(ptr::null_mut()),
            brush_handle: ScopedHBrush::new(ptr::null_mut()),
            font_handle: ScopedHFont::new(ptr::null_mut()),
        }
    }

    pub(super) fn sync_title_cache(&mut self) {
        self.title_cache = cstr_bytes_with_nul(&self.props.title);
    }

    pub(super) unsafe fn recreate_pen(&mut self) {
        if self.in_design_mode {
            return;
        }
        self.pen_handle.reset(create_draw_pen(
            self.props.pen_style,
            self.props.pen_width,
            self.props.pen_color,
        ));
    }

    pub(super) unsafe fn recreate_brush(&mut self) {
        if self.in_design_mode {
            return;
        }
        self.brush_handle
            .reset(create_draw_brush(self.props.brush_style, self.props.brush_color));
    }

    pub(super) unsafe fn recreate_font(&mut self) {
        if self.in_design_mode {
            return;
        }
        let hdc = self.print_dc.get();
        self.font_handle.reset(create_scaled_draw_font(
            &self.props.font,
            self.props.unit,
            hdc,
            !hdc.is_null(),
        ));
    }

    pub(super) unsafe fn apply_map_mode(&self) {
        if self.print_dc.is_valid() {
            set_draw_unit(self.print_dc.get(), self.props.unit);
        }
    }

    pub(super) unsafe fn begin_draw(&self, is_text: bool) {
        if !self.print_dc.is_valid() {
            return;
        }
        let hdc = self.print_dc.get();
        let hpen = if self.pen_handle.is_valid() {
            self.pen_handle.get()
        } else {
            w32::GetStockObject(gdi::BLACK_PEN)
        };
        let hbr = if self.brush_handle.is_valid() {
            self.brush_handle.get()
        } else {
            w32::GetStockObject(gdi::WHITE_BRUSH)
        };
        let hfont = if self.font_handle.is_valid() {
            self.font_handle.get()
        } else {
            w32::GetStockObject(w32::DEFAULT_GUI_FONT)
        };
        w32::SelectObject(hdc, hpen);
        w32::SelectObject(hdc, hbr);
        w32::SelectObject(hdc, hfont);

        let tc = if is_text {
            self.props.text_color
        } else {
            self.props.brush_color
        } & 0x00FF_FFFF;
        w32::SetTextColor(hdc, tc);
        let transparent = self.props.text_back_color == CLR_DEFAULT;
        w32::SetBkMode(
            hdc,
            if transparent {
                w32::TRANSPARENT
            } else {
                w32::OPAQUE
            },
        );
        w32::SetBkColor(
            hdc,
            if transparent {
                0x00FF_FFFF
            } else {
                self.props.text_back_color & 0x00FF_FFFF
            },
        );
        gdi::SetROP2(hdc, self.props.draw_rop2.clamp(0, 15) + 1);
        gdi::SetPolyFillMode(hdc, gdi::WINDING);
    }

    pub(super) unsafe fn end_draw(&self) {
        if !self.print_dc.is_valid() {
            return;
        }
        let hdc = self.print_dc.get();
        w32::SelectObject(hdc, w32::GetStockObject(gdi::BLACK_PEN));
        w32::SelectObject(hdc, w32::GetStockObject(gdi::WHITE_BRUSH));
        w32::SelectObject(hdc, w32::GetStockObject(w32::DEFAULT_GUI_FONT));
    }

    pub(super) unsafe fn ensure_page_started(&mut self) -> bool {
        if !self.print_dc.is_valid() {
            return false;
        }
        if !self.page_active {
            if gdi::StartPage(self.print_dc.get()) <= 0 {
                self.finish_doc(true);
                return false;
            }
            self.page_active = true;
            self.apply_map_mode();
        }
        true
    }

    pub(super) unsafe fn finish_doc(&mut self, abort_doc: bool) {
        if self.print_dc.is_valid() {
            self.write_x = 0;
            self.write_y = 0;
            self.end_draw();
            if abort_doc {
                self.page_active = false;
                gdi::AbortDoc(self.print_dc.get());
            } else {
                if self.page_active {
                    gdi::EndPage(self.print_dc.get());
                    self.page_active = false;
                }
                gdi::EndDoc(self.print_dc.get());
            }
            self.print_dc.reset(ptr::null_mut());
        }
    }

    pub(super) unsafe fn new_page(&mut self) -> bool {
        if !self.print_dc.is_valid() {
            return false;
        }
        self.props.page = self.props.page.saturating_add(1);
        self.write_x = 0;
        self.write_y = 0;
        if !self.page_active {
            if gdi::StartPage(self.print_dc.get()) <= 0 {
                self.finish_doc(true);
                return false;
            }
            self.apply_map_mode();
            self.page_active = true;
        }
        self.page_active = false;
        if gdi::EndPage(self.print_dc.get()) <= 0 {
            self.finish_doc(true);
            return false;
        }
        let _ = edk::host::notify(NotifySys::NRS_DO_EVENTS, 0, 0);
        self.print_dc.is_valid()
    }

    pub(super) unsafe fn new_copy(&mut self) -> bool {
        if !self.print_dc.is_valid() {
            return true;
        }
        self.props.copies = self.props.copies.saturating_add(1);
        self.props.page = if self.props.from_page < 1 {
            1
        } else {
            self.props.from_page
        };
        self.write_x = 0;
        self.write_y = 0;
        if self.page_active {
            self.page_active = false;
            if gdi::EndPage(self.print_dc.get()) <= 0 {
                self.finish_doc(true);
                return false;
            }
        }
        true
    }

    pub(super) unsafe fn printable_width_units(&self) -> i32 {
        if !self.print_dc.is_valid() {
            return 0;
        }
        let hdc = self.print_dc.get();
        let saved = w32::SaveDC(hdc);
        self.apply_map_mode();
        let mut pt = w32::POINT {
            x: gdi::GetDeviceCaps(hdc, gdi::HORZRES),
            y: 0,
        };
        gdi::DPtoLP(hdc, &mut pt, 1);
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
        pt.x.saturating_sub(self.props.left_space)
            .saturating_sub(self.props.right_space)
            .max(0)
    }

    pub(super) unsafe fn printable_height_units(&self) -> i32 {
        if !self.print_dc.is_valid() {
            return 0;
        }
        let hdc = self.print_dc.get();
        let saved = w32::SaveDC(hdc);
        self.apply_map_mode();
        let mut pt = w32::POINT {
            x: 0,
            y: gdi::GetDeviceCaps(hdc, gdi::VERTRES),
        };
        gdi::DPtoLP(hdc, &mut pt, 1);
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
        pt.y.saturating_sub(self.props.top_space)
            .saturating_sub(self.props.bottom_space)
            .max(0)
    }

    pub(super) unsafe fn resolve_active_or_default_device_wide_z(&self) -> Vec<u16> {
        if !self.device_name_w.is_empty() {
            return self.device_name_w.clone();
        }
        dyn_print::get_default_printer_wide_z()
    }

    pub(super) unsafe fn start_print(&mut self, owner: Handle, args: &[MDataInf]) -> bool {
        const PAPER_MAP: [u16; 17] = [
            0, 8, 9, 11, 12, 13, 15, 93, 94, 1, 5, 7, 6, 3, 18, 4, 14,
        ];
        if self.print_dc.is_valid() {
            return false;
        }
        self.device_name_w.clear();
        self.device_name_u8.clear();

        let Some(print_dlg_w) = dyn_print::comdlg().print_dlg_w else {
            return false;
        };

        let argc = args.len();
        let want_dialog = argc < 2
            || value::copy_slot(&args[1]).dt_data_type == SDT_NULL
            || value::copy_slot(&args[1]).value.bool_val != 0;

        let mut pd = dyn_print::PRINTDLGW {
            lStructSize: size_of::<dyn_print::PRINTDLGW>() as u32,
            hwndOwner: owner,
            Flags: dyn_print::PD_USEDEVMODECOPIESANDCOLLATE,
            ..Default::default()
        };
        if self.props.min_page < 0 {
            pd.Flags |= dyn_print::PD_NOPAGENUMS;
        }
        if self.props.collate != 0 {
            pd.Flags |= dyn_print::PD_COLLATE;
        }
        if self.props.print_sel < 0 {
            pd.Flags |= dyn_print::PD_NOSELECTION;
        } else if self.props.print_sel != 0 {
            pd.Flags |= dyn_print::PD_SELECTION;
        }

        if self.props.min_page >= 0 {
            let min_p = self.props.min_page.clamp(0, 0xFFFF) as u16;
            pd.nMinPage = min_p;
            let max_p = if self.props.max_page == -1 {
                0xFFFFu16
            } else {
                self.props.max_page.max(self.props.min_page).min(0xFFFF) as u16
            };
            pd.nMaxPage = max_p;
            let fp = self.props.from_page.clamp(min_p as i32, max_p as i32) as u16;
            pd.nFromPage = fp;
            if self.props.to_page != -1 {
                pd.nToPage = self.props.to_page.clamp(fp as i32, max_p as i32) as u16;
            }
        }
        pd.nCopies = self.props.print_copies.clamp(1, 0xFFFF) as u16;

        // First fetch default printer's DEVMODE / DEVNAMES without UI.
        let mut def_pd = pd;
        def_pd.Flags |= dyn_print::PD_RETURNDEFAULT;
        if print_dlg_w(&mut def_pd) != 0 {
            pd.hDevMode = def_pd.hDevMode;
            pd.hDevNames = def_pd.hDevNames;
        }

        let free_pd_handles = |p: &mut dyn_print::PRINTDLGW| {
            let hdm = p.hDevMode;
            if !hdm.is_null() {
                w32::GlobalFree(hdm);
                p.hDevMode = ptr::null_mut();
            }
            let hdn = p.hDevNames;
            if !hdn.is_null() {
                w32::GlobalFree(hdn);
                p.hDevNames = ptr::null_mut();
            }
        };

        let mut has_custom_size = false;
        let mut custom_w: i32 = 0;
        let mut custom_h: i32 = 0;

        let h_dev_mode = pd.hDevMode;
        if !h_dev_mode.is_null() {
            let dm_ptr = w32::GlobalLock(h_dev_mode) as *mut dyn_print::DEVMODEW;
            if !dm_ptr.is_null() {
                let dm = &mut *dm_ptr;
                let mut dev_w: Vec<u16> = Vec::new();
                let h_dev_names = pd.hDevNames;
                if !h_dev_names.is_null() {
                    let dn_ptr = w32::GlobalLock(h_dev_names) as *const dyn_print::DEVNAMES;
                    if !dn_ptr.is_null() {
                        let base = dn_ptr as *const u16;
                        dev_w =
                            dyn_print::wide_z_from_ptr(base.add((*dn_ptr).wDeviceOffset as usize));
                        w32::GlobalUnlock(h_dev_names);
                    }
                }

                dm.dmCopies = self.props.print_copies.clamp(1, i16::MAX as i32) as i16;
                if self.props.collate != 0 {
                    dm.dmCollate = dyn_print::DMCOLLATE_TRUE;
                    dm.dmFields |= dyn_print::DM_COLLATE;
                }

                if argc >= 4 {
                    let s3 = value::copy_slot(&args[3]);
                    let mut paper_type: i32 = 0;
                    let mut form_name_w: Vec<u16> = Vec::new();
                    if s3.dt_data_type == SDT_TEXT && !s3.value.text_ptr.is_null() {
                        let raw = CStr::from_ptr(s3.value.text_ptr).to_bytes();
                        if !raw.is_empty() {
                            let s = decode_utf8_or_gbk(raw);
                            form_name_w = to_utf16(&s);
                            paper_type = -1000;
                        }
                    } else if s3.dt_data_type == SDT_INT {
                        paper_type = s3.value.int_val;
                    }

                    let orient_arg =
                        if argc >= 5 && value::copy_slot(&args[4]).dt_data_type != SDT_NULL {
                            value::copy_slot(&args[4]).value.int_val
                        } else {
                            -1
                        };

                    if paper_type == -1000 && form_name_w.len() > 1 {
                        dm.dmFields |= dyn_print::DM_FORMNAME;
                        let n = (form_name_w.len() - 1).min(dyn_print::CCHFORMNAME - 1);
                        for i in 0..n {
                            dm.dmFormName[i] = form_name_w[i];
                        }
                        dm.dmFormName[n] = 0;
                    } else if paper_type == -1 && argc >= 7 {
                        let s5 = value::copy_slot(&args[5]);
                        let s6 = value::copy_slot(&args[6]);
                        let cw = if s5.dt_data_type != SDT_NULL {
                            s5.value.int_val
                        } else {
                            0
                        };
                        let ch = if s6.dt_data_type != SDT_NULL {
                            s6.value.int_val
                        } else {
                            0
                        };
                        if cw > 0 && ch > 0 {
                            dm.dmPaperSize = dyn_print::DMPAPER_USER;
                            dm.dmPaperWidth = cw.min(i16::MAX as i32) as i16;
                            dm.dmPaperLength = ch.min(i16::MAX as i32) as i16;
                            dm.dmFields |= dyn_print::DM_PAPERSIZE
                                | dyn_print::DM_PAPERWIDTH
                                | dyn_print::DM_PAPERLENGTH;
                            has_custom_size = true;
                            custom_w = cw;
                            custom_h = ch;
                        }
                    } else if paper_type > 0 {
                        dm.dmFields |= dyn_print::DM_PAPERSIZE;
                        if paper_type < 1000 {
                            dm.dmPaperSize = if (paper_type as usize) < PAPER_MAP.len() {
                                PAPER_MAP[paper_type as usize] as i16
                            } else {
                                0
                            };
                        } else {
                            dm.dmPaperSize = (paper_type - 999) as i16;
                        }
                    }

                    if orient_arg == 0 || orient_arg == 1 || orient_arg == 2 {
                        dm.dmFields |= dyn_print::DM_ORIENTATION;
                        dm.dmOrientation = if orient_arg == 1 {
                            dyn_print::DMORIENT_LANDSCAPE
                        } else {
                            dyn_print::DMORIENT_PORTRAIT
                        };
                    }

                    if !dev_w.is_empty() {
                        let ws = dyn_print::winspool();
                        if let (Some(open_p), Some(doc_props), Some(close_p)) =
                            (ws.open_printer_w, ws.document_properties_w, ws.close_printer)
                        {
                            let mut h_prt: Handle = ptr::null_mut();
                            if open_p(dev_w.as_mut_ptr(), &mut h_prt, ptr::null_mut()) != 0
                                && !h_prt.is_null()
                            {
                                let _ = doc_props(
                                    ptr::null_mut(),
                                    h_prt,
                                    dev_w.as_mut_ptr(),
                                    dm_ptr,
                                    dm_ptr,
                                    dyn_print::DM_IN_BUFFER | dyn_print::DM_OUT_BUFFER,
                                );
                                let _ = close_p(h_prt);
                            }
                        }
                    }
                }
                w32::GlobalUnlock(h_dev_mode);
            }
        }

        let mut showed_dialog = false;
        let h_dn_check = pd.hDevNames;
        if want_dialog || h_dn_check.is_null() {
            if print_dlg_w(&mut pd) == 0 {
                free_pd_handles(&mut pd);
                return false;
            }
            showed_dialog = true;
        }

        let mut driver_w: Vec<u16> = Vec::new();
        let mut dev_w: Vec<u16> = Vec::new();
        let h_dn_after = pd.hDevNames;
        if !h_dn_after.is_null() {
            let dn_ptr = w32::GlobalLock(h_dn_after) as *const dyn_print::DEVNAMES;
            if !dn_ptr.is_null() {
                let base = dn_ptr as *const u16;
                driver_w = dyn_print::wide_z_from_ptr(base.add((*dn_ptr).wDriverOffset as usize));
                dev_w = dyn_print::wide_z_from_ptr(base.add((*dn_ptr).wDeviceOffset as usize));
                w32::GlobalUnlock(h_dn_after);
            }
        }

        let h_dm_after = pd.hDevMode;
        let locked_dm = if !h_dm_after.is_null() {
            w32::GlobalLock(h_dm_after) as *mut dyn_print::DEVMODEW
        } else {
            ptr::null_mut()
        };
        if !locked_dm.is_null()
            && has_custom_size
            && (*locked_dm).dmPaperSize == dyn_print::DMPAPER_USER
        {
            (*locked_dm).dmPaperWidth = custom_w.min(i16::MAX as i32) as i16;
            (*locked_dm).dmPaperLength = custom_h.min(i16::MAX as i32) as i16;
        }

        let default_drv = to_utf16("WINSPOOL");
        let hdc = if !dev_w.is_empty() {
            let drv_ptr = if driver_w.is_empty() {
                default_drv.as_ptr()
            } else {
                driver_w.as_ptr()
            };
            gdi::CreateDCW(
                drv_ptr,
                dev_w.as_ptr(),
                ptr::null(),
                locked_dm as *const c_void,
            )
        } else {
            ptr::null_mut()
        };

        let pd_flags = pd.Flags;
        let pd_copies = pd.nCopies;
        let pd_from = pd.nFromPage;
        let pd_to = pd.nToPage;
        let pd_min = pd.nMinPage;
        let pd_max = pd.nMaxPage;

        if showed_dialog {
            if self.props.print_copies != -1 {
                self.props.print_copies =
                    if !locked_dm.is_null() && ((*locked_dm).dmFields & dyn_print::DM_COPIES) != 0 {
                        (*locked_dm).dmCopies as i32
                    } else {
                        pd_copies as i32
                    };
            }
            if self.props.print_sel >= 0 {
                self.props.print_sel = if (pd_flags & dyn_print::PD_SELECTION) != 0 {
                    1
                } else {
                    0
                };
            }
            if !locked_dm.is_null() {
                self.props.collate = if (*locked_dm).dmCollate == dyn_print::DMCOLLATE_TRUE {
                    1
                } else {
                    0
                };
            }
            if self.props.min_page >= 0 {
                if (pd_flags & dyn_print::PD_PAGENUMS) != 0 {
                    let lo = pd_min as i32;
                    let hi = (pd_max as i32).max(lo);
                    let fp = (pd_from as i32).clamp(lo, hi);
                    let tp = (pd_to as i32).clamp(fp, hi);
                    self.props.from_page = fp;
                    self.props.to_page = tp;
                } else {
                    self.props.from_page = -1;
                    self.props.to_page = -1;
                }
            }
        }

        if !locked_dm.is_null() {
            w32::GlobalUnlock(h_dm_after);
        }
        let print_to_file = (pd_flags & dyn_print::PD_PRINTTOFILE) != 0;
        free_pd_handles(&mut pd);

        if hdc.is_null() {
            return false;
        }

        let mut output_file_w: Vec<u16> = Vec::new();
        if print_to_file {
            let Some(get_save) = dyn_print::comdlg().get_save_file_name_w else {
                w32::DeleteDC(hdc);
                return false;
            };
            let mut out_buf = [0u16; 260];
            let init = to_utf16("Output.prn");
            let n = init.len().min(out_buf.len());
            out_buf[..n].copy_from_slice(&init[..n]);
            let filter: Vec<u16> = "打印输出文件 (*.prn)\0*.prn\0所有文件 (*.*)\0*.*\0\0"
                .encode_utf16()
                .collect();
            let def_ext = to_utf16("prn");
            let mut ofn = dyn_print::OPENFILENAMEW {
                lStructSize: size_of::<dyn_print::OPENFILENAMEW>() as u32,
                hwndOwner: owner,
                lpstrFilter: filter.as_ptr(),
                lpstrFile: out_buf.as_mut_ptr(),
                nMaxFile: out_buf.len() as u32,
                lpstrDefExt: def_ext.as_ptr(),
                Flags: dyn_print::OFN_HIDEREADONLY
                    | dyn_print::OFN_OVERWRITEPROMPT
                    | dyn_print::OFN_EXPLORER,
                ..Default::default()
            };
            if get_save(&mut ofn) == 0 {
                w32::DeleteDC(hdc);
                return false;
            }
            output_file_w = dyn_print::wide_z_from_ptr(out_buf.as_ptr());
        }

        self.print_dc.reset(hdc);
        self.device_name_u8 = if dev_w.is_empty() {
            String::new()
        } else {
            from_utf16(&dev_w)
        };
        self.device_name_w = dev_w;
        self.write_x = 0;
        self.write_y = 0;
        self.props.page = if self.props.from_page < 1 {
            1
        } else {
            self.props.from_page
        };
        self.props.copies = 1;
        self.props.abort = 0;

        let doc_title_w = if self.props.title.is_empty() {
            to_utf16("未命名打印作业")
        } else {
            to_utf16(&self.props.title)
        };
        let di = gdi::DOCINFOW {
            cbSize: size_of::<gdi::DOCINFOW>() as i32,
            lpszDocName: doc_title_w.as_ptr(),
            lpszOutput: if output_file_w.is_empty() {
                ptr::null()
            } else {
                output_file_w.as_ptr()
            },
            lpszDatatype: ptr::null(),
            fwType: 0,
        };

        if gdi::StartDocW(self.print_dc.get(), &di) <= 0 {
            self.print_dc.reset(ptr::null_mut());
            return false;
        }

        self.recreate_font();
        self.page_active = false;
        if !self.ensure_page_started() {
            return false;
        }
        self.print_dc.is_valid()
    }
}

impl Drop for PrinterState {
    fn drop(&mut self) {
        unsafe {
            self.finish_doc(false);
        }
    }
}
