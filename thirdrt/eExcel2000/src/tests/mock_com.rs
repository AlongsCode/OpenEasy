//! 宿主 `NotifySys` 模拟器与进程内 Mock COM 服务器（`IDispatch` + `IConnectionPointContainer`）。

use core::ffi::c_void;
use core::ptr;
use core::sync::atomic::{AtomicI32, AtomicU32, Ordering};
use std::alloc::{alloc_zeroed, dealloc, Layout};
use std::collections::HashMap;
use std::sync::{Arc, Mutex};

use edk::abi::*;
use edk::ui::win32 as win;

use crate::com::*;
use crate::runtime::dispid;

pub(super) static TEST_LOCK: Mutex<()> = Mutex::new(());
pub(super) static ALLOCS: Mutex<Option<HashMap<usize, Layout>>> = Mutex::new(None);
pub(super) static FIRED_EVENTS: Mutex<Vec<(i32, i32, bool, bool)>> = Mutex::new(Vec::new());
pub(super) static NEXT_CANCEL_RESPONSE: AtomicI32 = AtomicI32::new(0);

pub(super) unsafe extern "system" fn mock_notify_sys(
    msg: NotifySys,
    p1: NotifyParam,
    _p2: NotifyParam,
) -> NotifyRet {
    match msg {
        NotifySys::NRS_MALLOC => {
            let sz = p1.max(1);
            let layout = Layout::from_size_align(sz, 8).unwrap();
            let ptr = alloc_zeroed(layout);
            ALLOCS
                .lock()
                .unwrap()
                .get_or_insert_with(HashMap::new)
                .insert(ptr as usize, layout);
            ptr as usize
        }
        NotifySys::NRS_MFREE => {
            if let Some(layout) = ALLOCS
                .lock()
                .unwrap()
                .get_or_insert_with(HashMap::new)
                .remove(&p1)
            {
                dealloc(p1 as *mut u8, layout);
            }
            0
        }
        NotifySys::NRS_EVENT_NOTIFY2 => {
            let ev = &mut *(p1 as *mut EventNotify2);
            let mut has_obj = false;
            let mut save_as_ui = false;
            if ev.arg_count >= 1
                && ev.args[0].state.contains(EventArgValueFlag::IS_POINTER)
                && !ev.args[0].inf.value.pp_compound_data.is_null()
            {
                let obj = *ev.args[0].inf.value.pp_compound_data as *const EasyComObjData;
                if !obj.is_null() && !(*obj).unk.is_null() {
                    has_obj = true;
                }
            }
            if ev.event_index == 4 && ev.arg_count == 3 {
                save_as_ui = ev.args[1].inf.value.bool_val != 0;
                if !ev.args[2].inf.value.p_bool.is_null() {
                    *ev.args[2].inf.value.p_bool = NEXT_CANCEL_RESPONSE.load(Ordering::SeqCst);
                }
            } else if (ev.event_index == 3 || ev.event_index == 5) && ev.arg_count == 2 {
                if !ev.args[1].inf.value.p_bool.is_null() {
                    *ev.args[1].inf.value.p_bool = NEXT_CANCEL_RESPONSE.load(Ordering::SeqCst);
                }
            }
            FIRED_EVENTS
                .lock()
                .unwrap()
                .push((ev.event_index, ev.arg_count, has_obj, save_as_ui));
            1
        }
        _ => 0,
    }
}

// ============================================================================
// 2. 进程内 Mock COM 对象（通用 IDispatch + IConnectionPointContainer）
// ============================================================================

#[derive(Default)]
pub(super) struct MockServerLog {
    pub(super) calls: Vec<(String, DISPID, u16, usize)>,
    pub(super) props: HashMap<(String, DISPID), String>,
    pub(super) advised: u32,
    pub(super) unadvised: u32,
    pub(super) live_objects: i32,
}

#[repr(C)]
pub(super) struct MockDispObj {
    vtbl: *const IDispatchVtbl,
    cpc_vtbl: *const IConnectionPointContainerVtbl,
    ref_count: AtomicU32,
    kind: String,
    log: Arc<Mutex<MockServerLog>>,
    sink: Mutex<Option<*mut IDispatch>>,
}

static MOCK_DISP_VTBL: IDispatchVtbl = IDispatchVtbl {
    base: IUnknownVtbl {
        QueryInterface: mock_qi,
        AddRef: mock_add_ref,
        Release: mock_release,
    },
    GetTypeInfoCount: mock_get_type_info_count,
    GetTypeInfo: mock_get_type_info,
    GetIDsOfNames: mock_get_ids_of_names,
    Invoke: mock_invoke,
};

static MOCK_CPC_VTBL: IConnectionPointContainerVtbl = IConnectionPointContainerVtbl {
    base: IUnknownVtbl {
        QueryInterface: mock_cpc_qi,
        AddRef: mock_cpc_add_ref,
        Release: mock_cpc_release,
    },
    EnumConnectionPoints: mock_enum_cp,
    FindConnectionPoint: mock_find_cp,
};

#[repr(C)]
struct MockConnectionPoint {
    vtbl: *const IConnectionPointVtbl,
    ref_count: AtomicU32,
    owner: *mut MockDispObj,
}

static MOCK_CP_VTBL: IConnectionPointVtbl = IConnectionPointVtbl {
    base: IUnknownVtbl {
        QueryInterface: cp_qi,
        AddRef: cp_add_ref,
        Release: cp_release,
    },
    GetConnectionInterface: cp_get_iid,
    GetConnectionPointContainer: cp_get_cpc,
    Advise: cp_advise,
    Unadvise: cp_unadvise,
    EnumConnections: cp_enum,
};

impl MockDispObj {
    pub(super) fn new(kind: &str, log: Arc<Mutex<MockServerLog>>) -> ComDispatch {
        log.lock().unwrap().live_objects += 1;
        let raw = Box::into_raw(Box::new(MockDispObj {
            vtbl: &MOCK_DISP_VTBL,
            cpc_vtbl: &MOCK_CPC_VTBL,
            ref_count: AtomicU32::new(1),
            kind: kind.to_owned(),
            log,
            sink: Mutex::new(None),
        }));
        unsafe { ComDispatch::from_raw_owned(raw as *mut IDispatch).unwrap() }
    }
}

unsafe fn cpc_to_obj(this: *mut c_void) -> *mut MockDispObj {
    let off = core::mem::offset_of!(MockDispObj, cpc_vtbl);
    (this as *mut u8).sub(off) as *mut MockDispObj
}

unsafe extern "system" fn mock_qi(
    this: *mut c_void,
    riid: *const GUID,
    ppv: *mut *mut c_void,
) -> HRESULT {
    let iid = *riid;
    let obj = this as *mut MockDispObj;
    if iid == IID_IUNKNOWN || iid == IID_IDISPATCH {
        *ppv = this;
        mock_add_ref(this);
        S_OK
    } else if iid == IID_ICONNECTIONPOINTCONTAINER {
        *ppv = (&mut (*obj).cpc_vtbl as *mut *const IConnectionPointContainerVtbl).cast();
        mock_add_ref(this);
        S_OK
    } else {
        *ppv = ptr::null_mut();
        E_NOINTERFACE
    }
}

unsafe extern "system" fn mock_add_ref(this: *mut c_void) -> u32 {
    let obj = &*(this as *const MockDispObj);
    obj.ref_count.fetch_add(1, Ordering::Relaxed) + 1
}

unsafe extern "system" fn mock_release(this: *mut c_void) -> u32 {
    let obj = &*(this as *const MockDispObj);
    let prev = obj.ref_count.fetch_sub(1, Ordering::AcqRel);
    if prev == 1 {
        let boxed = Box::from_raw(this as *mut MockDispObj);
        boxed.log.lock().unwrap().live_objects -= 1;
        0
    } else {
        prev - 1
    }
}

unsafe extern "system" fn mock_cpc_qi(
    this: *mut c_void,
    riid: *const GUID,
    ppv: *mut *mut c_void,
) -> HRESULT {
    mock_qi(cpc_to_obj(this).cast(), riid, ppv)
}

unsafe extern "system" fn mock_cpc_add_ref(this: *mut c_void) -> u32 {
    mock_add_ref(cpc_to_obj(this).cast())
}

unsafe extern "system" fn mock_cpc_release(this: *mut c_void) -> u32 {
    mock_release(cpc_to_obj(this).cast())
}

unsafe extern "system" fn mock_enum_cp(_: *mut c_void, _: *mut *mut c_void) -> HRESULT {
    E_NOTIMPL
}

unsafe extern "system" fn mock_find_cp(
    this: *mut c_void,
    riid: *const GUID,
    pp_cp: *mut *mut IConnectionPoint,
) -> HRESULT {
    if *riid != IID_EXCEL_APP_EVENTS {
        *pp_cp = ptr::null_mut();
        return E_NOINTERFACE;
    }
    let owner = cpc_to_obj(this);
    mock_add_ref(owner.cast());
    let cp = Box::into_raw(Box::new(MockConnectionPoint {
        vtbl: &MOCK_CP_VTBL,
        ref_count: AtomicU32::new(1),
        owner,
    }));
    *pp_cp = cp as *mut IConnectionPoint;
    S_OK
}

unsafe extern "system" fn cp_qi(
    this: *mut c_void,
    riid: *const GUID,
    ppv: *mut *mut c_void,
) -> HRESULT {
    if *riid == IID_IUNKNOWN {
        *ppv = this;
        cp_add_ref(this);
        S_OK
    } else {
        *ppv = ptr::null_mut();
        E_NOINTERFACE
    }
}

unsafe extern "system" fn cp_add_ref(this: *mut c_void) -> u32 {
    let cp = &*(this as *const MockConnectionPoint);
    cp.ref_count.fetch_add(1, Ordering::Relaxed) + 1
}

unsafe extern "system" fn cp_release(this: *mut c_void) -> u32 {
    let cp = &*(this as *const MockConnectionPoint);
    let prev = cp.ref_count.fetch_sub(1, Ordering::AcqRel);
    if prev == 1 {
        let boxed = Box::from_raw(this as *mut MockConnectionPoint);
        mock_release(boxed.owner.cast());
        0
    } else {
        prev - 1
    }
}

unsafe extern "system" fn cp_get_iid(_: *mut c_void, iid: *mut GUID) -> HRESULT {
    *iid = IID_EXCEL_APP_EVENTS;
    S_OK
}

unsafe extern "system" fn cp_get_cpc(_: *mut c_void, _: *mut *mut c_void) -> HRESULT {
    E_NOTIMPL
}

unsafe extern "system" fn cp_advise(
    this: *mut c_void,
    unk_sink: *mut c_void,
    cookie: *mut u32,
) -> HRESULT {
    let cp = &*(this as *const MockConnectionPoint);
    let mut disp_raw: *mut c_void = ptr::null_mut();
    let unk = unk_sink as *mut IUnknown;
    let hr = ((*(*unk).vtbl).QueryInterface)(unk_sink, &IID_EXCEL_APP_EVENTS, &mut disp_raw);
    if hr != S_OK || disp_raw.is_null() {
        return hr;
    }
    *(*cp.owner).sink.lock().unwrap() = Some(disp_raw as *mut IDispatch);
    (*cp.owner).log.lock().unwrap().advised += 1;
    *cookie = 77;
    S_OK
}

unsafe extern "system" fn cp_unadvise(this: *mut c_void, _cookie: u32) -> HRESULT {
    let cp = &*(this as *const MockConnectionPoint);
    if let Some(sink) = (*cp.owner).sink.lock().unwrap().take() {
        com_release(sink.cast());
    }
    (*cp.owner).log.lock().unwrap().unadvised += 1;
    S_OK
}

unsafe extern "system" fn cp_enum(_: *mut c_void, _: *mut *mut c_void) -> HRESULT {
    E_NOTIMPL
}

unsafe extern "system" fn mock_get_type_info_count(_: *mut c_void, pct: *mut u32) -> HRESULT {
    *pct = 0;
    S_OK
}

unsafe extern "system" fn mock_get_type_info(
    _: *mut c_void,
    _: u32,
    _: LCID,
    _: *mut *mut c_void,
) -> HRESULT {
    E_NOTIMPL
}

unsafe extern "system" fn mock_get_ids_of_names(
    _: *mut c_void,
    _: *const GUID,
    _: *mut *mut u16,
    _: u32,
    _: LCID,
    _: *mut DISPID,
) -> HRESULT {
    E_NOTIMPL
}

unsafe fn set_var_dispatch(res: *mut RawVariant, d: ComDispatch) {
    if res.is_null() {
        return;
    }
    let raw = d.as_raw();
    com_add_ref(raw.cast());
    (*res).vt = VT_DISPATCH;
    (*res).data.disp_val = raw;
}

unsafe fn set_var_str(res: *mut RawVariant, s: &str) {
    if res.is_null() {
        return;
    }
    (*res).vt = VT_BSTR;
    (*res).data.bstr_val = alloc_bstr(s);
}

unsafe fn set_var_i32(res: *mut RawVariant, v: i32) {
    if res.is_null() {
        return;
    }
    (*res).vt = VT_I4;
    (*res).data.i32_val = v;
}

unsafe fn set_var_f64(res: *mut RawVariant, v: f64) {
    if res.is_null() {
        return;
    }
    (*res).vt = VT_R8;
    (*res).data.f64_val = v;
}

unsafe fn set_var_bool(res: *mut RawVariant, v: bool) {
    if res.is_null() {
        return;
    }
    (*res).vt = VT_BOOL;
    (*res).data.bool_val = if v { -1 } else { 0 };
}

unsafe extern "system" fn mock_invoke(
    this: *mut c_void,
    id: DISPID,
    _riid: *const GUID,
    _lcid: LCID,
    flags: u16,
    params: *mut DISPPARAMS,
    result: *mut RawVariant,
    _excep: *mut EXCEPINFO,
    _arg_err: *mut u32,
) -> HRESULT {
    let obj = &*(this as *const MockDispObj);
    let argc = if params.is_null() {
        0
    } else {
        (*params).cArgs as usize
    };
    obj.log
        .lock()
        .unwrap()
        .calls
        .push((obj.kind.clone(), id, flags, argc));

    let is_put = (flags & DISPATCH_PROPERTYPUT) != 0;
    if is_put && !params.is_null() && (*params).cArgs >= 1 {
        let v = Variant::from_raw_owned(*(*params).rgvarg);
        let repr = match v.vt() {
            VT_BSTR => v.to_string_lossy(),
            VT_BOOL => format!("{}", v.to_bool()),
            VT_I4 | VT_I2 => format!("{}", v.to_i32()),
            VT_R8 | VT_R4 => format!("{:.2}", v.to_f64()),
            VT_DISPATCH => "<disp>".to_owned(),
            _ => format!("vt={}", v.vt()),
        };
        // 避免 Drop 释放调用方持有的 rgvarg[0]
        core::mem::forget(v);
        obj.log
            .lock()
            .unwrap()
            .props
            .insert((obj.kind.clone(), id), repr);
        return S_OK;
    }

    // 返回模拟子对象或属性值
    match (obj.kind.as_str(), id) {
        ("App", dispid::APP_WORKBOOKS) => {
            set_var_dispatch(result, MockDispObj::new("Workbooks", obj.log.clone()));
        }
        ("App", dispid::APP_ACTIVE_WINDOW) => {
            set_var_dispatch(result, MockDispObj::new("Window", obj.log.clone()));
        }
        ("App", dispid::APP_APPLICATION) | ("Workbook", dispid::BOOK_APPLICATION) => {
            set_var_dispatch(result, MockDispObj::new("App", obj.log.clone()));
        }
        ("App", dispid::APP_VERSION) => set_var_str(result, "16.0"),
        ("App", dispid::APP_CAPTION) => set_var_str(result, "OpenEasy Excel"),
        ("App", dispid::APP_ACTIVE_PRINTER) => set_var_str(result, "Microsoft Print to PDF"),
        ("App", dispid::APP_STANDARD_FONT) => set_var_str(result, "微软雅黑"),
        ("App", dispid::APP_STANDARD_FONT_SIZE) => set_var_f64(result, 12.0),
        ("App", dispid::APP_LEFT) => set_var_f64(result, 10.5),
        ("App", dispid::APP_TOP) => set_var_f64(result, 20.5),
        ("App", dispid::APP_WIDTH) => set_var_f64(result, 800.0),
        ("App", dispid::APP_HEIGHT) => set_var_f64(result, 600.0),
        ("App", dispid::APP_WINDOW_STATE) => set_var_i32(result, -4137),
        ("App", dispid::APP_VISIBLE)
        | ("App", dispid::APP_ENABLE_EVENTS)
        | ("App", dispid::APP_DISPLAY_FULL_SCREEN) => set_var_bool(result, true),
        ("Window", dispid::WINDOW_ZOOM) => set_var_f64(result, 125.0),

        ("Workbooks", dispid::BOOKS_ADD) | ("Workbooks", dispid::BOOKS_OPEN) => {
            set_var_dispatch(result, MockDispObj::new("Workbook", obj.log.clone()));
        }
        ("Workbook", dispid::BOOK_SHEETS) => {
            set_var_dispatch(result, MockDispObj::new("Sheets", obj.log.clone()));
        }
        ("Sheets", dispid::SHEETS_COUNT) => set_var_i32(result, 3),
        ("Sheets", dispid::SHEETS_ITEM) | ("Sheets", dispid::SHEETS_ADD) => {
            set_var_dispatch(result, MockDispObj::new("Worksheet", obj.log.clone()));
        }
        ("Worksheet", dispid::SHEET_NAME) => set_var_str(result, "财务报表"),
        ("Worksheet", dispid::SHEET_INDEX) => set_var_i32(result, 2),
        ("Worksheet", dispid::SHEET_STANDARD_WIDTH) => set_var_f64(result, 8.38),
        ("Worksheet", dispid::SHEET_STANDARD_HEIGHT) => set_var_f64(result, 14.25),
        ("Worksheet", dispid::SHEET_RANGE) => {
            set_var_dispatch(result, MockDispObj::new("Range", obj.log.clone()));
        }
        ("Worksheet", dispid::SHEET_SHAPES) => {
            set_var_dispatch(result, MockDispObj::new("Shapes", obj.log.clone()));
        }
        ("Worksheet", dispid::SHEET_CHART_OBJECTS) => {
            set_var_dispatch(result, MockDispObj::new("ChartObjects", obj.log.clone()));
        }
        ("Shapes", dispid::SHAPES_ADD_PICTURE) => {
            set_var_dispatch(result, MockDispObj::new("Shape", obj.log.clone()));
        }
        ("Range", dispid::RANGE_VALUE) => set_var_f64(result, 1234.5),
        ("Range", dispid::RANGE_NUMBER_FORMAT_LOCAL) => set_var_str(result, "¥#,##0.00"),
        ("Range", dispid::RANGE_ADD_INDENT)
        | ("Range", dispid::RANGE_SHRINK_TO_FIT)
        | ("Range", dispid::RANGE_WRAP_TEXT) => set_var_bool(result, true),
        ("Range", dispid::RANGE_INDENT_LEVEL) => set_var_i32(result, 2),
        ("Range", dispid::RANGE_H_ALIGN) => set_var_i32(result, -4108),
        ("Range", dispid::RANGE_V_ALIGN) => set_var_i32(result, -4108),
        ("Range", dispid::RANGE_READING_ORDER) => set_var_i32(result, -5003),
        ("Range", dispid::RANGE_COLUMN_WIDTH) => set_var_f64(result, 18.0),
        ("Range", dispid::RANGE_ROW_HEIGHT) => set_var_f64(result, 24.0),
        ("Range", dispid::RANGE_COLUMNS) => {
            set_var_dispatch(result, MockDispObj::new("RangeCols", obj.log.clone()));
        }
        ("Range", dispid::RANGE_FONT) => {
            set_var_dispatch(result, MockDispObj::new("Font", obj.log.clone()));
        }
        ("Font", dispid::FONT_BOLD)
        | ("Font", dispid::FONT_ITALIC)
        | ("Font", dispid::FONT_SHADOW)
        | ("Font", dispid::FONT_STRIKETHROUGH)
        | ("Font", dispid::FONT_SUBSCRIPT)
        | ("Font", dispid::FONT_SUPERSCRIPT)
        | ("Font", dispid::FONT_UNDERLINE) => set_var_bool(result, true),
        ("Font", dispid::FONT_COLOR) => set_var_f64(result, 255.0),
        ("Font", dispid::FONT_SIZE) => set_var_f64(result, 14.0),
        ("Font", dispid::FONT_NAME) => set_var_str(result, "黑体"),

        ("ChartObjects", dispid::CHART_OBJECTS_PARENT) => {
            set_var_dispatch(result, MockDispObj::new("Worksheet", obj.log.clone()));
        }
        ("ChartObjects", dispid::CHART_OBJECTS_ADD) => {
            set_var_dispatch(result, MockDispObj::new("ChartObject", obj.log.clone()));
        }
        ("ChartObject", dispid::CHART_OBJECT_CHART) => {
            set_var_dispatch(result, MockDispObj::new("Chart", obj.log.clone()));
        }
        ("Chart", dispid::CHART_SERIES_COLLECTION) => {
            set_var_dispatch(result, MockDispObj::new("Series", obj.log.clone()));
        }
        ("Chart", dispid::CHART_TITLE) => {
            set_var_dispatch(result, MockDispObj::new("ChartTitle", obj.log.clone()));
        }
        ("Chart", dispid::CHART_AXES) => {
            set_var_dispatch(result, MockDispObj::new("Axis", obj.log.clone()));
        }
        ("Axis", dispid::AXIS_TITLE) => {
            set_var_dispatch(result, MockDispObj::new("AxisTitle", obj.log.clone()));
        }
        _ => {}
    }
    S_OK
}

pub(super) unsafe fn make_parent_window() -> win::HWND {
    let cls = edk::ui::to_wide_nul("STATIC");
    let title = edk::ui::to_wide_nul("eExcel2000_TestHost");
    win::CreateWindowExW(
        0,
        cls.as_ptr(),
        title.as_ptr(),
        0x8000_0000, // WS_POPUP
        0,
        0,
        200,
        200,
        ptr::null_mut(),
        ptr::null_mut(),
        ptr::null_mut(),
        ptr::null_mut(),
    )
}

pub(super) unsafe fn fire_mock_event(app_disp: &ComDispatch, dispid: DISPID, mut args: Vec<RawVariant>) {
    let mock = &*(app_disp.as_raw() as *const MockDispObj);
    let sink = mock.sink.lock().unwrap().expect("event sink must be advised");
    args.reverse();
    let mut params = DISPPARAMS {
        rgvarg: if args.is_empty() {
            ptr::null_mut()
        } else {
            args.as_mut_ptr()
        },
        rgdispidNamedArgs: ptr::null_mut(),
        cArgs: args.len() as u32,
        cNamedArgs: 0,
    };
    let hr = ((*(*sink).vtbl).Invoke)(
        sink.cast(),
        dispid,
        &IID_NULL,
        LOCALE_USER_DEFAULT,
        DISPATCH_METHOD,
        &mut params,
        ptr::null_mut(),
        ptr::null_mut(),
        ptr::null_mut(),
    );
    assert_eq!(hr, S_OK);
}
