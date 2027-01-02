use super::*;

// 3. Pure-Rust `DrawPanelState`, Offscreen Backing, & Painting

#[cfg(windows)]
pub(super) fn ensure_drawpanel_class() -> bool {
    let cls_style = w32::CS_HREDRAW | w32::CS_VREDRAW | w32::CS_DBLCLKS;
    let null_brush = unsafe { w32::GetStockObject(w32::NULL_BRUSH) };
    ensure_window_class_registered("_EL_DrawPanel", cls_style, null_brush)
}

#[cfg(windows)]
pub(super) struct BorrowedOrWindowDC {
    pub(super) hwnd: Handle,
    pub(super) acquired: bool,
    pub(super) dc: Handle,
    pub(super) saved: i32,
}

#[cfg(windows)]
impl BorrowedOrWindowDC {
    pub(super) unsafe fn new(hwnd: Handle, preferred: Handle) -> Self {
        let acquired = preferred.is_null();
        let dc = if !preferred.is_null() {
            preferred
        } else if !hwnd.is_null() {
            w32::GetDC(hwnd)
        } else {
            ptr::null_mut()
        };
        let saved = if !dc.is_null() { w32::SaveDC(dc) } else { 0 };
        Self {
            hwnd,
            acquired,
            dc,
            saved,
        }
    }

    #[inline]
    pub(super) fn get(&self) -> Handle {
        if self.saved != 0 {
            self.dc
        } else {
            ptr::null_mut()
        }
    }
}

#[cfg(windows)]
impl Drop for BorrowedOrWindowDC {
    fn drop(&mut self) {
        unsafe {
            if self.saved != 0 && !self.dc.is_null() {
                w32::RestoreDC(self.dc, self.saved);
            }
            if self.acquired && !self.dc.is_null() && !self.hwnd.is_null() {
                w32::ReleaseDC(self.hwnd, self.dc);
            }
        }
    }
}

#[cfg(windows)]
pub(super) struct DrawPanelState {
    pub(super) hwnd: Handle,
    pub(super) form_id: u32,
    pub(super) unit_id: u32,
    pub(super) in_design_mode: bool,
    pub(super) props: DrawPanelProps,
    pub(super) write_x: i32, // device pixels
    pub(super) write_y: i32, // device pixels
    pub(super) active_draw_dc: Handle,

    pub(super) backing_dc: ScopedHDC,
    pub(super) backing_bmp: ScopedHBitmap,
    pub(super) backing_old_bmp: Handle,
    pub(super) backing_w: i32,
    pub(super) backing_h: i32,

    pub(super) bg_pic_bmp: ScopedHBitmap,
    pub(super) bg_pic_w: i32,
    pub(super) bg_pic_h: i32,
    pub(super) bg_pic_alpha: bool,
    pub(super) bg_pic_decoded: bool,

    pub(super) pen_handle: ScopedHPen,
    pub(super) brush_handle: ScopedHBrush,
    pub(super) font_handle: ScopedHFont,
}

#[cfg(windows)]
impl Drop for DrawPanelState {
    fn drop(&mut self) {
        self.drop_backing();
    }
}

#[cfg(windows)]
impl DrawPanelState {
    pub(super) fn new(props: DrawPanelProps, form_id: u32, unit_id: u32, in_design_mode: bool) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            write_x: 0,
            write_y: 0,
            active_draw_dc: ptr::null_mut(),
            backing_dc: ScopedHDC::default(),
            backing_bmp: ScopedHBitmap::default(),
            backing_old_bmp: ptr::null_mut(),
            backing_w: 0,
            backing_h: 0,
            bg_pic_bmp: ScopedHBitmap::default(),
            bg_pic_w: 0,
            bg_pic_h: 0,
            bg_pic_alpha: false,
            bg_pic_decoded: false,
            pen_handle: ScopedHPen::default(),
            brush_handle: ScopedHBrush::default(),
            font_handle: ScopedHFont::default(),
        }
    }

    pub(super) fn drop_backing(&mut self) {
        if self.backing_dc.is_valid() && !self.backing_old_bmp.is_null() {
            unsafe {
                w32::SelectObject(self.backing_dc.get(), self.backing_old_bmp);
            }
            self.backing_old_bmp = ptr::null_mut();
        }
        self.backing_dc.reset(ptr::null_mut());
        self.backing_bmp.reset(ptr::null_mut());
        self.backing_w = 0;
        self.backing_h = 0;
    }

    pub(super) fn drop_bg_pic(&mut self) {
        self.bg_pic_bmp.reset(ptr::null_mut());
        self.bg_pic_w = 0;
        self.bg_pic_h = 0;
        self.bg_pic_alpha = false;
        self.bg_pic_decoded = false;
    }

    pub(super) fn ensure_bg_pic_decoded(&mut self) {
        if self.bg_pic_decoded {
            return;
        }
        self.bg_pic_decoded = true;
        if self.props.pic.is_empty() {
            return;
        }
        if let Some(img) = image::decode(&self.props.pic, 32) {
            if !img.is_empty() {
                let hb = create_hbitmap_premul(&img);
                if !hb.is_null() {
                    self.bg_pic_bmp.reset(hb);
                    self.bg_pic_w = img.width as i32;
                    self.bg_pic_h = img.height as i32;
                    self.bg_pic_alpha = img.has_alpha;
                }
            }
        }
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
        self.font_handle.reset(create_scaled_draw_font(
            &self.props.font,
            self.props.unit,
            ptr::null_mut(),
            false,
        ));
    }

    pub(super) unsafe fn clear_panel_pixels(&mut self, hdc: Handle, pixels: w32::RECT) {
        if hdc.is_null() || self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let mut client = w32::RECT::default();
        w32::GetClientRect(self.hwnd, &mut client);
        let mut dirty = w32::RECT::default();
        if gdi::IntersectRect(&mut dirty, &client, &pixels) == 0 {
            return;
        }
        let saved = w32::SaveDC(hdc);
        if saved == 0 {
            return;
        }
        gdi::SetMapMode(hdc, gdi::MM_TEXT);
        gdi::IntersectClipRect(hdc, dirty.left, dirty.top, dirty.right, dirty.bottom);

        let bg = resolve_back_color(self.props.back_color);
        let hbr = ScopedHBrush::new(w32::CreateSolidBrush(bg));
        if hbr.is_valid() {
            w32::FillRect(hdc, &dirty, hbr.get());
        }

        self.ensure_bg_pic_decoded();
        if self.bg_pic_bmp.is_valid() && self.bg_pic_w > 0 && self.bg_pic_h > 0 {
            let mode = match self.props.back_pic_mode {
                1 => 1,
                2 => 2,
                _ => 0,
            };
            draw_image_mode(
                hdc,
                self.bg_pic_bmp.get(),
                self.bg_pic_w,
                self.bg_pic_h,
                self.bg_pic_alpha,
                client,
                Some(dirty),
                mode,
                bg,
                false,
            );
        }
        w32::RestoreDC(hdc, saved);
    }

    pub(super) unsafe fn recreate_backing(&mut self, preserve: bool) {
        if self.in_design_mode || self.props.auto_redraw == 0 {
            return;
        }
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let mut client = w32::RECT::default();
        w32::GetClientRect(self.hwnd, &mut client);
        let w = (client.right - client.left).max(1);
        let h = (client.bottom - client.top).max(1);

        let screen = w32::GetDC(self.hwnd);
        if screen.is_null() {
            return;
        }
        let next_dc = ScopedHDC::new(w32::CreateCompatibleDC(screen));
        let next_bmp = ScopedHBitmap::new(gdi::CreateCompatibleBitmap(screen, w, h));
        if !next_dc.is_valid() || !next_bmp.is_valid() {
            w32::ReleaseDC(self.hwnd, screen);
            return;
        }
        let next_old = w32::SelectObject(next_dc.get(), next_bmp.get());
        if next_old.is_null() || (next_old as isize) == -1 {
            w32::ReleaseDC(self.hwnd, screen);
            return;
        }

        self.clear_panel_pixels(
            next_dc.get(),
            w32::RECT {
                left: 0,
                top: 0,
                right: w,
                bottom: h,
            },
        );
        if self.backing_dc.is_valid()
            && self.backing_bmp.is_valid()
            && preserve
            && (self.props.pic.is_empty() || self.props.back_pic_mode != 2)
        {
            let cw = w.min(self.backing_w);
            let ch = h.min(self.backing_h);
            if cw > 0 && ch > 0 {
                w32::BitBlt(next_dc.get(), 0, 0, cw, ch, self.backing_dc.get(), 0, 0, w32::SRCCOPY);
            }
        }
        w32::ReleaseDC(self.hwnd, screen);

        self.drop_backing();
        self.backing_dc = next_dc;
        self.backing_bmp = next_bmp;
        self.backing_old_bmp = next_old;
        self.backing_w = w;
        self.backing_h = h;
    }

    pub(super) unsafe fn prepare_dc(&self, hdc: Handle, is_text: bool) {
        if hdc.is_null() {
            return;
        }
        gdi::SetMapMode(hdc, gdi::MM_TEXT);
        set_draw_unit(hdc, self.props.unit);

        let pen = if self.pen_handle.is_valid() {
            self.pen_handle.get()
        } else {
            w32::GetStockObject(gdi::BLACK_PEN)
        };
        let brush = if self.brush_handle.is_valid() {
            self.brush_handle.get()
        } else {
            w32::GetStockObject(gdi::WHITE_BRUSH)
        };
        let font = if self.font_handle.is_valid() {
            self.font_handle.get()
        } else {
            w32::GetStockObject(w32::DEFAULT_GUI_FONT)
        };
        w32::SelectObject(hdc, pen);
        w32::SelectObject(hdc, brush);
        w32::SelectObject(hdc, font);

        let fg = if is_text {
            self.props.text_color
        } else {
            self.props.brush_color
        };
        w32::SetTextColor(hdc, fg & 0x00FF_FFFF);
        let transparent = self.props.text_back_color == CLR_DEFAULT;
        w32::SetBkMode(hdc, if transparent { w32::TRANSPARENT } else { w32::OPAQUE });
        let bk = if transparent {
            resolve_back_color(self.props.back_color)
        } else {
            self.props.text_back_color & 0x00FF_FFFF
        };
        w32::SetBkColor(hdc, bk);
        gdi::SetROP2(hdc, self.props.draw_rop2.clamp(0, 15) + 1);
        w32::SetStretchBltMode(hdc, w32::COLORONCOLOR);
        gdi::SetPolyFillMode(hdc, gdi::WINDING);
    }

    pub(super) unsafe fn run_draw_op(&mut self, is_text: bool, f: impl Fn(&mut DrawPanelState, Handle, bool)) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let surface = BorrowedOrWindowDC::new(self.hwnd, self.active_draw_dc);
        let backing = if self.backing_dc.is_valid() && self.backing_bmp.is_valid() {
            self.backing_dc.get()
        } else {
            ptr::null_mut()
        };
        if !backing.is_null() && backing != surface.get() {
            let buffer = BorrowedOrWindowDC::new(self.hwnd, backing);
            if !buffer.get().is_null() {
                self.prepare_dc(buffer.get(), is_text);
                f(self, buffer.get(), surface.get().is_null());
            }
        }
        if !surface.get().is_null() {
            self.prepare_dc(surface.get(), is_text);
            f(self, surface.get(), true);
        }
    }
}
