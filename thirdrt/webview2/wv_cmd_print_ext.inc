// auto-split from wv_commands.inc v4.10
// ---------------------------------------------------------------------------
// v4.9: PrintSettings / permission list / extensions / process info
// ---------------------------------------------------------------------------
static PrintSettingsObj* psFromThis(std::int32_t argc, mdata_inf* args) {
    uintptr_t* obj = thisObj(argc, args);
    return obj ? getPrintSettingsObj((int)obj[0]) : nullptr;
}
static ICoreWebView2PrintSettings* psFromArg(std::int32_t argc, mdata_inf* args, int i) {
    int k = 1 + i;
    if (!args || k >= argc) return nullptr;
    uintptr_t* obj = (uintptr_t*)args[k].m_uintptr;
    if (!obj || !obj[0]) return nullptr;
    PrintSettingsObj* ps = getPrintSettingsObj((int)obj[0]);
    return ps ? ps->settings : nullptr;
}
static ICoreWebView2PrintSettings2* psGet2(PrintSettingsObj* o) {
    if (!o || !o->settings) return nullptr;
    ICoreWebView2PrintSettings2* s2 = nullptr;
    if (SUCCEEDED(o->settings->QueryInterface(__uuidof(ICoreWebView2PrintSettings2), (void**)&s2)) && s2) return s2;
    return nullptr;
}
static ICoreWebView2Environment* brGetEnv(Unit* u) {
    if (!u || !u->ready || !u->wv) return nullptr;
    ICoreWebView2_2* w2 = nullptr; ICoreWebView2Environment* env = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_2), (void**)&w2)) && w2) { w2->get_Environment(&env); w2->Release(); }
    return env;
}
extern "C" void __cdecl webview2_fnBrCreatePrintSettings(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    ComRef<ICoreWebView2Environment> env; env.attach(brGetEnv(u));
    if (!env) { setRetClassVal(ret, 0); return; }
    ComRef<ICoreWebView2Environment6> e6; ICoreWebView2PrintSettings* ps = nullptr;
    if (SUCCEEDED(env->QueryInterface(__uuidof(ICoreWebView2Environment6), (void**)e6.addr())) && e6) {
        if (FAILED(e6->CreatePrintSettings(&ps))) ps = nullptr;
    }
    if (!ps) { setRetClassVal(ret, 0); return; }
    int h = createPrintSettingsObj(ps);
    if (!h) { ps->Release(); setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)h);
}
struct PrintPdfH : HandlerBase<ICoreWebView2PrintToPdfCompletedHandler> {
    WvCallContext* w;
    PrintPdfH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2PrintToPdfCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, BOOL isSuccessful) override {
        WvCallContext* c = w; if (!c) return S_OK; w = nullptr;
        c->hr = hr; c->ok = SUCCEEDED(hr); c->success = isSuccessful;
        wvCtxComplete(c); wvCtxRelease(c);
        return S_OK;
    }
};
extern "C" void __cdecl webview2_fnBrPrintPdfWithSettings(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ComRef<ICoreWebView2_7> w7; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_7), (void**)w7.addr())) && w7) {
        wchar_t* path = utf8Dup(mArgText(argc, args, 0));
        ICoreWebView2PrintSettings* ps = psFromArg(argc, args, 1);
        WvCallContext* c = wvCtxCreate();
        if (c) {
            wvCtxAddRef(c);
            PrintPdfH* h = wvHeapHandler<PrintPdfH>(c);
            HRESULT hr = (path && h) ? w7->PrintToPdf(path, ps, h) : E_FAIL;
            if (h) h->Release();
            if (FAILED(hr)) { wvCtxRelease(c); wvSetError(u, hr, "PrintToPdf", "PrintToPdf failed"); }
            else if (wvCtxWait(c, 15000)) ok = c->ok && c->success;
            else wvSetError(u, WV_ERR_TIMEOUT, "PrintToPdf", "wait PrintToPdf timeout");
            wvCtxRelease(c);
        }
        if (path) GlobalFree(path);
    }
    setRetBool(ret, ok);
}
struct PrintStreamH : HandlerBase<ICoreWebView2PrintToPdfStreamCompletedHandler> {
    WvCallContext* w;
    PrintStreamH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2PrintToPdfStreamCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, IStream* result) override {
        WvCallContext* c = w; if (!c) return S_OK; w = nullptr;
        c->hr = hr; c->ok = SUCCEEDED(hr);
        if (result) { result->AddRef(); wvCtxTakeCom(c, (void*)result); }
        wvCtxComplete(c); wvCtxRelease(c);
        return S_OK;
    }
};
extern "C" void __cdecl webview2_fnBrPrintPdfStream(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ComRef<ICoreWebView2_16> w16; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_16), (void**)w16.addr())) && w16) {
        ICoreWebView2PrintSettings* ps = psFromArg(argc, args, 1);
        WvCallContext* c = wvCtxCreate();
        if (c) {
            wvCtxAddRef(c);
            PrintStreamH* h = wvHeapHandler<PrintStreamH>(c);
            HRESULT hr = h ? w16->PrintToPdfStream(ps, h) : E_OUTOFMEMORY;
            if (h) h->Release();
            BOOL done = SUCCEEDED(hr) ? wvCtxWait(c, 15000) : FALSE;
            if (FAILED(hr)) wvSetError(u, hr, "PrintToPdfStream", "PrintToPdfStream failed");
            else if (!done) wvSetError(u, WV_ERR_TIMEOUT, "PrintToPdfStream", "wait PrintToPdfStream timeout");
            if (done && c->ok && c->obj) {
                wchar_t* path = utf8Dup(mArgText(argc, args, 0));
                if (path) {
                    HANDLE hf = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                    if (hf != INVALID_HANDLE_VALUE) {
                        IStream* st = (IStream*)c->obj;
                        LARGE_INTEGER zero; zero.QuadPart = 0; st->Seek(zero, STREAM_SEEK_SET, nullptr);
                        char* chunk = (char*)GlobalAlloc(GPTR, 65536); BOOL any = FALSE;
                        if (chunk) {
                            while (TRUE) { ULONG n = 0; if (FAILED(st->Read(chunk, 65536, &n)) || n == 0) break; DWORD wr = 0; WriteFile(hf, chunk, n, &wr, nullptr); any = TRUE; }
                            GlobalFree(chunk);
                        }
                        CloseHandle(hf); ok = any;
                    }
                    GlobalFree(path);
                }
            } else if (done) wvSetError(u, WV_ERR_FAILED, "PrintToPdfStream", "stream result empty");
            wvCtxRelease(c);
        }
    }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnBrShowPrintUI(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ComRef<ICoreWebView2_16> w16; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_16), (void**)w16.addr())) && w16) { ok = SUCCEEDED(w16->ShowPrintUI((COREWEBVIEW2_PRINT_DIALOG_KIND)mArgInt(argc, args, 0))); }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fn_PrintSettingsCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_PrintSettingsDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_PrintSettingsCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); }
}
extern "C" void __cdecl webview2_fnPsIsEmpty(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, (!o || !o->settings) ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnPsClear(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; }
    if (o->settings) { o->settings->Release(); o->settings = nullptr; }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnPsGetOrientation(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); COREWEBVIEW2_PRINT_ORIENTATION v = COREWEBVIEW2_PRINT_ORIENTATION_PORTRAIT;
    if (o && o->settings) o->settings->get_Orientation(&v); setRetInt(ret, (int)v);
}
extern "C" void __cdecl webview2_fnPsSetOrientation(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, o && o->settings && SUCCEEDED(o->settings->put_Orientation((COREWEBVIEW2_PRINT_ORIENTATION)mArgInt(argc, args, 0))));
}
extern "C" void __cdecl webview2_fnPsGetScaleFactor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); double v = 1.0; if (o && o->settings) o->settings->get_ScaleFactor(&v); setRetDouble(ret, v);
}
extern "C" void __cdecl webview2_fnPsSetScaleFactor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, o && o->settings && SUCCEEDED(o->settings->put_ScaleFactor(mArgDouble(argc, args, 0))));
}
extern "C" void __cdecl webview2_fnPsGetPageWidth(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); double v = 0.0; if (o && o->settings) o->settings->get_PageWidth(&v); setRetDouble(ret, v);
}
extern "C" void __cdecl webview2_fnPsSetPageWidth(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, o && o->settings && SUCCEEDED(o->settings->put_PageWidth(mArgDouble(argc, args, 0))));
}
extern "C" void __cdecl webview2_fnPsGetPageHeight(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); double v = 0.0; if (o && o->settings) o->settings->get_PageHeight(&v); setRetDouble(ret, v);
}
extern "C" void __cdecl webview2_fnPsSetPageHeight(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, o && o->settings && SUCCEEDED(o->settings->put_PageHeight(mArgDouble(argc, args, 0))));
}
extern "C" void __cdecl webview2_fnPsGetMarginTop(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); double v = 0.0; if (o && o->settings) o->settings->get_MarginTop(&v); setRetDouble(ret, v);
}
extern "C" void __cdecl webview2_fnPsSetMarginTop(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, o && o->settings && SUCCEEDED(o->settings->put_MarginTop(mArgDouble(argc, args, 0))));
}
extern "C" void __cdecl webview2_fnPsGetMarginBottom(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); double v = 0.0; if (o && o->settings) o->settings->get_MarginBottom(&v); setRetDouble(ret, v);
}
extern "C" void __cdecl webview2_fnPsSetMarginBottom(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, o && o->settings && SUCCEEDED(o->settings->put_MarginBottom(mArgDouble(argc, args, 0))));
}
extern "C" void __cdecl webview2_fnPsGetMarginLeft(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); double v = 0.0; if (o && o->settings) o->settings->get_MarginLeft(&v); setRetDouble(ret, v);
}
extern "C" void __cdecl webview2_fnPsSetMarginLeft(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, o && o->settings && SUCCEEDED(o->settings->put_MarginLeft(mArgDouble(argc, args, 0))));
}
extern "C" void __cdecl webview2_fnPsGetMarginRight(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); double v = 0.0; if (o && o->settings) o->settings->get_MarginRight(&v); setRetDouble(ret, v);
}
extern "C" void __cdecl webview2_fnPsSetMarginRight(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, o && o->settings && SUCCEEDED(o->settings->put_MarginRight(mArgDouble(argc, args, 0))));
}
extern "C" void __cdecl webview2_fnPsGetBackgrounds(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); BOOL v = FALSE; if (o && o->settings) o->settings->get_ShouldPrintBackgrounds(&v); setRetBool(ret, v);
}
extern "C" void __cdecl webview2_fnPsSetBackgrounds(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, o && o->settings && SUCCEEDED(o->settings->put_ShouldPrintBackgrounds(mArgBool(argc, args, 0))));
}
extern "C" void __cdecl webview2_fnPsGetSelectionOnly(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); BOOL v = FALSE; if (o && o->settings) o->settings->get_ShouldPrintSelectionOnly(&v); setRetBool(ret, v);
}
extern "C" void __cdecl webview2_fnPsSetSelectionOnly(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, o && o->settings && SUCCEEDED(o->settings->put_ShouldPrintSelectionOnly(mArgBool(argc, args, 0))));
}
extern "C" void __cdecl webview2_fnPsGetHeaderFooter(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); BOOL v = FALSE; if (o && o->settings) o->settings->get_ShouldPrintHeaderAndFooter(&v); setRetBool(ret, v);
}
extern "C" void __cdecl webview2_fnPsSetHeaderFooter(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); setRetBool(ret, o && o->settings && SUCCEEDED(o->settings->put_ShouldPrintHeaderAndFooter(mArgBool(argc, args, 0))));
}
static void psGetWideText(mdata_inf* ret, PrintSettingsObj* o, int which) {
    LPWSTR w = nullptr;
    if (o && o->settings) { if (which == 0) o->settings->get_HeaderTitle(&w); else o->settings->get_FooterUri(&w); }
    upRetWideFree(w, ret);
}
static BOOL psSetWideText(PrintSettingsObj* o, int which, const char* txt) {
    if (!o || !o->settings) return FALSE;
    wchar_t* w = utf8Dup(txt ? txt : ""); if (!w) return FALSE;
    HRESULT hr = (which == 0) ? o->settings->put_HeaderTitle(w) : o->settings->put_FooterUri(w);
    GlobalFree(w); return SUCCEEDED(hr);
}
extern "C" void __cdecl webview2_fnPsGetHeaderTitle(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { psGetWideText(ret, psFromThis(argc, args), 0); }
extern "C" void __cdecl webview2_fnPsSetHeaderTitle(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { setRetBool(ret, psSetWideText(psFromThis(argc, args), 0, mArgText(argc, args, 0))); }
extern "C" void __cdecl webview2_fnPsGetFooterUri(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { psGetWideText(ret, psFromThis(argc, args), 1); }
extern "C" void __cdecl webview2_fnPsSetFooterUri(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { setRetBool(ret, psSetWideText(psFromThis(argc, args), 1, mArgText(argc, args, 0))); }
extern "C" void __cdecl webview2_fnPsGetPageRanges(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); LPWSTR w = nullptr;
    if (s2) { s2->get_PageRanges(&w); s2->Release(); } upRetWideFree(w, ret);
}
extern "C" void __cdecl webview2_fnPsSetPageRanges(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); BOOL ok = FALSE;
    if (s2) { wchar_t* w = utf8Dup(mArgText(argc, args, 0)); if (w) { ok = SUCCEEDED(s2->put_PageRanges(w)); GlobalFree(w); } s2->Release(); }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnPsGetPagesPerSide(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); INT32 v = 1; if (s2) { s2->get_PagesPerSide(&v); s2->Release(); } setRetInt(ret, (int)v);
}
extern "C" void __cdecl webview2_fnPsSetPagesPerSide(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); BOOL ok = FALSE; if (s2) { ok = SUCCEEDED(s2->put_PagesPerSide(mArgInt(argc, args, 0))); s2->Release(); } setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnPsGetCopies(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); INT32 v = 1; if (s2) { s2->get_Copies(&v); s2->Release(); } setRetInt(ret, (int)v);
}
extern "C" void __cdecl webview2_fnPsSetCopies(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); BOOL ok = FALSE; if (s2) { ok = SUCCEEDED(s2->put_Copies(mArgInt(argc, args, 0))); s2->Release(); } setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnPsGetCollation(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); COREWEBVIEW2_PRINT_COLLATION v = COREWEBVIEW2_PRINT_COLLATION_DEFAULT; if (s2) { s2->get_Collation(&v); s2->Release(); } setRetInt(ret, (int)v);
}
extern "C" void __cdecl webview2_fnPsSetCollation(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); BOOL ok = FALSE; if (s2) { ok = SUCCEEDED(s2->put_Collation((COREWEBVIEW2_PRINT_COLLATION)mArgInt(argc, args, 0))); s2->Release(); } setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnPsGetColorMode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); COREWEBVIEW2_PRINT_COLOR_MODE v = COREWEBVIEW2_PRINT_COLOR_MODE_DEFAULT; if (s2) { s2->get_ColorMode(&v); s2->Release(); } setRetInt(ret, (int)v);
}
extern "C" void __cdecl webview2_fnPsSetColorMode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); BOOL ok = FALSE; if (s2) { ok = SUCCEEDED(s2->put_ColorMode((COREWEBVIEW2_PRINT_COLOR_MODE)mArgInt(argc, args, 0))); s2->Release(); } setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnPsGetDuplex(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); COREWEBVIEW2_PRINT_DUPLEX v = COREWEBVIEW2_PRINT_DUPLEX_DEFAULT; if (s2) { s2->get_Duplex(&v); s2->Release(); } setRetInt(ret, (int)v);
}
extern "C" void __cdecl webview2_fnPsSetDuplex(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); BOOL ok = FALSE; if (s2) { ok = SUCCEEDED(s2->put_Duplex((COREWEBVIEW2_PRINT_DUPLEX)mArgInt(argc, args, 0))); s2->Release(); } setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnPsGetMediaSize(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); COREWEBVIEW2_PRINT_MEDIA_SIZE v = COREWEBVIEW2_PRINT_MEDIA_SIZE_DEFAULT; if (s2) { s2->get_MediaSize(&v); s2->Release(); } setRetInt(ret, (int)v);
}
extern "C" void __cdecl webview2_fnPsSetMediaSize(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); BOOL ok = FALSE; if (s2) { ok = SUCCEEDED(s2->put_MediaSize((COREWEBVIEW2_PRINT_MEDIA_SIZE)mArgInt(argc, args, 0))); s2->Release(); } setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnPsGetPrinterName(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); LPWSTR w = nullptr; if (s2) { s2->get_PrinterName(&w); s2->Release(); } upRetWideFree(w, ret);
}
extern "C" void __cdecl webview2_fnPsSetPrinterName(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    PrintSettingsObj* o = psFromThis(argc, args); ICoreWebView2PrintSettings2* s2 = psGet2(o); BOOL ok = FALSE;
    if (s2) { wchar_t* w = utf8Dup(mArgText(argc, args, 0)); if (w) { ok = SUCCEEDED(s2->put_PrinterName(w)); GlobalFree(w); } s2->Release(); }
    setRetBool(ret, ok);
}
// ---- permission list JSON ----
struct PermListH : HandlerBase<ICoreWebView2GetNonDefaultPermissionSettingsCompletedHandler> {
    WvCallContext* w;
    PermListH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2GetNonDefaultPermissionSettingsCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2PermissionSettingCollectionView* result) override {
        WvCallContext* c = w; if (!c) return S_OK; w = nullptr;
        c->hr = hr; c->ok = SUCCEEDED(hr);
        if (result) { result->AddRef(); wvCtxTakeCom(c, (void*)result); }
        wvCtxComplete(c); wvCtxRelease(c);
        return S_OK;
    }
};
extern "C" void __cdecl webview2_fnUpGetPermissionSettingsJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ComRef<ICoreWebView2Profile> p; p.attach(upGetProfile(u)); if (!p) { setRetText(ret, "[]"); return; }
    ComRef<ICoreWebView2Profile4> p4; SB out; sbInit(&out); sbCh(&out, '[');
    if (SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile4), (void**)p4.addr())) && p4) {
        WvCallContext* c = wvCtxCreate();
        if (c) {
            wvCtxAddRef(c);
            PermListH* h = wvHeapHandler<PermListH>(c);
            HRESULT hr = h ? p4->GetNonDefaultPermissionSettings(h) : E_OUTOFMEMORY;
            if (h) h->Release();
            BOOL done = SUCCEEDED(hr) ? wvCtxWait(c, 8000) : FALSE;
            if (FAILED(hr)) wvSetError(u, hr, "GetNonDefaultPermissionSettings", "query failed");
            else if (!done) wvSetError(u, WV_ERR_TIMEOUT, "GetNonDefaultPermissionSettings", "wait timeout");
            if (done && c->obj) {
                ICoreWebView2PermissionSettingCollectionView* view = (ICoreWebView2PermissionSettingCollectionView*)c->obj;
                UINT32 cnt = 0; view->get_Count(&cnt);
                for (UINT32 i = 0; i < cnt; i++) {
                    ComRef<ICoreWebView2PermissionSetting> ps;
                    if (FAILED(view->GetValueAtIndex(i, ps.addr())) || !ps) continue;
                    COREWEBVIEW2_PERMISSION_KIND kind = COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION;
                    COREWEBVIEW2_PERMISSION_STATE st = COREWEBVIEW2_PERMISSION_STATE_DEFAULT;
                    LPWSTR origin = nullptr;
                    ps->get_PermissionKind(&kind); ps->get_PermissionState(&st); ps->get_PermissionOrigin(&origin);
                    char* org = origin ? wideDup(origin) : nullptr;
                    if (origin) CoTaskMemFree(origin);
                    if (i) sbCh(&out, ',');
                    sbApp(&out, "{\"kind\":"); sbInt(&out, (int)kind);
                    sbApp(&out, ",\"origin\":"); sbCh(&out, '"'); sbJsonEsc(&out, org ? org : ""); sbCh(&out, '"');
                    sbApp(&out, ",\"state\":"); sbInt(&out, (int)st); sbCh(&out, '}');
                    if (org) GlobalFree(org);
                }
            }
            wvCtxRelease(c);
        }
    }
    sbCh(&out, ']'); setRetText(ret, out.p ? out.p : "[]"); sbFree(&out);
}
// ---- extension management ----
struct ExtAddH : HandlerBase<ICoreWebView2ProfileAddBrowserExtensionCompletedHandler> {
    WvCallContext* w;
    ExtAddH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2ProfileAddBrowserExtensionCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2BrowserExtension* result) override {
        WvCallContext* c = w; if (!c) return S_OK; w = nullptr;
        c->hr = hr; c->ok = SUCCEEDED(hr) && result != nullptr;
        if (result) {
            LPWSTR id = nullptr, nm = nullptr;
            if (SUCCEEDED(result->get_Id(&id)) && id) { char* s = wideDup(id); if (s) { wvCtxSetText(c, s); GlobalFree(s); } CoTaskMemFree(id); }
            if (SUCCEEDED(result->get_Name(&nm)) && nm) { char* s = wideDup(nm); if (s) { wvCtxSetText2(c, s); GlobalFree(s); } CoTaskMemFree(nm); }
        }
        wvCtxComplete(c); wvCtxRelease(c);
        return S_OK;
    }
};
struct ExtListH : HandlerBase<ICoreWebView2ProfileGetBrowserExtensionsCompletedHandler> {
    WvCallContext* w;
    ExtListH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2ProfileGetBrowserExtensionsCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2BrowserExtensionList* result) override {
        WvCallContext* c = w; if (!c) return S_OK; w = nullptr;
        c->hr = hr; c->ok = SUCCEEDED(hr);
        if (result) { result->AddRef(); wvCtxTakeCom(c, (void*)result); }
        wvCtxComplete(c); wvCtxRelease(c);
        return S_OK;
    }
};
struct SimpleExtH : HandlerBase<ICoreWebView2BrowserExtensionRemoveCompletedHandler> {
    WvCallContext* w;
    SimpleExtH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2BrowserExtensionRemoveCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr) override { WvCallContext* c = w; if (!c) return S_OK; w = nullptr; c->hr = hr; c->ok = SUCCEEDED(hr); wvCtxComplete(c); wvCtxRelease(c); return S_OK; }
};
struct SimpleExtEnableH : HandlerBase<ICoreWebView2BrowserExtensionEnableCompletedHandler> {
    WvCallContext* w;
    SimpleExtEnableH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2BrowserExtensionEnableCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr) override { WvCallContext* c = w; if (!c) return S_OK; w = nullptr; c->hr = hr; c->ok = SUCCEEDED(hr); wvCtxComplete(c); wvCtxRelease(c); return S_OK; }
};
static ICoreWebView2BrowserExtension* upFindExtension(ICoreWebView2Profile* p, const char* id) {
    if (!p || !id || !id[0]) return nullptr;
    ComRef<ICoreWebView2Profile7> p7; if (FAILED(p->QueryInterface(__uuidof(ICoreWebView2Profile7), (void**)p7.addr())) || !p7) return nullptr;
    WvCallContext* c = wvCtxCreate();
    if (!c) return nullptr;
    wvCtxAddRef(c);
    ExtListH* h = wvHeapHandler<ExtListH>(c);
    HRESULT hr = h ? p7->GetBrowserExtensions(h) : E_OUTOFMEMORY;
    if (h) h->Release();
    if (FAILED(hr)) { wvCtxRelease(c); wvCtxRelease(c); return nullptr; }
    if (!wvCtxWait(c, 8000) || !c->obj) { wvCtxRelease(c); return nullptr; }
    ICoreWebView2BrowserExtensionList* list = (ICoreWebView2BrowserExtensionList*)c->obj;
    ICoreWebView2BrowserExtension* found = nullptr;
    UINT32 cnt = 0; list->get_Count(&cnt);
    for (UINT32 i = 0; i < cnt; i++) {
        ComRef<ICoreWebView2BrowserExtension> e;
        if (FAILED(list->GetValueAtIndex(i, e.addr())) || !e) continue;
        LPWSTR wid = nullptr;
        if (SUCCEEDED(e->get_Id(&wid)) && wid) {
            char* s = wideDup(wid); CoTaskMemFree(wid);
            BOOL match = s && strEq(s, id);
            if (s) GlobalFree(s);
            if (match) { found = e.detach(); break; }
        }
    }
    wvCtxRelease(c);
    return found;
}
extern "C" void __cdecl webview2_fnUpGetExtensionsJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ComRef<ICoreWebView2Profile> p; p.attach(upGetProfile(u)); SB out; sbInit(&out); sbCh(&out, '[');
    if (p) {
        ComRef<ICoreWebView2Profile7> p7;
        if (SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile7), (void**)p7.addr())) && p7) {
            WvCallContext* c = wvCtxCreate();
            if (c) {
                wvCtxAddRef(c);
                ExtListH* h = wvHeapHandler<ExtListH>(c);
                HRESULT hr = h ? p7->GetBrowserExtensions(h) : E_OUTOFMEMORY;
                if (h) h->Release();
                BOOL done = SUCCEEDED(hr) ? wvCtxWait(c, 8000) : FALSE;
                if (FAILED(hr)) wvSetError(u, hr, "GetBrowserExtensions", "query failed");
                else if (!done) wvSetError(u, WV_ERR_TIMEOUT, "GetBrowserExtensions", "wait timeout");
                if (done && c->obj) {
                    ICoreWebView2BrowserExtensionList* list = (ICoreWebView2BrowserExtensionList*)c->obj;
                    UINT32 cnt = 0; list->get_Count(&cnt);
                    for (UINT32 i = 0; i < cnt; i++) {
                        ComRef<ICoreWebView2BrowserExtension> e;
                        if (FAILED(list->GetValueAtIndex(i, e.addr())) || !e) continue;
                        char* id = nullptr; char* nm = nullptr; BOOL en = FALSE;
                        LPWSTR w = nullptr;
                        if (SUCCEEDED(e->get_Id(&w)) && w) { id = wideDup(w); CoTaskMemFree(w); }
                        w = nullptr; if (SUCCEEDED(e->get_Name(&w)) && w) { nm = wideDup(w); CoTaskMemFree(w); }
                        e->get_IsEnabled(&en);
                        if (i) sbCh(&out, ',');
                        sbApp(&out, "{\"id\":"); sbCh(&out, '"'); sbJsonEsc(&out, id ? id : ""); sbCh(&out, '"');
                        sbApp(&out, ",\"name\":"); sbCh(&out, '"'); sbJsonEsc(&out, nm ? nm : ""); sbCh(&out, '"');
                        sbApp(&out, ",\"enabled\":"); sbApp(&out, en ? "true" : "false"); sbCh(&out, '}');
                        if (id) GlobalFree(id);
                        if (nm) GlobalFree(nm);
                    }
                }
                wvCtxRelease(c);
            }
        }
    }
    sbCh(&out, ']'); setRetText(ret, out.p ? out.p : "[]"); sbFree(&out);
}
extern "C" void __cdecl webview2_fnUpAddExtension(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ComRef<ICoreWebView2Profile> p; p.attach(upGetProfile(u)); if (!p) { setRetText(ret, ""); return; }
    ComRef<ICoreWebView2Profile7> p7;
    if (SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile7), (void**)p7.addr())) && p7) {
        wchar_t* folder = utf8Dup(mArgText(argc, args, 0));
        if (folder) {
            WvCallContext* c = wvCtxCreate();
            if (c) {
                wvCtxAddRef(c);
                ExtAddH* h = wvHeapHandler<ExtAddH>(c);
                HRESULT hr = h ? p7->AddBrowserExtension(folder, h) : E_OUTOFMEMORY;
                if (h) h->Release();
                BOOL done = SUCCEEDED(hr) ? wvCtxWait(c, 10000) : FALSE;
                if (FAILED(hr)) wvSetError(u, hr, "AddBrowserExtension", "add extension failed");
                else if (!done) wvSetError(u, WV_ERR_TIMEOUT, "AddBrowserExtension", "wait timeout");
                else if (c->ok) setRetText(ret, c->text ? c->text : "");
                else wvSetError(u, c->hr != S_OK ? c->hr : WV_ERR_FAILED, "AddBrowserExtension", "extension add rejected");
                if (done && c->ok) { GlobalFree(folder); wvCtxRelease(c); return; }
                wvCtxRelease(c);
            }
            GlobalFree(folder);
        }
    }
    setRetText(ret, "");
}
extern "C" void __cdecl webview2_fnUpRemoveExtension(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ComRef<ICoreWebView2Profile> p; p.attach(upGetProfile(u)); if (!p) { setRetBool(ret, FALSE); return; }
    ComRef<ICoreWebView2BrowserExtension> e; e.attach(upFindExtension(p.get(), mArgText(argc, args, 0))); BOOL ok = FALSE;
    if (e) {
        WvCallContext* c = wvCtxCreate();
        if (c) {
            wvCtxAddRef(c);
            SimpleExtH* h = wvHeapHandler<SimpleExtH>(c);
            HRESULT hr = h ? e->Remove(h) : E_OUTOFMEMORY;
            if (h) h->Release();
            if (FAILED(hr)) { wvCtxRelease(c); wvSetError(u, hr, "BrowserExtension.Remove", "remove failed"); }
            else if (wvCtxWait(c, 8000)) ok = c->ok;
            else wvSetError(u, WV_ERR_TIMEOUT, "BrowserExtension.Remove", "wait timeout");
            wvCtxRelease(c);
        }
    }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUpEnableExtension(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ComRef<ICoreWebView2Profile> p; p.attach(upGetProfile(u)); if (!p) { setRetBool(ret, FALSE); return; }
    ComRef<ICoreWebView2BrowserExtension> e; e.attach(upFindExtension(p.get(), mArgText(argc, args, 0))); BOOL ok = FALSE;
    if (e) {
        WvCallContext* c = wvCtxCreate();
        if (c) {
            wvCtxAddRef(c);
            SimpleExtEnableH* h = wvHeapHandler<SimpleExtEnableH>(c);
            HRESULT hr = h ? e->Enable(mArgBool(argc, args, 1), h) : E_OUTOFMEMORY;
            if (h) h->Release();
            if (FAILED(hr)) { wvCtxRelease(c); wvSetError(u, hr, "BrowserExtension.Enable", "enable failed"); }
            else if (wvCtxWait(c, 8000)) ok = c->ok;
            else wvSetError(u, WV_ERR_TIMEOUT, "BrowserExtension.Enable", "wait timeout");
            wvCtxRelease(c);
        }
    }
    setRetBool(ret, ok);
}
// ---- process info JSON ----
extern "C" void __cdecl webview2_fnBrGetProcessInfosJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); ICoreWebView2Environment* env = brGetEnv(u);
    SB out; sbInit(&out);
    if (!env) { setRetText(ret, "[]"); return; }
    ICoreWebView2Environment8* e8 = nullptr; ICoreWebView2ProcessInfoCollection* coll = nullptr;
    if (SUCCEEDED(env->QueryInterface(__uuidof(ICoreWebView2Environment8), (void**)&e8)) && e8) {
        if (SUCCEEDED(e8->GetProcessInfos(&coll)) && coll) {
            sbCh(&out, '[');
            UINT32 cnt = 0; coll->get_Count(&cnt);
            for (UINT32 i = 0; i < cnt; i++) {
                ICoreWebView2ProcessInfo* pi = nullptr;
                if (FAILED(coll->GetValueAtIndex(i, &pi)) || !pi) continue;
                INT32 pid = 0; COREWEBVIEW2_PROCESS_KIND kind = COREWEBVIEW2_PROCESS_KIND_BROWSER;
                pi->get_ProcessId(&pid); pi->get_Kind(&kind); pi->Release();
                if (i) sbCh(&out, ',');
                sbApp(&out, "{\"pid\":"); sbInt(&out, (int)pid); sbApp(&out, ",\"kind\":"); sbInt(&out, (int)kind); sbCh(&out, '}');
            }
            sbCh(&out, ']');
            coll->Release();
        }
        e8->Release();
    }
    env->Release();
    setRetText(ret, out.p ? out.p : "[]"); sbFree(&out);
}

