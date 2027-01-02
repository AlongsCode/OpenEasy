// auto-split from wv_commands.inc v4.10
// ---- v4.9 extras: SharedBuffer / HostObject / SaveAsUI ----
struct HostDispatch : public IDispatch {
    LONG refs;
    WMap* map;
    HostDispatch(WMap* m) : refs(1), map(m) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDispatch)) { *ppv = static_cast<IDispatch*>(this); AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&refs);
        if (r <= 0) { if (map) { webMapFree(map); map = nullptr; } refs = 1; return 0; }
        return (ULONG)r;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* pct) override { if (!pct) return E_POINTER; *pct = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo** pp) override { if (pp) *pp = nullptr; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR* names, UINT cNames, LCID, DISPID* ids) override {
        if (cNames != 1 || !names || !names[0] || !ids) return E_INVALIDARG;
        char* k = wideDup(names[0]);
        if (!k) return E_OUTOFMEMORY;
        int found = -1;
        if (map) for (int i = 0; i < map->count; i++) if (strEq(map->items[i].key, k)) { found = i; break; }
        GlobalFree(k);
        if (found < 0) return DISP_E_UNKNOWNNAME;
        ids[0] = (DISPID)(found + 1);
        return S_OK;
    }
    static void bstrAssign(BSTR* dst, const char* s) {
        wchar_t* w = utf8Dup(s ? s : "");
        if (w) { *dst = SysAllocString(w); GlobalFree(w); }
        else *dst = SysAllocString(L"");
    }
    static void valueToVariant(const WValue* v, VARIANT* out);
    HRESULT STDMETHODCALLTYPE Invoke(DISPID dispid, REFIID, LCID, WORD flags, DISPPARAMS* params, VARIANT* result, EXCEPINFO*, UINT*) override {
        (void)flags; (void)params;
        if (!map || dispid <= 0 || dispid > map->count) return DISP_E_MEMBERNOTFOUND;
        if (result) { VariantInit(result); valueToVariant(&map->items[dispid - 1].value, result); }
        return S_OK;
    }
};
void HostDispatch::valueToVariant(const WValue* v, VARIANT* out) {
    if (!v || !out) return;
    if (v->type == WV_TEXT) { out->vt = VT_BSTR; bstrAssign(&out->bstrVal, v->text); }
    else if (v->type == WV_INT) { out->vt = VT_I4; out->lVal = v->i; }
    else if (v->type == WV_DOUBLE) { out->vt = VT_R8; out->dblVal = v->dbl; }
    else if (v->type == WV_BOOL) { out->vt = VT_BOOL; out->boolVal = v->b ? VARIANT_TRUE : VARIANT_FALSE; }
    else if (v->type == WV_MAP && v->map) {
        WMap* clone = webMapClone(v->map);
        if (clone) {
            HostDispatch* child = (HostDispatch*)GlobalAlloc(GPTR, (SIZE_T)sizeof(HostDispatch));
            if (child) { new (child) HostDispatch(clone); out->vt = VT_DISPATCH; out->pdispVal = static_cast<IDispatch*>(child); }
            else webMapFree(clone);
        }
    } else if (v->type == WV_LIST && v->list) {
        SB sb; sbInit(&sb); wwriteJsonValue(&sb, v);
        out->vt = VT_BSTR; bstrAssign(&out->bstrVal, sb.p ? sb.p : "[]"); sbFree(&sb);
    } else { out->vt = VT_NULL; }
}
struct HostEntry { char name[128]; HostDispatch* obj; };
static HostEntry* hostEntries(Unit* u, BOOL create) {
    if (!u) return nullptr;
    if (!u->hostObjs && create) u->hostObjs = GlobalAlloc(GPTR, (SIZE_T)sizeof(HostEntry) * 8);
    return (HostEntry*)u->hostObjs;
}
static void hostFreeUnit(Unit* u) {
    if (!u) return;
    HostEntry* hs = hostEntries(u, FALSE);
    if (!hs) return;
    for (int i = 0; i < 8; i++) {
        if (hs[i].obj) { hs[i].obj->Release(); hs[i].obj = nullptr; hs[i].name[0] = 0; }
    }
    GlobalFree(hs);
    u->hostObjs = nullptr;
}
extern "C" void __cdecl webview2_fnBrAddHostObject(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    HostEntry* hs = hostEntries(u, TRUE); if (!hs) { setRetBool(ret, FALSE); return; }
    const char* name = mArgText(argc, args, 0); const char* json = mArgText(argc, args, 1);
    if (!name || !name[0]) { setRetBool(ret, FALSE); return; }
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(json, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); setRetBool(ret, FALSE); return; }
    WMap* map = root.map; root.map = nullptr; root.type = WV_NULL;
    HostDispatch* obj = (HostDispatch*)GlobalAlloc(GPTR, (SIZE_T)sizeof(HostDispatch));
    if (!obj) { webMapFree(map); setRetBool(ret, FALSE); return; }
    new (obj) HostDispatch(map);
    for (int i = 0; i < 8; i++) {
        if (hs[i].obj && strEq(hs[i].name, name)) {
            hs[i].obj->Release(); hs[i].obj = nullptr; hs[i].name[0] = 0;
        }
    }
    wchar_t* wname = utf8Dup(name);
    VARIANT var; zeroBytes(&var, (unsigned)sizeof(var)); var.vt = VT_DISPATCH; var.pdispVal = static_cast<IDispatch*>(obj);
    HRESULT hr = E_FAIL;
    if (wname) { hr = u->wv->AddHostObjectToScript(wname, &var); GlobalFree(wname); }
    if (FAILED(hr)) { obj->Release(); setRetBool(ret, FALSE); return; }
    for (int i = 0; i < 8; i++) if (!hs[i].obj) {
        copyA(hs[i].name, name, sizeof(hs[i].name));
        hs[i].obj = obj;
        break;
    }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBrRemoveHostObject(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->wv) { setRetBool(ret, FALSE); return; }
    HostEntry* hs = hostEntries(u, FALSE); if (!hs) { setRetBool(ret, FALSE); return; }
    const char* name = mArgText(argc, args, 0); if (!name || !name[0]) { setRetBool(ret, FALSE); return; }
    wchar_t* wname = utf8Dup(name); BOOL ok = FALSE;
    if (wname) { ok = SUCCEEDED(u->wv->RemoveHostObjectFromScript(wname)); GlobalFree(wname); }
    for (int i = 0; i < 8; i++) if (hs[i].obj && strEq(hs[i].name, name)) {
        hs[i].obj->Release(); hs[i].obj = nullptr; hs[i].name[0] = 0;
    }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnBrPostSharedBuffer(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ICoreWebView2_17* w17 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_17), (void**)&w17)) && w17) {
        ICoreWebView2_2* w2 = nullptr; ICoreWebView2Environment* env = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_2), (void**)&w2)) && w2) { w2->get_Environment(&env); w2->Release(); }
        ICoreWebView2Environment12* e12 = nullptr;
        if (env && SUCCEEDED(env->QueryInterface(__uuidof(ICoreWebView2Environment12), (void**)&e12)) && e12) {
            const char* content = mArgText(argc, args, 0); int len = cLenA(content);
            ICoreWebView2SharedBuffer* sbuf = nullptr;
            if (SUCCEEDED(e12->CreateSharedBuffer((UINT64)(unsigned int)len, &sbuf)) && sbuf) {
                BYTE* data = nullptr;
                if (SUCCEEDED(sbuf->get_Buffer(&data)) && data && len > 0) copyBytes(data, content, (unsigned)len);
                wchar_t* add = nullptr;
                if (argc >= 3) { const char* a = mArgText(argc, args, 1); if (a && a[0]) add = utf8Dup(a); }
                ok = SUCCEEDED(w17->PostSharedBufferToScript(sbuf, COREWEBVIEW2_SHARED_BUFFER_ACCESS_READ_ONLY, add ? add : L"{}"));
                if (add) GlobalFree(add);
                sbuf->Release();
            }
            e12->Release();
        }
        if (env) env->Release();
        w17->Release();
    }
    setRetBool(ret, ok);
}
struct ShowSaveAsCompletedH : HandlerBase<ICoreWebView2ShowSaveAsUICompletedHandler> {
    WvCallContext* w;
    ShowSaveAsCompletedH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2ShowSaveAsUICompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, COREWEBVIEW2_SAVE_AS_UI_RESULT result) override {
        WvCallContext* c = w; if (!c) return S_OK; w = nullptr;
        c->hr = hr; c->ok = SUCCEEDED(hr); c->intVal = (int)result;
        wvCtxComplete(c); wvCtxRelease(c);
        return S_OK;
    }
};
extern "C" void __cdecl webview2_fnBrShowSaveAsUI(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ComRef<ICoreWebView2_25> w25; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_25), (void**)w25.addr())) && w25) {
        WvCallContext* c = wvCtxCreate();
        if (c) {
            wvCtxAddRef(c);
            ShowSaveAsCompletedH* h = wvHeapHandler<ShowSaveAsCompletedH>(c);
            HRESULT hr = h ? w25->ShowSaveAsUI(h) : E_OUTOFMEMORY;
            if (h) h->Release();
            if (FAILED(hr)) wvSetError(u, hr, "ShowSaveAsUI", "show failed");
            else if (wvCtxWait(c, 5000)) ok = c->ok;
            else wvSetError(u, WV_ERR_TIMEOUT, "ShowSaveAsUI", "wait timeout");
            wvCtxRelease(c);
        }
    }
    setRetBool(ret, ok);
}
static SaveAsObj* srFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getSaveAs((int)obj[0]) : nullptr; }
extern "C" void __cdecl webview2_fn_SaveAsRequestCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_SaveAsRequestDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_SaveAsRequestCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); }
}
extern "C" void __cdecl webview2_fnSrGetMimeType(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { SaveAsObj* o = srFromThis(argc, args); setRetText(ret, o ? o->mime : ""); }
extern "C" void __cdecl webview2_fnSrGetKind(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { SaveAsObj* o = srFromThis(argc, args); setRetInt(ret, o ? o->kind : 0); }
extern "C" void __cdecl webview2_fnSrGetPath(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { SaveAsObj* o = srFromThis(argc, args); setRetText(ret, o ? o->path : ""); }
extern "C" void __cdecl webview2_fnSrSetPath(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { SaveAsObj* o = srFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } copyA(o->path, mArgText(argc, args, 0), sizeof(o->path)); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnSrGetCancel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { SaveAsObj* o = srFromThis(argc, args); setRetBool(ret, o ? o->cancel : FALSE); }
extern "C" void __cdecl webview2_fnSrSetCancel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { SaveAsObj* o = srFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->cancel = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnSrGetSuppressDialog(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { SaveAsObj* o = srFromThis(argc, args); setRetBool(ret, o ? o->suppress : FALSE); }
extern "C" void __cdecl webview2_fnSrSetSuppressDialog(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { SaveAsObj* o = srFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->suppress = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnSrGetAllowReplace(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { SaveAsObj* o = srFromThis(argc, args); setRetBool(ret, o ? o->allowReplace : FALSE); }
extern "C" void __cdecl webview2_fnSrSetAllowReplace(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { SaveAsObj* o = srFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->allowReplace = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }

// ---- v4.10: unified last-error + thread task API ----
extern "C" void __cdecl webview2_fnErrGetLastCode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)argc; (void)args; setRetInt(ret, (int)wvGetLastErrorCode(nullptr)); }
extern "C" void __cdecl webview2_fnErrGetLastText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)argc; (void)args; char buf[320]; buf[0] = 0; wvGetLastErrorText(nullptr, buf, sizeof(buf)); setRetText(ret, buf); }
extern "C" void __cdecl webview2_fnBrGetLastErrorCode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = rawUnitFromThis(argc, args); setRetInt(ret, (int)wvGetLastErrorCode(u)); }
extern "C" void __cdecl webview2_fnBrGetLastErrorText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = rawUnitFromThis(argc, args); char buf[320]; buf[0] = 0; wvGetLastErrorText(u, buf, sizeof(buf)); setRetText(ret, buf); }
extern "C" void __cdecl webview2_fnBrClearLastError(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = rawUnitFromThis(argc, args); wvClearError(u); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBrTaskSubmit(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = rawUnitFromThis(argc, args);
    if (!u) { setRetInt(ret, 0); return; }
    setRetInt(ret, wvTaskSubmit(u, mArgText(argc, args, 0), mArgText(argc, args, 1), mArgText(argc, args, 2), mArgText(argc, args, 3), mArgText(argc, args, 4)));
}
extern "C" void __cdecl webview2_fnBrTaskWait(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    int timeout = mArgInt(argc, args, 1); if (timeout <= 0) timeout = 30000; if (timeout > 300000) timeout = 300000;
    setRetBool(ret, wvTaskWait(mArgInt(argc, args, 0), timeout));
}
extern "C" void __cdecl webview2_fnBrTaskGetResult(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { wvTaskSetResult(mArgInt(argc, args, 0), ret); }
extern "C" void __cdecl webview2_fnBrTaskGetStatus(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { setRetInt(ret, wvTaskGetStatus(mArgInt(argc, args, 0))); }
extern "C" void __cdecl webview2_fnBrTaskCancel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { setRetBool(ret, wvTaskCancel(mArgInt(argc, args, 0))); }
extern "C" void __cdecl webview2_fnBrTaskRelease(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { setRetBool(ret, wvTaskRelease(mArgInt(argc, args, 0))); }
extern "C" void __cdecl webview2_fnBrTaskQueueLength(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = rawUnitFromThis(argc, args); setRetInt(ret, wvTaskQueueLength(u)); }
extern "C" void __cdecl webview2_fnBrTaskExportTrace(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { wvTaskExportTrace(ret, mArgBool(argc, args, 0)); }
extern "C" void __cdecl webview2_fnBrTaskSetSnapshotDir(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = rawUnitFromThis(argc, args);
    if (!u) { setRetBool(ret, FALSE); return; }
    copyA(u->snapshotDir, mArgText(argc, args, 0), sizeof(u->snapshotDir));
    if (!u->snapshotDir[0]) u->snapshotLast[0] = 0;
    else {
        if (u->snapshotFlags < 0) u->snapshotFlags = 7;
        if (u->snapshotMaxBytes <= 0) u->snapshotMaxBytes = 512 * 1024;
    }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBrTaskSetSnapshotConfig(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = rawUnitFromThis(argc, args);
    if (!u) { setRetBool(ret, FALSE); return; }
    int flags = u->snapshotFlags < 0 ? 7 : u->snapshotFlags;
    if (argc > 1) { if (mArgBool(argc, args, 0)) flags |= 1; else flags &= ~1; }
    if (argc > 2) { if (mArgBool(argc, args, 1)) flags |= 2; else flags &= ~2; }
    if (argc > 3) { if (mArgBool(argc, args, 2)) flags |= 4; else flags &= ~4; }
    int maxBytes = u->snapshotMaxBytes > 0 ? u->snapshotMaxBytes : (512 * 1024);
    if (argc > 4) { int v = mArgInt(argc, args, 3); maxBytes = v > 0 ? v : (512 * 1024); }
    u->snapshotFlags = flags;
    u->snapshotMaxBytes = maxBytes;
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBrTaskGetSnapshot(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = rawUnitFromThis(argc, args); setRetText(ret, u ? u->snapshotLast : ""); }

// ---------------------------------------------------------------------------
// command table / lib_info / notify
// ---------------------------------------------------------------------------
#include "webview2_cmd_wrappers.inc"
#include "webview2_cmd_table.inc"
static_assert(WV_CMD_COUNT == kCmdFuncsCount, "schema command count must match kCmdFuncs");

extern "C" notify_ret_t __stdcall webview2_ProcessNotifyLib(NotifyLib nMsg, notify_param_t p1, notify_param_t p2) {
    (void)p2;
    switch ((int)nMsg) {
    case (int)NotifyLib::SysNotifyFunction:
        if (!p1) return nr_err;
        g_notifySys = reinterpret_cast<pfn_notify_sys_t>(p1);
        return nr_ok;
    case (int)NotifyLib::FreeLibData:
        wvShutdownAll();
        g_notifySys = nullptr;
        return nr_ok;
    case (int)NotifyLib::GetCmdFuncNames: return reinterpret_cast<notify_ret_t>(webview2_meta::kCmdSymbols);
    case (int)NotifyLib::GetNotifyLibFuncName: { static const char kName[] = "webview2_ProcessNotifyLib"; return reinterpret_cast<notify_ret_t>(kName); }
    case (int)NotifyLib::GetDependentLibs: {
        static const char kDeps[] = "user32.lib\0gdi32.lib\0ole32.lib\0oleaut32.lib\0shell32.lib\0shlwapi.lib\0advapi32.lib\0comdlg32.lib\0";
        return reinterpret_cast<notify_ret_t>(kDeps);
    }
    default: return nr_err;
    }
}

namespace {
#include "webview2_types_table.inc"
static_assert(WV_TYPE_COUNT == (int)(sizeof(kTypes) / sizeof(kTypes[0])), "schema type count must match kTypes");
const char kCategory[] = "";
const lib_info kLibInfo = {
    lib_format_ver, "7A3C5E1B2D4F4A6E9B8C0D1E2F3A4B5C",
    WV_VERSION_MAJOR, WV_VERSION_MINOR, WV_VERSION_BUILD,
    kOpenEasySystemMajorVer, kOpenEasySystemMinorVer,
    1, 0,
    WV_LIB_NAME, lang::utf8,
    WV_LIB_EXPLAIN,
    static_cast<LibState>(0x80000000u),
    "EasyMaxLibDemo", "", "", "", "", "", "", "",
    WV_TYPE_COUNT, kTypes,
    0, kCategory,
    (std::int32_t)(sizeof(webview2_meta::kCmds) / sizeof(cmd_info)), webview2_meta::kCmds,
    kCmdFuncs, nullptr, nullptr, webview2_ProcessNotifyLib,
    nullptr, nullptr,
    (std::int32_t)(sizeof(webview2_meta::kConsts) / sizeof(webview2_meta::kConsts[0])), webview2_meta::kConsts,
    nullptr,
};
}
extern "C" __declspec(dllexport) const lib_info* __stdcall GetNewInf(void) { return &kLibInfo; }

