//! PowerPoint `EApplication` COM 事件接收器（15 个事件）。

use core::cell::Cell;
use core::ffi::c_void;
use core::ptr;
use core::sync::atomic::{AtomicU32, Ordering};

use edk::abi::{EventArgValueFlag, EventNotify2, SDT_BOOL, SDT_NULL};

use super::dispatch::ComDispatch;
use super::ffi::*;
use super::mdata::{alloc_event_com_object, free_event_com_object, EasyComObjData};
use super::ole::com_release;

pub struct PptEventTarget {
    pub form_id: u32,
    pub unit_id: u32,
    pub hwnd: edk::abi::Handle,
}

#[repr(C)]
struct PptEventSinkCom {
    vtbl: *const IDispatchVtbl,
    ref_count: AtomicU32,
    target: PptEventTarget,
    detached: Cell<bool>,
}

static PPT_EVENT_SINK_VTBL: IDispatchVtbl = IDispatchVtbl {
    base: IUnknownVtbl {
        QueryInterface: sink_qi,
        AddRef: sink_add_ref,
        Release: sink_release,
    },
    GetTypeInfoCount: sink_get_tic,
    GetTypeInfo: sink_get_ti,
    GetIDsOfNames: sink_get_ids,
    Invoke: sink_invoke,
};

unsafe extern "system" fn sink_qi(
    this: *mut c_void,
    riid: *const GUID,
    ppv: *mut *mut c_void,
) -> HRESULT {
    if ppv.is_null() {
        return E_POINTER;
    }
    if riid.is_null() {
        *ppv = ptr::null_mut();
        return E_INVALIDARG;
    }
    let iid = *riid;
    if iid == IID_IUNKNOWN || iid == IID_IDISPATCH || iid == IID_PPT_APP_EVENTS {
        *ppv = this;
        sink_add_ref(this);
        S_OK
    } else {
        *ppv = ptr::null_mut();
        E_NOINTERFACE
    }
}

unsafe extern "system" fn sink_add_ref(this: *mut c_void) -> u32 {
    let me = &*(this as *const PptEventSinkCom);
    me.ref_count.fetch_add(1, Ordering::Relaxed) + 1
}

unsafe extern "system" fn sink_release(this: *mut c_void) -> u32 {
    let me = &*(this as *const PptEventSinkCom);
    let prev = me.ref_count.fetch_sub(1, Ordering::AcqRel);
    if prev == 1 {
        drop(Box::from_raw(this as *mut PptEventSinkCom));
        0
    } else {
        prev - 1
    }
}

unsafe extern "system" fn sink_get_tic(_: *mut c_void, pct: *mut u32) -> HRESULT {
    if !pct.is_null() {
        *pct = 0;
    }
    S_OK
}
unsafe extern "system" fn sink_get_ti(
    _: *mut c_void,
    _: u32,
    _: LCID,
    _: *mut *mut c_void,
) -> HRESULT {
    E_NOTIMPL
}
unsafe extern "system" fn sink_get_ids(
    _: *mut c_void,
    _: *const GUID,
    _: *mut *mut u16,
    _: u32,
    _: LCID,
    _: *mut DISPID,
) -> HRESULT {
    E_NOTIMPL
}

unsafe fn unpack_disp_args<'a>(
    params: &'a DISPPARAMS,
    expected: usize,
) -> Option<Vec<&'a RawVariant>> {
    if (params.cArgs as usize) != expected {
        return None;
    }
    if expected == 0 {
        return Some(Vec::new());
    }
    if params.rgvarg.is_null() {
        return None;
    }
    let mut out: Vec<Option<&'a RawVariant>> = vec![None; expected];
    let c_named = params.cNamedArgs as usize;
    let c_args = params.cArgs as usize;
    for i in 0..c_named.min(c_args) {
        if !params.rgdispidNamedArgs.is_null() {
            let idx = *params.rgdispidNamedArgs.add(i) as usize;
            if idx < expected {
                out[idx] = Some(&*params.rgvarg.add(i));
            }
        }
    }
    for i in c_named..c_args {
        let logical = c_args - i - 1;
        if logical < expected {
            out[logical] = Some(&*params.rgvarg.add(i));
        }
    }
    out.into_iter().collect()
}

unsafe fn extract_disp_ptr(v: &RawVariant) -> *mut IDispatch {
    if (v.vt & VT_BYREF) != 0 {
        let base = v.vt & !VT_BYREF;
        if base == VT_DISPATCH && !v.data.byref_disp.is_null() {
            *v.data.byref_disp
        } else if base == VT_VARIANT && !v.data.byref_var.is_null() {
            extract_disp_ptr(&*v.data.byref_var)
        } else {
            ptr::null_mut()
        }
    } else if v.vt == VT_DISPATCH {
        v.data.disp_val
    } else {
        ptr::null_mut()
    }
}

unsafe fn extract_cancel_ptr(v: &RawVariant) -> *mut VARIANT_BOOL {
    if (v.vt & VT_BYREF) != 0 {
        let base = v.vt & !VT_BYREF;
        if base == VT_BOOL {
            return v.data.byref_bool;
        }
        if base == VT_VARIANT && !v.data.byref_var.is_null() {
            return extract_cancel_ptr(&*v.data.byref_var);
        }
    }
    ptr::null_mut()
}

unsafe fn dispatch_event_1_disp(target: &PptEventTarget, event_index: i32, disp: *mut IDispatch) {
    if disp.is_null() {
        return;
    }
    let mut obj = alloc_event_com_object(disp);
    if obj.is_null() {
        return;
    }
    let mut ev = EventNotify2::new(target.form_id, target.unit_id, event_index);
    ev.arg_count = 1;
    ev.args[0].state = EventArgValueFlag::IS_POINTER;
    ev.args[0].inf.dt_data_type = SDT_NULL;
    ev.args[0].inf.value.pp_compound_data = (&mut obj as *mut *mut EasyComObjData).cast();
    if target.hwnd.is_null() || edk::ui::win32::IsWindow(target.hwnd) != 0 {
        let _ = edk::host::fire_unit_event2(&mut ev);
    }
    free_event_com_object(obj);
}

unsafe fn dispatch_event_2_disp(
    target: &PptEventTarget,
    event_index: i32,
    disp1: *mut IDispatch,
    disp2: *mut IDispatch,
) {
    let mut obj1 = alloc_event_com_object(disp1);
    let mut obj2 = alloc_event_com_object(disp2);
    if obj1.is_null() || obj2.is_null() {
        free_event_com_object(obj1);
        free_event_com_object(obj2);
        return;
    }
    let mut ev = EventNotify2::new(target.form_id, target.unit_id, event_index);
    ev.arg_count = 2;
    ev.args[0].state = EventArgValueFlag::IS_POINTER;
    ev.args[0].inf.dt_data_type = SDT_NULL;
    ev.args[0].inf.value.pp_compound_data = (&mut obj1 as *mut *mut EasyComObjData).cast();
    ev.args[1].state = EventArgValueFlag::IS_POINTER;
    ev.args[1].inf.dt_data_type = SDT_NULL;
    ev.args[1].inf.value.pp_compound_data = (&mut obj2 as *mut *mut EasyComObjData).cast();
    if target.hwnd.is_null() || edk::ui::win32::IsWindow(target.hwnd) != 0 {
        let _ = edk::host::fire_unit_event2(&mut ev);
    }
    free_event_com_object(obj1);
    free_event_com_object(obj2);
}

unsafe fn dispatch_event_disp_cancel(
    target: &PptEventTarget,
    event_index: i32,
    disp: *mut IDispatch,
    cancel_ptr: *mut VARIANT_BOOL,
) {
    if disp.is_null() {
        return;
    }
    let mut obj = alloc_event_com_object(disp);
    if obj.is_null() {
        return;
    }
    let mut cancel_e: i32 = if !cancel_ptr.is_null() && *cancel_ptr != 0 {
        1
    } else {
        0
    };
    let mut ev = EventNotify2::new(target.form_id, target.unit_id, event_index);
    ev.arg_count = 2;
    ev.args[0].state = EventArgValueFlag::IS_POINTER;
    ev.args[0].inf.dt_data_type = SDT_NULL;
    ev.args[0].inf.value.pp_compound_data = (&mut obj as *mut *mut EasyComObjData).cast();

    ev.args[1].state = EventArgValueFlag::IS_POINTER;
    ev.args[1].inf.dt_data_type = SDT_BOOL;
    ev.args[1].inf.value.p_bool = &mut cancel_e;

    if target.hwnd.is_null() || edk::ui::win32::IsWindow(target.hwnd) != 0 {
        let _ = edk::host::fire_unit_event2(&mut ev);
    }
    if !cancel_ptr.is_null() {
        *cancel_ptr = if cancel_e != 0 { -1 } else { 0 };
    }
    free_event_com_object(obj);
}

unsafe extern "system" fn sink_invoke(
    this: *mut c_void,
    dispid: DISPID,
    _riid: *const GUID,
    _lcid: LCID,
    _flags: u16,
    params: *mut DISPPARAMS,
    _result: *mut RawVariant,
    _excep: *mut EXCEPINFO,
    _arg_err: *mut u32,
) -> HRESULT {
    let me = &*(this as *const PptEventSinkCom);
    if me.detached.get() || params.is_null() {
        return S_OK;
    }
    let params = &*params;
    match dispid {
        2001 => {
            // WindowSelectionChange(Sel) -> 事件 14
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 14, extract_disp_ptr(a[0]));
        }
        2002 => {
            // WindowBeforeRightClick(Sel, *Cancel) -> 事件 12
            let Some(a) = unpack_disp_args(params, 2) else {
                return E_INVALIDARG;
            };
            dispatch_event_disp_cancel(
                &me.target,
                12,
                extract_disp_ptr(a[0]),
                extract_cancel_ptr(a[1]),
            );
        }
        2003 => {
            // WindowBeforeDoubleClick(Sel, *Cancel) -> 事件 11
            let Some(a) = unpack_disp_args(params, 2) else {
                return E_INVALIDARG;
            };
            dispatch_event_disp_cancel(
                &me.target,
                11,
                extract_disp_ptr(a[0]),
                extract_cancel_ptr(a[1]),
            );
        }
        2004 => {
            // PresentationClose(Pres) -> 事件 1
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 1, extract_disp_ptr(a[0]));
        }
        2005 => {
            // PresentationSave(Pres) -> 事件 5
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 5, extract_disp_ptr(a[0]));
        }
        2006 => {
            // PresentationOpen(Pres) -> 事件 3
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 3, extract_disp_ptr(a[0]));
        }
        2007 => {
            // NewPresentation(Pres) -> 事件 0
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 0, extract_disp_ptr(a[0]));
        }
        2008 => {
            // PresentationNewSlide(Sld) -> 事件 2
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 2, extract_disp_ptr(a[0]));
        }
        2009 => {
            // WindowActivate(Pres, Wn) -> 事件 10
            let Some(a) = unpack_disp_args(params, 2) else {
                return E_INVALIDARG;
            };
            dispatch_event_2_disp(
                &me.target,
                10,
                extract_disp_ptr(a[0]),
                extract_disp_ptr(a[1]),
            );
        }
        2010 => {
            // WindowDeactivate(Pres, Wn) -> 事件 13（兼容 2 参标准与 1 参默认回退）
            if let Some(a) = unpack_disp_args(params, 2) {
                dispatch_event_2_disp(
                    &me.target,
                    13,
                    extract_disp_ptr(a[0]),
                    extract_disp_ptr(a[1]),
                );
            } else if let Some(a) = unpack_disp_args(params, 1) {
                dispatch_event_2_disp(&me.target, 13, extract_disp_ptr(a[0]), ptr::null_mut());
            } else {
                return E_INVALIDARG;
            }
        }
        2011 => {
            // SlideShowBegin(Wn) -> 事件 6
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 6, extract_disp_ptr(a[0]));
        }
        2012 => {
            // SlideShowNextBuild(Wn) -> 事件 8
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 8, extract_disp_ptr(a[0]));
        }
        2013 => {
            // SlideShowNextSlide(Wn) -> 事件 9
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 9, extract_disp_ptr(a[0]));
        }
        2014 => {
            // SlideShowEnd(Pres) -> 事件 7
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 7, extract_disp_ptr(a[0]));
        }
        2015 => {
            // PresentationPrint(Pres) -> 事件 4
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 4, extract_disp_ptr(a[0]));
        }
        _ => {}
    }
    S_OK
}

pub struct PptEventSubscription {
    sink: *mut PptEventSinkCom,
    cp: *mut IConnectionPoint,
    cookie: u32,
}

impl PptEventSubscription {
    pub fn attach(source: &ComDispatch, target: PptEventTarget) -> Option<Self> {
        unsafe {
            let mut cpc_raw: *mut c_void = ptr::null_mut();
            let hr = ((*(*source.as_raw()).vtbl).base.QueryInterface)(
                source.as_raw().cast(),
                &IID_ICONNECTIONPOINTCONTAINER,
                &mut cpc_raw,
            );
            if hr != S_OK || cpc_raw.is_null() {
                return None;
            }
            let cpc = cpc_raw as *mut IConnectionPointContainer;
            let mut cp: *mut IConnectionPoint = ptr::null_mut();
            let hr =
                ((*(*cpc).vtbl).FindConnectionPoint)(cpc.cast(), &IID_PPT_APP_EVENTS, &mut cp);
            com_release(cpc.cast());
            if hr != S_OK || cp.is_null() {
                return None;
            }
            let sink = Box::into_raw(Box::new(PptEventSinkCom {
                vtbl: &PPT_EVENT_SINK_VTBL,
                ref_count: AtomicU32::new(1),
                target,
                detached: Cell::new(false),
            }));
            let mut cookie: u32 = 0;
            let hr = ((*(*cp).vtbl).Advise)(cp.cast(), sink.cast(), &mut cookie);
            if hr != S_OK {
                com_release(cp.cast());
                sink_release(sink.cast());
                return None;
            }
            Some(Self { sink, cp, cookie })
        }
    }
}

impl Drop for PptEventSubscription {
    fn drop(&mut self) {
        unsafe {
            if !self.sink.is_null() {
                (*self.sink).detached.set(true);
            }
            if !self.cp.is_null() {
                let _ = ((*(*self.cp).vtbl).Unadvise)(self.cp.cast(), self.cookie);
                com_release(self.cp.cast());
                self.cp = ptr::null_mut();
            }
            if !self.sink.is_null() {
                sink_release(self.sink.cast());
                self.sink = ptr::null_mut();
            }
        }
    }
}
