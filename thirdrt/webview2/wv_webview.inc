// wv_webview.inc - WebView2 environment, loader, browser lifecycle, settings
static ICoreWebView2Environment* g_env = nullptr;
static BOOL g_envReady = FALSE;
static BOOL g_envStarting = FALSE;
static wchar_t g_userDataDir[MAX_PATH * 2];
static wchar_t g_exeDir[MAX_PATH];
static HMODULE g_loader = nullptr;
typedef HRESULT (STDAPICALLTYPE *PFN_CreateEnv_t)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
typedef HRESULT (STDAPICALLTYPE *PFN_GetVer_t)(PCWSTR, LPWSTR*);
static PFN_CreateEnv_t g_pfnCreateEnv = nullptr;
static PFN_GetVer_t g_pfnGetVer = nullptr;
static char g_customDataDir[1024] = {0};
static char g_customArgs[1024] = {0};
static wchar_t g_installDir[MAX_PATH];

struct EnvOptionsExt : public ICoreWebView2EnvironmentOptions6 {
    LONG refs;
    BOOL enabled;
    EnvOptionsExt() : refs(1), enabled(TRUE) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(ICoreWebView2EnvironmentOptions6)) { *ppv = static_cast<ICoreWebView2EnvironmentOptions6*>(this); AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { LONG r = InterlockedDecrement(&refs); if (r <= 0) { refs = 1; return 0; } return (ULONG)r; }
    HRESULT STDMETHODCALLTYPE get_AreBrowserExtensionsEnabled(BOOL* value) override { if (!value) return E_POINTER; *value = enabled; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_AreBrowserExtensionsEnabled(BOOL value) override { enabled = value; return S_OK; }
};
struct EnvOptions : public ICoreWebView2EnvironmentOptions {
    LONG refs;
    EnvOptionsExt ext;
    wchar_t args[2048];
    wchar_t lang[64];
    wchar_t targetVer[64];
    BOOL allowSso;
    EnvOptions() : refs(1), allowSso(FALSE) { args[0] = 0; lang[0] = 0; copyW(targetVer, L"160.0.4443.33"); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(ICoreWebView2EnvironmentOptions)) { *ppv = static_cast<ICoreWebView2EnvironmentOptions*>(this); AddRef(); return S_OK; }
        if (riid == __uuidof(ICoreWebView2EnvironmentOptions6)) { *ppv = static_cast<ICoreWebView2EnvironmentOptions6*>(&ext); ext.AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { LONG r = InterlockedDecrement(&refs); if (r <= 0) { refs = 1; return 0; } return (ULONG)r; }
    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR* value) override {
        if (!value) return E_POINTER;
        int n = cLenW(args) + 1;
        LPWSTR p = (LPWSTR)CoTaskMemAlloc((SIZE_T)n * sizeof(wchar_t));
        if (!p) return E_OUTOFMEMORY;
        copyW(p, args); *value = p; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR value) override {
        int i = 0; if (value) for (; value[i] && i < 2047; i++) args[i] = value[i];
        args[i] = 0; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Language(LPWSTR* value) override {
        if (!value) return E_POINTER;
        int n = cLenW(lang) + 1;
        LPWSTR p = (LPWSTR)CoTaskMemAlloc((SIZE_T)n * sizeof(wchar_t));
        if (!p) return E_OUTOFMEMORY;
        copyW(p, lang); *value = p; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR value) override {
        int i = 0; if (value) for (; value[i] && i < 63; i++) lang[i] = value[i];
        lang[i] = 0; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR* value) override {
        if (!value) return E_POINTER;
        int n = cLenW(targetVer) + 1;
        LPWSTR p = (LPWSTR)CoTaskMemAlloc((SIZE_T)n * sizeof(wchar_t));
        if (!p) return E_OUTOFMEMORY;
        copyW(p, targetVer); *value = p; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR value) override {
        int i = 0; if (value) for (; value[i] && i < 63; i++) targetVer[i] = value[i];
        targetVer[i] = 0; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL* allow) override {
        if (!allow) return E_POINTER;
        *allow = allowSso; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL allow) override {
        allowSso = allow; return S_OK;
    }
};
static EnvOptions g_envOptions;
static bool g_envOptionsInit = false;

static void wvInitEnvHandler();
static ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* wvCurrentEnvHandler();
static ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* wvUnitEnvHandler(Unit* u);
static void wvCreateController(Unit* u);
static void wvStartUnitEnv(Unit* u);
static BOOL unitWantsCustomEnv(Unit* u);
static void ensureEvHandlers(Unit* u);
static void cdpCleanupUnit(Unit* u);

static BOOL strEq(const char* a, const char* b) {
    if (!a || !b) return FALSE;
    while (*a && *b) { if (*a != *b) return FALSE; a++; b++; }
    return *a == 0 && *b == 0;
}

static void createDirRecursive(const wchar_t* path) {
    if (!path || !path[0]) return;
    wchar_t buf[MAX_PATH * 2];
    int n = cLenW(path); if (n >= (int)(sizeof(buf) / sizeof(buf[0]))) return;
    copyW(buf, path);
    for (int i = 1; buf[i]; i++) {
        if (buf[i] == L'\\' || buf[i] == L'/') {
            wchar_t saved = buf[i]; buf[i] = 0;
            CreateDirectoryW(buf, nullptr);
            buf[i] = saved;
        }
    }
    CreateDirectoryW(buf, nullptr);
}

static BOOL findInstallDir(wchar_t* out, DWORD outChars) {
    const wchar_t* keys[2] = {
        L"Software\\Classes\\EasyMaxCore.EprojFile\\shell\\open\\command",
        L"Software\\Classes\\EasyMaxCore.FneFile\\shell\\open\\command",
    };
    HKEY roots[2] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };
    for (int r = 0; r < 2; r++) {
        for (int k = 0; k < 2; k++) {
            HKEY hk = nullptr;
            if (RegOpenKeyExW(roots[r], keys[k], 0, KEY_READ, &hk) != ERROR_SUCCESS || !hk) continue;
            wchar_t val[1024]; DWORD sz = sizeof(val); DWORD type = 0;
            LONG rc = RegQueryValueExW(hk, nullptr, nullptr, &type, (LPBYTE)val, &sz);
            RegCloseKey(hk);
            if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) continue;
            val[1023] = 0;
            wchar_t* p = val;
            while (*p == L' ' || *p == L'"') p++;
            wchar_t* end = p;
            while (*end && *end != L'"') end++;
            while (end > p && end[-1] != L'\\' && end[-1] != L'/') end--;
            int len = (int)(end - p);
            if (len <= 0 || (DWORD)len + 1 > outChars) continue;
            for (int i = 0; i < len; i++) out[i] = p[i];
            out[len] = 0;
            return TRUE;
        }
    }
    return FALSE;
}

static void initExeDirs() {
    if (g_exeDir[0]) return;
    wchar_t exe[MAX_PATH]; DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (n > 0) {
        int i = (int)n - 1;
        while (i > 0 && exe[i] != L'\\' && exe[i] != L'/') i--;
        exe[i + 1] = 0;
        copyW(g_exeDir, exe);
    } else { exe[0] = 0; g_exeDir[0] = 0; }
    if (!findInstallDir(g_installDir, MAX_PATH)) g_installDir[0] = 0;
}

#ifdef WEBVIEW2_STATIC_LOADER
static BOOL loadWebView2Loader() {
    if (g_pfnCreateEnv) return TRUE;
    initExeDirs();
    g_pfnCreateEnv = (PFN_CreateEnv_t)&CreateCoreWebView2EnvironmentWithOptions;
    g_pfnGetVer = (PFN_GetVer_t)&GetAvailableCoreWebView2BrowserVersionString;
    logLine("[wv2] loader ok (static)");
    return g_pfnCreateEnv != nullptr;
}
#else
static BOOL loadWebView2Loader() {
    if (g_pfnCreateEnv) return TRUE;
    initExeDirs();
    wchar_t cwd[MAX_PATH]; DWORD cn = GetCurrentDirectoryW(MAX_PATH, cwd);
    wchar_t path[MAX_PATH * 2];
    copyW(path, g_exeDir); catW(path, L"WebView2Loader.dll");
    g_loader = LoadLibraryW(path);
    if (!g_loader && cn > 0) { copyW(path, cwd); catW(path, L"\\WebView2Loader.dll"); g_loader = LoadLibraryW(path); }
    if (!g_loader && g_installDir[0]) {
        copyW(path, g_installDir);
        catW(path, sizeof(void*) == 8 ? L"libs\\webview2\\loader\\x64\\WebView2Loader.dll" : L"libs\\webview2\\loader\\x86\\WebView2Loader.dll");
        g_loader = LoadLibraryW(path);
        if (!g_loader) {
            copyW(path, g_installDir);
            catW(path, sizeof(void*) == 8 ? L"libs\\elmui\\loader\\x64\\WebView2Loader.dll" : L"libs\\elmui\\loader\\x86\\WebView2Loader.dll");
            g_loader = LoadLibraryW(path);
        }
    }
    if (!g_loader) g_loader = LoadLibraryW(L"WebView2Loader.dll");
    if (g_loader) {
        g_pfnCreateEnv = (PFN_CreateEnv_t)GetProcAddress(g_loader, "CreateCoreWebView2EnvironmentWithOptions");
        g_pfnGetVer = (PFN_GetVer_t)GetProcAddress(g_loader, "GetAvailableCoreWebView2BrowserVersionString");
    }
    logLine(g_pfnCreateEnv ? "[wv2] loader ok" : "[wv2] loader MISSING");
    return g_pfnCreateEnv != nullptr;
}

#endif

static void computeUserDataDir() {
    initExeDirs();
    if (g_customDataDir[0]) { u2w(g_customDataDir, g_userDataDir, (int)(sizeof(g_userDataDir) / sizeof(wchar_t))); }
    else {
        wchar_t base[MAX_PATH];
        DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
        if (n == 0 || n >= MAX_PATH) {
            DWORD tn = GetTempPathW(MAX_PATH, base);
            if (tn == 0) { copyW(base, L"C:\\"); }
        }
        copyW(g_userDataDir, base);
        if (g_userDataDir[cLenW(g_userDataDir) - 1] != L'\\') catW(g_userDataDir, L"\\");
        catW(g_userDataDir, L"EasyMaxWebView2\\");
        wchar_t exe[MAX_PATH]; DWORD en = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        if (en > 0) {
            wchar_t* name = exe + en; while (name > exe && name[-1] != L'\\' && name[-1] != L'/') name--;
            int dots = 0; for (const wchar_t* q = name; *q; q++) if (*q == L'.') dots++;
            if (dots > 0) {
                catW(g_userDataDir, name);
            } else {
                catW(g_userDataDir, name);
            }
        } else {
            catW(g_userDataDir, L"default");
        }
    }
    createDirRecursive(g_userDataDir);
}

static void wvEnsureEnv() {
    if (g_envReady || g_envStarting) return;
    if (!loadWebView2Loader()) return;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    computeUserDataDir();
    wvInitEnvHandler();
    g_envStarting = TRUE;
    char cb[MAX_PATH * 2]; w2u(g_userDataDir, cb, sizeof(cb));
    char line[600]; char* p = line; p = appS(p, "[wv2] CreateEnv dir="); p = appS(p, cb); *p = 0; logLine(line);
    ICoreWebView2EnvironmentOptions* opts = nullptr;
    if (g_customArgs[0]) {
        if (!g_envOptionsInit) { new (&g_envOptions) EnvOptions(); g_envOptionsInit = true; }
        wchar_t* wa = utf8Dup(g_customArgs);
        if (wa) { g_envOptions.put_AdditionalBrowserArguments(wa); GlobalFree(wa); }
        opts = &g_envOptions;
        char lb[1200]; char* q = lb; q = appS(q, "[wv2] env args="); q = appS(q, g_customArgs); *q = 0; logLine(lb);
    }
    HRESULT hr = g_pfnCreateEnv(nullptr, g_userDataDir, opts, wvCurrentEnvHandler());
    logHr("CreateEnv", hr);
    if (FAILED(hr)) { g_envStarting = FALSE; }
}

static BOOL unitWantsCustomEnv(Unit* u) {
    if (!u) return FALSE;
    if (u->cfgArgs[0]) return TRUE;
    if (u->cfgCacheMode == 1) return TRUE;
    if (advHasEnvArgs(u)) return TRUE;
    return FALSE;
}

static BOOL pathIsAbsoluteW(const wchar_t* p) {
    if (!p || !p[0]) return FALSE;
    if (p[0] == L'\\' && p[1] == L'\\') return TRUE;
    if (p[0] == L'/' && p[1] == L'/') return TRUE;
    return p[1] == L':';
}

static void wvStartUnitEnv(Unit* u) {
    if (!u || u->envCreating) return;
    if (!loadWebView2Loader()) return;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const int wcap = MAX_PATH * 2 + 64;
    wchar_t* wdir = (wchar_t*)GlobalAlloc(GPTR, (SIZE_T)wcap * sizeof(wchar_t));
    if (!wdir) return;
    if (u->cfgCacheMode == 1 && u->cfgCacheDir[0]) {
        wchar_t* raw = (wchar_t*)GlobalAlloc(GPTR, (SIZE_T)(MAX_PATH * 2) * sizeof(wchar_t));
        if (raw) {
            u2w(u->cfgCacheDir, raw, MAX_PATH * 2);
            if (pathIsAbsoluteW(raw)) copyW(wdir, raw);
            else {
                initExeDirs();
                copyW(wdir, g_exeDir);
                catW(wdir, raw);
            }
            GlobalFree(raw);
        }
        createDirRecursive(wdir);
    }
    if (!wdir[0]) {
        computeUserDataDir();
        copyW(wdir, g_userDataDir);
        wchar_t suffix[32];
        wsprintfW(suffix, L"\\profile_%d", u->slot);
        catW(wdir, suffix);
        createDirRecursive(wdir);
    }
    EnvOptions* opt = nullptr;
    char* effArgs = (char*)GlobalAlloc(GPTR, 1536);
    if (effArgs) {
        copyA(effArgs, u->cfgArgs, 1536);
        advAppendEnvArgs(u, effArgs, 1536);
    }
    if (effArgs && effArgs[0]) {
        opt = (EnvOptions*)GlobalAlloc(GPTR, (SIZE_T)sizeof(EnvOptions));
        if (opt) {
            new (opt) EnvOptions();
            wchar_t* wa = utf8Dup(effArgs);
            if (wa) { opt->put_AdditionalBrowserArguments(wa); GlobalFree(wa); }
        }
    }
    if (u->envOpts) { GlobalFree(u->envOpts); u->envOpts = nullptr; }
    if (u->env) { u->env->Release(); u->env = nullptr; }
    u->envReady = FALSE;
    u->envOpts = opt;
    char* cb = wideDup(wdir);
    SB line; sbInit(&line);
    sbApp(&line, "[wv2] CreateUnitEnv slot="); sbInt(&line, u->slot); sbApp(&line, " dir="); sbApp(&line, cb ? cb : "");
    if (effArgs && effArgs[0]) { sbApp(&line, " args="); sbApp(&line, effArgs); }
    logLine(line.p ? line.p : "");
    sbFree(&line);
    if (cb) GlobalFree(cb);
    if (effArgs) GlobalFree(effArgs);
    u->envGen++;
    u->envCreating = TRUE;
    HRESULT hr = g_pfnCreateEnv(nullptr, wdir, opt ? (ICoreWebView2EnvironmentOptions*)opt : nullptr, wvUnitEnvHandler(u));
    logHr("CreateUnitEnv", hr);
    GlobalFree(wdir);
    if (FAILED(hr)) {
        u->envCreating = FALSE;
        if (u->envOpts) { GlobalFree(u->envOpts); u->envOpts = nullptr; }
    }
}

static void wvApplySettings(Unit* u) {
    if (!u || !u->wv) return;
    ICoreWebView2Settings* st = nullptr;
    if (SUCCEEDED(u->wv->get_Settings(&st)) && st) {
        st->put_IsWebMessageEnabled(TRUE);
        st->put_IsScriptEnabled(TRUE);
        st->put_AreDefaultScriptDialogsEnabled(u->propBool[P_DIALOGS]);
        st->put_AreDevToolsEnabled(u->propBool[P_DEVTOOLS]);
        st->put_AreDefaultContextMenusEnabled(u->propBool[P_CTXMENU]);
        st->put_IsStatusBarEnabled(u->propBool[P_STATUSBAR]);
        st->put_IsZoomControlEnabled(u->propBool[P_ZOOMCTL]);
        st->put_IsBuiltInErrorPageEnabled(TRUE);
        ICoreWebView2Settings2* s2 = nullptr;
        if (SUCCEEDED(st->QueryInterface(__uuidof(ICoreWebView2Settings2), (void**)&s2)) && s2) {
            wchar_t* w = utf8Dup(u->userAgent);
            if (w) { s2->put_UserAgent(w); GlobalFree(w); }
            s2->Release();
        }
        ICoreWebView2Settings3* s3 = nullptr;
        if (SUCCEEDED(st->QueryInterface(__uuidof(ICoreWebView2Settings3), (void**)&s3)) && s3) { s3->put_AreBrowserAcceleratorKeysEnabled(u->cfgBrowserAccel); s3->Release(); }
        ICoreWebView2Settings4* s4 = nullptr;
        if (SUCCEEDED(st->QueryInterface(__uuidof(ICoreWebView2Settings4), (void**)&s4)) && s4) { s4->put_IsPasswordAutosaveEnabled(u->cfgPasswordAutosave); s4->put_IsGeneralAutofillEnabled(u->cfgAutofill); s4->Release(); }
        ICoreWebView2Settings5* s5 = nullptr;
        if (SUCCEEDED(st->QueryInterface(__uuidof(ICoreWebView2Settings5), (void**)&s5)) && s5) { s5->put_IsPinchZoomEnabled(u->cfgPinchZoom); s5->Release(); }
        ICoreWebView2Settings6* s6 = nullptr;
        if (SUCCEEDED(st->QueryInterface(__uuidof(ICoreWebView2Settings6), (void**)&s6)) && s6) { s6->put_IsSwipeNavigationEnabled(u->cfgSwipeNav); s6->Release(); }
        ICoreWebView2Settings7* s7 = nullptr;
        if (SUCCEEDED(st->QueryInterface(__uuidof(ICoreWebView2Settings7), (void**)&s7)) && s7) { s7->put_HiddenPdfToolbarItems((COREWEBVIEW2_PDF_TOOLBAR_ITEMS)u->cfgHiddenPdfToolbar); s7->Release(); }
        ICoreWebView2Settings8* s8 = nullptr;
        if (SUCCEEDED(st->QueryInterface(__uuidof(ICoreWebView2Settings8), (void**)&s8)) && s8) { s8->put_IsReputationCheckingRequired(u->cfgReputation); s8->Release(); }
        ICoreWebView2Settings9* s9 = nullptr;
        if (SUCCEEDED(st->QueryInterface(__uuidof(ICoreWebView2Settings9), (void**)&s9)) && s9) { s9->put_IsNonClientRegionSupportEnabled(u->cfgNonClient); s9->Release(); }
        st->Release();
    }
    if (u->ctrl) {
        int z = u->propInt[P_ZOOM]; if (z < 25) z = 25; if (z > 500) z = 500;
        u->ctrl->put_ZoomFactor((double)z / 100.0);
    }
    ICoreWebView2_8* w8 = nullptr;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_8), (void**)&w8)) && w8) {
        w8->put_IsMuted(u->propBool[P_MUTED]);
        w8->Release();
    }
}

static BOOL strStarts(const char* s, const char* pre) {
    if (!s || !pre) return FALSE;
    while (*pre) { if (*s != *pre) return FALSE; s++; pre++; }
    return TRUE;
}
static BOOL urlHasScheme(const char* s) {
    if (!s) return FALSE;
    if (strStarts(s, "about:") || strStarts(s, "data:") || strStarts(s, "file:") || strStarts(s, "javascript:") || strStarts(s, "blob:") || strStarts(s, "chrome:") || strStarts(s, "edge:") || strStarts(s, "mailto:")) return TRUE;
    for (const char* p = s; *p; p++) if (p[0] == ':' && p[1] == '/' && p[2] == '/') return TRUE;
    return FALSE;
}
static void normalizeUrl(const char* in, char* out, int cap) {
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!in) return;
    while (*in == ' ' || *in == '\t' || *in == '\r' || *in == '\n') in++;
    char tmp[1024];
    copyA(tmp, in, 1024);
    int n = cLenA(tmp);
    while (n > 0 && (tmp[n - 1] == ' ' || tmp[n - 1] == '\t' || tmp[n - 1] == '\r' || tmp[n - 1] == '\n')) tmp[--n] = 0;
    if (!tmp[0]) return;
    if (urlHasScheme(tmp)) { copyA(out, tmp, cap); return; }
    if (n >= 3 && tmp[1] == ':' && (tmp[2] == '\\' || tmp[2] == '/')) {
        copyA(out, "file:///", cap);
        for (int i = 0; i < n; i++) {
            char c = tmp[i]; if (c == '\\') c = '/';
            int l = cLenA(out); if (l < cap - 1) { out[l] = c; out[l + 1] = 0; } else break;
        }
        return;
    }
    BOOL local = strStarts(tmp, "localhost") || strStarts(tmp, "127.") || strStarts(tmp, "192.168.") || strStarts(tmp, "10.") || strStarts(tmp, "0.0.0.0") || strStarts(tmp, "[::1]");
    copyA(out, local ? "http://" : "https://", cap);
    catA(out, tmp, cap);
}

static BOOL wvNavigate(Unit* u, const char* url) {
    if (!u) return FALSE;
    char norm[1024];
    normalizeUrl(url, norm, 1024);
    if (!norm[0]) {
        if (u->ready && u->wv) { u->hasPage = FALSE; u->wv->Navigate(L"about:blank"); u->pendingUrl[0] = 0; if (u->design && u->hwnd) InvalidateRect(u->hwnd, nullptr, TRUE); }
        wvSetError(u, WV_ERR_INVALID_ARG, "Navigate", "empty or invalid url");
        return FALSE;
    }
    if (!u->ready || !u->wv) { copyA(u->pendingUrl, norm, 1024); return TRUE; }
    wchar_t* w = utf8Dup(norm);
    if (!w) return FALSE;
    HRESULT hr = u->wv->Navigate(w);
    GlobalFree(w);
    if (SUCCEEDED(hr)) { u->pendingUrl[0] = 0; u->hasPage = TRUE; }
    else { copyA(u->pendingUrl, norm, 1024); wvSetError(u, hr, "Navigate", "ICoreWebView2.Navigate failed"); }
    logHr("Navigate", hr);
    return SUCCEEDED(hr);
}

static BOOL wvLoadHtml(Unit* u, const char* html) {
    if (!u) return FALSE;
    if (!html) html = "";
    if (!u->ready || !u->wv) {
        if (u->pendingHtml) GlobalFree(u->pendingHtml);
        int n = cLenA(html);
        u->pendingHtml = (char*)GlobalAlloc(GPTR, (SIZE_T)(n + 1));
        if (u->pendingHtml) { for (int i = 0; i < n; i++) u->pendingHtml[i] = html[i]; u->pendingHtml[n] = 0; }
        return TRUE;
    }
    wchar_t* w = utf8Dup(html);
    if (!w) return FALSE;
    HRESULT hr = u->wv->NavigateToString(w);
    GlobalFree(w);
    if (SUCCEEDED(hr)) u->hasPage = TRUE;
    logHr("NavigateToString", hr);
    return SUCCEEDED(hr);
}

static void wvResizeUnit(Unit* u) {
    if (u && u->ctrl && u->hwnd) {
        RECT rc; GetClientRect(u->hwnd, &rc);
        u->ctrl->put_Bounds(rc);
    }
}

static void wvStopUnit(Unit* u) {
    if (!u) return;
    wvPrepareUnitClose(u);
    brFindReset(u);
    hostFreeUnit(u);
    cdpCleanupUnit(u);
    if (u->ready && !u->design && u->used) {
        uintptr_t objs[1] = { (uintptr_t)u }; int kinds[1] = { 3 };
        fireEventSyncEx(u, EV_CLOSING, 1, nullptr, nullptr, kinds, objs);
    }
    navMapClear(u);
    if (u->ctrl) {
        u->ctrl->Close();
        u->ctrl->Release();
        u->ctrl = nullptr;
    }
    if (u->wv) { u->wv->Release(); u->wv = nullptr; }
    if (u->env) { u->env->Release(); u->env = nullptr; }
    if (u->envOpts) { GlobalFree(u->envOpts); u->envOpts = nullptr; }
    u->envGen++;
    u->envReady = FALSE; u->envCreating = FALSE;
    if (u->pendingHtml) { GlobalFree(u->pendingHtml); u->pendingHtml = nullptr; }
    releaseUnitOwnedObjects(u);
    u->creating = FALSE; u->ready = FALSE; u->loading = FALSE; u->hasPage = FALSE;
    u->appBridgeInstalled = FALSE;
    u->curUrl[0] = 0; u->curTitle[0] = 0;
}

static void wvStartUnit(Unit* u) {
    if (!u) return;
    ensureEvHandlers(u);
    if (unitWantsCustomEnv(u)) {
        if (u->envReady) { wvCreateController(u); return; }
        if (!u->envCreating) wvStartUnitEnv(u);
        return;
    }
    if (u->env) { u->env->Release(); u->env = nullptr; }
    u->envReady = FALSE;
    wvEnsureEnv();
    if (g_envReady) wvCreateController(u);
}

static BOOL wvApplyConfigToUnit(Unit* u, BrowserConfigObj* c) {
    if (!u || !c) return FALSE;
    int newMode = c->cacheMode;
    if (newMode < 0) newMode = 0;
    if (newMode > 3) newMode = 3;
    int oldMode = u->cfgCacheMode;
    BOOL oldCustom = unitWantsCustomEnv(u);
    BOOL newCustom = (c->args[0] != 0) || (newMode == 1) || advHasEnvArgs(u);
    BOOL envChanged = FALSE;
    if (oldCustom != newCustom) envChanged = TRUE;
    else if (oldCustom) {
        if (!strEq(u->cfgCacheDir, c->cacheDir) || !strEq(u->cfgArgs, c->args)) envChanged = TRUE;
    }
    BOOL profileChanged = !strEq(u->cfgProfileName, c->profileName);
    BOOL ctrlRestart = envChanged || profileChanged || ((oldMode == 2) != (newMode == 2));
    BOOL wasActive = (u->ready || u->creating || u->envReady || u->envCreating);
    if (ctrlRestart && wasActive) {
        if (u->ready && u->curUrl[0]) copyA(u->pendingUrl, u->curUrl, 1024);
        wvStopUnit(u);
    }
    u->cfgCacheMode = newMode;
    copyA(u->cfgCacheDir, c->cacheDir, sizeof(u->cfgCacheDir));
    copyA(u->cfgArgs, c->args, sizeof(u->cfgArgs));
    copyA(u->cfgProfileName, c->profileName, sizeof(u->cfgProfileName));
    copyA(u->userTag, c->userTag, sizeof(u->userTag));
    copyA(u->extraData, c->extraData, sizeof(u->extraData));
    u->cfgDisableCache = (c->disableCache || newMode == 3) ? TRUE : FALSE;
    int z = c->zoom; if (z < 25) z = 25; if (z > 500) z = 500;
    u->propInt[P_ZOOM] = z;
    u->propBool[P_MUTED] = c->muted ? TRUE : FALSE;
    u->propBool[P_CTXMENU] = c->ctxMenu ? TRUE : FALSE;
    u->propBool[P_DEVTOOLS] = c->devtools ? TRUE : FALSE;
    u->propBool[P_ZOOMCTL] = c->zoomCtl ? TRUE : FALSE;
    u->propBool[P_STATUSBAR] = c->statusBar ? TRUE : FALSE;
    u->propBool[P_DIALOGS] = c->scriptDialogs ? TRUE : FALSE;
    copyA(u->propStr[P_NEWWIN], c->newWinMode[0] ? c->newWinMode : "当前窗口打开", sizeof(u->propStr[P_NEWWIN]));
    copyA(u->propStr[P_DLDIR], c->downloadDir, sizeof(u->propStr[P_DLDIR]));
    copyA(u->userAgent, c->userAgent, sizeof(u->userAgent));
    u->cfgBrowserAccel = c->browserAccel ? TRUE : FALSE;
    u->cfgPasswordAutosave = c->passwordAutosave ? TRUE : FALSE;
    u->cfgAutofill = c->autofill ? TRUE : FALSE;
    u->cfgPinchZoom = c->pinchZoom ? TRUE : FALSE;
    u->cfgSwipeNav = c->swipeNav ? TRUE : FALSE;
    u->cfgReputation = c->reputation ? TRUE : FALSE;
    u->cfgNonClient = c->nonClient ? TRUE : FALSE;
    u->cfgHiddenPdfToolbar = c->hiddenPdfToolbar;
    if (ctrlRestart && wasActive) {
        if (u->used && u->hwnd) wvStartUnit(u);
    } else if (u->ready && u->wv) {
        wvApplySettings(u);
        wvApplyCacheDisable(u);
    }
    return TRUE;
}

static void wvRestartUnit(Unit* u) {
    if (!u) return;
    BOOL active = (u->ready || u->creating || u->envReady || u->envCreating);
    if (!active) return;
    if (u->ready && u->curUrl[0]) copyA(u->pendingUrl, u->curUrl, 1024);
    wvStopUnit(u);
    if (u->used && u->hwnd) wvStartUnit(u);
}

static void wvOnTimerDeferred(Unit* u) {
    if (u && u->ready && u->pendingUrl[0]) wvNavigate(u, u->pendingUrl);
}

static void wvApplyRuntimeProp(Unit* u, int idx) {
    if (!u) return;
    if (u->design) {
        if (idx == P_URL) {
            copyA(u->pendingUrl, u->propStr[P_URL], 1024);
            if (u->ready) {
                if (u->propStr[P_URL][0]) wvNavigate(u, u->propStr[P_URL]);
                else { u->hasPage = FALSE; if (u->wv) u->wv->Navigate(L"about:blank"); if (u->hwnd) InvalidateRect(u->hwnd, nullptr, TRUE); }
            } else if (u->propStr[P_URL][0]) {
                if (u->hwnd) SetTimer(u->hwnd, 11, 50, nullptr);
            }
        }
        return;
    }
    if (idx == P_URL) {
        copyA(u->pendingUrl, u->propStr[P_URL], 1024);
        if (u->ready) wvNavigate(u, u->propStr[P_URL]);
        return;
    }
    if (!u->ready || !u->wv) return;
    switch (idx) {
    case P_ZOOM: {
        int z = u->propInt[P_ZOOM]; if (z < 25) z = 25; if (z > 500) z = 500; u->propInt[P_ZOOM] = z;
        if (u->ctrl) u->ctrl->put_ZoomFactor((double)z / 100.0);
        break;
    }
    case P_MUTED: {
        ICoreWebView2_8* w8 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_8), (void**)&w8)) && w8) { w8->put_IsMuted(u->propBool[P_MUTED]); w8->Release(); }
        break;
    }
    case P_CTXMENU: case P_DEVTOOLS: case P_ZOOMCTL: case P_STATUSBAR: case P_DIALOGS: {
        ICoreWebView2Settings* st = nullptr;
        if (SUCCEEDED(u->wv->get_Settings(&st)) && st) {
            if (idx == P_CTXMENU) st->put_AreDefaultContextMenusEnabled(u->propBool[idx]);
            else if (idx == P_DEVTOOLS) st->put_AreDevToolsEnabled(u->propBool[idx]);
            else if (idx == P_ZOOMCTL) st->put_IsZoomControlEnabled(u->propBool[idx]);
            else if (idx == P_STATUSBAR) st->put_IsStatusBarEnabled(u->propBool[idx]);
            else if (idx == P_DIALOGS) st->put_AreDefaultScriptDialogsEnabled(u->propBool[idx]);
            st->Release();
        }
        break;
    }
    default: break;
    }
}

static void wvShutdownAll() {
    for (int i = 0; i < g_units.cap(); i++) { Unit* u = g_units.at(i); if (u && u->used) wvStopUnit(u); }
    wvTaskShutdown();
    if (g_env) { g_env->Release(); g_env = nullptr; }
    g_envReady = FALSE; g_envStarting = FALSE;
    logLine("[wv2] shutdown");
}
