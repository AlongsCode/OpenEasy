use edk::abi::MDataInf;

use crate::runtime::value;

use super::model::{
    ensure_obj, extract_slot, DlgItemSpec, DEFAULT_DLG_STYLE, WS_BORDER, WS_CHILD, WS_GROUP,
    WS_HSCROLL, WS_TABSTOP, WS_VISIBLE, WS_VSCROLL,
};

// 模板构建公共方法实现

pub fn op_init(args: &[MDataInf]) -> bool {
    let Some(data) = args
        .first()
        .and_then(|a| unsafe { ensure_obj(extract_slot(a)) })
    else {
        return false;
    };
    let title = value::arg_text(args, 1).to_owned();
    let width = value::arg_i32(args, 2, 240).clamp(16, 4096) as i16;
    let height = value::arg_i32(args, 3, 160).clamp(16, 4096) as i16;
    let font_name = if value::is_empty_arg(args, 4) {
        "宋体".to_owned()
    } else {
        value::arg_text(args, 4).to_owned()
    };
    let font_size = value::arg_i32(args, 5, 9).clamp(0, 200) as u16;
    let style = if value::is_empty_arg(args, 6) {
        DEFAULT_DLG_STYLE
    } else {
        value::arg_i32(args, 6, DEFAULT_DLG_STYLE as i32) as u32
    };
    let ex_style = if value::is_empty_arg(args, 7) {
        0
    } else {
        value::arg_i32(args, 7, 0) as u32
    };
    let mut st = data.lock().unwrap_or_else(|e| e.into_inner());
    st.title = title;
    st.width = width;
    st.height = height;
    st.font_name = font_name;
    st.font_size = font_size;
    st.style = style;
    st.ex_style = ex_style;
    st.items.clear();
    st.raw_override = None;
    st.check_list_ids.clear();
    true
}

pub fn op_load_bin(args: &[MDataInf]) -> bool {
    let Some(data) = args
        .first()
        .and_then(|a| unsafe { ensure_obj(extract_slot(a)) })
    else {
        return false;
    };
    let bytes = value::arg_bytes(args, 1);
    if bytes.len() < 18 {
        return false;
    }
    let mut st = data.lock().unwrap_or_else(|e| e.into_inner());
    st.items.clear();
    st.check_list_ids.clear();
    st.raw_override = Some(bytes.to_vec());
    true
}

pub fn op_to_bin(args: &[MDataInf]) -> Vec<u8> {
    let Some(data) = args
        .first()
        .and_then(|a| unsafe { ensure_obj(extract_slot(a)) })
    else {
        return Vec::new();
    };
    let st = data.lock().unwrap_or_else(|e| e.into_inner());
    st.to_bytes()
}

#[allow(clippy::too_many_arguments)]
fn push_item(
    args: &[MDataInf],
    id: i32,
    class_name: &str,
    text: &str,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    style: u32,
    ex_style: u32,
    register_checklist: bool,
) -> bool {
    let Some(data) = args
        .first()
        .and_then(|a| unsafe { ensure_obj(extract_slot(a)) })
    else {
        return false;
    };
    let mut st = data.lock().unwrap_or_else(|e| e.into_inner());
    st.raw_override = None;
    let uid = (id & 0xFFFF) as u16;
    st.items.push(DlgItemSpec {
        id: uid,
        class_name: class_name.to_owned(),
        text: text.to_owned(),
        x: x as i16,
        y: y as i16,
        cx: cx as i16,
        cy: cy as i16,
        style,
        ex_style,
    });
    if register_checklist {
        st.check_list_ids.insert(uid);
    }
    true
}

pub fn op_add_control(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 0);
    let cls = value::arg_text(args, 2);
    if cls.is_empty() {
        return false;
    }
    let text = value::arg_text(args, 3);
    let x = value::arg_i32(args, 4, 0);
    let y = value::arg_i32(args, 5, 0);
    let cx = value::arg_i32(args, 6, 40);
    let cy = value::arg_i32(args, 7, 14);
    let style = if value::is_empty_arg(args, 8) {
        WS_CHILD | WS_VISIBLE
    } else {
        (value::arg_i32(args, 8, 0) as u32) | WS_CHILD
    };
    let ex_style = value::arg_i32(args, 9, 0) as u32;
    push_item(args, id, cls, text, x, y, cx, cy, style, ex_style, false)
}

pub fn op_add_static(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, -1);
    let text = value::arg_text(args, 2);
    let x = value::arg_i32(args, 3, 0);
    let y = value::arg_i32(args, 4, 0);
    let cx = value::arg_i32(args, 5, 60);
    let cy = value::arg_i32(args, 6, 10);
    let extra = value::arg_i32(args, 7, 0) as u32;
    push_item(
        args,
        id,
        "Static",
        text,
        x,
        y,
        cx,
        cy,
        WS_CHILD | WS_VISIBLE | WS_GROUP | extra,
        0,
        false,
    )
}

pub fn op_add_edit(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1001);
    let text = value::arg_text(args, 2);
    let x = value::arg_i32(args, 3, 0);
    let y = value::arg_i32(args, 4, 0);
    let cx = value::arg_i32(args, 5, 100);
    let cy = value::arg_i32(args, 6, 14);
    let multiline = value::arg_bool(args, 7, false);
    let readonly = value::arg_bool(args, 8, false);
    let extra = value::arg_i32(args, 9, 0) as u32;
    const ES_MULTILINE: u32 = 0x0004;
    const ES_AUTOVSCROLL: u32 = 0x0040;
    const ES_AUTOHSCROLL: u32 = 0x0080;
    const ES_READONLY: u32 = 0x0800;
    let mut style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER;
    if multiline {
        style |= WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL;
    } else {
        style |= ES_AUTOHSCROLL;
    }
    if readonly {
        style |= ES_READONLY;
    }
    style |= extra;
    push_item(args, id, "Edit", text, x, y, cx, cy, style, 0, false)
}

pub fn op_add_button(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1);
    let text = value::arg_text(args, 2);
    let x = value::arg_i32(args, 3, 0);
    let y = value::arg_i32(args, 4, 0);
    let cx = value::arg_i32(args, 5, 50);
    let cy = value::arg_i32(args, 6, 16);
    let is_default = value::arg_bool(args, 7, false);
    let extra = value::arg_i32(args, 8, 0) as u32;
    let base = WS_CHILD | WS_VISIBLE | WS_TABSTOP | if is_default { 1 } else { 0 };
    push_item(args, id, "Button", text, x, y, cx, cy, base | extra, 0, false)
}

pub fn op_add_checkbox(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1002);
    let text = value::arg_text(args, 2);
    let x = value::arg_i32(args, 3, 0);
    let y = value::arg_i32(args, 4, 0);
    let cx = value::arg_i32(args, 5, 80);
    let cy = value::arg_i32(args, 6, 12);
    let extra = value::arg_i32(args, 7, 0) as u32;
    const BS_AUTOCHECKBOX: u32 = 0x0003;
    push_item(
        args,
        id,
        "Button",
        text,
        x,
        y,
        cx,
        cy,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | extra,
        0,
        false,
    )
}

pub fn op_add_listbox(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1036);
    let x = value::arg_i32(args, 2, 0);
    let y = value::arg_i32(args, 3, 0);
    let cx = value::arg_i32(args, 4, 140);
    let cy = value::arg_i32(args, 5, 90);
    let extra = value::arg_i32(args, 6, 0) as u32;
    const LBS_NOTIFY: u32 = 0x0001;
    const LBS_NOINTEGRALHEIGHT: u32 = 0x0100;
    push_item(
        args,
        id,
        "ListBox",
        "",
        x,
        y,
        cx,
        cy,
        WS_CHILD
            | WS_VISIBLE
            | WS_TABSTOP
            | WS_VSCROLL
            | WS_BORDER
            | LBS_NOTIFY
            | LBS_NOINTEGRALHEIGHT
            | extra,
        0,
        false,
    )
}

pub fn op_add_check_listbox(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1036);
    let x = value::arg_i32(args, 2, 0);
    let y = value::arg_i32(args, 3, 0);
    let cx = value::arg_i32(args, 4, 140);
    let cy = value::arg_i32(args, 5, 90);
    let extra = value::arg_i32(args, 6, 0) as u32;
    const LBS_NOTIFY: u32 = 0x0001;
    const LBS_OWNERDRAWFIXED: u32 = 0x0010;
    const LBS_HASSTRINGS: u32 = 0x0040;
    const LBS_NOINTEGRALHEIGHT: u32 = 0x0100;
    push_item(
        args,
        id,
        "ListBox",
        "",
        x,
        y,
        cx,
        cy,
        WS_CHILD
            | WS_VISIBLE
            | WS_TABSTOP
            | WS_VSCROLL
            | WS_HSCROLL
            | WS_BORDER
            | LBS_NOTIFY
            | LBS_OWNERDRAWFIXED
            | LBS_HASSTRINGS
            | LBS_NOINTEGRALHEIGHT
            | extra,
        0,
        true,
    )
}

pub fn op_add_combobox(args: &[MDataInf]) -> bool {
    let id = value::arg_i32(args, 1, 1040);
    let x = value::arg_i32(args, 2, 0);
    let y = value::arg_i32(args, 3, 0);
    let cx = value::arg_i32(args, 4, 100);
    let cy = value::arg_i32(args, 5, 80);
    let drop_list = value::arg_bool(args, 6, true);
    let extra = value::arg_i32(args, 7, 0) as u32;
    let mode = if drop_list { 0x0003u32 } else { 0x0002u32 };
    push_item(
        args,
        id,
        "ComboBox",
        "",
        x,
        y,
        cx,
        cy,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | mode | extra,
        0,
        false,
    )
}

pub fn op_attach_check_list(args: &[MDataInf]) -> bool {
    let Some(data) = args
        .first()
        .and_then(|a| unsafe { ensure_obj(extract_slot(a)) })
    else {
        return false;
    };
    let id = (value::arg_i32(args, 1, 0) & 0xFFFF) as u16;
    if id == 0 {
        return false;
    }
    let mut st = data.lock().unwrap_or_else(|e| e.into_inner());
    st.check_list_ids.insert(id);
    true
}
