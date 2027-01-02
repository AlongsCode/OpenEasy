// auto-split from wv_events.inc v4.10
// wv_events.inc - COM handlers and WebView2 event wiring (v4)
static void fireIntEv(Unit* u, int evt, long long n) { long long nums[1] = { n }; int kinds[1] = { 1 }; fireEvent(u, evt, 1, nullptr, nums, kinds); }
static void fireBoolEv(Unit* u, int evt, BOOL b) { long long nums[1] = { b ? 1 : 0 }; int kinds[1] = { 2 }; fireEvent(u, evt, 1, nullptr, nums, kinds); }
static void wvHandleDownloadStarting(Unit* u, ICoreWebView2DownloadStartingEventArgs* args);
static void wvOnControllerReady(Unit* u, HRESULT hr, ICoreWebView2Controller* ctrl);
static void ensureEvHandlers(Unit* u);
static void wvRegisterEnvEvents(ICoreWebView2Environment* env);
static void wvRegisterControllerEvents(Unit* u);

template <class I>
struct HandlerBase : public I {
    LONG refs;
    Unit* u;
    BOOL heap;
    HandlerBase(Unit* un = nullptr) : refs(1), u(un), heap(FALSE) {}
    void markHeap() { heap = TRUE; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(I)) { *ppv = static_cast<I*>(this); AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&refs);
        if (r <= 0) {
            if (heap) { heap = FALSE; GlobalFree(this); return 0; }
            refs = 1; return 0;
        }
        return (ULONG)r;
    }
};
template <class T, class... A>
static T* wvHeapHandler(A... a) {
    T* h = (T*)GlobalAlloc(GPTR, (SIZE_T)sizeof(T));
    if (h) { new (h) T(a...); h->markHeap(); }
    return h;
}

static void releaseOneHandleHook(void* arg) { int h = (int)(intptr_t)arg; if (h) releaseHandle(h); }

// local firing helpers ------------------------------------------------------
static void fireBrowserIntInt(Unit* u, int evt, long long a, long long b) {
    uintptr_t objs[3] = { (uintptr_t)u, 0, 0 }; int kinds[3] = { 3, 1, 1 }; long long nums[3] = { 0, a, b };
    fireEventHookEx(u, evt, 3, nullptr, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserIntIntInt(Unit* u, int evt, long long a, long long b, long long c) {
    uintptr_t objs[4] = { (uintptr_t)u, 0, 0, 0 }; int kinds[4] = { 3, 1, 1, 1 }; long long nums[4] = { 0, a, b, c };
    fireEventHookEx(u, evt, 4, nullptr, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserIntIntIntText(Unit* u, int evt, long long a, long long b, long long c, const char* text) {
    uintptr_t objs[5] = { (uintptr_t)u, 0, 0, 0, 0 }; int kinds[5] = { 3, 1, 1, 1, 0 };
    long long nums[5] = { 0, a, b, c, 0 }; const char* t[5] = { nullptr, nullptr, nullptr, nullptr, text };
    fireEventHookEx(u, evt, 5, t, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserBoolBoolBool(Unit* u, int evt, BOOL a, BOOL b, BOOL c) {
    uintptr_t objs[4] = { (uintptr_t)u, 0, 0, 0 }; int kinds[4] = { 3, 2, 2, 2 };
    long long nums[4] = { 0, a ? 1 : 0, b ? 1 : 0, c ? 1 : 0 };
    fireEventHookEx(u, evt, 4, nullptr, nums, kinds, objs, nullptr, nullptr);
}
static void fireLoadError(Unit* u, int frameH, long long err, const char* url, const char* text) {
    uintptr_t objs[4] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH, 0, 0 };
    int kinds[4] = { 3, 3, 1, 0 };
    long long nums[4] = { 0, 0, err, 0 };
    const char* t[4] = { nullptr, nullptr, nullptr, url };
    // event args: browser, frame, errorCode, failedUrl, errorText
    int ak[5] = { 3, 3, 1, 0, 0 }; uintptr_t ao[5] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH, 0, 0, 0 };
    long long an[5] = { 0, 0, err, 0, 0 }; const char* at[5] = { nullptr, nullptr, nullptr, url, text };
    (void)kinds; (void)nums; (void)t;
    fireEventHookEx(u, EV_LOAD_ERROR, 5, at, an, ak, ao, nullptr, nullptr);
}
static void fireFrameHook(Unit* u, int evt, int frameH, void (*hook)(void*), void* hookArg) {
    uintptr_t objs[2] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH }; int kinds[2] = { 3, 3 };
    fireEventHookEx(u, evt, 2, nullptr, nullptr, kinds, objs, hook, hookArg);
}
static const char* webErrorText(int st) {
    switch (st) {
    case COREWEBVIEW2_WEB_ERROR_STATUS_DISCONNECTED: return "网络已断开";
    case COREWEBVIEW2_WEB_ERROR_STATUS_CANNOT_CONNECT: return "无法连接";
    case COREWEBVIEW2_WEB_ERROR_STATUS_HOST_NAME_NOT_RESOLVED: return "无法解析主机名";
    case COREWEBVIEW2_WEB_ERROR_STATUS_TIMEOUT: return "请求超时";
    case COREWEBVIEW2_WEB_ERROR_STATUS_SERVER_UNREACHABLE: return "服务器不可达";
    case COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED: return "操作已取消";
    case COREWEBVIEW2_WEB_ERROR_STATUS_REDIRECT_FAILED: return "重定向失败";
    case COREWEBVIEW2_WEB_ERROR_STATUS_UNEXPECTED_ERROR: return "未知错误";
    case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_COMMON_NAME_IS_INCORRECT: return "证书名称错误";
    case COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_EXPIRED: return "证书已过期";
    default: return "加载失败";
    }
}
static void fireLoadingState(Unit* u) {
    if (!u || !u->wv) return;
    BOOL cb = FALSE, cf = FALSE;
    u->wv->get_CanGoBack(&cb);
    u->wv->get_CanGoForward(&cf);
    fireBrowserBoolBoolBool(u, EV_LOADING_STATE, u->loading, cb, cf);
}

static const char* permissionKindText(int kind) {
    switch (kind) {
    case COREWEBVIEW2_PERMISSION_KIND_MICROPHONE: return "麦克风";
    case COREWEBVIEW2_PERMISSION_KIND_CAMERA: return "摄像头";
    case COREWEBVIEW2_PERMISSION_KIND_GEOLOCATION: return "地理位置";
    case COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS: return "通知";
    case COREWEBVIEW2_PERMISSION_KIND_CLIPBOARD_READ: return "读取剪贴板";
    case COREWEBVIEW2_PERMISSION_KIND_MULTIPLE_AUTOMATIC_DOWNLOADS: return "自动下载";
    case COREWEBVIEW2_PERMISSION_KIND_FILE_READ_WRITE: return "文件读写";
    case COREWEBVIEW2_PERMISSION_KIND_AUTOPLAY: return "自动播放";
    default: return "未知权限";
    }
}
static const char* scriptDialogKindText(int kind) {
    switch (kind) {
    case COREWEBVIEW2_SCRIPT_DIALOG_KIND_ALERT: return "alert";
    case COREWEBVIEW2_SCRIPT_DIALOG_KIND_CONFIRM: return "confirm";
    case COREWEBVIEW2_SCRIPT_DIALOG_KIND_PROMPT: return "prompt";
    case COREWEBVIEW2_SCRIPT_DIALOG_KIND_BEFOREUNLOAD: return "beforeunload";
    default: return "unknown";
    }
}

// frame navigation script helper -------------------------------------------
static BOOL frameExecuteScript(Unit* u, ICoreWebView2Frame* frame, const char* script) {
    if (!frame || !script) return FALSE;
    ComRef<ICoreWebView2Frame2> f2;
    if (FAILED(frame->QueryInterface(__uuidof(ICoreWebView2Frame2), (void**)f2.addr())) || !f2) return FALSE;
    wchar_t* ws = utf8Dup(script);
    HRESULT hr = ws ? f2->ExecuteScript(ws, nullptr) : E_FAIL;
    if (ws) GlobalFree(ws);
    (void)u;
    return SUCCEEDED(hr);
}
static BOOL frameNavigateUrl(FrameObj* f, const char* url) {
    if (!f || !f->frame || !url || !url[0]) return FALSE;
    SB sb; sbInit(&sb);
    sbApp(&sb, "location.href=\""); sbJsonEsc(&sb, url); sbApp(&sb, "\"");
    BOOL ok = frameExecuteScript(f->u, f->frame, sb.p ? sb.p : "");
    sbFree(&sb);
    return ok;
}

// response body fetch handler -------------------------------------------------
struct ResponseContentFetch { BOOL used; BOOL done; BOOL ok; char* data; int len; };
struct ResponseContentHandler : HandlerBase<ICoreWebView2WebResourceResponseViewGetContentCompletedHandler> {
    ResponseContentFetch* f;
    ResponseContentHandler(ResponseContentFetch* ff = nullptr) : HandlerBase<ICoreWebView2WebResourceResponseViewGetContentCompletedHandler>(nullptr), f(ff) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, IStream* content) override {
        ResponseContentFetch* ff = f;
        if (!ff) return S_OK;
        ff->ok = SUCCEEDED(hr);
        if (ff->ok && content) {
            const int cap = 8 * 1024 * 1024;
            char* buf = (char*)GlobalAlloc(GPTR, (SIZE_T)cap);
            if (buf) {
                LARGE_INTEGER zero; zero.QuadPart = 0;
                content->Seek(zero, STREAM_SEEK_SET, nullptr);
                int total = 0;
                while (total < cap - 1) {
                    ULONG n = 0;
                    if (FAILED(content->Read(buf + total, (ULONG)(cap - 1 - total), &n)) || n == 0) break;
                    total += (int)n;
                }
                buf[total] = 0;
                ff->data = buf; ff->len = total;
            }
        }
        ff->done = TRUE;
        return S_OK;
    }
};
static WvPool<ResponseContentFetch> g_respContentF;
static WvPool<ResponseContentHandler> g_respContentH;
static void responseFetchBodySync(ResponseObj* r, int timeoutMs) {
    if (!r || r->bodyFetched) return;
    r->bodyFetched = TRUE;
    if (!r->wrView) return;
    int slot = -1;
    for (int i = 0; i < g_respContentF.cap(); i++) {
        ResponseContentFetch* c = g_respContentF.at(i);
        if (c->used && c->done) {
            if (c->data) { GlobalFree(c->data); c->data = nullptr; }
            zeroBytes(c, (unsigned)sizeof(ResponseContentFetch));
        }
        if (!c->used && slot < 0) slot = i;
    }
    if (slot < 0) {
        slot = g_respContentF.cap();
        if (!g_respContentF.ensureSlot(slot) || !g_respContentH.ensureSlot(slot)) return;
    }
    ResponseContentFetch* f = &g_respContentF[slot];
    zeroBytes(f, (unsigned)sizeof(ResponseContentFetch));
    f->used = TRUE;
    new (&g_respContentH[slot]) ResponseContentHandler(f);
    HRESULT hr = r->wrView->GetContent(&g_respContentH[slot]);
    g_respContentH[slot].Release();
    if (FAILED(hr)) { zeroBytes(f, (unsigned)sizeof(ResponseContentFetch)); return; }
    DWORD start = GetTickCount();
    while (!f->done) {
        DWORD elapsed = (DWORD)(GetTickCount() - start);
        if (elapsed >= (DWORD)timeoutMs) break;
        DWORD rr = wvWaitPump(nullptr, (DWORD)timeoutMs - elapsed);
        if (rr == WAIT_TIMEOUT || rr == WAIT_FAILED) break;
    }
    if (f->done) {
        if (f->ok && f->data) responseStoreBody(r, f->data, f->len);
        zeroBytes(f, (unsigned)sizeof(ResponseContentFetch));
    }
}

// ---------------------------------------------------------------------------
// frame event handlers (per FrameObj slot)
// ---------------------------------------------------------------------------
static void frameOnNavStart(int frameH, ICoreWebView2Frame* sender, ICoreWebView2NavigationStartingEventArgs* args);
static void frameOnNavDone(int frameH, ICoreWebView2Frame* sender, ICoreWebView2NavigationCompletedEventArgs* args);
static void frameOnDestroyed(int frameH);

struct FrameEv {
    struct DestroyedHandler : HandlerBase<ICoreWebView2FrameDestroyedEventHandler> {
        int frameH;
        DestroyedHandler(int h = 0, Unit* un = nullptr) : HandlerBase<ICoreWebView2FrameDestroyedEventHandler>(un), frameH(h) {}
        HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Frame* sender, IUnknown* args) override { (void)sender; (void)args; frameOnDestroyed(frameH); return S_OK; }
    } destroyed;
    struct NavStartHandler : HandlerBase<ICoreWebView2FrameNavigationStartingEventHandler> {
        int frameH;
        NavStartHandler(int h = 0, Unit* un = nullptr) : HandlerBase<ICoreWebView2FrameNavigationStartingEventHandler>(un), frameH(h) {}
        HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Frame* sender, ICoreWebView2NavigationStartingEventArgs* args) override { frameOnNavStart(frameH, sender, args); return S_OK; }
    } navStart;
    struct NavDoneHandler : HandlerBase<ICoreWebView2FrameNavigationCompletedEventHandler> {
        int frameH;
        NavDoneHandler(int h = 0, Unit* un = nullptr) : HandlerBase<ICoreWebView2FrameNavigationCompletedEventHandler>(un), frameH(h) {}
        HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Frame* sender, ICoreWebView2NavigationCompletedEventArgs* args) override { frameOnNavDone(frameH, sender, args); return S_OK; }
    } navDone;
    struct DomHandler : HandlerBase<ICoreWebView2FrameDOMContentLoadedEventHandler> {
        int frameH;
        DomHandler(int h = 0, Unit* un = nullptr) : HandlerBase<ICoreWebView2FrameDOMContentLoadedEventHandler>(un), frameH(h) {}
        HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Frame* sender, ICoreWebView2DOMContentLoadedEventArgs* args) override {
            (void)sender; (void)args;
            FrameObj* f = getFrame(frameH);
            if (f && f->u) fireBrowserFrameH(f->u, EV_FRAME_DOM_READY, frameH);
            return S_OK;
        }
    } dom;
    struct MsgHandler : HandlerBase<ICoreWebView2FrameWebMessageReceivedEventHandler> {
        int frameH;
        MsgHandler(int h = 0, Unit* un = nullptr) : HandlerBase<ICoreWebView2FrameWebMessageReceivedEventHandler>(un), frameH(h) {}
        HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Frame* sender, ICoreWebView2WebMessageReceivedEventArgs* args) override {
            (void)sender;
            FrameObj* f = getFrame(frameH);
            if (!f || !f->u || !args) return S_OK;
            LPWSTR str = nullptr;
            if (SUCCEEDED(args->TryGetWebMessageAsString(&str)) && str) {
                char* s = wideDup(str);
                if (s) { fireBrowserFrameTextH(f->u, EV_FRAME_MESSAGE, frameH, s); GlobalFree(s); }
                CoTaskMemFree(str);
                return S_OK;
            }
            LPWSTR json = nullptr;
            if (SUCCEEDED(args->get_WebMessageAsJson(&json)) && json) {
                char* s = wideDup(json);
                if (s) { fireBrowserFrameTextH(f->u, EV_FRAME_MESSAGE, frameH, s); GlobalFree(s); }
                CoTaskMemFree(json);
            }
            return S_OK;
        }
    } msg;
};
static WvPool<FrameEv, 32> g_frameEv;

static void registerFrameEvents(Unit* u, FrameObj* f, ICoreWebView2Frame* frame) {
    if (!u || !f || !frame) return;
    int idx = g_frames.indexOf(f);
    if (idx < 0 || !g_frameEv.ensureSlot(idx)) return;
    int frameH = f->handle;
    new (&g_frameEv[idx].destroyed) FrameEv::DestroyedHandler(frameH, u);
    new (&g_frameEv[idx].navStart) FrameEv::NavStartHandler(frameH, u);
    new (&g_frameEv[idx].navDone) FrameEv::NavDoneHandler(frameH, u);
    new (&g_frameEv[idx].dom) FrameEv::DomHandler(frameH, u);
    new (&g_frameEv[idx].msg) FrameEv::MsgHandler(frameH, u);
    EventRegistrationToken tok; tok.value = 0;
    frame->add_Destroyed(&g_frameEv[idx].destroyed, &tok);
    ComRef<ICoreWebView2Frame2> f2;
    if (SUCCEEDED(frame->QueryInterface(__uuidof(ICoreWebView2Frame2), (void**)f2.addr())) && f2) {
        f2->add_NavigationStarting(&g_frameEv[idx].navStart, &tok);
        f2->add_NavigationCompleted(&g_frameEv[idx].navDone, &tok);
        f2->add_DOMContentLoaded(&g_frameEv[idx].dom, &tok);
        f2->add_WebMessageReceived(&g_frameEv[idx].msg, &tok);
    }
}
static void frameOnDestroyed(int frameH) {
    FrameObj* f = getFrame(frameH);
    if (!f) return;
    Unit* u = f->u;
    f->destroyed = TRUE;
    if (f->pendingReqHandle) { releaseHandle(f->pendingReqHandle); f->pendingReqHandle = 0; }
    if (u && u->used && !u->design) fireFrameHook(u, EV_FRAME_DESTROYED, frameH, releaseOneHandleHook, (void*)(intptr_t)frameH);
    else releaseHandle(frameH);
}
static void frameOnNavStart(int frameH, ICoreWebView2Frame* sender, ICoreWebView2NavigationStartingEventArgs* args) {
    (void)sender;
    FrameObj* f = getFrame(frameH);
    if (!f || !f->u || !args || f->destroyed) return;
    Unit* u = f->u;
    if (u->design) return;
    LPWSTR uri = nullptr; char url[1024]; url[0] = 0;
    if (SUCCEEDED(args->get_Uri(&uri)) && uri) { char* s = wideDup(uri); if (s) { copyA(url, s, 1024); GlobalFree(s); } CoTaskMemFree(uri); }
    if (url[0]) copyA(f->url, url, 1024);
    BOOL userGesture = FALSE, isRedirect = FALSE; UINT64 navId = 0;
    args->get_IsUserInitiated(&userGesture); args->get_IsRedirected(&isRedirect); args->get_NavigationId(&navId);
    int reqH = createRequestObj(u, REQ_KIND_NAV);
    RequestObj* r = getRequest(reqH);
    if (r) {
        copyA(r->url, url, 2048); copyA(r->method, "GET", 32);
        r->userGesture = userGesture; r->isRedirect = isRedirect;
        ComRef<ICoreWebView2HttpRequestHeaders> hh;
        if (SUCCEEDED(args->get_RequestHeaders(hh.addr())) && hh) { headersFromRequest(hh.get(), r->headers, sizeof(r->headers)); }
    }
    if (f->pendingReqHandle) releaseHandle(f->pendingReqHandle);
    f->pendingReqHandle = reqH;
    if (reqH) fireBrowserFrameReqSyncH(u, EV_FRAME_NAV_START, frameH, reqH);
    r = getRequest(reqH);
    if (r && r->redirectUrl[0]) {
        args->put_Cancel(TRUE);
        frameNavigateUrl(f, r->redirectUrl);
    } else if (r && r->canceled) {
        args->put_Cancel(TRUE);
    }
}
static void frameOnNavDone(int frameH, ICoreWebView2Frame* sender, ICoreWebView2NavigationCompletedEventArgs* args) {
    (void)sender;
    FrameObj* f = getFrame(frameH);
    if (!f || !f->u || !args) return;
    Unit* u = f->u;
    BOOL ok = FALSE; COREWEBVIEW2_WEB_ERROR_STATUS st = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
    args->get_IsSuccess(&ok); args->get_WebErrorStatus(&st);
    int reqH = f->pendingReqHandle; f->pendingReqHandle = 0;
    fireBrowserFrameReqDoneH(u, EV_FRAME_NAV_DONE, frameH, reqH, ok, (long long)st, releaseOneHandleHook, (void*)(intptr_t)reqH);
    fireLoadingState(u);
}

