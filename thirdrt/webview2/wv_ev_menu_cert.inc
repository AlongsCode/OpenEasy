// auto-split from wv_events.inc v4.10
// ---------------------------------------------------------------------------
// context menu handler
// ---------------------------------------------------------------------------
static const char* menuTargetKindText(int kind) {
    switch (kind) {
    case COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND_PAGE: return "页面";
    case COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND_IMAGE: return "图片";
    case COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND_SELECTED_TEXT: return "选中文本";
    case COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND_AUDIO: return "音频";
    case COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND_VIDEO: return "视频";
    default: return "未知";
    }
}
static void wideField(LPWSTR* p, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (p && *p) { char* s = wideDup(*p); if (s) { copyA(out, s, cap); GlobalFree(s); } CoTaskMemFree(*p); *p = nullptr; }
}
struct ContextMenuRequestedHandler : HandlerBase<ICoreWebView2ContextMenuRequestedEventHandler> {
    ContextMenuRequestedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2ContextMenuRequestedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2ContextMenuRequestedEventArgs* args) override {
        (void)sender;
        if (!u || !args || u->design) return S_OK;
        int h = createMenuRequestObj(u);
        MenuRequestObj* o = getMenuRequest(h);
        if (!o) return S_OK;
        ICoreWebView2ContextMenuTarget* target = nullptr;
        if (SUCCEEDED(args->get_ContextMenuTarget(&target)) && target) {
            COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND kind = COREWEBVIEW2_CONTEXT_MENU_TARGET_KIND_PAGE;
            target->get_Kind(&kind); o->targetKind = (int)kind;
            BOOL b = FALSE;
            target->get_IsEditable(&b); o->editable = b;
            target->get_IsRequestedForMainFrame(&b); o->mainFrame = b;
            LPWSTR p = nullptr;
            if (SUCCEEDED(target->get_PageUri(&p))) wideField(&p, o->pageUri, sizeof(o->pageUri));
            if (SUCCEEDED(target->get_FrameUri(&p))) wideField(&p, o->frameUri, sizeof(o->frameUri));
            target->get_HasLinkUri(&b); o->hasLinkUri = b;
            if (SUCCEEDED(target->get_LinkUri(&p))) wideField(&p, o->linkUri, sizeof(o->linkUri));
            target->get_HasSelection(&b); o->hasSelection = b;
            if (SUCCEEDED(target->get_SelectionText(&p))) wideField(&p, o->selectionText, sizeof(o->selectionText));
            target->Release();
        }
        SB tsb; sbInit(&tsb);
        sbApp(&tsb, "{\"kind\":"); sbAppJsonInt(&tsb, o->targetKind);
        sbApp(&tsb, ",\"kindText\":\""); sbJsonEsc(&tsb, menuTargetKindText(o->targetKind)); sbCh(&tsb, '"');
        sbApp(&tsb, ",\"isEditable\":"); sbApp(&tsb, o->editable ? "true" : "false");
        sbApp(&tsb, ",\"isMainFrame\":"); sbApp(&tsb, o->mainFrame ? "true" : "false");
        sbApp(&tsb, ",\"pageUri\":\""); sbJsonEsc(&tsb, o->pageUri); sbApp(&tsb, "\",\"frameUri\":\""); sbJsonEsc(&tsb, o->frameUri);
        sbApp(&tsb, "\",\"hasLinkUri\":"); sbApp(&tsb, o->hasLinkUri ? "true" : "false");
        sbApp(&tsb, ",\"linkUri\":\""); sbJsonEsc(&tsb, o->linkUri);
        sbApp(&tsb, "\",\"hasSelection\":"); sbApp(&tsb, o->hasSelection ? "true" : "false");
        sbApp(&tsb, ",\"selectionText\":\""); sbJsonEsc(&tsb, o->selectionText); sbApp(&tsb, "\"}");
        copyA(o->targetJson, tsb.p ? tsb.p : "{}", sizeof(o->targetJson)); sbFree(&tsb);
        ICoreWebView2ContextMenuItemCollection* items = nullptr;
        SB isb; sbInit(&isb); sbCh(&isb, '[');
        if (SUCCEEDED(args->get_MenuItems(&items)) && items) {
            o->items = items; // transfer ref to object
            UINT count = 0; items->get_Count(&count);
            for (UINT i = 0; i < count; i++) {
                ICoreWebView2ContextMenuItem* it = nullptr;
                if (FAILED(items->GetValueAtIndex(i, &it)) || !it) continue;
                LPWSTR nm = nullptr, label = nullptr, shortcut = nullptr;
                INT32 cmd = 0; COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND ik = COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_COMMAND;
                BOOL en = TRUE, chk = FALSE;
                it->get_Name(&nm); it->get_Label(&label); it->get_ShortcutKeyDescription(&shortcut);
                it->get_CommandId(&cmd); it->get_Kind(&ik); it->get_IsEnabled(&en); it->get_IsChecked(&chk);
                char ns[256], ls[512], ss[128]; ns[0] = ls[0] = ss[0] = 0;
                if (nm) { char* s = wideDup(nm); if (s) { copyA(ns, s, sizeof(ns)); GlobalFree(s); } CoTaskMemFree(nm); }
                if (label) { char* s = wideDup(label); if (s) { copyA(ls, s, sizeof(ls)); GlobalFree(s); } CoTaskMemFree(label); }
                if (shortcut) { char* s = wideDup(shortcut); if (s) { copyA(ss, s, sizeof(ss)); GlobalFree(s); } CoTaskMemFree(shortcut); }
                if (i) sbCh(&isb, ',');
                sbApp(&isb, "{\"index\":"); sbAppJsonInt(&isb, (long long)i);
                sbApp(&isb, ",\"name\":\""); sbJsonEsc(&isb, ns);
                sbApp(&isb, "\",\"label\":\""); sbJsonEsc(&isb, ls);
                sbApp(&isb, "\",\"shortcut\":\""); sbJsonEsc(&isb, ss);
                sbApp(&isb, "\",\"commandId\":"); sbAppJsonInt(&isb, cmd);
                sbApp(&isb, ",\"kind\":"); sbAppJsonInt(&isb, (long long)ik);
                sbApp(&isb, ",\"enabled\":"); sbApp(&isb, en ? "true" : "false");
                sbApp(&isb, ",\"checked\":"); sbApp(&isb, chk ? "true" : "false"); sbCh(&isb, '}');
                it->Release();
            }
            o->itemCount = (int)count;
        } else { items = nullptr; }
        sbCh(&isb, ']');
        copyA(o->itemsJson, isb.p ? isb.p : "[]", sizeof(o->itemsJson)); sbFree(&isb);
        fireBrowserObjSyncEv(u, EV_MENU_REQUEST, h);
        o = getMenuRequest(h);
        if (o && o->handled) args->put_Handled(TRUE);
        if (h) releaseHandle(h);
        return S_OK;
    }
};

// ---------------------------------------------------------------------------
// client certificate handler
// ---------------------------------------------------------------------------
struct ClientCertHandler : HandlerBase<ICoreWebView2ClientCertificateRequestedEventHandler> {
    ClientCertHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2ClientCertificateRequestedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2ClientCertificateRequestedEventArgs* args) override {
        (void)sender;
        if (!u || !args || u->design) return S_OK;
        int h = createClientCertObj(u);
        ClientCertObj* o = getClientCert(h);
        if (!o) return S_OK;
        LPWSTR hp = nullptr; if (SUCCEEDED(args->get_Host(&hp))) wideField(&hp, o->host, sizeof(o->host));
        int port = 0; args->get_Port(&port); o->port = port;
        BOOL proxy = FALSE; args->get_IsProxy(&proxy); o->isProxy = proxy;
        ICoreWebView2ClientCertificateCollection* certs = nullptr;
        SB jsb; sbInit(&jsb); sbCh(&jsb, '[');
        if (SUCCEEDED(args->get_MutuallyTrustedCertificates(&certs)) && certs) {
            o->certs = certs; // transfer ref
            UINT count = 0; certs->get_Count(&count);
            if (count > 16) count = 16;
            o->certCount = (int)count;
            for (UINT i = 0; i < count; i++) {
                ICoreWebView2ClientCertificate* c = nullptr;
                if (FAILED(certs->GetValueAtIndex(i, &c)) || !c) continue;
                LPWSTR subj = nullptr, iss = nullptr, disp = nullptr, serial = nullptr;
                c->get_Subject(&subj); c->get_Issuer(&iss); c->get_DisplayName(&disp); c->get_DerEncodedSerialNumber(&serial);
                char ss[512], is[512], ds[512], ser[512]; ss[0] = is[0] = ds[0] = ser[0] = 0;
                if (subj) { char* s = wideDup(subj); if (s) { copyA(ss, s, sizeof(ss)); GlobalFree(s); } CoTaskMemFree(subj); }
                if (iss) { char* s = wideDup(iss); if (s) { copyA(is, s, sizeof(is)); GlobalFree(s); } CoTaskMemFree(iss); }
                if (disp) { char* s = wideDup(disp); if (s) { copyA(ds, s, sizeof(ds)); GlobalFree(s); } CoTaskMemFree(disp); }
                if (serial) { char* s = wideDup(serial); if (s) { copyA(ser, s, sizeof(ser)); GlobalFree(s); } CoTaskMemFree(serial); }
                if (i) sbCh(&jsb, ',');
                sbApp(&jsb, "{\"index\":"); sbAppJsonInt(&jsb, (long long)i);
                sbApp(&jsb, ",\"subject\":\""); sbJsonEsc(&jsb, ss);
                sbApp(&jsb, "\",\"issuer\":\""); sbJsonEsc(&jsb, is);
                sbApp(&jsb, "\",\"displayName\":\""); sbJsonEsc(&jsb, ds);
                sbApp(&jsb, "\",\"serial\":\""); sbJsonEsc(&jsb, ser); sbApp(&jsb, "\"}");
                SB cs; sbInit(&cs);
                sbApp(&cs, "Subject="); sbApp(&cs, ss); sbApp(&cs, "; Issuer="); sbApp(&cs, is);
                sbApp(&cs, "; DisplayName="); sbApp(&cs, ds); sbApp(&cs, "; Serial="); sbApp(&cs, ser);
                copyA(o->certInfo[i], cs.p ? cs.p : "", sizeof(o->certInfo[i])); sbFree(&cs);
                c->Release();
            }
        }
        sbCh(&jsb, ']');
        copyA(o->certsJson, jsb.p ? jsb.p : "[]", sizeof(o->certsJson)); sbFree(&jsb);
        fireBrowserObjSyncEv(u, EV_CLIENT_CERT, h);
        o = getClientCert(h);
        if (o) {
            if (o->cancel) { args->put_Cancel(TRUE); args->put_Handled(TRUE); }
            else if (o->selectedIndex >= 0 && o->certs) {
                ICoreWebView2ClientCertificate* c = nullptr;
                if (SUCCEEDED(o->certs->GetValueAtIndex((UINT)o->selectedIndex, &c)) && c) {
                    args->put_SelectedCertificate(c);
                    args->put_Handled(TRUE);
                    c->Release();
                }
            } else if (o->handledSet) args->put_Handled(o->handled);
        }
        if (h) releaseHandle(h);
        return S_OK;
    }
};

struct ZoomChangedHandler : HandlerBase<ICoreWebView2ZoomFactorChangedEventHandler> {
    ZoomChangedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2ZoomFactorChangedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Controller* sender, IUnknown* args) override {
        (void)sender; (void)args;
        if (!u || !u->used || !u->ctrl) return S_OK;
        double f = 1.0;
        if (SUCCEEDED(u->ctrl->get_ZoomFactor(&f)) && f > 0) {
            int z = (int)(f * 100.0 + 0.5);
            if (z != u->propInt[P_ZOOM]) { u->propInt[P_ZOOM] = z; fireBrowserInt(u, EV_ZOOM_CHANGED, z); }
        }
        return S_OK;
    }
};
struct NotificationReceivedHandler : HandlerBase<ICoreWebView2NotificationReceivedEventHandler> {
    NotificationReceivedHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2NotificationReceivedEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2NotificationReceivedEventArgs* args) override {
        (void)sender;
        if (!u || !args || u->design) return S_OK;
        char* origin = nullptr; char* title = nullptr; char* body = nullptr; char* tag = nullptr;
        LPWSTR p = nullptr;
        if (SUCCEEDED(args->get_SenderOrigin(&p)) && p) { origin = wideDup(p); CoTaskMemFree(p); }
        BOOL silent = FALSE;
        ICoreWebView2Notification* n = nullptr;
        if (SUCCEEDED(args->get_Notification(&n)) && n) {
            p = nullptr; if (SUCCEEDED(n->get_Title(&p)) && p) { title = wideDup(p); CoTaskMemFree(p); }
            p = nullptr; if (SUCCEEDED(n->get_Body(&p)) && p) { body = wideDup(p); CoTaskMemFree(p); }
            p = nullptr; if (SUCCEEDED(n->get_Tag(&p)) && p) { tag = wideDup(p); CoTaskMemFree(p); }
            n->get_IsSilent(&silent);
            n->Release();
        }
        fireBrowserText4Bool(u, EV_NOTIFICATION, origin ? origin : "", title ? title : "", body ? body : "", tag ? tag : "", silent);
        if (origin) GlobalFree(origin); if (title) GlobalFree(title); if (body) GlobalFree(body); if (tag) GlobalFree(tag);
        return S_OK;
    }
};
struct ExternalUriHandler : HandlerBase<ICoreWebView2LaunchingExternalUriSchemeEventHandler> {
    ExternalUriHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2LaunchingExternalUriSchemeEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2LaunchingExternalUriSchemeEventArgs* args) override {
        (void)sender;
        if (!u || !args || u->design) return S_OK;
        char* uri = nullptr; char* origin = nullptr; LPWSTR p = nullptr;
        if (SUCCEEDED(args->get_Uri(&p)) && p) { uri = wideDup(p); CoTaskMemFree(p); p = nullptr; }
        if (SUCCEEDED(args->get_InitiatingOrigin(&p)) && p) { origin = wideDup(p); CoTaskMemFree(p); p = nullptr; }
        BOOL user = FALSE; args->get_IsUserInitiated(&user);
        fireBrowserText2Bool(u, EV_EXTERNAL_URI, uri ? uri : "", origin ? origin : "", user);
        if (uri) GlobalFree(uri); if (origin) GlobalFree(origin);
        return S_OK;
    }
};
struct ScreenCaptureHandler : HandlerBase<ICoreWebView2ScreenCaptureStartingEventHandler> {
    ScreenCaptureHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2ScreenCaptureStartingEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2ScreenCaptureStartingEventArgs* args) override {
        (void)sender; (void)args;
        if (!u || u->design) return S_OK;
        fireBrowserOnly(u, EV_SCREEN_CAPTURE);
        return S_OK;
    }
};
struct SaveAsUIHandler : HandlerBase<ICoreWebView2SaveAsUIShowingEventHandler> {
    SaveAsUIHandler(Unit* un = nullptr) : HandlerBase<ICoreWebView2SaveAsUIShowingEventHandler>(un) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2SaveAsUIShowingEventArgs* args) override {
        (void)sender;
        if (!u || !args || u->design) return S_OK;
        int h = createSaveAsObj(u);
        SaveAsObj* o = getSaveAs(h);
        if (!o) return S_OK;
        COREWEBVIEW2_SAVE_AS_KIND kind = COREWEBVIEW2_SAVE_AS_KIND_DEFAULT;
        args->get_Kind(&kind); o->kind = (int)kind;
        LPWSTR p = nullptr;
        if (SUCCEEDED(args->get_ContentMimeType(&p))) wideField(&p, o->mime, sizeof(o->mime));
        if (SUCCEEDED(args->get_SaveAsFilePath(&p))) wideField(&p, o->path, sizeof(o->path));
        fireBrowserObjSyncEv(u, EV_SAVE_AS, h);
        o = getSaveAs(h);
        if (o) {
            if (o->path[0]) { wchar_t* w = utf8Dup(o->path); if (w) { args->put_SaveAsFilePath(w); GlobalFree(w); } }
            if (o->cancel) args->put_Cancel(TRUE);
            if (o->suppress) args->put_SuppressDefaultDialog(TRUE);
            if (o->allowReplace) args->put_AllowReplace(TRUE);
        }
        if (h) releaseHandle(h);
        return S_OK;
    }
};
struct EvReg {
    EventRegistrationToken ctrlGotFocus, ctrlLostFocus, ctrlMoveFocus, ctrlAccelKey, ctrlZoomFactor;
    EventRegistrationToken navStart, contentLoading, sourceChanged, historyChanged, navCompleted, docTitle, newWindow, webMessage, processFailed, fullScreen, windowClose, permission, scriptDialog, webResource;
    EventRegistrationToken domContentLoaded, webResourceResponse;
    EventRegistrationToken downloadStarting, frameCreated;
    EventRegistrationToken clientCert;
    EventRegistrationToken audioPlaying, isMuted;
    EventRegistrationToken basicAuth;
    EventRegistrationToken contextMenu;
    EventRegistrationToken statusBar;
    EventRegistrationToken certError;
    EventRegistrationToken favicon;
    EventRegistrationToken externalUri;
    EventRegistrationToken notification;
    EventRegistrationToken saveAs;
    EventRegistrationToken screenCapture;
    ICoreWebView2Find* find;
    EventRegistrationToken findCount;
    EventRegistrationToken findIndex;
    BOOL findBound;
};
static EvReg* ensureEvReg(Unit* u) {
    if (!u) return nullptr;
    if (!u->evReg) u->evReg = (EvReg*)GlobalAlloc(GPTR, (SIZE_T)sizeof(EvReg));
    return u->evReg;
}
struct EvHandlers {
    CtrlHandler ctrl;
    NavStartHandler navStart;
    ContentLoadingHandler contentLoading;
    HistoryChangedHandler historyChanged;
    NavDoneHandler navDone;
    DomReadyHandler domReady;
    SourceChangedHandler srcChanged;
    TitleChangedHandler titleChanged;
    NewWindowHandler newWin;
    WebMsgHandler webMsg;
    ProcessFailedHandler procFailed;
    FullscreenHandler fullscreen;
    WindowCloseHandler winClose;
    StatusBarTextHandler statusBar;
    FaviconChangedHandler favicon;
    AudioPlayingHandler audioPlaying;
    MutedChangedHandler mutedChanged;
    FocusChangedHandler gotFocus;
    FocusChangedHandler lostFocus;
    MoveFocusHandler moveFocus;
    AcceleratorKeyHandler accelKey;
    PermissionHandler permission;
    ScriptDialogHandler scriptDialog;
    BasicAuthHandler basicAuth;
    CertErrorHandler certError;
    ClientCertHandler clientCert;
    ContextMenuRequestedHandler contextMenu;
    DownloadStartingHandler dlStart;
    FrameCreatedHandler frameCreated;
    ResourceRequestedHandler resRequested;
    ResourceResponseReceivedHandler resResponse;
    ZoomChangedHandler zoomChanged;
    NotificationReceivedHandler notification;
    ExternalUriHandler externalUri;
    ScreenCaptureHandler screenCapture;
    SaveAsUIHandler saveAs;
};
static WvPool<EvHandlers, 8> g_ev;

static void ensureEvHandlers(Unit* u) {
    if (!u) return;
    int s = u->slot;
    if (!g_ev.ensureSlot(s)) return;
    new (&g_ev[s].ctrl) CtrlHandler(u);
    new (&g_ev[s].navStart) NavStartHandler(u);
    new (&g_ev[s].contentLoading) ContentLoadingHandler(u);
    new (&g_ev[s].historyChanged) HistoryChangedHandler(u);
    new (&g_ev[s].navDone) NavDoneHandler(u);
    new (&g_ev[s].domReady) DomReadyHandler(u);
    new (&g_ev[s].srcChanged) SourceChangedHandler(u);
    new (&g_ev[s].titleChanged) TitleChangedHandler(u);
    new (&g_ev[s].newWin) NewWindowHandler(u);
    new (&g_ev[s].webMsg) WebMsgHandler(u);
    new (&g_ev[s].procFailed) ProcessFailedHandler(u);
    new (&g_ev[s].fullscreen) FullscreenHandler(u);
    new (&g_ev[s].winClose) WindowCloseHandler(u);
    new (&g_ev[s].statusBar) StatusBarTextHandler(u);
    new (&g_ev[s].favicon) FaviconChangedHandler(u);
    new (&g_ev[s].audioPlaying) AudioPlayingHandler(u);
    new (&g_ev[s].mutedChanged) MutedChangedHandler(u);
    new (&g_ev[s].gotFocus) FocusChangedHandler(u, EV_GOT_FOCUS);
    new (&g_ev[s].lostFocus) FocusChangedHandler(u, EV_LOST_FOCUS);
    new (&g_ev[s].moveFocus) MoveFocusHandler(u);
    new (&g_ev[s].accelKey) AcceleratorKeyHandler(u);
    new (&g_ev[s].permission) PermissionHandler(u);
    new (&g_ev[s].scriptDialog) ScriptDialogHandler(u);
    new (&g_ev[s].basicAuth) BasicAuthHandler(u);
    new (&g_ev[s].certError) CertErrorHandler(u);
    new (&g_ev[s].clientCert) ClientCertHandler(u);
    new (&g_ev[s].contextMenu) ContextMenuRequestedHandler(u);
    new (&g_ev[s].dlStart) DownloadStartingHandler(u);
    new (&g_ev[s].frameCreated) FrameCreatedHandler(u);
    new (&g_ev[s].resRequested) ResourceRequestedHandler(u);
    new (&g_ev[s].resResponse) ResourceResponseReceivedHandler(u);
    new (&g_ev[s].zoomChanged) ZoomChangedHandler(u);
    new (&g_ev[s].notification) NotificationReceivedHandler(u);
    new (&g_ev[s].externalUri) ExternalUriHandler(u);
    new (&g_ev[s].screenCapture) ScreenCaptureHandler(u);
    new (&g_ev[s].saveAs) SaveAsUIHandler(u);
}

struct EnvNewVersionHandler : HandlerBase<ICoreWebView2NewBrowserVersionAvailableEventHandler> {
    EnvNewVersionHandler() : HandlerBase<ICoreWebView2NewBrowserVersionAvailableEventHandler>(nullptr) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Environment* sender, IUnknown* args) override {
        (void)args;
        char ver[256]; ver[0] = 0;
        if (sender) {
            LPWSTR p = nullptr;
            if (SUCCEEDED(sender->get_BrowserVersionString(&p)) && p) {
                char* s = wideDup(p); if (s) { copyA(ver, s, sizeof(ver)); GlobalFree(s); }
                CoTaskMemFree(p);
            }
        }
        for (int i = 0; i < g_units.cap(); i++) {
            Unit* u = g_units.at(i);
            if (u && u->used && !u->design) fireBrowserText(u, EV_VERSION_AVAILABLE, ver);
        }
        return S_OK;
    }
};
struct EnvProcExitedHandler : HandlerBase<ICoreWebView2BrowserProcessExitedEventHandler> {
    EnvProcExitedHandler() : HandlerBase<ICoreWebView2BrowserProcessExitedEventHandler>(nullptr) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Environment* sender, ICoreWebView2BrowserProcessExitedEventArgs* args) override {
        (void)sender;
        int kind = 0; UINT32 pid = 0;
        if (args) {
            COREWEBVIEW2_BROWSER_PROCESS_EXIT_KIND k = COREWEBVIEW2_BROWSER_PROCESS_EXIT_KIND_NORMAL;
            args->get_BrowserProcessExitKind(&k); kind = (int)k;
            args->get_BrowserProcessId(&pid);
        }
        for (int i = 0; i < g_units.cap(); i++) {
            Unit* u = g_units.at(i);
            if (u && u->used && !u->design) fireBrowserIntInt(u, EV_PROCESS_EXITED, (long long)kind, (long long)pid);
        }
        return S_OK;
    }
};
static EnvNewVersionHandler g_envNewVersionH;
static EnvProcExitedHandler g_envProcExitedH;
static bool g_envEventsRegistered = false;
static void wvRegisterEnvEvents(ICoreWebView2Environment* env) {
    if (!env || g_envEventsRegistered) return;
    g_envEventsRegistered = true;
    new (&g_envNewVersionH) EnvNewVersionHandler();
    new (&g_envProcExitedH) EnvProcExitedHandler();
    EventRegistrationToken tok; tok.value = 0;
    env->add_NewBrowserVersionAvailable(&g_envNewVersionH, &tok);
    ICoreWebView2Environment5* e5 = nullptr;
    if (SUCCEEDED(env->QueryInterface(__uuidof(ICoreWebView2Environment5), (void**)&e5)) && e5) {
        e5->add_BrowserProcessExited(&g_envProcExitedH, &tok);
        e5->Release();
    }
}

struct EnvHandler : HandlerBase<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> {
    EnvHandler() : HandlerBase<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(nullptr) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Environment* env) override {
        logHr("EnvInvoke", hr);
        g_envStarting = FALSE;
        if (FAILED(hr) || !env) return S_OK;
        if (g_env && g_env != env) return S_OK;
        if (!g_env) { g_env = env; g_env->AddRef(); }
        g_envReady = TRUE;
        wvRegisterEnvEvents(g_env);
        logLine("[wv2] env ready");
        for (int i = 0; i < g_units.cap(); i++) {
            Unit* un = g_units.at(i);
            if (un && un->used && !un->ctrl && !un->creating && !unitWantsCustomEnv(un)) wvCreateController(un);
        }
        return S_OK;
    }
};
static EnvHandler g_envHandler;
static bool g_envHandlerInit = false;
static void wvInitEnvHandler() {
    if (!g_envHandlerInit) { new (&g_envHandler) EnvHandler(); g_envHandlerInit = true; }
}
static ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* wvCurrentEnvHandler() {
    wvInitEnvHandler();
    return (ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*)&g_envHandler;
}

struct UnitEnvHandler : HandlerBase<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> {
    int gen;
    UnitEnvHandler() : HandlerBase<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(nullptr), gen(0) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Environment* env) override {
        logHr("UnitEnvInvoke", hr);
        Unit* un = u;
        if (!un) return S_OK;
        if (!un->used || !un->envCreating || un->envGen != gen) return S_OK;
        un->envCreating = FALSE;
        if (FAILED(hr) || !env) return S_OK;
        if (un->env) { un->env->Release(); un->env = nullptr; }
        un->env = env;
        env->AddRef();
        un->envReady = TRUE;
        logLine("[wv2] unit env ready");
        wvCreateController(un);
        return S_OK;
    }
};
static WvPool<UnitEnvHandler, 8> g_unitEnvH;
static ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* wvUnitEnvHandler(Unit* u) {
    if (!u) return nullptr;
    int s = u->slot;
    if (!g_unitEnvH.ensureSlot(s)) return nullptr;
    new (&g_unitEnvH[s]) UnitEnvHandler();
    g_unitEnvH[s].u = u;
    g_unitEnvH[s].gen = u->envGen;
    return (ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*)&g_unitEnvH[s];
}

static void wvRegisterControllerEvents(Unit* u) {
    if (!u || !u->ctrl) return;
    int s = u->slot;
    EvReg* reg = ensureEvReg(u);
    if (!reg) return;
    u->ctrl->add_GotFocus(&g_ev[s].gotFocus, &reg->ctrlGotFocus);
    u->ctrl->add_LostFocus(&g_ev[s].lostFocus, &reg->ctrlLostFocus);
    u->ctrl->add_MoveFocusRequested(&g_ev[s].moveFocus, &reg->ctrlMoveFocus);
    u->ctrl->add_AcceleratorKeyPressed(&g_ev[s].accelKey, &reg->ctrlAccelKey);
    u->ctrl->add_ZoomFactorChanged(&g_ev[s].zoomChanged, &reg->ctrlZoomFactor);
}

static void wvRegisterEvents(Unit* u) {
    if (!u || !u->wv) return;
    int s = u->slot;
    EvReg* reg = ensureEvReg(u);
    if (!reg) return;
    u->wv->add_NavigationStarting(&g_ev[s].navStart, &reg->navStart);
    u->wv->add_ContentLoading(&g_ev[s].contentLoading, &reg->contentLoading);
    u->wv->add_SourceChanged(&g_ev[s].srcChanged, &reg->sourceChanged);
    u->wv->add_HistoryChanged(&g_ev[s].historyChanged, &reg->historyChanged);
    u->wv->add_NavigationCompleted(&g_ev[s].navDone, &reg->navCompleted);
    u->wv->add_DocumentTitleChanged(&g_ev[s].titleChanged, &reg->docTitle);
    u->wv->add_NewWindowRequested(&g_ev[s].newWin, &reg->newWindow);
    u->wv->add_WebMessageReceived(&g_ev[s].webMsg, &reg->webMessage);
    u->wv->add_ProcessFailed(&g_ev[s].procFailed, &reg->processFailed);
    u->wv->add_ContainsFullScreenElementChanged(&g_ev[s].fullscreen, &reg->fullScreen);
    u->wv->add_WindowCloseRequested(&g_ev[s].winClose, &reg->windowClose);
    u->wv->add_PermissionRequested(&g_ev[s].permission, &reg->permission);
    u->wv->add_ScriptDialogOpening(&g_ev[s].scriptDialog, &reg->scriptDialog);
    u->wv->add_WebResourceRequested(&g_ev[s].resRequested, &reg->webResource);
    ICoreWebView2_2* w2 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_2), (void**)&w2)) && w2) {
        w2->add_DOMContentLoaded(&g_ev[s].domReady, &reg->domContentLoaded);
        w2->add_WebResourceResponseReceived(&g_ev[s].resResponse, &reg->webResourceResponse);
        w2->Release();
    } else logLine("[wv2] QI ICoreWebView2_2 failed");
    ICoreWebView2_4* w4 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_4), (void**)&w4)) && w4) {
        w4->add_DownloadStarting(&g_ev[s].dlStart, &reg->downloadStarting);
        w4->add_FrameCreated(&g_ev[s].frameCreated, &reg->frameCreated);
        w4->Release();
    } else logLine("[wv2] QI ICoreWebView2_4 failed");
    ICoreWebView2_5* w5 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_5), (void**)&w5)) && w5) {
        w5->add_ClientCertificateRequested(&g_ev[s].clientCert, &reg->clientCert);
        w5->Release();
    }
    ICoreWebView2_8* w8 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_8), (void**)&w8)) && w8) {
        w8->add_IsDocumentPlayingAudioChanged(&g_ev[s].audioPlaying, &reg->audioPlaying);
        w8->add_IsMutedChanged(&g_ev[s].mutedChanged, &reg->isMuted);
        w8->Release();
    }
    ICoreWebView2_10* w10 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_10), (void**)&w10)) && w10) {
        w10->add_BasicAuthenticationRequested(&g_ev[s].basicAuth, &reg->basicAuth);
        w10->Release();
    }
    ICoreWebView2_11* w11 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_11), (void**)&w11)) && w11) {
        w11->add_ContextMenuRequested(&g_ev[s].contextMenu, &reg->contextMenu);
        w11->Release();
    }
    ICoreWebView2_12* w12 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_12), (void**)&w12)) && w12) {
        w12->add_StatusBarTextChanged(&g_ev[s].statusBar, &reg->statusBar);
        w12->Release();
    }
    ICoreWebView2_14* w14 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_14), (void**)&w14)) && w14) {
        w14->add_ServerCertificateErrorDetected(&g_ev[s].certError, &reg->certError);
        w14->Release();
    }
    ICoreWebView2_15* w15 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_15), (void**)&w15)) && w15) {
        w15->add_FaviconChanged(&g_ev[s].favicon, &reg->favicon);
        w15->Release();
    }
    ICoreWebView2_18* w18 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_18), (void**)&w18)) && w18) {
        w18->add_LaunchingExternalUriScheme(&g_ev[s].externalUri, &reg->externalUri);
        w18->Release();
    }
    ICoreWebView2_24* w24 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_24), (void**)&w24)) && w24) {
        w24->add_NotificationReceived(&g_ev[s].notification, &reg->notification);
        w24->Release();
    }
    ICoreWebView2_25* w25 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_25), (void**)&w25)) && w25) {
        w25->add_SaveAsUIShowing(&g_ev[s].saveAs, &reg->saveAs);
        w25->Release();
    }
    ICoreWebView2_27* w27 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_27), (void**)&w27)) && w27) {
        w27->add_ScreenCaptureStarting(&g_ev[s].screenCapture, &reg->screenCapture);
        w27->Release();
    }
    wvRegisterControllerEvents(u);
    wvInitCdpEvents(u);
}

static void wvUnregisterEvents(Unit* u) {
    if (!u) return;
    EvReg* reg = u->evReg;
    if (!reg) return;
    if (reg->find) {
        if (reg->findBound) {
            reg->find->remove_MatchCountChanged(reg->findCount);
            reg->find->remove_ActiveMatchIndexChanged(reg->findIndex);
        }
        reg->find->Release();
        reg->find = nullptr;
        reg->findBound = FALSE;
    }
    if (u->ctrl) {
        u->ctrl->remove_GotFocus(reg->ctrlGotFocus);
        u->ctrl->remove_LostFocus(reg->ctrlLostFocus);
        u->ctrl->remove_MoveFocusRequested(reg->ctrlMoveFocus);
        u->ctrl->remove_AcceleratorKeyPressed(reg->ctrlAccelKey);
        u->ctrl->remove_ZoomFactorChanged(reg->ctrlZoomFactor);
    }
    if (u->wv) {
        u->wv->remove_NavigationStarting(reg->navStart);
        u->wv->remove_ContentLoading(reg->contentLoading);
        u->wv->remove_SourceChanged(reg->sourceChanged);
        u->wv->remove_HistoryChanged(reg->historyChanged);
        u->wv->remove_NavigationCompleted(reg->navCompleted);
        u->wv->remove_DocumentTitleChanged(reg->docTitle);
        u->wv->remove_NewWindowRequested(reg->newWindow);
        u->wv->remove_WebMessageReceived(reg->webMessage);
        u->wv->remove_ProcessFailed(reg->processFailed);
        u->wv->remove_ContainsFullScreenElementChanged(reg->fullScreen);
        u->wv->remove_WindowCloseRequested(reg->windowClose);
        u->wv->remove_PermissionRequested(reg->permission);
        u->wv->remove_ScriptDialogOpening(reg->scriptDialog);
        u->wv->remove_WebResourceRequested(reg->webResource);
        ICoreWebView2_2* w2 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_2), (void**)&w2)) && w2) { w2->remove_DOMContentLoaded(reg->domContentLoaded); w2->remove_WebResourceResponseReceived(reg->webResourceResponse); w2->Release(); }
        ICoreWebView2_4* w4 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_4), (void**)&w4)) && w4) { w4->remove_DownloadStarting(reg->downloadStarting); w4->remove_FrameCreated(reg->frameCreated); w4->Release(); }
        ICoreWebView2_5* w5 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_5), (void**)&w5)) && w5) { w5->remove_ClientCertificateRequested(reg->clientCert); w5->Release(); }
        ICoreWebView2_8* w8 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_8), (void**)&w8)) && w8) { w8->remove_IsDocumentPlayingAudioChanged(reg->audioPlaying); w8->remove_IsMutedChanged(reg->isMuted); w8->Release(); }
        ICoreWebView2_10* w10 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_10), (void**)&w10)) && w10) { w10->remove_BasicAuthenticationRequested(reg->basicAuth); w10->Release(); }
        ICoreWebView2_11* w11 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_11), (void**)&w11)) && w11) { w11->remove_ContextMenuRequested(reg->contextMenu); w11->Release(); }
        ICoreWebView2_12* w12 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_12), (void**)&w12)) && w12) { w12->remove_StatusBarTextChanged(reg->statusBar); w12->Release(); }
        ICoreWebView2_14* w14 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_14), (void**)&w14)) && w14) { w14->remove_ServerCertificateErrorDetected(reg->certError); w14->Release(); }
        ICoreWebView2_15* w15 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_15), (void**)&w15)) && w15) { w15->remove_FaviconChanged(reg->favicon); w15->Release(); }
        ICoreWebView2_18* w18 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_18), (void**)&w18)) && w18) { w18->remove_LaunchingExternalUriScheme(reg->externalUri); w18->Release(); }
        ICoreWebView2_24* w24 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_24), (void**)&w24)) && w24) { w24->remove_NotificationReceived(reg->notification); w24->Release(); }
        ICoreWebView2_25* w25 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_25), (void**)&w25)) && w25) { w25->remove_SaveAsUIShowing(reg->saveAs); w25->Release(); }
        ICoreWebView2_27* w27 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_27), (void**)&w27)) && w27) { w27->remove_ScreenCaptureStarting(reg->screenCapture); w27->Release(); }
    }
    GlobalFree(reg);
    u->evReg = nullptr;
}
static void wvPrepareUnitClose(Unit* u) {
    if (!u) return;
    wvUnregisterEvents(u);
    wvCancelUnitTasks(u);
    wvCancelUnitWait(u);
    evqClear(u);
}

static void wvCreateController(Unit* u) {
    if (!u || u->ctrl || u->creating) return;
    ICoreWebView2Environment* env = u->env ? u->env : g_env;
    if (!env) return;
    if (u->env) { if (!u->envReady) return; }
    else if (!g_envReady) return;
    ensureEvHandlers(u);
    u->creating = TRUE;
    { char lb[160]; char* q = lb; q = appS(q, "[wv2] CreateController slot="); q = appI(q, u->slot); q = appS(q, " hwnd="); q = appH(q, (unsigned long long)(uintptr_t)u->hwnd); *q = 0; logLine(lb); }
    BOOL started = FALSE;
    BOOL needOpts = (u->cfgCacheMode == 2) || (u->cfgProfileName[0] != 0);
    if (needOpts) {
        ICoreWebView2Environment10* e10 = nullptr;
        if (SUCCEEDED(env->QueryInterface(__uuidof(ICoreWebView2Environment10), (void**)&e10)) && e10) {
            ICoreWebView2ControllerOptions* opts = nullptr;
            if (SUCCEEDED(e10->CreateCoreWebView2ControllerOptions(&opts)) && opts) {
                if (u->cfgCacheMode == 2) opts->put_IsInPrivateModeEnabled(TRUE);
                if (u->cfgProfileName[0]) {
                    wchar_t* wp = utf8Dup(u->cfgProfileName);
                    if (wp) { opts->put_ProfileName(wp); GlobalFree(wp); }
                }
                HRESULT ihr = e10->CreateCoreWebView2ControllerWithOptions(u->hwnd, opts, &g_ev[u->slot].ctrl);
                logHr("CreateControllerWithOptions", ihr);
                if (SUCCEEDED(ihr)) started = TRUE;
                else { u->creating = FALSE; wvSetError(u, ihr, "CreateController", "profile/inprivate controller options failed"); }
                opts->Release();
                e10->Release();
                if (!started) return;
            } else {
                e10->Release();
                u->creating = FALSE; wvSetError(u, E_OUTOFMEMORY, "CreateController", "CreateCoreWebView2ControllerOptions failed");
                return;
            }
        }
    }
    if (!started) {
        HRESULT hr = env->CreateCoreWebView2Controller(u->hwnd, &g_ev[u->slot].ctrl);
        logHr("CreateController", hr);
        if (FAILED(hr)) { u->creating = FALSE; wvSetError(u, hr, "CreateController", "CreateCoreWebView2Controller failed"); }
    }
}

static void wvOnControllerReady(Unit* u, HRESULT hr, ICoreWebView2Controller* ctrl) {
    { char lb[160]; char* q = lb; q = appS(q, "[wv2] CtrlInvoke slot="); q = appI(q, u ? u->slot : -1); q = appS(q, " hr="); q = appH(q, (unsigned long long)(unsigned int)hr); *q = 0; logLine(lb); }
    if (!u || !u->used) { if (ctrl) { ctrl->Close(); ctrl->Release(); } return; }
    u->creating = FALSE;
    if (FAILED(hr) || !ctrl) return;
    if (u->ctrl) { u->ctrl->Close(); u->ctrl->Release(); }
    u->ctrl = ctrl; u->ctrl->AddRef();
    ICoreWebView2* wv = nullptr;
    ctrl->get_CoreWebView2(&wv);
    u->wv = wv;
    if (!wv) { logLine("[wv2] no ICoreWebView2"); return; }
    RECT rc; GetClientRect(u->hwnd, &rc);
    u->ctrl->put_Bounds(rc);
    u->ctrl->put_IsVisible(TRUE);
    wvApplySettings(u);
    appApplyDefaultBackground(u);
    if (!u->design) { wvRegisterEvents(u); resourceApplyRules(u); }
    u->ready = TRUE;
    if (!u->design) wvApplyCacheDisable(u);
    if (!u->design) advOnControllerReady(u);
    if (u->design) {
        logLine("[wv2] design preview controller ready");
        SetTimer(u->hwnd, 7, 200, nullptr);
        if (u->pendingHtml) {
            wchar_t* w = utf8Dup(u->pendingHtml);
            if (w) { if (SUCCEEDED(u->wv->NavigateToString(w))) u->hasPage = TRUE; GlobalFree(w); }
            GlobalFree(u->pendingHtml); u->pendingHtml = nullptr;
        } else {
            const char* url = u->pendingUrl[0] ? u->pendingUrl : u->propStr[P_URL];
            if (url[0]) wvNavigate(u, url);
        }
        if (u->hwnd) InvalidateRect(u->hwnd, nullptr, TRUE);
        return;
    }
    logLine("[wv2] controller ready");
    wvMainFrameHandle(u);
    fireBrowserOnly(u, EV_CREATED);
    if (u->pendingHtml) {
        wchar_t* w = utf8Dup(u->pendingHtml);
        if (w) { if (SUCCEEDED(u->wv->NavigateToString(w))) u->hasPage = TRUE; GlobalFree(w); }
        GlobalFree(u->pendingHtml); u->pendingHtml = nullptr;
    } else {
        const char* url = u->pendingUrl[0] ? u->pendingUrl : u->propStr[P_URL];
        if (url[0]) wvNavigate(u, url);
    }
}

