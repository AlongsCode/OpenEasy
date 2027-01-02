// auto-split from wv_commands.inc v4.10
// ---------------------------------------------------------------------------
// Frame class methods
// ---------------------------------------------------------------------------
extern "C" void __cdecl webview2_fnFrGetUrl(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FrameObj* f = frameFromThis(argc, args);
    if (!f) { setRetText(ret, ""); return; }
    if (f->isMain && f->u) {
        Unit* u = f->u;
        if (u->ready && u->wv) { LPWSTR src = nullptr; if (SUCCEEDED(u->wv->get_Source(&src)) && src) { char* s = wideDup(src); if (s) { copyA(u->curUrl, s, 1024); GlobalFree(s); } CoTaskMemFree(src); } }
        setRetText(ret, u->curUrl);
    } else setRetText(ret, f->url);
}
extern "C" void __cdecl webview2_fnFrGetName(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { FrameObj* f = frameFromThis(argc, args); setRetText(ret, f ? f->name : ""); }
extern "C" void __cdecl webview2_fnFrLoad(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FrameObj* f = frameFromThis(argc, args); if (!f) { setRetBool(ret, FALSE); return; }
    const char* url = mArgText(argc, args, 0);
    if (f->isMain && f->u) { setRetBool(ret, wvNavigate(f->u, url)); return; }
    setRetBool(ret, frameNavigateUrl(f, url));
}
extern "C" void __cdecl webview2_fnFrGetSource(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FrameObj* f = frameFromThis(argc, args); if (!f) { setRetText(ret, ""); return; }
    char* src = wvOutBuf(65536);
    if (src) frameExecScriptSync(f, "document.documentElement ? document.documentElement.outerHTML : ''", 5000, src, 65536);
    wvRetOwnedText(ret, src);
}
extern "C" void __cdecl webview2_fnFrIsMain(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { FrameObj* f = frameFromThis(argc, args); setRetBool(ret, f ? f->isMain : FALSE); }
extern "C" void __cdecl webview2_fnFrIsValid(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FrameObj* f = frameFromThis(argc, args); BOOL ok = f && !f->destroyed && f->u && f->u->used; setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFrExecScript(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FrameObj* f = frameFromThis(argc, args); if (!f) { setRetText(ret, ""); return; }
    char* out = wvOutBuf(65536);
    if (out) frameExecScriptSync(f, mArgText(argc, args, 0), 5000, out, 65536);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnFrRetain(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { FrameObj* f = frameFromThis(argc, args); if (!f) { setRetBool(ret, FALSE); return; } retainHandle(f->handle); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnFrRelease(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { FrameObj* f = frameFromThis(argc, args); if (!f) { setRetBool(ret, FALSE); return; } releaseHandle(f->handle); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnFrGetFormFill(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FrameObj* f = frameFromThis(argc, args);
    if (!f || !f->used || f->destroyed || !f->u || !f->u->used) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)createFormFillObj(f));
}

static void headerJsonValText(const WValue* v, char* out, int cap) {
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!v) return;
    if (v->type == WV_TEXT) copyA(out, v->text ? v->text : "", cap);
    else if (v->type == WV_INT) { char b[32]; wsprintfA(b, "%d", v->i); copyA(out, b, cap); }
    else if (v->type == WV_DOUBLE) { char b[64]; wsprintfA(b, "%.6f", v->dbl); copyA(out, b, cap); }
    else if (v->type == WV_BOOL) copyA(out, v->b ? "true" : "false", cap);
}
static BOOL headersApplyJson(char* lines, int cap, const char* json, BOOL replaceAll) {
    if (!lines || cap <= 0 || !json) return FALSE;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(json, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return FALSE; }
    if (replaceAll) lines[0] = 0;
    for (int i = 0; i < root.map->count; i++) {
        WKV* kv = &root.map->items[i];
        if (!kv->key || !kv->key[0]) continue;
        char val[2048]; headerJsonValText(&kv->value, val, sizeof(val));
        headerSetValue(lines, cap, kv->key, val);
    }
    wvalFree(&root);
    return TRUE;
}
static void requestClearNativeHeaders(RequestObj* r) {
    if (!r || !r->wrReq) return;
    ICoreWebView2HttpRequestHeaders* hh = nullptr;
    if (FAILED(r->wrReq->get_Headers(&hh)) || !hh) return;
    ICoreWebView2HttpHeadersCollectionIterator* it = nullptr;
    if (FAILED(hh->GetIterator(&it)) || !it) { hh->Release(); return; }
    SB names; sbInit(&names);
    BOOL has = FALSE; it->get_HasCurrentHeader(&has);
    while (has) {
        LPWSTR n = nullptr, v = nullptr;
        if (SUCCEEDED(it->GetCurrentHeader(&n, &v))) {
            char* ns = wideDup(n ? n : L"");
            if (ns) { sbApp(&names, ns); sbCh(&names, '\n'); GlobalFree(ns); }
            if (n) CoTaskMemFree(n); if (v) CoTaskMemFree(v);
        }
        BOOL moved = FALSE; it->MoveNext(&moved); has = moved;
    }
    it->Release();
    const char* q = names.p;
    while (q && *q) {
        const char* e = q; while (*e && *e != '\n') e++;
        if (e > q) {
            char name[256]; int n = (int)(e - q); if (n > 255) n = 255;
            for (int i = 0; i < n; i++) name[i] = q[i]; name[n] = 0;
            wchar_t* wn = utf8Dup(name);
            if (wn) { hh->RemoveHeader(wn); GlobalFree(wn); }
        }
        q = *e ? e + 1 : e;
    }
    sbFree(&names);
    hh->Release();
}
// ---------------------------------------------------------------------------
// Request class methods
// ---------------------------------------------------------------------------
extern "C" void __cdecl webview2_fnReqGetUrl(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); setRetText(ret, r ? r->url : ""); }
extern "C" void __cdecl webview2_fnReqSetUrl(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } copyA(r->url, mArgText(argc, args, 0), sizeof(r->url)); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnReqGetMethod(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); setRetText(ret, r ? r->method : ""); }
extern "C" void __cdecl webview2_fnReqSetMethod(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } copyA(r->method, mArgText(argc, args, 0), sizeof(r->method)); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnReqGetHeader(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); char val[2048]; val[0] = 0; if (r) headerGetValue(r->headers, mArgText(argc, args, 0), val, sizeof(val)); setRetText(ret, val); }
extern "C" void __cdecl webview2_fnReqGetHeaders(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); char* json = wvOutBuf(16384); if (json) headersToJsonText(r ? r->headers : "", json, 16384); wvRetOwnedText(ret, json); }
extern "C" void __cdecl webview2_fnReqSetHeader(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } headerSetValue(r->headers, sizeof(r->headers), mArgText(argc, args, 0), mArgText(argc, args, 1)); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnReqRemoveHeader(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; }
    const char* name = mArgText(argc, args, 0); headerRemoveValue(r->headers, sizeof(r->headers), name);
    if (r->wrReq) { ICoreWebView2HttpRequestHeaders* hh = nullptr; if (SUCCEEDED(r->wrReq->get_Headers(&hh)) && hh) { wchar_t* wn = utf8Dup(name); if (wn) { hh->RemoveHeader(wn); GlobalFree(wn); } hh->Release(); } }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnReqSetHeadersJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; }
    BOOL replaceAll = mArgBool(argc, args, 1);
    if (r->wrReq && replaceAll) requestClearNativeHeaders(r);
    BOOL ok = headersApplyJson(r->headers, (int)sizeof(r->headers), mArgText(argc, args, 0), replaceAll);
    if (ok && r->wrReq) requestApplyNative(r);
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnReqGetPostData(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); setRetText(ret, (r && r->postData) ? r->postData : ""); }
extern "C" void __cdecl webview2_fnReqSetPostData(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } requestSetPostData(r, mArgText(argc, args, 0)); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnReqGetPostDataLen(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); setRetInt(ret, r ? r->postLen : 0); }
extern "C" void __cdecl webview2_fnReqGetPostDataBase64(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    RequestObj* r = requestFromThis(argc, args);
    if (!r || !r->postData || r->postLen <= 0) { setRetText(ret, ""); return; }
    char* b = advBase64Encode((const unsigned char*)r->postData, r->postLen);
    setRetText(ret, b ? b : "");
    if (b) GlobalFree(b);
}
extern "C" void __cdecl webview2_fnReqSetPostDataBase64(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; }
    const char* s = mArgText(argc, args, 0); int outLen = 0;
    if (!s || !s[0]) { requestSetPostBytes(r, nullptr, 0); setRetBool(ret, TRUE); return; }
    unsigned char* bin = advBase64DecodeRange(s, cLenA(s), &outLen);
    if (!bin) { setRetBool(ret, FALSE); return; }
    requestSetPostBytes(r, (const char*)bin, outLen);
    GlobalFree(bin); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnReqGetId(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); setRetInt(ret, r ? r->handle : 0); }
extern "C" void __cdecl webview2_fnReqIsReadOnly(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); setRetBool(ret, !r || r->kind == REQ_KIND_NAV || (r->kind == REQ_KIND_RESOURCE && r->finalized)); }
extern "C" void __cdecl webview2_fnReqGetReferrer(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    RequestObj* r = requestFromThis(argc, args); char val[2048]; val[0] = 0;
    if (r) headerGetValue(r->headers, "Referer", val, sizeof(val));
    setRetText(ret, val);
}
extern "C" void __cdecl webview2_fnReqSetReferrer(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; }
    headerSetValue(r->headers, sizeof(r->headers), "Referer", mArgText(argc, args, 0));
    if (r->wrReq) requestApplyNative(r);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnReqIsUserGesture(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); setRetBool(ret, r ? r->userGesture : FALSE); }
extern "C" void __cdecl webview2_fnReqIsRedirect(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); setRetBool(ret, r ? r->isRedirect : FALSE); }
extern "C" void __cdecl webview2_fnReqGetResourceType(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); setRetText(ret, r ? resourceContextText(r->resourceContext) : ""); }
extern "C" void __cdecl webview2_fnReqCancel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } r->canceled = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnReqContinue(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } r->resolved = TRUE; if (r->kind == REQ_KIND_RESOURCE) finalizeResourceRequest(r); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnReqRedirect(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; }
    const char* url = mArgText(argc, args, 0);
    if (r->kind == REQ_KIND_NAV) copyA(r->redirectUrl, url, sizeof(r->redirectUrl));
    else copyA(r->url, url, sizeof(r->url));
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnReqRetain(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } retainHandle(r->handle); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnReqRelease(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { RequestObj* r = requestFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } releaseHandle(r->handle); setRetBool(ret, TRUE); }

// ---------------------------------------------------------------------------
// Response class methods (shared by Filter mutators)
// ---------------------------------------------------------------------------
extern "C" void __cdecl webview2_fnRespGetStatus(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); setRetInt(ret, r ? r->status : 0); }
extern "C" void __cdecl webview2_fnRespSetStatus(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } r->status = mArgInt(argc, args, 0); r->modified = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnRespGetStatusText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); setRetText(ret, r ? r->statusText : ""); }
extern "C" void __cdecl webview2_fnRespSetStatusText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } copyA(r->statusText, mArgText(argc, args, 0), sizeof(r->statusText)); r->modified = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnRespGetMime(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); setRetText(ret, r ? r->mime : ""); }
extern "C" void __cdecl webview2_fnRespSetMime(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } copyA(r->mime, mArgText(argc, args, 0), sizeof(r->mime)); r->modified = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnRespGetCharset(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); setRetText(ret, r ? r->charset : ""); }
extern "C" void __cdecl webview2_fnRespSetCharset(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } copyA(r->charset, mArgText(argc, args, 0), sizeof(r->charset)); r->modified = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnRespGetHeader(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); char val[2048]; val[0] = 0; if (r) headerGetValue(r->headers, mArgText(argc, args, 0), val, sizeof(val)); setRetText(ret, val); }
extern "C" void __cdecl webview2_fnRespGetHeaders(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); char* json = wvOutBuf(16384); if (json) headersToJsonText(r ? r->headers : "", json, 16384); wvRetOwnedText(ret, json); }
extern "C" void __cdecl webview2_fnRespSetHeader(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } headerSetValue(r->headers, sizeof(r->headers), mArgText(argc, args, 0), mArgText(argc, args, 1)); r->modified = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnRespRemoveHeader(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } headerRemoveValue(r->headers, sizeof(r->headers), mArgText(argc, args, 0)); r->modified = TRUE; setRetBool(ret, TRUE); }
static void responseSetBody(ResponseObj* r, const char* data, int len) {
    if (!r) return;
    if (r->body) { GlobalFree(r->body); r->body = nullptr; r->bodyLen = 0; }
    if (!data || len <= 0) return;
    r->body = (char*)GlobalAlloc(GPTR, (SIZE_T)(len + 1));
    if (r->body) { copyBytes(r->body, data, (unsigned)len); r->body[len] = 0; r->bodyLen = len; }
}
extern "C" void __cdecl webview2_fnRespSetBody(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; } const char* data = mArgText(argc, args, 0); responseSetBody(r, data, cLenA(data)); r->modified = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnRespSetBodyFile(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ResponseObj* r = responseFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; }
    wchar_t* wp = utf8Dup(mArgText(argc, args, 0)); if (!wp) { setRetBool(ret, FALSE); return; }
    HANDLE hf = CreateFileW(wp, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr); GlobalFree(wp);
    if (hf == INVALID_HANDLE_VALUE) { setRetBool(ret, FALSE); return; }
    DWORD sz = GetFileSize(hf, nullptr);
    if (sz == INVALID_FILE_SIZE || sz > 32 * 1024 * 1024) { CloseHandle(hf); setRetBool(ret, FALSE); return; }
    char* buf = (char*)GlobalAlloc(GPTR, (SIZE_T)(sz + 1));
    if (!buf) { CloseHandle(hf); setRetBool(ret, FALSE); return; }
    DWORD rd = 0; BOOL ok = ReadFile(hf, buf, sz, &rd, nullptr); CloseHandle(hf);
    if (ok) { responseSetBody(r, buf, (int)rd); r->modified = TRUE; }
    GlobalFree(buf); setRetBool(ret, ok && rd == sz);
}
extern "C" void __cdecl webview2_fnRespGetBody(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); if (r && !r->bodyFetched && r->wrView) responseFetchBodySync(r, 4000); setRetText(ret, (r && r->body) ? r->body : ""); }
extern "C" void __cdecl webview2_fnRespGetBodyLen(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); if (r && !r->bodyFetched && r->wrView) responseFetchBodySync(r, 4000); setRetInt(ret, r ? r->bodyLen : 0); }
extern "C" void __cdecl webview2_fnRespSetHeadersJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ResponseObj* r = responseFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; }
    BOOL ok = headersApplyJson(r->headers, (int)sizeof(r->headers), mArgText(argc, args, 0), mArgBool(argc, args, 1));
    if (ok) r->modified = TRUE;
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnRespGetBodyBase64(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ResponseObj* r = responseFromThis(argc, args);
    if (!r) { setRetText(ret, ""); return; }
    if (!r->bodyFetched && r->wrView) responseFetchBodySync(r, 4000);
    if (!r->body || r->bodyLen <= 0) { setRetText(ret, ""); return; }
    char* b = advBase64Encode((const unsigned char*)r->body, r->bodyLen);
    setRetText(ret, b ? b : "");
    if (b) GlobalFree(b);
}
extern "C" void __cdecl webview2_fnRespSetBodyBase64(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ResponseObj* r = responseFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; }
    const char* s = mArgText(argc, args, 0); int outLen = 0;
    if (!s || !s[0]) { responseSetBody(r, nullptr, 0); r->modified = TRUE; setRetBool(ret, TRUE); return; }
    unsigned char* bin = advBase64DecodeRange(s, cLenA(s), &outLen);
    if (!bin) { setRetBool(ret, FALSE); return; }
    responseSetBody(r, (const char*)bin, outLen);
    r->modified = TRUE; GlobalFree(bin); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnRespSaveBodyToFile(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ResponseObj* r = responseFromThis(argc, args); if (!r) { setRetBool(ret, FALSE); return; }
    if (!r->bodyFetched && r->wrView) responseFetchBodySync(r, 4000);
    wchar_t* wp = utf8Dup(mArgText(argc, args, 0));
    if (!wp) { setRetBool(ret, FALSE); return; }
    BOOL ok = FALSE;
    HANDLE hf = CreateFileW(wp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    GlobalFree(wp);
    if (hf != INVALID_HANDLE_VALUE) {
        DWORD wr = 0; DWORD len = (DWORD)(r->bodyLen > 0 ? r->bodyLen : 0);
        ok = (len == 0) ? TRUE : (r->body && WriteFile(hf, r->body, len, &wr, nullptr) && wr == len);
        CloseHandle(hf);
    }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnRespGetId(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); setRetInt(ret, r ? r->id : 0); }
extern "C" void __cdecl webview2_fnRespRetain(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { uintptr_t* o = thisObj(argc, args); if (!o || !getResponse((int)o[0])) { setRetBool(ret, FALSE); return; } retainHandle((int)o[0]); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnRespRelease(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { uintptr_t* o = thisObj(argc, args); if (!o || !getResponse((int)o[0])) { setRetBool(ret, FALSE); return; } releaseHandle((int)o[0]); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnFltIsModified(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ResponseObj* r = responseFromThis(argc, args); setRetBool(ret, r ? r->modified : FALSE); }

// ---- Download class ----
extern "C" void __cdecl webview2_fn_DownloadCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_DownloadDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_DownloadCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return; uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr; if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); } }
extern "C" void __cdecl webview2_fnDlGetUrl(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); setRetText(ret, o ? o->uri : ""); }
extern "C" void __cdecl webview2_fnDlGetPath(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); setRetText(ret, o ? o->path : ""); }
extern "C" void __cdecl webview2_fnDlSetPath(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } copyA(o->path, mArgText(argc, args, 0), sizeof(o->path)); o->pathSet = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnDlGetState(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    DownloadObj* o = downloadFromThis(argc, args); const char* s = "";
    if (o) s = o->state == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED ? "已完成" : (o->state == COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED ? "已中断" : "进行中");
    setRetText(ret, s);
}
extern "C" void __cdecl webview2_fnDlGetStateCode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); setRetInt(ret, o ? o->state : 0); }
extern "C" void __cdecl webview2_fnDlGetReceived(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); char b[32]; i64ToText(o ? o->received : 0, b, sizeof(b)); setRetText(ret, b); }
extern "C" void __cdecl webview2_fnDlGetTotal(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); char b[32]; i64ToText(o ? o->total : 0, b, sizeof(b)); setRetText(ret, b); }
extern "C" void __cdecl webview2_fnDlGetCanResume(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); setRetBool(ret, o ? o->canResume : FALSE); }
extern "C" void __cdecl webview2_fnDlGetInterruptReason(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); setRetInt(ret, o ? o->interruptReason : 0); }
extern "C" void __cdecl webview2_fnDlPause(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); if (!o || !o->op) { setRetBool(ret, FALSE); return; } setRetBool(ret, SUCCEEDED(o->op->Pause())); }
extern "C" void __cdecl webview2_fnDlResume(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); if (!o || !o->op) { setRetBool(ret, FALSE); return; } setRetBool(ret, SUCCEEDED(o->op->Resume())); }
extern "C" void __cdecl webview2_fnDlCancel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } if (o->op) { o->op->Cancel(); setRetBool(ret, TRUE); return; } o->canceled = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnDlRetain(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } retainHandle(o->handle); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnDlRelease(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { DownloadObj* o = downloadFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } releaseHandle(o->handle); setRetBool(ret, TRUE); }

// ---- ScriptDialog class ----
extern "C" void __cdecl webview2_fn_ScriptDialogCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_ScriptDialogDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_ScriptDialogCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return; uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr; if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); } }
extern "C" void __cdecl webview2_fnSdGetKind(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ScriptDialogObj* o = dialogFromThis(argc, args); setRetInt(ret, o ? o->kind : 0); }
extern "C" void __cdecl webview2_fnSdGetKindText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ScriptDialogObj* o = dialogFromThis(argc, args); setRetText(ret, o ? scriptDialogKindText(o->kind) : ""); }
extern "C" void __cdecl webview2_fnSdGetUri(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ScriptDialogObj* o = dialogFromThis(argc, args); setRetText(ret, o ? o->uri : ""); }
extern "C" void __cdecl webview2_fnSdGetMessage(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ScriptDialogObj* o = dialogFromThis(argc, args); setRetText(ret, o ? o->message : ""); }
extern "C" void __cdecl webview2_fnSdGetDefaultText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ScriptDialogObj* o = dialogFromThis(argc, args); setRetText(ret, o ? o->defaultText : ""); }
extern "C" void __cdecl webview2_fnSdGetResultText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ScriptDialogObj* o = dialogFromThis(argc, args); setRetText(ret, o ? o->resultText : ""); }
extern "C" void __cdecl webview2_fnSdSetResultText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ScriptDialogObj* o = dialogFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } copyA(o->resultText, mArgText(argc, args, 0), sizeof(o->resultText)); o->resultTextSet = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnSdAccept(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ScriptDialogObj* o = dialogFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->accepted = TRUE; o->canceled = FALSE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnSdCancel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ScriptDialogObj* o = dialogFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->canceled = TRUE; o->accepted = FALSE; setRetBool(ret, TRUE); }

// ---- Permission class ----
extern "C" void __cdecl webview2_fn_PermissionCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_PermissionDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_PermissionCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return; uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr; if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); } }
extern "C" void __cdecl webview2_fnPmGetKind(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { PermissionObj* o = permissionFromThis(argc, args); setRetInt(ret, o ? o->kind : 0); }
extern "C" void __cdecl webview2_fnPmGetKindText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { PermissionObj* o = permissionFromThis(argc, args); setRetText(ret, o ? permissionKindText(o->kind) : ""); }
extern "C" void __cdecl webview2_fnPmGetUri(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { PermissionObj* o = permissionFromThis(argc, args); setRetText(ret, o ? o->uri : ""); }
extern "C" void __cdecl webview2_fnPmGetUserInitiated(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { PermissionObj* o = permissionFromThis(argc, args); setRetBool(ret, o ? o->userInitiated : FALSE); }
extern "C" void __cdecl webview2_fnPmGetState(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { PermissionObj* o = permissionFromThis(argc, args); setRetInt(ret, o ? o->state : 0); }
extern "C" void __cdecl webview2_fnPmSetState(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { PermissionObj* o = permissionFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } int s = mArgInt(argc, args, 0); if (s < 0) s = 0; if (s > 2) s = 2; o->state = s; o->stateSet = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnPmAllow(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { PermissionObj* o = permissionFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->state = COREWEBVIEW2_PERMISSION_STATE_ALLOW; o->stateSet = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnPmDeny(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { PermissionObj* o = permissionFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->state = COREWEBVIEW2_PERMISSION_STATE_DENY; o->stateSet = TRUE; setRetBool(ret, TRUE); }

// ---- Auth class ----
extern "C" void __cdecl webview2_fn_AuthCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_AuthDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_AuthCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return; uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr; if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); } }
extern "C" void __cdecl webview2_fnAuGetUri(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { AuthObj* o = authFromThis(argc, args); setRetText(ret, o ? o->uri : ""); }
extern "C" void __cdecl webview2_fnAuGetChallenge(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { AuthObj* o = authFromThis(argc, args); setRetText(ret, o ? o->challenge : ""); }
extern "C" void __cdecl webview2_fnAuGetUser(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { AuthObj* o = authFromThis(argc, args); setRetText(ret, o ? o->user : ""); }
extern "C" void __cdecl webview2_fnAuGetPass(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { AuthObj* o = authFromThis(argc, args); setRetText(ret, o ? o->pass : ""); }
extern "C" void __cdecl webview2_fnAuSetCredential(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { AuthObj* o = authFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } copyA(o->user, mArgText(argc, args, 0), sizeof(o->user)); copyA(o->pass, mArgText(argc, args, 1), sizeof(o->pass)); o->credSet = TRUE; o->canceled = FALSE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnAuCancel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { AuthObj* o = authFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->canceled = TRUE; setRetBool(ret, TRUE); }

// ---- Cert class ----
extern "C" void __cdecl webview2_fn_CertCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_CertDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_CertCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return; uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr; if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); } }
extern "C" void __cdecl webview2_fnCeGetErrorCode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { CertObj* o = certFromThis(argc, args); setRetInt(ret, o ? o->errorCode : 0); }
extern "C" void __cdecl webview2_fnCeGetUri(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { CertObj* o = certFromThis(argc, args); setRetText(ret, o ? o->uri : ""); }
extern "C" void __cdecl webview2_fnCeGetCertificate(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { CertObj* o = certFromThis(argc, args); setRetText(ret, o ? o->info : ""); }
extern "C" void __cdecl webview2_fnCeContinue(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { CertObj* o = certFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->action = COREWEBVIEW2_SERVER_CERTIFICATE_ERROR_ACTION_ALWAYS_ALLOW; o->actionSet = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnCeCancel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { CertObj* o = certFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->action = COREWEBVIEW2_SERVER_CERTIFICATE_ERROR_ACTION_CANCEL; o->actionSet = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnCeGetAction(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { CertObj* o = certFromThis(argc, args); setRetInt(ret, o ? o->action : (int)COREWEBVIEW2_SERVER_CERTIFICATE_ERROR_ACTION_DEFAULT); }
extern "C" void __cdecl webview2_fnCeSetAction(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    CertObj* o = certFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; }
    int a = mArgInt(argc, args, 0);
    if (a < 0 || a > (int)COREWEBVIEW2_SERVER_CERTIFICATE_ERROR_ACTION_DEFAULT) { setRetBool(ret, FALSE); return; }
    o->action = a; o->actionSet = TRUE; setRetBool(ret, TRUE);
}

// ---- NewWindow class ----
extern "C" void __cdecl webview2_fn_NewWindowCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_NewWindowDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_NewWindowCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return; uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr; if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); } }
extern "C" void __cdecl webview2_fnNwGetUri(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { NewWindowObj* o = newWindowFromThis(argc, args); setRetText(ret, o ? o->uri : ""); }
extern "C" void __cdecl webview2_fnNwGetUserInitiated(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { NewWindowObj* o = newWindowFromThis(argc, args); setRetBool(ret, o ? o->userInitiated : FALSE); }
extern "C" void __cdecl webview2_fnNwGetFeatures(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { NewWindowObj* o = newWindowFromThis(argc, args); setRetText(ret, o ? o->features : "{}"); }
extern "C" void __cdecl webview2_fnNwSetHandled(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { NewWindowObj* o = newWindowFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->action = mArgBool(argc, args, 0) ? 1 : 0; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnNwBlock(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { NewWindowObj* o = newWindowFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->action = 1; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnNwOpenCurrent(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { NewWindowObj* o = newWindowFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->action = 2; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnNwGetHandled(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { NewWindowObj* o = newWindowFromThis(argc, args); setRetBool(ret, o ? (o->action != 0) : FALSE); }

// ---- MenuRequest class ----
static ICoreWebView2ContextMenuItem* menuItemAt(MenuRequestObj* o, int idx) {
    if (!o || !o->items || idx < 0) return nullptr;
    ICoreWebView2ContextMenuItem* it = nullptr;
    if (FAILED(o->items->GetValueAtIndex((UINT)idx, &it)) || !it) return nullptr;
    return it;
}
extern "C" void __cdecl webview2_fn_MenuRequestCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_MenuRequestDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_MenuRequestCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return; uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr; if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); } }
extern "C" void __cdecl webview2_fnMrGetTargetKind(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetInt(ret, o ? o->targetKind : 0); }
extern "C" void __cdecl webview2_fnMrGetTargetKindText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetText(ret, o ? menuTargetKindText(o->targetKind) : ""); }
extern "C" void __cdecl webview2_fnMrGetPageUri(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetText(ret, o ? o->pageUri : ""); }
extern "C" void __cdecl webview2_fnMrGetFrameUri(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetText(ret, o ? o->frameUri : ""); }
extern "C" void __cdecl webview2_fnMrGetIsEditable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetBool(ret, o ? o->editable : FALSE); }
extern "C" void __cdecl webview2_fnMrGetIsMainFrame(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetBool(ret, o ? o->mainFrame : FALSE); }
extern "C" void __cdecl webview2_fnMrGetHasLinkUri(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetBool(ret, o ? o->hasLinkUri : FALSE); }
extern "C" void __cdecl webview2_fnMrGetLinkUri(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetText(ret, o ? o->linkUri : ""); }
extern "C" void __cdecl webview2_fnMrGetHasSelection(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetBool(ret, o ? o->hasSelection : FALSE); }
extern "C" void __cdecl webview2_fnMrGetSelectionText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetText(ret, o ? o->selectionText : ""); }
extern "C" void __cdecl webview2_fnMrGetItemCount(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetInt(ret, o ? o->itemCount : 0); }
static void menuItemWideStr(HRESULT hr, LPWSTR p, char* out, int cap) { if (out && cap > 0) out[0] = 0; if (SUCCEEDED(hr) && p) { char* s = wideDup(p); if (s) { copyA(out, s, cap); GlobalFree(s); } CoTaskMemFree(p); } }
extern "C" void __cdecl webview2_fnMrGetItemName(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    MenuRequestObj* o = menuFromThis(argc, args); ICoreWebView2ContextMenuItem* it = o ? menuItemAt(o, mArgInt(argc, args, 0)) : nullptr;
    char buf[256]; buf[0] = 0; if (it) { LPWSTR p = nullptr; HRESULT hr = it->get_Name(&p); menuItemWideStr(hr, p, buf, sizeof(buf)); it->Release(); } setRetText(ret, buf);
}
extern "C" void __cdecl webview2_fnMrGetItemLabel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    MenuRequestObj* o = menuFromThis(argc, args); ICoreWebView2ContextMenuItem* it = o ? menuItemAt(o, mArgInt(argc, args, 0)) : nullptr;
    char buf[512]; buf[0] = 0; if (it) { LPWSTR p = nullptr; HRESULT hr = it->get_Label(&p); menuItemWideStr(hr, p, buf, sizeof(buf)); it->Release(); } setRetText(ret, buf);
}
extern "C" void __cdecl webview2_fnMrGetItemCommandId(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    MenuRequestObj* o = menuFromThis(argc, args); ICoreWebView2ContextMenuItem* it = o ? menuItemAt(o, mArgInt(argc, args, 0)) : nullptr;
    INT32 v = 0; if (it) { it->get_CommandId(&v); it->Release(); } setRetInt(ret, (int)v);
}
extern "C" void __cdecl webview2_fnMrGetItemKind(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    MenuRequestObj* o = menuFromThis(argc, args); ICoreWebView2ContextMenuItem* it = o ? menuItemAt(o, mArgInt(argc, args, 0)) : nullptr;
    COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND k = COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_COMMAND; if (it) { it->get_Kind(&k); it->Release(); } setRetInt(ret, (int)k);
}
extern "C" void __cdecl webview2_fnMrGetItemEnabled(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    MenuRequestObj* o = menuFromThis(argc, args); ICoreWebView2ContextMenuItem* it = o ? menuItemAt(o, mArgInt(argc, args, 0)) : nullptr;
    BOOL b = FALSE; if (it) { it->get_IsEnabled(&b); it->Release(); } setRetBool(ret, b);
}
extern "C" void __cdecl webview2_fnMrSetItemEnabled(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    MenuRequestObj* o = menuFromThis(argc, args); ICoreWebView2ContextMenuItem* it = o ? menuItemAt(o, mArgInt(argc, args, 0)) : nullptr;
    BOOL ok = FALSE; if (it) { ok = SUCCEEDED(it->put_IsEnabled(mArgBool(argc, args, 1))); it->Release(); } setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnMrGetItemChecked(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    MenuRequestObj* o = menuFromThis(argc, args); ICoreWebView2ContextMenuItem* it = o ? menuItemAt(o, mArgInt(argc, args, 0)) : nullptr;
    BOOL b = FALSE; if (it) { it->get_IsChecked(&b); it->Release(); } setRetBool(ret, b);
}
extern "C" void __cdecl webview2_fnMrGetItemsJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetText(ret, o ? o->itemsJson : "[]"); }
extern "C" void __cdecl webview2_fnMrGetTargetJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetText(ret, o ? o->targetJson : "{}"); }
extern "C" void __cdecl webview2_fnMrSetHandled(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->handled = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnMrBlockDefault(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->handled = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnMrGetHandled(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { MenuRequestObj* o = menuFromThis(argc, args); setRetBool(ret, o ? o->handled : FALSE); }

// ---- ClientCertRequest class ----
extern "C" void __cdecl webview2_fn_ClientCertRequestCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_ClientCertRequestDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_ClientCertRequestCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return; uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr; if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); } }
extern "C" void __cdecl webview2_fnCcGetHost(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ClientCertObj* o = clientCertFromThis(argc, args); setRetText(ret, o ? o->host : ""); }
extern "C" void __cdecl webview2_fnCcGetPort(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ClientCertObj* o = clientCertFromThis(argc, args); setRetInt(ret, o ? o->port : 0); }
extern "C" void __cdecl webview2_fnCcGetIsProxy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ClientCertObj* o = clientCertFromThis(argc, args); setRetBool(ret, o ? o->isProxy : FALSE); }
extern "C" void __cdecl webview2_fnCcGetCertCount(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ClientCertObj* o = clientCertFromThis(argc, args); setRetInt(ret, o ? o->certCount : 0); }
extern "C" void __cdecl webview2_fnCcGetCertInfo(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ClientCertObj* o = clientCertFromThis(argc, args); int idx = mArgInt(argc, args, 0);
    setRetText(ret, (o && idx >= 0 && idx < o->certCount) ? o->certInfo[idx] : "");
}
extern "C" void __cdecl webview2_fnCcGetCertsJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ClientCertObj* o = clientCertFromThis(argc, args); setRetText(ret, o ? o->certsJson : "[]"); }
extern "C" void __cdecl webview2_fnCcSelectCert(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ClientCertObj* o = clientCertFromThis(argc, args); int idx = mArgInt(argc, args, 0);
    if (!o || idx < 0 || idx >= o->certCount) { setRetBool(ret, FALSE); return; }
    o->selectedIndex = idx; o->cancel = FALSE; o->handledSet = TRUE; o->handled = TRUE; setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnCcCancel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ClientCertObj* o = clientCertFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->cancel = TRUE; o->handledSet = TRUE; o->handled = TRUE; setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnCcSetHandled(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ClientCertObj* o = clientCertFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } o->handledSet = TRUE; o->handled = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnCcGetHandled(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ClientCertObj* o = clientCertFromThis(argc, args); setRetBool(ret, o ? o->handled : FALSE); }
extern "C" void __cdecl webview2_fnCcGetSelectedIndex(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { ClientCertObj* o = clientCertFromThis(argc, args); setRetInt(ret, o ? o->selectedIndex : -1); }

// ---- CookieManager class ----
extern "C" void __cdecl webview2_fn_CookieManagerCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_CookieManagerDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; (void)argc; (void)args; }
extern "C" void __cdecl webview2_fn_CookieManagerCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* d = thisObj(argc, args); if (d && argc >= 2) { uintptr_t* s = (uintptr_t*)args[1].m_uintptr; if (s) d[0] = s[0]; } }

// ---- Automation class ----
static void autoJsQuote(SB* sb, const char* s) { sbCh(sb, '"'); sbJsonEsc(sb, s ? s : ""); sbCh(sb, '"'); }
static void ffSelStart(SB* sb, const char* sel, int idx);
static void ffSelTail(SB* sb, const char* ret);
static BOOL ffEvalBoolScript(FrameObj* f, const char* script);
static BOOL ffGetStr(FrameObj* f, const char* sel, int idx, const char* expr, char* out, int cap);
static FrameObj* autoMainFrameObj(Unit* u) {
    if (!u || !u->ready) return nullptr;
    FrameObj* f = getFrame(wvMainFrameHandle(u));
    if (!f || !f->used || f->destroyed || !f->u || !f->u->used) return nullptr;
    return f;
}
static BOOL autoExecBool(Unit* u, const char* script) {
    char b[256]; b[0] = 0;
    execScriptWaitStr(u, script, 4000, b, sizeof(b));
    return strEq(b, "1") || strEq(b, "true");
}
static void autoInject(Unit* u, const char* script, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!u || !u->ready || !u->wv) return;
    wchar_t* ws = utf8Dup(script ? script : ""); if (!ws) return;
    WvCallContext* c = wvCtxCreate();
    if (!c) { GlobalFree(ws); return; }
    wvCtxAddRef(c);
    AddScriptHandler* h = wvHeapHandler<AddScriptHandler>(c);
    HRESULT hr = h ? u->wv->AddScriptToExecuteOnDocumentCreated(ws, h) : E_OUTOFMEMORY;
    if (h) h->Release();
    GlobalFree(ws);
    if (FAILED(hr)) { wvCtxRelease(c); wvCtxRelease(c); return; }
    BOOL done = wvCtxWait(c, 3000);
    if (done && c->success && out && cap > 0 && c->text) copyA(out, c->text, cap);
    wvCtxRelease(c);
}
extern "C" void __cdecl webview2_fn_AutomationCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_AutomationDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; (void)argc; (void)args; }
extern "C" void __cdecl webview2_fn_AutomationCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* d = thisObj(argc, args); if (d && argc >= 2) { uintptr_t* s = (uintptr_t*)args[1].m_uintptr; if (s) d[0] = s[0]; } }
extern "C" void __cdecl webview2_fnAtExec(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    char* out = wvOutBuf(65536);
    if (out) execScriptWaitStr(u, mArgText(argc, args, 0), 5000, out, 65536);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnAtExecAsync(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetInt(ret, 0); return; } Task* t = startExecuteScript(u, mArgText(argc, args, 0), TRUE, FALSE); setRetInt(ret, t ? t->id : 0); }
extern "C" void __cdecl webview2_fnAtInject(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); char out[512]; out[0] = 0; autoInject(u, mArgText(argc, args, 0), out, sizeof(out)); setRetText(ret, out);
}
extern "C" void __cdecl webview2_fnAtRemoveInject(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    wchar_t* ws = utf8Dup(mArgText(argc, args, 0)); if (!ws) { setRetBool(ret, FALSE); return; }
    HRESULT hr = u->wv->RemoveScriptToExecuteOnDocumentCreated(ws); GlobalFree(ws); setRetBool(ret, SUCCEEDED(hr));
}
extern "C" void __cdecl webview2_fnAtPostText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb); sbCh(&sb, '"'); sbJsonEsc(&sb, mArgText(argc, args, 0)); sbCh(&sb, '"');
    wchar_t* w = utf8Dup(sb.p ? sb.p : "\"\""); sbFree(&sb); if (!w) { setRetBool(ret, FALSE); return; }
    HRESULT hr = u->wv->PostWebMessageAsJson(w); GlobalFree(w); setRetBool(ret, SUCCEEDED(hr));
}
extern "C" void __cdecl webview2_fnAtPostJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    wchar_t* w = utf8Dup(mArgText(argc, args, 0)); if (!w) { setRetBool(ret, FALSE); return; }
    HRESULT hr = u->wv->PostWebMessageAsJson(w); GlobalFree(w); setRetBool(ret, SUCCEEDED(hr));
}
extern "C" void __cdecl webview2_fnAtCdp(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetInt(ret, 0); return; }
    Task* t = startCdpTask(u, mArgText(argc, args, 0), mArgText(argc, args, 1), TRUE, FALSE); setRetInt(ret, t ? t->id : 0);
}
extern "C" void __cdecl webview2_fnAtGetHtml(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    Task* t = startExecuteScript(u, "document.documentElement ? document.documentElement.outerHTML : ''", FALSE, FALSE);
    if (!t) { setRetText(ret, ""); return; }
    pumpWait(t, 5000); setRetText(ret, (t->done && t->success && t->result) ? t->result : ""); taskFree(t);
}
extern "C" void __cdecl webview2_fnAtGetTitle(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    if (u->ready && u->wv) { LPWSTR t = nullptr; if (SUCCEEDED(u->wv->get_DocumentTitle(&t)) && t) { char* s = wideDup(t); if (s) { copyA(u->curTitle, s, 512); GlobalFree(s); } CoTaskMemFree(t); } }
    setRetText(ret, u->curTitle);
}
extern "C" void __cdecl webview2_fnAtGetUrl(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    if (u->ready && u->wv) { LPWSTR src = nullptr; if (SUCCEEDED(u->wv->get_Source(&src)) && src) { char* s = wideDup(src); if (s) { copyA(u->curUrl, s, 1024); GlobalFree(s); } CoTaskMemFree(src); } }
    setRetText(ret, u->curUrl);
}
extern "C" void __cdecl webview2_fnAtCapture(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, startCaptureTask(u, mArgText(argc, args, 0))); }
extern "C" void __cdecl webview2_fnAtPrintPdf(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; } setRetBool(ret, startPdfTask(u, mArgText(argc, args, 0))); }
extern "C" void __cdecl webview2_fnAtClick(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); FrameObj* f = autoMainFrameObj(u);
    if (!f) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb);
    ffSelStart(&sb, mArgText(argc, args, 0), 0);
    sbApp(&sb, "if(!e)return '0';e.click();return '1';");
    ffSelTail(&sb, "0");
    BOOL ok = ffEvalBoolScript(f, sb.p ? sb.p : "");
    sbFree(&sb); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAtInput(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); FrameObj* f = autoMainFrameObj(u);
    if (!f) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb);
    ffSelStart(&sb, mArgText(argc, args, 0), 0);
    sbApp(&sb, "if(!e)return '0';e.focus();var v="); autoJsQuote(&sb, mArgText(argc, args, 1));
    sbApp(&sb, ";if('value' in e){var tag=e.tagName;var proto=(tag==='TEXTAREA')?window.HTMLTextAreaElement.prototype:(tag==='SELECT'?window.HTMLSelectElement.prototype:window.HTMLInputElement.prototype);var d=proto?Object.getOwnPropertyDescriptor(proto,'value'):null;if(d&&d.set)d.set.call(e,v);else e.value=v;}else if(e.isContentEditable){e.textContent=v;}else{e.value=v;}e.dispatchEvent(new Event('input',{bubbles:true}));e.dispatchEvent(new Event('change',{bubbles:true}));return '1';");
    ffSelTail(&sb, "0");
    BOOL ok = ffEvalBoolScript(f, sb.p ? sb.p : "");
    sbFree(&sb); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAtGetText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); FrameObj* f = autoMainFrameObj(u);
    char* out = wvOutBuf(65536);
    if (f && out) ffGetStr(f, mArgText(argc, args, 0), 0, "e.innerText!==undefined?String(e.innerText):(e.textContent!==undefined?String(e.textContent):'')", out, 65536);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnAtGetAttr(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); FrameObj* f = autoMainFrameObj(u);
    if (!f) { setRetText(ret, ""); return; }
    SB sb; sbInit(&sb);
    ffSelStart(&sb, mArgText(argc, args, 0), 0);
    sbApp(&sb, "return e?(e.getAttribute("); autoJsQuote(&sb, mArgText(argc, args, 1)); sbApp(&sb, ")||''):'';");
    ffSelTail(&sb, "");
    char* out = wvOutBuf(4096);
    if (out) frameExecScriptSync(f, sb.p ? sb.p : "", 5000, out, 4096); sbFree(&sb);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnAtExists(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); FrameObj* f = autoMainFrameObj(u);
    if (!f) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb);
    ffSelStart(&sb, mArgText(argc, args, 0), 0);
    sbApp(&sb, "return e?'1':'0';");
    ffSelTail(&sb, "0");
    BOOL ok = ffEvalBoolScript(f, sb.p ? sb.p : "");
    sbFree(&sb); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAtWait(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); FrameObj* f = autoMainFrameObj(u);
    if (!f) { setRetBool(ret, FALSE); return; }
    int timeout = mArgInt(argc, args, 1); if (timeout < 50) timeout = 50; if (timeout > 60000) timeout = 60000;
    SB sb; sbInit(&sb);
    ffSelStart(&sb, mArgText(argc, args, 0), 0);
    sbApp(&sb, "return e?'1':'0';");
    ffSelTail(&sb, "0");
    const char* script = sb.p ? sb.p : "";
    DWORD start = GetTickCount(); BOOL found = FALSE;
    while (TRUE) {
        if (ffEvalBoolScript(f, script)) { found = TRUE; break; }
        DWORD elapsed = (DWORD)(GetTickCount() - start);
        if (elapsed >= (DWORD)timeout) break;
        DWORD slice = (DWORD)timeout - elapsed;
        if (slice > 20) slice = 20;
        DWORD r = wvWaitPump(nullptr, slice);
        if (r == WAIT_FAILED) break;
    }
    sbFree(&sb); setRetBool(ret, found);
}

