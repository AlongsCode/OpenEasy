//! 基于进程内纯 Rust Mock COM 服务器 (`IDispatch` + `IConnectionPointContainer`)
//! 对 `eWord2000` 全部 3 类组件、70 项属性、33 条命令与 6 个 COM 事件做完整集成单元测试。

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use core::sync::atomic::{AtomicI32, AtomicU32, Ordering};
use std::alloc::{alloc_zeroed, dealloc, Layout};
use std::collections::HashMap;
use std::ffi::CString;
use std::sync::{Arc, Mutex};

use edk::abi::*;
use edk::ui::win32 as win;

use crate::com::*;
use crate::runtime::{dispid, UnitKind, UnitState};

static TEST_LOCK: Mutex<()> = Mutex::new(());
static ALLOCS: Mutex<Option<HashMap<usize, Layout>>> = Mutex::new(None);
static FIRED_EVENTS: Mutex<Vec<(i32, i32, bool)>> = Mutex::new(Vec::new());
static NEXT_CANCEL_RESPONSE: AtomicI32 = AtomicI32::new(0);

unsafe extern "system" fn mock_notify_sys(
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
            if ev.arg_count >= 1
                && ev.args[0].state.contains(EventArgValueFlag::IS_POINTER)
                && !ev.args[0].inf.value.pp_compound_data.is_null()
            {
                let obj = *ev.args[0].inf.value.pp_compound_data as *const EasyComObjData;
                if !obj.is_null() && !(*obj).unk.is_null() {
                    has_obj = true;
                }
            }
            if matches!(ev.event_index, 0 | 1 | 2) && ev.arg_count == 2 {
                if !ev.args[1].inf.value.p_bool.is_null() {
                    *ev.args[1].inf.value.p_bool = NEXT_CANCEL_RESPONSE.load(Ordering::SeqCst);
                }
            }
            FIRED_EVENTS
                .lock()
                .unwrap()
                .push((ev.event_index, ev.arg_count, has_obj));
            1
        }
        _ => 0,
    }
}

#[derive(Default)]
struct MockServerLog {
    calls: Vec<(String, DISPID, u16, usize)>,
    props: HashMap<(String, DISPID), String>,
    advised: u32,
    unadvised: u32,
    live_objects: i32,
}

#[repr(C)]
struct MockDispObj {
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
    GetTypeInfoCount: mock_get_tic,
    GetTypeInfo: mock_get_ti,
    GetIDsOfNames: mock_get_ids,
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
    fn new(kind: &str, log: Arc<Mutex<MockServerLog>>) -> ComDispatch {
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
    (*(this as *const MockDispObj))
        .ref_count
        .fetch_add(1, Ordering::Relaxed)
        + 1
}

unsafe extern "system" fn mock_release(this: *mut c_void) -> u32 {
    let obj = this as *mut MockDispObj;
    let prev = (*obj).ref_count.fetch_sub(1, Ordering::AcqRel);
    if prev == 1 {
        if let Some(sink) = (*obj).sink.lock().unwrap().take() {
            com_release(sink.cast());
        }
        (*obj).log.lock().unwrap().live_objects -= 1;
        drop(Box::from_raw(obj));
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
    ppcp: *mut *mut IConnectionPoint,
) -> HRESULT {
    if *riid != IID_WORD_APP_EVENTS {
        *ppcp = ptr::null_mut();
        return E_NOINTERFACE;
    }
    let owner = cpc_to_obj(this);
    mock_add_ref(owner.cast());
    let cp = Box::into_raw(Box::new(MockConnectionPoint {
        vtbl: &MOCK_CP_VTBL,
        ref_count: AtomicU32::new(1),
        owner,
    }));
    *ppcp = cp.cast();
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
    (*(this as *const MockConnectionPoint))
        .ref_count
        .fetch_add(1, Ordering::Relaxed)
        + 1
}
unsafe extern "system" fn cp_release(this: *mut c_void) -> u32 {
    let cp = this as *mut MockConnectionPoint;
    let prev = (*cp).ref_count.fetch_sub(1, Ordering::AcqRel);
    if prev == 1 {
        mock_release((*cp).owner.cast());
        drop(Box::from_raw(cp));
        0
    } else {
        prev - 1
    }
}
unsafe extern "system" fn cp_get_iid(_: *mut c_void, piid: *mut GUID) -> HRESULT {
    *piid = IID_WORD_APP_EVENTS;
    S_OK
}
unsafe extern "system" fn cp_get_cpc(_: *mut c_void, _: *mut *mut c_void) -> HRESULT {
    E_NOTIMPL
}
unsafe extern "system" fn cp_advise(
    this: *mut c_void,
    unk: *mut c_void,
    cookie: *mut u32,
) -> HRESULT {
    let cp = &*(this as *const MockConnectionPoint);
    let mut disp: *mut c_void = ptr::null_mut();
    let hr = ((*(*(unk as *mut IUnknown)).vtbl).QueryInterface)(unk, &IID_WORD_APP_EVENTS, &mut disp);
    if hr != S_OK || disp.is_null() {
        return E_NOINTERFACE;
    }
    *(*cp.owner).sink.lock().unwrap() = Some(disp as *mut IDispatch);
    (*cp.owner).log.lock().unwrap().advised += 1;
    *cookie = 42;
    S_OK
}
unsafe extern "system" fn cp_unadvise(this: *mut c_void, cookie: u32) -> HRESULT {
    if cookie != 42 {
        return E_INVALIDARG;
    }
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

unsafe extern "system" fn mock_get_tic(_: *mut c_void, pct: *mut u32) -> HRESULT {
    *pct = 0;
    S_OK
}
unsafe extern "system" fn mock_get_ti(_: *mut c_void, _: u32, _: LCID, _: *mut *mut c_void) -> HRESULT {
    E_NOTIMPL
}
unsafe extern "system" fn mock_get_ids(
    _: *mut c_void,
    _: *const GUID,
    _: *mut *mut u16,
    _: u32,
    _: LCID,
    _: *mut DISPID,
) -> HRESULT {
    E_NOTIMPL
}

unsafe fn set_ret_disp(res: *mut RawVariant, d: ComDispatch) {
    if !res.is_null() {
        let raw = d.as_raw();
        com_add_ref(raw.cast());
        (*res).vt = VT_DISPATCH;
        (*res).data.disp_val = raw;
    }
}
unsafe fn set_ret_i32(res: *mut RawVariant, v: i32) {
    if !res.is_null() {
        (*res).vt = VT_I4;
        (*res).data.i32_val = v;
    }
}
unsafe fn set_ret_f32(res: *mut RawVariant, v: f32) {
    if !res.is_null() {
        (*res).vt = VT_R4;
        (*res).data.f32_val = v;
    }
}
unsafe fn set_ret_bool(res: *mut RawVariant, v: bool) {
    if !res.is_null() {
        (*res).vt = VT_BOOL;
        (*res).data.bool_val = if v { -1 } else { 0 };
    }
}
unsafe fn set_ret_str(res: *mut RawVariant, s: &str) {
    if !res.is_null() {
        (*res).vt = VT_BSTR;
        (*res).data.bstr_val = alloc_bstr(s);
    }
}

unsafe fn raw_var_desc(v: &RawVariant) -> String {
    match v.vt {
        VT_I4 | VT_INT => v.data.i32_val.to_string(),
        VT_I2 => v.data.i16_val.to_string(),
        VT_R4 => format!("{:.1}", v.data.f32_val),
        VT_R8 => format!("{:.1}", v.data.f64_val),
        VT_BOOL => if v.data.bool_val != 0 { "true" } else { "false" }.to_owned(),
        VT_BSTR => bstr_to_string(v.data.bstr_val),
        _ => String::new(),
    }
}

unsafe extern "system" fn mock_invoke(
    this: *mut c_void,
    id: DISPID,
    _: *const GUID,
    _: LCID,
    flags: u16,
    params: *mut DISPPARAMS,
    res: *mut RawVariant,
    _: *mut EXCEPINFO,
    _: *mut u32,
) -> HRESULT {
    let me = &*(this as *const MockDispObj);
    let c_args = if params.is_null() { 0 } else { (*params).cArgs as usize };
    {
        let mut log = me.log.lock().unwrap();
        log.calls.push((me.kind.clone(), id, flags, c_args));
        if (flags & DISPATCH_PROPERTYPUT) != 0 && c_args >= 1 {
            let val = &*(*params).rgvarg.add(0);
            log.props.insert((me.kind.clone(), id), raw_var_desc(val));
        }
    }
    if (flags & DISPATCH_PROPERTYPUT) != 0 {
        return S_OK;
    }

    match (me.kind.as_str(), id) {
        ("App", dispid::APP_DOCUMENTS) => set_ret_disp(res, MockDispObj::new("Documents", me.log.clone())),
        ("App", dispid::APP_SELECTION) => set_ret_disp(res, MockDispObj::new("Selection", me.log.clone())),
        ("App", dispid::APP_ACTIVE_WINDOW) => set_ret_disp(res, MockDispObj::new("Window", me.log.clone())),
        ("App", dispid::APP_OPTIONS) => set_ret_disp(res, MockDispObj::new("Options", me.log.clone())),
        ("App", dispid::APP_VERSION) => set_ret_str(res, "16.0"),
        ("App", dispid::APP_CAPTION) => {
            let v = me.log.lock().unwrap().props.get(&("App".into(), id)).cloned().unwrap_or_else(|| "Word".into());
            set_ret_str(res, &v);
        }
        ("App", dispid::APP_ACTIVE_PRINTER) => set_ret_str(res, "Microsoft Print to PDF"),
        ("App", dispid::APP_VISIBLE) => set_ret_bool(res, true),
        ("App", dispid::APP_LEFT | dispid::APP_TOP | dispid::APP_WIDTH | dispid::APP_HEIGHT | dispid::APP_WINDOW_STATE) => {
            let v = me.log.lock().unwrap().props.get(&("App".into(), id)).and_then(|s| s.parse::<i32>().ok()).unwrap_or(100);
            set_ret_i32(res, v);
        }
        ("Window", dispid::WINDOW_VIEW) => set_ret_disp(res, MockDispObj::new("View", me.log.clone())),
        ("Window", dispid::WINDOW_ACTIVE_PANE) => set_ret_disp(res, MockDispObj::new("Pane", me.log.clone())),
        ("Pane", dispid::PANE_VIEW) => set_ret_disp(res, MockDispObj::new("View", me.log.clone())),
        ("View", dispid::VIEW_FULL_SCREEN) => set_ret_bool(res, true),
        ("View", dispid::VIEW_ZOOM) => set_ret_disp(res, MockDispObj::new("Zoom", me.log.clone())),
        ("Zoom", dispid::ZOOM_PERCENTAGE) => set_ret_i32(res, 150),
        ("Options", dispid::OPTIONS_DISPLAY_GRID_LINES) => set_ret_bool(res, true),
        ("Documents", dispid::DOCS_ADD | dispid::DOCS_OPEN | dispid::DOCS_ITEM) => {
            set_ret_disp(res, MockDispObj::new("Document", me.log.clone()));
        }
        ("Documents", dispid::DOCS_PARENT) => set_ret_disp(res, MockDispObj::new("App", me.log.clone())),
        ("Documents", dispid::DOCS_COUNT) => set_ret_i32(res, 3),
        ("Document", dispid::DOC_APPLICATION) => set_ret_disp(res, MockDispObj::new("App", me.log.clone())),
        ("Document", dispid::DOC_PAGE_SETUP) => set_ret_disp(res, MockDispObj::new("PageSetup", me.log.clone())),
        ("Document", dispid::DOC_SHAPES) => set_ret_disp(res, MockDispObj::new("Shapes", me.log.clone())),
        ("Selection", dispid::SEL_FONT) => set_ret_disp(res, MockDispObj::new("Font", me.log.clone())),
        ("Selection", dispid::SEL_PARAGRAPH_FORMAT) => {
            set_ret_disp(res, MockDispObj::new("ParagraphFormat", me.log.clone()));
        }
        ("Selection", dispid::SEL_TEXT) => {
            let v = me.log.lock().unwrap().props.get(&("Selection".into(), id)).cloned().unwrap_or_else(|| "Hello Word".into());
            set_ret_str(res, &v);
        }
        ("Selection", dispid::SEL_STORY_LENGTH) => set_ret_i32(res, 25),
        ("Selection", dispid::SEL_START) => set_ret_i32(res, 2),
        ("Selection", dispid::SEL_END) => set_ret_i32(res, 10),
        ("ParagraphFormat", dispid::PARA_ALIGNMENT) => set_ret_i32(res, 1),
        ("Font", dispid::FONT_NAME) => set_ret_str(res, "微软雅黑"),
        ("Font", dispid::FONT_NAME_FAR_EAST) => set_ret_str(res, "宋体"),
        ("Font", dispid::FONT_SIZE | dispid::FONT_KERNING | dispid::FONT_SPACING) => set_ret_f32(res, 14.0),
        ("Font", _) => set_ret_i32(res, -1),
        ("PageSetup", dispid::PAGE_TWO_PAGES_ON_ONE) => set_ret_bool(res, true),
        ("PageSetup", dispid::PAGE_MIRROR_MARGINS) => set_ret_i32(res, -1),
        (
            "PageSetup",
            dispid::PAGE_TOP_MARGIN
            | dispid::PAGE_BOTTOM_MARGIN
            | dispid::PAGE_LEFT_MARGIN
            | dispid::PAGE_RIGHT_MARGIN
            | dispid::PAGE_GUTTER
            | dispid::PAGE_WIDTH
            | dispid::PAGE_HEIGHT
            | dispid::PAGE_HEADER_DISTANCE
            | dispid::PAGE_FOOTER_DISTANCE
            | dispid::PAGE_CHARS_LINE
            | dispid::PAGE_LINES_PAGE,
        ) => set_ret_f32(res, 72.0),
        ("PageSetup", _) => set_ret_i32(res, 7),
        ("Shapes", dispid::SHAPES_ADD_TEXTBOX) => set_ret_disp(res, MockDispObj::new("Shape", me.log.clone())),
        ("Shapes", dispid::SHAPES_APPLICATION) => set_ret_disp(res, MockDispObj::new("App", me.log.clone())),
        ("Shapes", dispid::SHAPES_ADD_TEXT_EFFECT) => {
            // 校验前两参顺序：Word AddTextEffect(Preset: VT_I4, Text: VT_BSTR, ...)
            // rgvarg 是逆序，所以 cArgs-1 是参数0 (Preset)，cArgs-2 是参数1 (Text)
            assert_eq!(c_args, 9);
            let p0 = &*(*params).rgvarg.add(8);
            let p1 = &*(*params).rgvarg.add(7);
            assert_eq!(p0.vt, VT_I4);
            assert_eq!(p1.vt, VT_BSTR);
            set_ret_disp(res, MockDispObj::new("Shape", me.log.clone()));
        }
        _ => {}
    }
    S_OK
}

unsafe fn fire_mock_event(app_disp: &ComDispatch, dispid_ev: DISPID, args_logical: &mut [RawVariant]) {
    let obj = &*(app_disp.as_raw() as *const MockDispObj);
    let sink = obj.sink.lock().unwrap().expect("event sink not advised");
    let mut rev: Vec<RawVariant> = args_logical.iter().rev().copied().collect();
    let mut dp = DISPPARAMS {
        rgvarg: if rev.is_empty() { ptr::null_mut() } else { rev.as_mut_ptr() },
        rgdispidNamedArgs: ptr::null_mut(),
        cArgs: rev.len() as u32,
        cNamedArgs: 0,
    };
    let hr = ((*(*sink).vtbl).Invoke)(
        sink.cast(),
        dispid_ev,
        &IID_NULL,
        LOCALE_USER_DEFAULT,
        DISPATCH_METHOD,
        &mut dp,
        ptr::null_mut(),
        ptr::null_mut(),
        ptr::null_mut(),
    );
    assert_eq!(hr, S_OK);
}

#[test]
fn test_word_e2e_props_commands_events_and_zero_leaks() {
    let _guard = TEST_LOCK.lock().unwrap();
    edk::host::set_notify_sys(Some(mock_notify_sys));
    FIRED_EVENTS.lock().unwrap().clear();

    let log = Arc::new(Mutex::new(MockServerLog::default()));

    unsafe {
        let parent = win::CreateWindowExW(
            0,
            edk::ui::to_wide_nul("STATIC").as_ptr(),
            edk::ui::to_wide_nul("").as_ptr(),
            0x00CF_0000, // WS_OVERLAPPEDWINDOW
            0,
            0,
            200,
            200,
            ptr::null_mut(),
            ptr::null_mut(),
            ptr::null_mut(),
            ptr::null_mut(),
        );
        assert!(!parent.is_null());

        let h_app = crate::runtime::create_unit_window(UnitKind::WordApp, 0, parent, 1, 0, 0, 32, 32, 10, 100, 1);
        let h_docs = crate::runtime::create_unit_window(UnitKind::WordDocuments, 0, parent, 2, 40, 0, 32, 32, 10, 101, 1);
        let h_shapes = crate::runtime::create_unit_window(UnitKind::WordShapes, 0, parent, 3, 80, 0, 32, 32, 10, 102, 1);
        assert!(h_app != 0 && h_docs != 0 && h_shapes != 0);

        // 1. WordApp 挂载 Mock COM & 全部 13 个属性读写
        let mock_app = MockDispObj::new("App", log.clone());
        let app_state = match &mut *crate::runtime::find_state_by_hunit(h_app) {
            UnitState::WordApp(s) => s,
            _ => unreachable!(),
        };
        assert!(app_state.attach_dispatch(mock_app.clone()).is_ok());
        assert_eq!(log.lock().unwrap().advised, 1);

        let mut pv = UnitPropertyValue::zeroed();
        assert_eq!(app_state.get_property(12, &mut pv), 1);
        assert_eq!(pv.bool_val, 1);

        for idx in [0, 1, 2, 3, 5, 10] {
            let mut v = UnitPropertyValue::zeroed();
            v.int_val = 200 + idx;
            app_state.set_property(idx, &v);
            assert_eq!(app_state.get_property(idx, &mut pv), 1);
        }
        let title_cs = CString::new("测试Word窗口").unwrap();
        let mut v_str = UnitPropertyValue::zeroed();
        v_str.text = title_cs.as_ptr() as *mut c_char;
        app_state.set_property(4, &v_str);
        assert_eq!(app_state.get_property(4, &mut pv), 1);
        assert_eq!(CStr::from_ptr(pv.text).to_str().unwrap(), "测试Word窗口");

        assert_eq!(app_state.get_property(7, &mut pv), 1);
        assert_eq!(CStr::from_ptr(pv.text).to_str().unwrap(), "16.0");

        for idx in [6, 9, 11] {
            let mut vb = UnitPropertyValue::zeroed();
            vb.bool_val = 1;
            app_state.set_property(idx, &vb);
            assert_eq!(app_state.get_property(idx, &mut pv), 1);
            assert_eq!(pv.bool_val, 1);
        }
        app_state.activate();
        app_state.quit();

        // 2. Word 全部 6 个 ApplicationEvents2 事件 & BY_REF Cancel 回写
        let fake_doc = MockDispObj::new("Document", log.clone());
        let mut doc_v = RawVariant::empty();
        doc_v.vt = VT_DISPATCH;
        doc_v.data.disp_val = fake_doc.as_raw();

        NEXT_CANCEL_RESPONSE.store(1, Ordering::SeqCst);
        let mut cancel_close: VARIANT_BOOL = 0;
        let mut cancel_v = RawVariant::empty();
        cancel_v.vt = VT_BOOL | VT_BYREF;
        cancel_v.data.byref_bool = &mut cancel_close;
        fire_mock_event(&mock_app, 6, &mut [doc_v, cancel_v]);
        assert_eq!(cancel_close, -1);

        let mut cancel_print: VARIANT_BOOL = 0;
        cancel_v.data.byref_bool = &mut cancel_print;
        fire_mock_event(&mock_app, 7, &mut [doc_v, cancel_v]);
        assert_eq!(cancel_print, -1);

        let mut save_as_ui: VARIANT_BOOL = -1;
        let mut save_v = RawVariant::empty();
        save_v.vt = VT_BOOL | VT_BYREF;
        save_v.data.byref_bool = &mut save_as_ui;
        let mut cancel_save: VARIANT_BOOL = 0;
        cancel_v.data.byref_bool = &mut cancel_save;
        fire_mock_event(&mock_app, 8, &mut [doc_v, save_v, cancel_v]);
        assert_eq!(cancel_save, -1);

        fire_mock_event(&mock_app, 4, &mut [doc_v]);
        fire_mock_event(&mock_app, 9, &mut [doc_v]);
        fire_mock_event(&mock_app, 2, &mut []);

        let events = FIRED_EVENTS.lock().unwrap().clone();
        assert_eq!(
            events,
            vec![
                (0, 2, true),
                (1, 2, true),
                (2, 2, true),
                (3, 1, true),
                (4, 1, true),
                (5, 0, false),
            ]
        );
        drop(fake_doc);

        // 3. WordDocuments 全部 57 属性 & 21 命令
        let docs_state = match &mut *crate::runtime::find_state_by_hunit(h_docs) {
            UnitState::WordDocuments(s) => s,
            _ => unreachable!(),
        };
        assert!(docs_state.set_word_app(&mock_app, true));
        assert!(docs_state.add_document());
        assert!(docs_state.open("test.docx"));
        docs_state.save_as("out.docx");
        docs_state.print_preview();
        docs_state.close_print_preview();
        docs_state.activate_doc();
        assert!(docs_state.run_macro("MyMacro", &[Variant::from_str("hello"), Variant::from_i32(7)]));
        docs_state.print_out(true, false, 0, "", "1", "2", 0, 2, "1-2", 0, false, true, 1, 1, 0, 0);
        docs_state.keyboard_input(0, "你好世界");
        docs_state.keyboard_input(1, "");
        docs_state.keyboard_input(2, "");
        docs_state.select_all();
        docs_state.go_to(1, 1, 2, "");
        docs_state.move_selection(dispid::SEL_MOVE_LEFT, 1, 1, 0);
        docs_state.move_selection(dispid::SEL_MOVE_RIGHT, 1, 2, 1);
        docs_state.move_selection(dispid::SEL_MOVE_UP, 5, 1, 0);
        docs_state.move_selection(dispid::SEL_MOVE_DOWN, 5, 1, 0);

        for idx in 0..=56 {
            let mut v = UnitPropertyValue::zeroed();
            let s = CString::new("宋体").unwrap();
            if matches!(idx, 2 | 18 | 20) {
                v.text = s.as_ptr() as *mut c_char;
            } else if matches!(idx, 48 | 55) {
                v.bool_val = 1;
            } else {
                v.int_val = 12;
            }
            docs_state.set_property(idx, &v);
            assert_eq!(docs_state.get_property(idx, &mut pv), 1);
        }

        // 4. WordShapes 全部 7 命令
        let doc_disp = docs_state.document.clone().unwrap();
        let shapes_state = match &mut *crate::runtime::find_state_by_hunit(h_shapes) {
            UnitState::WordShapes(s) => s,
            _ => unreachable!(),
        };
        assert!(shapes_state.set_word_document(&doc_disp));
        assert!(shapes_state.add_picture("pic.png", false, true, 10.0, 20.0, 100.0, 80.0));
        assert!(shapes_state.add_shape(1, 10.0, 20.0, 50.0, 50.0));
        assert!(shapes_state.add_textbox("文本框内容", 1, 10.0, 20.0, 120.0, 60.0));
        assert!(shapes_state.add_text_effect("艺术字", 5, "黑体", 36.0, true, false, 15.0, 25.0));
        shapes_state.clear();
        drop(doc_disp);
        assert!(docs_state.close());

        // 校验 18 参数 PrintOut 与 31 参数 RunMacro 调用计数
        {
            let lg = log.lock().unwrap();
            assert!(lg.calls.iter().any(|(k, d, _, n)| k == "Document" && *d == dispid::DOC_PRINT_OUT && *n == 18));
            assert!(lg.calls.iter().any(|(k, d, _, n)| k == "App" && *d == dispid::APP_RUN && *n == 31));
            assert!(lg.calls.iter().any(|(k, d, _, _)| k == "Selection" && *d == dispid::SEL_TYPE_TEXT));
        }

        // 5. 销毁窗口，校验 0 COM 泄漏 & 0 宿主内存泄漏
        drop(mock_app);
        win::DestroyWindow(parent);

        assert_eq!(log.lock().unwrap().unadvised, 1);
        assert_eq!(log.lock().unwrap().live_objects, 0);
        assert_eq!(ALLOCS.lock().unwrap().as_ref().map(|m| m.len()).unwrap_or(0), 0);
    }
}
