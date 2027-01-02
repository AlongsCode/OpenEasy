// wv_resource.inc - resource interception module (WebResourceRequested / WebResourceResponseReceived)
static int resourceContextByText(const char* t) {
    if (!t) return (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL;
    if (strEqI(t, "文档") || strEqI(t, "document")) return (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT;
    if (strEqI(t, "样式表") || strEqI(t, "stylesheet") || strEqI(t, "css")) return (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_STYLESHEET;
    if (strEqI(t, "图片") || strEqI(t, "image")) return (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_IMAGE;
    if (strEqI(t, "媒体") || strEqI(t, "media")) return (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_MEDIA;
    if (strEqI(t, "字体") || strEqI(t, "font")) return (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_FONT;
    if (strEqI(t, "脚本") || strEqI(t, "script") || strEqI(t, "js")) return (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_SCRIPT;
    if (strEqI(t, "XHR") || strEqI(t, "xhr") || strEqI(t, "Ajax") || strEqI(t, "XMLHttpRequest")) return (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_XML_HTTP_REQUEST;
    if (strEqI(t, "Fetch") || strEqI(t, "fetch")) return (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_FETCH;
    if (strEqI(t, "其他") || strEqI(t, "other")) return (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_OTHER;
    return (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL;
}
static const char* resourceContextText(int ctx) {
    switch (ctx) {
    case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL: return "全部";
    case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT: return "文档";
    case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_STYLESHEET: return "样式表";
    case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_IMAGE: return "图片";
    case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_MEDIA: return "媒体";
    case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_FONT: return "字体";
    case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_SCRIPT: return "脚本";
    case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_XML_HTTP_REQUEST: return "XHR";
    case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_FETCH: return "Fetch";
    default: return "其他";
    }
}
static BOOL wildcardMatch(const char* pat, const char* text) {
    if (!pat || !text) return FALSE;
    if (lstrcmpA(pat, "*") == 0) return TRUE;
    // simple '*' and '?' matcher (case-insensitive)
    const char* p = pat; const char* t = text;
    const char* star = nullptr; const char* ss = nullptr;
    while (*t) {
        char pc = *p, tc = *t;
        if (pc >= 'A' && pc <= 'Z') pc = (char)(pc - 'A' + 'a');
        if (tc >= 'A' && tc <= 'Z') tc = (char)(tc - 'A' + 'a');
        if (*p == '?' || pc == tc) { p++; t++; }
        else if (*p == '*') { star = p++; ss = t; }
        else if (star) { p = star + 1; t = ++ss; }
        else return FALSE;
    }
    while (*p == '*') p++;
    return *p == 0;
}
static BOOL resourceRuleMatches(Unit* u, const char* url) {
    if (!u || u->ruleCount <= 0) return FALSE;
    for (int i = 0; i < u->ruleCount; i++) if (wildcardMatch(u->rulePattern[i], url)) return TRUE;
    return FALSE;
}
static BOOL resourceAddRule(Unit* u, const char* pattern, const char* typeText) {
    if (!u || !pattern || !pattern[0]) return FALSE;
    if (u->ruleCount >= 16) return FALSE;
    int ctx = resourceContextByText(typeText && typeText[0] ? typeText : "全部");
    copyA(u->rulePattern[u->ruleCount], pattern, 256);
    u->ruleCtx[u->ruleCount] = ctx;
    u->ruleCount++;
    if (u->ready && u->wv) {
        wchar_t* wp = utf8Dup(pattern);
        if (wp) { HRESULT hr = u->wv->AddWebResourceRequestedFilter(wp, (COREWEBVIEW2_WEB_RESOURCE_CONTEXT)ctx); GlobalFree(wp); advSyncReplaceFilter(u); return SUCCEEDED(hr); }
    }
    return TRUE;
}
static BOOL resourceClearRules(Unit* u) {
    if (!u) return FALSE;
    if (u->ready && u->wv) {
        for (int i = 0; i < u->ruleCount; i++) {
            wchar_t* wp = utf8Dup(u->rulePattern[i]);
            if (wp) { u->wv->RemoveWebResourceRequestedFilter(wp, (COREWEBVIEW2_WEB_RESOURCE_CONTEXT)u->ruleCtx[i]); GlobalFree(wp); }
        }
    }
    u->ruleCount = 0;
    advSyncReplaceFilter(u);
    return TRUE;
}
static void resourceApplyRules(Unit* u) {
    if (!u || !u->wv) return;
    for (int i = 0; i < u->ruleCount; i++) {
        wchar_t* wp = utf8Dup(u->rulePattern[i]);
        if (wp) { u->wv->AddWebResourceRequestedFilter(wp, (COREWEBVIEW2_WEB_RESOURCE_CONTEXT)u->ruleCtx[i]); GlobalFree(wp); }
    }
}

static void finalizeResourceRequest(RequestObj* r) {
    if (!r || r->finalized) return;
    r->finalized = TRUE;
    if (r->wrReq && r->wrArgs) {
        requestApplyNative(r);
        if (!r->customRespHandle && r->env) advApplyReplaceRule(r->unit, r);
        if (r->customRespHandle) {
            ResponseObj* resp = getResponse(r->customRespHandle);
            if (resp && r->env) {
                IStream* st = nullptr;
                if (resp->body && resp->bodyLen > 0) {
                    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)resp->bodyLen);
                    if (hg) {
                        void* p = GlobalLock(hg);
                        if (p) { copyBytes(p, resp->body, (unsigned)resp->bodyLen); GlobalUnlock(hg); }
                        if (FAILED(CreateStreamOnHGlobal(hg, TRUE, &st))) { GlobalFree(hg); st = nullptr; }
                    }
                }
                wchar_t* wreason = utf8Dup(resp->statusText[0] ? resp->statusText : "OK");
                char* hdrbuf = (char*)GlobalAlloc(GPTR, 9000);
                if (hdrbuf) {
                    copyA(hdrbuf, resp->headers, 9000);
                    char ct[128];
                    if (resp->mime[0] && !headerGetValue(hdrbuf, "Content-Type", ct, sizeof(ct))) {
                        SB hb; sbInit(&hb); sbApp(&hb, "Content-Type: "); sbApp(&hb, resp->mime);
                        if (resp->charset[0]) { sbApp(&hb, "; charset="); sbApp(&hb, resp->charset); }
                        sbApp(&hb, "\r\n"); if (hdrbuf[0]) sbApp(&hb, hdrbuf);
                        copyA(hdrbuf, hb.p ? hb.p : "", 9000); sbFree(&hb);
                    }
                    wchar_t* wheaders = utf8Dup(hdrbuf);
                    ICoreWebView2WebResourceResponse* wr = nullptr;
                    if (SUCCEEDED(r->env->CreateWebResourceResponse(st, resp->status, wreason, wheaders, &wr)) && wr) {
                        r->wrArgs->put_Response(wr);
                        wr->Release();
                    }
                    if (wheaders) GlobalFree(wheaders);
                    GlobalFree(hdrbuf);
                }
                if (wreason) GlobalFree(wreason);
                if (st) st->Release();
            }
            releaseHandle(r->customRespHandle);
            r->customRespHandle = 0;
        } else if (r->canceled && r->env) {
            wchar_t* wheaders = utf8Dup("Content-Type: text/plain; charset=utf-8\r\n");
            wchar_t* wreason = utf8Dup("Blocked");
            ICoreWebView2WebResourceResponse* wr = nullptr;
            if (SUCCEEDED(r->env->CreateWebResourceResponse(nullptr, 403, wreason, wheaders, &wr)) && wr) {
                r->wrArgs->put_Response(wr);
                wr->Release();
            }
            if (wheaders) GlobalFree(wheaders);
            if (wreason) GlobalFree(wreason);
        }
    }
    if (r->deferral) { r->deferral->Complete(); r->deferral->Release(); r->deferral = nullptr; }
    if (r->wrArgs) { r->wrArgs->Release(); r->wrArgs = nullptr; }
    if (r->wrReq) { r->wrReq->Release(); r->wrReq = nullptr; }
    if (r->env) { r->env->Release(); r->env = nullptr; }
}
static void resourceResponseHook(void* arg) {
    int* hs = (int*)arg;
    if (!hs) return;
    if (hs[0]) releaseHandle(hs[0]);
    if (hs[1]) releaseHandle(hs[1]);
    GlobalFree(hs);
}

static void resourceFilterDoneHook(void* arg) {
    RequestObj* r = (RequestObj*)arg;
    if (!r) return;
    int respH = r->eventRespHandle;
    ResponseObj* ro = getResponse(respH);
    if (ro && ro->modified && !r->customRespHandle) {
        r->customRespHandle = respH;
        retainHandle(respH);
    }
    r->eventRespHandle = 0;
    finalizeResourceRequest(r);
    if (respH) releaseHandle(respH);
    int h = r->handle;
    if (h) releaseHandle(h);
}
static void resourceRequestHook(void* arg);

static void resourceAfterLoadHook(void* arg) {
    RequestObj* r = (RequestObj*)arg;
    if (!r) return;
    Unit* u = r->unit;
    if (!u || !u->used || !eventBitSet(u, EV_RESOURCE_FILTER)) {
        finalizeResourceRequest(r);
        int h = r->handle;
        if (h) releaseHandle(h);
        return;
    }
    int respH = createResponseObj();
    ResponseObj* ro = getResponse(respH);
    if (ro) { ro->modified = FALSE; ro->status = 200; copyA(ro->statusText, "OK", 128); copyA(ro->mime, "text/plain", 128); }
    if (!respH) {
        finalizeResourceRequest(r);
        int h = r->handle;
        if (h) releaseHandle(h);
        return;
    }
    r->eventRespHandle = respH;
    fireBrowserFrameReqRespFilter(u, EV_RESOURCE_FILTER, r->handle, respH, respH, resourceFilterDoneHook, r);
}
static void resourceRequestHook(void* arg) {
    RequestObj* r = (RequestObj*)arg;
    if (!r) return;
    if (!r->finalized) finalizeResourceRequest(r);
    int h = r->handle;
    if (h) releaseHandle(h);
}

static void resourceOnRequested(Unit* u, ICoreWebView2WebResourceRequestedEventArgs* args) {
    if (!u || u->design || !args) return;
    if (!eventBitSet(u, EV_RESOURCE_REQUEST) && !eventBitSet(u, EV_RESOURCE_FILTER) && !advHasReplaceRule(u)) return;
    int handle = createRequestObj(u, REQ_KIND_RESOURCE);
    RequestObj* r = getRequest(handle);
    if (!r) return;
    copyA(r->method, "GET", 32);
    ICoreWebView2WebResourceRequest* wreq = nullptr;
    if (SUCCEEDED(args->get_Request(&wreq)) && wreq) {
        LPWSTR uri = nullptr;
        if (SUCCEEDED(wreq->get_Uri(&uri)) && uri) { char* s = wideDup(uri); if (s) { copyA(r->url, s, 2048); GlobalFree(s); } CoTaskMemFree(uri); }
        LPWSTR m = nullptr;
        if (SUCCEEDED(wreq->get_Method(&m)) && m) { char* s = wideDup(m); if (s) { copyA(r->method, s, 32); GlobalFree(s); } CoTaskMemFree(m); }
        ComRef<ICoreWebView2HttpRequestHeaders> hh;
        if (SUCCEEDED(wreq->get_Headers(hh.addr())) && hh) headersFromRequest(hh.get(), r->headers, sizeof(r->headers));
        ComRef<IStream> content;
        if (SUCCEEDED(wreq->get_Content(content.addr())) && content) readStreamAlloc(content.get(), &r->postData, &r->postLen, 16 * 1024 * 1024);
        r->wrReq = wreq;
    }
    args->AddRef();
    r->wrArgs = args;
    COREWEBVIEW2_WEB_RESOURCE_CONTEXT ctx = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL;
    args->get_ResourceContext(&ctx);
    r->resourceContext = (int)ctx;
    ComRef<ICoreWebView2_2> w2;
    if (u->wv && SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_2), (void**)w2.addr())) && w2) {
        w2->get_Environment(&r->env);
    }
    ICoreWebView2Deferral* def = nullptr;
    if (SUCCEEDED(args->GetDeferral(&def))) r->deferral = def;
    if (eventBitSet(u, EV_RESOURCE_REQUEST)) fireBrowserFrameReq(u, EV_RESOURCE_REQUEST, handle, resourceAfterLoadHook, r);
    else resourceAfterLoadHook(r);
}

static void resourceOnResponseReceived(Unit* u, ICoreWebView2WebResourceResponseReceivedEventArgs* args) {
    if (!u || u->design || !args) return;
    if (!eventBitSet(u, EV_RESOURCE_RESPONSE)) return;
    if (u->ruleCount <= 0) return;
    ICoreWebView2WebResourceRequest* wreq = nullptr;
    ICoreWebView2WebResourceResponseView* wresp = nullptr;
    args->get_Request(&wreq);
    args->get_Response(&wresp);
    char url[2048]; url[0] = 0;
    if (wreq) {
        LPWSTR uri = nullptr;
        if (SUCCEEDED(wreq->get_Uri(&uri)) && uri) { char* s = wideDup(uri); if (s) { copyA(url, s, 2048); GlobalFree(s); } CoTaskMemFree(uri); }
    }
    if (!resourceRuleMatches(u, url)) {
        if (wreq) wreq->Release();
        if (wresp) wresp->Release();
        return;
    }
    int reqH = createRequestObj(u, REQ_KIND_RESOURCE);
    RequestObj* r = getRequest(reqH);
    if (r && wreq) {
        copyA(r->url, url, 2048);
        copyA(r->method, "GET", 32);
        LPWSTR m = nullptr;
        if (SUCCEEDED(wreq->get_Method(&m)) && m) { char* s = wideDup(m); if (s) { copyA(r->method, s, 32); GlobalFree(s); } CoTaskMemFree(m); }
        ComRef<ICoreWebView2HttpRequestHeaders> hh;
        if (SUCCEEDED(wreq->get_Headers(hh.addr())) && hh) headersFromRequest(hh.get(), r->headers, sizeof(r->headers));
    }
    int respH = createResponseObj();
    ResponseObj* ro = getResponse(respH);
    if (ro && wresp) {
        INT status = 0;
        LPWSTR reason = nullptr;
        wresp->get_StatusCode(&status);
        wresp->get_ReasonPhrase(&reason);
        ro->status = status;
        if (reason) { char* s = wideDup(reason); if (s) { copyA(ro->statusText, s, 128); GlobalFree(s); } CoTaskMemFree(reason); }
        ComRef<ICoreWebView2HttpResponseHeaders> hh;
        if (SUCCEEDED(wresp->get_Headers(hh.addr())) && hh) {
            headersFromResponse(hh.get(), ro->headers, sizeof(ro->headers));
        }
        char ct[256]; if (headerGetValue(ro->headers, "Content-Type", ct, sizeof(ct)) && ct[0]) copyA(ro->mime, ct, 128);
    }
    if (wreq) wreq->Release();
    if (ro && wresp) { ro->wrView = wresp; wresp = nullptr; }
    if (wresp) wresp->Release();
    int* hs = (int*)GlobalAlloc(GPTR, sizeof(int) * 2);
    if (!hs) { if (reqH) releaseHandle(reqH); if (respH) releaseHandle(respH); return; }
    hs[0] = reqH; hs[1] = respH;
    fireBrowserFrameReqResp(u, EV_RESOURCE_RESPONSE, reqH, respH, resourceResponseHook, hs);
}
