// auto-split from wv_commands.inc v4.10
// ---------------------------------------------------------------------------
// v4.8: browser lifecycle / profile / find / settings helpers
// ---------------------------------------------------------------------------
struct ClearBrowsingDataWH : HandlerBase<ICoreWebView2ClearBrowsingDataCompletedHandler> {
    WvCallContext* w;
    ClearBrowsingDataWH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2ClearBrowsingDataCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr) override { WvCallContext* c = w; if (!c) return S_OK; w = nullptr; c->hr = hr; c->ok = SUCCEEDED(hr); wvCtxComplete(c); wvCtxRelease(c); return S_OK; }
};
struct SetPermissionWH : HandlerBase<ICoreWebView2SetPermissionStateCompletedHandler> {
    WvCallContext* w;
    SetPermissionWH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2SetPermissionStateCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr) override { WvCallContext* c = w; if (!c) return S_OK; w = nullptr; c->hr = hr; c->ok = SUCCEEDED(hr); wvCtxComplete(c); wvCtxRelease(c); return S_OK; }
};
struct TrySuspendWH : HandlerBase<ICoreWebView2TrySuspendCompletedHandler> {
    WvCallContext* w;
    TrySuspendWH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2TrySuspendCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, BOOL result) override { WvCallContext* c = w; if (!c) return S_OK; w = nullptr; c->hr = hr; c->ok = SUCCEEDED(hr); c->success = result; wvCtxComplete(c); wvCtxRelease(c); return S_OK; }
};
struct ClearCertWH : HandlerBase<ICoreWebView2ClearServerCertificateErrorActionsCompletedHandler> {
    WvCallContext* w;
    ClearCertWH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2ClearServerCertificateErrorActionsCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr) override { WvCallContext* c = w; if (!c) return S_OK; w = nullptr; c->hr = hr; c->ok = SUCCEEDED(hr); wvCtxComplete(c); wvCtxRelease(c); return S_OK; }
};
struct FindStartWH : HandlerBase<ICoreWebView2FindStartCompletedHandler> {
    WvCallContext* w;
    FindStartWH(WvCallContext* ww = nullptr) : HandlerBase<ICoreWebView2FindStartCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr) override { WvCallContext* c = w; if (!c) return S_OK; w = nullptr; c->hr = hr; c->ok = SUCCEEDED(hr); wvCtxComplete(c); wvCtxRelease(c); return S_OK; }
};
static void upRetWideFree(LPWSTR w, mdata_inf* ret) {
    char* s = w ? wideDup(w) : nullptr;
    if (w) CoTaskMemFree(w);
    setRetText(ret, s ? s : "");
    if (s) GlobalFree(s);
}
static ICoreWebView2Profile* upGetProfile(Unit* u) {
    if (!u || !u->ready || !u->wv) return nullptr;
    ICoreWebView2_13* w13 = nullptr;
    if (FAILED(u->wv->QueryInterface(__uuidof(ICoreWebView2_13), (void**)&w13)) || !w13) return nullptr;
    ICoreWebView2Profile* p = nullptr; HRESULT hr = w13->get_Profile(&p); w13->Release();
    return SUCCEEDED(hr) ? p : nullptr;
}
static UserProfileObj* upFromThis(std::int32_t argc, mdata_inf* args) {
    uintptr_t* obj = thisObj(argc, args);
    return obj ? getUserProfileObj((int)obj[0]) : nullptr;
}
static Unit* upUnitFromThis(std::int32_t argc, mdata_inf* args) {
    UserProfileObj* o = upFromThis(argc, args);
    if (!o || !o->valid || !o->unit) return nullptr;
    return advUnitAlive(o->unit) ? o->unit : nullptr;
}
extern "C" void __cdecl webview2_fnBrGetUserProfile(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)createUserProfileObj(u));
}
extern "C" void __cdecl webview2_fnBrGetMainFrame(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u || !u->used) { setRetClassVal(ret, 0); return; }
    FrameObj* f = getFrame(wvMainFrameHandle(u));
    if (!f) { setRetClassVal(ret, 0); return; }
    retainHandle(f->handle);
    setRetClassVal(ret, (uintptr_t)f->handle);
}
extern "C" void __cdecl webview2_fnBrIsClosed(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); setRetBool(ret, (!u || !u->ready) ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnBrHasDocument(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); setRetBool(ret, (u && u->ready && (u->hasPage || u->curUrl[0])) ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnBrSetFocus(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u || !u->ready || !u->ctrl) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, SUCCEEDED(u->ctrl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC)));
}
extern "C" void __cdecl webview2_fnBrOpenDownloadDialog(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ICoreWebView2_9* w9 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_9), (void**)&w9)) && w9) { ok = SUCCEEDED(w9->OpenDefaultDownloadDialog()); w9->Release(); }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnBrCloseDownloadDialog(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ICoreWebView2_9* w9 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_9), (void**)&w9)) && w9) { ok = SUCCEEDED(w9->CloseDefaultDownloadDialog()); w9->Release(); }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnBrIsDownloadDialogOpen(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); BOOL open = FALSE;
    ICoreWebView2_9* w9 = nullptr;
    if (u && u->ready && u->wv && SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_9), (void**)&w9)) && w9) { w9->get_IsDefaultDownloadDialogOpen(&open); w9->Release(); }
    setRetBool(ret, open);
}
extern "C" void __cdecl webview2_fnBrSetVirtualHost(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ICoreWebView2_3* w3 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&w3)) && w3) {
        wchar_t* host = utf8Dup(mArgText(argc, args, 0));
        wchar_t* folder = utf8Dup(mArgText(argc, args, 1));
        if (host && folder) ok = SUCCEEDED(w3->SetVirtualHostNameToFolderMapping(host, folder, (COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND)mArgInt(argc, args, 2)));
        if (host) GlobalFree(host); if (folder) GlobalFree(folder);
        w3->Release();
    }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnBrClearVirtualHost(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ICoreWebView2_3* w3 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&w3)) && w3) {
        wchar_t* host = utf8Dup(mArgText(argc, args, 0));
        if (host) { ok = SUCCEEDED(w3->ClearVirtualHostNameToFolderMapping(host)); GlobalFree(host); }
        w3->Release();
    }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnBrSuspend(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ICoreWebView2_3* w3 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&w3)) && w3) {
        WvCallContext* c = wvCtxCreate();
        if (c) {
            wvCtxAddRef(c);
            TrySuspendWH* h = wvHeapHandler<TrySuspendWH>(c);
            HRESULT hr = h ? w3->TrySuspend(h) : E_OUTOFMEMORY;
            if (h) h->Release();
            if (FAILED(hr)) { wvCtxRelease(c); wvSetError(u, hr, "TrySuspend", "TrySuspend failed"); }
            else if (wvCtxWait(c, 5000)) ok = c->ok && c->success;
            else wvSetError(u, WV_ERR_TIMEOUT, "TrySuspend", "wait TrySuspend timeout");
            wvCtxRelease(c);
        }
        w3->Release();
    }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnBrResume(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ICoreWebView2_3* w3 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&w3)) && w3) { w3->Resume(); ok = TRUE; w3->Release(); }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnBrIsSuspended(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); BOOL s = FALSE;
    ICoreWebView2_3* w3 = nullptr;
    if (u && u->ready && u->wv && SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&w3)) && w3) { w3->get_IsSuspended(&s); w3->Release(); }
    setRetBool(ret, s);
}
extern "C" void __cdecl webview2_fnBrClearCertErrorActions(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ICoreWebView2_14* w14 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_14), (void**)&w14)) && w14) {
        WvCallContext* c = wvCtxCreate();
        if (c) {
            wvCtxAddRef(c);
            ClearCertWH* h = wvHeapHandler<ClearCertWH>(c);
            HRESULT hr = h ? w14->ClearServerCertificateErrorActions(h) : E_OUTOFMEMORY;
            if (h) h->Release();
            if (FAILED(hr)) { wvCtxRelease(c); wvSetError(u, hr, "ClearServerCertificateErrorActions", "clear cert actions failed"); }
            else if (wvCtxWait(c, 5000)) ok = c->ok;
            else wvSetError(u, WV_ERR_TIMEOUT, "ClearServerCertificateErrorActions", "wait timeout");
            wvCtxRelease(c);
        }
        w14->Release();
    }
    setRetBool(ret, ok);
}
static ICoreWebView2Find* brGetFind(Unit* u) {
    if (!u || !u->ready || !u->wv) return nullptr;
    ICoreWebView2_28* w28 = nullptr;
    if (FAILED(u->wv->QueryInterface(__uuidof(ICoreWebView2_28), (void**)&w28)) || !w28) return nullptr;
    ICoreWebView2Find* f = nullptr; HRESULT hr = w28->get_Find(&f); w28->Release();
    return SUCCEEDED(hr) ? f : nullptr;
}
static void brFindFire(Unit* u, ICoreWebView2Find* sender) {
    if (!u || !sender) return;
    INT32 mc = 0, ai = -1;
    sender->get_MatchCount(&mc); sender->get_ActiveMatchIndex(&ai);
    if (u->findLastValid && u->findLastCount == (int)mc && u->findLastIndex == (int)ai) return;
    u->findLastValid = TRUE; u->findLastCount = (int)mc; u->findLastIndex = (int)ai;
    fireBrowserIntInt(u, EV_FIND_CHANGED, mc, ai);
}
struct FindChangeHandler : HandlerBase<ICoreWebView2FindMatchCountChangedEventHandler> {
    FindChangeHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2FindMatchCountChangedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Find* sender, IUnknown* args) override {
        (void)args;
        brFindFire(u, sender);
        return S_OK;
    }
};
struct FindIndexHandler : HandlerBase<ICoreWebView2FindActiveMatchIndexChangedEventHandler> {
    FindIndexHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2FindActiveMatchIndexChangedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Find* sender, IUnknown* args) override {
        (void)args;
        brFindFire(u, sender);
        return S_OK;
    }
};
static WvPool<FindChangeHandler, 8> g_findCountH;
static WvPool<FindIndexHandler, 8> g_findIndexH;
static void brFindReset(Unit* u) {
    if (!u) return;
    u->findBound = FALSE; u->findLastValid = FALSE; u->findLastCount = 0; u->findLastIndex = 0;
}
static void brFindBind(Unit* u, ICoreWebView2Find* find) {
    if (!u || !find || u->findBound) return;
    int s = u->slot;
    if (!g_findCountH.ensureSlot(s) || !g_findIndexH.ensureSlot(s)) return;
    EvReg* reg = ensureEvReg(u);
    if (!reg) return;
    new (&g_findCountH[s]) FindChangeHandler(u);
    new (&g_findIndexH[s]) FindIndexHandler(u);
    EventRegistrationToken tok1; tok1.value = 0;
    EventRegistrationToken tok2; tok2.value = 0;
    if (SUCCEEDED(find->add_MatchCountChanged(&g_findCountH[s], &tok1)) && SUCCEEDED(find->add_ActiveMatchIndexChanged(&g_findIndexH[s], &tok2))) {
        u->findBound = TRUE;
        reg->find = find; find->AddRef();
        reg->findCount = tok1; reg->findIndex = tok2; reg->findBound = TRUE;
    }
}
extern "C" void __cdecl webview2_fnBrFindStart(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ICoreWebView2Find* find = brGetFind(u);
    if (!find) { setRetBool(ret, FALSE); return; }
    brFindBind(u, find);
    BOOL ok = FALSE;
    ICoreWebView2_2* w2 = nullptr; ICoreWebView2Environment* env = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_2), (void**)&w2)) && w2) { w2->get_Environment(&env); w2->Release(); }
    if (env) {
        ICoreWebView2Environment15* e15 = nullptr;
        if (SUCCEEDED(env->QueryInterface(__uuidof(ICoreWebView2Environment15), (void**)&e15)) && e15) {
            ICoreWebView2FindOptions* opt = nullptr;
            if (SUCCEEDED(e15->CreateFindOptions(&opt)) && opt) {
                wchar_t* term = utf8Dup(mArgText(argc, args, 0));
                if (term) { opt->put_FindTerm(term); GlobalFree(term); }
                opt->put_IsCaseSensitive(mArgBool(argc, args, 1));
                opt->put_ShouldMatchWord(mArgBool(argc, args, 2));
                opt->put_ShouldHighlightAllMatches(argc >= 5 ? mArgBool(argc, args, 3) : TRUE);
                opt->put_SuppressDefaultFindDialog(TRUE);
                WvCallContext* c = wvCtxCreate();
                if (c) {
                    wvCtxAddRef(c);
                    FindStartWH* h = wvHeapHandler<FindStartWH>(c);
                    HRESULT hr = h ? find->Start(opt, h) : E_OUTOFMEMORY;
                    if (h) h->Release();
                    if (FAILED(hr)) { wvCtxRelease(c); wvSetError(u, hr, "Find.Start", "find start failed"); }
                    else if (wvCtxWait(c, 5000)) ok = c->ok;
                    else wvSetError(u, WV_ERR_TIMEOUT, "Find.Start", "wait find start timeout");
                    wvCtxRelease(c);
                }
                opt->Release();
            }
            e15->Release();
        }
        env->Release();
    }
    find->Release();
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnBrFindNext(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); ICoreWebView2Find* find = brGetFind(u); if (!find) { setRetBool(ret, FALSE); return; }
    find->FindNext(); find->Release(); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBrFindPrev(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); ICoreWebView2Find* find = brGetFind(u); if (!find) { setRetBool(ret, FALSE); return; }
    find->FindPrevious(); find->Release(); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBrFindStop(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); ICoreWebView2Find* find = brGetFind(u); if (!find) { setRetBool(ret, FALSE); return; }
    find->Stop(); find->Release(); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBrGetFindState(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); ICoreWebView2Find* find = brGetFind(u);
    INT32 mc = 0; INT32 ai = -1;
    if (find) { find->get_MatchCount(&mc); find->get_ActiveMatchIndex(&ai); find->Release(); }
    char b[128]; wsprintfA(b, "{\"matchCount\":%d,\"activeMatchIndex\":%d}", (int)mc, (int)ai);
    setRetText(ret, b);
}
extern "C" void __cdecl webview2_fnBrExecScriptJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetText(ret, ""); return; }
    SB p; sbInit(&p);
    sbApp(&p, "{\"expression\":"); advJsonQuoted(&p, mArgText(argc, args, 0));
    sbApp(&p, ",\"returnByValue\":true,\"awaitPromise\":true,\"userGesture\":true}");
    BOOL ok = FALSE;
    char* r = advCdpCallDyn(u, "Runtime.evaluate", p.p ? p.p : "{}", 5000, &ok);
    sbFree(&p);
    if (!ok || !r) { if (r) GlobalFree(r); setRetText(ret, ""); return; }
    setRetText(ret, r); GlobalFree(r);
}
extern "C" void __cdecl webview2_fnBrNavigateRequest(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    ICoreWebView2_2* w2 = nullptr; ICoreWebView2Environment* env = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_2), (void**)&w2)) && w2) { w2->get_Environment(&env); }
    if (!w2 || !env) { if (w2) w2->Release(); if (env) env->Release(); setRetBool(ret, FALSE); return; }
    ICoreWebView2Environment2* e2 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(env->QueryInterface(__uuidof(ICoreWebView2Environment2), (void**)&e2)) && e2) {
        const char* method = mArgText(argc, args, 1);
        const char* data = mArgText(argc, args, 2);
        const char* headers = mArgText(argc, args, 3);
        wchar_t* wurl = utf8Dup(mArgText(argc, args, 0));
        wchar_t* wmethod = utf8Dup(method && method[0] ? method : "GET");
        wchar_t* wheaders = utf8Dup(headers ? headers : "");
        IStream* st = nullptr;
        if (data && data[0]) {
            int len = cLenA(data);
            HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)(len > 0 ? len : 1));
            if (hg) { void* p = GlobalLock(hg); if (p) { copyBytes(p, data, (unsigned)len); GlobalUnlock(hg); } if (FAILED(CreateStreamOnHGlobal(hg, TRUE, &st))) { GlobalFree(hg); st = nullptr; } }
        }
        ICoreWebView2WebResourceRequest* req = nullptr;
        HRESULT hr = (wurl && wmethod) ? e2->CreateWebResourceRequest(wurl, wmethod, st, wheaders ? wheaders : L"", &req) : E_FAIL;
        if (st) st->Release();
        if (wurl) GlobalFree(wurl); if (wmethod) GlobalFree(wmethod); if (wheaders) GlobalFree(wheaders);
        if (SUCCEEDED(hr) && req) {
            ok = SUCCEEDED(w2->NavigateWithWebResourceRequest(req));
            req->Release();
        }
        e2->Release();
    }
    env->Release(); w2->Release(); setRetBool(ret, ok);
}
// ---- UserProfile class ----
extern "C" void __cdecl webview2_fn_UserProfileCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_UserProfileDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_UserProfileCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); }
}
extern "C" void __cdecl webview2_fnUpIsEmpty(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    UserProfileObj* o = upFromThis(argc, args);
    setRetBool(ret, (!o || !o->valid || !o->unit || !advUnitAlive(o->unit)) ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnUpClear(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    UserProfileObj* o = upFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; }
    o->valid = FALSE; o->unit = nullptr; setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUpGetName(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetText(ret, ""); return; }
    LPWSTR w = nullptr; p->get_ProfileName(&w); p->Release(); upRetWideFree(w, ret);
}
extern "C" void __cdecl webview2_fnUpIsInPrivate(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetBool(ret, FALSE); return; }
    BOOL b = FALSE; p->get_IsInPrivateModeEnabled(&b); p->Release(); setRetBool(ret, b);
}
extern "C" void __cdecl webview2_fnUpGetPath(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetText(ret, ""); return; }
    LPWSTR w = nullptr; p->get_ProfilePath(&w); p->Release(); upRetWideFree(w, ret);
}
extern "C" void __cdecl webview2_fnUpGetDownloadDir(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetText(ret, ""); return; }
    LPWSTR w = nullptr; p->get_DefaultDownloadFolderPath(&w); p->Release(); upRetWideFree(w, ret);
}
extern "C" void __cdecl webview2_fnUpSetDownloadDir(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetBool(ret, FALSE); return; }
    wchar_t* w = utf8Dup(mArgText(argc, args, 0)); BOOL ok = FALSE;
    if (w) { ok = SUCCEEDED(p->put_DefaultDownloadFolderPath(w)); GlobalFree(w); }
    p->Release(); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUpGetColorScheme(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetInt(ret, 0); return; }
    COREWEBVIEW2_PREFERRED_COLOR_SCHEME cs = COREWEBVIEW2_PREFERRED_COLOR_SCHEME_AUTO;
    p->get_PreferredColorScheme(&cs); p->Release(); setRetInt(ret, (int)cs);
}
extern "C" void __cdecl webview2_fnUpSetColorScheme(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetBool(ret, FALSE); return; }
    BOOL ok = SUCCEEDED(p->put_PreferredColorScheme((COREWEBVIEW2_PREFERRED_COLOR_SCHEME)mArgInt(argc, args, 0)));
    p->Release(); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUpGetTracking(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetInt(ret, 0); return; }
    ICoreWebView2Profile3* p3 = nullptr; COREWEBVIEW2_TRACKING_PREVENTION_LEVEL lv = COREWEBVIEW2_TRACKING_PREVENTION_LEVEL_NONE;
    if (SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile3), (void**)&p3)) && p3) { p3->get_PreferredTrackingPreventionLevel(&lv); p3->Release(); }
    p->Release(); setRetInt(ret, (int)lv);
}
extern "C" void __cdecl webview2_fnUpSetTracking(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetBool(ret, FALSE); return; }
    ICoreWebView2Profile3* p3 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile3), (void**)&p3)) && p3) { ok = SUCCEEDED(p3->put_PreferredTrackingPreventionLevel((COREWEBVIEW2_TRACKING_PREVENTION_LEVEL)mArgInt(argc, args, 0))); p3->Release(); }
    p->Release(); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUpGetPasswordAutosave(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetBool(ret, FALSE); return; }
    ICoreWebView2Profile6* p6 = nullptr; BOOL b = FALSE;
    if (SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile6), (void**)&p6)) && p6) { p6->get_IsPasswordAutosaveEnabled(&b); p6->Release(); }
    p->Release(); setRetBool(ret, b);
}
extern "C" void __cdecl webview2_fnUpSetPasswordAutosave(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetBool(ret, FALSE); return; }
    ICoreWebView2Profile6* p6 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile6), (void**)&p6)) && p6) { ok = SUCCEEDED(p6->put_IsPasswordAutosaveEnabled(mArgBool(argc, args, 0))); p6->Release(); }
    p->Release(); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUpGetAutofill(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetBool(ret, FALSE); return; }
    ICoreWebView2Profile6* p6 = nullptr; BOOL b = FALSE;
    if (SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile6), (void**)&p6)) && p6) { p6->get_IsGeneralAutofillEnabled(&b); p6->Release(); }
    p->Release(); setRetBool(ret, b);
}
extern "C" void __cdecl webview2_fnUpSetAutofill(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetBool(ret, FALSE); return; }
    ICoreWebView2Profile6* p6 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile6), (void**)&p6)) && p6) { ok = SUCCEEDED(p6->put_IsGeneralAutofillEnabled(mArgBool(argc, args, 0))); p6->Release(); }
    p->Release(); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUpClearBrowsingData(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetBool(ret, FALSE); return; }
    ICoreWebView2Profile2* p2 = nullptr; BOOL ok = FALSE; int mask = mArgInt(argc, args, 0);
    if (SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile2), (void**)&p2)) && p2) {
        WvCallContext* c = wvCtxCreate();
        if (c) {
            wvCtxAddRef(c);
            ClearBrowsingDataWH* h = wvHeapHandler<ClearBrowsingDataWH>(c);
            HRESULT hr = !h ? E_OUTOFMEMORY : (mask <= 0) ? p2->ClearBrowsingDataAll(h) : p2->ClearBrowsingData((COREWEBVIEW2_BROWSING_DATA_KINDS)mask, h);
            if (h) h->Release();
            if (FAILED(hr)) { wvCtxRelease(c); wvSetError(u, hr, "ClearBrowsingData", "clear browsing data failed"); }
            else if (wvCtxWait(c, 10000)) ok = c->ok;
            else wvSetError(u, WV_ERR_TIMEOUT, "ClearBrowsingData", "wait timeout");
            wvCtxRelease(c);
        }
        p2->Release();
    }
    p->Release(); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUpSetPermissionState(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = upUnitFromThis(argc, args); ICoreWebView2Profile* p = upGetProfile(u); if (!p) { setRetBool(ret, FALSE); return; }
    ICoreWebView2Profile4* p4 = nullptr; BOOL ok = FALSE;
    if (SUCCEEDED(p->QueryInterface(__uuidof(ICoreWebView2Profile4), (void**)&p4)) && p4) {
        wchar_t* origin = utf8Dup(mArgText(argc, args, 1));
        if (origin) {
            WvCallContext* c = wvCtxCreate();
            if (c) {
                wvCtxAddRef(c);
                SetPermissionWH* h = wvHeapHandler<SetPermissionWH>(c);
                HRESULT hr = h ? p4->SetPermissionState((COREWEBVIEW2_PERMISSION_KIND)mArgInt(argc, args, 0), origin, (COREWEBVIEW2_PERMISSION_STATE)mArgInt(argc, args, 2), h) : E_OUTOFMEMORY;
                if (h) h->Release();
                if (FAILED(hr)) { wvCtxRelease(c); wvSetError(u, hr, "SetPermissionState", "set permission failed"); }
                else if (wvCtxWait(c, 5000)) ok = c->ok;
                else wvSetError(u, WV_ERR_TIMEOUT, "SetPermissionState", "wait timeout");
                wvCtxRelease(c);
            }
            GlobalFree(origin);
        }
        p4->Release();
    }
    p->Release(); setRetBool(ret, ok);
}

