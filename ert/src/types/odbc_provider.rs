//! 数据类型 46「外部数据提供者」 (ODBCProvider, `type_id = 46 / 0x0001002F`)
//! 10 properties (8 host + 2 custom), 0 events, 0 methods.

use core::ffi::{c_char, c_void};
use core::mem::transmute;
use core::ptr;
use std::sync::{Arc, Mutex};

use edk::abi::*;

use crate::runtime::datetime;
use crate::types::data_src::{
    self, DataProvider, ProviderBase, SharedProvider, DEFAULT_COL_WIDTH, KIND_ODBC_PROVIDER,
    WM_EL_SET_UNIT_NAME,
};
use crate::types::odbcdb::{
    sql_type_to_sdt, OdbcColumnMeta, OdbcConnection, OdbcFieldData, OdbcRecordset, SQL_BINARY,
    SQL_LONGVARBINARY, SQL_VARBINARY,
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

static PROPERTIES: [UnitProperty; 10] = edk::edk_host_public_props![
    edk::edk_unit_prop!("连接文本", "connect", PropertyKind::QUERY_TEXT, PropertyState::OS_WINDOWS, "本属性指定用作打开数据库的ODBC连接文本"),
    edk::edk_unit_prop!("查询SQL", "sql", PropertyKind::QUERY_SQL, PropertyState::OS_WINDOWS, "本属性用作指定数据库中的数据表名或者用作查询记录集的SELECT类SQL语句"),
];

// Exact CPIODBCProvider v1 wire layout
#[derive(Clone, Debug, PartialEq, Eq, Default)]
struct OdbcProviderProps {
    connect: String,
    sql: String,
}

impl OdbcProviderProps {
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
        if ver > 1 {
            self.reset();
            return false;
        }
        let Some(c) = rd.read_string(false) else {
            self.reset();
            return false;
        };
        let Some(s) = rd.read_string(false) else {
            self.reset();
            return false;
        };
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        self.connect = c;
        self.sql = s;
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_string(&self.connect);
        wr.write_string(&self.sql);
    }
}

fn odbc_field_to_display_text(f: &OdbcFieldData) -> String {
    if f.is_null {
        return String::new();
    }
    match f.sdt {
        SDT_BOOL => {
            if f.i64_val != 0 {
                "真".to_owned()
            } else {
                "假".to_owned()
            }
        }
        SDT_BYTE | SDT_SHORT | SDT_INT => f.i64_val.to_string(),
        SDT_FLOAT | SDT_DOUBLE => data_src::format_f64_compact(f.f64_val),
        SDT_DATE_TIME => {
            let p = datetime::date_to_ymd_hms(f.f64_val);
            format!(
                "{:04}-{:02}-{:02} {:02}:{:02}:{:02}",
                p.year, p.month, p.day, p.hour, p.minute, p.second
            )
        }
        SDT_BIN => String::new(),
        _ => f.text.clone(),
    }
}

struct OdbcProviderBackend {
    base: ProviderBase,
    conn: OdbcConnection,
    rs: OdbcRecordset,
    table_name: String,
    cols: Vec<OdbcColumnMeta>,
    col_indices: Vec<i32>,
    col_headers: Vec<String>,
    rows: Vec<Vec<String>>,
}

impl OdbcProviderBackend {
    fn new() -> Self {
        let mut base = ProviderBase::default();
        base.fixed_rows = 1;
        Self {
            base,
            conn: OdbcConnection::new(),
            rs: OdbcRecordset::new(),
            table_name: String::new(),
            cols: Vec::new(),
            col_indices: Vec::new(),
            col_headers: Vec::new(),
            rows: Vec::new(),
        }
    }

    fn open(&mut self, connect_str: &str, sql_str: &str) -> bool {
        self.close();
        if connect_str.is_empty() || sql_str.is_empty() {
            return false;
        }
        if !self.conn.open(connect_str, false, true, ptr::null_mut()) {
            return false;
        }
        let trimmed = sql_str.trim();
        if trimmed.is_empty() {
            self.close();
            return false;
        }
        let is_select =
            trimmed.len() >= 6 && trimmed.as_bytes()[..6].eq_ignore_ascii_case(b"SELECT");
        let query_sql = if is_select {
            self.table_name.clear();
            trimmed.to_owned()
        } else {
            self.table_name = trimmed.to_owned();
            format!("SELECT * FROM {}", trimmed)
        };

        if !self.rs.open(self.conn.hdbc(), &query_sql) {
            if !is_select {
                let fallback = format!("SELECT * FROM [{}]", trimmed);
                if !self.rs.open(self.conn.hdbc(), &fallback) {
                    self.close();
                    return false;
                }
            } else {
                self.close();
                return false;
            }
        }

        self.cols.clear();
        self.col_indices.clear();
        self.col_headers.clear();
        for (i, m) in self.rs.columns().iter().enumerate() {
            if matches!(m.sql_type, SQL_LONGVARBINARY | SQL_VARBINARY | SQL_BINARY) {
                continue;
            }
            self.cols.push(m.clone());
            self.col_indices.push(i as i32);
            self.col_headers.push(m.name.clone());
        }
        self.base.col_widths = vec![DEFAULT_COL_WIDTH; self.cols.len()];
        self.rows.clear();
        let rcnt = self.rs.row_count();
        self.rows.reserve(rcnt.max(0) as usize);
        for r in 0..rcnt {
            let mut row = Vec::with_capacity(self.cols.len());
            for &ci in &self.col_indices {
                let s = self
                    .rs
                    .get_cell(r, ci)
                    .map_or_else(String::new, odbc_field_to_display_text);
                row.push(s);
            }
            self.rows.push(row);
        }
        self.base.fixed_rows = if self.cols.is_empty() { 0 } else { 1 };
        true
    }

    fn close(&mut self) {
        self.rs.close();
        self.conn.close();
        self.table_name.clear();
        self.cols.clear();
        self.col_indices.clear();
        self.col_headers.clear();
        self.rows.clear();
        self.base.fixed_rows = 0;
    }
}

impl DataProvider for OdbcProviderBackend {
    fn base(&self) -> &ProviderBase {
        &self.base
    }
    fn base_mut(&mut self) -> &mut ProviderBase {
        &mut self.base
    }

    fn get_row_count(&self) -> i32 {
        if self.cols.is_empty() {
            0
        } else {
            1 + (self.rows.len() as i32)
        }
    }

    fn get_col_count(&self) -> i32 {
        self.cols.len() as i32
    }

    fn get_input_type(&self, row: i32, col: i32) -> i32 {
        if row <= 0 || col < 0 {
            return 0;
        }
        let Some(cm) = self.cols.get(col as usize) else {
            return 0;
        };
        match sql_type_to_sdt(cm.sql_type) {
            SDT_BYTE => 1,
            SDT_SHORT => 2,
            SDT_INT => 3,
            SDT_FLOAT => 5,
            SDT_DOUBLE => 6,
            SDT_BOOL => 7,
            SDT_DATE_TIME => 8,
            _ => 0,
        }
    }

    fn get_text(&mut self, row: i32, col: i32) -> String {
        if col < 0 || (col as usize) >= self.cols.len() {
            return String::new();
        }
        if row == 0 {
            return self.col_headers[col as usize].clone();
        }
        let data_row = row - 1;
        if data_row < 0 || (data_row as usize) >= self.rows.len() {
            return String::new();
        }
        self.rows[data_row as usize][col as usize].clone()
    }

    fn set_text(&mut self, row: i32, col: i32, text: &str) -> bool {
        if row <= 0 || col < 0 || (col as usize) >= self.cols.len() {
            return false;
        }
        let data_row = (row - 1) as usize;
        if data_row >= self.rows.len() {
            return false;
        }
        let it = self.get_input_type(row, col);
        self.rows[data_row][col as usize] = if it > 0 {
            data_src::format_input_text(text, it)
        } else {
            text.to_owned()
        };
        true
    }

    fn init_size(&mut self, rows: i32, cols: i32) -> bool {
        if !self.conn.is_open() || cols != self.get_col_count() {
            return false;
        }
        let r = rows.max(1);
        self.rows = vec![vec![String::new(); self.cols.len()]; (r - 1) as usize];
        true
    }

    fn insert_row(&mut self, row: i32, count: i32) -> bool {
        if !self.conn.is_open() || self.cols.is_empty() || count <= 0 {
            return false;
        }
        if row < self.get_row_count() {
            return false;
        }
        for _ in 0..count {
            self.rows.push(vec![String::new(); self.cols.len()]);
        }
        true
    }

    fn remove_row(&mut self, row: i32, count: i32) -> bool {
        if !self.conn.is_open() || row <= 0 || count <= 0 {
            return false;
        }
        let start = (row - 1) as usize;
        if start >= self.rows.len() {
            return false;
        }
        let del = (count as usize).min(self.rows.len() - start);
        self.rows.drain(start..(start + del));
        true
    }
}

#[cfg(windows)]
struct OdbcProviderState {
    form_id: u32,
    unit_id: u32,
    in_design: bool,
    props: OdbcProviderProps,
    backend: Arc<Mutex<OdbcProviderBackend>>,
    reg_id: usize,
    conn_cache: Vec<u8>,
    sql_cache: Vec<u8>,
}

#[cfg(windows)]
impl Drop for OdbcProviderState {
    fn drop(&mut self) {
        if self.reg_id != 0 {
            data_src::reg_unregister_provider(self.reg_id);
            self.reg_id = 0;
        }
    }
}

#[cfg(windows)]
impl OdbcProviderState {
    fn reopen(&self) {
        if !self.in_design {
            let _ = self
                .backend
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .open(&self.props.connect, &self.props.sql);
        }
    }
}

#[cfg(windows)]
unsafe fn odbcprovider_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_ptr as *mut OdbcProviderState);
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
                    data_src::paint_centered_bmp_resource(hdc, &rc, 1147);
                }
                w32::EndPaint(hwnd, &ps);
                return Some(0);
            }
            ds_w32::WM_PRINTCLIENT => {
                if wparam != 0 {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    data_src::paint_centered_bmp_resource(wparam as Handle, &rc, 1147);
                }
                return Some(0);
            }
            _ => {}
        }
    }
    None
}

#[cfg(windows)]
unsafe fn odbcprovider_on_nc_destroy(state_ptr: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_ptr as *mut OdbcProviderState);
    if st.reg_id != 0 {
        data_src::reg_unregister_provider(st.reg_id);
        st.reg_id = 0;
    }
    notify_unit_destroyed(st.form_id, st.unit_id);
}

#[cfg(windows)]
unsafe extern "system" fn create_odbcprovider(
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
    let mut props = OdbcProviderProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let in_design = bl_in_design_mode != 0;
    let hwnd = data_src::create_non_visual_window(
        "_EL_ODBCProvider",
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

    let backend = Arc::new(Mutex::new(OdbcProviderBackend::new()));
    let state = Box::new(OdbcProviderState {
        form_id: win_form_id,
        unit_id,
        in_design,
        props,
        backend: backend.clone(),
        reg_id: 0,
        conn_cache: Vec::new(),
        sql_cache: Vec::new(),
    });
    state.reopen();

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        KIND_ODBC_PROVIDER,
        state,
        Some(odbcprovider_msg_handler),
        None,
        Some(odbcprovider_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    let shared: SharedProvider = backend;
    let reg_id =
        data_src::reg_register_provider(win_form_id, unit_id, hunit, shared, "外部数据提供者");
    let _ = ui_host::with_unit_state::<OdbcProviderState, ()>(hunit, KIND_ODBC_PROVIDER, |st| {
        st.reg_id = reg_id;
    });
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_odbcprovider(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    ui_host::with_unit_state::<OdbcProviderState, Bool>(h_unit, KIND_ODBC_PROVIDER, |st| {
        let o = &mut *out;
        match index {
            0 => {
                o.text = write_cstring_cache(&mut st.conn_cache, &st.props.connect);
                1
            }
            1 => {
                o.text = write_cstring_cache(&mut st.sql_cache, &st.props.sql);
                1
            }
            _ => 0,
        }
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_odbcprovider(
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
    let _ = ui_host::with_unit_state::<OdbcProviderState, ()>(h_unit, KIND_ODBC_PROVIDER, |st| {
        match index {
            0 => {
                st.props.connect = cstr_to_string(val.text);
                st.reopen();
            }
            1 => {
                st.props.sql = cstr_to_string(val.text);
                st.reopen();
            }
            _ => {}
        }
    });
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_odbcprovider(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<OdbcProviderState, Handle>(h_unit, KIND_ODBC_PROVIDER, |st| {
        let mut wr = PropWriter::new();
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_odbcprovider(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = OdbcProviderProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_string(&mut p.connect, fn_cnv, param);
    apply_lang_cnv_string(&mut p.sql, fn_cnv, param);
    let mut wr = PropWriter::new();
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = ODBCProvider,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_odbcprovider))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_odbcprovider,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_odbcprovider,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_odbcprovider,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_odbcprovider))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(46);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("外部数据提供者"),
    eg_name: edk::cstr!("ODBCProvider"),
    explain: edk::cstr!("外部数据提供者用作为数据源提供对外部ODBC数据库的存取操作。它使用外部数据库作为数据的存储仓库，不支持备注和长字节集类型字段，不支持以下数据操作接口：\r\n1、置行高； 2、置类型； 3、置文本色； 4、置背景色； 5、置字体名； 6、置字体尺寸； 7、置字体属性； 8、置边距； 9、置文本输入格式； 10、置对齐方式； 11、置密码方式； 12、合并； 13、分解； 14、加线条； 15、删线条； 16、初始尺寸时同时改变列数； 17、在中间插入行； 18、插入列； 19、删除列。\r\n如果想对数据进行以上操作，应该先将数据通过数据源导出到通用提供者中。\r\n另外，在支持数据源的“插入行”接口时，将直接插入空白行数据，所以如果目的数据表在某字段上建立了主键索引、强制不为空等类似列约束条件时，将导致插入失败"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw() | 0x40000u32),
    unit_bmp_id: 1147,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 10,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
