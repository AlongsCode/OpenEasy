// auto-split from wv_events.inc v4.10
// ---------------------------------------------------------------------------
// CDP event subscription + console / error / WebSocket / network dispatch
// ---------------------------------------------------------------------------
struct CdpSub { BOOL used; BOOL internal; BOOL userSub; Unit* u; char name[128]; ICoreWebView2DevToolsProtocolEventReceiver* recv; EventRegistrationToken token; };
static CdpSub* g_cdpSubs = nullptr;
static int g_cdpSubCap = 0;
static BOOL ensureCdpSubCap(int need) {
    if (need <= g_cdpSubCap) return TRUE;
    int nc = g_cdpSubCap ? g_cdpSubCap : 256;
    while (nc < need) nc *= 2;
    if (nc > 65536) return FALSE;
    CdpSub* ns = (CdpSub*)GlobalAlloc(GPTR, (SIZE_T)nc * sizeof(CdpSub));
    if (!ns) return FALSE;
    if (g_cdpSubs) { copyBytes(ns, g_cdpSubs, (unsigned)(g_cdpSubCap * sizeof(CdpSub))); GlobalFree(g_cdpSubs); }
    g_cdpSubs = ns; g_cdpSubCap = nc;
    return TRUE;
}
static void cdpDispatch(Unit* u, const char* name, const char* json, BOOL emitGeneric);
static void advOnTargetEvent(Unit* u, const char* name, const char* json);
static void fireNetRequestEv(Unit* u, const char* id, const char* url, const char* method, const char* initJson, const char* stackJson) {
    uintptr_t objs[6] = { (uintptr_t)u, 0, 0, 0, 0, 0 };
    int kinds[6] = { 3, 0, 0, 0, 0, 0 };
    const char* t[6] = { nullptr, id ? id : "", url ? url : "", method ? method : "", initJson ? initJson : "null", stackJson ? stackJson : "null" };
    fireEventHookEx(u, EV_NET_REQUEST, 6, t, nullptr, kinds, objs, nullptr, nullptr);
}
struct CdpEventReceivedHandler : HandlerBase<ICoreWebView2DevToolsProtocolEventReceivedEventHandler> {
    int slot;
    CdpEventReceivedHandler(int s = -1) : HandlerBase<ICoreWebView2DevToolsProtocolEventReceivedEventHandler>(nullptr), slot(s) {}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2DevToolsProtocolEventReceivedEventArgs* args) override {
        (void)sender;
        CdpSub* s = (g_cdpSubs && slot >= 0 && slot < g_cdpSubCap) ? &g_cdpSubs[slot] : nullptr;
        if (!s || !s->used || !s->u || !s->u->used || !args) return S_OK;
        LPWSTR p = nullptr;
        if (SUCCEEDED(args->get_ParameterObjectAsJson(&p)) && p) {
            char* j = wideDup(p);
            if (j) { cdpDispatch(s->u, s->name, j, s->userSub); GlobalFree(j); }
            CoTaskMemFree(p);
        }
        return S_OK;
    }
};
static void cdpEnableDomain(Unit* u, const wchar_t* method);
static BOOL cdpSubscribe(Unit* u, const char* name, BOOL internal) {
    if (!u || !u->wv || !name || !name[0]) return FALSE;
    if (!ensureCdpSubCap(1)) return FALSE;
    for (int i = 0; i < g_cdpSubCap; i++) if (g_cdpSubs[i].used && g_cdpSubs[i].u == u && lstrcmpA(g_cdpSubs[i].name, name) == 0) {
        if (!internal) g_cdpSubs[i].userSub = TRUE;
        return TRUE;
    }
    int slot = -1;
    for (int i = 0; i < g_cdpSubCap; i++) if (!g_cdpSubs[i].used) { slot = i; break; }
    if (slot < 0) {
        int oldCap = g_cdpSubCap;
        if (!ensureCdpSubCap(oldCap + 1)) return FALSE;
        slot = oldCap;
    }
    wchar_t* wn = utf8Dup(name);
    if (!wn) return FALSE;
    ICoreWebView2DevToolsProtocolEventReceiver* recv = nullptr;
    HRESULT hr = u->wv->GetDevToolsProtocolEventReceiver(wn, &recv);
    GlobalFree(wn);
    if (FAILED(hr) || !recv) return FALSE;
    CdpSub* s = &g_cdpSubs[slot];
    zeroBytes(s, (unsigned)sizeof(CdpSub));
    s->used = TRUE; s->internal = internal; s->userSub = internal ? FALSE : TRUE; s->u = u; s->recv = recv;
    copyA(s->name, name, sizeof(s->name));
    CdpEventReceivedHandler* h = wvHeapHandler<CdpEventReceivedHandler>(slot);
    EventRegistrationToken tok; tok.value = 0;
    hr = h ? recv->add_DevToolsProtocolEventReceived(h, &tok) : E_OUTOFMEMORY;
    if (h) h->Release();
    if (FAILED(hr)) { recv->Release(); zeroBytes(s, (unsigned)sizeof(CdpSub)); return FALSE; }
    s->token = tok;
    if (!internal) {
        const char* dot = name; while (*dot && *dot != '.') dot++;
        if (*dot == '.' && dot > name) {
            char dom[64]; int n = (int)(dot - name); if (n > 55) n = 55;
            for (int i = 0; i < n; i++) dom[i] = name[i];
            dom[n] = 0; catA(dom, ".enable", sizeof(dom));
            wchar_t* wm = utf8Dup(dom);
            if (wm) { cdpEnableDomain(u, wm); GlobalFree(wm); }
        }
    }
    return TRUE;
}
static BOOL cdpUnsubscribe(Unit* u, const char* name) {
    if (!u || !name || !g_cdpSubs) return FALSE;
    for (int i = 0; i < g_cdpSubCap; i++) {
        CdpSub* s = &g_cdpSubs[i];
        if (s->used && s->u == u && lstrcmpA(s->name, name) == 0) {
            if (s->recv) { s->recv->remove_DevToolsProtocolEventReceived(s->token); s->recv->Release(); s->recv = nullptr; }
            zeroBytes(s, (unsigned)sizeof(CdpSub));
            return TRUE;
        }
    }
    return FALSE;
}
static void cdpCleanupUnit(Unit* u) {
    if (!u || !g_cdpSubs) return;
    for (int i = 0; i < g_cdpSubCap; i++) {
        CdpSub* s = &g_cdpSubs[i];
        if (s->used && s->u == u) {
            if (s->recv) { s->recv->remove_DevToolsProtocolEventReceived(s->token); s->recv->Release(); s->recv = nullptr; }
            zeroBytes(s, (unsigned)sizeof(CdpSub));
        }
    }
}

static WValue* wvCdpGet(WMap* m, const char* key) {
    if (!m || !key) return nullptr;
    for (int i = 0; i < m->count; i++) if (strEq(m->items[i].key, key)) return &m->items[i].value;
    return nullptr;
}
static void wvCdpValText(const WValue* v, SB* out) {
    if (!v || !out) return;
    if (v->type == WV_TEXT) sbApp(out, v->text ? v->text : "");
    else if (v->type == WV_INT) { char b[32]; wsprintfA(b, "%d", v->i); sbApp(out, b); }
    else if (v->type == WV_DOUBLE) wwriteJsonDouble(out, v->dbl);
    else if (v->type == WV_BOOL) sbApp(out, v->b ? "true" : "false");
    else if (v->type == WV_NULL) sbApp(out, "null");
    else { char* tmp = (char*)GlobalAlloc(GPTR, 4096); if (tmp) { tmp[0] = 0; wvalToJsonText(v, tmp, 4096); sbApp(out, tmp); GlobalFree(tmp); } }
}
static void wvCdpCollectConsoleArgs(WMap* root, SB* out) {
    if (!out) return;
    WValue* args = wvCdpGet(root, "args");
    BOOL first = TRUE, found = FALSE;
    if (args && args->type == WV_LIST && args->list) {
        for (int i = 0; i < args->list->count; i++) {
            WValue* item = &args->list->items[i];
            if (item->type != WV_MAP || !item->map) continue;
            WValue* val = wvCdpGet(item->map, "value");
            WValue* desc = wvCdpGet(item->map, "description");
            if (!val && !desc) continue;
            if (!first) sbCh(out, ' '); first = FALSE; found = TRUE;
            if (val) wvCdpValText(val, out);
            else if (desc) wvCdpValText(desc, out);
        }
    }
    if (!found && args && args->type == WV_MAP && args->map) {
        WValue* val = wvCdpGet(args->map, "value");
        if (val) { wvCdpValText(val, out); found = TRUE; }
    }
    (void)found;
}
static void cdpDispatch(Unit* u, const char* name, const char* json, BOOL emitGeneric) {
    if (!u || !u->used || !name || !json) return;
    if (emitGeneric) fireBrowserTextText(u, EV_CDP_EVENT, name, json);
    advDebugLogEvent(u, name, json);
    if (strEq(name, "Fetch.requestPaused")) { advOnFetchPaused(u, json); return; }
    if (strEq(name, "Runtime.executionContextCreated")) { advOnExecContextCreated(u, json); return; }
    if (strEq(name, "Runtime.executionContextDestroyed")) { advOnExecContextDestroyed(u, json); return; }
    if (strEq(name, "Runtime.executionContextsCleared")) { advOnExecContextsCleared(u); return; }
    if (strEq(name, "Debugger.paused")) { advOnDebuggerPaused(u, json); return; }
    if (strEq(name, "Debugger.resumed")) { advOnDebuggerResumed(u); return; }
    if (strEq(name, "Page.fileChooserOpened")) { advOnFileChooserOpened(u, json); return; }
    if (strEq(name, "Debugger.scriptParsed")) { advOnScriptParsed(u, json, ""); return; }
    if (strEq(name, "Target.attachedToTarget") || strEq(name, "Target.detachedFromTarget") || strEq(name, "Target.receivedMessageFromTarget")) { advOnTargetEvent(u, name, json); return; }
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(json, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return; }
    WMap* m = root.map;
    if (strEq(name, "Runtime.consoleAPICalled")) {
        SB level, src, msg; sbInit(&level); sbInit(&src); sbInit(&msg);
        WValue* v = wvCdpGet(m, "type"); if (v && v->type == WV_TEXT) sbApp(&level, v->text ? v->text : "");
        WValue* st = wvCdpGet(m, "stackTrace");
        if (st && st->type == WV_MAP && st->map) {
            WValue* cf = wvCdpGet(st->map, "callFrames");
            if (cf && cf->type == WV_LIST && cf->list && cf->list->count > 0) {
                WValue* f0 = &cf->list->items[0];
                if (f0->type == WV_MAP && f0->map) {
                    WValue* uu = wvCdpGet(f0->map, "url"); if (uu && uu->type == WV_TEXT) sbApp(&src, uu->text ? uu->text : "");
                }
            }
        }
        wvCdpCollectConsoleArgs(m, &msg);
        long long line = 0;
        if (st && st->type == WV_MAP && st->map) { WValue* cf = wvCdpGet(st->map, "callFrames"); if (cf && cf->type == WV_LIST && cf->list && cf->list->count > 0) { WValue* f0 = &cf->list->items[0]; if (f0->type == WV_MAP && f0->map) { WValue* ln = wvCdpGet(f0->map, "lineNumber"); if (ln && ln->type == WV_INT) line = ln->i; } } }
        fireBrowserText3Int(u, EV_CONSOLE, level.p ? level.p : "", msg.p ? msg.p : "", src.p ? src.p : "", line);
        sbFree(&level); sbFree(&src); sbFree(&msg);
    } else if (strEq(name, "Runtime.exceptionThrown")) {
        SB msg, src, txt, desc; sbInit(&msg); sbInit(&src); sbInit(&txt); sbInit(&desc);
        long long line = 0;
        WValue* ex = wvCdpGet(m, "exceptionDetails");
        if (ex && ex->type == WV_MAP && ex->map) {
            WValue* v = wvCdpGet(ex->map, "text"); if (v && v->type == WV_TEXT) sbApp(&txt, v->text ? v->text : "");
            v = wvCdpGet(ex->map, "url"); if (v && v->type == WV_TEXT) sbApp(&src, v->text ? v->text : "");
            v = wvCdpGet(ex->map, "lineNumber"); if (v && v->type == WV_INT) line = v->i;
            WValue* eo = wvCdpGet(ex->map, "exception");
            if (eo && eo->type == WV_MAP && eo->map) { v = wvCdpGet(eo->map, "description"); if (v && v->type == WV_TEXT) sbApp(&desc, v->text ? v->text : ""); }
        }
        if (desc.p && desc.p[0]) {
            if (txt.p && txt.p[0] && !strStarts(desc.p, txt.p)) { sbApp(&msg, txt.p); sbApp(&msg, ": "); sbApp(&msg, desc.p); }
            else sbApp(&msg, desc.p);
        } else sbApp(&msg, txt.p ? txt.p : "");
        fireBrowserText2Int(u, EV_SCRIPT_ERROR, msg.p ? msg.p : "", src.p ? src.p : "", line);
        sbFree(&msg); sbFree(&src); sbFree(&txt); sbFree(&desc);
    } else if (strEq(name, "Network.webSocketCreated")) {
        SB id, url; sbInit(&id); sbInit(&url);
        WValue* v = wvCdpGet(m, "requestId"); if (v && v->type == WV_TEXT) sbApp(&id, v->text ? v->text : "");
        v = wvCdpGet(m, "url"); if (v && v->type == WV_TEXT) sbApp(&url, v->text ? v->text : "");
        fireBrowserTextText(u, EV_WS_CREATED, id.p ? id.p : "", url.p ? url.p : "");
        sbFree(&id); sbFree(&url);
    } else if (strEq(name, "Network.webSocketFrameSent") || strEq(name, "Network.webSocketFrameReceived")) {
        SB id, data, kind; sbInit(&id); sbInit(&data); sbInit(&kind);
        WValue* v = wvCdpGet(m, "requestId"); if (v && v->type == WV_TEXT) sbApp(&id, v->text ? v->text : "");
        WValue* resp = wvCdpGet(m, "response");
        if (resp && resp->type == WV_MAP && resp->map) {
            WValue* pv = wvCdpGet(resp->map, "payloadData"); if (pv && pv->type == WV_TEXT) sbApp(&data, pv->text ? pv->text : "");
            WValue* ov = wvCdpGet(resp->map, "opcode"); if (ov && ov->type == WV_INT) sbApp(&kind, ov->i == 2 ? "binary" : "text");
        }
        if (!data.p || !data.p[0]) { v = wvCdpGet(m, "payloadData"); if (v && v->type == WV_TEXT) sbApp(&data, v->text ? v->text : ""); }
        if (!kind.p || !kind.p[0]) sbApp(&kind, "text");
        fireBrowserText3(u, strEq(name, "Network.webSocketFrameSent") ? EV_WS_FRAME_SENT : EV_WS_FRAME_RECEIVED, id.p ? id.p : "", kind.p ? kind.p : "", data.p ? data.p : "");
        sbFree(&id); sbFree(&data); sbFree(&kind);
    } else if (strEq(name, "Network.webSocketClosed")) {
        SB id; sbInit(&id); WValue* v = wvCdpGet(m, "requestId"); if (v && v->type == WV_TEXT) sbApp(&id, v->text ? v->text : "");
        fireBrowserText(u, EV_WS_CLOSED, id.p ? id.p : "");
        sbFree(&id);
    } else if (strEq(name, "Network.requestWillBeSent")) {
        {
            SB rid, rurl, rmethod, rinit, rstack;
            sbInit(&rid); sbInit(&rurl); sbInit(&rmethod); sbInit(&rinit); sbInit(&rstack);
            WValue* v = wvCdpGet(m, "requestId"); if (v && v->type == WV_TEXT) sbApp(&rid, v->text ? v->text : "");
            long long wpid = 0; (void)wpid;
            { WValue* rq = wvCdpGet(m, "request"); if (rq && rq->type == WV_MAP && rq->map) { v = wvCdpGet(rq->map, "url"); if (v && v->type == WV_TEXT) sbApp(&rurl, v->text ? v->text : ""); v = wvCdpGet(rq->map, "method"); if (v && v->type == WV_TEXT) sbApp(&rmethod, v->text ? v->text : ""); } }
            if (!rmethod.len) sbApp(&rmethod, "GET");
            WValue* init = wvCdpGet(m, "initiator");
            if (init && init->type != WV_NULL) wwriteJsonValue(&rinit, init); else sbApp(&rinit, "null");
            WValue* stack = nullptr;
            if (init && init->type == WV_MAP && init->map) stack = wvCdpGet(init->map, "stack");
            if (!stack) stack = wvCdpGet(m, "stack");
            if (stack && stack->type != WV_NULL) wwriteJsonValue(&rstack, stack); else sbApp(&rstack, "null");
            fireNetRequestEv(u, rid.p ? rid.p : "", rurl.p ? rurl.p : "", rmethod.p ? rmethod.p : "", rinit.p ? rinit.p : "null", rstack.p ? rstack.p : "null");
            sbFree(&rid); sbFree(&rurl); sbFree(&rmethod); sbFree(&rinit); sbFree(&rstack);
        }
        WValue* rr = wvCdpGet(m, "redirectResponse");
        if (rr && rr->type == WV_MAP && rr->map) {
            SB id, oldUrl, newUrl; sbInit(&id); sbInit(&oldUrl); sbInit(&newUrl);
            WValue* v = wvCdpGet(m, "requestId"); if (v && v->type == WV_TEXT) sbApp(&id, v->text ? v->text : "");
            WValue* req = wvCdpGet(m, "request");
            if (req && req->type == WV_MAP && req->map) { v = wvCdpGet(req->map, "url"); if (v && v->type == WV_TEXT) sbApp(&oldUrl, v->text ? v->text : ""); }
            v = wvCdpGet(rr->map, "url"); if (v && v->type == WV_TEXT) sbApp(&newUrl, v->text ? v->text : "");
            long long status = 0; v = wvCdpGet(rr->map, "status"); if (v && v->type == WV_INT) status = v->i;
            if (newUrl.p && newUrl.p[0]) fireBrowserText4Int(u, EV_NET_REDIRECT, id.p ? id.p : "", oldUrl.p ? oldUrl.p : "", newUrl.p, "", status);
            sbFree(&id); sbFree(&oldUrl); sbFree(&newUrl);
        }
    } else if (strEq(name, "Network.loadingFinished")) {
        SB id, len; sbInit(&id); sbInit(&len);
        WValue* v = wvCdpGet(m, "requestId"); if (v && v->type == WV_TEXT) sbApp(&id, v->text ? v->text : "");
        v = wvCdpGet(m, "encodedDataLength"); if (v) wvCdpValText(v, &len);
        fireBrowserTextText(u, EV_NET_DONE, id.p ? id.p : "", len.p ? len.p : "");
        sbFree(&id); sbFree(&len);
    } else if (strEq(name, "Network.loadingFailed")) {
        SB id, err; sbInit(&id); sbInit(&err);
        WValue* v = wvCdpGet(m, "requestId"); if (v && v->type == WV_TEXT) sbApp(&id, v->text ? v->text : "");
        v = wvCdpGet(m, "errorText"); if (v && v->type == WV_TEXT) sbApp(&err, v->text ? v->text : "");
        if (!err.p || !err.p[0]) sbApp(&err, "加载失败");
        BOOL canceled = FALSE; v = wvCdpGet(m, "canceled"); if (v && v->type == WV_BOOL) canceled = v->b;
        fireBrowserText2Bool(u, EV_NET_FAILED, id.p ? id.p : "", err.p ? err.p : "", canceled);
        sbFree(&id); sbFree(&err);
    }
    wvalFree(&root);
}

struct CdpNoopHandler : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler> {
    CdpNoopHandler() : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(nullptr) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR json) override { (void)hr; (void)json; return S_OK; }
};
static CdpNoopHandler g_cdpNoopH;
static bool g_cdpNoopInit = false;
static void cdpEnableDomain(Unit* u, const wchar_t* method) {
    if (!u || !u->wv) return;
    if (!g_cdpNoopInit) { new (&g_cdpNoopH) CdpNoopHandler(); g_cdpNoopInit = true; }
    u->wv->CallDevToolsProtocolMethod(method, L"{}", &g_cdpNoopH);
}
static void wvInitCdpEvents(Unit* u) {
    if (!u || !u->wv) return;
    cdpSubscribe(u, "Runtime.consoleAPICalled", TRUE);
    cdpSubscribe(u, "Runtime.exceptionThrown", TRUE);
    cdpSubscribe(u, "Network.webSocketCreated", TRUE);
    cdpSubscribe(u, "Network.webSocketFrameSent", TRUE);
    cdpSubscribe(u, "Network.webSocketFrameReceived", TRUE);
    cdpSubscribe(u, "Network.webSocketClosed", TRUE);
    cdpSubscribe(u, "Network.requestWillBeSent", TRUE);
    cdpSubscribe(u, "Network.responseReceived", TRUE);
    cdpSubscribe(u, "Network.loadingFinished", TRUE);
    cdpSubscribe(u, "Network.loadingFailed", TRUE);
    cdpSubscribe(u, "Runtime.executionContextCreated", TRUE);
    cdpSubscribe(u, "Runtime.executionContextDestroyed", TRUE);
    cdpSubscribe(u, "Runtime.executionContextsCleared", TRUE);
    cdpEnableDomain(u, L"Runtime.enable");
    cdpEnableDomain(u, L"Network.enable");
}

