use core::ffi::{c_char, CStr};
use core::mem::size_of;
use core::ptr;

use edk::abi::UnitPropertyValue;

use crate::runtime::ui_common::{create_hbitmap_premul, w32, ScopedHBitmap};
use crate::types::draw_panel::draw_common::{draw_picture_handle, gdi};

use super::dyn_print;
use super::unit::{
    create_unit, find_printer_ptr, get_all_property_data, get_property_data,
    notify_property_changed,
};

#[test]
fn printer_abi_struct_sizes() {
    #[cfg(target_pointer_width = "32")]
    {
        assert_eq!(size_of::<dyn_print::PRINTDLGW>(), 66);
        assert_eq!(size_of::<dyn_print::OPENFILENAMEW>(), 88);
        assert_eq!(size_of::<dyn_print::PRINTER_DEFAULTSW>(), 12);
        assert_eq!(size_of::<dyn_print::FORM_INFO_1W>(), 32);
    }
    #[cfg(target_pointer_width = "64")]
    {
        assert_eq!(size_of::<dyn_print::PRINTDLGW>(), 120);
        assert_eq!(size_of::<dyn_print::OPENFILENAMEW>(), 152);
        assert_eq!(size_of::<dyn_print::PRINTER_DEFAULTSW>(), 24);
        assert_eq!(size_of::<dyn_print::FORM_INFO_1W>(), 40);
    }
    assert_eq!(size_of::<dyn_print::DEVNAMES>(), 8);
    assert_eq!(size_of::<dyn_print::DEVMODEW>(), 220);
}

#[test]
fn printer_dynamic_loaders_and_live_memory_dc_pipeline() {
    unsafe {
        // Verify dynamic library resolution (ZERO static imports of comdlg32 / winspool).
        let cd = dyn_print::comdlg();
        assert!(cd.print_dlg_w.is_some());
        assert!(cd.get_save_file_name_w.is_some());
        let ws = dyn_print::winspool();
        assert!(ws.get_default_printer_w.is_some());
        assert!(ws.open_printer_w.is_some());
        assert!(ws.close_printer.is_some());
        assert!(ws.document_properties_w.is_some());
        assert!(ws.add_form_w.is_some());
        assert!(ws.set_form_w.is_some());
        assert!(ws.delete_form_w.is_some());
        assert!(ws.get_form_w.is_some());
        assert!(ws.enum_forms_w.is_some());

        // Create live runtime Printer unit via ITF_CREATE_UNIT.
        let hunit = create_unit(
            ptr::null_mut(),
            0,
            0,
            ptr::null_mut(),
            1001,
            ptr::null_mut(),
            0,
            0,
            32,
            32,
            1,
            2,
            ptr::null_mut(),
            0,
        );
        assert_ne!(hunit, 0);

        // Mutate properties and read back via NotifyPropertyChanged / GetPropertyData.
        let mut title_bytes = *b"InvoiceJob\0";
        let mut pv = UnitPropertyValue::zeroed();
        pv.text = title_bytes.as_mut_ptr() as *mut c_char;
        notify_property_changed(hunit, 10, &mut pv, ptr::null_mut());

        let mut out = UnitPropertyValue::zeroed();
        assert_ne!(get_property_data(hunit, 10, &mut out), 0);
        assert!(!out.text.is_null());
        assert_eq!(CStr::from_ptr(out.text).to_str().unwrap(), "InvoiceJob");

        // Set unit = 0 (pixels) and left_space = 4, top_space = 4.
        pv = UnitPropertyValue::zeroed();
        pv.int_val = 0;
        notify_property_changed(hunit, 0, &mut pv, ptr::null_mut());
        pv.int_val = 4;
        notify_property_changed(hunit, 18, &mut pv, ptr::null_mut());
        notify_property_changed(hunit, 19, &mut pv, ptr::null_mut());

        // Attach an in-memory compatible DC (no physical printer dialog) to verify GDI draw path.
        let screen_dc = w32::GetDC(ptr::null_mut());
        let mem_dc = w32::CreateCompatibleDC(screen_dc);
        let bmp = ScopedHBitmap::new(gdi::CreateCompatibleBitmap(screen_dc, 64, 64));
        w32::ReleaseDC(ptr::null_mut(), screen_dc);
        let old_bmp = w32::SelectObject(mem_dc, bmp.get());

        let st_ptr = find_printer_ptr(hunit);
        assert!(!st_ptr.is_null());
        let hwnd = (*st_ptr).hwnd;
        {
            let st = &mut *st_ptr;
            st.print_dc.reset(mem_dc);
            st.page_active = true;
            st.recreate_pen();
            st.recreate_brush();
            st.recreate_font();
            st.apply_map_mode();
            st.begin_draw(false);
            w32::SetPixelV(st.print_dc.get(), 10, 12, 0x0000_00FF);
            let px = gdi::GetPixel(st.print_dc.get(), 10, 12);
            assert_eq!(px & 0x00FF_FFFF, 0x0000_00FF);

            // Verify picture blit via draw_common on printer DC.
            let img = crate::runtime::image::ImageRgba {
                width: 4,
                height: 4,
                rgba: vec![0, 255, 0, 255].repeat(16),
                format: crate::runtime::image::ImageFormat::Bmp,
                has_alpha: false,
                hotspot_x: 0,
                hotspot_y: 0,
            };
            let hb = ScopedHBitmap::new(create_hbitmap_premul(&img));
            assert!(draw_picture_handle(
                st.print_dc.get(),
                hb.get() as usize,
                20,
                20,
                -1,
                -1,
                1,
                false,
            ));
            let gpx = gdi::GetPixel(st.print_dc.get(), 21, 21);
            assert_eq!(gpx & 0x00FF_FFFF, 0x0000_FF00);
            st.end_draw();

            // Detach bitmap cleanly before ScopedHDC deletes mem_dc.
            w32::SelectObject(st.print_dc.get(), old_bmp);
            st.page_active = false;
            st.print_dc.reset(ptr::null_mut());
        }

        // GetAllPropertyData round-trip
        let hmem = get_all_property_data(hunit);
        assert!(!hmem.is_null());
        w32::GlobalFree(hmem);

        w32::DestroyWindow(hwnd);
    }
}
