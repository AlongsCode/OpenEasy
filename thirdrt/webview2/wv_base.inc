// wv_base.inc - helpers, unit registry, window proc, property system
static pfn_notify_sys_t g_notifySys = nullptr;
// ---------------------------------------------------------------------------
// tiny utilities (no CRT)
// ---------------------------------------------------------------------------
static wchar_t g_logPath[MAX_PATH];
static void zeroBytes(void* p, unsigned n){ unsigned char* q=(unsigned char*)p; for(unsigned i=0;i<n;i++) q[i]=0; }
static void copyBytes(void* d, const void* s, unsigned n){ unsigned char* q=(unsigned char*)d; const unsigned char* r=(const unsigned char*)s; for(unsigned i=0;i<n;i++) q[i]=r[i]; }
static int cLenA(const char* s){ int n=0; if(s) while(s[n]) n++; return n; }
static int cLenW(const wchar_t* s){ int n=0; if(s) while(s[n]) n++; return n; }
static void copyW(wchar_t* d,const wchar_t* s){ while((*d++=*s++)!=0){} }
static void catW(wchar_t* d,const wchar_t* s){ while(*d)d++; while((*d++=*s++)!=0){} }
static void copyA(char* d,const char* s,int cap){ if(cap<=0)return; int i=0; if(s) for(; s[i] && i<cap-1; i++) d[i]=s[i]; d[i]=0; }
static void catA(char* d,const char* s,int cap){ if(cap<=0)return; int i=0; while(i<cap-1 && d[i]) i++; if(s) for(int j=0; s[j] && i<cap-1; j++) d[i++]=s[j]; d[i]=0; }
static void ensureLogPath() {
    if (g_logPath[0]) return;
    wchar_t tmp[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, tmp);
    if (n == 0) { copyW(g_logPath, L"C:\\EasyMaxLibBuild\\webview2_log.txt"); return; }
    copyW(g_logPath, tmp);
    catW(g_logPath, L"webview2_log.txt");
}
static char* appS(char* p, const char* s) { while (s && *s) *p++ = *s++; return p; }
static char* appU(char* p, unsigned int u) { char t[16]; int n=0; do { t[n++]=(char)('0'+u%10); u/=10; } while(u); while(n) *p++=t[--n]; return p; }
static char* appI(char* p, long long v) { if (v<0){ *p++='-'; return appU(p,(unsigned int)(-v)); } return appU(p,(unsigned int)v); }
static char* appH(char* p, unsigned long long v) {
    union { unsigned long long q; unsigned int w[2]; } u; u.q = v;
    *p++='0'; *p++='x';
    const char* H = "0123456789abcdef";
    if (u.w[1]) {
        int started = 0;
        for (int i = 7; i >= 0; i--) { unsigned d = (u.w[1] >> (i * 4)) & 0xF; if (d) started = 1; if (started) *p++ = H[d]; }
        for (int i = 7; i >= 0; i--) *p++ = H[(u.w[0] >> (i * 4)) & 0xF];
    } else {
        int started = 0;
        for (int i = 7; i >= 0; i--) { unsigned d = (u.w[0] >> (i * 4)) & 0xF; if (d) started = 1; if (started) *p++ = H[d]; }
        if (!started) *p++ = '0';
    }
    return p;
}
static void logLine(const char* s) {
    ensureLogPath();
    HANDLE h = CreateFileW(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ|FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD w=0; WriteFile(h, s, (DWORD)cLenA(s), &w, nullptr); WriteFile(h, "\r\n", 2, &w, nullptr); CloseHandle(h);
}
static void logHr(const char* step, HRESULT hr) {
    char line[200]; char* p=line; p=appS(p, "[wv2] "); p=appS(p, step); p=appS(p, " hr="); p=appH(p, (unsigned long long)(unsigned int)hr); *p=0; logLine(line);
}

// Wait for an optional handle or window messages without Sleep polling.
static DWORD wvWaitPump(HANDLE evt, DWORD timeoutMs) {
    HANDLE hs[1];
    DWORD count = 0;
    if (evt) { hs[0] = evt; count = 1; }
    DWORD r = MsgWaitForMultipleObjects(count, count ? hs : nullptr, FALSE, timeoutMs, QS_ALLINPUT);
    if (r == WAIT_OBJECT_0 + count) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return r;
}

static char* sysAllocText(const char* s) {
    int n = cLenA(s);
    char* p = nullptr;
    if (g_notifySys) p = (char*)g_notifySys(NotifySys::NrsMalloc, (notify_param_t)(n + 1), 0);
    else p = (char*)GlobalAlloc(GPTR, (SIZE_T)(n + 1));
    if (p) { for (int i = 0; i < n; i++) p[i] = s[i]; p[n] = 0; }
    return p;
}
static int w2u(const wchar_t* w, char* out, int cb) {
    if (!out || cb <= 0) return 0; out[0] = 0;
    if (!w) return 0;
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cb, nullptr, nullptr);
    if (n <= 0) out[0] = 0; return n;
}
static int u2w(const char* s, wchar_t* out, int cch) {
    if (!out || cch <= 0) return 0; out[0] = 0;
    if (!s) return 0;
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cch);
    if (n <= 0) out[0] = 0; return n;
}
static char* wideDup(const wchar_t* w) {
    if (!w) return nullptr;
    int need = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (need <= 0) need = 1;
    char* p = (char*)GlobalAlloc(GPTR, (SIZE_T)need);
    if (p) WideCharToMultiByte(CP_UTF8, 0, w, -1, p, need, nullptr, nullptr);
    return p;
}
static wchar_t* utf8Dup(const char* s) {
    if (!s) return nullptr;
    int need = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (need <= 0) need = 1;
    wchar_t* p = (wchar_t*)GlobalAlloc(GPTR, (SIZE_T)need * sizeof(wchar_t));
    if (p) MultiByteToWideChar(CP_UTF8, 0, s, -1, p, need);
    return p;
}

// simple growable UTF-8 string builder (process heap based)
struct SB { char* p; int len, cap; };
static void sbInit(SB* b) { b->p = nullptr; b->len = 0; b->cap = 0; }
static void sbReserve(SB* b, int extra) {
    int need = b->len + extra + 1;
    if (need <= b->cap) return;
    int nc = b->cap ? b->cap : 1024;
    while (nc < need) nc *= 2;
    HANDLE hp = GetProcessHeap();
    char* np = b->p ? (char*)HeapReAlloc(hp, HEAP_ZERO_MEMORY, b->p, (SIZE_T)nc) : (char*)HeapAlloc(hp, HEAP_ZERO_MEMORY, (SIZE_T)nc);
    if (!np) return;
    b->p = np; b->cap = nc;
}
static void sbAppN(SB* b, const char* s, int n) { if (!s || n <= 0) return; sbReserve(b, n); if (b->p) { for (int i = 0; i < n; i++) b->p[b->len++] = s[i]; b->p[b->len] = 0; } }
static void sbApp(SB* b, const char* s) { sbAppN(b, s, cLenA(s)); }
static void sbCh(SB* b, char c) { sbAppN(b, &c, 1); }
static void sbInt(SB* b, int v) { char t[24]; char* p = t; if (v < 0) { *p++ = '-'; p = appU(p, (unsigned int)(-v)); } else p = appU(p, (unsigned int)v); *p = 0; sbApp(b, t); }
static void sbW(SB* b, const wchar_t* w) {
    if (!w) return;
    int need = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (need <= 1) return;
    char* tmp = (char*)GlobalAlloc(GPTR, (SIZE_T)need);
    if (!tmp) return;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, tmp, need, nullptr, nullptr);
    sbAppN(b, tmp, need - 1);
    GlobalFree(tmp);
}
static void sbJsonEsc(SB* b, const char* s) {
    if (!s) return;
    for (int i = 0; s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"') sbApp(b, "\\\"");
        else if (c == '\\') sbApp(b, "\\\\");
        else if (c == '\n') sbApp(b, "\\n");
        else if (c == '\r') sbApp(b, "\\r");
        else if (c == '\t') sbApp(b, "\\t");
        else if (c < 0x20) { const char* h = "0123456789abcdef"; char e[7] = {'\\','u','0','0', h[c>>4], h[c&15], 0}; sbApp(b, e); }
        else sbCh(b, (char)c);
    }
}
static void sbFree(SB* b) { if (b->p) HeapFree(GetProcessHeap(), 0, b->p); b->p = nullptr; b->len = b->cap = 0; }

// ---------------------------------------------------------------------------
// unit state
// ---------------------------------------------------------------------------
enum { KIND_BROWSER = 0 };
#define P_URL 8
#define P_ZOOM 9
#define P_MUTED 10
#define P_CTXMENU 11
#define P_DEVTOOLS 12
#define P_ZOOMCTL 13
#define P_STATUSBAR 14
#define P_NEWWIN 15
#define P_DLDIR 16
#define P_DIALOGS 17

enum {
    EV_CREATED = 0, EV_NAV_START, EV_NAV_DONE, EV_DOM_READY, EV_URL_CHANGED, EV_TITLE_CHANGED,
    EV_NEW_WINDOW, EV_MESSAGE, EV_SCRIPT_DONE, EV_PROCESS_FAILED, EV_FULLSCREEN,
    EV_DL_START, EV_DL_DONE, EV_CAPTURE_DONE, EV_PDF_DONE, EV_CDP_DONE,
    EV_WINDOW_CLOSE, EV_PERMISSION, EV_RESOURCE_REQUEST, EV_RESOURCE_RESPONSE, EV_RESOURCE_FILTER,
    EV_CLOSING, EV_PROCESS_EXITED, EV_VERSION_AVAILABLE,
    EV_CONTENT_LOADING, EV_HISTORY_CHANGED, EV_LOADING_STATE, EV_LOAD_ERROR,
    EV_STATUS_BAR, EV_FAVICON, EV_AUDIO_PLAYING, EV_MUTED_CHANGED,
    EV_GOT_FOCUS, EV_LOST_FOCUS, EV_MOVE_FOCUS, EV_KEY_PRESSED,
    EV_FRAME_CREATED, EV_FRAME_DESTROYED, EV_FRAME_NAV_START, EV_FRAME_NAV_DONE, EV_FRAME_DOM_READY, EV_FRAME_MESSAGE,
    EV_DL_READY, EV_DL_STATE,
    EV_SCRIPT_DIALOG, EV_PERMISSION_REQ, EV_AUTH_REQ, EV_CERT_ERROR,
    EV_MENU_REQUEST, EV_CLIENT_CERT, EV_CDP_EVENT, EV_CONSOLE, EV_SCRIPT_ERROR,
    EV_WS_CREATED, EV_WS_FRAME_SENT, EV_WS_FRAME_RECEIVED, EV_WS_CLOSED,
    EV_NET_REDIRECT, EV_NET_DONE, EV_NET_FAILED
    , EV_ZOOM_CHANGED
    , EV_FIND_CHANGED
    , EV_NOTIFICATION
    , EV_EXTERNAL_URI
    , EV_SCREEN_CAPTURE
    , EV_SAVE_AS
    , EV_TASK_DONE
    , EV_DEBUG_PAUSED
    , EV_FILE_CHOOSER
    , EV_JS_CALL
    , EV_NET_REQUEST
    , EV_JS_HOOK
    , EV_TRAY
    , EV_HOTKEY
    , EV_SINGLE_INSTANCE
    , EV_APP_JS_ERROR
    , EV_JS_CANCEL
    , EV_WINDOW_MSG
    , EV_MANUAL_PAUSE
};
static_assert((int)EV_MANUAL_PAUSE + 1 == webview2_meta::kEventCount_WebView2Browser, "event enum count must match schema");
static_assert((int)EV_MANUAL_PAUSE + 1 <= 256, "schema event count exceeds 256-bit mask");


static const int kMaxProps = 32;
#pragma pack(push, 1)
struct UnitHandle { byte_t pad[0x1C]; HWND hwnd; void* owner; };
#pragma pack(pop)

// Chunked stable-address pool (no CRT static constructors; global is zero-initialized)
template <class T, int CHUNK = 64>
struct WvPool {
    T** blocks;
    int blockCount;
    int blockCap;
    int slotCap;
    T* at(int i) {
        if (i < 0 || i >= slotCap) return nullptr;
        return &blocks[i / CHUNK][i % CHUNK];
    }
    T& operator[](int i) { return *at(i); }
    BOOL addSlot() {
        int bi = slotCap / CHUNK;
        if (bi >= blockCount) {
            if (blockCount >= blockCap) {
                int nc = blockCap ? blockCap * 2 : 8;
                T** nb = (T**)GlobalAlloc(GPTR, (SIZE_T)nc * sizeof(T*));
                if (!nb) return FALSE;
                if (blocks) { copyBytes(nb, blocks, (unsigned)(blockCount * sizeof(T*))); GlobalFree(blocks); }
                blocks = nb; blockCap = nc;
            }
            T* blk = (T*)GlobalAlloc(GPTR, (SIZE_T)sizeof(T) * CHUNK);
            if (!blk) return FALSE;
            blocks[blockCount++] = blk;
        }
        slotCap++;
        return TRUE;
    }
    BOOL ensureSlot(int i) {
        while (slotCap <= i) { if (!addSlot()) return FALSE; }
        return TRUE;
    }
    int alloc() {
        for (int i = 0; i < slotCap; i++) if (!at(i)->used) return i;
        int i = slotCap;
        if (!addSlot()) return -1;
        return i;
    }
    int indexOf(const T* p) {
        if (!p) return -1;
        const char* q = (const char*)p;
        for (int b = 0; b < blockCount; b++) {
            const char* base = (const char*)blocks[b];
            const char* end = base + (SIZE_T)sizeof(T) * CHUNK;
            if (q >= base && q < end && (((SIZE_T)(q - base)) % sizeof(T)) == 0) return b * CHUNK + (int)(((SIZE_T)(q - base)) / sizeof(T));
        }
        return -1;
    }
    int cap() const { return slotCap; }
};

struct EnvOptions;
struct BrowserConfigObj;
struct PendingEvent;
struct EvReg;
struct RequestObj;
struct Unit {
    HWND hwnd;
    hunit_t hunit;
    UnitHandle handle;
    int slot;
    int x, y, cx, cy;
    int seq;
    DWORD formId;
    DWORD unitId;
    BOOL design;
    BOOL used;
    int propCount;
    int propKind[kMaxProps];
    int propInt[kMaxProps];
    BOOL propBool[kMaxProps];
    char propStr[kMaxProps][512];
    // runtime state
    ICoreWebView2Controller* ctrl;
    ICoreWebView2* wv;
    BOOL creating;
    BOOL ready;
    BOOL loading;
    BOOL hasPage;
    char curUrl[1024];
    char curTitle[512];
    char pendingUrl[1024];
    char pendingRedirect[1024];
    char* pendingHtml;
    char userAgent[512];
    // per-browser configuration / environment
    int cfgCacheMode;
    char cfgCacheDir[1024];
    char cfgArgs[1024];
    char cfgProfileName[128];
    char userTag[256];
    char extraData[1024];
    int browserUid;
    // application UI shell state
    char appDomain[128];
    char appEntry[256];
    char appMethods[16][64];
    int appMethodCount;
    BOOL appBridgeInstalled;
    LONG_PTR appOrigStyle;
    LONG_PTR appOrigExStyle;
    BOOL appStyleSaved;
    BOOL appBorderless;
    HWND appSubclassHwnd;
    LONG_PTR appSubclassOldProc;
    BOOL appSubclassComctl;
    DWORD appBgColor;
    BOOL appBgSet;
    char appAllowDomains[512];
    BOOL appExternalOpen;
    char appFolder[1024];
    BOOL appDevMode;
    int appDevIntervalMs;
    DWORD appDevLastTick;
    char appDevHash[64];
    BOOL appEdgeResize;
    int appMaxBtnLeft, appMaxBtnTop, appMaxBtnWidth, appMaxBtnHeight;
    char appWindowId[64];
    char appWindowStateFile[1024];
    int appInvokeTimeoutMs;
    HWND appOwnerHwnd;
    BOOL appTrayAdded;
    HICON appTrayIcon;
    char appTrayMenu[2048];
    char appTrayTooltip[128];
    HANDLE appInstanceMutex;
    char appInstanceKey[64];
    char appInstanceProp[64];
    BOOL manualPaused;
    char manualReason[256];
    DWORD appLastMoveTick;
    char appDevScriptId[128];
    char appEdgeScriptId[128];
    BOOL appTrayIconOwned;
    int appHotkeyIds[16];
    int appHotkeyCount;
    HWND appModalOwner;
    BOOL appModalSet;
    BOOL cfgDisableCache;
    BOOL cfgBrowserAccel;
    BOOL cfgPasswordAutosave;
    BOOL cfgAutofill;
    BOOL cfgPinchZoom;
    BOOL cfgSwipeNav;
    BOOL cfgReputation;
    BOOL cfgNonClient;
    int cfgHiddenPdfToolbar;
    ICoreWebView2Environment* env;
    EnvOptions* envOpts;
    BOOL envReady;
    BOOL envCreating;
    int envGen;
    // event module (256-bit mask, 32-bit safe)
    DWORD eventMask[8];
    int mainFrameHandle;
    // navigation request correlation
    int navIdCount;
    long long navIds[8];
    int navHandles[8];
    // resource filter module
    int ruleCount;
    char rulePattern[16][256];
    int ruleCtx[16];
    // refactor: generation / error / event registrations
    volatile LONG generation;
    HRESULT lastHr;
    char lastErrorApi[64];
    char lastErrorText[320];
    EvReg* evReg;
    PendingEvent* evq;
    int evHead;
    int evCount;
    int evCap;
    // migrated per-slot states (dynamic unit runtime)
    void* advState;
    BOOL devDomEnabled;
    int devDomRoot;
    char devDomSearchId[64];
    int devDomSearchCount;
    BOOL findBound;
    int findLastCount;
    int findLastIndex;
    BOOL findLastValid;
    void* hostObjs;
    char snapshotDir[512];
    char snapshotLast[1024];
    int snapshotFlags;
    int snapshotMaxBytes;
};
static WvPool<Unit, 8> g_units;
static int g_seq = 0;
static int g_browserUid = 1;

static Unit* findUnitByHwnd(HWND h) {
    for (int i = 0; i < g_units.cap(); i++) { Unit* u = g_units.at(i); if (u && u->used && u->hwnd == h) return u; }
    return nullptr;
}
static Unit* findUnitByHunit(hunit_t h) {
    if (!h) return nullptr;
    for (int i = 0; i < g_units.cap(); i++) {
        Unit* u = g_units.at(i);
        if (u && u->used && (u->hunit == h || (hunit_t)(uintptr_t)&u->handle == h || (hunit_t)(uintptr_t)u->hwnd == h)) return u;
    }
    return nullptr;
}
static int mapPropIndex(const Unit* u, std::int32_t idx) {
    int customCount = u->propCount > 8 ? u->propCount - 8 : 0;
    if (idx >= 0 && idx < customCount) return idx + 8;
    if (idx >= 8 && idx < u->propCount) return idx;
    return -1;
}
static Unit* allocUnit() {
    int i = g_units.alloc();
    if (i < 0) return nullptr;
    Unit* u = &g_units[i];
    LONG gen = u->generation;
    zeroBytes(u, (unsigned)sizeof(Unit));
    u->used = TRUE; u->slot = i; u->generation = gen + 1;
    u->browserUid = g_browserUid++;
    u->snapshotFlags = -1;
    return u;
}

// unified error codes (match schema constants)
#define WV_ERR_OK ((HRESULT)0x00000000L)
#define WV_ERR_TIMEOUT ((HRESULT)0x80040001L)
#define WV_ERR_WRONG_THREAD ((HRESULT)0x80040002L)
#define WV_ERR_NOT_READY ((HRESULT)0x80040003L)
#define WV_ERR_BUSY ((HRESULT)0x80040004L)
#define WV_ERR_CANCELLED ((HRESULT)0x80040005L)
#define WV_ERR_INVALID_ARG ((HRESULT)0x80040006L)
#define WV_ERR_FAILED ((HRESULT)0x80040007L)

static DWORD g_ownerThreadId = 0;
static HRESULT g_lastHr = WV_ERR_OK;
static char g_lastErrorApi[64] = {0};
static char g_lastErrorText[320] = {0};

static volatile LONG g_errLock = 0;
static void wvErrLock() { while (InterlockedCompareExchange(&g_errLock, 1, 0) != 0) SwitchToThread(); }
static void wvErrUnlock() { InterlockedExchange(&g_errLock, 0); }
static void wvSetError(Unit* u, HRESULT hr, const char* api, const char* text) {
    if (hr == S_OK) hr = WV_ERR_FAILED;
    if (!api) api = "";
    if (!text) text = "";
    char buf[320];
    wsprintfA(buf, "%s: %s (hr=0x%08X)", api, text, (unsigned int)hr);
    wvErrLock();
    g_lastHr = hr;
    copyA(g_lastErrorApi, api, (int)sizeof(g_lastErrorApi));
    copyA(g_lastErrorText, buf, (int)sizeof(g_lastErrorText));
    if (u) {
        u->lastHr = hr;
        copyA(u->lastErrorApi, api, (int)sizeof(u->lastErrorApi));
        copyA(u->lastErrorText, buf, (int)sizeof(u->lastErrorText));
    }
    wvErrUnlock();
}
static void wvClearError(Unit* u) {
    wvErrLock();
    g_lastHr = S_OK; g_lastErrorApi[0] = 0; g_lastErrorText[0] = 0;
    if (u) { u->lastHr = S_OK; u->lastErrorApi[0] = 0; u->lastErrorText[0] = 0; }
    wvErrUnlock();
}
static HRESULT wvGetLastErrorCode(Unit* u) {
    wvErrLock();
    HRESULT hr = u ? u->lastHr : g_lastHr;
    wvErrUnlock();
    return hr;
}
static void wvGetLastErrorText(Unit* u, char* out, int cap) {
    wvErrLock();
    copyA(out, u ? u->lastErrorText : g_lastErrorText, cap);
    wvErrUnlock();
}

static BOOL wvIsOwnerThread() {
    return g_ownerThreadId == 0 || GetCurrentThreadId() == g_ownerThreadId;
}
static void wvTaskInitOwner();
static void wvTaskShutdown();
static int wvTaskSubmit(Unit* u, const char* op, const char* a1, const char* a2, const char* a3, const char* a4);
static BOOL wvTaskWait(int id, int timeoutMs);
static void wvTaskSetResult(int id, mdata_inf* ret);
static int wvTaskGetStatus(int id);
static BOOL wvTaskCancel(int id);
static BOOL wvTaskRelease(int id);
static int wvTaskQueueLength(Unit* u);
static void wvTaskExportTrace(mdata_inf* ret, BOOL includeActive);
static void wvUnregisterEvents(Unit* u);
static void wvCancelUnitWait(Unit* u);
static void wvCancelUnitTasks(Unit* u);
static void wvPrepareUnitClose(Unit* u);

// prototypes implemented in wv_webview.inc / wv_commands.inc
static void wvStartUnit(Unit* u);
static void wvStopUnit(Unit* u);
static void evqClear(Unit* u);
static void wvResizeUnit(Unit* u);
static BOOL wvNavigate(Unit* u, const char* url);
static BOOL wvLoadHtml(Unit* u, const char* html);
static void wvApplyRuntimeProp(Unit* u, int idx);
static void wvOnTimerDeferred(Unit* u);
static void wvShutdownAll();
static void wvApplyCacheDisable(Unit* u);
static BOOL wvApplyConfigToUnit(Unit* u, BrowserConfigObj* c);
static void wvRestartUnit(Unit* u);
static void advOnControllerReady(Unit* u);
static void advCleanupUnit(Unit* u);
static BOOL advHasReplaceRule(Unit* u);
static void advSyncReplaceFilter(Unit* u);
static BOOL advApplyReplaceRule(Unit* u, RequestObj* r);
static BOOL advHasEnvArgs(Unit* u);
static void advAppendEnvArgs(Unit* u, char* out, int cap);
static BOOL advOnFetchPaused(Unit* u, const char* json);
static void advOnExecContextCreated(Unit* u, const char* json);
static void advOnExecContextDestroyed(Unit* u, const char* json);
static void advOnExecContextsCleared(Unit* u);
static void advOnDebuggerPaused(Unit* u, const char* json);
static void advOnDebuggerResumed(Unit* u);
static void advOnFileChooserOpened(Unit* u, const char* json);
static BOOL appHandleBridgeMessage(Unit* u, const char* json);
static void appApplyDefaultBackground(Unit* u);
static int appCheckNavigationPolicy(Unit* u, const char* url);
static void appCleanupUnit(Unit* u);
static void appDevWatchTick(Unit* u, WPARAM wp);
static BOOL hookHandleMessage(Unit* u, const char* json);
static void advOnScriptParsed(Unit* u, const char* json, const char* sessionId);
static void advOnWorkerSessionMessage(Unit* u, const char* sessionId, const char* messageJson);
static void advEcoCleanup(void* advState);
static void advEcoOnControllerReady(Unit* u);
static void advDebugLogEvent(Unit* u, const char* name, const char* json);
static void brFindReset(Unit* u);
static void hostFreeUnit(Unit* u);
typedef BOOL (STDAPICALLTYPE *PFN_dummy_t)();
static void wvEnsureEnv();
static BOOL wvPaintDesignPreview(HWND container, HDC dc);

static char* dupCStrGlobal(const char* s) {
    int n = cLenA(s);
    char* p = (char*)GlobalAlloc(GPTR, (SIZE_T)(n + 1));
    if (p) { for (int i = 0; i < n; i++) p[i] = s[i]; p[n] = 0; }
    return p;
}
struct PendingEvent {
    Unit* u;
    HWND hwnd;
    int evtIdx;
    int argc;
    int kinds[12];
    long long nums[12];
    char* texts[12];
    uintptr_t objs[12];
    void (*hook)(void*);
    void* hookArg;
};
static BOOL evqReserve(Unit* u, int need) {
    if (!u) return FALSE;
    if (u->evCap >= need && u->evq) return TRUE;
    int nc = u->evCap ? u->evCap : 256;
    while (nc < need) nc *= 2;
    if (nc > 16384) return FALSE;
    PendingEvent* nq = (PendingEvent*)GlobalAlloc(GPTR, (SIZE_T)nc * sizeof(PendingEvent));
    if (!nq) return FALSE;
    for (int i = 0; i < u->evCount; i++) nq[i] = u->evq[(u->evHead + i) % u->evCap];
    if (u->evq) GlobalFree(u->evq);
    u->evq = nq; u->evCap = nc; u->evHead = 0;
    return TRUE;
}
static void evqClear(Unit* u) {
    if (!u || !u->evq) return;
    for (int i = 0; i < u->evCount; i++) {
        PendingEvent* e = &u->evq[(u->evHead + i) % u->evCap];
        for (int k = 0; k < 12; k++) if (e->texts[k]) { GlobalFree(e->texts[k]); e->texts[k] = nullptr; }
    }
    GlobalFree(u->evq);
    u->evq = nullptr; u->evHead = u->evCount = u->evCap = 0;
}
#define EVENT_MASK_BITS 256
static int wvMainFrameHandle(Unit* u);
static BOOL eventBitSet(Unit* u, int idx) {
    if (!u || idx < 0 || idx >= EVENT_MASK_BITS) return FALSE;
    return (u->eventMask[idx >> 5] & (1u << (idx & 31))) != 0;
}
static void eventBitSetMasked(Unit* u, int idx, BOOL masked) {
    if (!u || idx < 0 || idx >= EVENT_MASK_BITS) return;
    DWORD bit = 1u << (idx & 31);
    if (masked) u->eventMask[idx >> 5] &= ~bit; else u->eventMask[idx >> 5] |= bit;
}
static BOOL eventAllowed(Unit* u, int evtIdx) {
    if (!u || u->design) return FALSE;
    if (evtIdx >= 0 && evtIdx < EVENT_MASK_BITS && !eventBitSet(u, evtIdx)) return FALSE;
    return TRUE;
}
static int eventIndexByName(const char* name) {
    if (!name) return -1;
    for (int i = 0; i < webview2_meta::kEventCount_WebView2Browser; i++) {
        const char* n = webview2_meta::kEventNames_WebView2Browser[i];
        if (n && lstrcmpA(n, name) == 0) return i;
    }
    return -1;
}
static BOOL eventSetMaskByName(Unit* u, const char* name, BOOL masked) {
    if (!u) return FALSE;
    int idx = eventIndexByName(name);
    if (idx < 0 || idx >= EVENT_MASK_BITS) return FALSE;
    eventBitSetMasked(u, idx, masked);
    return TRUE;
}
static BOOL eventIsMaskedByName(Unit* u, const char* name, BOOL* masked) {
    if (!u) return FALSE;
    int idx = eventIndexByName(name);
    if (idx < 0 || idx >= EVENT_MASK_BITS) return FALSE;
    if (masked) *masked = eventBitSet(u, idx) ? FALSE : TRUE;
    return TRUE;
}
static BOOL eventSetMaskByGroup(Unit* u, const char* group, BOOL masked) {
    if (!u || !group || !group[0]) return FALSE;
    BOOL found = FALSE;
    for (int i = 0; i < webview2_meta::kEventCount_WebView2Browser; i++) {
        const char* g = webview2_meta::kEventGroup_WebView2Browser[i];
        if (g && lstrcmpA(g, group) == 0) { eventBitSetMasked(u, i, masked); found = TRUE; }
    }
    return found;
}
static BOOL eventIsMaskedByGroup(Unit* u, const char* group, BOOL* masked) {
    if (!u || !group || !group[0] || !masked) return FALSE;
    BOOL found = FALSE, allMasked = TRUE;
    for (int i = 0; i < webview2_meta::kEventCount_WebView2Browser; i++) {
        const char* g = webview2_meta::kEventGroup_WebView2Browser[i];
        if (g && lstrcmpA(g, group) == 0) { found = TRUE; if (eventBitSet(u, i)) allMasked = FALSE; }
    }
    if (found) *masked = allMasked;
    return found;
}
static void emitEventNow(Unit* u, int evtIdx, int argc, const char** texts, const long long* nums, const int* kinds, const uintptr_t* objs) {
    if (!u || !g_notifySys) return;
    uintptr_t tmpObjs[12];
    for (int i = 0; i < 12; i++) tmpObjs[i] = (objs && i < argc) ? objs[i] : 0;
    event_notify2 ev; zeroBytes(&ev, (unsigned)sizeof(ev));
    ev.m_dwFormId = u->formId; ev.m_dwUnitId = u->unitId; ev.m_nEventIndex = evtIdx;
    ev.m_nArgCount = argc > 12 ? 12 : argc;
    for (int i = 0; i < ev.m_nArgCount; i++) {
        int k = kinds ? kinds[i] : 0;
        if (k == 0) {
            ev.m_arg[i].m_inf.m_pText = (char*)(texts && texts[i] ? texts[i] : "");
            ev.m_arg[i].m_inf.m_dtDataType = sdt_text;
        } else if (k == 1) {
            ev.m_arg[i].m_inf.m_int = (std::int32_t)(nums ? nums[i] : 0);
            ev.m_arg[i].m_inf.m_dtDataType = sdt_int;
        } else if (k == 2) {
            ev.m_arg[i].m_inf.m_bool = (bool_t)((nums ? nums[i] : 0) != 0);
            ev.m_arg[i].m_inf.m_dtDataType = sdt_bool;
        } else {
            ev.m_arg[i].m_inf.m_uintptr = (uintptr_t)&tmpObjs[i];
            ev.m_arg[i].m_inf.m_dtDataType = sdt_int_ptr;
        }
        ev.m_arg[i].m_dwState = static_cast<EventArgValueFlag>(0);
    }
    notify_ret_t rr = g_notifySys(NotifySys::NrsEventNotify2, (notify_param_t)(uintptr_t)&ev, 0);
    (void)rr;
}
static void wvDrainEvent(Unit* u) {
    if (!u || u->evCount <= 0 || !u->evq || u->evCap <= 0) return;
    PendingEvent* e = &u->evq[u->evHead % u->evCap];
    u->evHead = (u->evHead + 1) % u->evCap;
    u->evCount--;
    void (*hook)(void*) = e->hook; void* hookArg = e->hookArg;
    e->hook = nullptr; e->hookArg = nullptr;
    if (u->used && u->hwnd == e->hwnd) {
        const char* t[12];
        for (int i = 0; i < 12; i++) t[i] = e->texts[i];
        emitEventNow(u, e->evtIdx, e->argc, t, e->nums, e->kinds, e->objs);
    }
    for (int i = 0; i < 12; i++) if (e->texts[i]) { GlobalFree(e->texts[i]); e->texts[i] = nullptr; }
    if (hook) hook(hookArg);
}
static void fireEventHookEx(Unit* u, int evtIdx, int argc, const char** texts, const long long* nums, const int* kinds, const uintptr_t* objs, void (*hook)(void*), void* hookArg) {
    if (!eventAllowed(u, evtIdx)) { if (hook) hook(hookArg); return; }
    if (!u->hwnd || !evqReserve(u, u->evCount + 1)) {
        emitEventNow(u, evtIdx, argc, texts, nums, kinds, objs);
        if (hook) hook(hookArg);
        return;
    }
    PendingEvent* e = &u->evq[(u->evHead + u->evCount) % u->evCap];
    u->evCount++;
    e->u = u; e->hwnd = u->hwnd; e->evtIdx = evtIdx;
    int n = argc > 12 ? 12 : argc;
    e->argc = n;
    for (int i = 0; i < 12; i++) { e->kinds[i] = 0; e->nums[i] = 0; e->texts[i] = nullptr; e->objs[i] = 0; }
    for (int i = 0; i < n; i++) {
        int k = kinds ? kinds[i] : 0;
        e->kinds[i] = k;
        e->nums[i] = nums ? nums[i] : 0;
        e->objs[i] = objs ? objs[i] : 0;
        if (k == 0) e->texts[i] = dupCStrGlobal((texts && texts[i]) ? texts[i] : "");
    }
    e->hook = hook; e->hookArg = hookArg;
    PostMessageW(u->hwnd, WM_APP + 20, 0, 0);
}
static void fireEventHook(Unit* u, int evtIdx, int argc, const char** texts, const long long* nums, const int* kinds, void (*hook)(void*), void* hookArg) {
    fireEventHookEx(u, evtIdx, argc, texts, nums, kinds, nullptr, hook, hookArg);
}
static void fireEvent(Unit* u, int evtIdx, int argc, const char** texts, const long long* nums, const int* kinds) {
    fireEventHookEx(u, evtIdx, argc, texts, nums, kinds, nullptr, nullptr, nullptr);
}
static void fireEventSync(Unit* u, int evtIdx, int argc, const char** texts, const long long* nums, const int* kinds) {
    if (!eventAllowed(u, evtIdx)) return;
    emitEventNow(u, evtIdx, argc, texts, nums, kinds, nullptr);
}
static void fireEventSyncEx(Unit* u, int evtIdx, int argc, const char** texts, const long long* nums, const int* kinds, const uintptr_t* objs) {
    if (!eventAllowed(u, evtIdx)) return;
    emitEventNow(u, evtIdx, argc, texts, nums, kinds, objs);
}
static void fire0(Unit* u, int evt) { fireEvent(u, evt, 0, nullptr, nullptr, nullptr); }
static void fireText(Unit* u, int evt, const char* a) { const char* t[1] = { a }; fireEvent(u, evt, 1, t, nullptr, nullptr); }
static void fireTextInt(Unit* u, int evt, const char* a, long long n) {
    const char* t[2] = { a, nullptr }; long long nums[2] = { 0, n }; int kinds[2] = { 0, 1 };
    fireEvent(u, evt, 2, t, nums, kinds);
}
static void fireTextBool(Unit* u, int evt, const char* a, BOOL b) {
    const char* t[2] = { a, nullptr }; long long nums[2] = { 0, b ? 1 : 0 }; int kinds[2] = { 0, 2 };
    fireEvent(u, evt, 2, t, nums, kinds);
}
static void fireTextBoolInt(Unit* u, int evt, const char* a, BOOL b, long long n) {
    const char* t[3] = { a, nullptr, nullptr }; long long nums[3] = { 0, b ? 1 : 0, n }; int kinds[3] = { 0, 2, 1 };
    fireEvent(u, evt, 3, t, nums, kinds);
}
static void fireTextText(Unit* u, int evt, const char* a, const char* b) {
    const char* t[2] = { a, b }; fireEvent(u, evt, 2, t, nullptr, nullptr);
}
static void fireIntTextBool(Unit* u, int evt, long long n, const char* a, BOOL b) {
    const char* t[3] = { nullptr, a, nullptr }; long long nums[3] = { n, 0, b ? 1 : 0 }; int kinds[3] = { 1, 0, 2 };
    fireEvent(u, evt, 3, t, nums, kinds);
}

// ---- class-object event helpers (kind 3 = library class object wrapper) ----
static void fireBrowserOnly(Unit* u, int evt, void (*hook)(void*) = nullptr, void* hookArg = nullptr) {
    uintptr_t objs[2] = { (uintptr_t)u, 0 }; int kinds[2] = { 3, 3 };
    fireEventHookEx(u, evt, 1, nullptr, nullptr, kinds, objs, hook, hookArg);
}
static void fireBrowserFrameH(Unit* u, int evt, int frameH) {
    uintptr_t objs[2] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH }; int kinds[2] = { 3, 3 };
    fireEventHookEx(u, evt, 2, nullptr, nullptr, kinds, objs, nullptr, nullptr);
}
static void fireBrowserFrameSyncH(Unit* u, int evt, int frameH) {
    uintptr_t objs[2] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH }; int kinds[2] = { 3, 3 };
    fireEventSyncEx(u, evt, 2, nullptr, nullptr, kinds, objs);
}
static void fireBrowserFrameTextH(Unit* u, int evt, int frameH, const char* text) {
    uintptr_t objs[3] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH, 0 }; int kinds[3] = { 3, 3, 0 }; const char* t[3] = { nullptr, nullptr, text };
    fireEventHookEx(u, evt, 3, t, nullptr, kinds, objs, nullptr, nullptr);
}
static void fireBrowserFrame(Unit* u, int evt) { fireBrowserFrameH(u, evt, wvMainFrameHandle(u)); }
static void fireBrowserFrameEv(Unit* u, int evt) { fireBrowserFrameH(u, evt, wvMainFrameHandle(u)); }
static void fireBrowserFrameText(Unit* u, int evt, const char* text) { fireBrowserFrameTextH(u, evt, wvMainFrameHandle(u), text); }
static void fireBrowserText(Unit* u, int evt, const char* text) {
    uintptr_t objs[2] = { (uintptr_t)u, 0 }; int kinds[2] = { 3, 0 }; const char* t[2] = { nullptr, text };
    fireEventHookEx(u, evt, 2, t, nullptr, kinds, objs, nullptr, nullptr);
}
static void fireBrowserTextText(Unit* u, int evt, const char* a, const char* b) {
    uintptr_t objs[3] = { (uintptr_t)u, 0, 0 }; int kinds[3] = { 3, 0, 0 }; const char* t[3] = { nullptr, a, b };
    fireEventHookEx(u, evt, 3, t, nullptr, kinds, objs, nullptr, nullptr);
}
static void fireBrowserTextBool(Unit* u, int evt, const char* a, BOOL b) {
    uintptr_t objs[3] = { (uintptr_t)u, 0, 0 }; int kinds[3] = { 3, 0, 2 }; const char* t[3] = { nullptr, a, nullptr }; long long nums[3] = { 0, 0, b ? 1 : 0 };
    fireEventHookEx(u, evt, 3, t, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserBool(Unit* u, int evt, BOOL b) {
    uintptr_t objs[2] = { (uintptr_t)u, 0 }; int kinds[2] = { 3, 2 }; long long nums[2] = { 0, b ? 1 : 0 };
    fireEventHookEx(u, evt, 2, nullptr, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserInt(Unit* u, int evt, long long n) {
    uintptr_t objs[2] = { (uintptr_t)u, 0 }; int kinds[2] = { 3, 1 }; long long nums[2] = { 0, n };
    fireEventHookEx(u, evt, 2, nullptr, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserTextIntEv(Unit* u, int evt, const char* a, long long n) {
    uintptr_t objs[3] = { (uintptr_t)u, 0, 0 }; int kinds[3] = { 3, 0, 1 };
    const char* t[3] = { nullptr, a, nullptr }; long long nums[3] = { 0, 0, n };
    fireEventHookEx(u, evt, 3, t, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserIntTextBool(Unit* u, int evt, long long n, const char* a, BOOL b) {
    uintptr_t objs[4] = { (uintptr_t)u, 0, 0, 0 }; int kinds[4] = { 3, 1, 0, 2 };
    const char* t[4] = { nullptr, nullptr, a, nullptr }; long long nums[4] = { 0, n, 0, b ? 1 : 0 };
    fireEventHookEx(u, evt, 4, t, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserObjEv(Unit* u, int evt, int objH, void (*hook)(void*) = nullptr, void* hookArg = nullptr) {
    uintptr_t objs[2] = { (uintptr_t)u, (uintptr_t)(intptr_t)objH }; int kinds[2] = { 3, 3 };
    fireEventHookEx(u, evt, 2, nullptr, nullptr, kinds, objs, hook, hookArg);
}
static void fireBrowserObjSyncEv(Unit* u, int evt, int objH) {
    uintptr_t objs[2] = { (uintptr_t)u, (uintptr_t)(intptr_t)objH }; int kinds[2] = { 3, 3 };
    fireEventSyncEx(u, evt, 2, nullptr, nullptr, kinds, objs);
}
static void fireBrowserObjBoolEv(Unit* u, int evt, int objH, BOOL b, void (*hook)(void*) = nullptr, void* hookArg = nullptr) {
    uintptr_t objs[3] = { (uintptr_t)u, (uintptr_t)(intptr_t)objH, 0 }; int kinds[3] = { 3, 3, 2 };
    long long nums[3] = { 0, 0, b ? 1 : 0 };
    fireEventHookEx(u, evt, 3, nullptr, nums, kinds, objs, hook, hookArg);
}
static void fireBrowserFrameReqH(Unit* u, int evt, int frameH, int reqH, void (*hook)(void*) = nullptr, void* hookArg = nullptr) {
    uintptr_t objs[3] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH, (uintptr_t)(intptr_t)reqH }; int kinds[3] = { 3, 3, 3 };
    fireEventHookEx(u, evt, 3, nullptr, nullptr, kinds, objs, hook, hookArg);
}
static void fireBrowserFrameReqSyncH(Unit* u, int evt, int frameH, int reqH) {
    uintptr_t objs[3] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH, (uintptr_t)(intptr_t)reqH }; int kinds[3] = { 3, 3, 3 };
    fireEventSyncEx(u, evt, 3, nullptr, nullptr, kinds, objs);
}
static void fireBrowserFrameReq(Unit* u, int evt, int reqH, void (*hook)(void*) = nullptr, void* hookArg = nullptr) {
    fireBrowserFrameReqH(u, evt, wvMainFrameHandle(u), reqH, hook, hookArg);
}
static void fireBrowserFrameReqSync(Unit* u, int evt, int reqH) {
    fireBrowserFrameReqSyncH(u, evt, wvMainFrameHandle(u), reqH);
}
static void fireBrowserFrameReqDoneH(Unit* u, int evt, int frameH, int reqH, BOOL ok, long long err, void (*hook)(void*), void* hookArg) {
    uintptr_t objs[5] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH, (uintptr_t)(intptr_t)reqH, 0, 0 };
    int kinds[5] = { 3, 3, 3, 2, 1 }; long long nums[5] = { 0, 0, 0, ok ? 1 : 0, err };
    fireEventHookEx(u, evt, 5, nullptr, nums, kinds, objs, hook, hookArg);
}
static void fireBrowserNavDoneH(Unit* u, int evt, int frameH, int reqH, BOOL ok, long long err, long long httpStatus, void (*hook)(void*), void* hookArg) {
    uintptr_t objs[6] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH, (uintptr_t)(intptr_t)reqH, 0, 0, 0 };
    int kinds[6] = { 3, 3, 3, 2, 1, 1 }; long long nums[6] = { 0, 0, 0, ok ? 1 : 0, err, httpStatus };
    fireEventHookEx(u, evt, 6, nullptr, nums, kinds, objs, hook, hookArg);
}
static void fireBrowserFrameReqDone(Unit* u, int evt, int reqH, BOOL ok, long long err, void (*hook)(void*), void* hookArg) {
    fireBrowserFrameReqDoneH(u, evt, wvMainFrameHandle(u), reqH, ok, err, hook, hookArg);
}
static void fireBrowserFrameReqRespH(Unit* u, int evt, int frameH, int reqH, int respH, void (*hook)(void*) = nullptr, void* hookArg = nullptr) {
    uintptr_t objs[4] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH, (uintptr_t)(intptr_t)reqH, (uintptr_t)(intptr_t)respH }; int kinds[4] = { 3, 3, 3, 3 };
    fireEventHookEx(u, evt, 4, nullptr, nullptr, kinds, objs, hook, hookArg);
}
static void fireBrowserFrameReqResp(Unit* u, int evt, int reqH, int respH, void (*hook)(void*) = nullptr, void* hookArg = nullptr) {
    fireBrowserFrameReqRespH(u, evt, wvMainFrameHandle(u), reqH, respH, hook, hookArg);
}
static void fireBrowserFrameReqRespFilterH(Unit* u, int evt, int frameH, int reqH, int respH, int filterH, void (*hook)(void*) = nullptr, void* hookArg = nullptr) {
    uintptr_t objs[5] = { (uintptr_t)u, (uintptr_t)(intptr_t)frameH, (uintptr_t)(intptr_t)reqH, (uintptr_t)(intptr_t)respH, (uintptr_t)(intptr_t)filterH }; int kinds[5] = { 3, 3, 3, 3, 3 };
    fireEventHookEx(u, evt, 5, nullptr, nullptr, kinds, objs, hook, hookArg);
}
static void fireBrowserFrameReqRespFilter(Unit* u, int evt, int reqH, int respH, int filterH, void (*hook)(void*) = nullptr, void* hookArg = nullptr) {
    fireBrowserFrameReqRespFilterH(u, evt, wvMainFrameHandle(u), reqH, respH, filterH, hook, hookArg);
}
static void fireIntText(Unit* u, int evt, long long n, const char* a) {
    const char* t[2] = { nullptr, a }; long long nums[2] = { n, 0 }; int kinds[2] = { 1, 0 };
    fireEvent(u, evt, 2, t, nums, kinds);
}

// ---------------------------------------------------------------------------
// window class + placeholder painting
// ---------------------------------------------------------------------------
static const wchar_t* kClassName = L"WebView2UnitWnd";
static LRESULT CALLBACK wvWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
static void ensureClass() {
    static bool reg = false;
    if (reg) return;
    WNDCLASSW wc; zeroBytes(&wc, (unsigned)sizeof(wc));
    wc.lpfnWndProc = wvWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    RegisterClassW(&wc);
    reg = true;
}
static void paintPlaceholder(Unit* u, HWND hwnd, HDC dc) {
    if (!hwnd || !dc) return;
    RECT rc; zeroBytes(&rc, (unsigned)sizeof(rc));
    if (!GetClientRect(hwnd, &rc)) return;
    HBRUSH bg = CreateSolidBrush(RGB(246, 248, 250));
    FillRect(dc, &rc, bg); DeleteObject(bg);
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(190, 200, 210));
    HGDIOBJ op = SelectObject(dc, pen); HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(pen);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(60, 72, 88));
    RECT tr = rc; tr.left += 12; tr.top += 10; tr.right -= 12;
    DrawTextW(dc, L"WebView2 浏览器", -1, &tr, DT_TOP | DT_SINGLELINE | DT_LEFT | DT_END_ELLIPSIS);
    if (u && u->propStr[P_URL][0]) {
        wchar_t wurl[512]; u2w(u->propStr[P_URL], wurl, 512);
        RECT tr2 = rc; tr2.left += 12; tr2.top += 34; tr2.right -= 12;
        SetTextColor(dc, RGB(110, 122, 138));
        DrawTextW(dc, wurl, -1, &tr2, DT_TOP | DT_SINGLELINE | DT_LEFT | DT_END_ELLIPSIS);
    }
    if (u && u->design) {
        SetTextColor(dc, RGB(170, 178, 190));
        RECT tr3 = rc; tr3.left += 12; tr3.bottom -= 10;
        DrawTextW(dc, L"设计模式占位（运行时显示网页）", -1, &tr3, DT_BOTTOM | DT_SINGLELINE | DT_LEFT | DT_END_ELLIPSIS);
    }
}

static HWND g_previewChild = nullptr;
static BOOL CALLBACK wvEnumPreviewChild(HWND h, LPARAM) {
    wchar_t cls[128]; cls[0] = 0;
    GetClassNameW(h, cls, 128);
    if (lstrcmpW(cls, L"Chrome_WidgetWin_1") == 0) { g_previewChild = h; return FALSE; }
    if (lstrcmpW(cls, L"Chrome_WidgetWin_0") == 0 && !g_previewChild) g_previewChild = h;
    return TRUE;
}
static BOOL wvPaintDesignPreview(HWND container, HDC dc) {
    if (!container || !dc) return FALSE;
    g_previewChild = nullptr;
    EnumChildWindows(container, wvEnumPreviewChild, 0);
    HWND child = g_previewChild;
    if (!child) return FALSE;
    RECT rc; GetClientRect(container, &rc);
    int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) return FALSE;
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, cw, ch);
    if (!mem || !bmp) { if (bmp) DeleteObject(bmp); if (mem) DeleteDC(mem); return FALSE; }
    HGDIOBJ old = SelectObject(mem, bmp);
    BOOL ok = PrintWindow(child, mem, 2);
    if (ok) BitBlt(dc, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    return ok != 0;
}
static LRESULT CALLBACK wvWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        if (cs && cs->lpCreateParams) {
            Unit* nu = (Unit*)cs->lpCreateParams;
            nu->hwnd = hwnd;
        }
        return TRUE;
    }
    Unit* u = findUnitByHwnd(hwnd);
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps);
        if (u && u->design && u->ready && u->hasPage && wvPaintDesignPreview(hwnd, dc)) { EndPaint(hwnd, &ps); return 0; }
        if (!u || u->design || !u->ready) paintPlaceholder(u, hwnd, dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_PRINTCLIENT:
    case WM_PRINT: {
        HDC pdc = (HDC)wp;
        if (u && u->design && u->ready && u->hasPage && wvPaintDesignPreview(hwnd, pdc)) return 0;
        if (!u || u->design || !u->ready) paintPlaceholder(u, hwnd, pdc);
        return 0;
    }
    case WM_SIZE:
        if (u) { InvalidateRect(hwnd, nullptr, TRUE); wvResizeUnit(u); }
        return 0;
    case WM_TIMER:
        if (wp == 7) { if (u && u->design && u->ready && u->hasPage) InvalidateRect(hwnd, nullptr, FALSE); return 0; }
        if (wp == 9 && u) { KillTimer(hwnd, 9); wvOnTimerDeferred(u); return 0; }
        if (wp == 11 && u) { KillTimer(hwnd, 11); wvStartUnit(u); return 0; }
        if (wp == 13 && u) { appDevWatchTick(u, wp); return 0; }
        break;
    case WM_APP + 20:
        wvDrainEvent(u);
        return 0;
    case WM_NCDESTROY:
        if (u) {
            KillTimer(hwnd, 7); KillTimer(hwnd, 9); KillTimer(hwnd, 11);
            { char lb[160]; char* q = lb; q = appS(q, "[Destroy] slot="); q = appI(q, u->slot); q = appS(q, " hwnd="); q = appH(q, (unsigned long long)(uintptr_t)hwnd); *q = 0; logLine(lb); }
            wvStopUnit(u);
            advCleanupUnit(u);
            appCleanupUnit(u);
            u->used = FALSE;
            zeroBytes(u, (unsigned)sizeof(Unit));
        }
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------------------
// property defaults & blob
// ---------------------------------------------------------------------------
static void setupDefaults(Unit* u, const unit_property* props, int count) {
    u->propCount = count > kMaxProps ? kMaxProps : count;
    for (int i = 0; i < u->propCount; i++) {
        u->propKind[i] = (int)props[i].m_shtType;
        u->propInt[i] = 0; u->propBool[i] = FALSE; u->propStr[i][0] = 0;
    }
    u->propInt[P_ZOOM] = 100;
    u->propBool[P_MUTED] = FALSE;
    u->propBool[P_CTXMENU] = TRUE;
    u->propBool[P_DEVTOOLS] = TRUE;
    u->propBool[P_ZOOMCTL] = TRUE;
    u->propBool[P_STATUSBAR] = FALSE;
    copyA(u->propStr[P_NEWWIN], "当前窗口打开", 512);
    u->propBool[P_DIALOGS] = TRUE;
    u->cfgBrowserAccel = TRUE;
    u->cfgPasswordAutosave = TRUE;
    u->cfgAutofill = TRUE;
    u->cfgPinchZoom = TRUE;
    u->cfgSwipeNav = TRUE;
    u->cfgReputation = TRUE;
    u->cfgNonClient = FALSE;
    u->cfgHiddenPdfToolbar = 0;
}
static void parseBlob(Unit* u, const byte_t* data, int size) {
    if (!data || size <= 0) return;
    static const char P[] = "WEBV2_1\n";
    if (size < 8) return;
    for (int i = 0; i < 8; i++) if ((char)data[i] != P[i]) return;
    const char* p = (const char*)data + 8; const char* end = (const char*)data + size;
    while (p < end) {
        const char* lineEnd = p; while (lineEnd < end && *lineEnd != '\n') lineEnd++;
        const char* eq = p; while (eq < lineEnd && *eq != '=') eq++;
        if (eq > p && eq < lineEnd) {
            int idx = 0; for (const char* q = p; q < eq; q++) if (*q >= '0' && *q <= '9') idx = idx * 10 + (*q - '0');
            if (idx >= 8 && idx < u->propCount) {
                int len = (int)(lineEnd - (eq + 1)); if (len > 500) len = 500;
                for (int i = 0; i < len; i++) u->propStr[idx][i] = eq[1 + i];
                u->propStr[idx][len] = 0;
                int k = u->propKind[idx];
                if (k == (int)PropertyKind::Bool) u->propBool[idx] = (u->propStr[idx][0] == '1' || u->propStr[idx][0] == 'T' || u->propStr[idx][0] == 't' || lstrcmpA(u->propStr[idx], "真") == 0);
                else if (k == (int)PropertyKind::Text || k == (int)PropertyKind::PickText || k == (int)PropertyKind::EditPickText || k == (int)PropertyKind::FileName) u->propInt[idx] = cLenA(u->propStr[idx]);
                else {
                    const char* q = u->propStr[idx]; int sign = 1; if (*q == '-') { sign = -1; q++; }
                    int v = 0; while (*q >= '0' && *q <= '9') { v = v * 10 + (*q - '0'); q++; }
                    u->propInt[idx] = sign * v; u->propBool[idx] = (u->propInt[idx] != 0);
                }
            }
        }
        p = lineEnd + 1;
    }
}

// ---------------------------------------------------------------------------
// unit creation / property interfaces
// ---------------------------------------------------------------------------
static const unit_property* propsForKind(int kind, int* count) {
    (void)kind;
    *count = (int)(sizeof(webview2_meta::kProps_WebView2Browser) / sizeof(unit_property));
    return webview2_meta::kProps_WebView2Browser;
}

static hunit_t __stdcall create_browser(byte_t* pAllData, std::int32_t nAllDataSize, dword_t dwStyle, handle_t hParentWnd,
    std::uint32_t uId, handle_t hMenu, std::int32_t x, std::int32_t y, std::int32_t cx, std::int32_t cy,
    dword_t dwWinFormId, dword_t dwUnitId, handle_t hDesignWnd, bool_t blInDesignMode) {
    (void)dwStyle; (void)hMenu; (void)hDesignWnd;
    if (!g_ownerThreadId) g_ownerThreadId = GetCurrentThreadId();
    wvTaskInitOwner();
    ensureClass();
    Unit* u = allocUnit();
    if (!u) return 0;
    u->formId = dwWinFormId; u->unitId = dwUnitId; u->design = blInDesignMode;
    for (int i = 0; i < EVENT_MASK_BITS / 32; i++) u->eventMask[i] = 0xFFFFFFFFu;
    u->x = x; u->y = y; u->cx = cx; u->cy = cy; u->seq = ++g_seq;
    int pc = 0; const unit_property* props = propsForKind(KIND_BROWSER, &pc);
    setupDefaults(u, props, pc);
    parseBlob(u, pAllData, nAllDataSize);

    HWND hwnd = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
        x, y, cx, cy, (HWND)hParentWnd, (HMENU)(UINT_PTR)uId, GetModuleHandleW(nullptr), u);
    u->hwnd = hwnd;
    u->handle.hwnd = hwnd; u->handle.owner = u;
    {
        hunit_t hu = 0; int fromHost = 0;
        if (g_notifySys) {
            notify_ret_t r = g_notifySys(NotifySys::NasCreateCwndObjectFromHwnd, (notify_param_t)(uintptr_t)hwnd, 0);
            if (r) { hu = (hunit_t)(uintptr_t)r; fromHost = 1; }
        }
        if (!hu) hu = (hunit_t)(uintptr_t)&u->handle;
        u->hunit = hu;
        if (g_notifySys && hu && fromHost) {
            HWND back = (HWND)(uintptr_t)g_notifySys(NotifySys::NasGetHwndOfCwndObject, (notify_param_t)hu, 0);
            if (back != hwnd) {
                char lb[200]; char* q = lb; q = appS(q, "[hunit] back mismatch hwnd="); q = appH(q, (unsigned long long)(uintptr_t)hwnd); q = appS(q, " back="); q = appH(q, (unsigned long long)(uintptr_t)back); *q = 0; logLine(lb);
            }
        }
    }
    char line[320]; char* p = line;
    p = appS(p, "[CreateUnit] slot="); p = appI(p, u->slot); p = appS(p, " rect="); p = appI(p, x); *p++ = ','; p = appI(p, y); *p++ = ','; p = appI(p, cx); *p++ = ','; p = appI(p, cy);
    p = appS(p, " form="); p = appI(p, (long long)u->formId); p = appS(p, " unit="); p = appI(p, (long long)u->unitId); p = appS(p, " design="); p = appI(p, blInDesignMode ? 1 : 0);
    p = appS(p, " hwnd="); p = appH(p, (unsigned long long)(uintptr_t)hwnd); p = appS(p, " hunit="); p = appH(p, (unsigned long long)u->hunit);
    *p = 0; logLine(line);
    if (!blInDesignMode) {
        copyA(u->pendingUrl, u->propStr[P_URL], 1024);
        SetTimer(hwnd, 11, 50, nullptr);
    } else if (u->propStr[P_URL][0]) {
        copyA(u->pendingUrl, u->propStr[P_URL], 1024);
        SetTimer(hwnd, 11, 50, nullptr);
    }
    return u->hunit;
}

static bool_t __stdcall prop_update_ui(hunit_t h, std::int32_t idx) {
    if (auto* u = findUnitByHunit(h)) {
        InvalidateRect(u->hwnd, nullptr, TRUE);
    }
    return TRUE;
}
static bool_t __stdcall dlg_init_customize(hunit_t h, std::int32_t idx, bool_t* mod, void* extra) { (void)h; (void)idx; (void)mod; (void)extra; return FALSE; }

static bool_t __stdcall notify_prop_changed(hunit_t h, std::int32_t rawIdx, unit_property_value* v, char** tip) {
    Unit* u = findUnitByHunit(h);
    int idx = u ? mapPropIndex(u, rawIdx) : -1;
    if (u && idx >= 8 && idx < u->propCount && v) {
        int k = u->propKind[idx];
        if (k == (int)PropertyKind::Int || k == (int)PropertyKind::PickSpecInt || k == (int)PropertyKind::PickInt || k == (int)PropertyKind::Color || k == (int)PropertyKind::ColorTrans || k == (int)PropertyKind::ColorBack)
            u->propInt[idx] = v->m_int;
        else if (k == (int)PropertyKind::Bool) u->propBool[idx] = v->m_bool;
        else if (k == (int)PropertyKind::Double) { (void)v->m_double; }
        else if (k == (int)PropertyKind::Text || k == (int)PropertyKind::PickText || k == (int)PropertyKind::EditPickText || k == (int)PropertyKind::FileName) {
            if (v->m_szText) copyA(u->propStr[idx], v->m_szText, 512);
        }
        wvApplyRuntimeProp(u, idx);
        InvalidateRect(u->hwnd, nullptr, TRUE);
    }
    (void)tip; return u && u->design ? TRUE : FALSE;
}
static bool_t __stdcall get_prop_data(hunit_t h, std::int32_t rawIdx, unit_property_value* out) {
    Unit* u = findUnitByHunit(h);
    if (!u || !out) return FALSE;
    zeroBytes(out, (unsigned)sizeof(*out));
    int idx = mapPropIndex(u, rawIdx);
    if (idx < 8 || idx >= u->propCount) return FALSE;
    int k = u->propKind[idx];
    if (k == (int)PropertyKind::Bool) out->m_bool = u->propBool[idx];
    else if (k == (int)PropertyKind::Text || k == (int)PropertyKind::PickText || k == (int)PropertyKind::EditPickText || k == (int)PropertyKind::FileName) out->m_szText = u->propStr[idx];
    else if (k == (int)PropertyKind::Color || k == (int)PropertyKind::ColorTrans || k == (int)PropertyKind::ColorBack) out->m_clr = (std::uint32_t)u->propInt[idx];
    else out->m_int = u->propInt[idx];
    return TRUE;
}
static handle_t __stdcall get_all_prop_data(hunit_t h) {
    Unit* u = findUnitByHunit(h);
    if (!u) return nullptr;
    const int cap = 16384;
    char* buf = (char*)GlobalAlloc(GPTR, (SIZE_T)cap);
    if (!buf) return nullptr;
    char* q = buf;
    q = appS(q, "WEBV2_1\n");
    for (int i = 8; i < u->propCount; i++) {
        int k = u->propKind[i];
        if (q - buf > cap - 64) break;
        q = appI(q, i); *q++ = '=';
        if (k == (int)PropertyKind::Bool) *q++ = u->propBool[i] ? '1' : '0';
        else if (k == (int)PropertyKind::Text || k == (int)PropertyKind::PickText || k == (int)PropertyKind::EditPickText) {
            for (const char* s = u->propStr[i]; *s && q - buf < cap - 8; s++) *q++ = *s;
        } else q = appI(q, u->propInt[i]);
        *q++ = '\n';
    }
    int len = (int)(q - buf);
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)len);
    if (hg) {
        void* dst = GlobalLock(hg);
        if (dst) { copyBytes(dst, buf, (unsigned)len); GlobalUnlock(hg); }
    }
    GlobalFree(buf);
    return (handle_t)hg;
}
static handle_t __stdcall get_icon_prop_data(byte_t* d, std::int32_t n) { (void)d; (void)n; return nullptr; }
static bool_t __stdcall is_need_this_key(hunit_t h, word_t key) { (void)h; (void)key; return FALSE; }
static handle_t __stdcall lang_cnv(byte_t* d, std::int32_t* n, void* fn, std::intptr_t param) { (void)d; (void)n; (void)fn; (void)param; return nullptr; }
static bool_t __stdcall msg_filter(void* msg) { (void)msg; return FALSE; }
static void* __stdcall get_notify_receiver() { return nullptr; }

static pfn_interface_t __stdcall getInterfaceCommon(InterfaceId id) {
    switch ((int)id) {
    case (int)InterfaceId::CreateUnit: return (pfn_interface_t)&create_browser;
    case (int)InterfaceId::PropertyUpdateUi: return (pfn_interface_t)&prop_update_ui;
    case (int)InterfaceId::DlgInitCustomizeData: return (pfn_interface_t)&dlg_init_customize;
    case (int)InterfaceId::NotifyPropertyChanged: return (pfn_interface_t)&notify_prop_changed;
    case (int)InterfaceId::GetAllPropertyData: return (pfn_interface_t)&get_all_prop_data;
    case (int)InterfaceId::GetPropertyData: return (pfn_interface_t)&get_prop_data;
    case (int)InterfaceId::GetIconPropertyData: return (pfn_interface_t)&get_icon_prop_data;
    case (int)InterfaceId::IsNeedThisKey: return (pfn_interface_t)&is_need_this_key;
    case (int)InterfaceId::LangCnv: return (pfn_interface_t)&lang_cnv;
    case (int)InterfaceId::MsgFilter: return (pfn_interface_t)&msg_filter;
    case (int)InterfaceId::GetNotifyReceiver: return (pfn_interface_t)&get_notify_receiver;
    }
    return nullptr;
}
extern "C" pfn_interface_t __stdcall webview2_GetInterface_WebView2Browser(InterfaceId id) { return getInterfaceCommon(id); }
