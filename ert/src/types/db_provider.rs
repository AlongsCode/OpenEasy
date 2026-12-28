//! 数据类型 43「数据库提供者」 (DBProvider, `type_id = 43 / 0x0001002C`)
//! 11 properties (8 host + 3 custom), 0 events, 0 methods.

use core::ffi::{c_char, c_void};
use core::mem::transmute;
use core::ptr;
use std::sync::{Arc, Mutex};

use edk::abi::*;

use crate::runtime::datetime;
use crate::runtime::edb;
use crate::types::data_src::{
    self, DataProvider, ProviderBase, SharedProvider, CELL_BIN_DATA, CELL_PIC_DATA, CELL_TEXT,
    DEFAULT_COL_WIDTH, KIND_DB_PROVIDER, WM_EL_SET_UNIT_NAME,
};

#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_lang_cnv_string, cstr_to_string, notify_unit_destroyed, w32, write_cstring_cache,
    PropReader, PropWriter,
};
#[cfg(not(windows))]
use crate::runtime::ui_common::{PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::data_src::ds_w32;

static PROPERTIES: [UnitProperty; 11] = edk::edk_host_public_props![
    edk::edk_unit_prop!("数据库文件名", "dbfile", PropertyKind::FILE_NAME, PropertyState::OS_WINDOWS, "", "请输入数据库文件的名称：\0数据库文件 (*.edb)|*.edb\0edb\00"),
    edk::edk_unit_prop!("字节集字段处理", "BinMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "本属性指定对字节集类型字段的处理方式", "跳过\0视为图片数据\0视为字节集数据\0"),
    edk::edk_unit_prop!("数据库密码", "Password", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "本属性提供访问数据库时所需要的密码"),
];

// Exact CPIDBProvider v2 wire layout
#[derive(Clone, Debug, PartialEq, Eq, Default)]
struct DBProviderProps {
    bin_mode: i32, // 0=跳过, 1=视为图片数据, 2=视为字节集数据
    db_file: String,
    password: String,
}

impl DBProviderProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(ver) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if ver > 2 {
            self.reset();
            return false;
        }
        let Some(bm) = rd.read_i32() else {
            self.reset();
            return false;
        };
        let Some(df) = rd.read_string(false) else {
            self.reset();
            return false;
        };
        let pwd = if ver >= 2 {
            match rd.read_string(false) {
                Some(p) => p,
                None => {
                    self.reset();
                    return false;
                }
            }
        } else {
            String::new()
        };
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        self.bin_mode = bm.clamp(0, 2);
        self.db_file = df;
        self.password = pwd;
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(2);
        wr.write_i32(self.bin_mode);
        wr.write_string(&self.db_file);
        wr.write_string(&self.password);
    }
}

struct DbProviderBackend {
    base: ProviderBase,
    db: edb::Database,
    bin_mode: i32,
    visible_fields: Vec<usize>,
    active_records: Vec<i32>,
}

impl DbProviderBackend {
    fn new() -> Self {
        let mut base = ProviderBase::default();
        base.fixed_rows = 1;
        Self {
            base,
            db: edb::Database::default(),
            bin_mode: 0,
            visible_fields: Vec::new(),
            active_records: Vec::new(),
        }
    }

    fn open(&mut self, db_file: &str, password: &str, bin_mode: i32) -> bool {
        self.close();
        self.bin_mode = bin_mode.clamp(0, 2);
        if db_file.is_empty() {
            return false;
        }
        let st = self.db.open(db_file, password, false, 0, "", &[]);
        if st != 0 && (st == -78 || self.db.open(db_file, password, true, 0, "", &[]) != 0) {
            return false;
        }
        self.rebuild_maps();
        true
    }

    fn set_bin_mode(&mut self, bin_mode: i32) {
        self.bin_mode = bin_mode.clamp(0, 2);
        if self.db.is_open() {
            self.rebuild_maps();
        }
    }

    fn close(&mut self) {
        self.db.close();
        self.visible_fields.clear();
        self.active_records.clear();
        self.base.fixed_rows = 0;
    }

    fn rebuild_maps(&mut self) {
        self.visible_fields.clear();
        self.active_records.clear();
        if !self.db.is_open() {
            self.base.fixed_rows = 0;
            return;
        }
        let fc = self.db.field_count();
        for i in 0..fc {
            let Some(fi) = self.db.get_field(i) else {
                continue;
            };
            if fi.field_type == 11 && self.bin_mode == 0 {
                continue;
            }
            self.visible_fields.push(i);
        }
        self.base.col_widths = vec![DEFAULT_COL_WIDTH; self.visible_fields.len()];
        let rc = self.db.record_count();
        for r in 0..rc {
            if let Ok(leader) = self.db.read_leader(r) {
                if leader >= 0 {
                    self.active_records.push(r);
                }
            }
        }
        self.base.fixed_rows = if self.visible_fields.is_empty() { 0 } else { 1 };
    }

    fn field_idx_for_col(&self, col: i32) -> Option<usize> {
        if col < 0 {
            return None;
        }
        self.visible_fields.get(col as usize).copied()
    }

    fn physical_rec_for_row(&self, row: i32) -> Option<i32> {
        if row <= 0 {
            return None;
        }
        self.active_records.get((row - 1) as usize).copied()
    }
}

fn parse_i64_loose(s: &str) -> i64 {
    let t = s.trim_start();
    let bytes = t.as_bytes();
    let mut i = 0usize;
    if i < bytes.len() && (bytes[i] == b'+' || bytes[i] == b'-') {
        i += 1;
    }
    let start = i;
    while i < bytes.len() && bytes[i].is_ascii_digit() {
        i += 1;
    }
    if i == start {
        return 0;
    }
    t[..i].parse::<i64>().unwrap_or(0)
}

fn parse_f64_loose(s: &str) -> f64 {
    let t = s.trim_start();
    let mut end = t.len();
    while end > 0 {
        if let Ok(v) = t[..end].parse::<f64>() {
            return v;
        }
        end -= 1;
    }
    0.0
}

impl DataProvider for DbProviderBackend {
    fn base(&self) -> &ProviderBase {
        &self.base
    }
    fn base_mut(&mut self) -> &mut ProviderBase {
        &mut self.base
    }

    fn get_row_count(&self) -> i32 {
        if !self.db.is_open() || self.visible_fields.is_empty() {
            return 0;
        }
        1 + (self.active_records.len() as i32)
    }

    fn get_col_count(&self) -> i32 {
        self.visible_fields.len() as i32
    }

    fn get_type(&self, row: i32, col: i32) -> i32 {
        if row <= 0 || !self.db.is_open() {
            return CELL_TEXT;
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return CELL_TEXT;
        };
        let Some(fi) = self.db.get_field(fidx) else {
            return CELL_TEXT;
        };
        if fi.field_type == 11 {
            if self.bin_mode == 1 {
                CELL_PIC_DATA
            } else {
                CELL_BIN_DATA
            }
        } else {
            CELL_TEXT
        }
    }

    fn get_input_type(&self, row: i32, col: i32) -> i32 {
        if row <= 0 || !self.db.is_open() {
            return 0;
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return 0;
        };
        let Some(fi) = self.db.get_field(fidx) else {
            return 0;
        };
        if (1..=8).contains(&fi.field_type) {
            fi.field_type
        } else {
            0
        }
    }

    fn get_text(&mut self, row: i32, col: i32) -> String {
        if !self.db.is_open() {
            return String::new();
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return String::new();
        };
        let (ftype, fname) = {
            let Some(fi) = self.db.get_field(fidx) else {
                return String::new();
            };
            (fi.field_type, fi.name_str().to_owned())
        };
        if row == 0 {
            return fname;
        }
        let Some(phys) = self.physical_rec_for_row(row) else {
            return String::new();
        };
        let Ok(raw) = self.db.read_field_raw(fidx, Some(phys)) else {
            return String::new();
        };
        match ftype {
            1 => raw.first().map_or_else(|| "0".to_owned(), |&b| b.to_string()),
            2 => {
                if raw.len() >= 2 {
                    i16::from_le_bytes([raw[0], raw[1]]).to_string()
                } else {
                    "0".to_owned()
                }
            }
            3 => {
                if raw.len() >= 4 {
                    i32::from_le_bytes([raw[0], raw[1], raw[2], raw[3]]).to_string()
                } else {
                    "0".to_owned()
                }
            }
            4 => {
                if raw.len() >= 8 {
                    let mut b = [0u8; 8];
                    b.copy_from_slice(&raw[..8]);
                    i64::from_le_bytes(b).to_string()
                } else {
                    "0".to_owned()
                }
            }
            5 => {
                if raw.len() >= 4 {
                    let v = f32::from_le_bytes([raw[0], raw[1], raw[2], raw[3]]);
                    data_src::format_f64_compact(v as f64)
                } else {
                    "0".to_owned()
                }
            }
            6 => {
                if raw.len() >= 8 {
                    let mut b = [0u8; 8];
                    b.copy_from_slice(&raw[..8]);
                    data_src::format_f64_compact(f64::from_le_bytes(b))
                } else {
                    "0".to_owned()
                }
            }
            7 => {
                if raw.first().is_some_and(|&b| b != 0) {
                    "真".to_owned()
                } else {
                    "假".to_owned()
                }
            }
            8 => {
                let d = if raw.len() >= 8 {
                    let mut b = [0u8; 8];
                    b.copy_from_slice(&raw[..8]);
                    f64::from_le_bytes(b)
                } else {
                    datetime::MIN_OLE_DATE
                };
                datetime::format_datetime_utf8(d, 1)
            }
            10 | 12 => String::from_utf8_lossy(&raw).into_owned(),
            _ => String::new(),
        }
    }

    fn set_text(&mut self, row: i32, col: i32, text: &str) -> bool {
        if !self.db.is_open() || self.db.is_read_only() || row <= 0 {
            return false;
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return false;
        };
        let Some(phys) = self.physical_rec_for_row(row) else {
            return false;
        };
        let Some(ftype) = self.db.get_field(fidx).map(|f| f.field_type) else {
            return false;
        };
        match ftype {
            1 => {
                let v = parse_i64_loose(text).clamp(0, 255) as u8;
                self.db.write_field_raw(fidx, &[v], Some(phys)) == 0
            }
            2 => {
                let v = parse_i64_loose(text).clamp(-32768, 32767) as i16;
                self.db.write_field_raw(fidx, &v.to_le_bytes(), Some(phys)) == 0
            }
            3 => {
                let v = parse_i64_loose(text) as i32;
                self.db.write_field_raw(fidx, &v.to_le_bytes(), Some(phys)) == 0
            }
            4 => {
                let v = parse_i64_loose(text);
                self.db.write_field_raw(fidx, &v.to_le_bytes(), Some(phys)) == 0
            }
            5 => {
                let v = parse_f64_loose(text) as f32;
                self.db.write_field_raw(fidx, &v.to_le_bytes(), Some(phys)) == 0
            }
            6 => {
                let v = parse_f64_loose(text);
                self.db.write_field_raw(fidx, &v.to_le_bytes(), Some(phys)) == 0
            }
            7 => {
                let v = if data_src::str_to_bool(text) { 1u8 } else { 0u8 };
                self.db.write_field_raw(fidx, &[v], Some(phys)) == 0
            }
            8 => {
                let d = datetime::parse_datetime_utf8(text).unwrap_or(datetime::MIN_OLE_DATE);
                self.db.write_field_raw(fidx, &d.to_le_bytes(), Some(phys)) == 0
            }
            10 | 12 => self.db.write_field_raw(fidx, text.as_bytes(), Some(phys)) == 0,
            _ => false,
        }
    }

    fn get_data(&mut self, row: i32, col: i32) -> Vec<u8> {
        if !self.db.is_open() || row <= 0 {
            return Vec::new();
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return Vec::new();
        };
        let Some(phys) = self.physical_rec_for_row(row) else {
            return Vec::new();
        };
        if self.db.get_field(fidx).map(|f| f.field_type) != Some(11) {
            return Vec::new();
        }
        self.db.read_field_raw(fidx, Some(phys)).unwrap_or_default()
    }

    fn set_data(&mut self, row: i32, col: i32, data: &[u8]) -> bool {
        if !self.db.is_open() || self.db.is_read_only() || row <= 0 {
            return false;
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return false;
        };
        let Some(phys) = self.physical_rec_for_row(row) else {
            return false;
        };
        if self.db.get_field(fidx).map(|f| f.field_type) != Some(11) {
            return false;
        }
        self.db.write_field_raw(fidx, data, Some(phys)) == 0
    }

    fn init_size(&mut self, rows: i32, cols: i32) -> bool {
        if !self.db.is_open() || self.db.is_read_only() || cols != self.get_col_count() {
            return false;
        }
        let r = rows.max(1);
        if self.db.zap() != 0 {
            return false;
        }
        for _ in 0..(r - 1) {
            if self.db.append_blank() != 0 {
                break;
            }
        }
        self.rebuild_maps();
        true
    }

    fn insert_row(&mut self, row: i32, count: i32) -> bool {
        if !self.db.is_open() || self.db.is_read_only() || count <= 0 {
            return false;
        }
        if row < self.get_row_count() {
            return false;
        }
        for _ in 0..count {
            if self.db.append_blank() != 0 {
                return false;
            }
        }
        self.rebuild_maps();
        true
    }

    fn remove_row(&mut self, row: i32, count: i32) -> bool {
        if !self.db.is_open() || self.db.is_read_only() || row <= 0 || count <= 0 {
            return false;
        }
        let start = (row - 1) as usize;
        if start >= self.active_records.len() {
            return false;
        }
        let del = (count as usize).min(self.active_records.len() - start);
        let to_del: Vec<i32> = self.active_records[start..(start + del)].to_vec();
        for phys in to_del {
            let _ = self.db.set_record_deleted(phys, true);
        }
        self.rebuild_maps();
        true
    }
}

#[cfg(windows)]
struct DBProviderState {
    form_id: u32,
    unit_id: u32,
    in_design: bool,
    props: DBProviderProps,
    backend: Arc<Mutex<DbProviderBackend>>,
    reg_id: usize,
    file_cache: Vec<u8>,
    pwd_cache: Vec<u8>,
}

#[cfg(windows)]
impl Drop for DBProviderState {
    fn drop(&mut self) {
        if self.reg_id != 0 {
            data_src::reg_unregister_provider(self.reg_id);
            self.reg_id = 0;
        }
    }
}

#[cfg(windows)]
impl DBProviderState {
    fn reopen(&self) {
        if !self.in_design {
            let _ = self
                .backend
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .open(&self.props.db_file, &self.props.password, self.props.bin_mode);
        }
    }
}

#[cfg(windows)]
unsafe fn dbprovider_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_ptr as *mut DBProviderState);
    if msg == WM_EL_SET_UNIT_NAME {
        if wparam != 0 {
            let nm = cstr_to_string(wparam as *const c_char);
            if !nm.is_empty() {
                data_src::reg_set_provider_name(st.reg_id, &nm);
            }
        }
        return Some(0);
    }
    if st.in_design {
        match msg {
            ds_w32::WM_ERASEBKGND => return Some(1),
            ds_w32::WM_PAINT => {
                let mut ps = w32::PAINTSTRUCT::default();
                let hdc = w32::BeginPaint(hwnd, &mut ps);
                if !hdc.is_null() {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    data_src::paint_centered_bmp_resource(hdc, &rc, 1146);
                }
                w32::EndPaint(hwnd, &ps);
                return Some(0);
            }
            ds_w32::WM_PRINTCLIENT => {
                if wparam != 0 {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    data_src::paint_centered_bmp_resource(wparam as Handle, &rc, 1146);
                }
                return Some(0);
            }
            _ => {}
        }
    }
    None
}

#[cfg(windows)]
unsafe fn dbprovider_on_nc_destroy(state_ptr: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_ptr as *mut DBProviderState);
    if st.reg_id != 0 {
        data_src::reg_unregister_provider(st.reg_id);
        st.reg_id = 0;
    }
    notify_unit_destroyed(st.form_id, st.unit_id);
}

#[cfg(windows)]
unsafe extern "system" fn create_dbprovider(
    all_data: *mut Byte,
    all_data_size: i32,
    style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    _h_menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _h_design_wnd: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    let mut props = DBProviderProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let in_design = bl_in_design_mode != 0;
    let hwnd = data_src::create_non_visual_window(
        "_EL_DBProvider",
        style,
        x,
        y,
        cx,
        cy,
        h_parent_raw,
        u_id,
        in_design,
    );
    if hwnd.is_null() {
        return 0;
    }

    let backend = Arc::new(Mutex::new(DbProviderBackend::new()));
    let state = Box::new(DBProviderState {
        form_id: win_form_id,
        unit_id,
        in_design,
        props,
        backend: backend.clone(),
        reg_id: 0,
        file_cache: Vec::new(),
        pwd_cache: Vec::new(),
    });
    state.reopen();

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        KIND_DB_PROVIDER,
        state,
        Some(dbprovider_msg_handler),
        None,
        Some(dbprovider_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    let shared: SharedProvider = backend;
    let reg_id =
        data_src::reg_register_provider(win_form_id, unit_id, hunit, shared, "数据库提供者");
    let _ = ui_host::with_unit_state::<DBProviderState, ()>(hunit, KIND_DB_PROVIDER, |st| {
        st.reg_id = reg_id;
    });
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_dbprovider(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    ui_host::with_unit_state::<DBProviderState, Bool>(h_unit, KIND_DB_PROVIDER, |st| {
        let o = &mut *out;
        match index {
            0 => {
                o.file_name = write_cstring_cache(&mut st.file_cache, &st.props.db_file);
                1
            }
            1 => {
                o.int_val = st.props.bin_mode;
                1
            }
            2 => {
                o.text = write_cstring_cache(&mut st.pwd_cache, &st.props.password);
                1
            }
            _ => 0,
        }
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_dbprovider(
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
    let reg_id = ui_host::with_unit_state::<DBProviderState, Option<usize>>(
        h_unit,
        KIND_DB_PROVIDER,
        |st| {
            match index {
                0 => {
                    st.props.db_file = cstr_to_string(val.file_name);
                    st.reopen();
                }
                1 => {
                    st.props.bin_mode = val.int_val.clamp(0, 2);
                    st.backend
                        .lock()
                        .unwrap_or_else(|e| e.into_inner())
                        .set_bin_mode(st.props.bin_mode);
                }
                2 => {
                    st.props.password = cstr_to_string(val.text);
                    st.reopen();
                }
                _ => return None,
            }
            Some(st.reg_id)
        },
    )
    .flatten();
    if let Some(id) = reg_id {
        data_src::reg_notify_provider_changed(id);
    }
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_dbprovider(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<DBProviderState, Handle>(h_unit, KIND_DB_PROVIDER, |st| {
        let mut wr = PropWriter::new();
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_dbprovider(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = DBProviderProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_string(&mut p.db_file, fn_cnv, param);
    apply_lang_cnv_string(&mut p.password, fn_cnv, param);
    let mut wr = PropWriter::new();
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = DBProvider,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_dbprovider))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_dbprovider,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_dbprovider,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_dbprovider,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_dbprovider))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(43);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("数据库提供者"),
    eg_name: edk::cstr!("DBProvider"),
    explain: edk::cstr!("数据库提供者用作为数据源提供对数据库的存取操作。它使用数据库作为数据的存储仓库，不支持以下数据操作接口：\r\n1、置行高； 2、置类型； 3、置文本色； 4、置背景色； 5、置字体名； 6、置字体尺寸； 7、置字体属性； 8、置边距； 9、置文本输入格式； 10、置对齐方式； 11、置密码方式； 12、合并； 13、分解； 14、加线条； 15、删线条； 16、初始尺寸时同时改变列数； 17、在中间插入行； 18、插入列； 19、删除列。\r\n如果想对数据进行以上操作，应该先将数据通过数据源导出到通用提供者中"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw() | 0x40000u32),
    unit_bmp_id: 1146,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 11,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use crate::types::data_src::test_support::TestHostGuard;
    use std::ffi::CString;

    #[test]
    fn dbprovider_live_edb_end_to_end_through_datasrc() {
        let host = TestHostGuard::new();

        // Create a real temporary .edb database using crate::runtime::edb::Database
        let mut path = std::env::temp_dir();
        let pid = std::process::id();
        path.push(format!("ert_dbprov_test_{}.edb", pid));
        let path_str = path.to_string_lossy().into_owned();
        let _ = std::fs::remove_file(&path);

        let fields = vec![
            edb::CreateFieldInf {
                name: "姓名".to_owned(),
                field_type: 10, // Text
                width: 32,
            },
            edb::CreateFieldInf {
                name: "年龄".to_owned(),
                field_type: 3, // Int
                width: 4,
            },
            edb::CreateFieldInf {
                name: "分数".to_owned(),
                field_type: 6, // Double
                width: 8,
            },
            edb::CreateFieldInf {
                name: "活跃".to_owned(),
                field_type: 7, // Bool
                width: 1,
            },
        ];
        assert_eq!(edb::Database::create(&path_str, &fields), 0);

        // Seed 2 records directly via edb::Database
        {
            let mut db = edb::Database::default();
            assert_eq!(db.open(&path_str, "", false, 0, "", &[]), 0);
            assert_eq!(db.append_blank(), 0);
            assert_eq!(db.write_field_raw(0, b"Alice", None), 0);
            assert_eq!(db.write_field_raw(1, &28i32.to_le_bytes(), None), 0);
            assert_eq!(db.write_field_raw(2, &95.5f64.to_le_bytes(), None), 0);
            assert_eq!(db.write_field_raw(3, &[1u8], None), 0);

            assert_eq!(db.append_blank(), 0);
            assert_eq!(db.write_field_raw(0, "李四".as_bytes(), None), 0);
            assert_eq!(db.write_field_raw(1, &35i32.to_le_bytes(), None), 0);
            assert_eq!(db.write_field_raw(2, &88.0f64.to_le_bytes(), None), 0);
            assert_eq!(db.write_field_raw(3, &[0u8], None), 0);
            db.close();
        }

        unsafe {
            let fid = 0x7401u32;
            let dbp_uid = 0x002B_0001u32;
            let ds_uid = 0x0029_0020u32;

            let props = DBProviderProps {
                bin_mode: 0,
                db_file: path_str.clone(),
                password: String::new(),
            };
            let mut wr = PropWriter::new();
            props.save(&mut wr);
            let mut blob = wr.into_bytes();

            let h_dbp = create_dbprovider(
                blob.as_mut_ptr(),
                blob.len() as i32,
                0,
                host.host_hwnd,
                4001,
                ptr::null_mut(),
                0,
                0,
                24,
                24,
                fid,
                dbp_uid,
                ptr::null_mut(),
                0,
            );
            assert_ne!(h_dbp, 0);
            let dbp_hwnd = ui_host::get_hwnd_of_cwnd_object(h_dbp);
            let dbp_name = CString::new("DBP_E2E_TEST").unwrap();
            w32::SendMessageW(dbp_hwnd, WM_EL_SET_UNIT_NAME, dbp_name.as_ptr() as usize, 0);

            // Bind live DataSrc to "DBP_E2E_TEST"
            let ds_create: PfnCreateUnit = transmute(
                crate::types::data_src::get_interface(InterfaceId::CREATE_UNIT).unwrap(),
            );
            let ds_set: PfnNotifyPropertyChanged = transmute(
                crate::types::data_src::get_interface(InterfaceId::NOTIFY_PROPERTY_CHANGED).unwrap(),
            );
            let h_ds = ds_create(
                ptr::null_mut(),
                0,
                w32::WS_VISIBLE,
                host.host_hwnd,
                4002,
                ptr::null_mut(),
                0,
                0,
                260,
                28,
                fid,
                ds_uid,
                ptr::null_mut(),
                0,
            );
            assert_ne!(h_ds, 0);
            let ds_hwnd = ui_host::get_hwnd_of_cwnd_object(h_ds);
            let mut pv = UnitPropertyValue::zeroed();
            pv.text = dbp_name.as_ptr() as *mut c_char;
            ds_set(h_ds, 0, &mut pv, ptr::null_mut());

            let ds_ref = UnitRef {
                form_id: fid,
                unit_id: ds_uid,
            };

            // 1 fixed header row + 2 data rows, 4 columns
            assert_eq!(data_src::ds_get_row_count(ds_ref), 3);
            assert_eq!(data_src::ds_get_col_count(ds_ref), 4);
            assert_eq!(data_src::ds_get_fixed_row_count(ds_ref), 1);

            // Header row (1-based row 1)
            assert_eq!(data_src::ds_get_text(ds_ref, 1, 1), "姓名");
            assert_eq!(data_src::ds_get_text(ds_ref, 1, 2), "年龄");
            assert_eq!(data_src::ds_get_text(ds_ref, 1, 3), "分数");
            assert_eq!(data_src::ds_get_text(ds_ref, 1, 4), "活跃");

            // Data rows (1-based rows 2 and 3)
            assert_eq!(data_src::ds_get_text(ds_ref, 2, 1), "Alice");
            assert_eq!(data_src::ds_get_text(ds_ref, 2, 2), "28");
            assert_eq!(data_src::ds_get_text(ds_ref, 2, 3), "95.5");
            assert_eq!(data_src::ds_get_text(ds_ref, 2, 4), "真");

            assert_eq!(data_src::ds_get_text(ds_ref, 3, 1), "李四");
            assert_eq!(data_src::ds_get_text(ds_ref, 3, 2), "35");
            assert_eq!(data_src::ds_get_text(ds_ref, 3, 4), "假");

            // Mutate row 2 via DataSrc + Append a 3rd record + verify persistence on disk
            data_src::ds_set_text(ds_ref, 2, 1, "王五");
            data_src::ds_set_text(ds_ref, 2, 2, "42");
            assert_eq!(data_src::ds_get_text(ds_ref, 2, 1), "王五");
            assert_eq!(data_src::ds_get_text(ds_ref, 2, 2), "42");

            assert!(data_src::ds_append_row(ds_ref, Some(1)));
            assert_eq!(data_src::ds_get_row_count(ds_ref), 4);
            data_src::ds_set_text(ds_ref, 4, 1, "新记录");

            let hg = get_all_property_data_dbprovider(h_dbp);
            assert!(!hg.is_null());
            w32::GlobalFree(hg);

            w32::DestroyWindow(ds_hwnd);
            w32::DestroyWindow(dbp_hwnd);
        }

        // Re-open raw .edb file and confirm mutations persisted!
        {
            let mut db = edb::Database::default();
            assert_eq!(db.open(&path_str, "", false, 0, "", &[]), 0);
            assert_eq!(db.record_count(), 3);
            let r0_name = db.read_field_raw(0, Some(0)).unwrap();
            assert_eq!(String::from_utf8_lossy(&r0_name).trim_end_matches('\0'), "王五");
            let r0_age = db.read_field_raw(1, Some(0)).unwrap();
            assert_eq!(i32::from_le_bytes([r0_age[0], r0_age[1], r0_age[2], r0_age[3]]), 42);
            let r2_name = db.read_field_raw(0, Some(2)).unwrap();
            assert_eq!(String::from_utf8_lossy(&r2_name).trim_end_matches('\0'), "新记录");
            db.close();
        }

        let _ = std::fs::remove_file(&path);
    }
}
