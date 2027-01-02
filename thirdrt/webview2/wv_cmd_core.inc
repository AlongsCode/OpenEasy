// auto-split from wv_commands.inc v4.10
// wv_commands.inc - EPL ABI exports (v3 class-object API) + lib_info
static void setRetText(mdata_inf* r, const char* s) { if (!r) return; r->m_dtDataType = sdt_text; r->m_pText = sysAllocText(s ? s : ""); }
static void setRetBool(mdata_inf* r, BOOL b) { if (!r) return; r->m_dtDataType = sdt_bool; r->m_bool = b ? TRUE : FALSE; }
static void setRetInt(mdata_inf* r, int v) { if (!r) return; r->m_dtDataType = sdt_int; r->m_int = v; }
static void setRetDouble(mdata_inf* r, double v) { if (!r) return; r->m_dtDataType = sdt_double; r->m_double = v; }
static char* wvOutBuf(int cap) { char* p = (char*)GlobalAlloc(GPTR, (SIZE_T)cap); if (p) p[0] = 0; return p; }
static void wvRetOwnedText(mdata_inf* r, char* buf) { setRetText(r, buf ? buf : ""); if (buf) GlobalFree(buf); }

static uintptr_t* thisObjRaw(std::int32_t argc, mdata_inf* args) {
    if (!args || argc < 1) return nullptr;
    return (uintptr_t*)args[0].m_uintptr;
}
static uintptr_t* thisObj(std::int32_t argc, mdata_inf* args) {
    if (!wvIsOwnerThread()) {
        wvSetError(nullptr, WV_ERR_WRONG_THREAD, "Browser API", "direct call from non-owner thread; use TaskSubmit");
        return nullptr;
    }
    return thisObjRaw(argc, args);
}
static Unit* wvCmdUnitFromArgs(std::int32_t argc, mdata_inf* args) {
    if (!args || argc < 1) return nullptr;
    uintptr_t* obj = (uintptr_t*)args[0].m_uintptr;
    if (!obj) return nullptr;
    Unit* cand = (Unit*)obj[0];
    for (int i = 0; i < g_units.cap(); i++) { Unit* c = g_units.at(i); if (c && c->used && c == cand) return cand; }
    return nullptr;
}
static Unit* rawUnitFromThis(std::int32_t argc, mdata_inf* args) {
    uintptr_t* obj = thisObjRaw(argc, args);
    if (!obj) return nullptr;
    Unit* cand = (Unit*)obj[0];
    if (!cand) return nullptr;
    for (int i = 0; i < g_units.cap(); i++) { Unit* c = g_units.at(i); if (c && c->used && c == cand) return cand; }
    return nullptr;
}
static Unit* unitFromThis(std::int32_t argc, mdata_inf* args) {
    if (!wvIsOwnerThread()) {
        Unit* u0 = rawUnitFromThis(argc, args);
        wvSetError(u0, WV_ERR_WRONG_THREAD, "Browser API", "direct call from non-owner thread; use TaskSubmit");
        return nullptr;
    }
    return rawUnitFromThis(argc, args);
}
static RequestObj* requestFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getRequest((int)obj[0]) : nullptr; }
static ResponseObj* responseFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getResponse((int)obj[0]) : nullptr; }
static FrameObj* frameFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getFrame((int)obj[0]) : nullptr; }
static DownloadObj* downloadFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getDownload((int)obj[0]) : nullptr; }
static ScriptDialogObj* dialogFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getScriptDialog((int)obj[0]) : nullptr; }
static PermissionObj* permissionFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getPermission((int)obj[0]) : nullptr; }
static AuthObj* authFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getAuth((int)obj[0]) : nullptr; }
static CertObj* certFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getCert((int)obj[0]) : nullptr; }
static NewWindowObj* newWindowFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getNewWindow((int)obj[0]) : nullptr; }
static MenuRequestObj* menuFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getMenuRequest((int)obj[0]) : nullptr; }
static ClientCertObj* clientCertFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getClientCert((int)obj[0]) : nullptr; }
static BrowserConfigObj* configFromThis(std::int32_t argc, mdata_inf* args) { uintptr_t* obj = thisObj(argc, args); return obj ? getBrowserConfig((int)obj[0]) : nullptr; }
static BrowserConfigObj* configFromArg(std::int32_t argc, mdata_inf* args, int i) {
    int k = 1 + i;
    if (!args || k >= argc) return nullptr;
    uintptr_t* obj = (uintptr_t*)args[k].m_uintptr;
    return obj ? getBrowserConfig((int)obj[0]) : nullptr;
}
static AdvancedObj* advObjFromThis(std::int32_t argc, mdata_inf* args) {
    uintptr_t* obj = thisObj(argc, args);
    return obj ? getAdvancedObj((int)obj[0]) : nullptr;
}
static Unit* advUnitFromThis(std::int32_t argc, mdata_inf* args) {
    AdvancedObj* o = advObjFromThis(argc, args);
    if (!o || !o->valid || !o->unit) return nullptr;
    return advUnitAlive(o->unit) ? o->unit : nullptr;
}
static void i64ToText(long long v, char* out, int cap) {
    if (!out || cap <= 0) return;
    out[0] = 0;
    wsprintfA(out, "%I64d", v);
}
static void* allocReturnMem(unsigned size) {
    void* p = nullptr;
    if (g_notifySys) p = (void*)g_notifySys(NotifySys::NrsMalloc, (notify_param_t)size, 0);
    else p = GlobalAlloc(GPTR, (SIZE_T)size);
    return p;
}
static void setRetClassVal(mdata_inf* ret, uintptr_t val) {
    if (!ret) return;
    uintptr_t* obj = (uintptr_t*)allocReturnMem((unsigned)sizeof(uintptr_t));
    if (obj) obj[0] = val;
    ret->m_uintptr = (uintptr_t)obj;
    ret->m_dtDataType = sdt_int_ptr;
}

static const char* mArgText(std::int32_t argc, mdata_inf* args, int i) { int k = 1 + i; if (!args || k >= argc) return ""; return args[k].m_pText ? args[k].m_pText : ""; }
static int mArgInt(std::int32_t argc, mdata_inf* args, int i) { int k = 1 + i; if (!args || k >= argc) return 0; return args[k].m_int; }
static BOOL mArgBool(std::int32_t argc, mdata_inf* args, int i) { int k = 1 + i; if (!args || k >= argc) return FALSE; return args[k].m_bool ? TRUE : FALSE; }
static double mArgDouble(std::int32_t argc, mdata_inf* args, int i) { int k = 1 + i; if (!args || k >= argc) return 0.0; return args[k].m_double; }
static const char* gArgText(std::int32_t argc, mdata_inf* args, int i) { if (!args || i >= argc) return ""; return args[i].m_pText ? args[i].m_pText : ""; }
static void copyWBounded(wchar_t* d, const wchar_t* s, int cap) { if (cap <= 0) return; int i = 0; if (s) for (; s[i] && i < cap - 1; i++) d[i] = s[i]; d[i] = 0; }
static BOOL pumpUntilFlag(BOOL* flag, int timeoutMs) {
    if (!wvIsOwnerThread()) { wvSetError(nullptr, WV_ERR_WRONG_THREAD, "pumpUntilFlag", "must pump on owner thread"); return FALSE; }
    if (g_ownerPumpDepth > 16) { wvSetError(nullptr, WV_ERR_BUSY, "pumpUntilFlag", "nested wait limit"); return FALSE; }
    g_ownerPumpDepth++;
    DWORD start = GetTickCount();
    BOOL ok = TRUE;
    while (flag && !*flag) {
        DWORD elapsed = (DWORD)(GetTickCount() - start);
        if (timeoutMs >= 0 && elapsed >= (DWORD)timeoutMs) { ok = FALSE; break; }
        DWORD slice = 20;
        if (timeoutMs >= 0) { DWORD rem = (DWORD)timeoutMs - elapsed; if (rem < slice) slice = rem; if (slice == 0) slice = 1; }
        DWORD r = wvWaitPump(nullptr, slice);
        if (r == WAIT_FAILED) { ok = FALSE; break; }
    }
    if (!flag || !*flag) ok = FALSE;
    g_ownerPumpDepth--;
    return ok;
}
static BOOL parseUrlParts(const char* url, char* host, int hostCap, char* path, int pathCap) {
    if (host && hostCap > 0) host[0] = 0;
    if (path && pathCap > 0) copyA(path, "/", pathCap);
    if (!url) return FALSE;
    const char* sep = nullptr;
    for (const char* q = url; q[0] && q[1] && q[2]; q++) if (q[0] == ':' && q[1] == '/' && q[2] == '/') { sep = q + 3; break; }
    if (!sep) return FALSE;
    const char* h = sep; const char* he = h;
    while (*he && *he != '/' && *he != '?' && *he != '#' && *he != ':') he++;
    int hl = (int)(he - h); if (hl >= hostCap) hl = hostCap - 1;
    for (int i = 0; i < hl; i++) host[i] = h[i];
    host[hl] = 0;
    if (*he == ':') { he++; while (*he >= '0' && *he <= '9') he++; }
    if (*he == '/' && path && pathCap > 0) {
        const char* pe = he; while (*pe && *pe != '?' && *pe != '#') pe++;
        int pl = (int)(pe - he); if (pl >= pathCap) pl = pathCap - 1;
        for (int i = 0; i < pl; i++) path[i] = he[i];
        path[pl] = 0;
    }
    return host[0] != 0;
}

struct AddScriptHandler : HandlerBase<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler> {
    WvCallContext* w;
    AddScriptHandler(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR id) override {
        if (!w) return S_OK;
        WvCallContext* c = w; w = nullptr;
        c->hr = hr; c->success = SUCCEEDED(hr);
        if (id) { char* u8 = wideDup(id); if (u8) { wvCtxSetText(c, u8); GlobalFree(u8); } }
        wvCtxComplete(c); wvCtxRelease(c);
        return S_OK;
    }
};

struct FrameScriptHandler : HandlerBase<ICoreWebView2ExecuteScriptCompletedHandler> {
    WvCallContext* w;
    FrameScriptHandler(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2ExecuteScriptCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR json) override {
        if (!w) return S_OK;
        WvCallContext* c = w; w = nullptr;
        SB sb; sbInit(&sb); jsonResultToUtf8(json, &sb);
        wvCtxSetText(c, sb.p ? sb.p : "");
        sbFree(&sb);
        c->hr = hr; c->ok = SUCCEEDED(hr);
        wvCtxComplete(c); wvCtxRelease(c);
        return S_OK;
    }
};
static BOOL frameExecScriptSync(FrameObj* f, const char* script, int timeoutMs, char* out, int outCap) {
    if (out && outCap > 0) out[0] = 0;
    if (!f || !script) return FALSE;
    if (f->isMain && f->u) {
        Task* t = startExecuteScript(f->u, script, FALSE, FALSE);
        if (!t) return FALSE;
        pumpWait(t, timeoutMs);
        BOOL ok = t->done && t->success;
        if (out && outCap > 0 && t->result) copyA(out, t->result, outCap);
        taskFree(t);
        return ok;
    }
    if (!f->frame) return FALSE;
    ICoreWebView2Frame2* f2 = nullptr;
    if (FAILED(f->frame->QueryInterface(__uuidof(ICoreWebView2Frame2), (void**)&f2)) || !f2) return FALSE;
    wchar_t* ws = utf8Dup(script);
    if (!ws) { f2->Release(); return FALSE; }
    WvCallContext* c = wvCtxCreate();
    if (!c) { GlobalFree(ws); f2->Release(); return FALSE; }
    wvCtxAddRef(c);
    FrameScriptHandler* h = wvHeapHandler<FrameScriptHandler>(c);
    HRESULT hr = h ? f2->ExecuteScript(ws, h) : E_OUTOFMEMORY;
    if (h) h->Release();
    GlobalFree(ws); f2->Release();
    if (FAILED(hr)) {
        wvCtxRelease(c); // handler ref never consumed
        wvSetError(f->u, hr, "Frame.ExecuteScript", "ExecuteScript failed");
        wvCtxRelease(c);
        return FALSE;
    }
    BOOL done = wvCtxWait(c, timeoutMs);
    if (!done) wvSetError(f->u, WV_ERR_TIMEOUT, "Frame.ExecuteScript", "wait script result timeout");
    BOOL ok = done && c->ok;
    if (ok && out && outCap > 0 && c->text) copyA(out, c->text, outCap);
    wvCtxRelease(c);
    return ok;
}

// ---------------------------------------------------------------------------
// Environment module (global)
// ---------------------------------------------------------------------------
extern "C" void __cdecl webview2_fnEnvVersion(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)argc; (void)args; setRetText(ret, WV_VERSION_STRING); }
extern "C" void __cdecl webview2_fnEnvInit(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    if (!wvIsOwnerThread()) { wvSetError(nullptr, WV_ERR_WRONG_THREAD, "EnvInit", "must be called on owner UI thread"); setRetBool(ret, FALSE); return; }
    copyA(g_customDataDir, gArgText(argc, args, 0), 1024);
    copyA(g_customArgs, gArgText(argc, args, 1), 1024);
    if (!g_envReady && !g_envStarting) wvEnsureEnv();
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnEnvShutdown(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; (void)argc; (void)args; if (!wvIsOwnerThread()) { wvSetError(nullptr, WV_ERR_WRONG_THREAD, "EnvShutdown", "must be called on owner UI thread"); return; } wvShutdownAll(); }
extern "C" void __cdecl webview2_fnEnvRuntimeVersion(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)argc; (void)args; loadWebView2Loader();
    if (g_pfnGetVer) { LPWSTR ver = nullptr; if (SUCCEEDED(g_pfnGetVer(nullptr, &ver)) && ver) { char* s = wideDup(ver); setRetText(ret, s ? s : ""); if (s) GlobalFree(s); CoTaskMemFree(ver); return; } }
    setRetText(ret, "");
}
extern "C" void __cdecl webview2_fnEnvCacheDir(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)argc; (void)args; if (!g_userDataDir[0]) computeUserDataDir();
    char buf[MAX_PATH * 2]; w2u(g_userDataDir, buf, sizeof(buf)); setRetText(ret, buf);
}

