use super::*;

/// Creates a standard non-visual component HWND (visible bordered design box in design mode,
/// hidden child or `HWND_MESSAGE` window at runtime). Shared by NProvider/DBProvider/ODBCDB/ODBCProvider.
#[cfg(windows)]
pub(crate) unsafe fn create_non_visual_window(
    class_name: &str,
    style: u32,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    h_parent: Handle,
    u_id: u32,
    in_design: bool,
) -> Handle {
    let cls = if class_name.is_empty() {
        "_EL_NonVisualUnit"
    } else {
        class_name
    };
    let null_br = w32::GetStockObject(ds_w32::NULL_BRUSH);
    ensure_window_class_registered(cls, w32::CS_DBLCLKS, null_br);

    if in_design {
        let wnd_style = style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS | w32::WS_BORDER;
        let w = if cx > 0 { cx } else { 28 };
        let h = if cy > 0 { cy } else { 28 };
        return crate::runtime::ui_common::create_window_utf8(
            0,
            cls,
            "",
            wnd_style,
            x,
            y,
            w,
            h,
            h_parent,
            (u_id as usize) as Handle,
        );
    }

    if !h_parent.is_null() && w32::IsWindow(h_parent) != 0 {
        let wnd_style = (style & !w32::WS_VISIBLE) | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
        return crate::runtime::ui_common::create_window_utf8(
            0,
            cls,
            "",
            wnd_style,
            0,
            0,
            0,
            0,
            h_parent,
            (u_id as usize) as Handle,
        );
    }

    crate::runtime::ui_common::create_window_utf8(
        0,
        cls,
        "",
        w32::WS_POPUP,
        0,
        0,
        0,
        0,
        ds_w32::HWND_MESSAGE,
        ptr::null_mut(),
    )
}

/// Paints a non-visual component's design-time `.rc` icon centered inside its client rect.
#[cfg(windows)]
pub(crate) unsafe fn paint_centered_bmp_resource(hdc: Handle, rc: &w32::RECT, bmp_id: u32) {
    if hdc.is_null() {
        return;
    }
    let w = rc.right - rc.left;
    let h = rc.bottom - rc.top;
    if w <= 0 || h <= 0 {
        return;
    }
    w32::FillRect(hdc, rc, ds_w32::GetSysColorBrush(ds_w32::COLOR_BTNFACE));
    let mut edge_rc = *rc;
    w32::DrawEdge(hdc, &mut edge_rc, ds_w32::EDGE_RAISED, ds_w32::BF_RECT);
    if bmp_id == 0 {
        return;
    }
    let hbm = ds_w32::LoadBitmapW(
        crate::runtime::ui_common::current_hmodule(),
        (bmp_id as usize) as *const u16,
    );
    if hbm.is_null() {
        return;
    }
    let mut bm = ds_w32::BITMAP {
        bmType: 0,
        bmWidth: 0,
        bmHeight: 0,
        bmWidthBytes: 0,
        bmPlanes: 0,
        bmBitsPixel: 0,
        bmBits: ptr::null_mut(),
    };
    if ds_w32::GetObjectW(hbm, size_of::<ds_w32::BITMAP>() as i32, (&mut bm as *mut ds_w32::BITMAP) as *mut c_void) > 0 {
        let mem = w32::CreateCompatibleDC(hdc);
        if !mem.is_null() {
            let old = w32::SelectObject(mem, hbm);
            let dx = rc.left + (w - bm.bmWidth) / 2;
            let dy = rc.top + (h - bm.bmHeight) / 2;
            w32::BitBlt(hdc, dx, dy, bm.bmWidth, bm.bmHeight, mem, 0, 0, w32::SRCCOPY);
            w32::SelectObject(mem, old);
            w32::DeleteDC(mem);
        }
    }
    w32::DeleteObject(hbm);
}
