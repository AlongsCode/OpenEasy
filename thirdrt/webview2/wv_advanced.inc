// wv_advanced.inc - 高级控制器：资源过滤器、执行环境、输入事件、截图、代理
#define ADV_MAX_MOD 16
#define ADV_MAX_REPL 16
#define ADV_MAX_CTX 32
#define ADV_MAX_HEADERS 64

struct AdvModRule {
    BOOL used;
    int urlMode;
    char target[1024];
    int replaceMode;
    char find[512];
    char repl[512];
};
struct AdvReplRule {
    BOOL used;
    int urlMode;
    char target[1024];
    char mime[128];
    char headers[1024];
    BOOL isFile;
    char filePath[1024];
    char* data;
    int dataLen;
};
struct AdvExecCtx {
    BOOL used;
    int id;
    BOOL isDefault;
    char frameId[128];
    char name[128];
    char origin[256];
};
struct AdvLogEntry { int ts; char* name; char* data; };
#define ADV_MAX_HOOK_REPL 16
#define ADV_MAX_WORKERS 32
#define ADV_MAX_SCRIPTS 256
struct AdvHookReplace { BOOL used; char target[64]; char* body; };
struct AdvHookRec { char* name; char* op; char* args; char* ret; char* stack; DWORD ts; };
struct AdvWorkerSess { BOOL used; char sessionId[128]; char targetId[128]; char type[64]; char url[1024]; BOOL hookInjected; };
struct AdvScriptRec { BOOL used; char session[128]; char id[128]; char url[1024]; int startLine; int endLine; };
struct AdvState {
    AdvModRule mods[ADV_MAX_MOD];
    AdvReplRule repls[ADV_MAX_REPL];
    BOOL fetchEnabled;
    BOOL fetchSubscribed;
    BOOL replaceFilterAdded;
    BOOL execEnabled;
    char proxy[512];
    AdvExecCtx ctxs[ADV_MAX_CTX];
    BOOL debugEnabled;
    BOOL debugPaused;
    char* debugPauseJson;
    BOOL logCapture;
    BOOL logRedact;
    AdvLogEntry* logs;
    int logCount;
    int logCap;
    BOOL fileChooserEnabled;
    BOOL fileChooserPending;
    int fileChooserNodeId;
    char fileChooserMode[32];
    BOOL hookEnabled;
    BOOL hookRepro;
    char hookFixedTime[32];
    int hookRandomSeed;
    char hookTargets[256];
    char hookScriptId[128];
    AdvHookReplace hookReplaces[ADV_MAX_HOOK_REPL];
    AdvHookRec* hookRecs;
    int hookRecCount;
    int hookRecCap;
    BOOL workerEnabled;
    BOOL workerAutoHook;
    AdvWorkerSess workers[ADV_MAX_WORKERS];
    AdvScriptRec scripts[ADV_MAX_SCRIPTS];
    int workerNextId;
    int workerPendingId;
    char workerPendingSession[128];
    BOOL workerPendingDone;
    BOOL workerPendingOk;
    char* workerPendingResult;
};
static AdvState* advPeek(Unit* u) { return u ? (AdvState*)u->advState : nullptr; }
static AdvState* advGet(Unit* u) {
    if (!u) return nullptr;
    if (!u->advState) {
        u->advState = (AdvState*)GlobalAlloc(GPTR, (SIZE_T)sizeof(AdvState));
        if (u->advState) ((AdvState*)u->advState)->logRedact = TRUE;
    }
    return (AdvState*)u->advState;
}
static void advCleanupUnit(Unit* u) {
    if (!u) return;
    u->devDomEnabled = FALSE;
    u->devDomRoot = 0;
    u->devDomSearchId[0] = 0;
    u->devDomSearchCount = 0;
    AdvState* a = (AdvState*)u->advState;
    if (!a) return;
    advEcoCleanup(a);
    for (int i = 0; i < ADV_MAX_REPL; i++) if (a->repls[i].data) { GlobalFree(a->repls[i].data); a->repls[i].data = nullptr; }
    if (a->debugPauseJson) { GlobalFree(a->debugPauseJson); a->debugPauseJson = nullptr; }
    a->fileChooserPending = FALSE; a->fileChooserNodeId = 0; a->fileChooserMode[0] = 0;
    for (int i = 0; i < a->logCount; i++) { if (a->logs[i].name) GlobalFree(a->logs[i].name); if (a->logs[i].data) GlobalFree(a->logs[i].data); }
    if (a->logs) GlobalFree(a->logs);
    GlobalFree(a);
    u->advState = nullptr;
}

static BOOL advUnitAlive(Unit* u) {
    if (!u) return FALSE;
    for (int i = 0; i < g_units.cap(); i++) { Unit* c = g_units.at(i); if (c && c->used && c == u) return TRUE; }
    return FALSE;
}
static BOOL advStrContains(const char* s, const char* sub) {
    if (!s || !sub) return FALSE;
    if (!sub[0]) return TRUE;
    int sl = cLenA(s), nl = cLenA(sub);
    if (nl > sl) return FALSE;
    for (int i = 0; i + nl <= sl; i++) {
        int j = 0; for (; j < nl; j++) if (s[i + j] != sub[j]) break;
        if (j == nl) return TRUE;
    }
    return FALSE;
}
static BOOL advUrlMatch(int mode, const char* target, const char* url) {
    if (!target || !url) return FALSE;
    if (mode == 0) return strEq(target, url);
    if (mode == 1) return advStrContains(url, target);
    if (mode == 2) {
        int tl = cLenA(target), ul = cLenA(url);
        if (tl > ul) return FALSE;
        return strEq(url + ul - tl, target);
    }
    if (mode == 3) {
        int tl = cLenA(target);
        int ul = cLenA(url);
        if (tl > ul) return FALSE;
        for (int i = 0; i < tl; i++) if (url[i] != target[i]) return FALSE;
        return TRUE;
    }
    return FALSE;
}

// ---------------------------------------------------------------------------
// base64 (no CRT)
// ---------------------------------------------------------------------------
static const char kB64Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static char* advBase64Encode(const unsigned char* in, int n) {
    if (n < 0) n = 0;
    int outLen = ((n + 2) / 3) * 4;
    char* out = (char*)GlobalAlloc(GPTR, (SIZE_T)(outLen + 1));
    if (!out) return nullptr;
    int o = 0;
    for (int i = 0; i < n; i += 3) {
        unsigned a = in[i];
        unsigned b = (i + 1 < n) ? in[i + 1] : 0;
        unsigned c = (i + 2 < n) ? in[i + 2] : 0;
        unsigned v = (a << 16) | (b << 8) | c;
        out[o++] = kB64Alphabet[(v >> 18) & 63];
        out[o++] = kB64Alphabet[(v >> 12) & 63];
        out[o++] = (i + 1 < n) ? kB64Alphabet[(v >> 6) & 63] : '=';
        out[o++] = (i + 2 < n) ? kB64Alphabet[v & 63] : '=';
    }
    out[o] = 0;
    return out;
}
static int advB64Val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}
static unsigned char* advBase64DecodeRange(const char* s, int len, int* outLen) {
    if (outLen) *outLen = 0;
    if (!s || len <= 0) return nullptr;
    unsigned char* out = (unsigned char*)GlobalAlloc(GPTR, (SIZE_T)((len / 4 + 1) * 3 + 4));
    if (!out) return nullptr;
    int o = 0, bits = 0;
    unsigned acc = 0;
    for (int i = 0; i < len; i++) {
        char c = s[i];
        if (c == '=') break;
        int v = advB64Val(c);
        if (v < 0) continue;
        acc = ((acc << 6) | (unsigned)v) & 0x3FFFFu;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out[o++] = (unsigned char)((acc >> bits) & 0xFF);
        }
    }
    if (outLen) *outLen = o;
    return out;
}

// ---------------------------------------------------------------------------
// CDP call helpers
// ---------------------------------------------------------------------------
struct AdvSyncCall { BOOL used; BOOL done; BOOL ok; char* result; };
static WvPool<AdvSyncCall, 16> g_advSyncCalls;
struct AdvSyncHandler : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler> {
    AdvSyncCall* w;
    AdvSyncHandler(AdvSyncCall* ww = nullptr) : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(nullptr), w(ww) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR json) override {
        AdvSyncCall* c = w; if (!c) return S_OK;
        c->ok = SUCCEEDED(hr);
        c->result = wideDup(json ? json : L"");
        c->done = TRUE;
        return S_OK;
    }
};
static WvPool<AdvSyncHandler, 16> g_advSyncH;
struct AdvNoopHandler : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler> {
    AdvNoopHandler() : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(nullptr) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR json) override { (void)hr; (void)json; return S_OK; }
};
static AdvNoopHandler g_advNoop;
static bool g_advNoopInit = false;

static char* advCdpCallDyn(Unit* u, const char* method, const char* params, int timeoutMs, BOOL* outOk) {
    if (outOk) *outOk = FALSE;
    if (!u || !u->ready || !u->wv) return nullptr;
    int slot = -1;
    for (int i = 0; i < g_advSyncCalls.cap(); i++) {
        AdvSyncCall* c = g_advSyncCalls.at(i);
        if (c->used && c->done) {
            if (c->result) { GlobalFree(c->result); c->result = nullptr; }
            zeroBytes(c, (unsigned)sizeof(AdvSyncCall));
        }
        if (!c->used && slot < 0) slot = i;
    }
    if (slot < 0) {
        slot = g_advSyncCalls.cap();
        if (!g_advSyncCalls.ensureSlot(slot) || !g_advSyncH.ensureSlot(slot)) return nullptr;
    } else if (!g_advSyncH.ensureSlot(slot)) return nullptr;
    AdvSyncCall* call = &g_advSyncCalls[slot];
    zeroBytes(call, (unsigned)sizeof(AdvSyncCall));
    call->used = TRUE;
    new (&g_advSyncH[slot]) AdvSyncHandler(call);
    wchar_t* wm = utf8Dup(method);
    wchar_t* wp = utf8Dup(params && params[0] ? params : "{}");
    HRESULT hr = (wm && wp) ? u->wv->CallDevToolsProtocolMethod(wm, wp, &g_advSyncH[slot]) : E_FAIL;
    if (wm) GlobalFree(wm);
    if (wp) GlobalFree(wp);
    if (FAILED(hr)) { zeroBytes(call, (unsigned)sizeof(AdvSyncCall)); return nullptr; }
    if (!wvIsOwnerThread()) { wvSetError(u, WV_ERR_WRONG_THREAD, "Adv.CDP", "must call on owner thread"); return nullptr; }
    if (g_ownerPumpDepth > 16) { wvSetError(u, WV_ERR_BUSY, "Adv.CDP", "nested wait limit"); return nullptr; }
    g_ownerPumpDepth++;
    DWORD start = GetTickCount();
    while (!call->done) {
        DWORD elapsed = (DWORD)(GetTickCount() - start);
        if (elapsed >= (DWORD)timeoutMs) { g_ownerPumpDepth--; wvSetError(u, WV_ERR_TIMEOUT, "Adv.CDP", "CDP wait timeout"); return nullptr; }
        DWORD r = wvWaitPump(nullptr, (DWORD)timeoutMs - elapsed);
        if (r == WAIT_TIMEOUT || r == WAIT_FAILED) { g_ownerPumpDepth--; wvSetError(u, WV_ERR_TIMEOUT, "Adv.CDP", "CDP wait timeout"); return nullptr; }
    }
    g_ownerPumpDepth--;
    if (outOk) *outOk = call->ok;
    char* res = call->result;
    call->result = nullptr;
    zeroBytes(call, (unsigned)sizeof(AdvSyncCall));
    return res;
}
static BOOL advCdpOk(Unit* u, const char* method, const char* params, int timeoutMs) {
    BOOL ok = FALSE;
    char* r = advCdpCallDyn(u, method, params, timeoutMs, &ok);
    if (r) GlobalFree(r);
    return ok;
}
static void advCdpNoop(Unit* u, const char* method, const char* params) {
    if (!u || !u->ready || !u->wv) return;
    if (!g_advNoopInit) { new (&g_advNoop) AdvNoopHandler(); g_advNoopInit = true; }
    wchar_t* wm = utf8Dup(method);
    wchar_t* wp = utf8Dup(params && params[0] ? params : "{}");
    if (wm && wp) u->wv->CallDevToolsProtocolMethod(wm, wp, &g_advNoop);
    if (wm) GlobalFree(wm);
    if (wp) GlobalFree(wp);
}

static void advJsonQuoted(SB* b, const char* s) {
    sbCh(b, '"');
    sbJsonEsc(b, s ? s : "");
    sbCh(b, '"');
}

// ---------------------------------------------------------------------------
// proxy / environment args
// ---------------------------------------------------------------------------
static BOOL advHasEnvArgs(Unit* u) {
    AdvState* a = advPeek(u);
    return a && a->proxy[0];
}
static void advAppendEnvArgs(Unit* u, char* out, int cap) {
    AdvState* a = advPeek(u);
    if (!a || !a->proxy[0] || !out || cap <= 0) return;
    if (out[0]) catA(out, " ", cap);
    catA(out, "--proxy-server=", cap);
    catA(out, a->proxy, cap);
}

// ---------------------------------------------------------------------------
// replacement rules (WebResourceRequested)
// ---------------------------------------------------------------------------
static BOOL advHasReplaceRule(Unit* u) {
    AdvState* a = advPeek(u);
    if (!a) return FALSE;
    for (int i = 0; i < ADV_MAX_REPL; i++) if (a->repls[i].used) return TRUE;
    return FALSE;
}
static BOOL advHasModRule(Unit* u) {
    AdvState* a = advPeek(u);
    if (!a) return FALSE;
    for (int i = 0; i < ADV_MAX_MOD; i++) if (a->mods[i].used) return TRUE;
    return FALSE;
}
static BOOL advHasModifyMatching(Unit* u, const char* url) {
    AdvState* a = advPeek(u);
    if (!a || !url) return FALSE;
    for (int i = 0; i < ADV_MAX_MOD; i++) if (a->mods[i].used && advUrlMatch(a->mods[i].urlMode, a->mods[i].target, url)) return TRUE;
    return FALSE;
}
static BOOL advExternalFilterCoversAll(Unit* u) {
    if (!u) return FALSE;
    for (int i = 0; i < u->ruleCount; i++) {
        if (strEq(u->rulePattern[i], "*") && u->ruleCtx[i] == (int)COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL) return TRUE;
    }
    return FALSE;
}
static void advSyncReplaceFilter(Unit* u) {
    AdvState* a = advPeek(u);
    if (!a || !u || !u->ready || !u->wv) return;
    BOOL want = advHasReplaceRule(u) && !advExternalFilterCoversAll(u);
    if (want == a->replaceFilterAdded) return;
    wchar_t* wp = utf8Dup("*");
    if (!wp) return;
    if (want) {
        HRESULT hr = u->wv->AddWebResourceRequestedFilter(wp, COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        logHr("AdvAddFilter", hr);
        if (SUCCEEDED(hr)) a->replaceFilterAdded = TRUE;
    } else {
        u->wv->RemoveWebResourceRequestedFilter(wp, COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        a->replaceFilterAdded = FALSE;
    }
    GlobalFree(wp);
}
static char* advReadFileAll(const char* path, int* outLen) {
    if (outLen) *outLen = 0;
    if (!path || !path[0]) return nullptr;
    wchar_t* wp = utf8Dup(path);
    if (!wp) return nullptr;
    HANDLE h = CreateFileW(wp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    GlobalFree(wp);
    if (h == INVALID_HANDLE_VALUE) return nullptr;
    DWORD sz = GetFileSize(h, nullptr);
    if (sz == INVALID_FILE_SIZE || sz > 32 * 1024 * 1024) { CloseHandle(h); return nullptr; }
    char* buf = (char*)GlobalAlloc(GPTR, (SIZE_T)(sz + 1));
    if (!buf) { CloseHandle(h); return nullptr; }
    DWORD total = 0;
    while (total < sz) {
        DWORD got = 0;
        if (!ReadFile(h, buf + total, sz - total, &got, nullptr) || got == 0) break;
        total += got;
    }
    CloseHandle(h);
    buf[total] = 0;
    if (outLen) *outLen = (int)total;
    return buf;
}
static BOOL advApplyReplaceRule(Unit* u, RequestObj* r) {
    AdvState* a = advPeek(u);
    if (!a || !r || !r->url[0]) return FALSE;
    AdvReplRule* hit = nullptr;
    for (int i = 0; i < ADV_MAX_REPL; i++) {
        if (a->repls[i].used && advUrlMatch(a->repls[i].urlMode, a->repls[i].target, r->url)) { hit = &a->repls[i]; break; }
    }
    if (!hit) return FALSE;
    char* fileData = nullptr;
    const char* data = nullptr;
    int dataLen = 0;
    if (hit->isFile) {
        fileData = advReadFileAll(hit->filePath, &dataLen);
        if (!fileData) { logLine("[adv] replace file read failed"); return FALSE; }
        data = fileData;
    } else {
        data = hit->data ? hit->data : "";
        dataLen = hit->dataLen;
    }
    int rh = createResponseObj();
    ResponseObj* ro = getResponse(rh);
    if (!ro) { if (fileData) GlobalFree(fileData); return FALSE; }
    ro->modified = TRUE;
    ro->status = 200;
    copyA(ro->statusText, "OK", sizeof(ro->statusText));
    copyA(ro->mime, hit->mime[0] ? hit->mime : "application/octet-stream", sizeof(ro->mime));
    copyA(ro->headers, hit->headers, sizeof(ro->headers));
    responseStoreBody(ro, data, dataLen);
    if (fileData) GlobalFree(fileData);
    r->customRespHandle = rh;
    return TRUE;
}

// ---------------------------------------------------------------------------
// content modification rules
// ---------------------------------------------------------------------------
static const char* advCharsetNameFromContentType(const char* ct) {
    if (!ct) return "";
    for (const char* p = ct; *p; p++) {
        if (p[0] == 'c' || p[0] == 'C') {
            const char* q = p;
            const char* key = "charset";
            int i = 0; while (key[i] && q[i] && (q[i] == key[i] || (q[i] >= 'A' && q[i] <= 'Z' && q[i] - 'A' + 'a' == key[i]))) { i++; q++; }
            if (key[i] == 0) {
                while (*q == ' ' || *q == '\t') q++;
                if (*q == '=') {
                    q++;
                    while (*q == ' ' || *q == '\t' || *q == '"' || *q == '\'') q++;
                    return q;
                }
            }
        }
    }
    return "";
}
static int advCharsetCodePage(const char* cs) {
    if (!cs || !cs[0]) return 65001;
    char name[64];
    int n = 0;
    while (cs[n] && cs[n] != ';' && cs[n] != ' ' && cs[n] != '"' && cs[n] != '\'' && n < 63) { name[n] = cs[n]; n++; }
    name[n] = 0;
    if (strEqI(name, "utf-8") || strEqI(name, "utf8") || strEqI(name, "unicode-1-1-utf-8")) return 65001;
    if (strEqI(name, "gb2312") || strEqI(name, "gbk") || strEqI(name, "x-gbk") || strEqI(name, "cp936")) return 936;
    if (strEqI(name, "gb18030")) return 54936;
    if (strEqI(name, "big5") || strEqI(name, "big5-hkscs")) return 950;
    if (strEqI(name, "shift_jis") || strEqI(name, "shift-jis") || strEqI(name, "sjis")) return 932;
    if (strEqI(name, "euc-kr")) return 949;
    if (strEqI(name, "iso-8859-1") || strEqI(name, "latin1")) return 28591;
    if (strEqI(name, "utf-16le") || strEqI(name, "utf-16")) return 1200;
    if (strEqI(name, "utf-16be")) return 1201;
    return 65001;
}
static BOOL advEncodeForCharset(const char* utf8, const char* charset, char** out, int* outLen) {
    if (out) *out = nullptr;
    if (outLen) *outLen = 0;
    if (!utf8) utf8 = "";
    int cp = advCharsetCodePage(charset);
    int ulen = cLenA(utf8);
    if (cp == 65001) {
        char* b = (char*)GlobalAlloc(GPTR, (SIZE_T)(ulen + 1));
        if (!b) return FALSE;
        if (ulen > 0) copyBytes(b, utf8, (unsigned)ulen);
        b[ulen] = 0;
        if (out) *out = b; if (outLen) *outLen = ulen;
        return TRUE;
    }
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (wlen <= 0) return FALSE;
    wchar_t* w = (wchar_t*)GlobalAlloc(GPTR, (SIZE_T)wlen * sizeof(wchar_t));
    if (!w) return FALSE;
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, wlen);
    int blen = WideCharToMultiByte(cp, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (blen <= 0) { GlobalFree(w); return FALSE; }
    char* b = (char*)GlobalAlloc(GPTR, (SIZE_T)blen + 1);
    if (!b) { GlobalFree(w); return FALSE; }
    WideCharToMultiByte(cp, 0, w, -1, b, blen, nullptr, nullptr);
    GlobalFree(w);
    int n = blen > 0 ? blen - 1 : 0;
    b[n] = 0;
    if (out) *out = b; if (outLen) *outLen = n;
    return TRUE;
}
static int advByteFind(const char* hay, int hlen, const char* needle, int nlen, int start) {
    if (!hay || !needle || nlen <= 0 || start < 0 || start > hlen) return -1;
    for (int i = start; i + nlen <= hlen; i++) {
        int j = 0; for (; j < nlen; j++) if (hay[i + j] != needle[j]) break;
        if (j == nlen) return i;
    }
    return -1;
}
static BOOL advApplyOne(char** body, int* bodyLen, const char* find, int flen, const char* repl, int rlen, int mode) {
    if (!body || !*body || !find || flen <= 0) return FALSE;
    char* src = *body;
    int slen = *bodyLen;
    int first = advByteFind(src, slen, find, flen, 0);
    if (first < 0) return FALSE;
    SB out; sbInit(&out);
    if (mode == 0) {
        sbAppN(&out, src, first);
        if (rlen > 0) sbAppN(&out, repl, rlen);
        sbAppN(&out, src + first + flen, slen - first - flen);
    } else if (mode == 1) {
        int pos = 0;
        while (TRUE) {
            int idx = advByteFind(src, slen, find, flen, pos);
            if (idx < 0) break;
            sbAppN(&out, src + pos, idx - pos);
            if (rlen > 0) sbAppN(&out, repl, rlen);
            pos = idx + flen;
        }
        sbAppN(&out, src + pos, slen - pos);
    } else if (mode == 2) {
        int after = first + flen;
        sbAppN(&out, src, after);
        if (rlen > 0) sbAppN(&out, repl, rlen);
        sbAppN(&out, src + after, slen - after);
    } else {
        int pos = 0;
        while (TRUE) {
            int idx = advByteFind(src, slen, find, flen, pos);
            if (idx < 0) break;
            int after = idx + flen;
            sbAppN(&out, src + pos, after - pos);
            if (rlen > 0) sbAppN(&out, repl, rlen);
            pos = after;
        }
        sbAppN(&out, src + pos, slen - pos);
    }
    int n = out.len;
    char* nb = (char*)GlobalAlloc(GPTR, (SIZE_T)(n + 1));
    if (!nb) { sbFree(&out); return FALSE; }
    if (n > 0) copyBytes(nb, out.p, (unsigned)n);
    nb[n] = 0;
    sbFree(&out);
    GlobalFree(src);
    *body = nb;
    *bodyLen = n;
    return TRUE;
}
static BOOL advApplyModsToBody(Unit* u, const char* url, const char* charset, char** body, int* bodyLen) {
    AdvState* a = advPeek(u);
    if (!a || !url || !body || !*body) return FALSE;
    BOOL changed = FALSE;
    for (int i = 0; i < ADV_MAX_MOD; i++) {
        AdvModRule* r = &a->mods[i];
        if (!r->used || !advUrlMatch(r->urlMode, r->target, url)) continue;
        char* find = nullptr; int findLen = 0;
        char* repl = nullptr; int replLen = 0;
        if (!advEncodeForCharset(r->find, charset, &find, &findLen)) continue;
        if (!advEncodeForCharset(r->repl, charset, &repl, &replLen)) { if (find) GlobalFree(find); continue; }
        BOOL ch = advApplyOne(body, bodyLen, find, findLen, repl, replLen, r->replaceMode);
        if (find) GlobalFree(find);
        if (repl) GlobalFree(repl);
        if (ch) changed = TRUE;
    }
    return changed;
}

// ---------------------------------------------------------------------------
// CDP Fetch response interception
// ---------------------------------------------------------------------------
struct AdvFetchCtx {
    Unit* u;
    char requestId[128];
    char url[2048];
    int status;
    char statusText[128];
    char contentType[256];
    char charset[64];
    int headerCount;
    char headerNames[ADV_MAX_HEADERS][128];
    char headerValues[ADV_MAX_HEADERS][1024];
};
static AdvFetchCtx* advPauseNew(Unit* u) {
    AdvFetchCtx* c = (AdvFetchCtx*)GlobalAlloc(GPTR, (SIZE_T)sizeof(AdvFetchCtx));
    if (c) c->u = u;
    return c;
}
static void advFetchContinue(Unit* u, const char* requestId) {
    if (!u || !requestId || !requestId[0]) return;
    SB p; sbInit(&p);
    sbApp(&p, "{\"requestId\":"); advJsonQuoted(&p, requestId); sbApp(&p, "}");
    advCdpNoop(u, "Fetch.continueRequest", p.p ? p.p : "{}");
    sbFree(&p);
}
static void advHandleFetchedBody(AdvFetchCtx* ctx, HRESULT hr, LPCWSTR jsonw);

struct AdvFetchBodyHandler : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler> {
    AdvFetchCtx* ctx;
    int slot;
    AdvFetchBodyHandler() : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(nullptr), ctx(nullptr), slot(-1) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR json) override {
        AdvFetchCtx* c = ctx;
        ctx = nullptr;
        if (c) advHandleFetchedBody(c, hr, json);
        return S_OK;
    }
};
static WvPool<AdvFetchBodyHandler, 16> g_advBodyH;

struct AdvFetchFinishHandler : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler> {
    AdvFetchCtx* ctx;
    int slot;
    AdvFetchFinishHandler() : HandlerBase<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(nullptr), ctx(nullptr), slot(-1) {}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR json) override {
        (void)hr; (void)json;
        AdvFetchCtx* c = ctx;
        ctx = nullptr;
        if (c) GlobalFree(c);
        return S_OK;
    }
};
static WvPool<AdvFetchFinishHandler, 16> g_advFinH;

static void advSendFulfill(AdvFetchCtx* ctx, const unsigned char* body, int bodyLen) {
    Unit* u = ctx ? ctx->u : nullptr;
    if (!u || !u->ready || !u->wv) { if (ctx) GlobalFree(ctx); return; }
    BOOL hasEncoding = FALSE;
    for (int i = 0; i < ctx->headerCount; i++) {
        if (strEqI(ctx->headerNames[i], "content-encoding") && ctx->headerValues[i][0] && !strEqI(ctx->headerValues[i], "identity")) hasEncoding = TRUE;
    }
    BOOL looksGzip = (bodyLen >= 2 && (unsigned char)body[0] == 0x1F && (unsigned char)body[1] == 0x8B) ? TRUE : FALSE;
    BOOL keepEncoding = (hasEncoding && looksGzip) ? TRUE : FALSE;
    char* b64 = advBase64Encode(body, bodyLen);
    if (!b64) { advFetchContinue(u, ctx->requestId); GlobalFree(ctx); return; }
    SB p; sbInit(&p);
    sbApp(&p, "{\"requestId\":"); advJsonQuoted(&p, ctx->requestId);
    sbApp(&p, ",\"responseCode\":"); sbInt(&p, ctx->status > 0 ? ctx->status : 200);
    sbApp(&p, ",\"responsePhrase\":"); advJsonQuoted(&p, ctx->statusText[0] ? ctx->statusText : "OK");
    sbApp(&p, ",\"responseHeaders\":[");
    BOOL first = TRUE;
    for (int i = 0; i < ctx->headerCount; i++) {
        const char* nm = ctx->headerNames[i];
        if (strEqI(nm, "content-length") || strEqI(nm, "transfer-encoding")) continue;
        if (strEqI(nm, "content-encoding") && !keepEncoding) continue;
        if (!first) sbCh(&p, ',');
        first = FALSE;
        sbApp(&p, "{\"name\":"); advJsonQuoted(&p, nm);
        sbApp(&p, ",\"value\":"); advJsonQuoted(&p, ctx->headerValues[i]); sbCh(&p, '}');
    }
    if (!first) sbCh(&p, ',');
    sbApp(&p, "{\"name\":\"content-length\",\"value\":\"");
    sbInt(&p, bodyLen);
    sbApp(&p, "\"}],\"body\":");
    advJsonQuoted(&p, b64);
    sbCh(&p, '}');
    GlobalFree(b64);
    int slot = -1;
    for (int i = 0; i < g_advFinH.cap(); i++) { AdvFetchFinishHandler* h = g_advFinH.at(i); if (!h || !h->ctx) { slot = i; break; } }
    if (slot < 0) {
        slot = g_advFinH.cap();
        if (!g_advFinH.ensureSlot(slot)) { advFetchContinue(u, ctx->requestId); sbFree(&p); GlobalFree(ctx); return; }
    }
    AdvFetchFinishHandler* fh = g_advFinH.at(slot);
    zeroBytes(fh, (unsigned)sizeof(AdvFetchFinishHandler));
    new (fh) AdvFetchFinishHandler();
    fh->ctx = ctx;
    fh->slot = slot;
    wchar_t* wm = utf8Dup("Fetch.fulfillRequest");
    wchar_t* wp = utf8Dup(p.p ? p.p : "{}");
    HRESULT chr = (wm && wp) ? u->wv->CallDevToolsProtocolMethod(wm, wp, &g_advFinH[slot]) : E_FAIL;
    if (FAILED(chr)) logHr("FetchFulfill", chr);
    if (wm) GlobalFree(wm);
    if (wp) GlobalFree(wp);
    sbFree(&p);
    if (FAILED(chr)) {
        g_advFinH[slot].ctx = nullptr;
        GlobalFree(ctx);
    }
}
static void advHandleFetchedBody(AdvFetchCtx* ctx, HRESULT hr, LPCWSTR jsonw) {
    Unit* u = ctx ? ctx->u : nullptr;
    if (!u || !u->used || !u->ready || !u->wv) { if (ctx) GlobalFree(ctx); return; }
    if (FAILED(hr) || !jsonw) { advFetchContinue(u, ctx->requestId); GlobalFree(ctx); return; }
    char* json = wideDup(jsonw);
    if (!json) { advFetchContinue(u, ctx->requestId); GlobalFree(ctx); return; }
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    BOOL b64 = FALSE;
    unsigned char* body = nullptr;
    int bodyLen = 0;
    if (wParseJsonText(json, &root) && root.type == WV_MAP && root.map) {
        WValue* bv = wvCdpGet(root.map, "base64Encoded"); if (bv && bv->type == WV_BOOL) b64 = bv->b;
        WValue* bodyVal = wvCdpGet(root.map, "body");
        if (bodyVal && bodyVal->type == WV_TEXT) {
            const char* s = bodyVal->text ? bodyVal->text : "";
            int rawLen = cLenA(s);
            if (b64) body = advBase64DecodeRange(s, rawLen, &bodyLen);
            else {
                body = (unsigned char*)GlobalAlloc(GPTR, (SIZE_T)(rawLen + 1));
                if (body) { copyBytes(body, s, (unsigned)rawLen); body[rawLen] = 0; bodyLen = rawLen; }
            }
        }
    }
    wvalFree(&root);
    GlobalFree(json);
    if (!body) { advFetchContinue(u, ctx->requestId); GlobalFree(ctx); return; }
    char* mb = (char*)body;
    BOOL changed = advApplyModsToBody(u, ctx->url, ctx->charset, &mb, &bodyLen);
    if (!changed) { if (mb) GlobalFree(mb); advFetchContinue(u, ctx->requestId); GlobalFree(ctx); return; }
    advSendFulfill(ctx, (const unsigned char*)mb, bodyLen);
    if (mb) GlobalFree(mb);
}
static void advBuildFetchPatterns(Unit* u, SB* p) {
    AdvState* a = advPeek(u);
    sbApp(p, "{\"patterns\":[");
    BOOL first = TRUE;
    if (a) {
        for (int i = 0; i < ADV_MAX_MOD; i++) {
            AdvModRule* r = &a->mods[i];
            if (!r->used) continue;
            char pat[1400];
            pat[0] = 0;
            if (r->urlMode == 0) copyA(pat, r->target, sizeof(pat));
            else if (r->urlMode == 1) { copyA(pat, "*", sizeof(pat)); catA(pat, r->target, sizeof(pat)); catA(pat, "*", sizeof(pat)); }
            else if (r->urlMode == 2) { copyA(pat, "*", sizeof(pat)); catA(pat, r->target, sizeof(pat)); }
            else { copyA(pat, r->target, sizeof(pat)); catA(pat, "*", sizeof(pat)); }
            if (!first) sbCh(p, ',');
            first = FALSE;
            sbApp(p, "{\"urlPattern\":");
            advJsonQuoted(p, pat);
            sbApp(p, ",\"requestStage\":\"Response\"}");
        }
    }
    if (first) sbApp(p, "{\"urlPattern\":\"*\",\"requestStage\":\"Response\"}");
    sbApp(p, "]}");
}
static BOOL advSetFetch(Unit* u, BOOL enable) {
    AdvState* a = advGet(u);
    if (!a || !u || !u->ready || !u->wv) return FALSE;
    if (enable) {
        if (!a->fetchSubscribed) {
            if (cdpSubscribe(u, "Fetch.requestPaused", TRUE)) a->fetchSubscribed = TRUE;
        }
        if (a->fetchEnabled) {
            advCdpOk(u, "Fetch.disable", "{}", 1500);
            a->fetchEnabled = FALSE;
        }
        SB p; sbInit(&p);
        advBuildFetchPatterns(u, &p);
        BOOL ok = advCdpOk(u, "Fetch.enable", p.p ? p.p : "{\"patterns\":[{\"urlPattern\":\"*\",\"requestStage\":\"Response\"}]}", 2500);
        sbFree(&p);
        logLine(ok ? "[adv] Fetch.enable ok" : "[adv] Fetch.enable failed");
        if (ok) a->fetchEnabled = TRUE;
        return ok;
    } else {
        if (a->fetchEnabled) { advCdpNoop(u, "Fetch.disable", "{}"); a->fetchEnabled = FALSE; }
        if (a->fetchSubscribed) { cdpUnsubscribe(u, "Fetch.requestPaused"); a->fetchSubscribed = FALSE; }
        return TRUE;
    }
}
static void advSyncFetch(Unit* u) {
    AdvState* a = advPeek(u);
    if (!a) return;
    if (advHasModRule(u)) advSetFetch(u, TRUE);
    else if (a->fetchEnabled) advSetFetch(u, FALSE);
}
static BOOL advOnFetchPaused(Unit* u, const char* json) {
    if (!u || !u->used || !json) return FALSE;
    char requestId[128], url[2048];
    requestId[0] = url[0] = 0;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(json, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return FALSE; }
    WValue* v = wvCdpGet(root.map, "requestId");
    if (v && v->type == WV_TEXT) copyA(requestId, v->text ? v->text : "", sizeof(requestId));
    if (!requestId[0]) { wvalFree(&root); return FALSE; }
    WValue* reqObj = wvCdpGet(root.map, "request");
    if (reqObj && reqObj->type == WV_MAP && reqObj->map) {
        v = wvCdpGet(reqObj->map, "url"); if (v && v->type == WV_TEXT) copyA(url, v->text ? v->text : "", sizeof(url));
    }
    if (!url[0] || !advHasModifyMatching(u, url)) {
        advFetchContinue(u, requestId);
        wvalFree(&root);
        return TRUE;
    }
    AdvFetchCtx* ctx = advPauseNew(u);
    if (!ctx) { advFetchContinue(u, requestId); wvalFree(&root); return FALSE; }
    copyA(ctx->requestId, requestId, sizeof(ctx->requestId));
    copyA(ctx->url, url, sizeof(ctx->url));
    v = wvCdpGet(root.map, "responseStatusCode"); ctx->status = (v && v->type == WV_INT) ? v->i : 200;
    v = wvCdpGet(root.map, "responseStatusText"); if (v && v->type == WV_TEXT) copyA(ctx->statusText, v->text ? v->text : "", sizeof(ctx->statusText));
    WValue* hdrArr = wvCdpGet(root.map, "responseHeaders");
    if (hdrArr && hdrArr->type == WV_LIST && hdrArr->list) {
        for (int hi = 0; hi < hdrArr->list->count && ctx->headerCount < ADV_MAX_HEADERS; hi++) {
            WValue* item = &hdrArr->list->items[hi];
            if (item->type != WV_MAP || !item->map) continue;
            WValue* nv = wvCdpGet(item->map, "name"); WValue* vv = wvCdpGet(item->map, "value");
            const char* hn = (nv && nv->type == WV_TEXT) ? (nv->text ? nv->text : "") : "";
            const char* hv = (vv && vv->type == WV_TEXT) ? (vv->text ? vv->text : "") : "";
            if (!hn[0]) continue;
            int idx = ctx->headerCount++;
            copyA(ctx->headerNames[idx], hn, sizeof(ctx->headerNames[idx]));
            copyA(ctx->headerValues[idx], hv, sizeof(ctx->headerValues[idx]));
            if (strEqI(hn, "content-type")) {
                copyA(ctx->contentType, hv, sizeof(ctx->contentType));
                const char* cs = advCharsetNameFromContentType(hv);
                if (cs && cs[0]) {
                    int n = 0; while (cs[n] && cs[n] != ';' && cs[n] != ' ' && cs[n] != '"' && cs[n] != '\'' && n < 63) { ctx->charset[n] = cs[n]; n++; }
                    ctx->charset[n] = 0;
                }
            }
        }
    }
    wvalFree(&root);
    int slot = -1;
    for (int i = 0; i < g_advBodyH.cap(); i++) { AdvFetchBodyHandler* h = g_advBodyH.at(i); if (!h || !h->ctx) { slot = i; break; } }
    if (slot < 0) {
        slot = g_advBodyH.cap();
        if (!g_advBodyH.ensureSlot(slot)) { advFetchContinue(u, requestId); GlobalFree(ctx); return FALSE; }
    }
    SB p; sbInit(&p);
    sbApp(&p, "{\"requestId\":"); advJsonQuoted(&p, requestId); sbCh(&p, '}');
    AdvFetchBodyHandler* bh = g_advBodyH.at(slot);
    zeroBytes(bh, (unsigned)sizeof(AdvFetchBodyHandler));
    new (bh) AdvFetchBodyHandler();
    bh->ctx = ctx;
    bh->slot = slot;
    wchar_t* wm = utf8Dup("Fetch.getResponseBody");
    wchar_t* wp = utf8Dup(p.p ? p.p : "{}");
    HRESULT chr = (wm && wp) ? u->wv->CallDevToolsProtocolMethod(wm, wp, &g_advBodyH[slot]) : E_FAIL;
    if (wm) GlobalFree(wm);
    if (wp) GlobalFree(wp);
    sbFree(&p);
    if (FAILED(chr)) {
        g_advBodyH[slot].ctx = nullptr;
        advFetchContinue(u, requestId);
        GlobalFree(ctx);
        return FALSE;
    }
    return TRUE;
}

// ---------------------------------------------------------------------------
// execution contexts
// ---------------------------------------------------------------------------
static void advClearCtxs(AdvState* a) {
    if (!a) return;
    zeroBytes(a->ctxs, (unsigned)sizeof(a->ctxs));
}
static void advSubscribeExec(Unit* u, BOOL on) {
    if (!u || !u->wv) return;
    if (on) {
        cdpSubscribe(u, "Runtime.executionContextCreated", TRUE);
        cdpSubscribe(u, "Runtime.executionContextDestroyed", TRUE);
        cdpSubscribe(u, "Runtime.executionContextsCleared", TRUE);
        cdpEnableDomain(u, L"Runtime.enable");
    }
}
static void advOnExecContextCreated(Unit* u, const char* json) {
    AdvState* a = advGet(u);
    if (!a || !json) return;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(json, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return; }
    WValue* c = wvCdpGet(root.map, "context");
    if (!c || c->type != WV_MAP || !c->map) { wvalFree(&root); return; }
    WValue* iv = wvCdpGet(c->map, "id"); int id = (iv && iv->type == WV_INT) ? iv->i : 0;
    if (id <= 0) { wvalFree(&root); return; }
    AdvExecCtx* slot = nullptr;
    for (int i = 0; i < ADV_MAX_CTX; i++) if (a->ctxs[i].used && a->ctxs[i].id == id) { slot = &a->ctxs[i]; break; }
    if (!slot) for (int i = 0; i < ADV_MAX_CTX; i++) if (!a->ctxs[i].used) { slot = &a->ctxs[i]; break; }
    if (!slot) { wvalFree(&root); return; }
    zeroBytes(slot, (unsigned)sizeof(AdvExecCtx));
    slot->used = TRUE; slot->id = id;
    WValue* v = wvCdpGet(c->map, "name"); if (v && v->type == WV_TEXT) copyA(slot->name, v->text ? v->text : "", sizeof(slot->name));
    v = wvCdpGet(c->map, "origin"); if (v && v->type == WV_TEXT) copyA(slot->origin, v->text ? v->text : "", sizeof(slot->origin));
    WValue* aux = wvCdpGet(c->map, "auxData");
    if (aux && aux->type == WV_MAP && aux->map) {
        v = wvCdpGet(aux->map, "frameId"); if (v && v->type == WV_TEXT) copyA(slot->frameId, v->text ? v->text : "", sizeof(slot->frameId));
        v = wvCdpGet(aux->map, "isDefault"); if (v && v->type == WV_BOOL) slot->isDefault = v->b;
    }
    wvalFree(&root);
}
static void advOnExecContextDestroyed(Unit* u, const char* json) {
    AdvState* a = advPeek(u);
    if (!a || !json) return;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(json, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return; }
    WValue* iv = wvCdpGet(root.map, "executionContextId");
    int id = (iv && iv->type == WV_INT) ? iv->i : 0;
    wvalFree(&root);
    if (id <= 0) return;
    for (int i = 0; i < ADV_MAX_CTX; i++) if (a->ctxs[i].used && a->ctxs[i].id == id) { zeroBytes(&a->ctxs[i], (unsigned)sizeof(AdvExecCtx)); break; }
}
static void advOnExecContextsCleared(Unit* u) {
    AdvState* a = advPeek(u);
    if (a) advClearCtxs(a);
}

static void advOnDebuggerPaused(Unit* u, const char* json) {
    AdvState* a = advGet(u);
    if (!a || !json) return;
    if (a->debugPauseJson) { GlobalFree(a->debugPauseJson); a->debugPauseJson = nullptr; }
    a->debugPauseJson = dupCStrGlobal(json);
    a->debugPaused = TRUE;
    char reason[64]; reason[0] = 0;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (wParseJsonText(json, &root) && root.type == WV_MAP && root.map) {
        WValue* rv = wvCdpGet(root.map, "reason");
        if (rv && rv->type == WV_TEXT) copyA(reason, rv->text ? rv->text : "", sizeof(reason));
    }
    wvalFree(&root);
    fireBrowserTextText(u, EV_DEBUG_PAUSED, reason, json);
}
static void advOnDebuggerResumed(Unit* u) {
    AdvState* a = advPeek(u);
    if (a) a->debugPaused = FALSE;
}
static void advOnFileChooserOpened(Unit* u, const char* json) {
    if (!u || !json) return;
    AdvState* a = advGet(u);
    if (!a || !a->fileChooserEnabled) return;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    int nodeId = 0; char mode[32]; mode[0] = 0;
    if (wParseJsonText(json, &root) && root.type == WV_MAP && root.map) {
        WValue* nid = wvCdpGet(root.map, "backendNodeId");
        if (nid && nid->type == WV_INT) nodeId = nid->i;
        WValue* mv = wvCdpGet(root.map, "mode");
        if (mv && mv->type == WV_TEXT) copyA(mode, mv->text ? mv->text : "", sizeof(mode));
    }
    wvalFree(&root);
    a->fileChooserPending = TRUE;
    a->fileChooserNodeId = nodeId;
    copyA(a->fileChooserMode, mode, sizeof(a->fileChooserMode));
    fireBrowserTextIntEv(u, EV_FILE_CHOOSER, mode, nodeId);
}
static AdvExecCtx* advFindCtxById(AdvState* a, int id) {
    if (!a) return nullptr;
    for (int i = 0; i < ADV_MAX_CTX; i++) if (a->ctxs[i].used && a->ctxs[i].id == id) return &a->ctxs[i];
    return nullptr;
}
static AdvExecCtx* advFindDefaultCtxForFrame(AdvState* a, const char* frameId) {
    if (!a || !frameId || !frameId[0]) return nullptr;
    AdvExecCtx* fallback = nullptr;
    for (int i = 0; i < ADV_MAX_CTX; i++) {
        AdvExecCtx* c = &a->ctxs[i];
        if (!c->used || !strEq(c->frameId, frameId)) continue;
        if (c->isDefault) return c;
        if (!fallback) fallback = c;
    }
    return fallback;
}
static BOOL advFrameIdByIndex(AdvState* a, int index, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!a || index < 0) return FALSE;
    int uniq = 0;
    for (int i = 0; i < ADV_MAX_CTX; i++) {
        AdvExecCtx* c = &a->ctxs[i];
        if (!c->used || !c->frameId[0]) continue;
        BOOL seen = FALSE;
        for (int j = 0; j < i; j++) if (a->ctxs[j].used && strEq(a->ctxs[j].frameId, c->frameId)) { seen = TRUE; break; }
        if (seen) continue;
        if (uniq == index) { copyA(out, c->frameId, cap); return TRUE; }
        uniq++;
    }
    return FALSE;
}
static BOOL advParseEvalResult(const char* res, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!res) return FALSE;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(res, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return FALSE; }
    BOOL ok = FALSE;
    WValue* ex = wvCdpGet(root.map, "exceptionDetails");
    if (ex && ex->type == WV_MAP && ex->map) {
        WValue* tv = wvCdpGet(ex->map, "text");
        WValue* eo = wvCdpGet(ex->map, "exception");
        WValue* dv = (eo && eo->type == WV_MAP && eo->map) ? wvCdpGet(eo->map, "description") : nullptr;
        if (dv && dv->type == WV_TEXT && dv->text && dv->text[0]) copyA(out, dv->text, cap);
        else if (tv && tv->type == WV_TEXT && tv->text && tv->text[0]) copyA(out, tv->text, cap);
        else copyA(out, "脚本执行异常", cap);
        wvalFree(&root);
        return FALSE;
    }
    WValue* r = wvCdpGet(root.map, "result");
    if (!r || r->type != WV_MAP || !r->map) { wvalFree(&root); return FALSE; }
    WValue* v = wvCdpGet(r->map, "value");
    if (v) {
        SB sb; sbInit(&sb); wvCdpValText(v, &sb); copyA(out, sb.p ? sb.p : "", cap); sbFree(&sb);
        ok = TRUE;
    } else {
        WValue* d = wvCdpGet(r->map, "description");
        if (d && d->type == WV_TEXT) copyA(out, d->text ? d->text : "", cap);
        ok = TRUE;
    }
    wvalFree(&root);
    return ok;
}
static BOOL advEval(Unit* u, int contextId, const char* js, int timeoutMs, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!u || !u->ready || !u->wv) return FALSE;
    if (timeoutMs < 100) timeoutMs = 100;
    SB p; sbInit(&p);
    sbApp(&p, "{\"expression\":"); advJsonQuoted(&p, js ? js : "");
    sbApp(&p, ",\"returnByValue\":true,\"awaitPromise\":true,\"userGesture\":true,\"silent\":false");
    if (contextId > 0) { sbApp(&p, ",\"contextId\":"); sbInt(&p, contextId); }
    sbCh(&p, '}');
    BOOL ok = FALSE;
    char* res = advCdpCallDyn(u, "Runtime.evaluate", p.p ? p.p : "{}", timeoutMs, &ok);
    sbFree(&p);
    if (!ok || !res) { if (res) GlobalFree(res); copyA(out, "CDP调用失败", cap); return FALSE; }
    BOOL r = advParseEvalResult(res, out, cap);
    GlobalFree(res);
    return r;
}

// ---------------------------------------------------------------------------
// input events
// ---------------------------------------------------------------------------
static void advSleep(int ms) { if (ms > 0) Sleep((DWORD)ms); }
static BOOL advSendTouchRaw(Unit* u, int type, int x, int y, int modifiers) {
    const char* t = type == 0 ? "touchStart" : type == 1 ? "touchMove" : type == 2 ? "touchCancel" : "touchEnd";
    SB p; sbInit(&p);
    sbApp(&p, "{\"type\":"); advJsonQuoted(&p, t);
    sbApp(&p, ",\"touchPoints\":[");
    if (type == 0 || type == 1) {
        sbApp(&p, "{\"x\":"); sbInt(&p, x);
        sbApp(&p, ",\"y\":"); sbInt(&p, y);
        sbApp(&p, ",\"id\":0,\"radiusX\":1,\"radiusY\":1,\"force\":1}");
    }
    sbApp(&p, "],\"modifiers\":"); sbInt(&p, modifiers); sbCh(&p, '}');
    BOOL ok = advCdpOk(u, "Input.dispatchTouchEvent", p.p ? p.p : "{}", 3000);
    sbFree(&p);
    return ok;
}
static BOOL advSendMouseRaw(Unit* u, const char* type, int x, int y, int modifiers, const char* button, int buttons, int clickCount, int dx, int dy, const char* pointerType) {
    SB p; sbInit(&p);
    sbApp(&p, "{\"type\":"); advJsonQuoted(&p, type ? type : "mouseMoved");
    sbApp(&p, ",\"x\":"); sbInt(&p, x);
    sbApp(&p, ",\"y\":"); sbInt(&p, y);
    sbApp(&p, ",\"modifiers\":"); sbInt(&p, modifiers);
    sbApp(&p, ",\"button\":"); advJsonQuoted(&p, button && button[0] ? button : "none");
    sbApp(&p, ",\"buttons\":"); sbInt(&p, buttons);
    sbApp(&p, ",\"clickCount\":"); sbInt(&p, clickCount);
    sbApp(&p, ",\"deltaX\":"); sbInt(&p, dx);
    sbApp(&p, ",\"deltaY\":"); sbInt(&p, dy);
    sbApp(&p, ",\"pointerType\":"); advJsonQuoted(&p, pointerType && pointerType[0] ? pointerType : "mouse");
    sbCh(&p, '}');
    BOOL ok = advCdpOk(u, "Input.dispatchMouseEvent", p.p ? p.p : "{}", 3000);
    sbFree(&p);
    return ok;
}
static BOOL advSendKeyRaw(Unit* u, const char* type, int modifiers, const char* text, const char* unmodifiedText, const char* keyIdentifier, const char* code, const char* key, int vk, int nativeVk, BOOL autoRepeat, BOOL isKeypad, BOOL isSystemKey, int location) {
    SB p; sbInit(&p);
    sbApp(&p, "{\"type\":"); advJsonQuoted(&p, type ? type : "keyDown");
    sbApp(&p, ",\"modifiers\":"); sbInt(&p, modifiers);
    sbApp(&p, ",\"text\":"); advJsonQuoted(&p, text ? text : "");
    sbApp(&p, ",\"unmodifiedText\":"); advJsonQuoted(&p, unmodifiedText ? unmodifiedText : "");
    sbApp(&p, ",\"keyIdentifier\":"); advJsonQuoted(&p, keyIdentifier ? keyIdentifier : "");
    sbApp(&p, ",\"code\":"); advJsonQuoted(&p, code ? code : "");
    sbApp(&p, ",\"key\":"); advJsonQuoted(&p, key ? key : "");
    sbApp(&p, ",\"windowsVirtualKeyCode\":"); sbInt(&p, vk);
    sbApp(&p, ",\"nativeVirtualKeyCode\":"); sbInt(&p, nativeVk);
    sbApp(&p, ",\"autoRepeat\":"); sbApp(&p, autoRepeat ? "true" : "false");
    sbApp(&p, ",\"isKeypad\":"); sbApp(&p, isKeypad ? "true" : "false");
    sbApp(&p, ",\"isSystemKey\":"); sbApp(&p, isSystemKey ? "true" : "false");
    sbApp(&p, ",\"location\":"); sbInt(&p, location);
    sbCh(&p, '}');
    BOOL ok = advCdpOk(u, "Input.dispatchKeyEvent", p.p ? p.p : "{}", 3000);
    sbFree(&p);
    return ok;
}
static void advKeyMap(int vk, char* key, int kcap, char* code, int ccap) {
    if (key && kcap > 0) key[0] = 0;
    if (code && ccap > 0) code[0] = 0;
    if (vk >= 65 && vk <= 90) {
        char ch = (char)('a' + (vk - 65));
        if (key && kcap > 1) { key[0] = ch; key[1] = 0; }
        if (code && ccap > 6) { code[0] = 'K'; code[1] = 'e'; code[2] = 'y'; code[3] = (char)('A' + (vk - 65)); code[4] = 0; }
        return;
    }
    if (vk >= 48 && vk <= 57) {
        if (key && kcap > 1) { key[0] = (char)('0' + (vk - 48)); key[1] = 0; }
        if (code && ccap > 7) { code[0] = 'D'; code[1] = 'i'; code[2] = 'g'; code[3] = 'i'; code[4] = 't'; code[5] = (char)('0' + (vk - 48)); code[6] = 0; }
        return;
    }
    const char* k = ""; const char* c = "";
    switch (vk) {
    case 13: k = "Enter"; c = "Enter"; break;
    case 9: k = "Tab"; c = "Tab"; break;
    case 27: k = "Escape"; c = "Escape"; break;
    case 8: k = "Backspace"; c = "Backspace"; break;
    case 46: k = "Delete"; c = "Delete"; break;
    case 32: k = " "; c = "Space"; break;
    case 37: k = "ArrowLeft"; c = "ArrowLeft"; break;
    case 38: k = "ArrowUp"; c = "ArrowUp"; break;
    case 39: k = "ArrowRight"; c = "ArrowRight"; break;
    case 40: k = "ArrowDown"; c = "ArrowDown"; break;
    case 36: k = "Home"; c = "Home"; break;
    case 35: k = "End"; c = "End"; break;
    case 33: k = "PageUp"; c = "PageUp"; break;
    case 34: k = "PageDown"; c = "PageDown"; break;
    case 16: k = "Shift"; c = "ShiftLeft"; break;
    case 17: k = "Control"; c = "ControlLeft"; break;
    case 18: k = "Alt"; c = "AltLeft"; break;
    default:
        if (vk >= 112 && vk <= 123) { char fk[8]; char fc[8]; int n = vk - 111; fk[0] = 'F'; if (n >= 10) { fk[1] = '1'; fk[2] = (char)('0' + n - 10); fk[3] = 0; } else { fk[1] = (char)('0' + n); fk[2] = 0; } copyA(fc, fk, 8); k = fk; c = fc; }
        break;
    }
    if (key && kcap > 0) copyA(key, k, kcap);
    if (code && ccap > 0) copyA(code, c, ccap);
}
static BOOL advKeyEventByVk(Unit* u, const char* type, int vk, int modifiers, BOOL isKeypad) {
    char key[32], code[32];
    advKeyMap(vk, key, sizeof(key), code, sizeof(code));
    return advSendKeyRaw(u, type, modifiers, "", "", "", code, key, vk, vk, FALSE, isKeypad, FALSE, 0);
}
static BOOL advKeyInsertText(Unit* u, const char* text, int delayMs) {
    if (!u || !u->ready || !u->wv) return FALSE;
    if (!text) text = "";
    if (delayMs <= 0) {
        SB p; sbInit(&p);
        sbApp(&p, "{\"text\":"); advJsonQuoted(&p, text); sbCh(&p, '}');
        BOOL ok = advCdpOk(u, "Input.insertText", p.p ? p.p : "{}", 3000);
        sbFree(&p);
        return ok;
    }
    const char* s = text;
    while (*s) {
        int n = 1;
        unsigned char c = (unsigned char)*s;
        if (c >= 0xF0) n = 4; else if (c >= 0xE0) n = 3; else if (c >= 0xC0) n = 2;
        char ch[8]; int i = 0;
        for (; i < n && s[i]; i++) ch[i] = s[i];
        ch[i] = 0;
        SB p; sbInit(&p);
        sbApp(&p, "{\"text\":"); advJsonQuoted(&p, ch); sbCh(&p, '}');
        BOOL ok = advCdpOk(u, "Input.insertText", p.p ? p.p : "{}", 3000);
        sbFree(&p);
        if (!ok) return FALSE;
        s += i;
        advSleep(delayMs);
    }
    return TRUE;
}

// ---------------------------------------------------------------------------
// rules management
// ---------------------------------------------------------------------------
static BOOL advAddModRule(Unit* u, int urlMode, const char* target, int replaceMode, const char* find, const char* repl) {
    if (!u || !target || !target[0] || !find || !find[0] || urlMode < 0 || urlMode > 3) return FALSE;
    if (!repl) repl = "";
    if (cLenA(target) >= 1024 || cLenA(find) >= 512 || cLenA(repl) >= 512) return FALSE;
    AdvState* a = advGet(u);
    if (!a) return FALSE;
    int slot = -1;
    for (int i = 0; i < ADV_MAX_MOD; i++) if (!a->mods[i].used) { slot = i; break; }
    if (slot < 0) return FALSE;
    AdvModRule* r = &a->mods[slot];
    zeroBytes(r, (unsigned)sizeof(AdvModRule));
    r->used = TRUE;
    r->urlMode = urlMode;
    copyA(r->target, target, sizeof(r->target));
    if (replaceMode < 0) replaceMode = 0;
    if (replaceMode > 3) replaceMode = 3;
    r->replaceMode = replaceMode;
    copyA(r->find, find, sizeof(r->find));
    copyA(r->repl, repl, sizeof(r->repl));
    if (u->ready) advSyncFetch(u);
    return TRUE;
}
static BOOL advCancelModByTarget(Unit* u, const char* target) {
    AdvState* a = advPeek(u);
    if (!a || !target) return FALSE;
    BOOL any = FALSE;
    for (int i = 0; i < ADV_MAX_MOD; i++) if (a->mods[i].used && strEq(a->mods[i].target, target)) { zeroBytes(&a->mods[i], (unsigned)sizeof(AdvModRule)); any = TRUE; }
    if (any) advSyncFetch(u);
    return any;
}
static BOOL advCancelAllMods(Unit* u) {
    AdvState* a = advPeek(u);
    if (!a) return TRUE;
    BOOL any = advHasModRule(u);
    zeroBytes(a->mods, (unsigned)sizeof(a->mods));
    if (any) advSyncFetch(u);
    return TRUE;
}
static BOOL advAddReplRule(Unit* u, int urlMode, const char* target, const char* mime, const char* headers, BOOL isFile, const char* dataOrPath) {
    if (!u || !target || !target[0] || urlMode < 0 || urlMode > 3) return FALSE;
    if (cLenA(target) >= 1024 || cLenA(mime) >= 128 || cLenA(headers) >= 1024 || cLenA(dataOrPath) >= 1024) return FALSE;
    AdvState* a = advGet(u);
    if (!a) return FALSE;
    int slot = -1;
    for (int i = 0; i < ADV_MAX_REPL; i++) if (!a->repls[i].used) { slot = i; break; }
    if (slot < 0) return FALSE;
    AdvReplRule* r = &a->repls[slot];
    zeroBytes(r, (unsigned)sizeof(AdvReplRule));
    r->used = TRUE;
    r->urlMode = urlMode;
    copyA(r->target, target, sizeof(r->target));
    copyA(r->mime, mime ? mime : "", sizeof(r->mime));
    copyA(r->headers, headers ? headers : "", sizeof(r->headers));
    r->isFile = isFile;
    if (isFile) copyA(r->filePath, dataOrPath ? dataOrPath : "", sizeof(r->filePath));
    else {
        int len = cLenA(dataOrPath);
        r->data = (char*)GlobalAlloc(GPTR, (SIZE_T)(len + 1));
        if (r->data) { if (len > 0) copyBytes(r->data, dataOrPath, (unsigned)len); r->data[len] = 0; r->dataLen = len; }
    }
    if (u->ready) advSyncReplaceFilter(u);
    return TRUE;
}
static BOOL advCancelReplByTarget(Unit* u, const char* target) {
    AdvState* a = advPeek(u);
    if (!a || !target) return FALSE;
    BOOL any = FALSE;
    for (int i = 0; i < ADV_MAX_REPL; i++) {
        if (a->repls[i].used && strEq(a->repls[i].target, target)) {
            if (a->repls[i].data) { GlobalFree(a->repls[i].data); a->repls[i].data = nullptr; }
            zeroBytes(&a->repls[i], (unsigned)sizeof(AdvReplRule));
            any = TRUE;
        }
    }
    if (any && u->ready) advSyncReplaceFilter(u);
    return any;
}
static BOOL advCancelAllRepls(Unit* u) {
    AdvState* a = advPeek(u);
    if (!a) return TRUE;
    for (int i = 0; i < ADV_MAX_REPL; i++) {
        if (a->repls[i].data) { GlobalFree(a->repls[i].data); a->repls[i].data = nullptr; }
    }
    zeroBytes(a->repls, (unsigned)sizeof(a->repls));
    if (u->ready) advSyncReplaceFilter(u);
    return TRUE;
}

// ---------------------------------------------------------------------------
// proxy / controller lifecycle
// ---------------------------------------------------------------------------
static BOOL advSetProxy(Unit* u, const char* addr, const char* user, const char* pass) {
    if (!u) return FALSE;
    if ((user && user[0]) || (pass && pass[0])) { logLine("[adv] proxy auth unsupported"); return FALSE; }
    AdvState* a = advGet(u);
    if (!a) return FALSE;
    if (!addr) addr = "";
    if (strEq(a->proxy, addr)) return TRUE;
    copyA(a->proxy, addr, sizeof(a->proxy));
    if (u->ready || u->creating || u->envReady || u->envCreating) wvRestartUnit(u);
    return TRUE;
}
static BOOL advClearProxy(Unit* u) {
    AdvState* a = advPeek(u);
    if (!a || !a->proxy[0]) return TRUE;
    a->proxy[0] = 0;
    if (u->ready || u->creating || u->envReady || u->envCreating) wvRestartUnit(u);
    return TRUE;
}
static BOOL advClearAll(Unit* u) {
    if (!u) return FALSE;
    AdvState* a = advPeek(u);
    if (!a) return TRUE;
    BOOL hadProxy = a->proxy[0] ? TRUE : FALSE;
    BOOL hadMod = advHasModRule(u);
    BOOL hadRepl = advHasReplaceRule(u);
    for (int i = 0; i < ADV_MAX_REPL; i++) if (a->repls[i].data) { GlobalFree(a->repls[i].data); a->repls[i].data = nullptr; }
    zeroBytes(a->mods, (unsigned)sizeof(a->mods));
    zeroBytes(a->repls, (unsigned)sizeof(a->repls));
    a->proxy[0] = 0;
    a->execEnabled = FALSE;
    advClearCtxs(a);
    if (u->ready) {
        if (hadMod) advSetFetch(u, FALSE);
        if (hadRepl) advSyncReplaceFilter(u);
    }
    if (hadProxy) wvRestartUnit(u);
    return TRUE;
}
static void advOnControllerReady(Unit* u) {
    if (u && u != nullptr) {
        u->devDomEnabled = FALSE;
        u->devDomRoot = 0;
        u->devDomSearchId[0] = 0;
        u->devDomSearchCount = 0;
    }
    AdvState* a = advPeek(u);
    if (!a || !u || !u->wv) return;
    a->fetchEnabled = FALSE;
    a->fetchSubscribed = FALSE;
    a->replaceFilterAdded = FALSE;
    advClearCtxs(a);
    if (advHasReplaceRule(u)) advSyncReplaceFilter(u);
    if (a->execEnabled) advSubscribeExec(u, TRUE);
    if (advHasModRule(u)) advSetFetch(u, TRUE);
    advEcoOnControllerReady(u);
}

// ---------------------------------------------------------------------------
// screenshot
// ---------------------------------------------------------------------------
static BOOL advScreenshotEx(Unit* u, const char* format, int quality, int x, int y, int w, int h, int zoomPct, BOOL fromSurface, BOOL beyond, const char* path, int timeoutMs) {
    if (timeoutMs <= 0) timeoutMs = 15000;
    if (!u || !u->ready || !u->wv || !path || !path[0]) return FALSE;
    if (!format || !format[0]) format = "png";
    if (quality < 0) quality = 0;
    if (quality > 100) quality = 100;
    if (zoomPct <= 0) zoomPct = 100;
    SB p; sbInit(&p);
    sbApp(&p, "{\"format\":"); advJsonQuoted(&p, format);
    if (!strEqI(format, "png")) { sbApp(&p, ",\"quality\":"); sbInt(&p, quality); }
    if (w > 0 && h > 0) {
        sbApp(&p, ",\"clip\":{\"x\":"); sbInt(&p, x);
        sbApp(&p, ",\"y\":"); sbInt(&p, y);
        sbApp(&p, ",\"width\":"); sbInt(&p, w);
        sbApp(&p, ",\"height\":"); sbInt(&p, h);
        char scale[32];
        wsprintfA(scale, "%d.%02d", zoomPct / 100, zoomPct % 100);
        sbApp(&p, ",\"scale\":"); sbApp(&p, scale);
        sbCh(&p, '}');
    }
    sbApp(&p, ",\"fromSurface\":"); sbApp(&p, fromSurface ? "true" : "false");
    sbApp(&p, ",\"captureBeyondViewport\":"); sbApp(&p, beyond ? "true" : "false");
    sbCh(&p, '}');
    BOOL ok = FALSE;
    char* res = advCdpCallDyn(u, "Page.captureScreenshot", p.p ? p.p : "{}", timeoutMs, &ok);
    sbFree(&p);
    if (!ok || !res) { if (res) GlobalFree(res); return FALSE; }
    BOOL saved = FALSE;
    WValue shotRoot; zeroBytes(&shotRoot, (unsigned)sizeof(shotRoot)); shotRoot.type = WV_NULL;
    const char* shotData = nullptr;
    if (wParseJsonText(res, &shotRoot) && shotRoot.type == WV_MAP && shotRoot.map) {
        WValue* dv = wvCdpGet(shotRoot.map, "data");
        if (dv && dv->type == WV_TEXT) shotData = dv->text;
    }
    if (shotData) {
        const char* s = shotData;
        int rawLen = cLenA(s);
        int binLen = 0;
        unsigned char* bin = advBase64DecodeRange(s, rawLen, &binLen);
        if (bin) {
            wchar_t* wp = utf8Dup(path);
            if (wp) {
                HANDLE hf = CreateFileW(wp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                GlobalFree(wp);
                if (hf != INVALID_HANDLE_VALUE) {
                    DWORD written = 0;
                    if (binLen > 0) WriteFile(hf, bin, (DWORD)binLen, &written, nullptr);
                    else written = 0;
                    CloseHandle(hf);
                    saved = (binLen == 0 || written == (DWORD)binLen);
                }
            }
            GlobalFree(bin);
        }
    }
    wvalFree(&shotRoot);
    GlobalFree(res);
    return saved;
}
static BOOL advScreenshot(Unit* u, const char* format, int quality, int x, int y, int w, int h, int zoomPct, BOOL fromSurface, BOOL beyond, const char* path) {
    return advScreenshotEx(u, format, quality, x, y, w, h, zoomPct, fromSurface, beyond, path, 15000);
}

#define ADV_LOG_MAX 2000
static void advLogClearState(AdvState* a) {
    if (!a) return;
    for (int i = 0; i < a->logCount; i++) { if (a->logs[i].name) GlobalFree(a->logs[i].name); if (a->logs[i].data) GlobalFree(a->logs[i].data); }
    if (a->logs) GlobalFree(a->logs);
    a->logs = nullptr; a->logCount = 0; a->logCap = 0;
}
static char* advLogDupCapped(const char* s, int cap) {
    if (!s) return dupCStrGlobal("");
    int n = cLenA(s); if (n > cap) n = cap;
    char* p = (char*)GlobalAlloc(GPTR, (SIZE_T)(n + 1));
    if (p) { if (n > 0) copyBytes(p, s, (unsigned)n); p[n] = 0; }
    return p;
}
static BOOL advSensitiveHeader(const char* k) {
    if (!k || !k[0]) return FALSE;
    return strEqI(k, "cookie") || strEqI(k, "set-cookie") || strEqI(k, "authorization") ||
           strEqI(k, "proxy-authorization") || strEqI(k, "x-api-key") || strEqI(k, "x-auth-token") ||
           strEqI(k, "x-csrf-token") || strEqI(k, "x-xsrf-token");
}
static void advRedactJsonValue(WValue* v) {
    if (!v) return;
    if (v->type == WV_MAP && v->map) {
        for (int i = 0; i < v->map->count; i++) {
            WKV* kv = &v->map->items[i];
            if (kv->key && advSensitiveHeader(kv->key)) wvalSetText(&kv->value, "[REDACTED]");
            else advRedactJsonValue(&kv->value);
        }
    } else if (v->type == WV_LIST && v->list) {
        for (int i = 0; i < v->list->count; i++) advRedactJsonValue(&v->list->items[i]);
    }
}
static void advDebugLogEvent(Unit* u, const char* name, const char* json) {
    AdvState* a = advPeek(u);
    if (!a || !a->logCapture || !name || !json) return;
    SB redacted; sbInit(&redacted);
    const char* data = json;
    static const char kRedactFallback[] = "{\"_redacted\":true,\"_reason\":\"unparsable network event\"}";
    if (a->logRedact && name[0] == 'N' && name[1] == 'e' && name[2] == 't') {
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (wParseJsonText(json, &root)) {
            advRedactJsonValue(&root);
            wwriteJsonValue(&redacted, &root);
            if (redacted.p) data = redacted.p;
            else data = kRedactFallback;
        } else {
            data = kRedactFallback;
        }
        wvalFree(&root);
    }
    if (a->logCount >= ADV_LOG_MAX) {
        AdvLogEntry* e = &a->logs[0];
        if (e->name) GlobalFree(e->name); if (e->data) GlobalFree(e->data);
        for (int i = 1; i < a->logCount; i++) a->logs[i - 1] = a->logs[i];
        a->logCount--;
    }
    if (a->logCount >= a->logCap) {
        int nc = a->logCap ? a->logCap * 2 : 64;
        if (nc > ADV_LOG_MAX) nc = ADV_LOG_MAX;
        AdvLogEntry* nl = (AdvLogEntry*)GlobalAlloc(GPTR, (SIZE_T)nc * sizeof(AdvLogEntry));
        if (!nl) { sbFree(&redacted); return; }
        if (a->logs) { copyBytes(nl, a->logs, (unsigned)(a->logCount * sizeof(AdvLogEntry))); GlobalFree(a->logs); }
        a->logs = nl; a->logCap = nc;
    }
    AdvLogEntry* e = &a->logs[a->logCount++];
    e->ts = (int)GetTickCount();
    e->name = advLogDupCapped(name, 127);
    e->data = advLogDupCapped(data, 4096);
    sbFree(&redacted);
}
