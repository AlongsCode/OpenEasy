//! 数据类型 25「目录框」 (DirBox)
//! `kind_tag = 0x4B00_0019`):

use core::ffi::{c_char, c_void};
use core::mem::{transmute, zeroed};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_control_border, apply_lang_cnv_font, apply_lang_cnv_string, apply_control_font,
    create_window_utf8, cstr_to_string, current_hmodule, current_key_modifiers,
    ensure_common_controls, fire_unit_event_full, is_reflected_msg, mark_reflected_handled,
    reflect_msg, resolve_back_color, set_blob_from_prop, unreflect_msg, write_cstring_cache, w32,
    PropReader, PropWriter, ScopedHBrush, ScopedHFont,
};
#[cfg(windows)]
use crate::runtime::ui_host;

static PROPERTIES: [UnitProperty; 12] = edk::edk_host_public_props![
    edk::edk_unit_prop!("目录", "path", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("目录被改变", ""),
];

#[cfg(windows)]
const DIR_BOX_KIND_TAG: u32 = 0x4B00_0019;

// 1. Private Win32 `SysTreeView32`, `ImageList`, & File Enumeration FFI

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod dir_w32 {
    use super::w32;
    use core::ffi::c_void;

    pub type HTREEITEM = *mut c_void;
    pub type HIMAGELIST = *mut c_void;
    pub type HANDLE = *mut c_void;

    pub const INVALID_HANDLE_VALUE: HANDLE = (-1isize) as HANDLE;
    pub const FILE_ATTRIBUTE_DIRECTORY: u32 = 0x0000_0010;
    pub const LR_CREATEDIBSECTION: u32 = 0x0000_2000;

    pub const TVS_DISABLEDRAGDROP: u32 = 0x0010;
    pub const TVS_SHOWSELALWAYS: u32 = 0x0020;

    pub const TV_FIRST: u32 = 0x1100;
    pub const TVM_DELETEITEM: u32 = TV_FIRST + 1;
    pub const TVM_EXPAND: u32 = TV_FIRST + 2;
    pub const TVM_SETIMAGELIST: u32 = TV_FIRST + 9;
    pub const TVM_GETNEXTITEM: u32 = TV_FIRST + 10;
    pub const TVM_SELECTITEM: u32 = TV_FIRST + 11;
    pub const TVM_SETBKCOLOR: u32 = TV_FIRST + 29;
    pub const TVM_GETITEMSTATE: u32 = TV_FIRST + 39;
    pub const TVM_INSERTITEMW: u32 = TV_FIRST + 50;
    pub const TVM_GETITEMW: u32 = TV_FIRST + 62;
    pub const TVM_SETITEMW: u32 = TV_FIRST + 63;

    pub const TVI_ROOT: HTREEITEM = (-0x10000isize) as HTREEITEM;
    pub const TVI_FIRST: HTREEITEM = (-0x0FFFFisize) as HTREEITEM;
    pub const TVI_SORT: HTREEITEM = (-0x0FFFDisize) as HTREEITEM;

    pub const TVIF_TEXT: u32 = 0x0001;
    pub const TVIF_IMAGE: u32 = 0x0002;
    pub const TVIF_SELECTEDIMAGE: u32 = 0x0020;

    pub const TVIS_EXPANDED: u32 = 0x0020;
    pub const TVE_EXPAND: usize = 0x0002;
    pub const TVSIL_NORMAL: usize = 0;

    pub const TVGN_ROOT: usize = 0x0000;
    pub const TVGN_NEXT: usize = 0x0001;
    pub const TVGN_PREVIOUS: usize = 0x0002;
    pub const TVGN_PARENT: usize = 0x0003;
    pub const TVGN_CHILD: usize = 0x0004;
    pub const TVGN_CARET: usize = 0x0009;

    pub const NM_DBLCLK: u32 = 0u32.wrapping_sub(3);
    pub const NM_SETFOCUS: u32 = 0u32.wrapping_sub(7);
    pub const NM_KILLFOCUS: u32 = 0u32.wrapping_sub(8);

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct TVITEMW {
        pub mask: u32,
        pub hItem: HTREEITEM,
        pub state: u32,
        pub stateMask: u32,
        pub pszText: *mut u16,
        pub cchTextMax: i32,
        pub iImage: i32,
        pub iSelectedImage: i32,
        pub cChildren: i32,
        pub lParam: isize,
    }

    impl Default for TVITEMW {
        fn default() -> Self {
            Self {
                mask: 0,
                hItem: core::ptr::null_mut(),
                state: 0,
                stateMask: 0,
                pszText: core::ptr::null_mut(),
                cchTextMax: 0,
                iImage: 0,
                iSelectedImage: 0,
                cChildren: 0,
                lParam: 0,
            }
        }
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct TVINSERTSTRUCTW {
        pub hParent: HTREEITEM,
        pub hInsertAfter: HTREEITEM,
        pub item: TVITEMW,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    pub struct FILETIME {
        pub dwLowDateTime: u32,
        pub dwHighDateTime: u32,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct WIN32_FIND_DATAW {
        pub dwFileAttributes: u32,
        pub ftCreationTime: FILETIME,
        pub ftLastAccessTime: FILETIME,
        pub ftLastWriteTime: FILETIME,
        pub nFileSizeHigh: u32,
        pub nFileSizeLow: u32,
        pub dwReserved0: u32,
        pub dwReserved1: u32,
        pub cFileName: [u16; 260],
        pub cAlternateFileName: [u16; 14],
    }

    #[link(name = "kernel32")]
    extern "system" {
        pub fn GetCurrentDirectoryW(n_buffer_length: w32::DWORD, lp_buffer: *mut u16)
            -> w32::DWORD;
        pub fn FindFirstFileW(
            lp_file_name: *const u16,
            lp_find_file_data: *mut WIN32_FIND_DATAW,
        ) -> HANDLE;
        pub fn FindNextFileW(
            h_find_file: HANDLE,
            lp_find_file_data: *mut WIN32_FIND_DATAW,
        ) -> w32::BOOL;
        pub fn FindClose(h_find_file: HANDLE) -> w32::BOOL;
    }

    #[link(name = "comctl32")]
    extern "system" {
        pub fn ImageList_LoadImageW(
            hi: w32::HINSTANCE,
            lpbmp: *const u16,
            cx: i32,
            c_grow: i32,
            cr_mask: w32::COLORREF,
            u_type: w32::UINT,
            u_flags: w32::UINT,
        ) -> HIMAGELIST;
        pub fn ImageList_Destroy(himl: HIMAGELIST) -> w32::BOOL;
    }
}

// 2. Exact `CPIDirTree` v1 Wire Layout

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct DirBoxProps {
    path: String, // runtime-only, not serialized on wire
    style: i32,
    background: u32,
    font: Vec<u8>,
}

#[cfg(windows)]
impl Default for DirBoxProps {
    fn default() -> Self {
        Self {
            path: String::new(),
            style: 1,
            background: 0x00FF_FFFF,
            font: Vec::new(),
        }
    }
}

#[cfg(windows)]
impl DirBoxProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(version) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if version > 1 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.style = v;
        }
        if let Some(v) = rd.read_u32() {
            self.background = v;
        }
        if let Some(b) = rd.read_blob() {
            self.font = b;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.style);
        wr.write_u32(self.background);
        wr.write_blob(&self.font);
    }
}

// 3. `DirBoxState` & TreeView Directory Navigation

#[cfg(windows)]
struct DirBoxState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: DirBoxProps,
    path_cache: Vec<u8>,
    font_handle: ScopedHFont,
    back_brush: ScopedHBrush,
    image_list: dir_w32::HIMAGELIST,
}

#[cfg(windows)]
impl Drop for DirBoxState {
    fn drop(&mut self) {
        if !self.image_list.is_null() {
            unsafe {
                dir_w32::ImageList_Destroy(self.image_list);
            }
            self.image_list = ptr::null_mut();
        }
    }
}

#[cfg(windows)]
#[inline]
unsafe fn tv_get_next(hwnd: Handle, code: usize, item: dir_w32::HTREEITEM) -> dir_w32::HTREEITEM {
    w32::SendMessageW(hwnd, dir_w32::TVM_GETNEXTITEM, code, item as isize) as dir_w32::HTREEITEM
}

#[cfg(windows)]
#[inline]
unsafe fn tv_delete_item(hwnd: Handle, item: dir_w32::HTREEITEM) -> bool {
    w32::SendMessageW(hwnd, dir_w32::TVM_DELETEITEM, 0, item as isize) != 0
}

#[cfg(windows)]
impl DirBoxState {
    fn new(props: DirBoxProps, form_id: u32, unit_id: u32, in_design_mode: bool) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            path_cache: Vec::new(),
            font_handle: ScopedHFont::default(),
            back_brush: ScopedHBrush::default(),
            image_list: ptr::null_mut(),
        }
    }

    unsafe fn rebuild_back_brush(&mut self) {
        let bg = resolve_back_color(self.props.background);
        self.back_brush.reset(w32::CreateSolidBrush(bg));
        if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            w32::SendMessageW(self.hwnd, dir_w32::TVM_SETBKCOLOR, 0, bg as isize);
        }
    }

    unsafe fn apply_font(&mut self) {
        apply_control_font(self.hwnd, &mut self.font_handle, &self.props.font);
    }

    unsafe fn ensure_image_list(&mut self) {
        if !self.image_list.is_null() {
            return;
        }
        self.image_list = dir_w32::ImageList_LoadImageW(
            current_hmodule(),
            1031usize as *const u16,
            16,
            0,
            0x00FF_00FF, // RGB(255, 0, 255)
            w32::IMAGE_BITMAP,
            dir_w32::LR_CREATEDIBSECTION,
        );
    }

    unsafe fn insert_tree_item(
        &self,
        label_w_nul: &[u16],
        img: i32,
        sel_img: i32,
        parent: dir_w32::HTREEITEM,
        insert_after: dir_w32::HTREEITEM,
    ) -> dir_w32::HTREEITEM {
        let tvis = dir_w32::TVINSERTSTRUCTW {
            hParent: parent,
            hInsertAfter: insert_after,
            item: dir_w32::TVITEMW {
                mask: dir_w32::TVIF_TEXT | dir_w32::TVIF_IMAGE | dir_w32::TVIF_SELECTEDIMAGE,
                pszText: label_w_nul.as_ptr() as *mut u16,
                iImage: img,
                iSelectedImage: sel_img,
                ..Default::default()
            },
        };
        w32::SendMessageW(
            self.hwnd,
            dir_w32::TVM_INSERTITEMW,
            0,
            (&tvis as *const dir_w32::TVINSERTSTRUCTW) as isize,
        ) as dir_w32::HTREEITEM
    }

    unsafe fn get_item_text_utf8(&self, item: dir_w32::HTREEITEM) -> String {
        let mut buf = [0u16; 260];
        let mut tvi = dir_w32::TVITEMW {
            mask: dir_w32::TVIF_TEXT,
            hItem: item,
            pszText: buf.as_mut_ptr(),
            cchTextMax: buf.len() as i32,
            ..Default::default()
        };
        if w32::SendMessageW(
            self.hwnd,
            dir_w32::TVM_GETITEMW,
            0,
            (&mut tvi as *mut dir_w32::TVITEMW) as isize,
        ) != 0
        {
            edk::ui::from_wide(&buf)
        } else {
            String::new()
        }
    }

    unsafe fn add_dirs_to_tree(&self, parent: dir_w32::HTREEITEM) {
        if parent.is_null() || self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let mut pattern = self.props.path.clone();
        if !pattern.is_empty() && !pattern.ends_with('\\') && !pattern.ends_with('/') {
            pattern.push('\\');
        }
        pattern.push_str("*.*");
        let wpat = edk::ui::to_wide_nul(&pattern);

        let mut fd: dir_w32::WIN32_FIND_DATAW = zeroed();
        let h_find = dir_w32::FindFirstFileW(wpat.as_ptr(), &mut fd);
        if h_find == dir_w32::INVALID_HANDLE_VALUE {
            return;
        }
        loop {
            if (fd.dwFileAttributes & dir_w32::FILE_ATTRIBUTE_DIRECTORY) != 0 {
                let name = edk::ui::from_wide(&fd.cFileName);
                if name != "." && name != ".." {
                    let wname = edk::ui::to_wide_nul(&name);
                    let _ = self.insert_tree_item(&wname, 0, 1, parent, dir_w32::TVI_SORT);
                }
            }
            if dir_w32::FindNextFileW(h_find, &mut fd) == 0 {
                break;
            }
        }
        dir_w32::FindClose(h_find);
        w32::SendMessageW(
            self.hwnd,
            dir_w32::TVM_EXPAND,
            dir_w32::TVE_EXPAND,
            parent as isize,
        );
    }

    unsafe fn populate_tree(&mut self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        self.ensure_image_list();
        let _ = tv_delete_item(self.hwnd, dir_w32::TVI_ROOT);

        if self.props.path.is_empty() {
            let need = dir_w32::GetCurrentDirectoryW(0, ptr::null_mut());
            if need > 0 {
                let mut cwd = vec![0u16; need as usize];
                let got = dir_w32::GetCurrentDirectoryW(need, cwd.as_mut_ptr());
                if got > 0 && got < need {
                    self.props.path = edk::ui::from_wide(&cwd[..got as usize]);
                }
            }
            if self.props.path.is_empty() {
                return;
            }
        }

        if !self.image_list.is_null() {
            w32::SendMessageW(
                self.hwnd,
                dir_w32::TVM_SETIMAGELIST,
                dir_w32::TVSIL_NORMAL,
                self.image_list as isize,
            );
        }

        let mut parent = dir_w32::TVI_ROOT;
        for seg in self.props.path.split(['\\', '/']) {
            if seg.is_empty() {
                continue;
            }
            let wseg = edk::ui::to_wide_nul(seg);
            let node = self.insert_tree_item(&wseg, 2, 3, parent, dir_w32::TVI_FIRST);
            if node.is_null() {
                break;
            }
            parent = node;
        }

        if parent == dir_w32::TVI_ROOT {
            return;
        }
        let mut node = tv_get_next(self.hwnd, dir_w32::TVGN_ROOT, ptr::null_mut());
        while !node.is_null() && node != parent {
            w32::SendMessageW(
                self.hwnd,
                dir_w32::TVM_EXPAND,
                dir_w32::TVE_EXPAND,
                node as isize,
            );
            node = tv_get_next(self.hwnd, dir_w32::TVGN_CHILD, node);
        }
        w32::SendMessageW(
            self.hwnd,
            dir_w32::TVM_SELECTITEM,
            dir_w32::TVGN_CARET,
            parent as isize,
        );
        self.add_dirs_to_tree(parent);
    }

    unsafe fn delete_children(&self, item: dir_w32::HTREEITEM) {
        let child = tv_get_next(self.hwnd, dir_w32::TVGN_CHILD, item);
        if child.is_null() {
            return;
        }
        loop {
            let gc = tv_get_next(self.hwnd, dir_w32::TVGN_CHILD, child);
            if gc.is_null() || !tv_delete_item(self.hwnd, gc) {
                break;
            }
        }
        let _ = tv_delete_item(self.hwnd, child);
    }

    unsafe fn delete_peers(&self, item: dir_w32::HTREEITEM) {
        loop {
            let prev = tv_get_next(self.hwnd, dir_w32::TVGN_PREVIOUS, item);
            if prev.is_null() || !tv_delete_item(self.hwnd, prev) {
                break;
            }
        }
        loop {
            let next = tv_get_next(self.hwnd, dir_w32::TVGN_NEXT, item);
            if next.is_null() || !tv_delete_item(self.hwnd, next) {
                break;
            }
        }
    }
}

#[cfg(windows)]
unsafe fn activate_selected_item_raw(state_raw: *mut c_void, hwnd: Handle) {
    if state_raw.is_null() || hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
        return;
    }
    let selected = tv_get_next(hwnd, dir_w32::TVGN_CARET, ptr::null_mut());
    if selected.is_null() {
        return;
    }

    let state_bits = w32::SendMessageW(
        hwnd,
        dir_w32::TVM_GETITEMSTATE,
        selected as usize,
        dir_w32::TVIS_EXPANDED as isize,
    ) as u32;

    let (in_design, form_id, unit_id) = {
        let st = &mut *(state_raw as *mut DirBoxState);
        if (state_bits & dir_w32::TVIS_EXPANDED) != 0 {
            let child = tv_get_next(hwnd, dir_w32::TVGN_CHILD, selected);
            if !child.is_null() {
                let mut tvi = dir_w32::TVITEMW {
                    mask: dir_w32::TVIF_IMAGE | dir_w32::TVIF_SELECTEDIMAGE,
                    hItem: child,
                    ..Default::default()
                };
                if w32::SendMessageW(
                    hwnd,
                    dir_w32::TVM_GETITEMW,
                    0,
                    (&mut tvi as *mut dir_w32::TVITEMW) as isize,
                ) != 0
                    && (tvi.iImage == 0 || tvi.iSelectedImage == 1)
                {
                    return;
                }
            }
            st.delete_children(selected);
        } else {
            let tvi = dir_w32::TVITEMW {
                mask: dir_w32::TVIF_IMAGE | dir_w32::TVIF_SELECTEDIMAGE,
                hItem: selected,
                iImage: 2,
                iSelectedImage: 3,
                ..Default::default()
            };
            w32::SendMessageW(
                hwnd,
                dir_w32::TVM_SETITEMW,
                0,
                (&tvi as *const dir_w32::TVITEMW) as isize,
            );
            st.delete_peers(selected);
        }

        // Build full path from tree hierarchy
        let mut path = st.get_item_text_utf8(selected);
        let mut p = tv_get_next(hwnd, dir_w32::TVGN_PARENT, selected);
        while !p.is_null() {
            let seg = st.get_item_text_utf8(p);
            path = format!("{seg}\\{path}");
            p = tv_get_next(hwnd, dir_w32::TVGN_PARENT, p);
        }
        st.props.path = path;
        (st.in_design_mode, st.form_id, st.unit_id)
    };

    if !in_design {
        let _ = fire_unit_event_full(form_id, unit_id, 0, &[]);
    }

    if w32::IsWindow(hwnd) != 0
        && ui_host::find_hunit_by_hwnd(hwnd) != 0
        && tv_get_next(hwnd, dir_w32::TVGN_CARET, ptr::null_mut()) == selected
    {
        let st = &*(state_raw as *const DirBoxState);
        st.add_dirs_to_tree(selected);
    }
}

// 4. Subclass Message Handler

#[cfg(windows)]
unsafe fn dir_box_wants_dialog_key(_state_raw: *mut c_void, vk: u32) -> bool {
    vk == (w32::VK_RETURN as u32)
}

#[cfg(windows)]
unsafe fn dir_box_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }

    if is_reflected_msg(msg) {
        let orig = unreflect_msg(msg);
        if (w32::WM_CTLCOLORMSGBOX..=w32::WM_CTLCOLORSTATIC).contains(&orig) {
            let hdc = wparam as Handle;
            if hdc.is_null() {
                return None;
            }
            let st = &*(state_raw as *const DirBoxState);
            if !st.back_brush.is_valid() {
                return None;
            }
            w32::SetBkColor(hdc, resolve_back_color(st.props.background));
            return Some(st.back_brush.get() as isize);
        }
        if msg == reflect_msg(w32::WM_NOTIFY) {
            if lparam == 0 {
                return None;
            }
            let code = (*(lparam as *const w32::NMHDR)).code;
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const DirBoxState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            match code {
                dir_w32::NM_DBLCLK => {
                    mark_reflected_handled(hwnd, msg);
                    activate_selected_item_raw(state_raw, hwnd);
                    return Some(1);
                }
                dir_w32::NM_KILLFOCUS => {
                    mark_reflected_handled(hwnd, msg);
                    if !in_design {
                        let _ = fire_unit_event_full(form_id, unit_id, -8, &[]);
                    }
                    return Some(0);
                }
                dir_w32::NM_SETFOCUS => {
                    mark_reflected_handled(hwnd, msg);
                    if !in_design {
                        let _ = fire_unit_event_full(form_id, unit_id, -7, &[]);
                    }
                    return Some(0);
                }
                _ => return None,
            }
        }
        return None;
    }

    match msg {
        w32::WM_KEYDOWN if wparam == w32::VK_RETURN => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const DirBoxState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design && form_id != 0 {
                let (handled, has_ret, ret) = fire_unit_event_full(
                    form_id,
                    unit_id,
                    -9,
                    &[(wparam & 0x1FFF) as i32, current_key_modifiers()],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return Some(0);
                }
            }
            if w32::IsWindow(hwnd) != 0 && ui_host::find_hunit_by_hwnd(hwnd) != 0 {
                activate_selected_item_raw(state_raw, hwnd);
            }
            Some(0)
        }
        w32::WM_SETFOCUS | w32::WM_KILLFOCUS => {
            Some(w32::DefSubclassProc(hwnd, msg, wparam, lparam))
        }
        0x806F | 0x8076 => Some(0),
        _ => None,
    }
}

#[cfg(windows)]
unsafe fn dir_box_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut DirBoxState);
        st.hwnd = ptr::null_mut();
    }
}

// 5. `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_dir_box(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    _h_menu_raw: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _h_design_raw: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    ensure_common_controls();

    let mut props = DirBoxProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }

    let in_design = bl_in_design_mode != 0;
    let style = dw_style
        | w32::WS_CHILD
        | w32::WS_CLIPSIBLINGS
        | dir_w32::TVS_DISABLEDRAGDROP
        | dir_w32::TVS_SHOWSELALWAYS;

    let hwnd = create_window_utf8(
        0,
        "SysTreeView32",
        "",
        style,
        x,
        y,
        cx,
        cy,
        h_parent_raw,
        (u_id as usize) as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(DirBoxState::new(props, win_form_id, unit_id, in_design));
    state.hwnd = hwnd;
    state.rebuild_back_brush();
    state.apply_font();
    state.populate_tree();
    apply_control_border(hwnd, state.props.style);

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        DIR_BOX_KIND_TAG,
        state,
        Some(dir_box_msg_handler),
        Some(dir_box_wants_dialog_key),
        Some(dir_box_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_dir_box(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    if value.is_null() {
        return 0;
    }
    let val = &*value;
    ui_host::with_unit_state::<DirBoxState, Bool>(h_unit, DIR_BOX_KIND_TAG, |st| {
        match index {
            0 => {
                st.props.path = cstr_to_string(val.text);
                st.populate_tree();
            }
            1 => {
                st.props.style = val.int_val.clamp(0, 5);
                apply_control_border(st.hwnd, st.props.style);
            }
            2 => {
                st.props.background = val.color;
                st.rebuild_back_brush();
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
            }
            3 => {
                if !set_blob_from_prop(&mut st.props.font, val) {
                    return 0;
                }
                st.apply_font();
            }
            _ => return 0,
        }
        0
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_dir_box(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<DirBoxState, Bool>(h_unit, DIR_BOX_KIND_TAG, |st| {
        match index {
            0 => out_ref.text = write_cstring_cache(&mut st.path_cache, &st.props.path),
            1 => out_ref.int_val = st.props.style,
            2 => out_ref.color = st.props.background,
            3 => {
                out_ref.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_dir_box(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<DirBoxState, Handle>(h_unit, DIR_BOX_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(24 + st.props.font.len());
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_dir_box(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = DirBoxProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_string(&mut p.path, fn_cnv, param);
    apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(24 + p.font.len());
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = DirBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_dir_box))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_dir_box,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_dir_box,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_dir_box,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_dir_box))
                }
                _ => None,
            }
        }
        #[cfg(not(windows))]
        {
            let _ = id;
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(25);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("目录框"),
    eg_name: edk::cstr!("DirBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1006,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 12,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
