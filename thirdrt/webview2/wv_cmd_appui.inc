// wv_cmd_appui.inc - Vue/Web application shell facade (AppUI)
// Window control, JS RPC bridge, app loading and navigation policy.

static const char kAppBridgeScript[] = R"JS((function(){
if(window.epl&&window.epl.__bridge)return;
var pending={},listeners={},seq=0;
function post(m){try{window.chrome.webview.postMessage(m);}catch(e){}}
function apiRequest(method,params,options){
 var opt=(typeof options==='number')?{timeoutMs:options}:(options||{});
 var timeout=opt.timeoutMs||api.defaultTimeout||0;
 var id='r'+(++seq)+'_'+Date.now();
 var resolveFn,rejectFn;
 var promise=new Promise(function(res,rej){resolveFn=res;rejectFn=rej;});
 var entry={resolve:resolveFn,reject:rejectFn,timer:null,method:String(method||''),onProgress:opt.onProgress,chunks:null};
 if(timeout>0){entry.timer=setTimeout(function(){if(pending[id]){delete pending[id];entry.reject(new Error('epl invoke timeout: '+method));}},timeout);}
 pending[id]=entry;
 post({__epl_bridge:1,type:'invoke',id:id,method:entry.method,params:(typeof params==='undefined'?null:params)});
 return {id:id,method:entry.method,promise:promise,cancel:function(){api.cancel(id);}};
}
var api={__bridge:1,defaultTimeout:__EPL_DEFAULT_TIMEOUT__,
 invoke:function(method,params,timeoutMs){return apiRequest(method,params,timeoutMs).promise;},
 request:apiRequest,
 cancel:function(id){var p=pending[id];if(!p)return;var m=p.method;delete pending[id];if(p.timer)clearTimeout(p.timer);try{p.reject(new Error('epl invoke cancelled'));}catch(e){}post({__epl_bridge:1,type:'cancel',id:id,method:m});},
 send:function(method,params){post({__epl_bridge:1,type:'invoke',id:'',method:String(method||''),params:(typeof params==='undefined'?null:params)});},
 on:function(event,handler){if(typeof handler!=='function')return function(){};var list=listeners[event]||(listeners[event]=[]);list.push(handler);return function(){api.off(event,handler);};},
 off:function(event,handler){var list=listeners[event];if(!list)return;for(var i=list.length-1;i>=0;i--)if(list[i]===handler)list.splice(i,1);},
 beginDrag:function(){post({__epl_bridge:1,type:'drag'});},
 beginResize:function(edge){post({__epl_bridge:1,type:'resize',edge:String(edge||'')});},
 setMaxButtonRect:function(x,y,w,h){var s=(window.devicePixelRatio||1);post({__epl_bridge:1,type:'maxbtn',x:Math.round((x||0)*s),y:Math.round((y||0)*s),width:Math.round((w||0)*s),height:Math.round((h||0)*s)});},
 setEdgeResize:function(on){window.__eplEdgeResize=on?1:0;if(window.__eplInstallEdge)window.__eplInstallEdge(!!on);}
};
window.epl=api;
if(window.chrome&&window.chrome.webview&&window.chrome.webview.addEventListener){
 window.chrome.webview.addEventListener('message',function(ev){
  var d=ev&&ev.data;if(!d||typeof d!=='object'||d.__epl_bridge!==1)return;
  if(d.type==='response'){var p=pending[d.id];if(!p)return;delete pending[d.id];if(p.timer)clearTimeout(p.timer);if(d.ok)p.resolve(d.result);else p.reject(new Error(d.error||'epl invoke rejected'));}
  else if(d.type==='chunk'){var p=pending[d.id];if(!p)return;p.chunks=p.chunks||[];p.chunks.push(d.chunk||'');if(p.onProgress){try{p.onProgress({chunk:d.chunk||'',index:p.chunks.length-1,total:d.total});}catch(e){}}if(d.final){delete pending[d.id];if(p.timer)clearTimeout(p.timer);p.resolve(p.chunks.join(''));}}
  else if(d.type==='progress'){var p=pending[d.id];if(p&&p.onProgress){try{p.onProgress(d);}catch(e){}}var ls=listeners['progress'];if(ls){var arr=ls.slice();for(var i=0;i<arr.length;i++){try{arr[i](d);}catch(e){}}}var ls2=listeners['progress:'+d.id];if(ls2){var arr2=ls2.slice();for(var j=0;j<arr2.length;j++){try{arr2[j](d);}catch(e){}}}}
  else if(d.type==='event'){var ls=listeners[d.event];if(!ls)return;var arr=ls.slice();for(var i=0;i<arr.length;i++){try{arr[i](d.data);}catch(e){}}}
 });
}
})())JS";

static BOOL appHasText(const char* s, const char* sub) {
    if (!s || !sub || !sub[0]) return FALSE;
    int sl = cLenA(s), nl = cLenA(sub);
    if (nl > sl) return FALSE;
    for (int i = 0; i + nl <= sl; i++) {
        int j = 0; for (; j < nl; j++) if (s[i + j] != sub[j]) break;
        if (j == nl) return TRUE;
    }
    return FALSE;
}

static HWND appTopHwnd(Unit* u) {
    if (!u || !u->hwnd) return nullptr;
    HWND h = GetAncestor(u->hwnd, GA_ROOT);
    return h ? h : u->hwnd;
}

typedef LRESULT (CALLBACK *AppSubclassProc)(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
typedef BOOL (WINAPI *PfnSetWindowSubclass)(HWND, AppSubclassProc, UINT_PTR, DWORD_PTR);
typedef BOOL (WINAPI *PfnRemoveWindowSubclass)(HWND, AppSubclassProc, UINT_PTR);
typedef LRESULT (WINAPI *PfnDefSubclassProc)(HWND, UINT, WPARAM, LPARAM);

static PfnSetWindowSubclass g_appSetSubclass = nullptr;
static PfnRemoveWindowSubclass g_appRemoveSubclass = nullptr;
static PfnDefSubclassProc g_appDefSubclass = nullptr;
static BOOL g_appComctlChecked = FALSE;
static const UINT_PTR kAppRootSubclassId = 0x57563241;

static void appLoadComctl() {
    if (g_appComctlChecked) return;
    g_appComctlChecked = TRUE;
    HMODULE hm = GetModuleHandleW(L"comctl32.dll");
    if (!hm) hm = LoadLibraryW(L"comctl32.dll");
    if (!hm) return;
    g_appSetSubclass = (PfnSetWindowSubclass)(void*)GetProcAddress(hm, "SetWindowSubclass");
    g_appRemoveSubclass = (PfnRemoveWindowSubclass)(void*)GetProcAddress(hm, "RemoveWindowSubclass");
    g_appDefSubclass = (PfnDefSubclassProc)(void*)GetProcAddress(hm, "DefSubclassProc");
    if (!g_appSetSubclass || !g_appRemoveSubclass || !g_appDefSubclass) {
        g_appSetSubclass = nullptr; g_appRemoveSubclass = nullptr; g_appDefSubclass = nullptr;
    }
}

static Unit* appFindRootUnit(HWND root) {
    if (!root) return nullptr;
    for (int i = 0; i < g_units.cap(); i++) {
        Unit* v = g_units.at(i);
        if (v && v->used && v->appSubclassHwnd == root) return v;
    }
    return nullptr;
}

static LRESULT appCallRootOld(Unit* u, HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (u && u->appSubclassComctl && g_appDefSubclass) return g_appDefSubclass(h, msg, wp, lp);
    if (u && u->appSubclassOldProc) return CallWindowProcW((WNDPROC)u->appSubclassOldProc, h, msg, wp, lp);
    return DefWindowProcW(h, msg, wp, lp);
}

static void appAdjustMaximizedRect(HWND h, MINMAXINFO* mi) {
    if (!h || !mi) return;
    HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info; zeroBytes(&info, (unsigned)sizeof(info)); info.cbSize = sizeof(info);
    if (!mon || !GetMonitorInfoW(mon, &info)) return;
    mi->ptMaxPosition.x = info.rcWork.left - info.rcMonitor.left;
    mi->ptMaxPosition.y = info.rcWork.top - info.rcMonitor.top;
    mi->ptMaxSize.x = info.rcWork.right - info.rcWork.left;
    mi->ptMaxSize.y = info.rcWork.bottom - info.rcWork.top;
    mi->ptMaxTrackSize.x = mi->ptMaxSize.x;
    mi->ptMaxTrackSize.y = mi->ptMaxSize.y;
}

static void appSyncUnitToRoot(Unit* u, HWND root) {
    if (!u || !u->used || !u->hwnd || !root || u->design) return;
    if (!IsWindow(u->hwnd) || !IsWindow(root)) return;
    RECT cr; GetClientRect(root, &cr);
    int w = cr.right - cr.left, h = cr.bottom - cr.top;
    if (w <= 0 || h <= 0) return;
    POINT org; org.x = 0; org.y = 0;
    ClientToScreen(root, &org);
    RECT wr; GetWindowRect(u->hwnd, &wr);
    if (wr.left == org.x && wr.top == org.y && (wr.right - wr.left) == w && (wr.bottom - wr.top) == h) return;
    SetWindowPos(u->hwnd, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void appSyncRootUnits(HWND root) {
    if (!root) return;
    for (int i = 0; i < g_units.cap(); i++) {
        Unit* v = g_units.at(i);
        if (!v || !v->used || !v->hwnd || v->design || !v->appBorderless) continue;
        if (GetAncestor(v->hwnd, GA_ROOT) != root) continue;
        appSyncUnitToRoot(v, root);
    }
}

static void appBeginResizeUnit(Unit* u, const char* edge);
static void appShowTrayMenu(Unit* u, HWND h);
static BOOL appSendBridgeEvent(Unit* u, const char* eventName, const char* dataJson);
static BOOL appHandleRootShell(Unit* u, HWND h, UINT msg, WPARAM wp, LPARAM lp, LRESULT* outResult);
static void appSaveWindowStateIfConfigured(Unit* u, BOOL force);
static void appShellCleanup(Unit* u);
static void appInstallEdgeOverlay(Unit* u, BOOL on);
static int appGetDpi(HWND h);

static LRESULT appHandleRootMessage(Unit* u, HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    BOOL bl = u && u->appBorderless;
    LRESULT shellResult = 0;
    if (appHandleRootShell(u, h, msg, wp, lp, &shellResult)) return shellResult;
    if (bl && msg == WM_GETMINMAXINFO) {
        LRESULT r = appCallRootOld(u, h, msg, wp, lp);
        appAdjustMaximizedRect(h, (MINMAXINFO*)lp);
        return r;
    }
    if (bl && msg == WM_NCCALCSIZE) {
        RECT orig; orig.left = orig.top = orig.right = orig.bottom = 0;
        BOOL hasOrig = FALSE;
        if (lp) {
            if (wp) { orig = ((NCCALCSIZE_PARAMS*)lp)->rgrc[0]; hasOrig = TRUE; }
            else { orig = *(RECT*)lp; hasOrig = TRUE; }
        }
        LRESULT r = appCallRootOld(u, h, msg, wp, lp);
        MONITORINFO mi; zeroBytes(&mi, (unsigned)sizeof(mi)); mi.cbSize = sizeof(mi);
        BOOL haveWork = FALSE;
        if (IsZoomed(h)) {
            HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
            if (mon && GetMonitorInfoW(mon, &mi)) haveWork = TRUE;
        }
        if (wp && lp) {
            NCCALCSIZE_PARAMS* p = (NCCALCSIZE_PARAMS*)lp;
            if (haveWork) p->rgrc[0] = mi.rcWork;
            else if (hasOrig) p->rgrc[0] = orig;
            return 0;
        }
        if (!wp && lp) {
            RECT* rc = (RECT*)lp;
            if (haveWork) *rc = mi.rcWork;
            else if (hasOrig) *rc = orig;
            return 0;
        }
        return r;
    }
    LRESULT r = appCallRootOld(u, h, msg, wp, lp);
    if (msg == WM_DPICHANGED) {
        const RECT* sug = (const RECT*)lp;
        if (sug) SetWindowPos(h, nullptr, sug->left, sug->top, sug->right - sug->left, sug->bottom - sug->top, SWP_NOZORDER | SWP_NOACTIVATE);
        appSyncRootUnits(h);
        if (u && u->ready) { char db[64]; wsprintfA(db, "{\"dpi\":%d}", HIWORD(wp)); appSendBridgeEvent(u, "window.dpi", db); }
        return 0;
    }
    if (bl && msg == WM_SIZE) appSyncRootUnits(h);
    if (msg == WM_SIZE || msg == WM_MOVE || msg == WM_EXITSIZEMOVE) appSaveWindowStateIfConfigured(u, msg == WM_EXITSIZEMOVE);
    return r;
}

static LRESULT CALLBACK appRootSubclassProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
    (void)id; (void)ref;
    Unit* u = appFindRootUnit(h);
    if (!u) {
        if (g_appDefSubclass) return g_appDefSubclass(h, msg, wp, lp);
        return DefWindowProcW(h, msg, wp, lp);
    }
    return appHandleRootMessage(u, h, msg, wp, lp);
}

static LRESULT CALLBACK appRootFallbackProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    Unit* u = appFindRootUnit(h);
    if (!u) return DefWindowProcW(h, msg, wp, lp);
    return appHandleRootMessage(u, h, msg, wp, lp);
}

static void appRemoveRootSubclass(Unit* u) {
    if (!u || !u->appSubclassHwnd) return;
    HWND h = u->appSubclassHwnd;
    BOOL shared = FALSE;
    for (int i = 0; i < g_units.cap(); i++) {
        Unit* v = g_units.at(i);
        if (v && v != u && v->used && v->appSubclassHwnd == h) { shared = TRUE; break; }
    }
    if (!shared && IsWindow(h)) {
        if (u->appSubclassComctl && g_appRemoveSubclass) {
            g_appRemoveSubclass(h, appRootSubclassProc, kAppRootSubclassId);
        } else if (!u->appSubclassComctl && u->appSubclassOldProc) {
            if (GetWindowLongPtrW(h, GWLP_WNDPROC) == (LONG_PTR)appRootFallbackProc)
                SetWindowLongPtrW(h, GWLP_WNDPROC, u->appSubclassOldProc);
        }
    }
    u->appSubclassHwnd = nullptr;
    u->appSubclassOldProc = 0;
    u->appSubclassComctl = FALSE;
}

static void appInstallRootSubclass(Unit* u, HWND h) {
    if (!u || !h || u->appSubclassHwnd == h) return;
    if (u->appSubclassHwnd) appRemoveRootSubclass(u);
    for (int i = 0; i < g_units.cap(); i++) {
        Unit* v = g_units.at(i);
        if (v && v != u && v->used && v->appSubclassHwnd == h) {
            u->appSubclassHwnd = h;
            u->appSubclassOldProc = v->appSubclassOldProc;
            u->appSubclassComctl = v->appSubclassComctl;
            return;
        }
    }
    appLoadComctl();
    if (g_appSetSubclass) {
        if (g_appSetSubclass(h, appRootSubclassProc, kAppRootSubclassId, 0)) {
            u->appSubclassHwnd = h;
            u->appSubclassOldProc = 0;
            u->appSubclassComctl = TRUE;
            return;
        }
    }
    SetLastError(0);
    LONG_PTR old = SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)appRootFallbackProc);
    if (old || GetLastError() == 0) {
        u->appSubclassHwnd = h;
        u->appSubclassOldProc = old;
        u->appSubclassComctl = FALSE;
    }
}

static void appCleanupUnit(Unit* u) {
    if (!u) return;
    appShellCleanup(u);
    appRemoveRootSubclass(u);
}

static const char* appWindowStateName(HWND h) {
    if (!h) return "normal";
    if (IsIconic(h)) return "minimized";
    if (IsZoomed(h)) return "maximized";
    return "normal";
}

static BOOL appSendBridgeJson(Unit* u, const char* json) {
    if (!u || !u->ready || !u->wv || !json) return FALSE;
    wchar_t* w = utf8Dup(json);
    if (!w) return FALSE;
    HRESULT hr = u->wv->PostWebMessageAsJson(w);
    GlobalFree(w);
    return SUCCEEDED(hr);
}

static void appAppendJsonValue(SB* sb, const char* json, BOOL nullIfEmpty) {
    if (!sb) return;
    if (!json || !json[0]) {
        if (nullIfEmpty) sbApp(sb, "null");
        else { sbCh(sb, '"'); sbCh(sb, '"'); }
        return;
    }
    WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL;
    if (wParseJsonText(json, &v)) {
        wwriteJsonValue(sb, &v);
        wvalFree(&v);
    } else {
        sbCh(sb, '"'); sbJsonEsc(sb, json); sbCh(sb, '"');
    }
}

static BOOL appSendBridgeResponse(Unit* u, const char* id, BOOL ok, const char* resultJson, const char* errText) {
    SB sb; sbInit(&sb);
    sbApp(&sb, "{\"__epl_bridge\":1,\"type\":\"response\",\"id\":\"");
    sbJsonEsc(&sb, id ? id : ""); sbCh(&sb, '"');
    sbApp(&sb, ",\"ok\":"); sbApp(&sb, ok ? "true" : "false");
    if (ok) {
        sbApp(&sb, ",\"result\":"); appAppendJsonValue(&sb, resultJson, TRUE);
    } else {
        sbApp(&sb, ",\"error\":\""); sbJsonEsc(&sb, errText && errText[0] ? errText : "epl error"); sbCh(&sb, '"');
    }
    sbCh(&sb, '}');
    BOOL r = appSendBridgeJson(u, sb.p ? sb.p : "{}");
    sbFree(&sb);
    return r;
}

static BOOL appSendBridgeEvent(Unit* u, const char* eventName, const char* dataJson) {
    if (!eventName || !eventName[0]) return FALSE;
    SB sb; sbInit(&sb);
    sbApp(&sb, "{\"__epl_bridge\":1,\"type\":\"event\",\"event\":\"");
    sbJsonEsc(&sb, eventName); sbCh(&sb, '"');
    sbApp(&sb, ",\"data\":"); appAppendJsonValue(&sb, dataJson, TRUE); sbCh(&sb, '}');
    BOOL r = appSendBridgeJson(u, sb.p ? sb.p : "{}");
    sbFree(&sb);
    return r;
}

static BOOL appMethodAllowed(Unit* u, const char* method) {
    if (!u || !method || !method[0]) return FALSE;
    for (int i = 0; i < u->appMethodCount; i++) {
        if (strEq(u->appMethods[i], "*") || strEq(u->appMethods[i], method)) return TRUE;
    }
    return FALSE;
}

static BOOL appHandleBridgeMessage(Unit* u, const char* json) {
    if (!u || !json || !json[0]) return FALSE;
    if (appHasText(json, "__epl_dev")) {
        WValue droot; zeroBytes(&droot, (unsigned)sizeof(droot)); droot.type = WV_NULL;
        if (wParseJsonText(json, &droot) && droot.type == WV_MAP && droot.map) {
            char msg[1024], src[512]; msg[0] = src[0] = 0;
            ecoMapText(droot.map, "message", msg, sizeof(msg));
            ecoMapText(droot.map, "source", src, sizeof(src));
            int line = ecoMapInt(droot.map, "line", 0);
            fireBrowserText2Int(u, EV_APP_JS_ERROR, msg, src, line);
            wvalFree(&droot);
            return TRUE;
        }
        wvalFree(&droot);
    }
    if (!appHasText(json, "__epl_bridge")) return FALSE;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(json, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return FALSE; }
    WValue* br = wvCdpGet(root.map, "__epl_bridge");
    if (!br || !((br->type == WV_INT && br->i == 1) || (br->type == WV_BOOL && br->b) || (br->type == WV_TEXT && br->text && br->text[0] == '1'))) {
        wvalFree(&root); return FALSE;
    }
    WValue* tv = wvCdpGet(root.map, "type");
    const char* type = (tv && tv->type == WV_TEXT && tv->text) ? tv->text : "";
    if (strEq(type, "cancel")) {
        WValue* iv = wvCdpGet(root.map, "id");
        WValue* mv = wvCdpGet(root.map, "method");
        const char* id = (iv && iv->type == WV_TEXT && iv->text) ? iv->text : "";
        const char* method = (mv && mv->type == WV_TEXT && mv->text) ? mv->text : "";
        fireBrowserTextText(u, EV_JS_CANCEL, id, method);
    } else if (strEq(type, "resize")) {
        WValue* ev = wvCdpGet(root.map, "edge");
        appBeginResizeUnit(u, (ev && ev->type == WV_TEXT && ev->text) ? ev->text : "right");
    } else if (strEq(type, "maxbtn")) {
        u->appMaxBtnLeft = ecoMapInt(root.map, "x", 0);
        u->appMaxBtnTop = ecoMapInt(root.map, "y", 0);
        u->appMaxBtnWidth = ecoMapInt(root.map, "width", 0);
        u->appMaxBtnHeight = ecoMapInt(root.map, "height", 0);
        HWND h = appTopHwnd(u); if (h) appInstallRootSubclass(u, h);
    } else if (strEq(type, "drag")) {
        HWND h = appTopHwnd(u);
        if (h) { ReleaseCapture(); SendMessageW(h, WM_NCLBUTTONDOWN, HTCAPTION, 0); }
    } else if (strEq(type, "invoke")) {
        WValue* iv = wvCdpGet(root.map, "id");
        WValue* mv = wvCdpGet(root.map, "method");
        const char* id = (iv && iv->type == WV_TEXT && iv->text) ? iv->text : "";
        const char* method = (mv && mv->type == WV_TEXT && mv->text) ? mv->text : "";
        WValue* pv = wvCdpGet(root.map, "params");
        SB pj; sbInit(&pj);
        if (pv) wwriteJsonValue(&pj, pv); else sbApp(&pj, "null");
        if (appMethodAllowed(u, method)) {
            fireBrowserText3(u, EV_JS_CALL, id, method, pj.p ? pj.p : "null");
        } else {
            appSendBridgeResponse(u, id, FALSE, "", "method not registered");
        }
        sbFree(&pj);
    }
    wvalFree(&root);
    return TRUE;
}

static void appBuildBridgeScript(Unit* u, SB* out) {
    if (!out) return;
    const char* tok = "__EPL_DEFAULT_TIMEOUT__";
    int tl = cLenA(tok);
    const char* p = kAppBridgeScript;
    for (; *p; ) {
        BOOL hit = FALSE;
        if (*p == '_') { int j = 0; for (; j < tl; j++) if (p[j] != tok[j]) break; hit = (j == tl); }
        if (hit) { sbInt(out, u ? u->appInvokeTimeoutMs : 0); p += tl; }
        else sbCh(out, *p++);
    }
}
static BOOL appEnsureBridge(Unit* u) {
    if (!u || !u->ready || !u->wv) return FALSE;
    if (u->appBridgeInstalled) return TRUE;
    SB script; sbInit(&script); appBuildBridgeScript(u, &script);
    wchar_t* ws = utf8Dup(script.p ? script.p : "");
    sbFree(&script);
    if (!ws) return FALSE;
    WvCallContext* c = wvCtxCreate();
    if (!c) { GlobalFree(ws); return FALSE; }
    wvCtxAddRef(c);
    AddScriptHandler* h = wvHeapHandler<AddScriptHandler>(c);
    HRESULT hr = h ? u->wv->AddScriptToExecuteOnDocumentCreated(ws, h) : E_OUTOFMEMORY;
    if (h) h->Release();
    GlobalFree(ws);
    if (FAILED(hr)) {
        wvCtxRelease(c); wvCtxRelease(c);
        wvSetError(u, hr, "AppUI.InstallBridge", "inject bridge script failed");
        return FALSE;
    }
    BOOL done = wvCtxWait(c, 3000);
    BOOL ok = done && c->success;
    wvCtxRelease(c);
    if (!ok) { wvSetError(u, WV_ERR_TIMEOUT, "AppUI.InstallBridge", "wait bridge script creation timeout"); return FALSE; }
    u->appBridgeInstalled = TRUE;
    if (u->hasPage && u->wv) {
        SB script2; sbInit(&script2); appBuildBridgeScript(u, &script2);
        Task* t = startExecuteScript(u, script2.p ? script2.p : "", FALSE, FALSE);
        if (t) { pumpWait(t, 2000); taskFree(t); }
        sbFree(&script2);
    }
    return TRUE;
}

static void appApplyDefaultBackground(Unit* u) {
    if (!u || !u->appBgSet || !u->ctrl) return;
    ICoreWebView2Controller2* c2 = nullptr;
    if (SUCCEEDED(u->ctrl->QueryInterface(__uuidof(ICoreWebView2Controller2), (void**)&c2)) && c2) {
        COREWEBVIEW2_COLOR col;
        col.A = (BYTE)((u->appBgColor >> 24) & 0xFF);
        col.R = (BYTE)((u->appBgColor >> 16) & 0xFF);
        col.G = (BYTE)((u->appBgColor >> 8) & 0xFF);
        col.B = (BYTE)(u->appBgColor & 0xFF);
        c2->put_DefaultBackgroundColor(col);
        c2->Release();
    }
}

static BOOL appParseColor(const char* text, DWORD* out) {
    if (!text || !out) return FALSE;
    const char* p = text;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '#') p++;
    int n = cLenA(p);
    while (n > 0 && (p[n - 1] == ' ' || p[n - 1] == '\t' || p[n - 1] == '\r' || p[n - 1] == '\n')) n--;
    if (n != 6 && n != 8) return FALSE;
    DWORD v = 0;
    for (int i = 0; i < n; i++) {
        char c = p[i]; DWORD d;
        if (c >= '0' && c <= '9') d = (DWORD)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (DWORD)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (DWORD)(c - 'A' + 10);
        else return FALSE;
        v = (v << 4) | d;
    }
    if (n == 6) v |= 0xFF000000u;
    *out = v;
    return TRUE;
}

static BOOL appDwmSetDark(HWND h, BOOL dark) {
    typedef HRESULT (WINAPI *PFN_DwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);
    static HMODULE g_dwmMod = nullptr;
    static PFN_DwmSetWindowAttribute g_dwmSet = nullptr;
    if (!g_dwmSet) {
        g_dwmMod = LoadLibraryW(L"dwmapi.dll");
        if (g_dwmMod) g_dwmSet = (PFN_DwmSetWindowAttribute)GetProcAddress(g_dwmMod, "DwmSetWindowAttribute");
    }
    if (!g_dwmSet || !h) return FALSE;
    BOOL v = dark ? TRUE : FALSE;
    HRESULT hr = g_dwmSet(h, 20, &v, sizeof(v));
    if (FAILED(hr)) hr = g_dwmSet(h, 19, &v, sizeof(v));
    return SUCCEEDED(hr);
}

static BOOL appUrlHost(const char* url, char* host, int cap) {
    if (host && cap > 0) host[0] = 0;
    if (!url || !host || cap <= 0) return FALSE;
    const char* p = url;
    while (*p == ' ') p++;
    const char* sep = nullptr;
    for (const char* q = p; q[0] && q[1] && q[2]; q++) {
        if (q[0] == ':' && q[1] == '/' && q[2] == '/') { sep = q + 3; break; }
    }
    if (!sep) return FALSE;
    int sl = (int)(sep - p);
    if (!((sl == 4 && (p[0] == 'h' || p[0] == 'H') && (p[1] == 't' || p[1] == 'T') && (p[2] == 't' || p[2] == 'T') && (p[3] == 'p' || p[3] == 'P')) ||
          (sl == 5 && (p[0] == 'h' || p[0] == 'H') && (p[1] == 't' || p[1] == 'T') && (p[2] == 't' || p[2] == 'T') && (p[3] == 'p' || p[3] == 'P') && (p[4] == 's' || p[4] == 'S')))) return FALSE;
    const char* e = sep;
    while (*e && *e != '/' && *e != '?' && *e != '#' && *e != ':') e++;
    int n = (int)(e - sep);
    if (n <= 0 || n >= cap) return FALSE;
    for (int i = 0; i < n; i++) host[i] = sep[i];
    host[n] = 0;
    return TRUE;
}

static BOOL appDomainTokenMatch(const char* allow, const char* host) {
    if (!allow || !allow[0] || !host || !host[0]) return FALSE;
    if (strEq(allow, "*")) return TRUE;
    if (allow[0] == '*' && allow[1] == '.') {
        const char* suf = allow + 2;
        int hl = cLenA(host), sl = cLenA(suf);
        if (hl <= sl) return FALSE;
        const char* tail = host + (hl - sl);
        return strEqI(tail, suf);
    }
    return strEqI(allow, host);
}

static int appCheckNavigationPolicy(Unit* u, const char* url) {
    if (!u || !u->appAllowDomains[0] || !url || !url[0]) return 0;
    char host[256];
    if (!appUrlHost(url, host, sizeof(host))) return 0;
    const char* p = u->appAllowDomains;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',' || *p == ';') p++;
        if (!*p) break;
        const char* st = p;
        while (*p && *p != ',' && *p != ';' && *p != '\r' && *p != '\n' && *p != ' ' && *p != '\t') p++;
        int n = (int)(p - st);
        if (n > 0) {
            char tok[128]; if (n > 127) n = 127;
            for (int i = 0; i < n; i++) tok[i] = st[i]; tok[n] = 0;
            if (appDomainTokenMatch(tok, host)) return 0;
        }
    }
    return u->appExternalOpen ? 2 : 1;
}

// ---- Browser method ----
extern "C" void __cdecl webview2_fnBrGetAppUI(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)u);
}

// ---- AppUI lifecycle ----
extern "C" void __cdecl webview2_fn_AppUICtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_AppUIDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; (void)argc; (void)args; }
extern "C" void __cdecl webview2_fn_AppUICopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (s) d[0] = s[0];
}

// ---- App loading / JS bridge ----
extern "C" void __cdecl webview2_fnUiInstallBridge(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    setRetBool(ret, u && appEnsureBridge(u));
}
extern "C" void __cdecl webview2_fnUiRegisterMethod(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    const char* name = mArgText(argc, args, 0);
    if (!u || !name || !name[0]) { setRetBool(ret, FALSE); return; }
    for (int i = 0; i < u->appMethodCount; i++) if (strEq(u->appMethods[i], name)) { setRetBool(ret, TRUE); return; }
    if (u->appMethodCount >= 16) { setRetBool(ret, FALSE); return; }
    copyA(u->appMethods[u->appMethodCount], name, 64);
    u->appMethodCount++;
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiUnregisterMethod(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    const char* name = mArgText(argc, args, 0);
    if (!u || !name) { setRetBool(ret, FALSE); return; }
    for (int i = 0; i < u->appMethodCount; i++) {
        if (strEq(u->appMethods[i], name)) {
            for (int j = i + 1; j < u->appMethodCount; j++) copyA(u->appMethods[j - 1], u->appMethods[j], 64);
            u->appMethodCount--;
            setRetBool(ret, TRUE);
            return;
        }
    }
    setRetBool(ret, FALSE);
}
extern "C" void __cdecl webview2_fnUiGetMethodsJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    SB sb; sbInit(&sb); sbCh(&sb, '[');
    if (u) {
        for (int i = 0; i < u->appMethodCount; i++) {
            if (i) sbCh(&sb, ',');
            sbCh(&sb, '"'); sbJsonEsc(&sb, u->appMethods[i]); sbCh(&sb, '"');
        }
    }
    sbCh(&sb, ']');
    setRetText(ret, sb.p ? sb.p : "[]");
    sbFree(&sb);
}
extern "C" void __cdecl webview2_fnUiReplyJS(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, appSendBridgeResponse(u, mArgText(argc, args, 0), mArgBool(argc, args, 1), mArgText(argc, args, 2), mArgText(argc, args, 3)));
}
extern "C" void __cdecl webview2_fnUiPushEvent(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, appSendBridgeEvent(u, mArgText(argc, args, 0), mArgText(argc, args, 1)));
}
extern "C" void __cdecl webview2_fnUiLoadApp(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    const char* folder = mArgText(argc, args, 0);
    const char* domain = mArgText(argc, args, 1);
    const char* entry = mArgText(argc, args, 2);
    if (!folder || !folder[0]) { setRetBool(ret, FALSE); return; }
    if (!domain || !domain[0]) domain = "app.local";
    if (!entry || !entry[0]) entry = "index.html";
    while (*entry == '/') entry++;
    ICoreWebView2_3* w3 = nullptr; BOOL mapped = FALSE;
    if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_3), (void**)&w3)) && w3) {
        wchar_t* wh = utf8Dup(domain);
        wchar_t* wf = utf8Dup(folder);
        if (wh && wf) mapped = SUCCEEDED(w3->SetVirtualHostNameToFolderMapping(wh, wf, COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW));
        if (wh) GlobalFree(wh); if (wf) GlobalFree(wf);
        w3->Release();
    }
    if (!mapped) { setRetBool(ret, FALSE); return; }
    copyA(u->appDomain, domain, sizeof(u->appDomain));
    copyA(u->appEntry, entry, sizeof(u->appEntry));
    copyA(u->appFolder, folder, sizeof(u->appFolder));
    BOOL bridgeOk = appEnsureBridge(u);
    SB url; sbInit(&url);
    sbApp(&url, "http://"); sbApp(&url, domain); sbCh(&url, '/'); sbApp(&url, entry);
    BOOL navOk = wvNavigate(u, url.p ? url.p : "");
    sbFree(&url);
    setRetBool(ret, bridgeOk && navOk);
}
extern "C" void __cdecl webview2_fnUiOpenDevUrl(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    const char* url = mArgText(argc, args, 0);
    if (!u || !u->ready || !url || !url[0]) { setRetBool(ret, FALSE); return; }
    BOOL bridgeOk = appEnsureBridge(u);
    BOOL navOk = wvNavigate(u, url);
    setRetBool(ret, bridgeOk && navOk);
}

// ---- Window controls ----
extern "C" void __cdecl webview2_fnUiBeginDrag(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    if (!h) { setRetBool(ret, FALSE); return; }
    ReleaseCapture();
    SendMessageW(h, WM_NCLBUTTONDOWN, HTCAPTION, 0);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiMinimize(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    if (!h) { setRetBool(ret, FALSE); return; }
    ShowWindow(h, SW_MINIMIZE); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiMaximize(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    if (!h) { setRetBool(ret, FALSE); return; }
    ShowWindow(h, SW_MAXIMIZE); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiRestore(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    if (!h) { setRetBool(ret, FALSE); return; }
    ShowWindow(h, SW_RESTORE); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiClose(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    if (!h) { setRetBool(ret, FALSE); return; }
    appSaveWindowStateIfConfigured(u, TRUE);
    setRetBool(ret, PostMessageW(h, WM_CLOSE, 0, 0) ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnUiSetTopmost(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    if (!h) { setRetBool(ret, FALSE); return; }
    BOOL on = mArgBool(argc, args, 0);
    setRetBool(ret, SetWindowPos(h, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE) ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnUiIsTopmost(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    BOOL top = FALSE;
    if (h) top = (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) ? TRUE : FALSE;
    setRetBool(ret, top);
}
extern "C" void __cdecl webview2_fnUiGetWindowState(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    setRetText(ret, appWindowStateName(h));
}
extern "C" void __cdecl webview2_fnUiGetRectJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    RECT rc; rc.left = rc.top = rc.right = rc.bottom = 0;
    if (h) GetWindowRect(h, &rc);
    SB sb; sbInit(&sb);
    sbApp(&sb, "{\"x\":"); sbInt(&sb, (int)rc.left);
    sbApp(&sb, ",\"y\":"); sbInt(&sb, (int)rc.top);
    sbApp(&sb, ",\"width\":"); sbInt(&sb, (int)(rc.right - rc.left));
    sbApp(&sb, ",\"height\":"); sbInt(&sb, (int)(rc.bottom - rc.top));
    sbApp(&sb, ",\"state\":\""); sbApp(&sb, appWindowStateName(h)); sbApp(&sb, "\"}");
    setRetText(ret, sb.p ? sb.p : "{}");
    sbFree(&sb);
}
extern "C" void __cdecl webview2_fnUiSetRect(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    if (!h) { setRetBool(ret, FALSE); return; }
    int x = mArgInt(argc, args, 0), y = mArgInt(argc, args, 1);
    int w = mArgInt(argc, args, 2), hgt = mArgInt(argc, args, 3);
    if (w <= 0 || hgt <= 0) { setRetBool(ret, FALSE); return; }
    if (IsIconic(h) || IsZoomed(h)) ShowWindow(h, SW_RESTORE);
    setRetBool(ret, MoveWindow(h, x, y, w, hgt, TRUE) ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnUiCenter(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    if (!h) { setRetBool(ret, FALSE); return; }
    MONITORINFO mi; zeroBytes(&mi, (unsigned)sizeof(mi)); mi.cbSize = sizeof(mi);
    HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
    RECT work; if (mon && GetMonitorInfoW(mon, &mi)) work = mi.rcWork;
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    RECT rc; GetWindowRect(h, &rc);
    int w = rc.right - rc.left, hgt = rc.bottom - rc.top;
    int workW = work.right - work.left, workH = work.bottom - work.top;
    if (w > workW) w = workW;
    if (hgt > workH) hgt = workH;
    int x = work.left + (workW - w) / 2;
    int y = work.top + (workH - hgt) / 2;
    if (IsIconic(h) || IsZoomed(h)) ShowWindow(h, SW_RESTORE);
    setRetBool(ret, SetWindowPos(h, nullptr, x, y, w, hgt, SWP_NOZORDER | SWP_NOACTIVATE) ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnUiSetBorderless(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    if (!u || !h) { setRetBool(ret, FALSE); return; }
    BOOL on = mArgBool(argc, args, 0);
    if (!u->appStyleSaved) {
        u->appOrigStyle = GetWindowLongPtrW(h, GWL_STYLE);
        u->appOrigExStyle = GetWindowLongPtrW(h, GWL_EXSTYLE);
        u->appStyleSaved = TRUE;
    }
    if (on) {
        LONG_PTR st = u->appOrigStyle;
        st &= ~(LONG_PTR)(WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_BORDER | WS_DLGFRAME);
        st |= (LONG_PTR)(WS_POPUP | WS_THICKFRAME | WS_VISIBLE | WS_CLIPCHILDREN);
        SetWindowLongPtrW(h, GWL_STYLE, st);
        SetWindowLongPtrW(h, GWL_EXSTYLE, u->appOrigExStyle | WS_EX_APPWINDOW);
        u->appBorderless = TRUE;
        u->appEdgeResize = TRUE;
        appInstallRootSubclass(u, h);
        SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        appSyncUnitToRoot(u, h);
        appInstallEdgeOverlay(u, TRUE);
    } else {
        appRemoveRootSubclass(u);
        SetWindowLongPtrW(h, GWL_STYLE, u->appOrigStyle);
        SetWindowLongPtrW(h, GWL_EXSTYLE, u->appOrigExStyle);
        u->appBorderless = FALSE;
        appInstallEdgeOverlay(u, FALSE);
        SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        appSyncUnitToRoot(u, h);
    }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiSetDarkTitlebar(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    if (!h) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, appDwmSetDark(h, mArgBool(argc, args, 0)));
}
extern "C" void __cdecl webview2_fnUiSetBackground(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    DWORD col = 0;
    if (!appParseColor(mArgText(argc, args, 0), &col)) { setRetBool(ret, FALSE); return; }
    u->appBgColor = col; u->appBgSet = TRUE;
    appApplyDefaultBackground(u);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiSetTheme(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    int mode = mArgInt(argc, args, 0); if (mode < 0) mode = 0; if (mode > 2) mode = 2;
    BOOL ok = FALSE;
    if (u->ready && u->wv) {
        ICoreWebView2_13* w13 = nullptr;
        if (SUCCEEDED(u->wv->QueryInterface(__uuidof(ICoreWebView2_13), (void**)&w13)) && w13) {
            ICoreWebView2Profile* p = nullptr;
            if (SUCCEEDED(w13->get_Profile(&p)) && p) {
                ok = SUCCEEDED(p->put_PreferredColorScheme((COREWEBVIEW2_PREFERRED_COLOR_SCHEME)mode));
                p->Release();
            }
            w13->Release();
        }
    }
    HWND h = appTopHwnd(u);
    if (h) { BOOL darkOk = appDwmSetDark(h, mode == 2); if (darkOk) ok = TRUE; }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUiSetAllowDomains(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    copyA(u->appAllowDomains, mArgText(argc, args, 0), sizeof(u->appAllowDomains));
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiGetAllowDomains(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); setRetText(ret, u ? u->appAllowDomains : "");
}
extern "C" void __cdecl webview2_fnUiSetExternalOpen(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    u->appExternalOpen = mArgBool(argc, args, 0); setRetBool(ret, TRUE);
}

// ===========================================================================
// AppUI ecosystem: dev mode, SDK generation, streaming RPC, system integration,
// edge resize, DPI, window state persistence, multi-window messaging
// ===========================================================================
#ifndef HTMAXBUTTON
#define HTMAXBUTTON 9
#endif
static const char kEdgeOverlayScript[] = R"JS((function(){
if(!window.__eplInstallEdge){
 window.__eplInstallEdge=function(on){
  try{
   var old=document.querySelectorAll('[data-wv-edge]');
   for(var i=0;i<old.length;i++){try{old[i].remove();}catch(e){}}
   if(!on)return;
   function add(edge,css){
    var d=document.createElement('div');d.setAttribute('data-wv-edge',edge);d.style.cssText='position:fixed;z-index:2147483646;background:transparent;'+css;
    d.addEventListener('pointerdown',function(e){e.preventDefault();e.stopPropagation();try{if(window.epl&&window.epl.beginResize)window.epl.beginResize(edge);else if(window.chrome&&window.chrome.webview)window.chrome.webview.postMessage({__epl_bridge:1,type:'resize',edge:edge});}catch(_e){}},true);
    (document.documentElement||document.body).appendChild(d);
   }
   add('top','left:6px;right:6px;top:0;height:5px;cursor:ns-resize');
   add('bottom','left:6px;right:6px;bottom:0;height:5px;cursor:ns-resize');
   add('left','top:6px;bottom:6px;left:0;width:5px;cursor:ew-resize');
   add('right','top:6px;bottom:6px;right:0;width:5px;cursor:ew-resize');
   add('topleft','left:0;top:0;width:6px;height:6px;cursor:nwse-resize');
   add('topright','right:0;top:0;width:6px;height:6px;cursor:nesw-resize');
   add('bottomleft','left:0;bottom:0;width:6px;height:6px;cursor:nesw-resize');
   add('bottomright','right:0;bottom:0;width:12px;height:12px;cursor:nwse-resize');
  }catch(e){}
 };
}
if(window.__eplEdgeResize!==0)window.__eplInstallEdge(true);
})())JS";
static const char kDevOverlayScript[] = R"JS((function(){
if(window.__wvDevOverlay)return;window.__wvDevOverlay=1;
function send(type,msg,src,line){try{window.chrome.webview.postMessage({__epl_dev:1,type:type,message:String(msg||''),source:String(src||''),line:line|0});}catch(e){}}
function show(msg,where){try{var id='__wvDevOverlayBox';var old=document.getElementById(id);if(old)old.remove();var d=document.createElement('div');d.id=id;d.style.cssText='position:fixed;left:12px;right:12px;bottom:12px;z-index:2147483647;background:#7f1d1d;color:#fff;font:12px/1.5 Consolas,monospace;padding:10px 36px 10px 12px;border-radius:8px;box-shadow:0 8px 24px rgba(0,0,0,.35);white-space:pre-wrap;max-height:40vh;overflow:auto';d.textContent='[页面错误] '+String(msg||'Unknown error')+(where?'\n'+where:'');var b=document.createElement('button');b.textContent='×';b.style.cssText='position:absolute;right:8px;top:6px;background:transparent;border:0;color:#fff;font-size:18px;cursor:pointer';b.onclick=function(){d.remove();};d.appendChild(b);(document.body||document.documentElement).appendChild(d);}catch(e){}}
window.addEventListener('error',function(e){var m=(e&&e.message)||'Script error';var src=(e&&e.filename)||'';var ln=(e&&e.lineno)||0;send('error',m,src,ln);show(m,src+(ln?':'+ln:''));});
window.addEventListener('unhandledrejection',function(e){var r=e&&e.reason;var m=(r&&(r.stack||r.message))||String(r);send('rejection',m,'',0);show(m,'UnhandledPromiseRejection');});
})())JS";

static int appGetDpi(HWND h) {
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        typedef UINT (WINAPI *PfnGetDpiForWindow)(HWND);
        PfnGetDpiForWindow fn = (PfnGetDpiForWindow)(void*)GetProcAddress(u32, "GetDpiForWindow");
        if (fn && h) { UINT d = fn(h); if (d > 0) return (int)d; }
    }
    HDC dc = GetDC(h);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(h, dc);
    return dpi > 0 ? dpi : 96;
}
static void appBeginResizeUnit(Unit* u, const char* edge) {
    HWND h = appTopHwnd(u);
    if (!u || !h || IsZoomed(h)) return;
    int ht = HTRIGHT;
    if (strEq(edge, "left")) ht = HTLEFT;
    else if (strEq(edge, "right")) ht = HTRIGHT;
    else if (strEq(edge, "top")) ht = HTTOP;
    else if (strEq(edge, "bottom")) ht = HTBOTTOM;
    else if (strEq(edge, "topleft")) ht = HTTOPLEFT;
    else if (strEq(edge, "topright")) ht = HTTOPRIGHT;
    else if (strEq(edge, "bottomleft")) ht = HTBOTTOMLEFT;
    else if (strEq(edge, "bottomright")) ht = HTBOTTOMRIGHT;
    else return;
    ReleaseCapture();
    SendMessageW(h, WM_NCLBUTTONDOWN, (WPARAM)ht, 0);
}
static void appShowTrayMenu(Unit* u, HWND h) {
    if (!u || !h || !u->appTrayMenu[0]) return;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(u->appTrayMenu, &root)) { wvalFree(&root); return; }
    HMENU menu = CreatePopupMenu();
    if (!menu) { wvalFree(&root); return; }
    if (root.type == WV_LIST && root.list) {
        for (int i = 0; i < root.list->count; i++) {
            WValue* it = &root.list->items[i];
            if (it->type == WV_TEXT) {
                wchar_t* w = utf8Dup(it->text ? it->text : ""); if (w) { AppendMenuW(menu, MF_STRING, (UINT_PTR)(i + 1), w); GlobalFree(w); }
                continue;
            }
            if (it->type != WV_MAP || !it->map) continue;
            char label[256]; label[0] = 0;
            ecoMapText(it->map, "label", label, sizeof(label));
            BOOL sep = ecoMapBool(it->map, "separator", FALSE);
            if (!label[0]) { copyA(label, "-", sizeof(label)); }
            if (sep || strEq(label, "-")) { AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); continue; }
            int id = ecoMapInt(it->map, "id", i + 1);
            BOOL en = ecoMapBool(it->map, "enabled", TRUE);
            BOOL checked = ecoMapBool(it->map, "checked", FALSE);
            wchar_t* w = utf8Dup(label); if (!w) continue;
            UINT flags = MF_STRING | (en ? 0 : MF_GRAYED) | (checked ? MF_CHECKED : 0);
            AppendMenuW(menu, flags, (UINT_PTR)(id > 0 ? id : (i + 1)), w);
            GlobalFree(w);
        }
    }
    wvalFree(&root);
    POINT pt; GetCursorPos(&pt);
    SetForegroundWindow(h);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_BOTTOMALIGN, pt.x, pt.y, 0, h, nullptr);
    DestroyMenu(menu);
    PostMessageW(h, WM_NULL, 0, 0);
    if (cmd > 0) fireBrowserTextIntEv(u, EV_TRAY, "command", cmd);
}
static BOOL appHandleRootShell(Unit* u, HWND h, UINT msg, WPARAM wp, LPARAM lp, LRESULT* outResult) {
    if (!u || !h) return FALSE;
    if (msg == WM_APP + 30) {
        int ev = (int)lp;
        if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) appShowTrayMenu(u, h);
        else if (ev == WM_LBUTTONDBLCLK) fireBrowserTextIntEv(u, EV_TRAY, "dblclick", 0);
        else if (ev == WM_LBUTTONUP) fireBrowserTextIntEv(u, EV_TRAY, "click", 0);
        if (outResult) *outResult = 0;
        return TRUE;
    }
    if (msg == WM_HOTKEY) {
        fireBrowserInt(u, EV_HOTKEY, (long long)wp);
        if (outResult) *outResult = 0;
        return TRUE;
    }
    if (msg == WM_COPYDATA) {
        COPYDATASTRUCT* cds = (COPYDATASTRUCT*)lp;
        if (cds && cds->dwData == 0x57564344 && cds->lpData && cds->cbData > 0) {
            char* s = (char*)GlobalAlloc(GPTR, (SIZE_T)cds->cbData + 1);
            if (s) { copyBytes(s, cds->lpData, (unsigned)cds->cbData); s[cds->cbData] = 0; fireBrowserText(u, EV_SINGLE_INSTANCE, s); GlobalFree(s); }
        }
        if (outResult) *outResult = TRUE;
        return TRUE;
    }
    if (msg == WM_NCHITTEST && u->appBorderless) {
        int sx = (int)(short)LOWORD(lp), sy = (int)(short)HIWORD(lp);
        if (u->appMaxBtnWidth > 0 && u->appMaxBtnHeight > 0 && !IsZoomed(h)) {
            POINT org; org.x = 0; org.y = 0; ClientToScreen(h, &org);
            RECT mr; mr.left = org.x + u->appMaxBtnLeft; mr.top = org.y + u->appMaxBtnTop;
            mr.right = mr.left + u->appMaxBtnWidth; mr.bottom = mr.top + u->appMaxBtnHeight;
            if (sx >= mr.left && sx < mr.right && sy >= mr.top && sy < mr.bottom) { if (outResult) *outResult = HTMAXBUTTON; return TRUE; }
        }
        if (!IsZoomed(h)) {
            RECT wr; GetWindowRect(h, &wr);
            int bw = 6; int dpi = appGetDpi(h); if (dpi > 0 && dpi != 96) bw = (6 * dpi + 48) / 96;
            int x = sx - wr.left, y = sy - wr.top, w = wr.right - wr.left, hh = wr.bottom - wr.top;
            if (x >= 0 && y >= 0 && x < w && y < hh) {
                BOOL left = x < bw, right = x >= w - bw, top = y < bw, bottom = y >= hh - bw;
                int ht = 0;
                if (top && left) ht = HTTOPLEFT; else if (top && right) ht = HTTOPRIGHT;
                else if (bottom && left) ht = HTBOTTOMLEFT; else if (bottom && right) ht = HTBOTTOMRIGHT;
                else if (left) ht = HTLEFT; else if (right) ht = HTRIGHT; else if (top) ht = HTTOP; else if (bottom) ht = HTBOTTOM;
                if (ht) { if (outResult) *outResult = ht; return TRUE; }
            }
        }
    }
    return FALSE;
}
static BOOL appWriteWindowStateFile(Unit* u, const char* path) {
    HWND h = appTopHwnd(u);
    if (!h || !path || !path[0]) return FALSE;
    WINDOWPLACEMENT wp; zeroBytes(&wp, (unsigned)sizeof(wp)); wp.length = sizeof(wp);
    GetWindowPlacement(h, &wp);
    RECT r = wp.rcNormalPosition;
    if (!IsZoomed(h) && !IsIconic(h)) GetWindowRect(h, &r);
    SB sb; sbInit(&sb);
    sbApp(&sb, "{\"x\":"); sbInt(&sb, (int)r.left);
    sbApp(&sb, ",\"y\":"); sbInt(&sb, (int)r.top);
    sbApp(&sb, ",\"width\":"); sbInt(&sb, (int)(r.right - r.left));
    sbApp(&sb, ",\"height\":"); sbInt(&sb, (int)(r.bottom - r.top));
    sbApp(&sb, ",\"maximized\":"); sbApp(&sb, IsZoomed(h) ? "true" : "false"); sbCh(&sb, '}');
    BOOL ok = ecoWriteFileAll(path, sb.p ? sb.p : "{}", sb.len);
    sbFree(&sb); return ok;
}
static void appSaveWindowStateIfConfigured(Unit* u, BOOL force) {
    if (!u || !u->appWindowStateFile[0]) return;
    DWORD now = GetTickCount();
    if (!force && u->appLastMoveTick && (DWORD)(now - u->appLastMoveTick) < 250) return;
    u->appLastMoveTick = now;
    appWriteWindowStateFile(u, u->appWindowStateFile);
}
static BOOL appLoadWindowStateFile(Unit* u, const char* path) {
    HWND h = appTopHwnd(u);
    if (!u || !h || !path || !path[0]) return FALSE;
    int len = 0; char* data = advReadFileAll(path, &len);
    if (!data) return FALSE;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    BOOL ok = FALSE;
    if (wParseJsonText(data, &root) && root.type == WV_MAP && root.map) {
        int x = ecoMapInt(root.map, "x", 0), y = ecoMapInt(root.map, "y", 0);
        int w = ecoMapInt(root.map, "width", 0), hh = ecoMapInt(root.map, "height", 0);
        BOOL maxd = ecoMapBool(root.map, "maximized", FALSE);
        if (w > 60 && hh > 60) {
            POINT pt; pt.x = x + 30; pt.y = y + 30;
            HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi; zeroBytes(&mi, (unsigned)sizeof(mi)); mi.cbSize = sizeof(mi);
            RECT work; if (mon && GetMonitorInfoW(mon, &mi)) work = mi.rcWork; else SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            if (x + w < work.left + 80) x = work.left;
            if (x > work.right - 80) x = work.right - w;
            if (y + hh < work.top + 60) y = work.top;
            if (y > work.bottom - 60) y = work.bottom - hh;
            if (w > work.right - work.left) w = work.right - work.left;
            if (hh > work.bottom - work.top) hh = work.bottom - work.top;
            if (IsIconic(h) || IsZoomed(h)) ShowWindow(h, SW_RESTORE);
            SetWindowPos(h, nullptr, x, y, w, hh, SWP_NOZORDER | SWP_NOACTIVATE);
            if (maxd) ShowWindow(h, SW_MAXIMIZE);
            ok = TRUE;
        }
    }
    wvalFree(&root); GlobalFree(data);
    return ok;
}
static void appInstallEdgeOverlay(Unit* u, BOOL on) {
    if (!u || !u->wv || !u->ready) return;
    if (on) {
        if (!u->appEdgeScriptId[0]) {
            wchar_t* ws = utf8Dup(kEdgeOverlayScript); if (!ws) return;
            WvCallContext* c = wvCtxCreate();
            if (c) {
                wvCtxAddRef(c);
                AddScriptHandler* h = wvHeapHandler<AddScriptHandler>(c);
                HRESULT hr = h ? u->wv->AddScriptToExecuteOnDocumentCreated(ws, h) : E_OUTOFMEMORY;
                if (h) h->Release();
                if (SUCCEEDED(hr) && wvCtxWait(c, 3000) && c->success && c->text) copyA(u->appEdgeScriptId, c->text, sizeof(u->appEdgeScriptId));
                wvCtxRelease(c);
            }
            GlobalFree(ws);
        }
        if (u->hasPage) { Task* t = startExecuteScript(u, kEdgeOverlayScript, FALSE, FALSE); if (t) { pumpWait(t, 1500); taskFree(t); } }
    } else {
        if (u->appEdgeScriptId[0]) {
            wchar_t* wid = utf8Dup(u->appEdgeScriptId);
            if (wid) { if (u->wv) u->wv->RemoveScriptToExecuteOnDocumentCreated(wid); GlobalFree(wid); }
            u->appEdgeScriptId[0] = 0;
        }
        if (u->hasPage) { Task* t = startExecuteScript(u, "(function(){try{if(window.__eplInstallEdge)window.__eplInstallEdge(false);}catch(e){}})()", FALSE, FALSE); if (t) { pumpWait(t, 1500); taskFree(t); } }
    }
}
static BOOL appTrayEnsure(Unit* u) {
    if (!u) return FALSE;
    if (u->appTrayAdded) return TRUE;
    HWND h = appTopHwnd(u); if (!h) return FALSE;
    HICON icon = u->appTrayIcon ? u->appTrayIcon : LoadIconW(nullptr, IDI_APPLICATION);
    NOTIFYICONDATAW nid; zeroBytes(&nid, (unsigned)sizeof(nid));
    nid.cbSize = sizeof(nid); nid.hWnd = h; nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP + 30; nid.hIcon = icon;
    const char* tip = u->appTrayTooltip[0] ? u->appTrayTooltip : u->curTitle;
    u2w(tip && tip[0] ? tip : "WebView2 App", nid.szTip, 128);
    if (!Shell_NotifyIconW(NIM_ADD, &nid)) return FALSE;
    u->appTrayAdded = TRUE;
    if (u->appTrayIcon && !u->appTrayIconOwned) { /* shared default */ }
    if (!u->appTrayIcon) { u->appTrayIcon = icon; u->appTrayIconOwned = FALSE; }
    return TRUE;
}
static BOOL appTrayRemove(Unit* u) {
    if (!u) return FALSE;
    HWND h = appTopHwnd(u);
    if (u->appTrayAdded && h) {
        NOTIFYICONDATAW nid; zeroBytes(&nid, (unsigned)sizeof(nid));
        nid.cbSize = sizeof(nid); nid.hWnd = h; nid.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &nid);
    }
    u->appTrayAdded = FALSE;
    if (u->appTrayIcon && u->appTrayIconOwned) DestroyIcon(u->appTrayIcon);
    u->appTrayIcon = nullptr; u->appTrayIconOwned = FALSE;
    return TRUE;
}
static BOOL appFilterWide(const char* filter, wchar_t* out, int cap) {
    if (!out || cap <= 0) return FALSE;
    out[0] = 0;
    if (!filter || !filter[0]) filter = "所有文件 (*.*)|*.*";
    wchar_t* tmp = (wchar_t*)GlobalAlloc(GPTR, 4096 * sizeof(wchar_t));
    if (!tmp) return FALSE;
    int n = MultiByteToWideChar(CP_UTF8, 0, filter, -1, tmp, 4095);
    if (n <= 0) { GlobalFree(tmp); return FALSE; }
    int o = 0;
    for (int i = 0; i < n - 1 && o < cap - 2; i++) out[o++] = (tmp[i] == L'|') ? L'\0' : tmp[i];
    out[o++] = 0; out[o] = 0;
    GlobalFree(tmp);
    return TRUE;
}
static void appShellCleanup(Unit* u) {
    if (!u) return;
    HWND h = appTopHwnd(u);
    appSaveWindowStateIfConfigured(u, TRUE);
    if (u->hwnd) KillTimer(u->hwnd, 13);
    if (h) {
        for (int i = 0; i < u->appHotkeyCount; i++) UnregisterHotKey(h, u->appHotkeyIds[i]);
        u->appHotkeyCount = 0;
    }
    appTrayRemove(u);
    if (h && u->appInstanceProp[0]) {
        wchar_t* wp = utf8Dup(u->appInstanceProp);
        if (wp) { RemovePropW(h, wp); GlobalFree(wp); }
        u->appInstanceProp[0] = 0;
    }
    if (u->appInstanceMutex) { CloseHandle(u->appInstanceMutex); u->appInstanceMutex = nullptr; }
    if (u->appModalSet && u->appModalOwner) { EnableWindow(u->appModalOwner, TRUE); }
    u->appModalSet = FALSE; u->appModalOwner = nullptr;
}

// ---- AppUI shell commands ----
extern "C" void __cdecl webview2_fnUiPushProgress(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb);
    sbApp(&sb, "{\"__epl_bridge\":1,\"type\":\"progress\",\"id\":"); advJsonQuoted(&sb, mArgText(argc, args, 0));
    sbApp(&sb, ",\"loaded\":"); sbInt(&sb, mArgInt(argc, args, 1));
    sbApp(&sb, ",\"total\":"); sbInt(&sb, mArgInt(argc, args, 2));
    sbApp(&sb, ",\"message\":"); advJsonQuoted(&sb, mArgText(argc, args, 3)); sbCh(&sb, '}');
    BOOL ok = appSendBridgeJson(u, sb.p ? sb.p : "{}");
    sbFree(&sb); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUiReplyJSChunk(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb);
    sbApp(&sb, "{\"__epl_bridge\":1,\"type\":\"chunk\",\"id\":"); advJsonQuoted(&sb, mArgText(argc, args, 0));
    sbApp(&sb, ",\"chunk\":"); advJsonQuoted(&sb, mArgText(argc, args, 1));
    sbApp(&sb, ",\"final\":"); sbApp(&sb, mArgBool(argc, args, 2) ? "true" : "false"); sbCh(&sb, '}');
    BOOL ok = appSendBridgeJson(u, sb.p ? sb.p : "{}");
    sbFree(&sb); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUiSetInvokeTimeout(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    int ms = mArgInt(argc, args, 0); if (ms < 0) ms = 0; u->appInvokeTimeoutMs = ms;
    if (u->ready && u->hasPage) {
        char js[128]; wsprintfA(js, "(function(){try{if(window.epl)window.epl.defaultTimeout=%d;}catch(e){}})()", ms);
        Task* t = startExecuteScript(u, js, FALSE, FALSE); if (t) { pumpWait(t, 1500); taskFree(t); }
    }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiGenerateJSSDK(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    SB sb; sbInit(&sb);
    sbApp(&sb, "// Auto-generated by WebView2 AppUI\n(function(g){var epl=window.epl;if(!epl)throw new Error('epl bridge not installed');var sdk={methods:[");
    if (u) { for (int i = 0; i < u->appMethodCount; i++) { if (i) sbCh(&sb, ','); advJsonQuoted(&sb, u->appMethods[i]); } }
    sbApp(&sb, "],invoke:function(m,p,t){return epl.invoke(m,p,t);},request:function(m,p,o){return epl.request(m,p,o);},cancel:function(id){return epl.cancel(id);},send:function(m,p){return epl.send(m,p);},on:function(e,h){return epl.on(e,h);},off:function(e,h){return epl.off(e,h);},setMaxButtonRect:function(x,y,w,h){return epl.setMaxButtonRect(x,y,w,h);}};\n");
    if (u) {
        for (int i = 0; i < u->appMethodCount; i++) {
            const char* mname = u->appMethods[i];
            char fn[80]; int fi = 0;
            for (int k = 0; mname[k] && fi < 78; k++) { char c = mname[k]; fn[fi++] = ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '_'; }
            fn[fi] = 0; if (fi == 0) copyA(fn, "method", sizeof(fn));
            if (fn[0] >= '0' && fn[0] <= '9') { char t2[80]; t2[0] = '_'; copyA(t2 + 1, fn, sizeof(t2) - 1); copyA(fn, t2, sizeof(fn)); }
            sbApp(&sb, "sdk."); sbApp(&sb, fn); sbApp(&sb, "=function(params,timeoutMs){return epl.invoke(");
            advJsonQuoted(&sb, mname); sbApp(&sb, ",params,timeoutMs);};\n");
        }
    }
    sbApp(&sb, "g.EplSDK=sdk;})(window);\n");
    setRetText(ret, sb.p ? sb.p : ""); sbFree(&sb);
}
extern "C" void __cdecl webview2_fnUiGenerateTSDK(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    SB sb; sbInit(&sb);
    sbApp(&sb, "// Auto-generated by WebView2 AppUI\nexport interface EplRequestHandle<T=any>{id:string;method:string;promise:Promise<T>;cancel():void;}\n");
    sbApp(&sb, "export interface EplClient{defaultTimeout:number;invoke<T=any>(method:string,params?:any,timeoutMs?:number):Promise<T>;request<T=any>(method:string,params?:any,options?:number|{timeoutMs?:number;onProgress?:(p:any)=>void}):EplRequestHandle<T>;cancel(id:string):void;send(method:string,params?:any):void;on(event:string,handler:(data:any)=>()=>void):()=>void;off(event:string,handler:(data:any)=>void):void;beginDrag():void;beginResize(edge:string):void;setMaxButtonRect(x:number,y:number,w:number,h:number):void;setEdgeResize(on:boolean):void;}\n");
    sbApp(&sb, "export declare const epl:EplClient;\nexport declare const EplSDK:EplClient&{methods:string[];");
    if (u) {
        for (int i = 0; i < u->appMethodCount; i++) {
            const char* mname = u->appMethods[i];
            char fn[80]; int fi = 0;
            for (int k = 0; mname[k] && fi < 78; k++) { char c = mname[k]; fn[fi++] = ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? c : '_'; }
            fn[fi] = 0; if (fi == 0) copyA(fn, "method", sizeof(fn));
            if (fn[0] >= '0' && fn[0] <= '9') { char t2[80]; t2[0] = '_'; copyA(t2 + 1, fn, sizeof(t2) - 1); copyA(fn, t2, sizeof(fn)); }
            sbCh(&sb, ' '); sbApp(&sb, fn); sbApp(&sb, "(params?:any,timeoutMs?:number):Promise<any>;");
        }
    }
    sbApp(&sb, "};\n");
    setRetText(ret, sb.p ? sb.p : ""); sbFree(&sb);
}
static void appInitScriptRemove(Unit* u, char* idBuf, int cap) {
    if (!idBuf || !idBuf[0]) return;
    if (u && u->wv) { wchar_t* wid = utf8Dup(idBuf); if (wid) { u->wv->RemoveScriptToExecuteOnDocumentCreated(wid); GlobalFree(wid); } }
    idBuf[0] = 0;
}
static BOOL appInitScriptAdd(Unit* u, const char* script, char* idBuf, int cap) {
    if (idBuf && cap > 0) idBuf[0] = 0;
    if (!u || !u->wv || !script) return FALSE;
    wchar_t* ws = utf8Dup(script); if (!ws) return FALSE;
    WvCallContext* c = wvCtxCreate();
    if (!c) { GlobalFree(ws); return FALSE; }
    wvCtxAddRef(c);
    AddScriptHandler* h = wvHeapHandler<AddScriptHandler>(c);
    HRESULT hr = h ? u->wv->AddScriptToExecuteOnDocumentCreated(ws, h) : E_OUTOFMEMORY;
    if (h) h->Release(); GlobalFree(ws);
    if (FAILED(hr)) { wvCtxRelease(c); wvCtxRelease(c); return FALSE; }
    BOOL ok = wvCtxWait(c, 3000) && c->success;
    if (ok && idBuf && cap > 0 && c->text) copyA(idBuf, c->text, cap);
    wvCtxRelease(c);
    return ok;
}
static void appHashDir(const wchar_t* dir, int depth, unsigned* h) {
    if (!dir || depth > 2 || !h) return;
    int dl = cLenW(dir);
    wchar_t* pat = (wchar_t*)GlobalAlloc(GPTR, (SIZE_T)(dl + 8) * sizeof(wchar_t));
    if (!pat) return;
    copyW(pat, dir); catW(pat, L"\\*");
    WIN32_FIND_DATAW fd;
    HANDLE hf = FindFirstFileW(pat, &fd);
    GlobalFree(pat);
    if (hf == INVALID_HANDLE_VALUE) return;
    BOOL more = TRUE;
    while (more) {
        if (fd.cFileName[0] != L'.' || (fd.cFileName[1] != 0 && !(fd.cFileName[1] == L'.' && fd.cFileName[2] == 0))) {
            unsigned x = *h;
            for (const wchar_t* w = fd.cFileName; *w; w++) { x ^= (unsigned)(*w & 0xFF); x *= 16777619u; x ^= (unsigned)((*w >> 8) & 0xFF); x *= 16777619u; }
            x ^= (unsigned)fd.nFileSizeLow; x *= 16777619u; x ^= (unsigned)fd.nFileSizeHigh; x *= 16777619u;
            FILETIME ft = fd.ftLastWriteTime;
            x ^= ft.dwLowDateTime; x *= 16777619u; x ^= ft.dwHighDateTime; x *= 16777619u;
            *h = x;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && depth < 2 && fd.cFileName[0] != L'.') {
                int nl = cLenW(dir) + 1 + cLenW(fd.cFileName) + 1;
                wchar_t* sub = (wchar_t*)GlobalAlloc(GPTR, (SIZE_T)nl * sizeof(wchar_t));
                if (sub) { copyW(sub, dir); catW(sub, L"\\"); catW(sub, fd.cFileName); appHashDir(sub, depth + 1, h); GlobalFree(sub); }
            }
        }
        more = FindNextFileW(hf, &fd);
    }
    FindClose(hf);
}
static void appComputeFolderHash(const char* folder, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!folder || !folder[0] || !out) return;
    wchar_t* wd = utf8Dup(folder);
    if (!wd) return;
    unsigned h = 2166136261u;
    appHashDir(wd, 0, &h);
    GlobalFree(wd);
    wsprintfA(out, "%08x", h);
}
static BOOL appDevOverlayShow(Unit* u, BOOL on) {
    if (!u || !u->wv) return FALSE;
    if (on) {
        appInitScriptRemove(u, u->appDevScriptId, sizeof(u->appDevScriptId));
        BOOL ok = appInitScriptAdd(u, kDevOverlayScript, u->appDevScriptId, sizeof(u->appDevScriptId));
        if (u->hasPage && u->ready) { Task* t = startExecuteScript(u, kDevOverlayScript, FALSE, FALSE); if (t) { pumpWait(t, 1500); taskFree(t); } }
        return ok;
    }
    appInitScriptRemove(u, u->appDevScriptId, sizeof(u->appDevScriptId));
    if (u->hasPage && u->ready) {
        Task* t = startExecuteScript(u, "(function(){try{var d=document.getElementById('__wvDevOverlayBox');if(d)d.remove();window.__wvDevOverlay=false;}catch(e){}})()", FALSE, FALSE);
        if (t) { pumpWait(t, 1500); taskFree(t); }
    }
    return TRUE;
}
static void appDevWatchTick(Unit* u, WPARAM wp) {
    (void)wp;
    if (!u || !u->appDevMode || !u->appFolder[0]) return;
    char h[32]; appComputeFolderHash(u->appFolder, h, sizeof(h));
    if (!h[0]) return;
    if (!u->appDevHash[0]) { copyA(u->appDevHash, h, sizeof(u->appDevHash)); return; }
    if (strEq(h, u->appDevHash)) return;
    copyA(u->appDevHash, h, sizeof(u->appDevHash));
    if (u->ready && u->wv && u->hasPage) u->wv->Reload();
}
extern "C" void __cdecl webview2_fnUiSetDevMode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    BOOL on = mArgBool(argc, args, 0);
    int interval = argc > 2 ? mArgInt(argc, args, 1) : 800;
    if (interval < 200) interval = 200; if (interval > 60000) interval = 60000;
    if (on) {
        u->appDevMode = TRUE; u->appDevIntervalMs = interval;
        appComputeFolderHash(u->appFolder, u->appDevHash, sizeof(u->appDevHash));
        if (u->hwnd) SetTimer(u->hwnd, 13, (UINT)interval, nullptr);
        appDevOverlayShow(u, TRUE);
        setRetBool(ret, TRUE);
    } else {
        u->appDevMode = FALSE;
        if (u->hwnd) KillTimer(u->hwnd, 13);
        appDevOverlayShow(u, FALSE);
        setRetBool(ret, TRUE);
    }
}
extern "C" void __cdecl webview2_fnUiReloadApp(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u || !u->ready || !u->wv) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, SUCCEEDED(u->wv->Reload()));
}
extern "C" void __cdecl webview2_fnUiTrayAdd(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    HWND h = appTopHwnd(u); if (!h) { setRetBool(ret, FALSE); return; }
    appTrayRemove(u);
    const char* tip = mArgText(argc, args, 0);
    const char* iconPath = mArgText(argc, args, 1);
    copyA(u->appTrayTooltip, tip && tip[0] ? tip : "WebView2 App", sizeof(u->appTrayTooltip));
    HICON icon = nullptr; BOOL owned = FALSE;
    if (iconPath && iconPath[0]) {
        wchar_t* wp = utf8Dup(iconPath);
        if (wp) { icon = (HICON)LoadImageW(nullptr, wp, IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_LOADFROMFILE); if (icon) owned = TRUE; GlobalFree(wp); }
    }
    if (!icon) icon = LoadIconW(nullptr, IDI_APPLICATION);
    u->appTrayIcon = icon; u->appTrayIconOwned = owned;
    BOOL ok = appTrayEnsure(u);
    if (ok) appInstallRootSubclass(u, h);
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUiTraySetTooltip(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    copyA(u->appTrayTooltip, mArgText(argc, args, 0), sizeof(u->appTrayTooltip));
    if (u->appTrayAdded) {
        HWND h = appTopHwnd(u);
        NOTIFYICONDATAW nid; zeroBytes(&nid, (unsigned)sizeof(nid));
        nid.cbSize = sizeof(nid); nid.hWnd = h; nid.uID = 1; nid.uFlags = NIF_TIP;
        u2w(u->appTrayTooltip, nid.szTip, 128);
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiTraySetMenu(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    copyA(u->appTrayMenu, mArgText(argc, args, 0), sizeof(u->appTrayMenu));
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiTrayRemove(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); setRetBool(ret, u ? appTrayRemove(u) : FALSE);
}
extern "C" void __cdecl webview2_fnUiRegisterHotkey(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    HWND h = appTopHwnd(u); if (!h) { setRetBool(ret, FALSE); return; }
    int id = mArgInt(argc, args, 0); UINT mods = (UINT)mArgInt(argc, args, 1); UINT vk = (UINT)mArgInt(argc, args, 2);
    if (id <= 0) { setRetBool(ret, FALSE); return; }
    UnregisterHotKey(h, id);
    BOOL ok = RegisterHotKey(h, id, mods, vk) ? TRUE : FALSE;
    if (ok) {
        BOOL exists = FALSE;
        for (int i = 0; i < u->appHotkeyCount; i++) if (u->appHotkeyIds[i] == id) exists = TRUE;
        if (!exists && u->appHotkeyCount < 16) u->appHotkeyIds[u->appHotkeyCount++] = id;
        appInstallRootSubclass(u, h);
    }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUiUnregisterHotkey(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    HWND h = appTopHwnd(u); int id = mArgInt(argc, args, 0);
    if (h) UnregisterHotKey(h, id);
    for (int i = 0; i < u->appHotkeyCount; i++) if (u->appHotkeyIds[i] == id) { for (int j = i + 1; j < u->appHotkeyCount; j++) u->appHotkeyIds[j - 1] = u->appHotkeyIds[j]; u->appHotkeyCount--; break; }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiOpenFileDialog(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    HWND h = appTopHwnd(u);
    wchar_t* title = utf8Dup(mArgText(argc, args, 0));
    wchar_t* filter = (wchar_t*)GlobalAlloc(GPTR, 4096 * sizeof(wchar_t));
    wchar_t* fileBuf = (wchar_t*)GlobalAlloc(GPTR, 32768 * sizeof(wchar_t));
    if (!filter || !fileBuf) { if (title) GlobalFree(title); if (filter) GlobalFree(filter); if (fileBuf) GlobalFree(fileBuf); setRetText(ret, "[]"); return; }
    appFilterWide(mArgText(argc, args, 1), filter, 4096);
    fileBuf[0] = 0;
    BOOL multi = argc > 3 ? mArgBool(argc, args, 2) : FALSE;
    OPENFILENAMEW ofn; zeroBytes(&ofn, (unsigned)sizeof(ofn));
    ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = h;
    ofn.lpstrFilter = filter; ofn.lpstrFile = fileBuf; ofn.nMaxFile = 32768;
    ofn.lpstrTitle = (title && title[0]) ? title : nullptr;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR | (multi ? OFN_ALLOWMULTISELECT : 0);
    SB out; sbInit(&out);
    if (GetOpenFileNameW(&ofn)) {
        if (multi) {
            sbCh(&out, '[');
            wchar_t* firstEnd = fileBuf + cLenW(fileBuf);
            if (firstEnd[1] == 0) {
                char* p = wideDup(fileBuf); advJsonQuoted(&out, p ? p : ""); if (p) GlobalFree(p);
            } else {
                char* dir = wideDup(fileBuf);
                wchar_t* q = firstEnd + 1; BOOL first = TRUE;
                while (*q) {
                    wchar_t full[1024]; copyW(full, fileBuf); catW(full, L"\\"); catW(full, q);
                    char* p = wideDup(full);
                    if (!first) sbCh(&out, ','); first = FALSE;
                    advJsonQuoted(&out, p ? p : "");
                    if (p) GlobalFree(p);
                    q += cLenW(q) + 1;
                }
                if (dir) GlobalFree(dir);
            }
            sbCh(&out, ']');
        } else {
            char* p = wideDup(fileBuf);
            sbCh(&out, '['); advJsonQuoted(&out, p ? p : ""); sbCh(&out, ']');
            if (p) GlobalFree(p);
        }
    } else sbApp(&out, "[]");
    if (title) GlobalFree(title); GlobalFree(filter); GlobalFree(fileBuf);
    setRetText(ret, out.p ? out.p : "[]"); sbFree(&out);
}
extern "C" void __cdecl webview2_fnUiSaveFileDialog(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    wchar_t* title = utf8Dup(mArgText(argc, args, 0));
    wchar_t* filter = (wchar_t*)GlobalAlloc(GPTR, 4096 * sizeof(wchar_t));
    wchar_t* fileBuf = (wchar_t*)GlobalAlloc(GPTR, 4096 * sizeof(wchar_t));
    if (!filter || !fileBuf) { if (title) GlobalFree(title); if (filter) GlobalFree(filter); if (fileBuf) GlobalFree(fileBuf); setRetText(ret, ""); return; }
    appFilterWide(mArgText(argc, args, 1), filter, 4096);
    const char* defName = mArgText(argc, args, 2);
    if (defName && defName[0]) u2w(defName, fileBuf, 4096); else fileBuf[0] = 0;
    OPENFILENAMEW ofn; zeroBytes(&ofn, (unsigned)sizeof(ofn));
    ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = h;
    ofn.lpstrFilter = filter; ofn.lpstrFile = fileBuf; ofn.nMaxFile = 4096;
    ofn.lpstrTitle = (title && title[0]) ? title : nullptr;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_EXPLORER | OFN_NOCHANGEDIR;
    char* out = nullptr;
    if (GetSaveFileNameW(&ofn)) out = wideDup(fileBuf);
    if (title) GlobalFree(title); GlobalFree(filter); GlobalFree(fileBuf);
    setRetText(ret, out ? out : ""); if (out) GlobalFree(out);
}
extern "C" void __cdecl webview2_fnUiSelectFolderDialog(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); HWND h = appTopHwnd(u);
    wchar_t* title = utf8Dup(mArgText(argc, args, 0));
    wchar_t* buf = (wchar_t*)GlobalAlloc(GPTR, 4096 * sizeof(wchar_t));
    if (!buf) { if (title) GlobalFree(title); setRetText(ret, ""); return; }
    buf[0] = 0;
    BROWSEINFOW bi; zeroBytes(&bi, (unsigned)sizeof(bi));
    bi.hwndOwner = h; bi.lpszTitle = (title && title[0]) ? title : nullptr;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (pidl) { SHGetPathFromIDListW(pidl, buf); CoTaskMemFree(pidl); }
    char* out = wideDup(buf);
    if (title) GlobalFree(title); GlobalFree(buf);
    setRetText(ret, out ? out : ""); if (out) GlobalFree(out);
}
extern "C" void __cdecl webview2_fnUiNotify(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    if (!appTrayEnsure(u)) { setRetBool(ret, FALSE); return; }
    HWND h = appTopHwnd(u);
    NOTIFYICONDATAW nid; zeroBytes(&nid, (unsigned)sizeof(nid));
    nid.cbSize = sizeof(nid); nid.hWnd = h; nid.uID = 1;
    nid.uFlags = NIF_INFO; nid.dwInfoFlags = NIIF_INFO;
    u2w(mArgText(argc, args, 0), nid.szInfoTitle, 64);
    u2w(mArgText(argc, args, 1), nid.szInfo, 256);
    setRetBool(ret, Shell_NotifyIconW(NIM_MODIFY, &nid) ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnUiClipboardSetText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    const char* text = mArgText(argc, args, 0);
    int need = MultiByteToWideChar(CP_UTF8, 0, text ? text : "", -1, nullptr, 0);
    if (need <= 0) { setRetBool(ret, FALSE); return; }
    wchar_t* w = (wchar_t*)GlobalAlloc(GPTR, (SIZE_T)need * sizeof(wchar_t));
    if (!w) { setRetBool(ret, FALSE); return; }
    MultiByteToWideChar(CP_UTF8, 0, text ? text : "", -1, w, need);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)need * sizeof(wchar_t));
    BOOL ok = FALSE;
    if (mem) {
        void* p = GlobalLock(mem);
        if (p) { copyBytes(p, w, (unsigned)((SIZE_T)need * sizeof(wchar_t))); GlobalUnlock(mem); }
        if (OpenClipboard(nullptr)) { EmptyClipboard(); if (SetClipboardData(CF_UNICODETEXT, mem)) ok = TRUE; else GlobalFree(mem); CloseClipboard(); }
        else GlobalFree(mem);
    }
    GlobalFree(w); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnUiClipboardGetText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    char* out = nullptr;
    if (OpenClipboard(nullptr)) {
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        if (h) {
            const wchar_t* w = (const wchar_t*)GlobalLock(h);
            if (w) { out = wideDup(w); GlobalUnlock(h); }
        }
        CloseClipboard();
    }
    setRetText(ret, out ? out : ""); if (out) GlobalFree(out);
}
static void appInstanceNames(const char* key, char* mutexName, char* propName) {
    unsigned h = fnv1a(key ? key : "");
    wsprintfA(mutexName, "Local\\WvApp_%08x", h);
    wsprintfA(propName, "WvAppInst_%08x", h);
}
static char g_appFindProp[64];
static HWND g_appFindHwnd;
static BOOL CALLBACK appEnumFindInstance(HWND h, LPARAM lp) {
    (void)lp;
    wchar_t* pw = (wchar_t*)GlobalAlloc(GPTR, 128 * sizeof(wchar_t));
    if (!pw) return TRUE;
    u2w(g_appFindProp, pw, 128);
    if (GetPropW(h, pw)) { g_appFindHwnd = h; GlobalFree(pw); return FALSE; }
    GlobalFree(pw);
    return TRUE;
}
extern "C" void __cdecl webview2_fnUiSingleInstance(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    HWND h = appTopHwnd(u); if (!h) { setRetBool(ret, FALSE); return; }
    char mutexA[96], propA[96];
    appInstanceNames(mArgText(argc, args, 0), mutexA, propA);
    wchar_t* wm = utf8Dup(mutexA);
    HANDLE mtx = wm ? CreateMutexW(nullptr, FALSE, wm) : nullptr;
    if (wm) GlobalFree(wm);
    if (!mtx) { setRetBool(ret, FALSE); return; }
    if (GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(mtx); setRetBool(ret, FALSE); return; }
    copyA(u->appInstanceProp, propA, sizeof(u->appInstanceProp));
    wchar_t* wp = utf8Dup(propA);
    if (wp) { SetPropW(h, wp, (HANDLE)1); GlobalFree(wp); }
    u->appInstanceMutex = mtx;
    appInstallRootSubclass(u, h);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiSendInstanceCommand(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    char mutexA[96], propA[96];
    appInstanceNames(mArgText(argc, args, 0), mutexA, propA);
    copyA(g_appFindProp, propA, sizeof(g_appFindProp));
    g_appFindHwnd = nullptr;
    EnumWindows(appEnumFindInstance, 0);
    if (!g_appFindHwnd) { setRetBool(ret, FALSE); return; }
    const char* text = mArgText(argc, args, 1);
    int len = cLenA(text);
    char* data = (char*)GlobalAlloc(GPTR, (SIZE_T)(len + 1));
    if (!data) { setRetBool(ret, FALSE); return; }
    copyBytes(data, text ? text : "", (unsigned)len); data[len] = 0;
    COPYDATASTRUCT cds; cds.dwData = 0x57564344; cds.cbData = (DWORD)(len + 1); cds.lpData = data;
    DWORD_PTR result = 0;
    LRESULT lr = SendMessageTimeoutW(g_appFindHwnd, WM_COPYDATA, 0, (LPARAM)&cds, SMTO_ABORTIFHUNG, 3000, &result);
    GlobalFree(data);
    setRetBool(ret, (lr != 0 && result) ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnUiGetCommandLine(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    char* s = wideDup(GetCommandLineW());
    setRetText(ret, s ? s : ""); if (s) GlobalFree(s);
}
extern "C" void __cdecl webview2_fnUiGetCommandLineJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    int argc2 = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc2);
    SB sb; sbInit(&sb); sbCh(&sb, '[');
    if (argv) {
        for (int i = 0; i < argc2; i++) {
            if (i) sbCh(&sb, ',');
            char* s = wideDup(argv[i]);
            advJsonQuoted(&sb, s ? s : "");
            if (s) GlobalFree(s);
        }
        LocalFree(argv);
    }
    sbCh(&sb, ']');
    setRetText(ret, sb.p ? sb.p : "[]"); sbFree(&sb);
}
extern "C" void __cdecl webview2_fnUiSetEdgeResize(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    BOOL on = mArgBool(argc, args, 0);
    u->appEdgeResize = on;
    HWND h = appTopHwnd(u); if (h) appInstallRootSubclass(u, h);
    appInstallEdgeOverlay(u, on);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiBeginResize(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    appBeginResizeUnit(u, mArgText(argc, args, 0)); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiSetMaxButtonRect(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    int x = mArgInt(argc, args, 0), y = mArgInt(argc, args, 1), w = mArgInt(argc, args, 2), h = mArgInt(argc, args, 3);
    if (w < 0) w = 0; if (h < 0) h = 0;
    u->appMaxBtnLeft = x; u->appMaxBtnTop = y; u->appMaxBtnWidth = w; u->appMaxBtnHeight = h;
    HWND hw = appTopHwnd(u); if (hw) appInstallRootSubclass(u, hw);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiGetDPI(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    setRetInt(ret, appGetDpi(appTopHwnd(u)));
}
extern "C" void __cdecl webview2_fnUiSaveWindowState(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); setRetBool(ret, u ? appWriteWindowStateFile(u, mArgText(argc, args, 0)) : FALSE);
}
extern "C" void __cdecl webview2_fnUiLoadWindowState(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); setRetBool(ret, u ? appLoadWindowStateFile(u, mArgText(argc, args, 0)) : FALSE);
}
extern "C" void __cdecl webview2_fnUiSetWindowStateFile(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    copyA(u->appWindowStateFile, mArgText(argc, args, 0), sizeof(u->appWindowStateFile));
    if (u->appWindowStateFile[0]) { HWND h = appTopHwnd(u); if (h) appInstallRootSubclass(u, h); }
    setRetBool(ret, TRUE);
}
static Unit* appFindUnitByWindowId(Unit* exclude, const char* id) {
    if (!id || !id[0]) return nullptr;
    for (int i = 0; i < g_units.cap(); i++) {
        Unit* c = g_units.at(i);
        if (!c || !c->used || c == exclude || !c->hwnd) continue;
        if (strEq(c->appWindowId, id) || strEq(c->userTag, id)) return c;
    }
    return nullptr;
}
extern "C" void __cdecl webview2_fnUiSetWindowId(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    copyA(u->appWindowId, mArgText(argc, args, 0), sizeof(u->appWindowId)); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiGetWindowId(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); setRetText(ret, u ? u->appWindowId : "");
}
extern "C" void __cdecl webview2_fnUiListAppWindowsJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    SB sb; sbInit(&sb); sbCh(&sb, '[');
    BOOL first = TRUE;
    for (int i = 0; i < g_units.cap(); i++) {
        Unit* c = g_units.at(i);
        if (!c || !c->used || c->design || !c->hwnd) continue;
        HWND h = appTopHwnd(c); if (!h) continue;
        if (!first) sbCh(&sb, ','); first = FALSE;
        const char* id = c->appWindowId[0] ? c->appWindowId : c->userTag;
        sbApp(&sb, "{\"id\":"); advJsonQuoted(&sb, id);
        sbApp(&sb, ",\"windowId\":"); advJsonQuoted(&sb, c->appWindowId);
        sbApp(&sb, ",\"userTag\":"); advJsonQuoted(&sb, c->userTag);
        sbApp(&sb, ",\"browserId\":"); sbInt(&sb, c->browserUid);
        char hw[32]; { char* q = hw; q = appH(q, (unsigned long long)(uintptr_t)h); *q = 0; } sbApp(&sb, ",\"hwnd\":"); advJsonQuoted(&sb, hw);
        wchar_t wt[256]; wt[0] = 0; GetWindowTextW(h, wt, 256); char* tt = wideDup(wt);
        sbApp(&sb, ",\"title\":"); advJsonQuoted(&sb, tt ? tt : ""); if (tt) GlobalFree(tt);
        sbApp(&sb, ",\"state\":"); advJsonQuoted(&sb, appWindowStateName(h));
        RECT r; GetWindowRect(h, &r);
        sbApp(&sb, ",\"x\":"); sbInt(&sb, (int)r.left); sbApp(&sb, ",\"y\":"); sbInt(&sb, (int)r.top);
        sbApp(&sb, ",\"width\":"); sbInt(&sb, (int)(r.right - r.left)); sbApp(&sb, ",\"height\":"); sbInt(&sb, (int)(r.bottom - r.top));
        sbApp(&sb, ",\"ready\":"); sbApp(&sb, c->ready ? "true" : "false"); sbCh(&sb, '}');
    }
    sbCh(&sb, ']'); setRetText(ret, sb.p ? sb.p : "[]"); sbFree(&sb);
}
extern "C" void __cdecl webview2_fnUiAttachOwner(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    Unit* parent = appFindUnitByWindowId(u, mArgText(argc, args, 0));
    if (!parent) { setRetBool(ret, FALSE); return; }
    HWND h = appTopHwnd(u); HWND ph = appTopHwnd(parent);
    if (!h || !ph) { setRetBool(ret, FALSE); return; }
    SetWindowLongPtrW(h, GWLP_HWNDPARENT, (LONG_PTR)ph);
    SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    u->appOwnerHwnd = ph;
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiSetModal(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    HWND h = appTopHwnd(u); if (!h) { setRetBool(ret, FALSE); return; }
    BOOL on = mArgBool(argc, args, 0);
    if (on) {
        HWND owner = u->appOwnerHwnd ? u->appOwnerHwnd : GetWindow(h, GW_OWNER);
        if (!owner) { setRetBool(ret, FALSE); return; }
        u->appModalOwner = owner; u->appModalSet = TRUE; EnableWindow(owner, FALSE);
    } else if (u->appModalSet) {
        if (u->appModalOwner) EnableWindow(u->appModalOwner, TRUE);
        u->appModalSet = FALSE; u->appModalOwner = nullptr;
    }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiSendWindowMessage(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    Unit* target = appFindUnitByWindowId(u, mArgText(argc, args, 0));
    if (!target || !target->ready) { setRetBool(ret, FALSE); return; }
    const char* ev = mArgText(argc, args, 1);
    const char* data = mArgText(argc, args, 2);
    if (!data || !data[0]) data = "{}";
    const char* from = u->appWindowId[0] ? u->appWindowId : u->userTag;
    appSendBridgeEvent(target, ev && ev[0] ? ev : "window-message", data);
    fireBrowserText3(target, EV_WINDOW_MSG, from, ev ? ev : "", data);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnUiBroadcastWindowMessage(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    const char* ev = mArgText(argc, args, 0);
    const char* data = mArgText(argc, args, 1);
    if (!data || !data[0]) data = "{}";
    const char* from = u->appWindowId[0] ? u->appWindowId : u->userTag;
    BOOL any = FALSE;
    for (int i = 0; i < g_units.cap(); i++) {
        Unit* t = g_units.at(i);
        if (!t || !t->used || t == u || !t->ready || t->design) continue;
        appSendBridgeEvent(t, ev && ev[0] ? ev : "window-message", data);
        fireBrowserText3(t, EV_WINDOW_MSG, from, ev ? ev : "", data);
        any = TRUE;
    }
    setRetBool(ret, any);
}
