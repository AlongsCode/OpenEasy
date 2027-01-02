// auto-split from wv_commands.inc v4.10
// ---------------------------------------------------------------------------
// Class constructors / destructors / copies
// ---------------------------------------------------------------------------
extern "C" void __cdecl webview2_fn_BrowserCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_BrowserDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; (void)argc; (void)args; }
extern "C" void __cdecl webview2_fn_BrowserCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* d = thisObj(argc, args); if (d && argc >= 2) { uintptr_t* s = (uintptr_t*)args[1].m_uintptr; if (s) d[0] = s[0]; } }
extern "C" void __cdecl webview2_fn_FrameCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_FrameDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_FrameCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); }
}
extern "C" void __cdecl webview2_fn_RequestCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_RequestDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_RequestCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); }
}
extern "C" void __cdecl webview2_fn_ResponseCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = (uintptr_t)createResponseObj(); }
extern "C" void __cdecl webview2_fn_ResponseDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_ResponseCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); }
}
extern "C" void __cdecl webview2_fn_FilterCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = (uintptr_t)createResponseObj(); }
extern "C" void __cdecl webview2_fn_FilterDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_FilterCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); }
}

// ---------------------------------------------------------------------------
// Browser class methods
// ---------------------------------------------------------------------------
extern "C" void __cdecl webview2_fnBrNavigate(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, wvNavigate(u, mArgText(argc, args, 0))); }
extern "C" void __cdecl webview2_fnBrLoadHtml(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, wvLoadHtml(u, mArgText(argc, args, 0))); }
extern "C" void __cdecl webview2_fnBrBack(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    BOOL can = FALSE; u->wv->get_CanGoBack(&can); if (can) u->wv->GoBack(); setRetBool(ret, can);
}
extern "C" void __cdecl webview2_fnBrForward(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    BOOL can = FALSE; u->wv->get_CanGoForward(&can); if (can) u->wv->GoForward(); setRetBool(ret, can);
}
extern "C" void __cdecl webview2_fnBrReload(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; } setRetBool(ret, SUCCEEDED(u->wv->Reload())); }
extern "C" void __cdecl webview2_fnBrReloadIgnore(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    Task* t = startCdpTask(u, "Page.reload", "{\"ignoreCache\":true}", FALSE, TRUE); setRetBool(ret, t != nullptr);
}
extern "C" void __cdecl webview2_fnBrStop(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; } u->wv->Stop(); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBrCanBack(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    BOOL b = FALSE; u->wv->get_CanGoBack(&b); setRetBool(ret, b);
}
extern "C" void __cdecl webview2_fnBrCanForward(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    BOOL b = FALSE; u->wv->get_CanGoForward(&b); setRetBool(ret, b);
}
extern "C" void __cdecl webview2_fnBrIsLoading(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); setRetBool(ret, u ? u->loading : FALSE); }
extern "C" void __cdecl webview2_fnBrGetUrl(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (u && u->ready && u->wv) { LPWSTR src = nullptr; if (SUCCEEDED(u->wv->get_Source(&src)) && src) { char* s = wideDup(src); if (s) { copyA(u->curUrl, s, 1024); GlobalFree(s); } CoTaskMemFree(src); } }
    setRetText(ret, u ? u->curUrl : "");
}
extern "C" void __cdecl webview2_fnBrGetTitle(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (u && u->ready && u->wv) { LPWSTR t = nullptr; if (SUCCEEDED(u->wv->get_DocumentTitle(&t)) && t) { char* s = wideDup(t); if (s) { copyA(u->curTitle, s, 512); GlobalFree(s); } CoTaskMemFree(t); } }
    setRetText(ret, u ? u->curTitle : "");
}
extern "C" void __cdecl webview2_fnBrGetHtml(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    Task* t = startExecuteScript(u, "document.documentElement ? document.documentElement.outerHTML : ''", FALSE, FALSE);
    if (!t) { setRetText(ret, ""); return; }
    pumpWait(t, 5000); setRetText(ret, (t->done && t->success && t->result) ? t->result : ""); taskFree(t);
}
extern "C" void __cdecl webview2_fnBrGetCookieManager(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)u);
}
extern "C" void __cdecl webview2_fnBrGetAutomation(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)u);
}
extern "C" void __cdecl webview2_fnBrGetConfig(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    int h = createBrowserConfigObj(u);
    BrowserConfigObj* c = getBrowserConfig(h);
    if (c && u) {
        c->cacheMode = u->cfgCacheMode;
        copyA(c->cacheDir, u->cfgCacheDir, sizeof(c->cacheDir));
        copyA(c->args, u->cfgArgs, sizeof(c->args));
        copyA(c->profileName, u->cfgProfileName, sizeof(c->profileName));
        copyA(c->userTag, u->userTag, sizeof(c->userTag));
        copyA(c->extraData, u->extraData, sizeof(c->extraData));
        c->disableCache = (u->cfgDisableCache || u->cfgCacheMode == 3) ? TRUE : FALSE;
        c->zoom = u->propInt[P_ZOOM];
        c->muted = u->propBool[P_MUTED];
        copyA(c->userAgent, u->userAgent, sizeof(c->userAgent));
        c->ctxMenu = u->propBool[P_CTXMENU];
        c->devtools = u->propBool[P_DEVTOOLS];
        c->zoomCtl = u->propBool[P_ZOOMCTL];
        c->statusBar = u->propBool[P_STATUSBAR];
        c->scriptDialogs = u->propBool[P_DIALOGS];
        copyA(c->newWinMode, u->propStr[P_NEWWIN], sizeof(c->newWinMode));
        copyA(c->downloadDir, u->propStr[P_DLDIR], sizeof(c->downloadDir));
        c->browserAccel = u->cfgBrowserAccel;
        c->passwordAutosave = u->cfgPasswordAutosave;
        c->autofill = u->cfgAutofill;
        c->pinchZoom = u->cfgPinchZoom;
        c->swipeNav = u->cfgSwipeNav;
        c->reputation = u->cfgReputation;
        c->nonClient = u->cfgNonClient;
        c->hiddenPdfToolbar = u->cfgHiddenPdfToolbar;
    }
    setRetClassVal(ret, (uintptr_t)h);
}
extern "C" void __cdecl webview2_fnBrApplyConfig(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    BrowserConfigObj* c = configFromArg(argc, args, 0);
    if (!u || !c) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, wvApplyConfigToUnit(u, c));
}
extern "C" void __cdecl webview2_fnBrGetAdvanced(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)createAdvancedObj(u));
}
extern "C" void __cdecl webview2_fnBrGetMainFormFill(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u || !u->used) { setRetClassVal(ret, 0); return; }
    int fh = wvMainFrameHandle(u);
    FrameObj* f = getFrame(fh);
    if (!f) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)createFormFillObj(f));
}
extern "C" void __cdecl webview2_fnBrGetDeveloperDOM(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)createDeveloperDomObj(u));
}
extern "C" void __cdecl webview2_fnBrSetZoom(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    int z = mArgInt(argc, args, 0); if (z < 25) z = 25; if (z > 500) z = 500;
    int old = u->propInt[P_ZOOM];
    u->propInt[P_ZOOM] = z; if (u->ready && u->ctrl) u->ctrl->put_ZoomFactor((double)z / 100.0);
    if (z != old) fireBrowserInt(u, EV_ZOOM_CHANGED, z);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBrGetZoom(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); int z = u ? u->propInt[P_ZOOM] : 100;
    if (u && u->ready && u->ctrl) { double f = 1.0; if (SUCCEEDED(u->ctrl->get_ZoomFactor(&f)) && f > 0) { z = (int)(f * 100.0 + 0.5); u->propInt[P_ZOOM] = z; } }
    setRetInt(ret, z);
}
extern "C" void __cdecl webview2_fnBrSetMuted(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    BOOL m = mArgBool(argc, args, 0); u->propBool[P_MUTED] = m;
    if (u->ready && u->wv) { ICoreWebView2_8* w8 = nullptr; if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_8), (void**)&w8)) && w8) { w8->put_IsMuted(m); w8->Release(); } }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBrGetMuted(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); BOOL m = u ? u->propBool[P_MUTED] : FALSE;
    if (u && u->ready && u->wv) { ICoreWebView2_8* w8 = nullptr; if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_8), (void**)&w8)) && w8) { BOOL cur = FALSE; if (SUCCEEDED(w8->get_IsMuted(&cur))) { m = cur; u->propBool[P_MUTED] = cur; } w8->Release(); } }
    setRetBool(ret, m);
}
extern "C" void __cdecl webview2_fnBrSetUA(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    copyA(u->userAgent, mArgText(argc, args, 0), 512);
    if (u->ready && u->wv) { ICoreWebView2Settings* st = nullptr; if (SUCCEEDED(u->wv->get_Settings(&st)) && st) { ICoreWebView2Settings2* s2 = nullptr; if (SUCCEEDED(st->QueryInterface(__uuidof(ICoreWebView2Settings2), (void**)&s2)) && s2) { wchar_t* w = utf8Dup(u->userAgent); if (w) { s2->put_UserAgent(w); GlobalFree(w); } s2->Release(); } st->Release(); } }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBrGetUA(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    if (u->ready && u->wv) {
        ICoreWebView2Settings* st = nullptr;
        if (SUCCEEDED(u->wv->get_Settings(&st)) && st) {
            ICoreWebView2Settings2* s2 = nullptr;
            if (SUCCEEDED(st->QueryInterface(__uuidof(ICoreWebView2Settings2), (void**)&s2)) && s2) {
                LPWSTR ua = nullptr;
                if (SUCCEEDED(s2->get_UserAgent(&ua)) && ua) {
                    char* s = wideDup(ua);
                    if (s) { copyA(u->userAgent, s, 512); GlobalFree(s); }
                    CoTaskMemFree(ua);
                }
                s2->Release();
            }
            st->Release();
        }
    }
    setRetText(ret, u->userAgent);
}
extern "C" void __cdecl webview2_fnBrOpenDevTools(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; } setRetBool(ret, SUCCEEDED(u->wv->OpenDevToolsWindow())); }
extern "C" void __cdecl webview2_fnBrPrint(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ICoreWebView2_16* w16 = nullptr; if (FAILED(u->wv->QueryInterface(__uuidof(ICoreWebView2_16), (void**)&w16)) || !w16) { setRetBool(ret, FALSE); return; }
    HRESULT hr = w16->ShowPrintUI(COREWEBVIEW2_PRINT_DIALOG_KIND_BROWSER); w16->Release(); setRetBool(ret, SUCCEEDED(hr));
}
extern "C" void __cdecl webview2_fnBrPrintPdf(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, startPdfTask(u, mArgText(argc, args, 0))); }
extern "C" void __cdecl webview2_fnBrCapture(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, startCaptureTask(u, mArgText(argc, args, 0))); }

extern "C" void __cdecl webview2_fnScrExec(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetInt(ret, 0); return; } Task* t = startExecuteScript(u, mArgText(argc, args, 0), TRUE, FALSE); setRetInt(ret, t ? t->id : 0); }
extern "C" void __cdecl webview2_fnScrExecWait(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    int timeout = mArgInt(argc, args, 1); if (timeout < 50) timeout = 50; if (timeout > 60000) timeout = 60000;
    Task* t = startExecuteScript(u, mArgText(argc, args, 0), FALSE, FALSE);
    if (!t) { setRetText(ret, ""); return; }
    pumpWait(t, timeout); setRetText(ret, (t->done && t->success && t->result) ? t->result : ""); taskFree(t);
}
extern "C" void __cdecl webview2_fnScrInject(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetText(ret, ""); return; }
    wchar_t* ws = utf8Dup(mArgText(argc, args, 0)); if (!ws) { setRetText(ret, ""); return; }
    WvCallContext* c = wvCtxCreate();
    if (!c) { GlobalFree(ws); setRetText(ret, ""); return; }
    wvCtxAddRef(c);
    AddScriptHandler* h = wvHeapHandler<AddScriptHandler>(c);
    HRESULT hr = h ? u->wv->AddScriptToExecuteOnDocumentCreated(ws, h) : E_OUTOFMEMORY;
    if (h) h->Release();
    GlobalFree(ws);
    if (FAILED(hr)) {
        wvCtxRelease(c); wvCtxRelease(c);
        wvSetError(u, hr, "AddScriptToExecuteOnDocumentCreated", "inject script failed");
        setRetText(ret, ""); return;
    }
    BOOL done = wvCtxWait(c, 3000);
    if (!done) wvSetError(u, WV_ERR_TIMEOUT, "AddScriptToExecuteOnDocumentCreated", "wait script id timeout");
    setRetText(ret, (done && c->success && c->text) ? c->text : "");
    wvCtxRelease(c);
}
extern "C" void __cdecl webview2_fnScrRemoveInject(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    wchar_t* ws = utf8Dup(mArgText(argc, args, 0)); if (!ws) { setRetBool(ret, FALSE); return; }
    HRESULT hr = u->wv->RemoveScriptToExecuteOnDocumentCreated(ws); GlobalFree(ws); setRetBool(ret, SUCCEEDED(hr));
}
extern "C" void __cdecl webview2_fnScrPostText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb); sbCh(&sb, '"'); sbJsonEsc(&sb, mArgText(argc, args, 0)); sbCh(&sb, '"');
    wchar_t* w = utf8Dup(sb.p ? sb.p : "\"\""); sbFree(&sb); if (!w) { setRetBool(ret, FALSE); return; }
    HRESULT hr = u->wv->PostWebMessageAsJson(w); GlobalFree(w); setRetBool(ret, SUCCEEDED(hr));
}
extern "C" void __cdecl webview2_fnScrPostJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    wchar_t* w = utf8Dup(mArgText(argc, args, 0)); if (!w) { setRetBool(ret, FALSE); return; }
    HRESULT hr = u->wv->PostWebMessageAsJson(w); GlobalFree(w); setRetBool(ret, SUCCEEDED(hr));
}
static BOOL cookieGetJsonSync(Unit* u, const char* url, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!u) return FALSE;
    ICoreWebView2CookieManager* cm = getCookieManager(u);
    if (!cm) return FALSE;
    wchar_t* wurl = utf8Dup(url ? url : "");
    Task* t = wurl ? taskAlloc(u, TK_COOKIES, FALSE, FALSE) : nullptr;
    if (!t) { if (wurl) GlobalFree(wurl); cm->Release(); return FALSE; }
    CookiesDoneHandler* h = wvHeapHandler<CookiesDoneHandler>(t);
    HRESULT hr = (wurl && h) ? cm->GetCookies(wurl, h) : E_FAIL;
    if (h) h->Release();
    GlobalFree(wurl); cm->Release();
    if (FAILED(hr)) { taskFree(t); return FALSE; }
    pumpWait(t, 3000);
    BOOL ok = t->done && t->result;
    if (ok && out && cap > 0) copyA(out, t->result, cap);
    taskFree(t);
    return ok;
}
extern "C" void __cdecl webview2_fnCmGetCookies(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    char* cookies = wvOutBuf(32768);
    if (!cookies) { setRetText(ret, "[]"); return; }
    BOOL ok = cookieGetJsonSync(u, mArgText(argc, args, 0), cookies, 32768);
    if (!ok) copyA(cookies, "[]", 32768);
    wvRetOwnedText(ret, cookies);
}
extern "C" void __cdecl webview2_fnCmSetCookie(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    ICoreWebView2CookieManager* cm = getCookieManager(u); if (!cm) { setRetBool(ret, FALSE); return; }
    char host[256], path[512]; parseUrlParts(mArgText(argc, args, 0), host, sizeof(host), path, sizeof(path));
    wchar_t* wn = utf8Dup(mArgText(argc, args, 1)); wchar_t* wv = utf8Dup(mArgText(argc, args, 2));
    wchar_t* wh = utf8Dup(host); wchar_t* wp = utf8Dup(path);
    ICoreWebView2Cookie* cookie = nullptr;
    HRESULT hr = (wn && wv && wh && wp) ? cm->CreateCookie(wn, wv, wh, wp, &cookie) : E_FAIL;
    if (SUCCEEDED(hr) && cookie) { hr = cm->AddOrUpdateCookie(cookie); cookie->Release(); }
    if (wn) GlobalFree(wn); if (wv) GlobalFree(wv); if (wh) GlobalFree(wh); if (wp) GlobalFree(wp);
    cm->Release(); setRetBool(ret, SUCCEEDED(hr));
}
extern "C" void __cdecl webview2_fnCmDeleteCookie(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    ICoreWebView2CookieManager* cm = getCookieManager(u); if (!cm) { setRetBool(ret, FALSE); return; }
    wchar_t* wn = utf8Dup(mArgText(argc, args, 1)); wchar_t* wurl = utf8Dup(mArgText(argc, args, 0));
    HRESULT hr = (wn && wurl) ? cm->DeleteCookies(wn, wurl) : E_FAIL;
    if (wn) GlobalFree(wn); if (wurl) GlobalFree(wurl); cm->Release(); setRetBool(ret, SUCCEEDED(hr));
}
extern "C" void __cdecl webview2_fnCmClearCookies(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    ICoreWebView2CookieManager* cm = getCookieManager(u); if (!cm) { setRetBool(ret, FALSE); return; }
    HRESULT hr = cm->DeleteAllCookies(); cm->Release(); setRetBool(ret, SUCCEEDED(hr));
}
extern "C" void __cdecl webview2_fnCmGetCookieValue(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    char* cookies = wvOutBuf(32768); char val[2048]; val[0] = 0;
    if (u && cookies && cookieGetJsonSync(u, mArgText(argc, args, 0), cookies, 32768)) {
        const char* name = mArgText(argc, args, 1);
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (wParseJsonText(cookies, &root) && root.type == WV_LIST && root.list) {
            for (int i = 0; i < root.list->count; i++) {
                WValue* item = &root.list->items[i];
                if (item->type != WV_MAP || !item->map) continue;
                const char* nm = nullptr; const char* vv = nullptr;
                for (int k = 0; k < item->map->count; k++) {
                    WKV* kv = &item->map->items[k];
                    if (strEq(kv->key, "name") && kv->value.type == WV_TEXT) nm = kv->value.text;
                    else if (strEq(kv->key, "value")) {
                        if (kv->value.type == WV_TEXT) vv = kv->value.text;
                        else if (kv->value.type == WV_INT) { wsprintfA(val, "%d", kv->value.i); vv = val; }
                    }
                }
                if (nm && vv && strEq(nm, name)) { copyA(val, vv, sizeof(val)); break; }
            }
        }
        wvalFree(&root);
    }
    setRetText(ret, val);
    if (cookies) GlobalFree(cookies);
}
static void cookieMapText(WMap* m, const char* key, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    WValue* v = wvCdpGet(m, key);
    if (!v) return;
    if (v->type == WV_TEXT) copyA(out, v->text ? v->text : "", cap);
    else if (v->type == WV_INT) { char b[32]; wsprintfA(b, "%d", v->i); copyA(out, b, cap); }
    else if (v->type == WV_DOUBLE) { SB tb; sbInit(&tb); wwriteJsonDouble(&tb, v->dbl); copyA(out, tb.p ? tb.p : "0", cap); sbFree(&tb); }
}
static int cookieMapInt(WMap* m, const char* key, int defVal) {
    WValue* v = wvCdpGet(m, key);
    if (!v) return defVal;
    if (v->type == WV_INT) return v->i;
    if (v->type == WV_DOUBLE) return (int)v->dbl;
    if (v->type == WV_BOOL) return v->b ? 1 : 0;
    if (v->type == WV_TEXT && v->text) { int n = 0; const char* q = v->text; while (*q >= '0' && *q <= '9') { n = n * 10 + (*q - '0'); q++; } return n; }
    return defVal;
}
static BOOL cookieMapBool(WMap* m, const char* key, BOOL defVal) {
    WValue* v = wvCdpGet(m, key);
    if (!v) return defVal;
    if (v->type == WV_BOOL) return v->b;
    if (v->type == WV_INT) return v->i != 0;
    if (v->type == WV_TEXT && v->text) return strEqI(v->text, "true") || strEq(v->text, "1");
    return defVal;
}
static int cookieSameSiteFromText(const char* s) {
    if (!s || !s[0]) return 0;
    if (strEqI(s, "lax") || strEqI(s, "1")) return 1;
    if (strEqI(s, "strict") || strEqI(s, "2")) return 2;
    return 0;
}
static void cookieNormalizeCdpResult(const char* raw, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!raw || !out || cap <= 0) return;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(raw, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); copyA(out, "[]", cap); return; }
    WValue* arr = wvCdpGet(root.map, "cookies");
    SB sb; sbInit(&sb); sbCh(&sb, '[');
    BOOL first = TRUE;
    if (arr && arr->type == WV_LIST && arr->list) {
        for (int i = 0; i < arr->list->count; i++) {
            WValue* item = &arr->list->items[i];
            if (item->type != WV_MAP || !item->map) continue;
            WMap* m = item->map;
            char nb[256], vb[1024], db[256], pb[256], ssb[32], eb[64];
            cookieMapText(m, "name", nb, sizeof(nb));
            cookieMapText(m, "value", vb, sizeof(vb));
            cookieMapText(m, "domain", db, sizeof(db));
            cookieMapText(m, "path", pb, sizeof(pb));
            cookieMapText(m, "sameSite", ssb, sizeof(ssb));
            cookieMapText(m, "expires", eb, sizeof(eb));
            BOOL secure = cookieMapBool(m, "secure", FALSE);
            BOOL http = cookieMapBool(m, "httpOnly", FALSE);
            BOOL session = cookieMapBool(m, "session", FALSE);
            if (!session && eb[0] == '-') session = TRUE;
            int same = cookieSameSiteFromText(ssb);
            if (same == 0 && ssb[0] >= '0' && ssb[0] <= '9') same = cookieMapInt(m, "sameSite", 0);
            if (!first) sbCh(&sb, ','); first = FALSE;
            sbApp(&sb, "{\"name\":\""); sbJsonEsc(&sb, nb);
            sbApp(&sb, "\",\"value\":\""); sbJsonEsc(&sb, vb);
            sbApp(&sb, "\",\"domain\":\""); sbJsonEsc(&sb, db);
            sbApp(&sb, "\",\"path\":\""); sbJsonEsc(&sb, pb);
            sbApp(&sb, "\",\"secure\":"); sbApp(&sb, secure ? "true" : "false");
            sbApp(&sb, ",\"httpOnly\":"); sbApp(&sb, http ? "true" : "false");
            sbApp(&sb, ",\"isSession\":"); sbApp(&sb, session ? "true" : "false");
            sbApp(&sb, ",\"session\":"); sbApp(&sb, session ? "true" : "false");
            sbApp(&sb, ",\"expires\":"); sbApp(&sb, eb[0] ? eb : "-1");
            sbApp(&sb, ",\"sameSite\":"); sbInt(&sb, same); sbCh(&sb, '}');
        }
    }
    sbCh(&sb, ']');
    copyA(out, sb.p ? sb.p : "[]", cap);
    sbFree(&sb); wvalFree(&root);
}
static BOOL cookieGetAllJsonSync(Unit* u, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!u || !u->ready || !u->wv) return FALSE;
    BOOL ok = FALSE;
    char* raw = advCdpCallDyn(u, "Network.getAllCookies", "{}", 5000, &ok);
    if (!ok || !raw) { if (raw) GlobalFree(raw); raw = advCdpCallDyn(u, "Storage.getCookies", "{}", 5000, &ok); }
    if (!ok || !raw) { if (raw) GlobalFree(raw); copyA(out, "[]", cap); return FALSE; }
    cookieNormalizeCdpResult(raw, out, cap);
    GlobalFree(raw);
    return TRUE;
}
extern "C" void __cdecl webview2_fnCmGetAllCookiesJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    char* out = wvOutBuf(65536);
    if (!out) { setRetText(ret, "[]"); return; }
    if (!cookieGetAllJsonSync(u, out, 65536)) copyA(out, "[]", 65536);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnCmSetCookieJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(mArgText(argc, args, 0), &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); setRetBool(ret, FALSE); return; }
    WMap* m = root.map;
    char name[256], value[1024], url[512], domain[256], path[256], ssb[32];
    cookieMapText(m, "name", name, sizeof(name));
    cookieMapText(m, "value", value, sizeof(value));
    cookieMapText(m, "url", url, sizeof(url));
    cookieMapText(m, "domain", domain, sizeof(domain));
    cookieMapText(m, "path", path, sizeof(path));
    cookieMapText(m, "sameSite", ssb, sizeof(ssb));
    if (!name[0]) { wvalFree(&root); setRetBool(ret, FALSE); return; }
    if ((!domain[0] || !path[0]) && url[0]) {
        char h[256], p[512]; parseUrlParts(url, h, sizeof(h), p, sizeof(p));
        if (!domain[0]) copyA(domain, h, sizeof(domain));
        if (!path[0]) copyA(path, p, sizeof(path));
    }
    if (!path[0]) copyA(path, "/", sizeof(path));
    ICoreWebView2CookieManager* cm = getCookieManager(u);
    if (!cm || !domain[0]) { if (cm) cm->Release(); wvalFree(&root); setRetBool(ret, FALSE); return; }
    wchar_t* wn = utf8Dup(name); wchar_t* wv = utf8Dup(value);
    wchar_t* wd = utf8Dup(domain); wchar_t* wp = utf8Dup(path);
    ICoreWebView2Cookie* cookie = nullptr;
    HRESULT hr = (wn && wv && wd && wp) ? cm->CreateCookie(wn, wv, wd, wp, &cookie) : E_FAIL;
    if (SUCCEEDED(hr) && cookie) {
        cookie->put_IsSecure(cookieMapBool(m, "secure", FALSE));
        cookie->put_IsHttpOnly(cookieMapBool(m, "httpOnly", FALSE));
        int same = cookieSameSiteFromText(ssb);
        if (same == 0 && ssb[0] >= '0' && ssb[0] <= '9') same = cookieMapInt(m, "sameSite", 0);
        cookie->put_SameSite((COREWEBVIEW2_COOKIE_SAME_SITE_KIND)same);
        BOOL sess = cookieMapBool(m, "isSession", cookieMapBool(m, "session", FALSE));
        double exp = -1.0;
        WValue* ev = wvCdpGet(m, "expires");
        if (ev && ev->type == WV_DOUBLE) exp = ev->dbl;
        else if (ev && ev->type == WV_INT) exp = (double)ev->i;
        else if (ev && ev->type == WV_TEXT && ev->text) { double d = 0; const char* q = ev->text; while (*q == ' ') q++; BOOL neg = FALSE; if (*q == '-') { neg = TRUE; q++; } while (*q >= '0' && *q <= '9') { d = d * 10 + (*q - '0'); q++; } if (neg) d = -d; exp = d; }
        if (sess) exp = -1.0;
        cookie->put_Expires(exp);
        hr = cm->AddOrUpdateCookie(cookie);
        cookie->Release();
    }
    if (wn) GlobalFree(wn); if (wv) GlobalFree(wv); if (wd) GlobalFree(wd); if (wp) GlobalFree(wp);
    cm->Release(); wvalFree(&root);
    setRetBool(ret, SUCCEEDED(hr));
}
extern "C" void __cdecl webview2_fnBrSetUserTag(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } copyA(u->userTag, mArgText(argc, args, 0), sizeof(u->userTag)); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBrGetUserTag(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); setRetText(ret, u ? u->userTag : ""); }
extern "C" void __cdecl webview2_fnBrSetExtraData(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } copyA(u->extraData, mArgText(argc, args, 0), sizeof(u->extraData)); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBrGetExtraData(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); setRetText(ret, u ? u->extraData : ""); }
extern "C" void __cdecl webview2_fnBrGetBrowserId(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); setRetInt(ret, u ? u->browserUid : 0); }
extern "C" void __cdecl webview2_fnBrGetWindowHandle(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); char b[32]; b[0] = 0;
    if (u) wsprintfA(b, "0x%I64X", (unsigned long long)(uintptr_t)u->hwnd);
    setRetText(ret, b);
}
extern "C" void __cdecl webview2_fnBrFindByUserTag(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* caller = unitFromThis(argc, args); const char* tag = mArgText(argc, args, 0);
    Unit* found = nullptr;
    if (caller && tag && tag[0]) {
        for (int i = 0; i < g_units.cap(); i++) {
            Unit* c = g_units.at(i);
            if (c && c->used && strEq(c->userTag, tag)) { found = c; break; }
        }
    }
    setRetClassVal(ret, (uintptr_t)found);
}
extern "C" void __cdecl webview2_fnBrFindById(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* caller = unitFromThis(argc, args); int id = mArgInt(argc, args, 0);
    Unit* found = nullptr;
    if (caller && id > 0) {
        for (int i = 0; i < g_units.cap(); i++) {
            Unit* c = g_units.at(i);
            if (c && c->used && c->browserUid == id) { found = c; break; }
        }
    }
    setRetClassVal(ret, (uintptr_t)found);
}
extern "C" void __cdecl webview2_fnBrGetBrowserListJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* caller = unitFromThis(argc, args);
    if (!caller) { setRetText(ret, "[]"); return; }
    SB out; sbInit(&out); sbCh(&out, '[');
    BOOL first = TRUE;
    for (int i = 0; i < g_units.cap(); i++) {
        Unit* c = g_units.at(i);
        if (!c || !c->used) continue;
        if (!first) sbCh(&out, ','); first = FALSE;
        char hb[32]; wsprintfA(hb, "0x%I64X", (unsigned long long)(uintptr_t)c->hwnd);
        sbApp(&out, "{\"id\":"); sbInt(&out, c->browserUid);
        sbApp(&out, ",\"slot\":"); sbInt(&out, c->slot);
        sbApp(&out, ",\"userTag\":\""); sbJsonEsc(&out, c->userTag); sbCh(&out, '"');
        sbApp(&out, ",\"windowHandle\":\""); sbApp(&out, hb); sbCh(&out, '"');
        sbApp(&out, ",\"ready\":"); sbApp(&out, c->ready ? "true" : "false");
        sbApp(&out, ",\"profileName\":\""); sbJsonEsc(&out, c->cfgProfileName); sbCh(&out, '"');
        sbApp(&out, ",\"url\":\""); sbJsonEsc(&out, c->curUrl); sbCh(&out, '"');
        sbApp(&out, ",\"title\":\""); sbJsonEsc(&out, c->curTitle); sbCh(&out, '"'); sbCh(&out, '}');
    }
    sbCh(&out, ']');
    setRetText(ret, out.p ? out.p : "[]");
    sbFree(&out);
}
extern "C" void __cdecl webview2_fnCacheClear(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    Task* t = startCdpTask(u, "Network.clearBrowserCache", "{}", FALSE, FALSE);
    if (!t) { setRetBool(ret, FALSE); return; }
    pumpWait(t, 3000); BOOL ok = t->done && t->success; taskFree(t); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnCdpExec(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetInt(ret, 0); return; }
    Task* t = startCdpTask(u, mArgText(argc, args, 0), mArgText(argc, args, 1), TRUE, FALSE); setRetInt(ret, t ? t->id : 0);
}
extern "C" void __cdecl webview2_fnResAddRule(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, resourceAddRule(u, mArgText(argc, args, 0), mArgText(argc, args, 1))); }
extern "C" void __cdecl webview2_fnResClearRules(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, resourceClearRules(u)); }
extern "C" void __cdecl webview2_fnEvMask(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, eventSetMaskByName(u, mArgText(argc, args, 0), TRUE)); }
extern "C" void __cdecl webview2_fnEvUnmask(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, eventSetMaskByName(u, mArgText(argc, args, 0), FALSE)); }
extern "C" void __cdecl webview2_fnEvIsMasked(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); BOOL masked = FALSE; if (!u || !eventIsMaskedByName(u, mArgText(argc, args, 0), &masked)) { setRetBool(ret, FALSE); return; } setRetBool(ret, masked); }
extern "C" void __cdecl webview2_fnEvMaskGroup(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, eventSetMaskByGroup(u, mArgText(argc, args, 0), TRUE)); }
extern "C" void __cdecl webview2_fnEvUnmaskGroup(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, eventSetMaskByGroup(u, mArgText(argc, args, 0), FALSE)); }
extern "C" void __cdecl webview2_fnEvIsMaskedGroup(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); BOOL masked = FALSE; if (!u || !eventIsMaskedByGroup(u, mArgText(argc, args, 0), &masked)) { setRetBool(ret, FALSE); return; } setRetBool(ret, masked); }
extern "C" void __cdecl webview2_fnCdpSubscribe(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, cdpSubscribe(u, mArgText(argc, args, 0), FALSE)); }
extern "C" void __cdecl webview2_fnCdpUnsubscribe(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, cdpUnsubscribe(u, mArgText(argc, args, 0))); }

