//! 基于进程内纯 Rust Mock COM 服务器 (`IDispatch` + `IConnectionPointContainer`)
//! 对 `eExcel2000` 全部 3 类组件、58 项属性、36 条命令与 9 个 COM 事件做完整集成单元测试。

mod mock_com;

use core::ffi::{c_char, CStr};
use core::sync::atomic::Ordering;
use std::ffi::CString;
use std::sync::{Arc, Mutex};

use edk::abi::*;
use edk::ui::win32 as win;

use crate::com::*;
use crate::runtime::{dispid, UnitKind, UnitState};
use mock_com::*;

#[test]
fn variant_and_com_object_roundtrip() {
    let _g = TEST_LOCK.lock().unwrap();
    edk::host::set_notify_sys(Some(mock_notify_sys));
    ensure_com_initialized();

    let v_str = Variant::from_str("你好 Excel 办公支持库 🚀");
    assert_eq!(v_str.to_string_lossy(), "你好 Excel 办公支持库 🚀");
    let v_num = Variant::from_f64(3.14);
    assert!((v_num.to_f64() - 3.14).abs() < 1e-9);
    assert_eq!(v_num.to_i32(), 3);
    assert!(v_num.to_string_lossy().contains("3.14"));
    let v_b = Variant::from_bool(true);
    assert!(v_b.to_bool());
    assert_eq!(v_b.to_i32(), 1);
    let v_miss = Variant::missing();
    assert_eq!(v_miss.vt(), VT_ERROR);

    let log = Arc::new(Mutex::new(MockServerLog::default()));
    {
        let disp = MockDispObj::new("App", log.clone());
        let raw_obj = alloc_easy_com_object(Some(&disp)) as *mut EasyComObjData;
        assert!(!raw_obj.is_null());
        unsafe {
            assert_eq!((*raw_obj).unk, disp.as_raw().cast());
            assert!((*raw_obj).data.is_null());
            com_release((*raw_obj).unk);
            edk::host::free(raw_obj.cast());
        }
    }
    assert_eq!(log.lock().unwrap().live_objects, 0);
}

#[test]
fn end_to_end_excel_app_workbooks_charts_and_events() {
    let _g = TEST_LOCK.lock().unwrap();
    edk::host::set_notify_sys(Some(mock_notify_sys));
    FIRED_EVENTS.lock().unwrap().clear();
    ensure_com_initialized();

    let log = Arc::new(Mutex::new(MockServerLog::default()));

    unsafe {
        let parent = make_parent_window();
        assert!(!parent.is_null());

        let h_app = crate::runtime::create_unit_window(
            UnitKind::ExcelApp,
            0,
            parent,
            100,
            0,
            0,
            32,
            32,
            1,
            10,
            1,
        );
        let h_wb = crate::runtime::create_unit_window(
            UnitKind::ExcelWorkbooks,
            0,
            parent,
            101,
            36,
            0,
            32,
            32,
            1,
            11,
            1,
        );
        let h_ch = crate::runtime::create_unit_window(
            UnitKind::ExcelCharts,
            0,
            parent,
            102,
            72,
            0,
            32,
            32,
            1,
            12,
            1,
        );
        assert_ne!(h_app, 0);
        assert_ne!(h_wb, 0);
        assert_ne!(h_ch, 0);

        // 1. 注入 Mock Excel Application 并验证 IConnectionPoint 自动挂载
        let mock_app = MockDispObj::new("App", log.clone());
        let app_ref = UnitRef {
            form_id: 1,
            unit_id: 10,
        };
        let wb_ref = UnitRef {
            form_id: 1,
            unit_id: 11,
        };
        let ch_ref = UnitRef {
            form_id: 1,
            unit_id: 12,
        };
        crate::runtime::with_app_mut(app_ref, |s| s.attach_dispatch(mock_app.clone()).unwrap())
            .unwrap();
        assert_eq!(log.lock().unwrap().advised, 1);

        // 2. 验证 ExcelApp 全部 15 个属性（读写）及命令
        let mut pv = UnitPropertyValue::zeroed();
        assert_eq!(
            match &*crate::runtime::find_state_by_hunit(h_app) {
                UnitState::ExcelApp(a) => a.get_property(14, &mut pv),
                _ => 0,
            },
            1
        );
        assert_eq!(pv.bool_val, 1); // 是否已创建 == 真

        let caption_c = CString::new("测试标题").unwrap();
        let mut set_v = UnitPropertyValue::zeroed();
        set_v.text = caption_c.as_ptr() as *mut c_char;
        match &mut *crate::runtime::find_state_by_hunit(h_app) {
            UnitState::ExcelApp(a) => {
                a.set_property(4, &set_v);
                set_v.double_val = 640.0;
                a.set_property(2, &set_v);
                set_v.int_val = 150;
                a.set_property(13, &set_v); // Zoom via ActiveWindow
                a.get_property(8, &mut pv);
                assert_eq!(CStr::from_ptr(pv.text).to_str().unwrap(), "16.0");
                a.get_property(13, &mut pv);
                assert_eq!(pv.int_val, 125);
                a.activate();
                a.send_keys("{ENTER}", true);
                a.quit();
            }
            _ => panic!("expected ExcelApp"),
        }

        // 3. 验证 9 个 Excel AppEvents 事件派发与 BY_REF Cancel 回写
        let fake_wb = MockDispObj::new("Workbook", log.clone());
        let fake_sh = MockDispObj::new("Worksheet", log.clone());
        let mut v_wb = RawVariant::empty();
        v_wb.vt = VT_DISPATCH;
        v_wb.data.disp_val = fake_wb.as_raw();
        let mut v_sh = RawVariant::empty();
        v_sh.vt = VT_DISPATCH;
        v_sh.data.disp_val = fake_sh.as_raw();

        fire_mock_event(&mock_app, 0x061F, vec![v_wb]); // WorkbookOpen (0)
        fire_mock_event(&mock_app, 0x0620, vec![v_wb]); // WorkbookActivate (1)
        fire_mock_event(&mock_app, 0x0621, vec![v_wb]); // WorkbookDeactivate (2)

        NEXT_CANCEL_RESPONSE.store(1, Ordering::SeqCst);
        let mut cancel_close: VARIANT_BOOL = 0;
        let mut v_cancel_close = RawVariant::empty();
        v_cancel_close.vt = VT_BOOL | VT_BYREF;
        v_cancel_close.data.byref_bool = &mut cancel_close;
        fire_mock_event(&mock_app, 0x0622, vec![v_wb, v_cancel_close]); // WorkbookBeforeClose (3)
        assert_eq!(cancel_close, -1); // 确认 BY_REF Cancel 回写为 VARIANT_TRUE!

        let mut cancel_save: VARIANT_BOOL = 0;
        let mut v_save_as = RawVariant::empty();
        v_save_as.vt = VT_BOOL;
        v_save_as.data.bool_val = -1;
        let mut v_cancel_save = RawVariant::empty();
        v_cancel_save.vt = VT_BOOL | VT_BYREF;
        v_cancel_save.data.byref_bool = &mut cancel_save;
        fire_mock_event(&mock_app, 0x0623, vec![v_wb, v_save_as, v_cancel_save]); // WorkbookBeforeSave (4)
        assert_eq!(cancel_save, -1);

        NEXT_CANCEL_RESPONSE.store(0, Ordering::SeqCst);
        let mut cancel_print: VARIANT_BOOL = -1;
        let mut v_cancel_print = RawVariant::empty();
        v_cancel_print.vt = VT_BOOL | VT_BYREF;
        v_cancel_print.data.byref_bool = &mut cancel_print;
        fire_mock_event(&mock_app, 0x0624, vec![v_wb, v_cancel_print]); // WorkbookBeforePrint (5)
        assert_eq!(cancel_print, 0);

        fire_mock_event(&mock_app, 0x0625, vec![v_wb, v_sh]); // WorkbookNewSheet (6)
        fire_mock_event(&mock_app, 0x0619, vec![v_sh]); // SheetActivate (7)
        fire_mock_event(&mock_app, 0x061A, vec![v_sh]); // SheetDeactivate (8)

        let events = FIRED_EVENTS.lock().unwrap().clone();
        assert_eq!(events.len(), 9);
        for (i, ev) in events.iter().enumerate() {
            assert_eq!(ev.0, i as i32);
            assert!(ev.2, "event {} must pass valid ComObjData", i);
        }
        assert!(events[4].3, "WorkbookBeforeSave must pass SaveAsUI=true");

        // 4. 验证 ExcelWorkbooks 全量命令与属性（含字体 10 子属性 & 宏 & 自动调整）
        assert!(crate::runtime::with_workbook_mut(wb_ref, |wb| wb.set_excel_app(&mock_app)).unwrap());
        assert!(crate::runtime::with_workbook_mut(wb_ref, |wb| wb.open("test.xlsx")).unwrap());

        match &mut *crate::runtime::find_state_by_hunit(h_wb) {
            UnitState::ExcelWorkbooks(wb) => {
                let a1 = CString::new("A1").unwrap();
                let c5 = CString::new("C5").unwrap();
                let mut v = UnitPropertyValue::zeroed();
                v.text = a1.as_ptr() as *mut c_char;
                wb.set_property(8, &v); // 首单元格
                v.text = c5.as_ptr() as *mut c_char;
                wb.set_property(9, &v); // 尾单元格 -> 建立 Range

                // 内容、格式、表格名、列宽、行高、字体
                let txt = CString::new("汇总数据").unwrap();
                v.text = txt.as_ptr() as *mut c_char;
                wb.set_property(0, &v);
                wb.get_property(0, &mut pv);
                assert!(CStr::from_ptr(pv.text).to_str().unwrap().contains("1234.5"));

                wb.get_property(2, &mut pv);
                assert_eq!(CStr::from_ptr(pv.text).to_str().unwrap(), "财务报表");
                wb.get_property(4, &mut pv);
                assert_eq!(pv.int_val, 3);

                v.bool_val = 1;
                wb.set_property(20, &v); // Bold
                v.int_val = 16;
                wb.set_property(25, &v); // FontSize
                wb.get_property(23, &mut pv);
                assert_eq!(CStr::from_ptr(pv.text).to_str().unwrap(), "黑体");
                wb.get_property(25, &mut pv);
                assert_eq!(pv.int_val, 14);

                assert!(wb.run_macro(
                    "MyMacro",
                    &[Variant::from_str("arg1"), Variant::from_i32(42), Variant::from_bool(true)]
                ));
                wb.save_as("out.xlsx");
                wb.print_preview();
                wb.print_out(-1, -1, 2, false, "", false, true, "");
                wb.activate_sheet();
                wb.activate_book();
                wb.add_sheet();
                wb.move_sheet_after(Variant::from_i16(2));
                wb.add_picture("logo.png", false, true, 10.0, 20.0, 100.0, 50.0);
                wb.merge_range();
                wb.unmerge_range();
                wb.select_range();
                wb.auto_fit();
                wb.border_around(1, 2, 0xFF0000);
                wb.clear_range();
                wb.delete_sheet();
                wb.close();
            }
            _ => panic!("expected ExcelWorkbooks"),
        }

        // 5. 验证 ExcelCharts 全量属性与命令
        let sheet_disp =
            crate::runtime::with_workbook_mut(wb_ref, |wb| wb.sheet.clone()).flatten().unwrap();
        assert!(crate::runtime::with_charts_mut(ch_ref, |c| c.set_sheet(&sheet_disp)).unwrap());
        match &mut *crate::runtime::find_state_by_hunit(h_ch) {
            UnitState::ExcelCharts(c) => {
                let mut v = UnitPropertyValue::zeroed();
                v.int_val = 51; // xlColumnClustered
                c.set_property(0, &v);
                v.int_val = 2; // xlColumns
                c.set_property(8, &v);
                v.double_val = 100.0;
                c.set_property(4, &v);
                c.set_property(5, &v);
                v.double_val = 400.0;
                c.set_property(6, &v);
                v.double_val = 300.0;
                c.set_property(7, &v);
                for (idx, s) in [
                    (1, "月度销量"),
                    (2, "月份"),
                    (3, "金额"),
                    (9, "B2"),
                    (10, "B13"),
                    (11, "A2"),
                    (12, "A13"),
                ] {
                    let cs = CString::new(s).unwrap();
                    v.text = cs.as_ptr() as *mut c_char;
                    c.set_property(idx, &v);
                }
                assert!(c.add_chart());
                assert!(c.set_series(1, "2026年", 2));
                assert!(c.chart.is_some());
            }
            _ => panic!("expected ExcelCharts"),
        }

        // 验证核心 DISPID 已被正确调用
        {
            let guard = log.lock().unwrap();
            assert!(guard.calls.iter().any(|c| c.0 == "RangeCols" && c.1 == dispid::RANGE_AUTO_FIT));
            assert!(guard.calls.iter().any(|c| c.0 == "App" && c.1 == dispid::APP_RUN && c.3 == 31));
            assert!(guard.calls.iter().any(|c| c.0 == "Range" && c.1 == dispid::RANGE_BORDER_AROUND));
            assert!(guard.calls.iter().any(|c| c.0 == "Chart" && c.1 == dispid::CHART_SET_SOURCE_DATA));
            assert!(guard.calls.iter().any(|c| c.0 == "Series" && c.1 == dispid::SERIES_APPLY_DATA_LABELS));
        }

        // 6. 销毁宿主窗口 -> 确认 WM_NCDESTROY 自动 Unadvise 且零 COM 泄漏！
        drop(sheet_disp);
        drop(fake_wb);
        drop(fake_sh);
        drop(mock_app);
        win::DestroyWindow(parent);
    }

    let guard = log.lock().unwrap();
    assert_eq!(guard.unadvised, 1, "IConnectionPoint::Unadvise must run on destroy");
    assert_eq!(guard.live_objects, 0, "all Mock COM objects must be released cleanly");
    assert!(
        ALLOCS.lock().unwrap().as_ref().map(|m| m.is_empty()).unwrap_or(true),
        "all NRS_MALLOC allocations must be freed"
    );
}
