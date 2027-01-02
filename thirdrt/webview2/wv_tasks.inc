// wv_tasks.inc - async tasks (script/CDP/capture/PDF/cookies) and downloads
enum { TK_SCRIPT = 1, TK_CAPTURE, TK_PDF, TK_CDP, TK_COOKIES };
struct Task {
    BOOL used;
    int id;
    int kind;
    Unit* u;
    BOOL fireEvent;
    BOOL freeOnDone;
    BOOL done;
    BOOL success;
    char* result;
    char path[1024];
    IStream* stream;
};
static Task g_tasks[256];
static int g_nextTaskId = 1;

static Task* taskAlloc(Unit* u, int kind, BOOL fireEvent, BOOL freeOnDone) {
    for (int i = 0; i < 256; i++) if (!g_tasks[i].used) {
        Task* t = &g_tasks[i];
        zeroBytes(t, (unsigned)sizeof(Task));
        t->used = TRUE; t->id = g_nextTaskId++; t->kind = kind; t->u = u;
        t->fireEvent = fireEvent; t->freeOnDone = freeOnDone;
        return t;
    }
    return nullptr;
}
static void taskSetResult(Task* t, const char* utf8) {
    if (!t) return;
    if (t->result) { GlobalFree(t->result); t->result = nullptr; }
    const char* s = utf8 ? utf8 : "";
    int n = cLenA(s);
    t->result = (char*)GlobalAlloc(GPTR, (SIZE_T)(n + 1));
    if (t->result) { for (int i = 0; i < n; i++) t->result[i] = s[i]; t->result[n] = 0; }
}
static void taskFree(Task* t) {
    if (!t) return;
    if (t->result) { GlobalFree(t->result); }
    if (t->stream) { t->stream->Release(); }
    zeroBytes(t, (unsigned)sizeof(Task));
}

static BOOL pumpWait(Task* t, int timeoutMs) {
    if (!wvIsOwnerThread()) { wvSetError(nullptr, WV_ERR_WRONG_THREAD, "pumpWait", "must wait on owner thread"); return FALSE; }
    if (g_ownerPumpDepth > 16) { wvSetError(nullptr, WV_ERR_BUSY, "pumpWait", "nested wait limit"); return FALSE; }
    g_ownerPumpDepth++;
    DWORD start = GetTickCount();
    BOOL ok = TRUE;
    while (t && !t->done) {
        DWORD elapsed = (DWORD)(GetTickCount() - start);
        if (timeoutMs >= 0 && elapsed >= (DWORD)timeoutMs) { ok = FALSE; break; }
        DWORD r = wvWaitPump(nullptr, timeoutMs < 0 ? INFINITE : (DWORD)timeoutMs - elapsed);
        if (r == WAIT_FAILED) { ok = FALSE; break; }
        if (r == WAIT_TIMEOUT && timeoutMs >= 0) { ok = FALSE; break; }
    }
    if (!t || !t->done) ok = FALSE;
    g_ownerPumpDepth--;
    return ok;
}

static void jsonResultToUtf8(const wchar_t* json, SB* out) {
    if (!json) return;
    int n = cLenW(json);
    if (n >= 2 && json[0] == L'"' && json[n - 1] == L'"') {
        wchar_t* buf = (wchar_t*)GlobalAlloc(GPTR, (SIZE_T)(n + 1) * sizeof(wchar_t));
        if (!buf) return;
        int o = 0;
        for (int i = 1; i < n - 1; i++) {
            wchar_t c = json[i];
            if (c == L'\\' && i + 1 < n - 1) {
                wchar_t e = json[++i];
                if (e == L'n') buf[o++] = L'\n';
                else if (e == L'r') buf[o++] = L'\r';
                else if (e == L't') buf[o++] = L'\t';
                else if (e == L'b') buf[o++] = L'\b';
                else if (e == L'f') buf[o++] = L'\f';
                else if (e == L'u' && i + 4 < n - 1) {
                    int v = 0;
                    for (int k = 0; k < 4; k++) {
                        wchar_t h = json[++i];
                        int d = (h >= L'0' && h <= L'9') ? (int)(h - L'0') : (h >= L'a' && h <= L'f') ? (int)(h - L'a' + 10) : (h >= L'A' && h <= L'F') ? (int)(h - L'A' + 10) : 0;
                        v = (v << 4) | d;
                    }
                    buf[o++] = (wchar_t)v;
                } else buf[o++] = e;
            } else buf[o++] = c;
        }
        buf[o] = 0;
        sbW(out, buf);
        GlobalFree(buf);
        return;
    }
    sbW(out, json);
}

struct ScriptDoneHandler : HandlerBase<ICoreWebView2ExecuteScriptCompletedHandler> {
    Task* t;
    ScriptDoneHandler(Task* tk = nullptr) : HandlerBase<ICoreWebView2ExecuteScriptCompletedHandler>(nullptr), t(tk) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR jsonResult) override {
        Task* tk = t; if (!tk) return S_OK;
        BOOL ok = SUCCEEDED(hr);
        SB sb; sbInit(&sb);
        jsonResultToUtf8(jsonResult, &sb);
        taskSetResult(tk, sb.p ? sb.p : "");
        sbFree(&sb);
        tk->success = ok; tk->done = TRUE;
        if (tk->fireEvent) {
            fireBrowserIntTextBool(tk->u, EV_SCRIPT_DONE, tk->id, tk->result ? tk->result : "", ok);
            taskFree(tk);
        } else if (tk->freeOnDone) {
            taskFree(tk);
        }
        return S_OK;
    }
};

struct CaptureDoneHandler : HandlerBase<ICoreWebView2CapturePreviewCompletedHandler> {
    Task* t;
    CaptureDoneHandler(Task* tk = nullptr) : HandlerBase<ICoreWebView2CapturePreviewCompletedHandler>(nullptr), t(tk) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr) override {
        Task* tk = t; if (!tk) return S_OK;
        BOOL ok = SUCCEEDED(hr);
        if (ok && tk->stream) {
            HGLOBAL hg = nullptr;
            if (SUCCEEDED(GetHGlobalFromStream(tk->stream, &hg)) && hg) {
                SIZE_T sz = GlobalSize(hg);
                void* p = GlobalLock(hg);
                if (p) {
                    wchar_t* wp = utf8Dup(tk->path);
                    if (wp) {
                        HANDLE hf = CreateFileW(wp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                        if (hf != INVALID_HANDLE_VALUE) {
                            DWORD wr = 0;
                            ok = WriteFile(hf, p, (DWORD)sz, &wr, nullptr) && wr == (DWORD)sz;
                            CloseHandle(hf);
                        } else ok = FALSE;
                        GlobalFree(wp);
                    } else ok = FALSE;
                    GlobalUnlock(hg);
                } else ok = FALSE;
            } else ok = FALSE;
        }
        tk->success = ok; tk->done = TRUE;
        if (tk->u) fireBrowserTextBool(tk->u, EV_CAPTURE_DONE, tk->path, ok);
        taskFree(tk);
        return S_OK;
    }
};

struct PdfDoneHandler : HandlerBase<ICoreWebView2PrintToPdfCompletedHandler> {
    Task* t;
    PdfDoneHandler(Task* tk = nullptr) : HandlerBase<ICoreWebView2PrintToPdfCompletedHandler>(nullptr), t(tk) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, BOOL isSuccessful) override {
        Task* tk = t; if (!tk) return S_OK;
        BOOL ok = SUCCEEDED(hr) && isSuccessful;
        tk->success = ok; tk->done = TRUE;
        if (tk->u) fireBrowserTextBool(tk->u, EV_PDF_DONE, tk->path, ok);
        taskFree(tk);
        return S_OK;
    }
};

struct CdpDoneHandler : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler> {
    Task* t;
    CdpDoneHandler(Task* tk = nullptr) : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(nullptr), t(tk) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR json) override {
        Task* tk = t; if (!tk) return S_OK;
        BOOL ok = SUCCEEDED(hr);
        char* s = wideDup(json ? json : L"");
        taskSetResult(tk, s ? s : "");
        if (s) GlobalFree(s);
        tk->success = ok; tk->done = TRUE;
        if (tk->fireEvent) {
            fireBrowserIntTextBool(tk->u, EV_CDP_DONE, tk->id, tk->result ? tk->result : "", ok);
            taskFree(tk);
        } else if (tk->freeOnDone) {
            taskFree(tk);
        }
        return S_OK;
    }
};

struct CookiesDoneHandler : HandlerBase<ICoreWebView2GetCookiesCompletedHandler> {
    Task* t;
    CookiesDoneHandler(Task* tk = nullptr) : HandlerBase<ICoreWebView2GetCookiesCompletedHandler>(nullptr), t(tk) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2CookieList* list) override {
        Task* tk = t; if (!tk) return S_OK;
        SB sb; sbInit(&sb);
        sbCh(&sb, '[');
        BOOL first = TRUE;
        if (SUCCEEDED(hr) && list) {
            UINT count = 0;
            list->get_Count(&count);
            for (UINT i = 0; i < count; i++) {
                ICoreWebView2Cookie* c = nullptr;
                if (FAILED(list->GetValueAtIndex(i, &c)) || !c) continue;
                LPWSTR nm = nullptr, val = nullptr, dom = nullptr, pth = nullptr;
                c->get_Name(&nm); c->get_Value(&val); c->get_Domain(&dom); c->get_Path(&pth);
                BOOL sec = FALSE, http = FALSE, sess = FALSE;
                double exp = -1.0;
                COREWEBVIEW2_COOKIE_SAME_SITE_KIND ss = COREWEBVIEW2_COOKIE_SAME_SITE_KIND_NONE;
                c->get_IsSecure(&sec); c->get_IsHttpOnly(&http); c->get_IsSession(&sess);
                c->get_Expires(&exp); c->get_SameSite(&ss);
                char* ns = wideDup(nm ? nm : L""); char* vs = wideDup(val ? val : L"");
                char* ds = wideDup(dom ? dom : L""); char* ps = wideDup(pth ? pth : L"");
                if (!first) sbCh(&sb, ','); first = FALSE;
                sbApp(&sb, "{\"name\":\""); sbJsonEsc(&sb, ns ? ns : "");
                sbApp(&sb, "\",\"value\":\""); sbJsonEsc(&sb, vs ? vs : "");
                sbApp(&sb, "\",\"domain\":\""); sbJsonEsc(&sb, ds ? ds : "");
                sbApp(&sb, "\",\"path\":\""); sbJsonEsc(&sb, ps ? ps : "");
                sbApp(&sb, "\",\"secure\":"); sbApp(&sb, sec ? "true" : "false");
                sbApp(&sb, ",\"httpOnly\":"); sbApp(&sb, http ? "true" : "false");
                sbApp(&sb, ",\"isSession\":"); sbApp(&sb, sess ? "true" : "false");
                sbApp(&sb, ",\"session\":"); sbApp(&sb, sess ? "true" : "false");
                sbApp(&sb, ",\"expires\":"); wwriteJsonDouble(&sb, exp);
                sbApp(&sb, ",\"sameSite\":"); sbInt(&sb, (int)ss); sbCh(&sb, '}');
                if (ns) GlobalFree(ns); if (vs) GlobalFree(vs); if (ds) GlobalFree(ds); if (ps) GlobalFree(ps);
                if (nm) CoTaskMemFree(nm); if (val) CoTaskMemFree(val); if (dom) CoTaskMemFree(dom); if (pth) CoTaskMemFree(pth);
                c->Release();
            }
        }
        sbCh(&sb, ']');
        taskSetResult(tk, sb.p ? sb.p : "[]");
        sbFree(&sb);
        tk->success = SUCCEEDED(hr); tk->done = TRUE;
        return S_OK;
    }
};

// ---------------------------------------------------------------------------
// download object watching
// ---------------------------------------------------------------------------
static void downloadRefresh(DownloadObj* o) {
    if (!o || !o->op) return;
    COREWEBVIEW2_DOWNLOAD_STATE st = COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;
    o->op->get_State(&st);
    o->state = (int)st;
    INT64 rec = 0, total = 0;
    o->op->get_BytesReceived(&rec);
    o->op->get_TotalBytesToReceive(&total);
    o->received = (long long)rec;
    o->total = (long long)total;
    COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON ir = COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
    o->op->get_InterruptReason(&ir);
    o->interruptReason = (int)ir;
    BOOL cr = FALSE;
    o->op->get_CanResume(&cr);
    o->canResume = cr;
    LPWSTR path = nullptr;
    if (SUCCEEDED(o->op->get_ResultFilePath(&path)) && path) {
        char* s = wideDup(path); if (s) { copyA(o->path, s, sizeof(o->path)); GlobalFree(s); }
        CoTaskMemFree(path);
    }
    LPWSTR uri = nullptr;
    if (SUCCEEDED(o->op->get_Uri(&uri)) && uri) {
        char* s = wideDup(uri); if (s) { copyA(o->uri, s, sizeof(o->uri)); GlobalFree(s); }
        CoTaskMemFree(uri);
    }
}
static void downloadStateChanged(int dlH, ICoreWebView2DownloadOperation* op) {
    (void)op;
    DownloadObj* o = getDownload(dlH);
    if (!o) return;
    downloadRefresh(o);
    Unit* u = o->u;
    if (u && u->used && !u->design) fireBrowserObjEv(u, EV_DL_STATE, dlH);
    if (o->state == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED || o->state == COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED) {
        if (!o->doneFired) {
            o->doneFired = TRUE;
            BOOL ok = (o->state == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED);
            if (u && u->used && !u->design) fireBrowserObjBoolEv(u, EV_DL_DONE, dlH, ok, releaseOneHandleHook, (void*)(intptr_t)dlH);
            else releaseHandle(dlH);
        }
    }
}
struct DownloadStateHandler : HandlerBase<ICoreWebView2StateChangedEventHandler> {
    int dlH;
    DownloadStateHandler(int h = 0) : HandlerBase<ICoreWebView2StateChangedEventHandler>(nullptr), dlH(h) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2DownloadOperation* sender, IUnknown* args) override {
        (void)args;
        downloadStateChanged(dlH, sender);
        return S_OK;
    }
};
struct DownloadBytesHandler : HandlerBase<ICoreWebView2BytesReceivedChangedEventHandler> {
    int dlH;
    DownloadBytesHandler(int h = 0) : HandlerBase<ICoreWebView2BytesReceivedChangedEventHandler>(nullptr), dlH(h) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2DownloadOperation* sender, IUnknown* args) override {
        (void)args;
        downloadStateChanged(dlH, sender);
        return S_OK;
    }
};
static WvPool<DownloadStateHandler, 32> g_dlStateH;
static WvPool<DownloadBytesHandler, 32> g_dlBytesH;

static void wvHandleDownloadStarting(Unit* u, ICoreWebView2DownloadStartingEventArgs* args) {
    if (!u || !args) return;
    LPWSTR path = nullptr, uri = nullptr;
    args->get_ResultFilePath(&path);
    ICoreWebView2DownloadOperation* op = nullptr;
    args->get_DownloadOperation(&op);
    if (op) op->get_Uri(&uri);
    char* pathBufs = (char*)GlobalAlloc(GPTR, 4096);
    if (!pathBufs) { if (op) op->Release(); if (path) CoTaskMemFree(path); if (uri) CoTaskMemFree(uri); return; }
    char* pathU8 = pathBufs;
    char* uriU8 = pathBufs + 1024;
    char* finalPath = pathBufs + 3072;
    pathU8[0] = uriU8[0] = finalPath[0] = 0;
    if (path) { char* s = wideDup(path); if (s) { copyA(pathU8, s, 1024); GlobalFree(s); } }
    if (uri) { char* s = wideDup(uri); if (s) { copyA(uriU8, s, 2048); GlobalFree(s); } }
    int dlH = createDownloadObj(u);
    DownloadObj* o = getDownload(dlH);
    if (o) {
        copyA(o->uri, uriU8, sizeof(o->uri));
        copyA(o->path, pathU8, sizeof(o->path));
        if (op) { o->op = op; op = nullptr; /* transfer ref */ o->state = COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS; }
        downloadRefresh(o);
        fireBrowserObjSyncEv(u, EV_DL_READY, dlH);
        o = getDownload(dlH);
        const char* dlDir = u->propStr[P_DLDIR];
        finalPath[0] = 0;
        if (o && o->pathSet && o->path[0]) copyA(finalPath, o->path, 1024);
        else if (dlDir[0]) {
            copyA(finalPath, dlDir, 1024);
            int fl = cLenA(finalPath);
            if (fl > 0 && finalPath[fl - 1] != '\\' && finalPath[fl - 1] != '/') catA(finalPath, "\\", 1024);
            const char* base = pathU8[0] ? pathU8 : (uriU8[0] ? uriU8 : "download.bin");
            const char* slash = base;
            for (const char* q = base; *q; q++) if (*q == '\\' || *q == '/') slash = q + 1;
            catA(finalPath, slash[0] ? slash : "download.bin", 1024);
            wchar_t* wdir = utf8Dup(dlDir);
            if (wdir) { createDirRecursive(wdir); GlobalFree(wdir); }
        } else if (pathU8[0]) {
            copyA(finalPath, pathU8, 1024);
        }
        if (o) copyA(o->path, finalPath, sizeof(o->path));
        BOOL canceled = o && o->canceled;
        if (canceled) {
            args->put_Cancel(TRUE);
            releaseHandle(dlH);
        } else {
            if (finalPath[0]) {
                wchar_t* wfull = utf8Dup(finalPath);
                if (wfull) { args->put_ResultFilePath(wfull); args->put_Handled(TRUE); GlobalFree(wfull); }
            }
            fireBrowserTextText(u, EV_DL_START, finalPath, uriU8);
            if (o && o->op) {
                int oi = g_downloads.indexOf(o);
                if (oi >= 0 && g_dlStateH.ensureSlot(oi) && g_dlBytesH.ensureSlot(oi)) {
                    new (&g_dlStateH[oi]) DownloadStateHandler(dlH);
                    new (&g_dlBytesH[oi]) DownloadBytesHandler(dlH);
                    EventRegistrationToken tok; tok.value = 0;
                    o->op->add_StateChanged(&g_dlStateH[oi], &tok);
                    o->op->add_BytesReceivedChanged(&g_dlBytesH[oi], &tok);
                }
            } else if (dlH) releaseHandle(dlH);
        }
    } else {
        if (op) op->Release();
    }
    GlobalFree(pathBufs);
    if (path) CoTaskMemFree(path);
    if (uri) CoTaskMemFree(uri);
}

// ---------------------------------------------------------------------------
// task launchers used by commands
// ---------------------------------------------------------------------------
static Task* startExecuteScript(Unit* u, const char* script, BOOL fireEvent, BOOL freeOnDone) {
    if (!u || !u->ready || !u->wv) return nullptr;
    wchar_t* ws = utf8Dup(script ? script : "");
    if (!ws) return nullptr;
    Task* t = taskAlloc(u, TK_SCRIPT, fireEvent, freeOnDone);
    if (!t) { GlobalFree(ws); return nullptr; }
    ScriptDoneHandler* h = wvHeapHandler<ScriptDoneHandler>(t);
    HRESULT hr = h ? u->wv->ExecuteScript(ws, h) : E_OUTOFMEMORY;
    if (h) h->Release();
    GlobalFree(ws);
    if (FAILED(hr)) { logHr("ExecuteScript", hr); taskFree(t); return nullptr; }
    return t;
}
static BOOL execScriptWaitStr(Unit* u, const char* script, int timeoutMs, char* out, int outCap) {
    if (out && outCap > 0) out[0] = 0;
    Task* t = startExecuteScript(u, script, FALSE, FALSE);
    if (!t) return FALSE;
    BOOL ok = pumpWait(t, timeoutMs);
    BOOL success = ok && t->success;
    if (out && outCap > 0 && t->result) copyA(out, t->result, outCap);
    taskFree(t);
    return success;
}
static BOOL startCaptureTask(Unit* u, const char* path) {
    if (!u || !u->ready || !u->wv) return FALSE;
    Task* t = taskAlloc(u, TK_CAPTURE, FALSE, FALSE);
    if (!t) return FALSE;
    copyA(t->path, path, 1024);
    IStream* st = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &st)) || !st) { taskFree(t); return FALSE; }
    t->stream = st; // stream ownership transferred (refcount 1)
    CaptureDoneHandler* h = wvHeapHandler<CaptureDoneHandler>(t);
    HRESULT hr = h ? u->wv->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, st, h) : E_OUTOFMEMORY;
    if (h) h->Release();
    if (FAILED(hr)) { logHr("CapturePreview", hr); taskFree(t); return FALSE; }
    return TRUE;
}
static BOOL startPdfTask(Unit* u, const char* path) {
    if (!u || !u->ready || !u->wv) return FALSE;
    ICoreWebView2_7* w7 = nullptr;
    if (FAILED(u->wv->QueryInterface(__uuidof(ICoreWebView2_7), (void**)&w7)) || !w7) { logLine("[wv2] QI ICoreWebView2_7 failed"); return FALSE; }
    Task* t = taskAlloc(u, TK_PDF, FALSE, FALSE);
    if (!t) { w7->Release(); return FALSE; }
    copyA(t->path, path, 1024);
    wchar_t* wp = utf8Dup(path);
    PdfDoneHandler* h = wvHeapHandler<PdfDoneHandler>(t);
    HRESULT hr = (wp && h) ? w7->PrintToPdf(wp, nullptr, h) : E_FAIL;
    if (h) h->Release();
    if (wp) GlobalFree(wp);
    w7->Release();
    if (FAILED(hr)) { logHr("PrintToPdf", hr); taskFree(t); return FALSE; }
    return TRUE;
}
static Task* startCdpTask(Unit* u, const char* method, const char* params, BOOL fireEvent, BOOL freeOnDone) {
    if (!u || !u->ready || !u->wv) return nullptr;
    Task* t = taskAlloc(u, TK_CDP, fireEvent, freeOnDone);
    if (!t) return nullptr;
    wchar_t* wm = utf8Dup(method);
    wchar_t* wp = utf8Dup(params && params[0] ? params : "{}");
    CdpDoneHandler* h = wvHeapHandler<CdpDoneHandler>(t);
    HRESULT hr = (wm && wp && h) ? u->wv->CallDevToolsProtocolMethod(wm, wp, h) : E_FAIL;
    if (h) h->Release();
    if (wm) GlobalFree(wm);
    if (wp) GlobalFree(wp);
    if (FAILED(hr)) { logHr("CallCDP", hr); taskFree(t); return nullptr; }
    return t;
}
static void wvApplyCacheDisable(Unit* u) {
    if (!u || !u->ready || !u->wv) return;
    BOOL disable = (u->cfgDisableCache || u->cfgCacheMode == 3) ? TRUE : FALSE;
    startCdpTask(u, "Network.setCacheDisabled", disable ? "{\"cacheDisabled\":true}" : "{\"cacheDisabled\":false}", FALSE, TRUE);
}
static ICoreWebView2CookieManager* getCookieManager(Unit* u) {
    if (!u || !u->wv) return nullptr;
    ICoreWebView2_2* w2 = nullptr;
    if (FAILED(u->wv->QueryInterface(__uuidof(ICoreWebView2_2), (void**)&w2)) || !w2) return nullptr;
    ICoreWebView2CookieManager* cm = nullptr;
    w2->get_CookieManager(&cm);
    w2->Release();
    return cm;
}
