#[cfg(windows)]
use core::ffi::c_void;

#[cfg(windows)]
use edk::abi::MDataInf;

use super::model::{
    DlgItemSpec, DlgTemplateState, WS_CHILD, WS_TABSTOP, WS_VISIBLE,
};
#[cfg(windows)]
use super::model::{ensure_obj, DS_SETFONT, WS_BORDER, WS_CAPTION, WS_POPUP, WS_VSCROLL};
#[cfg(windows)]
use super::*;

#[test]
fn dlg_template_dword_alignment_and_roundtrip() {
    let mut st = DlgTemplateState::default();
    st.title = "测试对话框".to_owned();
    st.width = 322;
    st.height = 290;
    st.items.push(DlgItemSpec {
        id: 1115,
        class_name: "Static".to_owned(),
        text: "查找：".to_owned(),
        x: 7,
        y: 10,
        cx: 28,
        cy: 8,
        style: WS_CHILD | WS_VISIBLE,
        ex_style: 0,
    });
    st.items.push(DlgItemSpec {
        id: 1,
        class_name: "Button".to_owned(),
        text: "确认(&O)".to_owned(),
        x: 219,
        y: 265,
        cx: 45,
        cy: 18,
        style: WS_CHILD | WS_VISIBLE | WS_TABSTOP | 1,
        ex_style: 0,
    });
    let raw = st.to_bytes();
    assert!(raw.len() > 40);
    // Header cdit == 2 at offset 8
    let cdit = u16::from_le_bytes([raw[8], raw[9]]);
    assert_eq!(cdit, 2);
    let cx = i16::from_le_bytes([raw[14], raw[15]]);
    let cy = i16::from_le_bytes([raw[16], raw[17]]);
    assert_eq!((cx, cy), (322, 290));
}

#[cfg(windows)]
#[test]
fn dlg_template_modeless_live_checklist_basic() {
    let mut st = DlgTemplateState::default();
    st.title = "Win32勾选列表测试".to_owned();
    st.width = 200;
    st.height = 120;
    st.style = WS_POPUP | WS_CAPTION | DS_SETFONT;
    st.items.push(DlgItemSpec {
        id: 1036,
        class_name: "ListBox".to_owned(),
        text: String::new(),
        x: 6,
        y: 6,
        cx: 180,
        cy: 80,
        style: WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_BORDER | 0x0151,
        ex_style: 0,
    });
    st.items.push(DlgItemSpec {
        id: 1011,
        class_name: "Edit".to_owned(),
        text: "初始文本".to_owned(),
        x: 6,
        y: 92,
        cx: 180,
        cy: 14,
        style: WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER,
        ex_style: 0,
    });
    st.check_list_ids.insert(1036);

    let mut slot_val: usize = 0;
    let data = ensure_obj(&mut slot_val).unwrap();
    *data.lock().unwrap() = st;

    let mut recv = MDataInf::default();
    recv.dt_data_type = DLG_TPL_DATA_TYPE;
    recv.value.compound_data = (&mut slot_val as *mut usize).cast();

    let hdlg = create_modeless(&[recv]);
    assert_ne!(hdlg, 0);
    assert_eq!(get_item_text(hdlg, 1011), "初始文本");
    assert!(set_item_text(hdlg, 1011, "更新后的UTF8文本"));
    assert_eq!(get_item_text(hdlg, 1011), "更新后的UTF8文本");

    let r0 = chk_add(hdlg, 1036, "系统核心支持库 5.7 版", 1, true, false);
    let r1 = chk_add(hdlg, 1036, "扩展界面支持库一 2.0 版", 2, false, true);
    assert_eq!(r0, 0);
    assert_eq!(r1, 1);
    assert_eq!(chk_count(hdlg, 1036), 2);
    assert!(chk_is_checked(hdlg, 1036, 0));
    assert!(!chk_is_checked(hdlg, 1036, 1));
    assert!(chk_set_checked(hdlg, 1036, 1, true));
    assert!(chk_is_checked(hdlg, 1036, 1));
    assert_eq!(chk_get_data(hdlg, 1036, 1), 2);

    assert!(end_dialog_hwnd(hdlg as *mut c_void, 0));
    obj_release(slot_val);
}
