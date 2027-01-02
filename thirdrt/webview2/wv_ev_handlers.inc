// auto-split from wv_events.inc v4.10
// ---------------------------------------------------------------------------
// COM event handlers
// ---------------------------------------------------------------------------
struct CtrlHandler : HandlerBase<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler> {
    CtrlHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Controller* ctrl) override {
        wvOnControllerReady(u, hr, ctrl);
        return S_OK;
    }
};
static void resourceOnRequested(Unit* u, ICoreWebView2WebResourceRequestedEventArgs* args);
static void resourceOnResponseReceived(Unit* u, ICoreWebView2WebResourceResponseReceivedEventArgs* args);
static void resourceApplyRules(Unit* u);

struct NavStartHandler : HandlerBase<ICoreWebView2NavigationStartingEventHandler> {
    NavStartHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2NavigationStartingEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2NavigationStartingEventArgs* args) override {
        (void)sender;
        if (!u || u->design) return S_OK;
        u->loading = TRUE;
        LPWSTR uri = nullptr;
        char url[1024]; url[0] = 0;
        if (args && SUCCEEDED(args->get_Uri(&uri)) && uri) {
            char* s = wideDup(uri); if (s) { copyA(url, s, 1024); GlobalFree(s); }
            CoTaskMemFree(uri);
        }
        int navPolicy = appCheckNavigationPolicy(u, url);
        if (navPolicy != 0) {
            if (args) args->put_Cancel(TRUE);
            if (navPolicy == 2 && url[0]) {
                wchar_t* wu = utf8Dup(url);
                if (wu) { ShellExecuteW(nullptr, L"open", wu, nullptr, nullptr, SW_SHOWNORMAL); GlobalFree(wu); }
            }
            u->loading = FALSE;
            return S_OK;
        }
        if (url[0]) { copyA(u->curUrl, url, 1024); copyA(u->propStr[P_URL], url, 512); }
        BOOL userGesture = FALSE, isRedirect = FALSE;
        UINT64 navId = 0;
        if (args) { args->get_IsUserInitiated(&userGesture); args->get_IsRedirected(&isRedirect); args->get_NavigationId(&navId); }
        int reqH = createRequestObj(u, REQ_KIND_NAV);
        RequestObj* r = getRequest(reqH);
        if (r) {
            copyA(r->url, url, 2048);
            copyA(r->method, "GET", 32);
            r->userGesture = userGesture; r->isRedirect = isRedirect;
            ComRef<ICoreWebView2HttpRequestHeaders> hh;
            if (args && SUCCEEDED(args->get_RequestHeaders(hh.addr())) && hh) { headersFromRequest(hh.get(), r->headers, sizeof(r->headers)); }
        }
        if (reqH) navMapAdd(u, (long long)navId, reqH);
        if (reqH) fireBrowserFrameReqSync(u, EV_NAV_START, reqH);
        fireLoadingState(u);
        r = getRequest(reqH);
        if (r && r->redirectUrl[0] && args) {
            args->put_Cancel(TRUE);
            copyA(u->pendingRedirect, r->redirectUrl, 1024);
            u->loading = FALSE;
        } else if (r && r->canceled && args) {
            args->put_Cancel(TRUE);
            u->loading = FALSE;
        }
        return S_OK;
    }
};
struct NavDoneHandler : HandlerBase<ICoreWebView2NavigationCompletedEventHandler> {
    NavDoneHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2NavigationCompletedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2NavigationCompletedEventArgs* args) override {
        (void)sender;
        if (!u || u->design) return S_OK;
        BOOL ok = FALSE; COREWEBVIEW2_WEB_ERROR_STATUS st = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN; UINT64 navId = 0;
        if (args) { args->get_IsSuccess(&ok); args->get_WebErrorStatus(&st); args->get_NavigationId(&navId); }
        int httpStatus = 0;
        if (args) {
            ComRef<ICoreWebView2NavigationCompletedEventArgs2> a2;
            if (SUCCEEDED(args->QueryInterface(__uuidof(ICoreWebView2NavigationCompletedEventArgs2), (void**)a2.addr())) && a2) {
                a2->get_HttpStatusCode(&httpStatus);
            }
        }
        u->loading = FALSE;
        int reqH = navMapTake(u, (long long)navId, TRUE);
        fireBrowserNavDoneH(u, EV_NAV_DONE, wvMainFrameHandle(u), reqH, ok, (long long)st, (long long)httpStatus, releaseOneHandleHook, (void*)(intptr_t)reqH);
        if (!ok) fireLoadError(u, wvMainFrameHandle(u), (long long)st, u->curUrl, webErrorText((int)st));
        fireLoadingState(u);
        if (u->pendingRedirect[0]) {
            copyA(u->pendingUrl, u->pendingRedirect, 1024);
            u->pendingRedirect[0] = 0;
            if (u->hwnd) SetTimer(u->hwnd, 9, 10, nullptr);
        }
        return S_OK;
    }
};
struct ContentLoadingHandler : HandlerBase<ICoreWebView2ContentLoadingEventHandler> {
    ContentLoadingHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2ContentLoadingEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2ContentLoadingEventArgs* args) override {
        (void)sender; (void)args;
        if (u && !u->design) { fireBrowserFrameH(u, EV_CONTENT_LOADING, wvMainFrameHandle(u)); fireLoadingState(u); }
        return S_OK;
    }
};
struct HistoryChangedHandler : HandlerBase<ICoreWebView2HistoryChangedEventHandler> {
    HistoryChangedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2HistoryChangedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, IUnknown* args) override {
        (void)sender; (void)args;
        if (u && !u->design) { fireBrowserOnly(u, EV_HISTORY_CHANGED); fireLoadingState(u); }
        return S_OK;
    }
};
struct DomReadyHandler : HandlerBase<ICoreWebView2DOMContentLoadedEventHandler> {
    DomReadyHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2DOMContentLoadedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2DOMContentLoadedEventArgs* args) override {
        (void)sender; (void)args;
        if (u) fireBrowserFrame(u, EV_DOM_READY);
        return S_OK;
    }
};
struct SourceChangedHandler : HandlerBase<ICoreWebView2SourceChangedEventHandler> {
    SourceChangedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2SourceChangedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2SourceChangedEventArgs* args) override {
        (void)sender; (void)args;
        if (u && u->wv) {
            LPWSTR src = nullptr;
            if (SUCCEEDED(u->wv->get_Source(&src)) && src) {
                char* s = wideDup(src);
                if (s) { copyA(u->curUrl, s, 1024); copyA(u->propStr[P_URL], s, 512); fireBrowserFrameText(u, EV_URL_CHANGED, u->curUrl); GlobalFree(s); }
                CoTaskMemFree(src);
            }
        }
        return S_OK;
    }
};
struct TitleChangedHandler : HandlerBase<ICoreWebView2DocumentTitleChangedEventHandler> {
    TitleChangedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2DocumentTitleChangedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, IUnknown* args) override {
        (void)sender; (void)args;
        if (u && u->wv) {
            LPWSTR t = nullptr;
            if (SUCCEEDED(u->wv->get_DocumentTitle(&t)) && t) {
                char* s = wideDup(t);
                if (s) { copyA(u->curTitle, s, 512); fireBrowserText(u, EV_TITLE_CHANGED, u->curTitle); GlobalFree(s); }
                CoTaskMemFree(t);
            }
        }
        return S_OK;
    }
};
static void buildWindowFeaturesJson(ICoreWebView2WindowFeatures* wf, char* out, int cap) {
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!wf) { copyA(out, "{}", cap); return; }
    BOOL hasPos = FALSE, hasSize = FALSE, menu = FALSE, status = FALSE, toolbar = FALSE, scroll = FALSE;
    UINT32 left = 0, top = 0, width = 0, height = 0;
    wf->get_HasPosition(&hasPos); wf->get_HasSize(&hasSize);
    wf->get_Left(&left); wf->get_Top(&top); wf->get_Height(&height); wf->get_Width(&width);
    wf->get_ShouldDisplayMenuBar(&menu); wf->get_ShouldDisplayStatus(&status);
    wf->get_ShouldDisplayToolbar(&toolbar); wf->get_ShouldDisplayScrollBars(&scroll);
    SB sb; sbInit(&sb);
    sbApp(&sb, "{\"hasPosition\":"); sbApp(&sb, hasPos ? "true" : "false");
    sbApp(&sb, ",\"hasSize\":"); sbApp(&sb, hasSize ? "true" : "false");
    sbApp(&sb, ",\"left\":"); char nb[32]; int n = 0; UINT32 v = left; do { nb[n++] = (char)('0' + (v % 10)); v /= 10; } while (v); while (n) sbCh(&sb, nb[--n]);
    sbApp(&sb, ",\"top\":"); n = 0; v = top; do { nb[n++] = (char)('0' + (v % 10)); v /= 10; } while (v); while (n) sbCh(&sb, nb[--n]);
    sbApp(&sb, ",\"width\":"); n = 0; v = width; do { nb[n++] = (char)('0' + (v % 10)); v /= 10; } while (v); while (n) sbCh(&sb, nb[--n]);
    sbApp(&sb, ",\"height\":"); n = 0; v = height; do { nb[n++] = (char)('0' + (v % 10)); v /= 10; } while (v); while (n) sbCh(&sb, nb[--n]);
    sbApp(&sb, ",\"menuBar\":"); sbApp(&sb, menu ? "true" : "false");
    sbApp(&sb, ",\"statusBar\":"); sbApp(&sb, status ? "true" : "false");
    sbApp(&sb, ",\"toolbar\":"); sbApp(&sb, toolbar ? "true" : "false");
    sbApp(&sb, ",\"scrollBars\":"); sbApp(&sb, scroll ? "true" : "false");
    sbCh(&sb, '}');
    copyA(out, sb.p ? sb.p : "{}", cap);
    sbFree(&sb);
}
struct NewWindowHandler : HandlerBase<ICoreWebView2NewWindowRequestedEventHandler> {
    NewWindowHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2NewWindowRequestedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2NewWindowRequestedEventArgs* args) override {
        (void)sender;
        if (!u || !args) return S_OK;
        int h = createNewWindowObj(u);
        NewWindowObj* o = getNewWindow(h);
        if (!o) return S_OK;
        LPWSTR uri = nullptr;
        if (SUCCEEDED(args->get_Uri(&uri)) && uri) { char* s = wideDup(uri); if (s) { copyA(o->uri, s, sizeof(o->uri)); GlobalFree(s); } CoTaskMemFree(uri); }
        BOOL userInit = FALSE; args->get_IsUserInitiated(&userInit);
        o->userInitiated = userInit;
        ComRef<ICoreWebView2WindowFeatures> wf;
        if (SUCCEEDED(args->get_WindowFeatures(wf.addr())) && wf) { buildWindowFeaturesJson(wf.get(), o->features, sizeof(o->features)); }
        else copyA(o->features, "{}", sizeof(o->features));
        fireBrowserObjSyncEv(u, EV_NEW_WINDOW, h);
        o = getNewWindow(h);
        const char* url = (o && o->uri[0]) ? o->uri : "";
        int action = o ? o->action : 0;
        if (action == 0) {
            const char* mode = u->propStr[P_NEWWIN];
            if (strEq(mode, "系统浏览器打开")) action = 3;
            else if (strEq(mode, "阻止")) action = 1;
            else action = 2;
        }
        if (action == 1) {
            args->put_Handled(TRUE);
        } else if (action == 2) {
            args->put_Handled(TRUE);
            if (url[0]) { copyA(u->pendingUrl, url, 1024); if (u->hwnd) SetTimer(u->hwnd, 9, 10, nullptr); }
        } else if (action == 3) {
            wchar_t* w = utf8Dup(url);
            if (w) { ShellExecuteW(nullptr, L"open", w, nullptr, nullptr, SW_SHOWNORMAL); GlobalFree(w); }
            args->put_Handled(TRUE);
        } else if (action == 4) {
            Unit* target = o ? o->targetUnit : nullptr;
            BOOL tvalid = FALSE;
            if (target) for (int i = 0; i < g_units.cap(); i++) { Unit* c = g_units.at(i); if (c && c->used && c == target) { tvalid = TRUE; break; } }
            if (tvalid && target && target->ready && target->wv) {
                args->put_NewWindow(target->wv);
                args->put_Handled(TRUE);
            } else {
                args->put_Handled(TRUE);
                if (url[0]) { copyA(u->pendingUrl, url, 1024); if (u->hwnd) SetTimer(u->hwnd, 9, 10, nullptr); }
            }
        }
        if (h) releaseHandle(h);
        return S_OK;
    }
};
struct WebMsgHandler : HandlerBase<ICoreWebView2WebMessageReceivedEventHandler> {
    WebMsgHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2WebMessageReceivedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2WebMessageReceivedEventArgs* args) override {
        (void)sender;
        if (!u || !args) return S_OK;
        LPWSTR str = nullptr;
        if (SUCCEEDED(args->TryGetWebMessageAsString(&str)) && str) {
            char* s = wideDup(str);
            if (s) { fireBrowserText(u, EV_MESSAGE, s); GlobalFree(s); }
            CoTaskMemFree(str);
            return S_OK;
        }
        LPWSTR json = nullptr;
        if (SUCCEEDED(args->get_WebMessageAsJson(&json)) && json) {
            char* s = wideDup(json);
            if (s) {
                if (!hookHandleMessage(u, s) && !appHandleBridgeMessage(u, s)) fireBrowserText(u, EV_MESSAGE, s);
                GlobalFree(s);
            }
            CoTaskMemFree(json);
        }
        return S_OK;
    }
};
struct ProcessFailedHandler : HandlerBase<ICoreWebView2ProcessFailedEventHandler> {
    ProcessFailedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2ProcessFailedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2ProcessFailedEventArgs* args) override {
        (void)sender;
        if (!u || !args) return S_OK;
        int kind = 0, reason = 0, exitCode = 0; char desc[1024]; desc[0] = 0;
        COREWEBVIEW2_PROCESS_FAILED_KIND k = COREWEBVIEW2_PROCESS_FAILED_KIND_UNKNOWN_PROCESS_EXITED;
        args->get_ProcessFailedKind(&k); kind = (int)k;
        ComRef<ICoreWebView2ProcessFailedEventArgs2> a2;
        if (SUCCEEDED(args->QueryInterface(__uuidof(ICoreWebView2ProcessFailedEventArgs2), (void**)a2.addr())) && a2) {
            COREWEBVIEW2_PROCESS_FAILED_REASON r = COREWEBVIEW2_PROCESS_FAILED_REASON_UNEXPECTED;
            a2->get_Reason(&r); reason = (int)r;
            a2->get_ExitCode(&exitCode);
            LPWSTR d = nullptr;
            if (SUCCEEDED(a2->get_ProcessDescription(&d)) && d) { char* s = wideDup(d); if (s) { copyA(desc, s, sizeof(desc)); GlobalFree(s); } CoTaskMemFree(d); }
        }
        fireBrowserIntIntIntText(u, EV_PROCESS_FAILED, kind, reason, exitCode, desc);
        return S_OK;
    }
};
struct FullscreenHandler : HandlerBase<ICoreWebView2ContainsFullScreenElementChangedEventHandler> {
    FullscreenHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2ContainsFullScreenElementChangedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, IUnknown* args) override {
        (void)sender; (void)args;
        if (!u) return S_OK;
        BOOL b = FALSE;
        if (u->wv) u->wv->get_ContainsFullScreenElement(&b);
        fireBrowserBool(u, EV_FULLSCREEN, b);
        return S_OK;
    }
};
struct WindowCloseHandler : HandlerBase<ICoreWebView2WindowCloseRequestedEventHandler> {
    WindowCloseHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2WindowCloseRequestedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, IUnknown* args) override {
        (void)sender; (void)args;
        if (u) fireBrowserOnly(u, EV_WINDOW_CLOSE);
        return S_OK;
    }
};
struct StatusBarTextHandler : HandlerBase<ICoreWebView2StatusBarTextChangedEventHandler> {
    StatusBarTextHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2StatusBarTextChangedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, IUnknown* args) override {
        (void)args;
        if (!u || !sender) return S_OK;
        ComRef<ICoreWebView2_12> w12;
        if (SUCCEEDED(sender->QueryInterface(__uuidof(ICoreWebView2_12), (void**)w12.addr())) && w12) {
            LPWSTR txt = nullptr;
            if (SUCCEEDED(w12->get_StatusBarText(&txt)) && txt) {
                char* s = wideDup(txt);
                if (s) { fireBrowserText(u, EV_STATUS_BAR, s); GlobalFree(s); }
                CoTaskMemFree(txt);
            }
        }
        return S_OK;
    }
};
struct FaviconChangedHandler : HandlerBase<ICoreWebView2FaviconChangedEventHandler> {
    FaviconChangedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2FaviconChangedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, IUnknown* args) override {
        (void)args;
        if (!u || !sender) return S_OK;
        ICoreWebView2_15* w15 = nullptr;
        if (SUCCEEDED(sender->QueryInterface(__uuidof(ICoreWebView2_15), (void**)&w15)) && w15) {
            LPWSTR uri = nullptr;
            if (SUCCEEDED(w15->get_FaviconUri(&uri)) && uri) {
                char* s = wideDup(uri);
                if (s) { fireBrowserText(u, EV_FAVICON, s); GlobalFree(s); }
                CoTaskMemFree(uri);
            }
            w15->Release();
        }
        return S_OK;
    }
};
struct AudioPlayingHandler : HandlerBase<ICoreWebView2IsDocumentPlayingAudioChangedEventHandler> {
    AudioPlayingHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2IsDocumentPlayingAudioChangedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, IUnknown* args) override {
        (void)args;
        if (!u || !sender) return S_OK;
        ICoreWebView2_8* w8 = nullptr;
        if (SUCCEEDED(sender->QueryInterface(__uuidof(ICoreWebView2_8), (void**)&w8)) && w8) {
            BOOL playing = FALSE; w8->get_IsDocumentPlayingAudio(&playing);
            fireBrowserBool(u, EV_AUDIO_PLAYING, playing);
            w8->Release();
        }
        return S_OK;
    }
};
struct MutedChangedHandler : HandlerBase<ICoreWebView2IsMutedChangedEventHandler> {
    MutedChangedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2IsMutedChangedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, IUnknown* args) override {
        (void)args;
        if (!u || !sender) return S_OK;
        ICoreWebView2_8* w8 = nullptr;
        if (SUCCEEDED(sender->QueryInterface(__uuidof(ICoreWebView2_8), (void**)&w8)) && w8) {
            BOOL muted = FALSE; w8->get_IsMuted(&muted);
            u->propBool[P_MUTED] = muted;
            fireBrowserBool(u, EV_MUTED_CHANGED, muted);
            w8->Release();
        }
        return S_OK;
    }
};
struct FocusChangedHandler : HandlerBase<ICoreWebView2FocusChangedEventHandler> {
    int evt;
    FocusChangedHandler(Unit* un = nullptr, int e = 0) : HandlerBase<ICoreWebView2FocusChangedEventHandler>(un), evt(e) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Controller* sender, IUnknown* args) override {
        (void)sender; (void)args;
        if (u && !u->design) fireBrowserOnly(u, evt);
        return S_OK;
    }
};
struct MoveFocusHandler : HandlerBase<ICoreWebView2MoveFocusRequestedEventHandler> {
    MoveFocusHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2MoveFocusRequestedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Controller* sender, ICoreWebView2MoveFocusRequestedEventArgs* args) override {
        (void)sender;
        if (!u || !args || u->design) return S_OK;
        COREWEBVIEW2_MOVE_FOCUS_REASON r = COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC;
        args->get_Reason(&r);
        fireBrowserInt(u, EV_MOVE_FOCUS, (long long)r);
        return S_OK;
    }
};
struct AcceleratorKeyHandler : HandlerBase<ICoreWebView2AcceleratorKeyPressedEventHandler> {
    AcceleratorKeyHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2AcceleratorKeyPressedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Controller* sender, ICoreWebView2AcceleratorKeyPressedEventArgs* args) override {
        (void)sender;
        if (!u || !args || u->design) return S_OK;
        COREWEBVIEW2_KEY_EVENT_KIND kind = COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN;
        UINT vk = 0; INT lp = 0;
        args->get_KeyEventKind(&kind); args->get_VirtualKey(&vk); args->get_KeyEventLParam(&lp);
        fireBrowserIntIntInt(u, EV_KEY_PRESSED, (long long)vk, (long long)kind, (long long)lp);
        return S_OK;
    }
};
struct PermissionHandler : HandlerBase<ICoreWebView2PermissionRequestedEventHandler> {
    PermissionHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2PermissionRequestedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2PermissionRequestedEventArgs* args) override {
        (void)sender;
        if (!u || !args) return S_OK;
        COREWEBVIEW2_PERMISSION_KIND kind = COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION;
        args->get_PermissionKind(&kind);
        COREWEBVIEW2_PERMISSION_STATE state = COREWEBVIEW2_PERMISSION_STATE_DEFAULT;
        args->get_State(&state);
        BOOL userInit = FALSE; args->get_IsUserInitiated(&userInit);
        char url[1024]; url[0] = 0;
        LPWSTR uri = nullptr;
        if (SUCCEEDED(args->get_Uri(&uri)) && uri) { char* s = wideDup(uri); if (s) { copyA(url, s, 1024); GlobalFree(s); } CoTaskMemFree(uri); }
        const char* kt = permissionKindText((int)kind);
        int h = createPermissionObj(u);
        PermissionObj* o = getPermission(h);
        if (o) { o->kind = (int)kind; o->state = (int)state; o->userInitiated = userInit; copyA(o->uri, url, sizeof(o->uri)); }
        fireBrowserObjSyncEv(u, EV_PERMISSION_REQ, h);
        o = getPermission(h);
        if (o && o->stateSet) args->put_State((COREWEBVIEW2_PERMISSION_STATE)o->state);
        if (h) releaseHandle(h);
        fireBrowserTextText(u, EV_PERMISSION, kt, url);
        return S_OK;
    }
};
struct ScriptDialogHandler : HandlerBase<ICoreWebView2ScriptDialogOpeningEventHandler> {
    ScriptDialogHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2ScriptDialogOpeningEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2ScriptDialogOpeningEventArgs* args) override {
        (void)sender;
        if (!u || !args) return S_OK;
        COREWEBVIEW2_SCRIPT_DIALOG_KIND kind = COREWEBVIEW2_SCRIPT_DIALOG_KIND_ALERT;
        args->get_Kind(&kind);
        LPWSTR p = nullptr;
        int h = createScriptDialogObj(u);
        ScriptDialogObj* o = getScriptDialog(h);
        if (!o) return S_OK;
        o->kind = (int)kind;
        if (SUCCEEDED(args->get_Uri(&p)) && p) { char* s = wideDup(p); if (s) { copyA(o->uri, s, sizeof(o->uri)); GlobalFree(s); } CoTaskMemFree(p); p = nullptr; }
        if (SUCCEEDED(args->get_Message(&p)) && p) { char* s = wideDup(p); if (s) { copyA(o->message, s, sizeof(o->message)); GlobalFree(s); } CoTaskMemFree(p); p = nullptr; }
        if (SUCCEEDED(args->get_DefaultText(&p)) && p) { char* s = wideDup(p); if (s) { copyA(o->defaultText, s, sizeof(o->defaultText)); GlobalFree(s); } CoTaskMemFree(p); p = nullptr; }
        if (SUCCEEDED(args->get_ResultText(&p)) && p) { char* s = wideDup(p); if (s) { copyA(o->resultText, s, sizeof(o->resultText)); GlobalFree(s); } CoTaskMemFree(p); p = nullptr; }
        fireBrowserObjSyncEv(u, EV_SCRIPT_DIALOG, h);
        o = getScriptDialog(h);
        if (o && o->accepted) {
            if (o->resultTextSet) {
                wchar_t* w = utf8Dup(o->resultText);
                if (w) { args->put_ResultText(w); GlobalFree(w); }
            }
            args->Accept();
        }
        if (h) releaseHandle(h);
        return S_OK;
    }
};
struct BasicAuthHandler : HandlerBase<ICoreWebView2BasicAuthenticationRequestedEventHandler> {
    BasicAuthHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2BasicAuthenticationRequestedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2BasicAuthenticationRequestedEventArgs* args) override {
        (void)sender;
        if (!u || !args) return S_OK;
        LPWSTR p = nullptr;
        int h = createAuthObj(u);
        AuthObj* o = getAuth(h);
        if (!o) return S_OK;
        if (SUCCEEDED(args->get_Uri(&p)) && p) { char* s = wideDup(p); if (s) { copyA(o->uri, s, sizeof(o->uri)); GlobalFree(s); } CoTaskMemFree(p); p = nullptr; }
        if (SUCCEEDED(args->get_Challenge(&p)) && p) { char* s = wideDup(p); if (s) { copyA(o->challenge, s, sizeof(o->challenge)); GlobalFree(s); } CoTaskMemFree(p); p = nullptr; }
        fireBrowserObjSyncEv(u, EV_AUTH_REQ, h);
        o = getAuth(h);
        if (o) {
            if (o->credSet) {
                ICoreWebView2BasicAuthenticationResponse* r = nullptr;
                if (SUCCEEDED(args->get_Response(&r)) && r) {
                    wchar_t* wu = utf8Dup(o->user); wchar_t* wp = utf8Dup(o->pass);
                    if (wu) r->put_UserName(wu);
                    if (wp) r->put_Password(wp);
                    if (wu) GlobalFree(wu); if (wp) GlobalFree(wp);
                    r->Release();
                }
            }
            if (o->canceled) args->put_Cancel(TRUE);
        }
        if (h) releaseHandle(h);
        return S_OK;
    }
};
struct CertErrorHandler : HandlerBase<ICoreWebView2ServerCertificateErrorDetectedEventHandler> {
    CertErrorHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2ServerCertificateErrorDetectedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2ServerCertificateErrorDetectedEventArgs* args) override {
        (void)sender;
        if (!u || !args) return S_OK;
        COREWEBVIEW2_WEB_ERROR_STATUS st = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
        args->get_ErrorStatus(&st);
        LPWSTR p = nullptr;
        int h = createCertObj(u);
        CertObj* o = getCert(h);
        if (!o) return S_OK;
        o->errorCode = (int)st;
        o->action = (int)COREWEBVIEW2_SERVER_CERTIFICATE_ERROR_ACTION_DEFAULT;
        if (SUCCEEDED(args->get_RequestUri(&p)) && p) { char* s = wideDup(p); if (s) { copyA(o->uri, s, sizeof(o->uri)); GlobalFree(s); } CoTaskMemFree(p); p = nullptr; }
        ICoreWebView2Certificate* cert = nullptr;
        if (SUCCEEDED(args->get_ServerCertificate(&cert)) && cert) {
            SB sb; sbInit(&sb);
            LPWSTR subj = nullptr, iss = nullptr, serial = nullptr;
            cert->get_Subject(&subj); cert->get_Issuer(&iss); cert->get_DerEncodedSerialNumber(&serial);
            char* ss = subj ? wideDup(subj) : nullptr; char* is = iss ? wideDup(iss) : nullptr; char* se = serial ? wideDup(serial) : nullptr;
            sbApp(&sb, "Subject="); sbApp(&sb, ss ? ss : "");
            sbApp(&sb, "; Issuer="); sbApp(&sb, is ? is : "");
            sbApp(&sb, "; Serial="); sbApp(&sb, se ? se : "");
            if (ss) GlobalFree(ss); if (is) GlobalFree(is); if (se) GlobalFree(se);
            if (subj) CoTaskMemFree(subj); if (iss) CoTaskMemFree(iss); if (serial) CoTaskMemFree(serial);
            copyA(o->info, sb.p ? sb.p : "", sizeof(o->info)); sbFree(&sb);
            cert->Release();
        }
        fireBrowserObjSyncEv(u, EV_CERT_ERROR, h);
        o = getCert(h);
        if (o && o->actionSet) args->put_Action((COREWEBVIEW2_SERVER_CERTIFICATE_ERROR_ACTION)o->action);
        if (h) releaseHandle(h);
        return S_OK;
    }
};
struct DownloadStartingHandler : HandlerBase<ICoreWebView2DownloadStartingEventHandler> {
    DownloadStartingHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2DownloadStartingEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2DownloadStartingEventArgs* args) override {
        (void)sender;
        wvHandleDownloadStarting(u, args);
        return S_OK;
    }
};
struct FrameCreatedHandler : HandlerBase<ICoreWebView2FrameCreatedEventHandler> {
    FrameCreatedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2FrameCreatedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2FrameCreatedEventArgs* args) override {
        (void)sender;
        if (!u || !args || u->design) return S_OK;
        ICoreWebView2Frame* frame = nullptr;
        if (FAILED(args->get_Frame(&frame)) || !frame) return S_OK;
        int frameH = createChildFrameObj(u, frame);
        FrameObj* fo = getFrame(frameH);
        if (fo) {
            registerFrameEvents(u, fo, frame);
            fireBrowserFrameSyncH(u, EV_FRAME_CREATED, frameH);
        }
        frame->Release();
        return S_OK;
    }
};
struct ResourceRequestedHandler : HandlerBase<ICoreWebView2WebResourceRequestedEventHandler> {
    ResourceRequestedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2WebResourceRequestedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2WebResourceRequestedEventArgs* args) override {
        (void)sender;
        resourceOnRequested(u, args);
        return S_OK;
    }
};
struct ResourceResponseReceivedHandler : HandlerBase<ICoreWebView2WebResourceResponseReceivedEventHandler> {
    ResourceResponseReceivedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2WebResourceResponseReceivedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2WebResourceResponseReceivedEventArgs* args) override {
        (void)sender;
        resourceOnResponseReceived(u, args);
        return S_OK;
    }
};

