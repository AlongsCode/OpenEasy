// wv_taskq.inc - owner-thread explicit task queue (v4.10)
// Worker threads submit jobs; all COM/WebView2 work executes on the owner UI thread.
#define WV_TASK_MSG (WM_APP + 30)
#define WV_TASK_RETAIN_MS 300000u
#define WV_TASK_MAX_COMPLETED 1024
struct WvTask {
    int id;
    volatile LONG state;
    Unit* unit;
    LONG generation;
    char* op;
    char* args[4];
    char* result;
    char* errorText;
    HRESULT hr;
    volatile LONG cancelRequested;
    HANDLE evt;
    LONG refs;
    volatile LONG eventSent;
    DWORD doneTick;
};
static WvTask** g_taskList = nullptr;
static int g_taskCount = 0;
static int g_taskCap = 0;
static CRITICAL_SECTION g_taskCS;
static BOOL g_taskCSInit = FALSE;
static HWND g_taskHwnd = nullptr;
static int g_taskNextId = 1;
static volatile LONG g_taskDraining = 0;
static const wchar_t* kTaskWndClass = L"EasyMaxWebView2TaskWnd";

static char* wvTaskDup(const char* s) { return dupCStrGlobal(s ? s : ""); }
static void wvTaskSetStr(char** dst, const char* s) {
    if (*dst) { GlobalFree(*dst); *dst = nullptr; }
    if (s) *dst = dupCStrGlobal(s);
}
static int wvTaskAtoi(const char* s) {
    if (!s) return 0;
    int sign = 1, v = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { sign = -1; s++; } else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return sign * v;
}
static void wvTaskAddRef(WvTask* t) { if (t) InterlockedIncrement(&t->refs); }
static void wvTaskReleaseRef(WvTask* t) {
    if (!t) return;
    if (InterlockedDecrement(&t->refs) > 0) return;
    if (t->op) GlobalFree(t->op);
    for (int i = 0; i < 4; i++) if (t->args[i]) GlobalFree(t->args[i]);
    if (t->result) GlobalFree(t->result);
    if (t->errorText) GlobalFree(t->errorText);
    if (t->evt) CloseHandle(t->evt);
    GlobalFree(t);
}
static void wvTaskPruneLocked() {
    if (!g_taskCSInit) return;
    DWORD now = GetTickCount();
    for (int i = 0; i < g_taskCount; ) {
        WvTask* t = g_taskList[i];
        if (t && t->state >= 2 && InterlockedCompareExchange(&t->eventSent, 0, 0) &&
            (DWORD)(now - t->doneTick) > WV_TASK_RETAIN_MS) {
            g_taskList[i] = g_taskList[g_taskCount - 1];
            g_taskList[--g_taskCount] = nullptr;
            wvTaskReleaseRef(t);
        } else i++;
    }
    while (TRUE) {
        int completed = 0, oldest = -1;
        DWORD oldestTick = 0;
        for (int i = 0; i < g_taskCount; i++) {
            WvTask* t = g_taskList[i];
            if (!t || t->state < 2 || !InterlockedCompareExchange(&t->eventSent, 0, 0)) continue;
            completed++;
            if (oldest < 0 || (LONG)(t->doneTick - oldestTick) < 0) { oldest = i; oldestTick = t->doneTick; }
        }
        if (completed <= WV_TASK_MAX_COMPLETED || oldest < 0) break;
        WvTask* t = g_taskList[oldest];
        g_taskList[oldest] = g_taskList[g_taskCount - 1];
        g_taskList[--g_taskCount] = nullptr;
        wvTaskReleaseRef(t);
    }
}
static WvTask* wvTaskFindLocked(int id) {
    if (id <= 0 || !g_taskCSInit) return nullptr;
    for (int i = g_taskCount - 1; i >= 0; i--) if (g_taskList[i] && g_taskList[i]->id == id) return g_taskList[i];
    return nullptr;
}
static WvTask* wvTaskFind(int id) {
    if (id <= 0 || !g_taskCSInit) return nullptr;
    EnterCriticalSection(&g_taskCS);
    wvTaskPruneLocked();
    WvTask* t = wvTaskFindLocked(id);
    if (t) wvTaskAddRef(t);
    LeaveCriticalSection(&g_taskCS);
    return t;
}
static void wvTaskMarkDone(WvTask* t, LONG state, HRESULT hr, const char* result, const char* errText) {
    if (!t) return;
    char opCopy[64]; char errCopy[256]; opCopy[0] = errCopy[0] = 0;
    Unit* u = t->unit; LONG gen = t->generation;
    HRESULT fhr = SUCCEEDED(hr) ? hr : (hr == S_OK ? WV_ERR_FAILED : hr);
    EnterCriticalSection(&g_taskCS);
    if (result && result != t->result) wvTaskSetStr(&t->result, result);
    if (errText && errText != t->errorText) wvTaskSetStr(&t->errorText, errText);
    t->hr = fhr;
    copyA(opCopy, t->op ? t->op : "Task", (int)sizeof(opCopy));
    copyA(errCopy, t->errorText ? t->errorText : "task failed", (int)sizeof(errCopy));
    t->doneTick = GetTickCount();
    InterlockedExchange(&t->state, state);
    if (state == 3) {
        if (u && u->used && u->generation == gen) wvSetError(u, fhr, opCopy, errCopy);
        else wvSetError(nullptr, fhr, opCopy, errCopy);
    }
    LeaveCriticalSection(&g_taskCS);
    if (t->evt) SetEvent(t->evt);
}

// Execute one script on the owner thread and return its text result.
static BOOL wvTaskExecJSSyncTimeout(Unit* u, const char* script, char* out, int outCap, HRESULT* outHr, int timeoutMs) {
    if (out && outCap > 0) out[0] = 0;
    if (outHr) *outHr = S_OK;
    if (!u || !u->ready || !u->wv) { if (outHr) *outHr = WV_ERR_NOT_READY; return FALSE; }
    if (timeoutMs <= 0) timeoutMs = 15000;
    Task* wt = startExecuteScript(u, script ? script : "", FALSE, FALSE);
    if (!wt) { if (outHr) *outHr = WV_ERR_FAILED; return FALSE; }
    BOOL done = pumpWait(wt, timeoutMs);
    BOOL ok = done && wt->success;
    if (out && outCap > 0 && wt->result) copyA(out, wt->result, outCap);
    if (!done) { if (outHr) *outHr = WV_ERR_TIMEOUT; }
    else if (!ok) { if (outHr) *outHr = WV_ERR_FAILED; }
    taskFree(wt);
    return ok;
}
static BOOL wvTaskExecJSSync(Unit* u, const char* script, char* out, int outCap, HRESULT* outHr) {
    return wvTaskExecJSSyncTimeout(u, script, out, outCap, outHr, 15000);
}
static BOOL wvTaskExists(Unit* u, const char* sel, int idx) {
    FrameObj* f = getFrame(wvMainFrameHandle(u));
    if (!f) return FALSE;
    SB sb; sbInit(&sb);
    ffSelStart(&sb, sel, idx);
    sbApp(&sb, "return e?'true':'false';");
    ffSelTail(&sb, "");
    char b[32]; b[0] = 0;
    frameExecScriptSync(f, sb.p ? sb.p : "", 5000, b, sizeof(b));
    sbFree(&sb);
    return strEq(b, "true");
}
static void wvTaskHdrResult(WvTask* t, const char* s, HRESULT hr) {
    if (!t) return;
    wvTaskSetStr(&t->result, s ? s : "");
    t->hr = hr;
}
static void wvTaskHdrBool(WvTask* t, BOOL ok, HRESULT hr) {
    wvTaskHdrResult(t, ok ? "1" : "0", SUCCEEDED(hr) ? hr : WV_ERR_FAILED);
}
static BOOL wvTaskPrintPdf(Unit* u, const char* path) {
    if (!u || !u->ready || !u->wv || !path || !path[0]) return FALSE;
    ComRef<ICoreWebView2_7> w7;
    if (FAILED(u->wv->QueryInterface(__uuidof(ICoreWebView2_7), (void**)w7.addr())) || !w7) return FALSE;
    wchar_t* wp = utf8Dup(path);
    if (!wp) return FALSE;
    WvCallContext* c = wvCtxCreate();
    if (!c) { GlobalFree(wp); return FALSE; }
    wvCtxAddRef(c);
    PrintPdfH* h = wvHeapHandler<PrintPdfH>(c);
    HRESULT hr = h ? w7->PrintToPdf(wp, nullptr, h) : E_OUTOFMEMORY;
    if (h) h->Release();
    GlobalFree(wp);
    if (FAILED(hr)) { wvCtxRelease(c); wvCtxRelease(c); return FALSE; }
    BOOL done = wvCtxWait(c, 15000);
    BOOL ok = done && c->ok && c->success;
    wvCtxRelease(c);
    return ok;
}

static int wvTaskWriteFile(const char* path, const char* data, int len) {
    if (!path || !path[0] || !data) return 0;
    wchar_t* wp = utf8Dup(path); if (!wp) return 0;
    int written = 0;
    HANDLE hf = CreateFileW(wp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf != INVALID_HANDLE_VALUE) {
        DWORD wr = 0;
        if (len > 0 && WriteFile(hf, data, (DWORD)len, &wr, nullptr)) written = (int)wr;
        CloseHandle(hf);
    }
    GlobalFree(wp);
    return written;
}
static DWORD wvTaskFileSize(const char* path) {
    if (!path || !path[0]) return 0;
    wchar_t* wp = utf8Dup(path); if (!wp) return 0;
    DWORD size = 0;
    HANDLE hf = CreateFileW(wp, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf != INVALID_HANDLE_VALUE) { size = GetFileSize(hf, nullptr); CloseHandle(hf); }
    GlobalFree(wp);
    return size == INVALID_FILE_SIZE ? 0 : size;
}
static void wvTaskDeleteFile(const char* path) {
    if (!path || !path[0]) return;
    wchar_t* wp = utf8Dup(path);
    if (wp) { DeleteFileW(wp); GlobalFree(wp); }
}
static int wvTaskWriteLogs(const char* path, Unit* u, int maxBytes) {
    if (!path || maxBytes < 2) return 0;
    AdvState* a = advPeek(u);
    SB out; sbInit(&out); sbCh(&out, '[');
    if (a) {
        BOOL first = TRUE;
        for (int i = 0; i < a->logCount; i++) {
            AdvLogEntry* e = &a->logs[i];
            if (out.len + 3 > maxBytes) break;
            SB tmp; sbInit(&tmp);
            sbApp(&tmp, "{\"ts\":"); sbInt(&tmp, e->ts);
            sbApp(&tmp, ",\"name\":\""); sbJsonEsc(&tmp, e->name ? e->name : "");
            sbApp(&tmp, "\",\"data\":\""); sbJsonEsc(&tmp, e->data ? e->data : ""); sbApp(&tmp, "\"}");
            int sep = first ? 0 : 1;
            if (out.len + sep + tmp.len + 2 > maxBytes) { sbFree(&tmp); break; }
            if (!first) sbCh(&out, ',');
            first = FALSE;
            if (tmp.p) sbAppN(&out, tmp.p, tmp.len);
            sbFree(&tmp);
        }
    }
    sbCh(&out, ']');
    int written = out.p ? wvTaskWriteFile(path, out.p, out.len) : 0;
    sbFree(&out);
    return written;
}
static void wvTaskSnapshotOnFail(WvTask* t) {
    if (!t) return;
    Unit* u = t->unit;
    if (!u || !u->used || !u->ready || !u->snapshotDir[0]) return;
    int flags = u->snapshotFlags < 0 ? 7 : u->snapshotFlags;
    int maxBytes = u->snapshotMaxBytes > 0 ? u->snapshotMaxBytes : (512 * 1024);
    int id = t->id; const char* op = t->op; HRESULT hr = t->hr; const char* err = t->errorText ? t->errorText : "";
    wchar_t* wdir = utf8Dup(u->snapshotDir);
    if (wdir) { createDirRecursive(wdir); GlobalFree(wdir); }
    char* paths = (char*)GlobalAlloc(GPTR, 5120);
    if (!paths) return;
    char* base = paths;
    char* png = paths + 1024;
    char* html = paths + 2048;
    char* logs = paths + 3072;
    char* infoPath = paths + 4096;
    wsprintfA(base, "%s\\task_fail_%d", u->snapshotDir, id);
    wsprintfA(png, "%s.png", base); wsprintfA(html, "%s.html", base);
    wsprintfA(logs, "%s_logs.json", base); wsprintfA(infoPath, "%s_info.json", base);
    BOOL hasPng = FALSE, hasHtml = FALSE, hasLogs = FALSE;
    const int budgetMs = 3000;
    DWORD start = GetTickCount();
    int remaining = maxBytes;
    DWORD elapsed = (DWORD)(GetTickCount() - start);
    if ((flags & 1) && remaining > 0 && elapsed < (DWORD)budgetMs) {
        int timeoutMs = budgetMs - (int)elapsed;
        if (timeoutMs < 200) timeoutMs = 200;
        if (advScreenshotEx(u, "png", 100, 0, 0, 0, 0, 100, TRUE, TRUE, png, timeoutMs)) {
            DWORD sz = wvTaskFileSize(png);
            if (sz > 0 && sz <= (DWORD)remaining) { remaining -= (int)sz; hasPng = TRUE; }
            else wvTaskDeleteFile(png);
        }
    }
    elapsed = (DWORD)(GetTickCount() - start);
    if ((flags & 2) && remaining >= 256 && elapsed < (DWORD)budgetMs) {
        int timeoutMs = budgetMs - (int)elapsed;
        if (timeoutMs < 200) timeoutMs = 200;
        int cap = remaining < 131072 ? remaining : 131072;
        if (cap > 256) {
            char* htmlBuf = (char*)GlobalAlloc(GPTR, (SIZE_T)cap);
            if (htmlBuf) {
                htmlBuf[0] = 0;
                HRESULT jhr = S_OK;
                wvTaskExecJSSyncTimeout(u, "document.documentElement.outerHTML", htmlBuf, cap, &jhr, timeoutMs);
                int n = cLenA(htmlBuf);
                if (n > remaining) n = remaining;
                if (n > 0) {
                    int wr = wvTaskWriteFile(html, htmlBuf, n);
                    if (wr > 0) { hasHtml = TRUE; remaining -= wr; }
                }
                GlobalFree(htmlBuf);
            }
        }
    }
    elapsed = (DWORD)(GetTickCount() - start);
    if ((flags & 4) && remaining >= 16 && elapsed < (DWORD)budgetMs) {
        int wr = wvTaskWriteLogs(logs, u, remaining);
        if (wr > 0) { hasLogs = TRUE; remaining -= wr; }
    }
    SB inf; sbInit(&inf);
    sbApp(&inf, "{\"taskId\":"); sbInt(&inf, id);
    sbApp(&inf, ",\"op\":\""); sbJsonEsc(&inf, op ? op : "");
    sbApp(&inf, "\",\"hr\":"); sbInt(&inf, (int)hr);
    sbApp(&inf, ",\"error\":\""); sbJsonEsc(&inf, err);
    sbApp(&inf, "\",\"screenshot\":\""); sbJsonEsc(&inf, hasPng ? png : "");
    sbApp(&inf, "\",\"html\":\""); sbJsonEsc(&inf, hasHtml ? html : "");
    sbApp(&inf, "\",\"logs\":\""); sbJsonEsc(&inf, hasLogs ? logs : "");
    sbApp(&inf, "\"}");
    if (inf.p) { wvTaskWriteFile(infoPath, inf.p, inf.len); copyA(u->snapshotLast, inf.p, sizeof(u->snapshotLast)); }
    sbFree(&inf);
    GlobalFree(paths);
}
static void wvTaskFireStatus(WvTask* t) {
    if (!t) return;
    Unit* u = t->unit;
    if (!u || !u->used || u->generation != t->generation) return;
    const char* res = "";
    if (t->state == 2) res = t->result ? t->result : "";
    else if (t->errorText) res = t->errorText;
    const char* texts[4] = { nullptr, nullptr, nullptr, res };
    long long nums[4] = { 0, (long long)t->id, (long long)t->state, 0 };
    int kinds[4] = { 3, 1, 1, 0 };
    uintptr_t objs[4] = { (uintptr_t)u, 0, 0, 0 };
    fireEventHookEx(u, EV_TASK_DONE, 4, texts, nums, kinds, objs, nullptr, nullptr);
}
static BOOL wvTaskRunOp(WvTask* t) {
    Unit* u = t->unit;
    const char* op = t->op ? t->op : "";
    const char* a1 = t->args[0] ? t->args[0] : "";
    const char* a2 = t->args[1] ? t->args[1] : "";
    const char* a3 = t->args[2] ? t->args[2] : "";
    const char* a4 = t->args[3] ? t->args[3] : "";
    if (!u || !u->used || u->generation != t->generation) { wvTaskHdrResult(t, "", WV_ERR_CANCELLED); return FALSE; }
    if (!u->ready || !u->wv) { wvTaskHdrResult(t, "", WV_ERR_NOT_READY); return FALSE; }

    if (lstrcmpiA(op, "ping") == 0) { wvTaskHdrResult(t, "pong", S_OK); return TRUE; }
    if (lstrcmpiA(op, "navigate") == 0) {
        BOOL ok = wvNavigate(u, a1);
        wvTaskHdrBool(t, ok, ok ? S_OK : WV_ERR_FAILED);
        return ok;
    }
    if (lstrcmpiA(op, "exec") == 0) {
        char* out = (char*)GlobalAlloc(GPTR, 32768);
        if (!out) { wvTaskHdrResult(t, "", WV_ERR_FAILED); return FALSE; }
        HRESULT hr = S_OK;
        BOOL ok = wvTaskExecJSSync(u, a1, out, 32768, &hr);
        wvTaskHdrResult(t, ok ? out : "", ok ? S_OK : (FAILED(hr) ? hr : WV_ERR_FAILED));
        GlobalFree(out);
        return ok;
    }
    if (lstrcmpiA(op, "getURL") == 0 || lstrcmpiA(op, "getTitle") == 0 || lstrcmpiA(op, "getHTML") == 0) {
        const char* js = lstrcmpiA(op, "getURL") == 0 ? "location.href" : (lstrcmpiA(op, "getTitle") == 0 ? "document.title" : "document.documentElement.outerHTML");
        int cap = lstrcmpiA(op, "getHTML") == 0 ? 262144 : 4096;
        char* out = (char*)GlobalAlloc(GPTR, (SIZE_T)cap);
        if (!out) { wvTaskHdrResult(t, "", WV_ERR_FAILED); return FALSE; }
        HRESULT hr = S_OK;
        BOOL ok = wvTaskExecJSSync(u, js, out, cap, &hr);
        wvTaskHdrResult(t, ok ? out : "", ok ? S_OK : (FAILED(hr) ? hr : WV_ERR_FAILED));
        GlobalFree(out);
        return ok;
    }
    if (lstrcmpiA(op, "click") == 0) {
        FrameObj* f = getFrame(wvMainFrameHandle(u));
        if (!f) { wvTaskHdrResult(t, "", WV_ERR_FAILED); return FALSE; }
        int idx = wvTaskAtoi(a2);
        SB sb; sbInit(&sb);
        ffSelStart(&sb, a1, idx);
        sbApp(&sb, "if(!e)return 'false';e.scrollIntoView({block:'center'});e.click();return 'true';");
        ffSelTail(&sb, "");
        char b[32]; b[0] = 0;
        BOOL ok = frameExecScriptSync(f, sb.p ? sb.p : "", 8000, b, sizeof(b));
        BOOL clicked = ok && strEq(b, "true");
        sbFree(&sb);
        wvTaskHdrBool(t, clicked, clicked ? S_OK : (ok ? WV_ERR_FAILED : WV_ERR_FAILED));
        return clicked;
    }
    if (lstrcmpiA(op, "input") == 0) {
        FrameObj* f = getFrame(wvMainFrameHandle(u));
        if (!f) { wvTaskHdrResult(t, "", WV_ERR_FAILED); return FALSE; }
        int idx = wvTaskAtoi(a2);
        SB sb; sbInit(&sb);
        ffSelStart(&sb, a1, idx);
        sbApp(&sb, "if(!e)return 'false';e.focus();e.value=");
        autoJsQuote(&sb, a3);
        sbApp(&sb, ";e.dispatchEvent(new Event('input',{bubbles:true}));e.dispatchEvent(new Event('change',{bubbles:true}));return 'true';");
        ffSelTail(&sb, "");
        char b[32]; b[0] = 0;
        BOOL ok = frameExecScriptSync(f, sb.p ? sb.p : "", 8000, b, sizeof(b));
        BOOL doneOk = ok && strEq(b, "true");
        sbFree(&sb);
        wvTaskHdrBool(t, doneOk, doneOk ? S_OK : WV_ERR_FAILED);
        return doneOk;
    }
    if (lstrcmpiA(op, "getText") == 0 || lstrcmpiA(op, "getAttr") == 0) {
        FrameObj* f = getFrame(wvMainFrameHandle(u));
        if (!f) { wvTaskHdrResult(t, "", WV_ERR_FAILED); return FALSE; }
        int idx = wvTaskAtoi(a2);
        char* out = (char*)GlobalAlloc(GPTR, 65536);
        if (!out) { wvTaskHdrResult(t, "", WV_ERR_FAILED); return FALSE; }
        out[0] = 0;
        BOOL ok = FALSE;
        if (lstrcmpiA(op, "getText") == 0) {
            ok = ffGetStr(f, a1, idx, "e.innerText", out, 65536);
        } else {
            SB expr; sbInit(&expr); sbApp(&expr, "e.getAttribute("); autoJsQuote(&expr, a3); sbApp(&expr, ")");
            ok = ffGetStr(f, a1, idx, expr.p ? expr.p : "''", out, 65536);
            sbFree(&expr);
        }
        wvTaskHdrResult(t, ok ? out : "", ok ? S_OK : WV_ERR_FAILED);
        GlobalFree(out);
        return ok;
    }
    if (lstrcmpiA(op, "exists") == 0) {
        BOOL ok = wvTaskExists(u, a1, wvTaskAtoi(a2));
        wvTaskHdrBool(t, ok, S_OK);
        return TRUE;
    }
    if (lstrcmpiA(op, "wait") == 0) {
        int timeout = wvTaskAtoi(a2); if (timeout <= 0) timeout = 10000; if (timeout > 120000) timeout = 120000;
        DWORD start = GetTickCount();
        BOOL found = FALSE;
        while (TRUE) {
            found = wvTaskExists(u, a1, 0);
            if (found) break;
            DWORD elapsed = (DWORD)(GetTickCount() - start);
            if (elapsed >= (DWORD)timeout) break;
            DWORD slice = (DWORD)timeout - elapsed;
            if (slice > 20) slice = 20;
            DWORD r = wvWaitPump(nullptr, slice);
            if (r == WAIT_FAILED) break;
        }
        wvTaskHdrBool(t, found, found ? S_OK : WV_ERR_TIMEOUT);
        return found;
    }
    if (lstrcmpiA(op, "cdp") == 0) {
        Task* wt = startCdpTask(u, a1, a2 && a2[0] ? a2 : "{}", FALSE, FALSE);
        if (!wt) { wvTaskHdrResult(t, "", WV_ERR_FAILED); return FALSE; }
        BOOL done = pumpWait(wt, 15000);
        if (done && wt->success) wvTaskHdrResult(t, wt->result ? wt->result : "", S_OK);
        else wvTaskHdrResult(t, "", !done ? WV_ERR_TIMEOUT : WV_ERR_FAILED);
        taskFree(wt);
        return done;
    }
    if (lstrcmpiA(op, "cookieGet") == 0) {
        char* out = (char*)GlobalAlloc(GPTR, 32768);
        if (!out) { wvTaskHdrResult(t, "", WV_ERR_FAILED); return FALSE; }
        BOOL ok = cookieGetJsonSync(u, a1, out, 32768);
        wvTaskHdrResult(t, ok ? out : "[]", ok ? S_OK : WV_ERR_FAILED);
        GlobalFree(out);
        return ok;
    }
    if (lstrcmpiA(op, "screenshot") == 0) {
        if (!a1[0]) { wvTaskHdrResult(t, "", WV_ERR_INVALID_ARG); return FALSE; }
        BOOL ok = advScreenshot(u, "png", 100, 0, 0, 0, 0, 100, TRUE, TRUE, a1);
        wvTaskHdrBool(t, ok, ok ? S_OK : WV_ERR_FAILED);
        return ok;
    }
    if (lstrcmpiA(op, "pdf") == 0) {
        if (!a1[0]) { wvTaskHdrResult(t, "", WV_ERR_INVALID_ARG); return FALSE; }
        BOOL ok = wvTaskPrintPdf(u, a1);
        wvTaskHdrBool(t, ok, ok ? S_OK : WV_ERR_FAILED);
        return ok;
    }
    wvTaskHdrResult(t, "", WV_ERR_INVALID_ARG);
    return FALSE;
}

static void wvTaskDrain() {
    if (!g_taskHwnd || !g_taskCSInit) return;
    if (InterlockedCompareExchange(&g_taskDraining, 1, 0) != 0) return;
    while (TRUE) {
        WvTask* t = nullptr;
        EnterCriticalSection(&g_taskCS);
        for (int i = 0; i < g_taskCount; i++) {
            WvTask* c = g_taskList[i];
            if (c && c->state == 0) { InterlockedExchange(&c->state, 1); wvTaskAddRef(c); t = c; break; }
        }
        LeaveCriticalSection(&g_taskCS);
        if (!t) break;
        if (InterlockedCompareExchange(&t->cancelRequested, 0, 0)) {
            wvTaskMarkDone(t, 4, WV_ERR_CANCELLED, "", "task cancelled");
        } else {
            BOOL ok = wvTaskRunOp(t);
            if (InterlockedCompareExchange(&t->cancelRequested, 0, 0)) {
                wvTaskMarkDone(t, 4, WV_ERR_CANCELLED, "", "task cancelled");
            } else if (ok) {
                wvTaskMarkDone(t, 2, S_OK, nullptr, nullptr);
            } else {
                HRESULT hr = t->hr;
                wvTaskMarkDone(t, 3, FAILED(hr) ? hr : WV_ERR_FAILED, nullptr, t->errorText ? t->errorText : "task failed");
                wvTaskSnapshotOnFail(t);
            }
        }
        wvTaskReleaseRef(t);
    }
    while (TRUE) {
        WvTask* ev = nullptr;
        EnterCriticalSection(&g_taskCS);
        for (int i = 0; i < g_taskCount; i++) {
            WvTask* c = g_taskList[i];
            if (c && c->state >= 2 && !c->eventSent) {
                InterlockedExchange(&c->eventSent, 1);
                wvTaskAddRef(c);
                ev = c;
                break;
            }
        }
        LeaveCriticalSection(&g_taskCS);
        if (!ev) break;
        wvTaskFireStatus(ev);
        wvTaskReleaseRef(ev);
    }
    EnterCriticalSection(&g_taskCS);
    wvTaskPruneLocked();
    LeaveCriticalSection(&g_taskCS);
    InterlockedExchange(&g_taskDraining, 0);
}
static LRESULT CALLBACK wvTaskWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    (void)hwnd; (void)wp; (void)lp;
    if (msg == WV_TASK_MSG) { wvTaskDrain(); return 0; }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
static void wvTaskInitOwner() {
    if (g_taskHwnd) return;
    if (!g_taskCSInit) { InitializeCriticalSection(&g_taskCS); g_taskCSInit = TRUE; }
    WNDCLASSW wc; zeroBytes(&wc, (unsigned)sizeof(wc));
    wc.lpfnWndProc = wvTaskWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kTaskWndClass;
    RegisterClassW(&wc);
    g_taskHwnd = CreateWindowExW(0, kTaskWndClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
}
static void wvTaskShutdown() {
    if (g_taskHwnd) { DestroyWindow(g_taskHwnd); g_taskHwnd = nullptr; }
    if (g_taskCSInit) {
        EnterCriticalSection(&g_taskCS);
        for (int i = 0; i < g_taskCount; i++) {
            WvTask* t = g_taskList[i];
            if (t && (t->state == 0 || t->state == 1)) {
                InterlockedExchange(&t->cancelRequested, 1);
                t->doneTick = GetTickCount();
                InterlockedExchange(&t->state, 4);
                if (t->evt) SetEvent(t->evt);
            }
        }
        LeaveCriticalSection(&g_taskCS);
    }
    // g_taskCS intentionally remains initialized; process shutdown follows.
}
static BOOL wvTaskAddToRegistry(WvTask* t) {
    if (!g_taskCSInit) return FALSE;
    EnterCriticalSection(&g_taskCS);
    if (g_taskCount >= g_taskCap) {
        int nc = g_taskCap ? g_taskCap * 2 : 64;
        WvTask** nl = (WvTask**)GlobalAlloc(GPTR, (SIZE_T)nc * sizeof(WvTask*));
        if (!nl) { LeaveCriticalSection(&g_taskCS); return FALSE; }
        if (g_taskList) { copyBytes(nl, g_taskList, (unsigned)(g_taskCount * sizeof(WvTask*))); GlobalFree(g_taskList); }
        g_taskList = nl; g_taskCap = nc;
    }
    g_taskList[g_taskCount++] = t;
    LeaveCriticalSection(&g_taskCS);
    return TRUE;
}
static int wvTaskSubmit(Unit* u, const char* op, const char* a1, const char* a2, const char* a3, const char* a4) {
    if (!u || !u->used || !g_taskHwnd || !g_taskCSInit || !op || !op[0]) {
        wvSetError(u, WV_ERR_NOT_READY, "TaskSubmit", "task queue not initialized or browser invalid");
        return 0;
    }
    WvTask* t = (WvTask*)GlobalAlloc(GPTR, (SIZE_T)sizeof(WvTask));
    if (!t) { wvSetError(u, WV_ERR_FAILED, "TaskSubmit", "out of memory"); return 0; }
    t->unit = u; t->generation = u->generation; t->refs = 1; t->state = 0;
    t->op = wvTaskDup(op); t->args[0] = wvTaskDup(a1); t->args[1] = wvTaskDup(a2); t->args[2] = wvTaskDup(a3); t->args[3] = wvTaskDup(a4);
    t->evt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!t->op || !t->args[0] || !t->args[2] || !t->evt) { wvTaskReleaseRef(t); wvSetError(u, WV_ERR_FAILED, "TaskSubmit", "out of memory"); return 0; }
    EnterCriticalSection(&g_taskCS);
    wvTaskPruneLocked();
    int active = 0;
    for (int i = 0; i < g_taskCount; i++) if (g_taskList[i] && g_taskList[i]->state < 2) active++;
    if (active >= 2048) {
        LeaveCriticalSection(&g_taskCS);
        wvTaskReleaseRef(t);
        wvSetError(u, WV_ERR_BUSY, "TaskSubmit", "task queue is full (2048 active)");
        return 0;
    }
    t->id = g_taskNextId++;
    LeaveCriticalSection(&g_taskCS);
    if (!wvTaskAddToRegistry(t)) { wvTaskReleaseRef(t); wvSetError(u, WV_ERR_FAILED, "TaskSubmit", "registry add failed"); return 0; }
    if (!PostMessageW(g_taskHwnd, WV_TASK_MSG, 0, 0)) {
        wvSetError(u, WV_ERR_FAILED, "TaskSubmit", "PostMessage failed");
        // leave record; caller sees state pending; cancel/release can clean
        return t->id;
    }
    return t->id;
}
static BOOL wvTaskWait(int id, int timeoutMs) {
    WvTask* t = wvTaskFind(id);
    if (!t) { wvSetError(nullptr, WV_ERR_INVALID_ARG, "TaskWait", "task not found"); return FALSE; }
    BOOL done = FALSE;
    if (wvIsOwnerThread()) {
        if (g_ownerPumpDepth > 16) { wvTaskReleaseRef(t); wvSetError(nullptr, WV_ERR_BUSY, "TaskWait", "nested wait limit"); return FALSE; }
        g_ownerPumpDepth++;
        DWORD start = GetTickCount();
        while (TRUE) {
            LONG st = InterlockedCompareExchange(&t->state, 0, 0);
            if (st >= 2) { done = TRUE; break; }
            DWORD elapsed = (DWORD)(GetTickCount() - start);
            if (elapsed >= (DWORD)timeoutMs) break;
            DWORD r = wvWaitPump(t->evt, (DWORD)timeoutMs - elapsed);
            if (r == WAIT_TIMEOUT || r == WAIT_FAILED) break;
            if (r == WAIT_OBJECT_0) {
                done = InterlockedCompareExchange(&t->state, 0, 0) >= 2;
                break;
            }
        }
        g_ownerPumpDepth--;
    } else {
        if (t->evt) {
            DWORD r = WaitForSingleObject(t->evt, timeoutMs < 0 ? INFINITE : (DWORD)timeoutMs);
            done = (r == WAIT_OBJECT_0);
        }
    }
    if (!done) {
        Unit* tu = t->unit;
        if (tu && tu->used && tu->generation == t->generation) wvSetError(tu, WV_ERR_TIMEOUT, "TaskWait", "wait task timeout");
        else wvSetError(nullptr, WV_ERR_TIMEOUT, "TaskWait", "wait task timeout");
    }
    wvTaskReleaseRef(t);
    return done;
}
static void wvTaskSetResult(int id, mdata_inf* ret) {
    WvTask* t = wvTaskFind(id);
    if (!t) { setRetText(ret, ""); return; }
    char* s = nullptr;
    EnterCriticalSection(&g_taskCS);
    if (t->result) s = dupCStrGlobal(t->result);
    LeaveCriticalSection(&g_taskCS);
    setRetText(ret, s ? s : "");
    if (s) GlobalFree(s);
    wvTaskReleaseRef(t);
}
static int wvTaskGetStatus(int id) {
    WvTask* t = wvTaskFind(id);
    if (!t) return -1;
    int st = (int)InterlockedCompareExchange(&t->state, 0, 0);
    wvTaskReleaseRef(t);
    return st;
}
static BOOL wvTaskCancel(int id) {
    WvTask* t = wvTaskFind(id);
    if (!t) return FALSE;
    BOOL ok = FALSE, fireNow = FALSE;
    EnterCriticalSection(&g_taskCS);
    LONG st = InterlockedCompareExchange(&t->state, 0, 0);
    if (st == 0) {
        t->doneTick = GetTickCount();
        InterlockedExchange(&t->state, 4);
        t->hr = WV_ERR_CANCELLED;
        wvTaskSetStr(&t->errorText, "task cancelled");
        if (t->evt) SetEvent(t->evt);
        if (wvIsOwnerThread()) { InterlockedExchange(&t->eventSent, 1); fireNow = TRUE; }
        else if (g_taskHwnd) PostMessageW(g_taskHwnd, WV_TASK_MSG, 0, 0);
        ok = TRUE;
    } else if (st == 1) {
        InterlockedExchange(&t->cancelRequested, 1);
        ok = TRUE;
    }
    LeaveCriticalSection(&g_taskCS);
    if (fireNow) wvTaskFireStatus(t);
    wvTaskReleaseRef(t);
    return ok;
}
static BOOL wvTaskRelease(int id) {
    if (!g_taskCSInit) return FALSE;
    WvTask* drop = nullptr;
    EnterCriticalSection(&g_taskCS);
    WvTask* t = wvTaskFindLocked(id);
    if (!t) { LeaveCriticalSection(&g_taskCS); return FALSE; }
    LONG st = InterlockedCompareExchange(&t->state, 0, 0);
    if (st < 2) { LeaveCriticalSection(&g_taskCS); return FALSE; }
    for (int i = 0; i < g_taskCount; i++) {
        if (g_taskList[i] == t) {
            g_taskList[i] = g_taskList[g_taskCount - 1];
            g_taskCount--;
            g_taskList[g_taskCount] = nullptr;
            drop = t;
            break;
        }
    }
    LeaveCriticalSection(&g_taskCS);
    if (drop) wvTaskReleaseRef(drop); // registry ref
    return drop != nullptr;
}

static void wvCancelUnitTasks(Unit* u) {
    if (!u || !g_taskCSInit) return;
    EnterCriticalSection(&g_taskCS);
    for (int i = 0; i < g_taskCount; i++) {
        WvTask* t = g_taskList[i];
        if (!t || t->unit != u) continue;
        LONG st = InterlockedCompareExchange(&t->state, 0, 0);
        if (st < 2) {
            InterlockedExchange(&t->cancelRequested, 1);
            if (st == 0) {
                t->doneTick = GetTickCount();
                InterlockedExchange(&t->state, 4);
                t->hr = WV_ERR_CANCELLED;
                wvTaskSetStr(&t->errorText, "browser closed");
                if (t->evt) SetEvent(t->evt);
            }
        }
    }
    LeaveCriticalSection(&g_taskCS);
}

static int wvTaskQueueLength(Unit* u) {
    if (!g_taskCSInit) return 0;
    int n = 0;
    EnterCriticalSection(&g_taskCS);
    wvTaskPruneLocked();
    for (int i = 0; i < g_taskCount; i++) {
        WvTask* t = g_taskList[i];
        if (!t || t->state >= 2) continue;
        if (u && t->unit != u) continue;
        n++;
    }
    LeaveCriticalSection(&g_taskCS);
    return n;
}

static void wvTaskExportTrace(mdata_inf* ret, BOOL includeActive) {
    if (!g_taskCSInit) { setRetText(ret, "[]"); return; }
    SB out; sbInit(&out); sbCh(&out, '[');
    int first = 1;
    EnterCriticalSection(&g_taskCS);
    wvTaskPruneLocked();
    for (int i = 0; i < g_taskCount; i++) {
        WvTask* t = g_taskList[i];
        if (!t) continue;
        LONG st = InterlockedCompareExchange(&t->state, 0, 0);
        if (!includeActive && st < 2) continue;
        if (!first) sbCh(&out, ','); first = 0;
        sbApp(&out, "{\"id\":"); sbInt(&out, t->id);
        sbApp(&out, ",\"op\":"); sbCh(&out, '"'); sbJsonEsc(&out, t->op ? t->op : ""); sbCh(&out, '"');
        sbApp(&out, ",\"state\":"); sbInt(&out, (int)st);
        sbApp(&out, ",\"args\":[");
        for (int k = 0; k < 4; k++) {
            if (k) sbCh(&out, ',');
            sbCh(&out, '"'); sbJsonEsc(&out, t->args[k] ? t->args[k] : ""); sbCh(&out, '"');
        }
        sbApp(&out, "],\"result\":"); sbCh(&out, '"'); sbJsonEsc(&out, t->result ? t->result : ""); sbCh(&out, '"');
        sbApp(&out, ",\"error\":"); sbCh(&out, '"'); sbJsonEsc(&out, t->errorText ? t->errorText : ""); sbCh(&out, '"'); sbCh(&out, '}');
    }
    LeaveCriticalSection(&g_taskCS);
    sbCh(&out, ']');
    setRetText(ret, out.p ? out.p : "[]");
    sbFree(&out);
}
