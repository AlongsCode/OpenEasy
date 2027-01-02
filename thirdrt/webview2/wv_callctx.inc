// wv_callctx.inc - per-call synchronous completion context (v4.10)
// Replaces global single-instance wait structs; handler holds a ref, caller holds a ref.
struct WvCallContext {
    LONG refs;
    volatile LONG done;
    HRESULT hr;
    BOOL ok;
    BOOL success;
    int intVal;
    char* text;
    char* text2;
    void* obj;       // COM object owned by context (Release on free)
    HANDLE evt;
};

static void wvCtxFree(WvCallContext* c) {
    if (!c) return;
    if (c->text) GlobalFree(c->text);
    if (c->text2) GlobalFree(c->text2);
    if (c->obj) { ((IUnknown*)c->obj)->Release(); c->obj = nullptr; }
    if (c->evt) CloseHandle(c->evt);
    GlobalFree(c);
}
static WvCallContext* wvCtxCreate() {
    WvCallContext* c = (WvCallContext*)GlobalAlloc(GPTR, (SIZE_T)sizeof(WvCallContext));
    if (!c) return nullptr;
    c->refs = 1; c->done = 0; c->hr = S_OK;
    c->evt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return c;
}
static void wvCtxAddRef(WvCallContext* c) { if (c) InterlockedIncrement(&c->refs); }
static void wvCtxRelease(WvCallContext* c) {
    if (!c) return;
    if (InterlockedDecrement(&c->refs) <= 0) wvCtxFree(c);
}
static void wvCtxComplete(WvCallContext* c) {
    if (!c) return;
    InterlockedExchange(&c->done, 1);
    if (c->evt) SetEvent(c->evt);
}
static void wvCtxSetText(WvCallContext* c, const char* s) {
    if (!c) return;
    if (c->text) { GlobalFree(c->text); c->text = nullptr; }
    c->text = dupCStrGlobal(s ? s : "");
}
static void wvCtxSetText2(WvCallContext* c, const char* s) {
    if (!c) return;
    if (c->text2) { GlobalFree(c->text2); c->text2 = nullptr; }
    c->text2 = dupCStrGlobal(s ? s : "");
}
static void wvCtxTakeCom(WvCallContext* c, void* p) {
    if (!c) { if (p) ((IUnknown*)p)->Release(); return; }
    if (c->obj) { ((IUnknown*)c->obj)->Release(); c->obj = nullptr; }
    c->obj = p;
}

static int g_ownerPumpDepth = 0;
static BOOL wvCtxWait(WvCallContext* c, int timeoutMs) {
    if (!c) return FALSE;
    if (c->done) return TRUE;
    if (!wvIsOwnerThread()) {
        if (!c->evt) return FALSE;
        DWORD r = WaitForSingleObject(c->evt, timeoutMs < 0 ? INFINITE : (DWORD)timeoutMs);
        return r == WAIT_OBJECT_0 && c->done;
    }
    if (g_ownerPumpDepth > 16) {
        wvSetError(nullptr, WV_ERR_BUSY, "wvCtxWait", "nested synchronous waits exceed limit");
        return FALSE;
    }
    g_ownerPumpDepth++;
    DWORD start = GetTickCount();
    while (!c->done) {
        DWORD elapsed = (DWORD)(GetTickCount() - start);
        if (timeoutMs >= 0 && elapsed >= (DWORD)timeoutMs) { g_ownerPumpDepth--; return FALSE; }
        DWORD waitMs = timeoutMs < 0 ? INFINITE : (DWORD)timeoutMs - elapsed;
        DWORD r = wvWaitPump(c->evt, waitMs);
        if (r == WAIT_OBJECT_0) break;
        if (r == WAIT_TIMEOUT || r == WAIT_FAILED) { g_ownerPumpDepth--; return FALSE; }
    }
    g_ownerPumpDepth--;
    return c->done ? TRUE : FALSE;
}

// legacy compatibility shims are intentionally removed; new code uses wvCtxWait.

static void wvCancelUnitWait(Unit* u) { (void)u; }
