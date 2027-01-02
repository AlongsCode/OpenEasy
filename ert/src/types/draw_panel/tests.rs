use super::*;
use crate::runtime::ui_common;

#[test]
fn draw_panel_live_auto_redraw_primitives_gradient_pic_and_capture() {
    let _guard = crate::TEST_HOST_LOCK
        .lock()
        .unwrap_or_else(|e| e.into_inner());
    let prev_notify = edk::host::get_notify_sys();
    edk::host::set_notify_sys(None);
    unsafe {
        ensure_window_class_registered("KrnlnRsDpTestHost", 0, ptr::null_mut());
        let host = create_window_utf8(
            0,
            "KrnlnRsDpTestHost",
            "",
            w32::WS_POPUP,
            0,
            0,
            240,
            180,
            ptr::null_mut(),
            ptr::null_mut(),
        );
        assert!(!host.is_null());

        let mut init = DrawPanelProps::default();
        init.auto_redraw = 1;
        init.back_color = 0x00FF_FFFF;
        init.brush_style = 1;
        init.brush_color = 0x0000_00FF; // red
        let mut wr = PropWriter::new();
        init.save(&mut wr);
        let mut blob = wr.into_bytes();

        let fid = 0x7007u32;
        let uid = 0x0008_0001u32;
        let hunit = create_draw_panel(
            blob.as_mut_ptr(),
            blob.len() as i32,
            w32::WS_VISIBLE,
            host,
            701,
            ptr::null_mut(),
            0,
            0,
            160,
            120,
            fid,
            uid,
            ptr::null_mut(),
            0,
        );
        assert_ne!(hunit, 0);
        let hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
        assert!(!hwnd.is_null() && w32::IsWindow(hwnd) != 0);
        assert_eq!(
            w32::SendMessageW(hwnd, ui_common::WM_EDK_QUERY_REFLECT, 0, 0),
            ui_common::EDK_REFLECT_MAGIC
        );

        let uref = UnitRef {
            form_id: fid,
            unit_id: uid,
        };

        // Read-only width/height props (15/16)
        let mut out = UnitPropertyValue::zeroed();
        assert_eq!(get_property_data_draw_panel(hunit, 15, &mut out), 1);
        assert_eq!(out.int_val, 160);
        assert_eq!(get_property_data_draw_panel(hunit, 16, &mut out), 1);
        assert_eq!(out.int_val, 120);

        // SetPixel + GetPixel on backing DC
        dp_set_pixel(uref, 10, 12, 0x0012_3456);
        assert_eq!(dp_get_pixel(uref, 10, 12), 0x0012_3456);

        // Primitives + multi-stop gradient + polygon + capture BMP24
        dp_fill_rect(uref, 20, 20, 40, 40);
        assert_eq!(dp_get_pixel(uref, 25, 25), 0x0000_00FF);
        dp_line_to(uref, 0, 0, 15, 15);
        dp_ellipse(uref, 50, 10, 80, 40);
        dp_round_rect(uref, 10, 50, 60, 90, 8, None);
        dp_polygon(uref, &[70, 50, 100, 50, 85, 80], None);
        dp_draw_jb_rect(uref, 100, 10, 40, 40, Some(2), 0x0000_00FF, &[0x00FF_0000]);

        // Load image via runtime::image + measure + draw
        let captured = dp_get_pic(uref, None, None);
        assert!(captured.len() > 54 && &captured[..2] == b"BM");
        let pic_id = image::load_picture_bytes(&captured);
        assert!(pic_id > 0);
        assert_eq!(dp_measure_pic(uref, edk::IntPtr(pic_id as isize), true), 160);
        assert_eq!(dp_measure_pic(uref, edk::IntPtr(pic_id as isize), false), 120);
        dp_draw_pic(
            uref,
            edk::IntPtr(pic_id as isize),
            0,
            0,
            Some(32),
            Some(24),
            Some(1),
        );
        assert!(image::unload_picture(pic_id));

        // Unit conversion in 0.1mm mode (unit=1)
        let mut v = UnitPropertyValue::zeroed();
        v.int_val = 1;
        notify_property_changed_draw_panel(hunit, 5, &mut v, ptr::null_mut());
        let px_for_100 = dp_cnv_unit(uref, 100, 1);
        assert!(px_for_100 > 0);
        let round_back = dp_cnv_unit(uref, px_for_100, 3);
        assert!((round_back - 100).abs() <= 5);

        // Pattern brush 0..55 basic check
        for bs in [0i32, 1, 2, 7, 8, 30, 55] {
            let hbr = ScopedHBrush::new(create_draw_brush(bs, 0x0033_6699));
            assert!(hbr.is_valid(), "brush_style {bs} failed");
        }

        w32::DestroyWindow(host);
    }
    edk::host::set_notify_sys(prev_notify);
}
