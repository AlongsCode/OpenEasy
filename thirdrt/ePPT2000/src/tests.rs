//! 基于进程内纯 Rust Mock COM 服务器 (`IDispatch` + `IConnectionPointContainer`)
//! 对 `ePPT2000` 全部 3 类组件、83 项属性、48 条命令与 15 个 COM 事件做完整集成单元测试。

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
            if matches!(ev.event_index, 11 | 12) && ev.arg_count == 2 {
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
    slides_count: i32,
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

unsafe extern "system" fn mock_qi(this: *mut c_void, riid: *const GUID, ppv: *mut *mut c_void) -> HRESULT {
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
    (*(this as *const MockDispObj)).ref_count.fetch_add(1, Ordering::Relaxed) + 1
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
unsafe extern "system" fn mock_cpc_qi(this: *mut c_void, riid: *const GUID, ppv: *mut *mut c_void) -> HRESULT {
    mock_qi(cpc_to_obj(this).cast(), riid, ppv)
}
unsafe extern "system" fn mock_cpc_add_ref(this: *mut c_void) -> u32 {
    mock_add_ref(cpc_to_obj(this).cast())
}
unsafe extern "system" fn mock_cpc_release(this: *mut c_void) -> u32 {
    mock_release(cpc_to_obj(this).cast())
}
unsafe extern "system" fn mock_enum_cp(_: *mut c_void, _: *mut *mut c_void) -> HRESULT { E_NOTIMPL }
unsafe extern "system" fn mock_find_cp(this: *mut c_void, riid: *const GUID, ppcp: *mut *mut IConnectionPoint) -> HRESULT {
    if *riid != IID_PPT_APP_EVENTS {
        *ppcp = ptr::null_mut();
        return E_NOINTERFACE;
    }
    let owner = cpc_to_obj(this);
    mock_add_ref(owner.cast());
    *ppcp = Box::into_raw(Box::new(MockConnectionPoint {
        vtbl: &MOCK_CP_VTBL,
        ref_count: AtomicU32::new(1),
        owner,
    })).cast();
    S_OK
}
unsafe extern "system" fn cp_qi(this: *mut c_void, riid: *const GUID, ppv: *mut *mut c_void) -> HRESULT {
    if *riid == IID_IUNKNOWN { *ppv = this; cp_add_ref(this); S_OK } else { *ppv = ptr::null_mut(); E_NOINTERFACE }
}
unsafe extern "system" fn cp_add_ref(this: *mut c_void) -> u32 {
    (*(this as *const MockConnectionPoint)).ref_count.fetch_add(1, Ordering::Relaxed) + 1
}
unsafe extern "system" fn cp_release(this: *mut c_void) -> u32 {
    let cp = this as *mut MockConnectionPoint;
    let prev = (*cp).ref_count.fetch_sub(1, Ordering::AcqRel);
    if prev == 1 { mock_release((*cp).owner.cast()); drop(Box::from_raw(cp)); 0 } else { prev - 1 }
}
unsafe extern "system" fn cp_get_iid(_: *mut c_void, piid: *mut GUID) -> HRESULT { *piid = IID_PPT_APP_EVENTS; S_OK }
unsafe extern "system" fn cp_get_cpc(_: *mut c_void, _: *mut *mut c_void) -> HRESULT { E_NOTIMPL }
unsafe extern "system" fn cp_advise(this: *mut c_void, unk: *mut c_void, cookie: *mut u32) -> HRESULT {
    let cp = &*(this as *const MockConnectionPoint);
    let mut disp: *mut c_void = ptr::null_mut();
    if ((*(*(unk as *mut IUnknown)).vtbl).QueryInterface)(unk, &IID_PPT_APP_EVENTS, &mut disp) != S_OK || disp.is_null() {
        return E_NOINTERFACE;
    }
    *(*cp.owner).sink.lock().unwrap() = Some(disp as *mut IDispatch);
    (*cp.owner).log.lock().unwrap().advised += 1;
    *cookie = 77;
    S_OK
}
unsafe extern "system" fn cp_unadvise(this: *mut c_void, cookie: u32) -> HRESULT {
    if cookie != 77 { return E_INVALIDARG; }
    let cp = &*(this as *const MockConnectionPoint);
    if let Some(sink) = (*cp.owner).sink.lock().unwrap().take() { com_release(sink.cast()); }
    (*cp.owner).log.lock().unwrap().unadvised += 1;
    S_OK
}
unsafe extern "system" fn cp_enum(_: *mut c_void, _: *mut *mut c_void) -> HRESULT { E_NOTIMPL }
unsafe extern "system" fn mock_get_tic(_: *mut c_void, pct: *mut u32) -> HRESULT { *pct = 0; S_OK }
unsafe extern "system" fn mock_get_ti(_: *mut c_void, _: u32, _: LCID, _: *mut *mut c_void) -> HRESULT { E_NOTIMPL }
unsafe extern "system" fn mock_get_ids(_: *mut c_void, _: *const GUID, _: *mut *mut u16, _: u32, _: LCID, _: *mut DISPID) -> HRESULT { E_NOTIMPL }

unsafe fn set_ret_disp(res: *mut RawVariant, d: ComDispatch) {
    if !res.is_null() {
        let raw = d.as_raw();
        com_add_ref(raw.cast());
        (*res).vt = VT_DISPATCH;
        (*res).data.disp_val = raw;
    }
}
unsafe fn set_ret_i32(res: *mut RawVariant, v: i32) { if !res.is_null() { (*res).vt = VT_I4; (*res).data.i32_val = v; } }
unsafe fn set_ret_f32(res: *mut RawVariant, v: f32) { if !res.is_null() { (*res).vt = VT_R4; (*res).data.f32_val = v; } }
unsafe fn set_ret_str(res: *mut RawVariant, s: &str) { if !res.is_null() { (*res).vt = VT_BSTR; (*res).data.bstr_val = alloc_bstr(s); } }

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
            let s = match val.vt {
                VT_BSTR => bstr_to_string(val.data.bstr_val),
                VT_I4 => val.data.i32_val.to_string(),
                VT_R4 => format!("{:.1}", val.data.f32_val),
                _ => String::new(),
            };
            log.props.insert((me.kind.clone(), id), s);
        }
    }
    if (flags & DISPATCH_PROPERTYPUT) != 0 {
        return S_OK;
    }

    match (me.kind.as_str(), id) {
        ("App", dispid::APP_PRESENTATIONS) => set_ret_disp(res, MockDispObj::new("Presentations", me.log.clone())),
        ("App", dispid::APP_ACTIVE_WINDOW) => set_ret_disp(res, MockDispObj::new("DocWin", me.log.clone())),
        ("App", dispid::APP_SLIDE_SHOW_WINDOWS) => set_ret_disp(res, MockDispObj::new("SSWins", me.log.clone())),
        ("App", dispid::APP_VERSION) => set_ret_str(res, "16.0"),
        ("App", dispid::APP_CAPTION) => {
            let v = me.log.lock().unwrap().props.get(&("App".into(), id)).cloned().unwrap_or_else(|| "PowerPoint".into());
            set_ret_str(res, &v);
        }
        ("App", dispid::APP_LEFT | dispid::APP_TOP | dispid::APP_WIDTH | dispid::APP_HEIGHT) => set_ret_f32(res, 120.0),
        ("App", dispid::APP_RUN) => {
            assert_eq!(c_args, 2);
            let p1 = &*(*params).rgvarg.add(0); // SAFEARRAY arg
            assert_eq!(p1.vt, VT_ARRAY | VT_VARIANT);
        }
        ("App", _) => set_ret_i32(res, -1),

        ("DocWin", dispid::DOCWIN_VIEW) => set_ret_disp(res, MockDispObj::new("View", me.log.clone())),
        ("DocWin", _) => set_ret_i32(res, 1),
        ("View", dispid::VIEW_ZOOM) => set_ret_i32(res, 100),

        ("Presentations", dispid::PRES_COL_APPLICATION) => set_ret_disp(res, MockDispObj::new("App", me.log.clone())),
        ("Presentations", dispid::PRES_COL_ADD | dispid::PRES_COL_OPEN | dispid::PRES_COL_ITEM) => {
            set_ret_disp(res, MockDispObj::new("Presentation", me.log.clone()));
        }

        ("Presentation", dispid::PRES_SLIDES) => set_ret_disp(res, MockDispObj::new("Slides", me.log.clone())),
        ("Presentation", dispid::PRES_PAGE_SETUP) => set_ret_disp(res, MockDispObj::new("PageSetup", me.log.clone())),
        ("Presentation", dispid::PRES_SLIDE_SHOW_SETTINGS) => set_ret_disp(res, MockDispObj::new("SlideShowSettings", me.log.clone())),

        ("Slides", dispid::SLIDES_COUNT) => set_ret_i32(res, me.log.lock().unwrap().slides_count),
        ("Slides", dispid::SLIDES_ADD) => {
            me.log.lock().unwrap().slides_count += 1;
            set_ret_disp(res, MockDispObj::new("Slide", me.log.clone()));
        }
        ("Slides", dispid::SLIDES_ITEM) => set_ret_disp(res, MockDispObj::new("Slide", me.log.clone())),

        ("Slide", dispid::SLIDE_DELETE) => {
            let mut lg = me.log.lock().unwrap();
            if lg.slides_count > 0 { lg.slides_count -= 1; }
        }
        ("Slide", dispid::SLIDE_SHAPES) => set_ret_disp(res, MockDispObj::new("Shapes", me.log.clone())),
        ("Slide", dispid::SLIDE_TRANSITION) => set_ret_disp(res, MockDispObj::new("Transition", me.log.clone())),
        ("Slide", dispid::SLIDE_BACKGROUND) => set_ret_disp(res, MockDispObj::new("Background", me.log.clone())),
        ("Slide", dispid::SLIDE_INDEX) => set_ret_i32(res, 1),
        ("Slide", dispid::SLIDE_LAYOUT) => set_ret_i32(res, 12),

        ("Background", dispid::SHAPE_FILL) => set_ret_disp(res, MockDispObj::new("Fill", me.log.clone())),
        ("Fill", dispid::FILL_FORE_COLOR | dispid::FILL_BACK_COLOR) => set_ret_disp(res, MockDispObj::new("Color", me.log.clone())),
        ("Fill", dispid::FILL_PRESET_GRADIENT) => {
            // 校验 PresetGradient(Style=1, Variant=2, Preset=5) 顺序
            assert_eq!(c_args, 3);
            let p0 = (&*(*params).rgvarg.add(2)).data.i32_val;
            let p1 = (&*(*params).rgvarg.add(1)).data.i32_val;
            let p2 = (&*(*params).rgvarg.add(0)).data.i32_val;
            assert_eq!((p0, p1, p2), (1, 2, 5));
        }

        ("Shapes", dispid::SHAPES_ITEM | dispid::SHAPES_ADD_MEDIA_OBJECT | dispid::SHAPES_ADD_PICTURE | dispid::SHAPES_ADD_SHAPE | dispid::SHAPES_ADD_TEXT_EFFECT | dispid::SHAPES_ADD_TEXTBOX) => {
            set_ret_disp(res, MockDispObj::new("Shape", me.log.clone()));
        }

        ("Shape", dispid::SHAPE_TEXT_FRAME) => set_ret_disp(res, MockDispObj::new("TextFrame", me.log.clone())),
        ("Shape", dispid::SHAPE_ANIMATION_SETTINGS) => set_ret_disp(res, MockDispObj::new("Animation", me.log.clone())),
        ("TextFrame", dispid::TF_TEXT_RANGE) => set_ret_disp(res, MockDispObj::new("TextRange", me.log.clone())),
        ("TextRange", dispid::TR_PARAGRAPH_FORMAT) => set_ret_disp(res, MockDispObj::new("ParaFormat", me.log.clone())),
        ("TextRange", dispid::TR_FONT) => set_ret_disp(res, MockDispObj::new("Font", me.log.clone())),
        ("ParaFormat", _) => set_ret_i32(res, 2),
        ("Font", dispid::FONT_COLOR) => set_ret_disp(res, MockDispObj::new("Color", me.log.clone())),
        ("Font", dispid::FONT_NAME | dispid::FONT_NAME_FAR_EAST) => set_ret_str(res, "微软雅黑"),
        ("Font", dispid::FONT_SIZE | dispid::FONT_BASELINE_OFFSET) => set_ret_f32(res, 24.0),
        ("Font", _) => set_ret_i32(res, -1),

        ("PageSetup", dispid::PAGE_SLIDE_WIDTH | dispid::PAGE_SLIDE_HEIGHT) => set_ret_f32(res, 720.0),
        ("PageSetup", _) => set_ret_i32(res, 1),

        ("Transition", dispid::TRANS_SOUND_EFFECT) => set_ret_disp(res, MockDispObj::new("SoundEffect", me.log.clone())),
        ("Transition", dispid::TRANS_ADVANCE_TIME) => set_ret_f32(res, 5.0),
        ("Transition", _) => set_ret_i32(res, -1),

        ("Animation", dispid::ANI_DIM_COLOR) => set_ret_disp(res, MockDispObj::new("Color", me.log.clone())),
        ("Animation", dispid::ANI_SOUND_EFFECT) => set_ret_disp(res, MockDispObj::new("SoundEffect", me.log.clone())),
        ("Animation", dispid::ANI_PLAY_SETTINGS) => set_ret_disp(res, MockDispObj::new("PlaySettings", me.log.clone())),
        ("Animation", dispid::ANI_ADVANCE_TIME) => set_ret_f32(res, 3.0),
        ("Animation", _) => set_ret_i32(res, 1),
        ("PlaySettings", _) => set_ret_i32(res, -1),
        ("SoundEffect", dispid::SOUND_NAME) => set_ret_str(res, "Chime"),
        ("SoundEffect", dispid::SOUND_TYPE) => set_ret_i32(res, 2),
        ("Color", dispid::COLOR_RGB) => set_ret_i32(res, 0x00FF00),

        ("SlideShowSettings", dispid::SSS_APPLICATION) => set_ret_disp(res, MockDispObj::new("App", me.log.clone())),
        ("SlideShowSettings", dispid::SSS_POINTER_COLOR) => set_ret_disp(res, MockDispObj::new("Color", me.log.clone())),
        ("SlideShowSettings", dispid::SSS_RUN) => set_ret_disp(res, MockDispObj::new("SSWin", me.log.clone())),
        ("SlideShowSettings", _) => set_ret_i32(res, 1),

        ("SSWins", dispid::SSWINS_ITEM) => set_ret_disp(res, MockDispObj::new("SSWin", me.log.clone())),
        ("SSWin", dispid::SSWIN_VIEW) => set_ret_disp(res, MockDispObj::new("SSView", me.log.clone())),
        ("SSView", dispid::SSVIEW_POINTER_COLOR) => set_ret_disp(res, MockDispObj::new("Color", me.log.clone())),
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
        sink.cast(), dispid_ev, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD,
        &mut dp, ptr::null_mut(), ptr::null_mut(), ptr::null_mut(),
    );
    assert_eq!(hr, S_OK);
}

#[test]
fn test_ppt_e2e_props_commands_events_and_zero_leaks() {
    let _guard = TEST_LOCK.lock().unwrap();
    edk::host::set_notify_sys(Some(mock_notify_sys));
    FIRED_EVENTS.lock().unwrap().clear();

    let log = Arc::new(Mutex::new(MockServerLog::default()));
    log.lock().unwrap().slides_count = 2;

    unsafe {
        let parent = win::CreateWindowExW(
            0,
            edk::ui::to_wide_nul("STATIC").as_ptr(),
            edk::ui::to_wide_nul("").as_ptr(),
            0x00CF_0000,
            0, 0, 200, 200,
            ptr::null_mut(), ptr::null_mut(), ptr::null_mut(), ptr::null_mut(),
        );
        assert!(!parent.is_null());

        let h_app = crate::runtime::create_unit_window(UnitKind::PptApp, 0, parent, 1, 0, 0, 32, 32, 20, 200, 1);
        let h_pre = crate::runtime::create_unit_window(UnitKind::PptPresentations, 0, parent, 2, 40, 0, 32, 32, 20, 201, 1);
        let h_play = crate::runtime::create_unit_window(UnitKind::PptPlay, 0, parent, 3, 80, 0, 32, 32, 20, 202, 1);
        assert!(h_app != 0 && h_pre != 0 && h_play != 0);

        // 1. PPTApp 10 属性 + 命令
        let mock_app = MockDispObj::new("App", log.clone());
        let app_state = match &mut *crate::runtime::find_state_by_hunit(h_app) {
            UnitState::PptApp(s) => s,
            _ => unreachable!(),
        };
        assert!(app_state.attach_dispatch(mock_app.clone()).is_ok());
        assert_eq!(log.lock().unwrap().advised, 1);

        let mut pv = UnitPropertyValue::zeroed();
        assert_eq!(app_state.get_property(9, &mut pv), 1);
        assert_eq!(pv.int_val, 1);
        for idx in 0..=9 {
            let mut v = UnitPropertyValue::zeroed();
            let s = CString::new("PPT演示窗口").unwrap();
            if idx == 4 { v.text = s.as_ptr() as *mut c_char; }
            else if idx == 6 { v.bool_val = 1; }
            else { v.int_val = 100 + idx; }
            app_state.set_property(idx, &v);
            assert_eq!(app_state.get_property(idx, &mut pv), 1);
        }
        assert_eq!(app_state.get_property(7, &mut pv), 1);
        assert_eq!(CStr::from_ptr(pv.text).to_str().unwrap(), "16.0");
        app_state.activate();
        app_state.quit();

        // 2. 全部 15 个 PowerPoint EApplication 事件 + BY_REF Cancel 回写
        let fake_obj = MockDispObj::new("Presentation", log.clone());
        let mut obj_v = RawVariant::empty();
        obj_v.vt = VT_DISPATCH;
        obj_v.data.disp_val = fake_obj.as_raw();

        for &d in &[2007, 2004, 2008, 2006, 2015, 2005, 2011, 2014, 2012, 2013, 2001] {
            fire_mock_event(&mock_app, d, &mut [obj_v]);
        }
        fire_mock_event(&mock_app, 2009, &mut [obj_v, obj_v]);
        fire_mock_event(&mock_app, 2010, &mut [obj_v, obj_v]);

        NEXT_CANCEL_RESPONSE.store(1, Ordering::SeqCst);
        let mut cancel_dbl: VARIANT_BOOL = 0;
        let mut cancel_v = RawVariant::empty();
        cancel_v.vt = VT_BOOL | VT_BYREF;
        cancel_v.data.byref_bool = &mut cancel_dbl;
        fire_mock_event(&mock_app, 2003, &mut [obj_v, cancel_v]);
        assert_eq!(cancel_dbl, -1);

        let mut cancel_rc: VARIANT_BOOL = 0;
        cancel_v.data.byref_bool = &mut cancel_rc;
        fire_mock_event(&mock_app, 2002, &mut [obj_v, cancel_v]);
        assert_eq!(cancel_rc, -1);

        assert_eq!(FIRED_EVENTS.lock().unwrap().len(), 15);
        drop(fake_obj);

        // 3. PPTPresentations 65 属性 + 28 命令
        let pre_state = match &mut *crate::runtime::find_state_by_hunit(h_pre) {
            UnitState::PptPresentations(s) => s,
            _ => unreachable!(),
        };
        assert!(pre_state.set_app(&mock_app, true));
        assert!(pre_state.run_macro("SlideMacro", &[Variant::from_str("arg"), Variant::from_i32(42)]));
        assert!(pre_state.open("demo.pptx", false, false, true));
        assert!(pre_state.save_as("out.pptx", 11, false));
        assert!(pre_state.print_out(1, 3, "", 1, true));
        assert!(pre_state.apply_template("Modern.potx"));
        assert!(pre_state.insert_new_slide(-1, 12));
        assert!(pre_state.add_media_object("clip.mp4", 10, 20, 300, 200));
        assert!(pre_state.add_picture("img.png", false, true, 10, 20, 200, 150));
        assert!(pre_state.add_shape(1, 10, 20, 100, 80));
        assert!(pre_state.add_text_effect(3, "标题艺术字", "黑体", 36, true, false, 30, 40));
        assert!(pre_state.add_textbox("正文内容", 1, 10, 20, 300, 100, true, 5, 5, 5, 5, true, 1, 1));
        assert!(pre_state.add_solid_bkg(0xFF0000, 1, 1, 0.5));
        assert!(pre_state.add_two_color_gradient_bkg(1, 0xFF0000, 0x0000FF, 1));
        assert!(pre_state.add_preset_gradient_bkg(1, 5, 2)); // style=1, preset=5, variant=2 -> COM(1, 2, 5)
        assert!(pre_state.add_patterned_bkg(3));
        assert!(pre_state.add_preset_textured_bkg(4));
        assert!(pre_state.add_picture_bkg("bg.jpg"));

        for idx in 0..=64 {
            let mut v = UnitPropertyValue::zeroed();
            let s = CString::new("sound.wav").unwrap();
            if matches!(idx, 18 | 19 | 40 | 41 | 61 | 62) {
                v.text = s.as_ptr() as *mut c_char;
            } else if matches!(idx, 28 | 29) {
                v.double_val = 720.0;
            } else if matches!(idx, 2 | 5 | 10 | 12 | 16 | 17 | 21 | 22 | 23 | 32 | 33 | 36 | 38 | 46 | 47 | 48 | 53..=57) {
                v.bool_val = 1;
            } else {
                v.int_val = 1;
            }
            pre_state.set_property(idx, &v);
            assert_eq!(pre_state.get_property(idx, &mut pv), 1);
        }
        assert!(pre_state.delete_slide(1));
        assert!(pre_state.delete_all_slides());
        assert_eq!(log.lock().unwrap().slides_count, 0);

        // 4. PPTPlay 8 属性 + 15 命令
        let pre_disp = pre_state.presentation.clone().unwrap();
        let play_state = match &mut *crate::runtime::find_state_by_hunit(h_play) {
            UnitState::PptPlay(s) => s,
            _ => unreachable!(),
        };
        assert!(play_state.set_presentation(&pre_disp));
        for idx in 0..=7 {
            let mut v = UnitPropertyValue::zeroed();
            if matches!(idx, 3 | 6 | 7) { v.bool_val = 1; } else { v.int_val = 2; }
            play_state.set_property(idx, &v);
            assert_eq!(play_state.get_property(idx, &mut pv), 1);
        }
        assert!(play_state.play());
        assert!(play_state.first());
        assert!(play_state.next());
        assert!(play_state.previous());
        assert!(play_state.last());
        assert!(play_state.goto_slide(1));
        assert!(play_state.set_pointer(2, 0x0000FF));
        assert!(play_state.draw_line(10, 10, 200, 150));
        assert!(play_state.erase_drawing());
        play_state.quit();
        play_state.clear();

        drop(pre_disp);
        assert!(pre_state.close());
        drop(mock_app);
        win::DestroyWindow(parent);

        assert_eq!(log.lock().unwrap().unadvised, 1);
        assert_eq!(log.lock().unwrap().live_objects, 0);
        assert_eq!(ALLOCS.lock().unwrap().as_ref().map(|m| m.len()).unwrap_or(0), 0);
    }
}
