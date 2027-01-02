// auto-split from wv_commands.inc v4.10
// ---------------------------------------------------------------------------
// BrowserConfig class
// ---------------------------------------------------------------------------
extern "C" void __cdecl webview2_fn_BrowserConfigCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = (uintptr_t)createBrowserConfigObj(nullptr); }
extern "C" void __cdecl webview2_fn_BrowserConfigDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_BrowserConfigCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); }
}
extern "C" void __cdecl webview2_fnBcReset(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    browserConfigDefaults(c);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcSetCacheMode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    int m = mArgInt(argc, args, 0); if (m < 0) m = 0; if (m > 3) m = 3;
    c->cacheMode = m;
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetCacheMode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetInt(ret, c ? c->cacheMode : 0);
}
extern "C" void __cdecl webview2_fnBcSetCacheDir(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    copyA(c->cacheDir, mArgText(argc, args, 0), sizeof(c->cacheDir));
    if (c->cacheDir[0] && c->cacheMode == 0) c->cacheMode = 1;
    else if (!c->cacheDir[0] && c->cacheMode == 1) c->cacheMode = 0;
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetCacheDir(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetText(ret, c ? c->cacheDir : "");
}
extern "C" void __cdecl webview2_fnBcSetDisableCache(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    c->disableCache = mArgBool(argc, args, 0);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetDisableCache(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetBool(ret, c && (c->disableCache || c->cacheMode == 3));
}
extern "C" void __cdecl webview2_fnBcSetIncognito(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    BOOL on = mArgBool(argc, args, 0);
    if (on) c->cacheMode = 2;
    else if (c->cacheMode == 2) c->cacheMode = 0;
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetIncognito(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetBool(ret, c && c->cacheMode == 2);
}
extern "C" void __cdecl webview2_fnBcSetArgs(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    copyA(c->args, mArgText(argc, args, 0), sizeof(c->args));
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetArgs(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetText(ret, c ? c->args : "");
}
extern "C" void __cdecl webview2_fnBcSetZoom(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    int z = mArgInt(argc, args, 0); if (z < 25) z = 25; if (z > 500) z = 500;
    c->zoom = z;
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetZoom(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetInt(ret, c ? c->zoom : 100);
}
extern "C" void __cdecl webview2_fnBcSetMuted(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    c->muted = mArgBool(argc, args, 0);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetMuted(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetBool(ret, c && c->muted);
}
extern "C" void __cdecl webview2_fnBcSetUA(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    copyA(c->userAgent, mArgText(argc, args, 0), sizeof(c->userAgent));
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetUA(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetText(ret, c ? c->userAgent : "");
}
extern "C" void __cdecl webview2_fnBcSetCtxMenu(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    c->ctxMenu = mArgBool(argc, args, 0);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetCtxMenu(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetBool(ret, c && c->ctxMenu);
}
extern "C" void __cdecl webview2_fnBcSetDevTools(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    c->devtools = mArgBool(argc, args, 0);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetDevTools(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetBool(ret, c && c->devtools);
}
extern "C" void __cdecl webview2_fnBcSetZoomCtl(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    c->zoomCtl = mArgBool(argc, args, 0);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetZoomCtl(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetBool(ret, c && c->zoomCtl);
}
extern "C" void __cdecl webview2_fnBcSetStatusBar(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    c->statusBar = mArgBool(argc, args, 0);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetStatusBar(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetBool(ret, c && c->statusBar);
}
extern "C" void __cdecl webview2_fnBcSetDialogs(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    c->scriptDialogs = mArgBool(argc, args, 0);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetDialogs(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetBool(ret, c && c->scriptDialogs);
}
extern "C" void __cdecl webview2_fnBcSetNewWinMode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    copyA(c->newWinMode, mArgText(argc, args, 0), sizeof(c->newWinMode));
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetNewWinMode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetText(ret, c ? c->newWinMode : "");
}
extern "C" void __cdecl webview2_fnBcSetDownloadDir(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    copyA(c->downloadDir, mArgText(argc, args, 0), sizeof(c->downloadDir));
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetDownloadDir(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetText(ret, c ? c->downloadDir : "");
}
extern "C" void __cdecl webview2_fnBcSetBrowserAccel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); if (!c) { setRetBool(ret, FALSE); return; } c->browserAccel = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBcGetBrowserAccel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); setRetBool(ret, c && c->browserAccel); }
extern "C" void __cdecl webview2_fnBcSetPasswordAutosave(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); if (!c) { setRetBool(ret, FALSE); return; } c->passwordAutosave = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBcGetPasswordAutosave(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); setRetBool(ret, c && c->passwordAutosave); }
extern "C" void __cdecl webview2_fnBcSetAutofill(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); if (!c) { setRetBool(ret, FALSE); return; } c->autofill = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBcGetAutofill(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); setRetBool(ret, c && c->autofill); }
extern "C" void __cdecl webview2_fnBcSetPinchZoom(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); if (!c) { setRetBool(ret, FALSE); return; } c->pinchZoom = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBcGetPinchZoom(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); setRetBool(ret, c && c->pinchZoom); }
extern "C" void __cdecl webview2_fnBcSetSwipeNav(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); if (!c) { setRetBool(ret, FALSE); return; } c->swipeNav = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBcGetSwipeNav(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); setRetBool(ret, c && c->swipeNav); }
extern "C" void __cdecl webview2_fnBcSetHiddenPdfToolbar(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); if (!c) { setRetBool(ret, FALSE); return; } c->hiddenPdfToolbar = mArgInt(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBcGetHiddenPdfToolbar(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); setRetInt(ret, c ? c->hiddenPdfToolbar : 0); }
extern "C" void __cdecl webview2_fnBcSetReputationChecking(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); if (!c) { setRetBool(ret, FALSE); return; } c->reputation = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBcGetReputationChecking(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); setRetBool(ret, c && c->reputation); }
extern "C" void __cdecl webview2_fnBcSetProfileName(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    copyA(c->profileName, mArgText(argc, args, 0), sizeof(c->profileName));
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetProfileName(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetText(ret, c ? c->profileName : "");
}
extern "C" void __cdecl webview2_fnBcSetUserTag(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    copyA(c->userTag, mArgText(argc, args, 0), sizeof(c->userTag));
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetUserTag(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetText(ret, c ? c->userTag : "");
}
extern "C" void __cdecl webview2_fnBcSetExtraData(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    if (!c) { setRetBool(ret, FALSE); return; }
    copyA(c->extraData, mArgText(argc, args, 0), sizeof(c->extraData));
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBcGetExtraData(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    BrowserConfigObj* c = configFromThis(argc, args);
    setRetText(ret, c ? c->extraData : "");
}
extern "C" void __cdecl webview2_fnBcSetNonClientRegion(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); if (!c) { setRetBool(ret, FALSE); return; } c->nonClient = mArgBool(argc, args, 0); setRetBool(ret, TRUE); }
extern "C" void __cdecl webview2_fnBcGetNonClientRegion(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { BrowserConfigObj* c = configFromThis(argc, args); setRetBool(ret, c && c->nonClient); }

// ---------------------------------------------------------------------------
// AdvancedController class
// ---------------------------------------------------------------------------
extern "C" void __cdecl webview2_fn_AdvancedControllerCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_AdvancedControllerDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_AdvancedControllerCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); }
}
extern "C" void __cdecl webview2_fnAdvIsEmpty(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    AdvancedObj* o = advObjFromThis(argc, args);
    BOOL empty = (!o || !o->valid || !o->unit || !advUnitAlive(o->unit)) ? TRUE : FALSE;
    setRetBool(ret, empty);
}
extern "C" void __cdecl webview2_fnAdvGetBrowser(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args);
    if (!u) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)u);
}
extern "C" void __cdecl webview2_fnAdvGetDeveloperDOM(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args);
    if (!u) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)createDeveloperDomObj(u));
}
extern "C" void __cdecl webview2_fnAdvClearRef(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    AdvancedObj* o = advObjFromThis(argc, args);
    if (!o) { setRetBool(ret, FALSE); return; }
    o->valid = FALSE; o->unit = nullptr;
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnAdvCleanData(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args);
    if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advClearAll(u));
}
extern "C" void __cdecl webview2_fnAdvFilterModify(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advAddModRule(u, mArgInt(argc, args, 0), mArgText(argc, args, 1), mArgInt(argc, args, 2), mArgText(argc, args, 3), mArgText(argc, args, 4)));
}
extern "C" void __cdecl webview2_fnAdvFilterCancelModify(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advCancelModByTarget(u, mArgText(argc, args, 0)));
}
extern "C" void __cdecl webview2_fnAdvFilterCancelAllModify(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advCancelAllMods(u));
}
extern "C" void __cdecl webview2_fnAdvFilterReplaceData(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advAddReplRule(u, mArgInt(argc, args, 0), mArgText(argc, args, 1), mArgText(argc, args, 2), mArgText(argc, args, 3), FALSE, mArgText(argc, args, 4)));
}
extern "C" void __cdecl webview2_fnAdvFilterReplaceFile(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advAddReplRule(u, mArgInt(argc, args, 0), mArgText(argc, args, 1), mArgText(argc, args, 2), mArgText(argc, args, 3), TRUE, mArgText(argc, args, 4)));
}
extern "C" void __cdecl webview2_fnAdvFilterCancelReplace(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advCancelReplByTarget(u, mArgText(argc, args, 0)));
}
extern "C" void __cdecl webview2_fnAdvFilterCancelAllReplace(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advCancelAllRepls(u));
}
extern "C" void __cdecl webview2_fnAdvWebSocketEnable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    BOOL on = mArgBool(argc, args, 0);
    if (on && u->ready && u->wv) cdpEnableDomain(u, L"Network.enable");
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnAdvSetProxy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advSetProxy(u, mArgText(argc, args, 0), mArgText(argc, args, 1), mArgText(argc, args, 2)));
}
extern "C" void __cdecl webview2_fnAdvClearProxy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advClearProxy(u));
}
extern "C" void __cdecl webview2_fnAdvEnableExecEnv(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    AdvState* a = advGet(u); if (!a) { setRetBool(ret, FALSE); return; }
    BOOL on = mArgBool(argc, args, 0);
    a->execEnabled = on ? TRUE : FALSE;
    if (on && u->ready) advSubscribeExec(u, TRUE);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnAdvGetEnvList(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args);
    AdvState* a = advPeek(u);
    SB sb; sbInit(&sb); sbCh(&sb, '[');
    BOOL first = TRUE;
    if (a && a->execEnabled) {
        for (int i = 0; i < ADV_MAX_CTX; i++) {
            AdvExecCtx* c = &a->ctxs[i]; if (!c->used) continue;
            if (!first) sbCh(&sb, ','); first = FALSE;
            sbApp(&sb, "{\"id\":"); sbInt(&sb, c->id);
            sbApp(&sb, ",\"frameId\":"); advJsonQuoted(&sb, c->frameId);
            sbApp(&sb, ",\"name\":"); advJsonQuoted(&sb, c->name);
            sbApp(&sb, ",\"origin\":"); advJsonQuoted(&sb, c->origin); sbCh(&sb, '}');
        }
    }
    sbCh(&sb, ']');
    setRetText(ret, sb.p ? sb.p : "[]");
    sbFree(&sb);
}
static void advExecEvalCmd(Unit* u, int ctxId, const char* js, mdata_inf* ret) {
    const int cap = 32768;
    char* out = (char*)GlobalAlloc(GPTR, (SIZE_T)cap);
    if (!out) { setRetText(ret, ""); return; }
    out[0] = 0;
    BOOL ok = advEval(u, ctxId, js, 5000, out, cap);
    if (!ok) wvSetError(u, WV_ERR_FAILED, "Adv.ExecJS", "Runtime.evaluate failed or timed out");
    setRetText(ret, out);
    GlobalFree(out);
}
extern "C" void __cdecl webview2_fnAdvExecJS(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!u || !a || !a->execEnabled) { setRetText(ret, ""); return; }
    int ctxId = mArgInt(argc, args, 1);
    advExecEvalCmd(u, ctxId > 0 ? ctxId : 0, mArgText(argc, args, 0), ret);
}
extern "C" void __cdecl webview2_fnAdvExecJSFrameId(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!u || !a || !a->execEnabled) { setRetText(ret, ""); return; }
    AdvExecCtx* c = advFindDefaultCtxForFrame(a, mArgText(argc, args, 1));
    if (!c) { setRetText(ret, ""); return; }
    advExecEvalCmd(u, c->id, mArgText(argc, args, 0), ret);
}
extern "C" void __cdecl webview2_fnAdvExecJSFrameIndex(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!u || !a || !a->execEnabled) { setRetText(ret, ""); return; }
    char fid[128]; fid[0] = 0;
    if (!advFrameIdByIndex(a, mArgInt(argc, args, 1), fid, sizeof(fid))) { setRetText(ret, ""); return; }
    AdvExecCtx* c = advFindDefaultCtxForFrame(a, fid);
    if (!c) { setRetText(ret, ""); return; }
    advExecEvalCmd(u, c->id, mArgText(argc, args, 0), ret);
}
extern "C" void __cdecl webview2_fnAdvExecJSMainFrame(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!u || !a || !a->execEnabled) { setRetText(ret, ""); return; }
    advExecEvalCmd(u, 0, mArgText(argc, args, 0), ret);
}
extern "C" void __cdecl webview2_fnAdvExecJSAllFrames(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!u || !a || !a->execEnabled) { setRetText(ret, "[]"); return; }
    const char* js = mArgText(argc, args, 0);
    SB sb; sbInit(&sb); sbCh(&sb, '[');
    BOOL first = TRUE;
    char fid[128];
    for (int i = 0; i < ADV_MAX_CTX; i++) {
        if (!advFrameIdByIndex(a, i, fid, sizeof(fid))) break;
        AdvExecCtx* c = advFindDefaultCtxForFrame(a, fid);
        if (!c) continue;
        char* out = wvOutBuf(8192);
        BOOL ok = out ? advEval(u, c->id, js, 5000, out, 8192) : FALSE;
        if (!first) sbCh(&sb, ','); first = FALSE;
        sbApp(&sb, "{\"frameId\":"); advJsonQuoted(&sb, fid);
        sbApp(&sb, ",\"contextId\":"); sbInt(&sb, c->id);
        sbApp(&sb, ",\"success\":"); sbApp(&sb, ok ? "true" : "false");
        sbApp(&sb, ",\"result\":"); advJsonQuoted(&sb, out ? out : ""); sbCh(&sb, '}');
        if (out) GlobalFree(out);
    }
    sbCh(&sb, ']');
    setRetText(ret, sb.p ? sb.p : "[]");
    sbFree(&sb);
}
extern "C" void __cdecl webview2_fnAdvSendTouch(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advSendTouchRaw(u, mArgInt(argc, args, 0), mArgInt(argc, args, 1), mArgInt(argc, args, 2), mArgInt(argc, args, 3)));
}
extern "C" void __cdecl webview2_fnAdvTouchDown(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advSendTouchRaw(u, 0, mArgInt(argc, args, 0), mArgInt(argc, args, 1), 0));
}
extern "C" void __cdecl webview2_fnAdvTouchMove(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advSendTouchRaw(u, 1, mArgInt(argc, args, 0), mArgInt(argc, args, 1), 0));
}
extern "C" void __cdecl webview2_fnAdvTouchUp(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advSendTouchRaw(u, 3, mArgInt(argc, args, 0), mArgInt(argc, args, 1), 0));
}
extern "C" void __cdecl webview2_fnAdvTouchCancel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advSendTouchRaw(u, 2, mArgInt(argc, args, 0), mArgInt(argc, args, 1), 0));
}
extern "C" void __cdecl webview2_fnAdvTouchClick(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    int x = mArgInt(argc, args, 0), y = mArgInt(argc, args, 1), delay = mArgInt(argc, args, 2);
    if (delay <= 0) delay = 50;
    BOOL ok = advSendTouchRaw(u, 0, x, y, 0);
    advSleep(delay);
    ok = advSendTouchRaw(u, 3, x, y, 0) && ok;
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvSendKey(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advSendKeyRaw(u, mArgText(argc, args, 0), mArgInt(argc, args, 1), mArgText(argc, args, 2), mArgText(argc, args, 3), mArgText(argc, args, 4), mArgText(argc, args, 5), mArgText(argc, args, 6), mArgInt(argc, args, 7), mArgInt(argc, args, 8), mArgBool(argc, args, 9), mArgBool(argc, args, 10), mArgBool(argc, args, 11), mArgInt(argc, args, 12)));
}
extern "C" void __cdecl webview2_fnAdvKeyDown(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advKeyEventByVk(u, "keyDown", mArgInt(argc, args, 0), mArgInt(argc, args, 1), mArgBool(argc, args, 2)));
}
extern "C" void __cdecl webview2_fnAdvKeyUp(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advKeyEventByVk(u, "keyUp", mArgInt(argc, args, 0), mArgInt(argc, args, 1), mArgBool(argc, args, 2)));
}
extern "C" void __cdecl webview2_fnAdvKeyClick(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    int vk = mArgInt(argc, args, 0), mods = mArgInt(argc, args, 1), delay = mArgInt(argc, args, 2);
    BOOL keypad = mArgBool(argc, args, 3);
    if (delay <= 0) delay = 50;
    BOOL ok = advKeyEventByVk(u, "keyDown", vk, mods, keypad);
    advSleep(delay);
    ok = advKeyEventByVk(u, "keyUp", vk, mods, keypad) && ok;
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvKeyInputText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advKeyInsertText(u, mArgText(argc, args, 0), mArgInt(argc, args, 1)));
}
extern "C" void __cdecl webview2_fnAdvKeyInputChar(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advKeyInsertText(u, mArgText(argc, args, 0), 0));
}
extern "C" void __cdecl webview2_fnAdvSendMouse(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advSendMouseRaw(u, mArgText(argc, args, 0), mArgInt(argc, args, 1), mArgInt(argc, args, 2), mArgInt(argc, args, 3), mArgText(argc, args, 4), mArgInt(argc, args, 5), mArgInt(argc, args, 6), mArgInt(argc, args, 7), mArgInt(argc, args, 8), mArgText(argc, args, 9)));
}
static const char* advMouseButtonName(int t) { return t == 1 ? "middle" : t == 2 ? "right" : "left"; }
static int advMouseButtonMask(int t) { return t == 1 ? 4 : t == 2 ? 2 : 1; }
extern "C" void __cdecl webview2_fnAdvMouseDown(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    int x = mArgInt(argc, args, 0), y = mArgInt(argc, args, 1), t = mArgInt(argc, args, 2);
    setRetBool(ret, advSendMouseRaw(u, "mousePressed", x, y, 0, advMouseButtonName(t), advMouseButtonMask(t), 1, 0, 0, "mouse"));
}
extern "C" void __cdecl webview2_fnAdvMouseUp(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    int x = mArgInt(argc, args, 0), y = mArgInt(argc, args, 1), t = mArgInt(argc, args, 2);
    setRetBool(ret, advSendMouseRaw(u, "mouseReleased", x, y, 0, advMouseButtonName(t), 0, 1, 0, 0, "mouse"));
}
extern "C" void __cdecl webview2_fnAdvMouseClick(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    int x = mArgInt(argc, args, 0), y = mArgInt(argc, args, 1), t = mArgInt(argc, args, 2), delay = mArgInt(argc, args, 3);
    if (delay <= 0) delay = 50;
    BOOL ok = advSendMouseRaw(u, "mousePressed", x, y, 0, advMouseButtonName(t), advMouseButtonMask(t), 1, 0, 0, "mouse");
    advSleep(delay);
    ok = advSendMouseRaw(u, "mouseReleased", x, y, 0, advMouseButtonName(t), 0, 1, 0, 0, "mouse") && ok;
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvMouseMove(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advSendMouseRaw(u, "mouseMoved", mArgInt(argc, args, 0), mArgInt(argc, args, 1), 0, "none", 0, 0, 0, 0, "mouse"));
}
extern "C" void __cdecl webview2_fnAdvMouseWheel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advSendMouseRaw(u, "mouseWheel", mArgInt(argc, args, 0), mArgInt(argc, args, 1), 0, "none", 0, 0, mArgInt(argc, args, 2), mArgInt(argc, args, 3), "mouse"));
}
extern "C" void __cdecl webview2_fnAdvSetTouchEmulation(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    BOOL on = mArgBool(argc, args, 0);
    int cfg = mArgInt(argc, args, 1);
    SB p; sbInit(&p);
    sbApp(&p, "{\"enabled\":"); sbApp(&p, on ? "true" : "false");
    sbApp(&p, ",\"configuration\":"); advJsonQuoted(&p, cfg == 1 ? "desktop" : "mobile"); sbCh(&p, '}');
    BOOL ok = advCdpOk(u, "Emulation.setEmitTouchEventsForMouse", p.p ? p.p : "{}", 3000);
    sbFree(&p);
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvScreenshot(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advScreenshot(u, mArgText(argc, args, 0), mArgInt(argc, args, 1), mArgInt(argc, args, 2), mArgInt(argc, args, 3), mArgInt(argc, args, 4), mArgInt(argc, args, 5), mArgInt(argc, args, 6), mArgBool(argc, args, 7), mArgBool(argc, args, 8), mArgText(argc, args, 9)));
}
extern "C" void __cdecl webview2_fnAdvDevExec(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetInt(ret, 0); return; }
    Task* t = startCdpTask(u, mArgText(argc, args, 0), mArgText(argc, args, 1), TRUE, FALSE);
    setRetInt(ret, t ? t->id : 0);
}
extern "C" void __cdecl webview2_fnAdvDevSend(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    const char* msg = mArgText(argc, args, 0);
    char method[256]; method[0] = 0;
    char* params = wvOutBuf(16384);
    if (!params) { setRetBool(ret, FALSE); return; }
    copyA(params, "{}", 16384);
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (wParseJsonText(msg, &root) && root.type == WV_MAP && root.map) {
        for (int i = 0; i < root.map->count; i++) {
            WKV* kv = &root.map->items[i];
            if (strEq(kv->key, "method") && kv->value.type == WV_TEXT) copyA(method, kv->value.text ? kv->value.text : "", sizeof(method));
            else if (strEq(kv->key, "params") && (kv->value.type == WV_MAP || kv->value.type == WV_LIST)) wvalToJsonText(&kv->value, params, 16384);
        }
    }
    wvalFree(&root);
    if (!method[0]) { GlobalFree(params); setRetBool(ret, FALSE); return; }
    Task* t = startCdpTask(u, method, params, TRUE, FALSE);
    GlobalFree(params);
    setRetBool(ret, t != nullptr);
}
extern "C" void __cdecl webview2_fnAdvDevEnable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    if (u->ready && u->wv) { cdpEnableDomain(u, L"Runtime.enable"); cdpEnableDomain(u, L"Network.enable"); }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnAdvDevDisable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, TRUE);
}


// ---- CDP Debugger dynamic debugging ----
extern "C" void __cdecl webview2_fnAdvDebugEnable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    cdpSubscribe(u, "Debugger.paused", TRUE);
    cdpSubscribe(u, "Debugger.resumed", TRUE);
    cdpSubscribe(u, "Debugger.scriptParsed", TRUE);
    BOOL ok = advCdpOk(u, "Debugger.enable", "{}", 3000);
    AdvState* a = advGet(u); if (a && ok) a->debugEnabled = TRUE;
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvDebugDisable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    BOOL ok = advCdpOk(u, "Debugger.disable", "{}", 3000);
    AdvState* a = advPeek(u); if (a) { a->debugEnabled = FALSE; a->debugPaused = FALSE; }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvDebugSetBreakpoint(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    SB p; sbInit(&p);
    sbApp(&p, "{\"url\":"); advJsonQuoted(&p, mArgText(argc, args, 0));
    sbApp(&p, ",\"lineNumber\":"); sbInt(&p, mArgInt(argc, args, 1));
    int col = mArgInt(argc, args, 2);
    if (col > 0) { sbApp(&p, ",\"columnNumber\":"); sbInt(&p, col); }
    sbCh(&p, '}');
    BOOL ok = FALSE;
    char* res = advCdpCallDyn(u, "Debugger.setBreakpointByUrl", p.p ? p.p : "{}", 5000, &ok);
    sbFree(&p);
    char id[256]; id[0] = 0;
    if (ok && res) {
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (wParseJsonText(res, &root) && root.type == WV_MAP && root.map) {
            WValue* v = wvCdpGet(root.map, "breakpointId");
            if (v && v->type == WV_TEXT) copyA(id, v->text ? v->text : "", sizeof(id));
        }
        wvalFree(&root);
    }
    if (res) GlobalFree(res);
    setRetText(ret, id);
}
extern "C" void __cdecl webview2_fnAdvDebugRemoveBreakpoint(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"breakpointId\":"); advJsonQuoted(&p, mArgText(argc, args, 0)); sbCh(&p, '}');
    BOOL ok = advCdpOk(u, "Debugger.removeBreakpoint", p.p ? p.p : "{}", 5000);
    sbFree(&p); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvDebugPauseOnExceptions(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    int mode = mArgInt(argc, args, 0);
    const char* st = mode <= 0 ? "none" : (mode == 1 ? "uncaught" : "all");
    SB p; sbInit(&p); sbApp(&p, "{\"state\":"); advJsonQuoted(&p, st); sbCh(&p, '}');
    BOOL ok = advCdpOk(u, "Debugger.setPauseOnExceptions", p.p ? p.p : "{}", 5000);
    sbFree(&p); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvDebugContinue(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = advUnitFromThis(argc, args); setRetBool(ret, u && advCdpOk(u, "Debugger.resume", "{}", 5000)); }
extern "C" void __cdecl webview2_fnAdvDebugPause(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = advUnitFromThis(argc, args); setRetBool(ret, u && advCdpOk(u, "Debugger.pause", "{}", 5000)); }
extern "C" void __cdecl webview2_fnAdvDebugStepOver(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = advUnitFromThis(argc, args); setRetBool(ret, u && advCdpOk(u, "Debugger.stepOver", "{}", 5000)); }
extern "C" void __cdecl webview2_fnAdvDebugStepInto(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = advUnitFromThis(argc, args); setRetBool(ret, u && advCdpOk(u, "Debugger.stepInto", "{}", 5000)); }
extern "C" void __cdecl webview2_fnAdvDebugStepOut(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { Unit* u = advUnitFromThis(argc, args); setRetBool(ret, u && advCdpOk(u, "Debugger.stepOut", "{}", 5000)); }
extern "C" void __cdecl webview2_fnAdvDebugEvaluate(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!u || !a || !a->debugPauseJson) { setRetText(ret, ""); return; }
    char frameId[128]; frameId[0] = 0;
    int idx = mArgInt(argc, args, 1); if (idx < 0) idx = 0;
    WValue pr; zeroBytes(&pr, (unsigned)sizeof(pr)); pr.type = WV_NULL;
    if (wParseJsonText(a->debugPauseJson, &pr) && pr.type == WV_MAP && pr.map) {
        WValue* cf = wvCdpGet(pr.map, "callFrames");
        if (cf && cf->type == WV_LIST && cf->list && idx < cf->list->count) {
            WValue* f = &cf->list->items[idx];
            if (f->type == WV_MAP && f->map) { WValue* cid = wvCdpGet(f->map, "callFrameId"); if (cid && cid->type == WV_TEXT) copyA(frameId, cid->text ? cid->text : "", sizeof(frameId)); }
        }
    }
    wvalFree(&pr);
    if (!frameId[0]) { setRetText(ret, ""); return; }
    SB p; sbInit(&p);
    sbApp(&p, "{\"callFrameId\":"); advJsonQuoted(&p, frameId);
    sbApp(&p, ",\"expression\":"); advJsonQuoted(&p, mArgText(argc, args, 0));
    sbApp(&p, ",\"returnByValue\":true}");
    BOOL ok = FALSE;
    char* res = advCdpCallDyn(u, "Debugger.evaluateOnCallFrame", p.p ? p.p : "{}", 5000, &ok);
    sbFree(&p);
    char* out = (char*)GlobalAlloc(GPTR, 32768); out[0] = 0;
    if (ok && res && out) advParseEvalResult(res, out, 32768);
    setRetText(ret, out ? out : "");
    if (out) GlobalFree(out);
    if (res) GlobalFree(res);
}
extern "C" void __cdecl webview2_fnAdvDebugGetPause(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    setRetText(ret, (a && a->debugPauseJson) ? a->debugPauseJson : "");
}

// ---- network debugging ----
extern "C" void __cdecl webview2_fnAdvNetEmulate(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    BOOL off = mArgBool(argc, args, 0);
    int lat = mArgInt(argc, args, 1); if (lat < 0) lat = 0;
    int down = mArgInt(argc, args, 2); if (down <= 0) down = 100000;
    int up = mArgInt(argc, args, 3); if (up <= 0) up = 100000;
    SB p; sbInit(&p);
    sbApp(&p, "{\"offline\":"); sbApp(&p, off ? "true" : "false");
    sbApp(&p, ",\"latency\":"); sbInt(&p, lat);
    sbApp(&p, ",\"downloadThroughput\":"); sbInt(&p, down * 1024);
    sbApp(&p, ",\"uploadThroughput\":"); sbInt(&p, up * 1024); sbCh(&p, '}');
    BOOL ok = advCdpOk(u, "Network.emulateNetworkConditions", p.p ? p.p : "{}", 5000);
    sbFree(&p); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvNetBlockURLs(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    const char* list = mArgText(argc, args, 0);
    SB p; sbInit(&p); sbApp(&p, "{\"urls\":[");
    const char* q = list ? list : "";
    BOOL first = TRUE;
    while (*q) {
        while (*q == '\r' || *q == '\n' || *q == ',' || *q == ' ' || *q == '\t') q++;
        if (!*q) break;
        const char* st = q;
        while (*q && *q != '\r' && *q != '\n' && *q != ',' && *q != ' ' && *q != '\t') q++;
        int n = (int)(q - st);
        if (n > 0) {
            if (!first) sbCh(&p, ','); first = FALSE;
            advJsonQuotedN: ;
            char* tmp = (char*)GlobalAlloc(GPTR, (SIZE_T)(n + 1));
            if (tmp) { copyBytes(tmp, st, (unsigned)n); tmp[n] = 0; advJsonQuoted(&p, tmp); GlobalFree(tmp); }
        }
    }
    sbApp(&p, "]}");
    BOOL ok = advCdpOk(u, "Network.setBlockedURLs", p.p ? p.p : "{\"urls\":[]}", 5000);
    sbFree(&p); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvNetExtraHeaders(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"headers\":"); sbApp(&p, mArgText(argc, args, 0)); sbCh(&p, '}');
    BOOL ok = advCdpOk(u, "Network.setExtraHTTPHeaders", p.p ? p.p : "{\"headers\":{}}", 5000);
    sbFree(&p); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvNetGetResponseBody(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"requestId\":"); advJsonQuoted(&p, mArgText(argc, args, 0)); sbCh(&p, '}');
    BOOL ok = FALSE;
    char* res = advCdpCallDyn(u, "Network.getResponseBody", p.p ? p.p : "{}", 5000, &ok);
    sbFree(&p);
    char* out = nullptr; int outLen = 0;
    if (ok && res) {
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (wParseJsonText(res, &root) && root.type == WV_MAP && root.map) {
            WValue* bv = wvCdpGet(root.map, "body");
            WValue* b64v = wvCdpGet(root.map, "base64Encoded");
            BOOL b64 = (b64v && b64v->type == WV_BOOL) ? b64v->b : FALSE;
            if (bv && bv->type == WV_TEXT) {
                const char* body = bv->text ? bv->text : "";
                if (b64) {
                    int len = cLenA(body);
                    out = (char*)advBase64DecodeRange(body, len, &outLen);
                    if (out && outLen >= 0) { out[outLen] = 0; } else { outLen = 0; out = nullptr; }
                } else {
                    int len = cLenA(body);
                    out = (char*)GlobalAlloc(GPTR, (SIZE_T)(len + 1));
                    if (out) { copyBytes(out, body, (unsigned)len); out[len] = 0; outLen = len; }
                }
            }
        }
        wvalFree(&root);
    }
    if (res) GlobalFree(res);
    setRetText(ret, out ? out : "");
    if (out) GlobalFree(out);
}

extern "C" void __cdecl webview2_fnAdvFileChooserEnable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advGet(u);
    if (!u || !a) { setRetBool(ret, FALSE); return; }
    BOOL on = mArgBool(argc, args, 0);
    cdpSubscribe(u, "Page.fileChooserOpened", TRUE);
    advCdpOk(u, "Page.enable", "{}", 5000);
    BOOL ok = advCdpOk(u, "Page.setInterceptFileChooserDialog", on ? "{\"enabled\":true}" : "{\"enabled\":false}", 5000);
    if (ok) {
        a->fileChooserEnabled = on;
        if (!on) { a->fileChooserPending = FALSE; a->fileChooserNodeId = 0; a->fileChooserMode[0] = 0; }
    }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvFileChooserGetState(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!u || !a) { setRetText(ret, "{}"); return; }
    SB sb; sbInit(&sb);
    sbApp(&sb, "{\"enabled\":"); sbApp(&sb, a->fileChooserEnabled ? "true" : "false");
    sbApp(&sb, ",\"pending\":"); sbApp(&sb, a->fileChooserPending ? "true" : "false");
    sbApp(&sb, ",\"mode\":\""); sbJsonEsc(&sb, a->fileChooserMode); sbCh(&sb, '"');
    sbApp(&sb, ",\"backendNodeId\":"); sbInt(&sb, a->fileChooserNodeId); sbCh(&sb, '}');
    setRetText(ret, sb.p ? sb.p : "{}");
    sbFree(&sb);
}
extern "C" void __cdecl webview2_fnAdvFileChooserSetFiles(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!u || !a || !a->fileChooserPending || a->fileChooserNodeId <= 0) { setRetBool(ret, FALSE); return; }
    const char* input = mArgText(argc, args, 0);
    SB p; sbInit(&p);
    sbApp(&p, "{\"backendNodeId\":"); sbInt(&p, a->fileChooserNodeId); sbApp(&p, ",\"files\":[");
    BOOL first = TRUE;
    if (input && input[0] == '[') {
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (wParseJsonText(input, &root) && root.type == WV_LIST && root.list) {
            for (int i = 0; i < root.list->count; i++) {
                WValue* it = &root.list->items[i];
                if (it->type != WV_TEXT || !it->text) continue;
                if (!first) sbCh(&p, ','); first = FALSE;
                advJsonQuoted(&p, it->text);
            }
        }
        wvalFree(&root);
    } else if (input && input[0]) {
        const char* q = input;
        while (*q) {
            const char* e = q; while (*e && *e != '\r' && *e != '\n') e++;
            if (e > q) {
                char path[2048]; int n = (int)(e - q); if (n > 2047) n = 2047;
                for (int i = 0; i < n; i++) path[i] = q[i]; path[n] = 0;
                if (!first) sbCh(&p, ','); first = FALSE;
                advJsonQuoted(&p, path);
            }
            q = e; while (*q == '\r' || *q == '\n') q++;
        }
    }
    sbApp(&p, "]}");
    BOOL ok = advCdpOk(u, "DOM.setFileInputFiles", p.p ? p.p : "{}", 5000);
    sbFree(&p);
    if (ok) { a->fileChooserPending = FALSE; a->fileChooserNodeId = 0; a->fileChooserMode[0] = 0; }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvFileChooserCancel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!u || !a || !a->fileChooserPending || a->fileChooserNodeId <= 0) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p);
    sbApp(&p, "{\"backendNodeId\":"); sbInt(&p, a->fileChooserNodeId); sbApp(&p, ",\"files\":[]}");
    BOOL ok = advCdpOk(u, "DOM.setFileInputFiles", p.p ? p.p : "{}", 5000);
    sbFree(&p);
    a->fileChooserPending = FALSE; a->fileChooserNodeId = 0; a->fileChooserMode[0] = 0;
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvLogEnable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    AdvState* a = advGet(u); if (!a) { setRetBool(ret, FALSE); return; }
    a->logCapture = mArgBool(argc, args, 0);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnAdvLogSetRedact(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    AdvState* a = advGet(u); if (!a) { setRetBool(ret, FALSE); return; }
    a->logRedact = argc > 1 ? mArgBool(argc, args, 0) : TRUE;
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnAdvLogClear(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!a) { setRetBool(ret, FALSE); return; }
    advLogClearState(a);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnAdvLogGet(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!a) { setRetText(ret, "[]"); return; }
    int maxCount = mArgInt(argc, args, 0); if (maxCount <= 0) maxCount = 100; if (maxCount > 1000) maxCount = 1000;
    const char* kw = mArgText(argc, args, 1);
    SB out; sbInit(&out); sbCh(&out, '[');
    int emitted = 0;
    int start = a->logCount > maxCount ? a->logCount - maxCount : 0;
    for (int i = start; i < a->logCount && emitted < maxCount; i++) {
        AdvLogEntry* e = &a->logs[i];
        if (kw && kw[0] && !advStrContains(e->name, kw) && !advStrContains(e->data, kw)) continue;
        if (emitted) sbCh(&out, ',');
        sbApp(&out, "{\"ts\":"); sbInt(&out, e->ts);
        sbApp(&out, ",\"name\":"); advJsonQuoted(&out, e->name ? e->name : "");
        sbApp(&out, ",\"data\":"); advJsonQuoted(&out, e->data ? e->data : ""); sbCh(&out, '}');
        emitted++;
    }
    sbCh(&out, ']');
    setRetText(ret, out.p ? out.p : "[]"); sbFree(&out);
}

extern "C" void __cdecl webview2_fnAdvLogExport(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!a) { setRetBool(ret, FALSE); return; }
    const char* path = mArgText(argc, args, 0);
    if (!path || !path[0]) { setRetBool(ret, FALSE); return; }
    const int exportMax = 2 * 1024 * 1024;
    SB out; sbInit(&out); sbApp(&out, "{\"events\":[");
    BOOL first = TRUE;
    for (int i = 0; i < a->logCount; i++) {
        AdvLogEntry* e = &a->logs[i];
        int need = cLenA(e->name ? e->name : "") + cLenA(e->data ? e->data : "") * 2 + 64;
        if (out.len + need > exportMax) break;
        if (!first) sbCh(&out, ','); first = FALSE;
        sbApp(&out, "{\"ts\":"); sbInt(&out, e->ts);
        sbApp(&out, ",\"name\":"); advJsonQuoted(&out, e->name ? e->name : "");
        sbApp(&out, ",\"data\":"); advJsonQuoted(&out, e->data ? e->data : ""); sbCh(&out, '}');
    }
    sbApp(&out, "]}");
    wchar_t* wp = utf8Dup(path); BOOL ok = FALSE;
    if (wp) {
        HANDLE hf = CreateFileW(wp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf != INVALID_HANDLE_VALUE) {
            DWORD wr = 0; DWORD n = (DWORD)(out.len > 0 ? out.len : 0);
            ok = (n == 0) ? TRUE : (WriteFile(hf, out.p, n, &wr, nullptr) && wr == n);
            CloseHandle(hf);
        }
        GlobalFree(wp);
    }
    sbFree(&out); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvPerfEnable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, advCdpOk(u, mArgBool(argc, args, 0) ? "Performance.enable" : "Performance.disable", "{}", 5000));
}
extern "C" void __cdecl webview2_fnAdvPerfGetMetrics(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetText(ret, "{}"); return; }
    BOOL ok = FALSE; char* res = advCdpCallDyn(u, "Performance.getMetrics", "{}", 5000, &ok);
    setRetText(ret, (ok && res) ? res : "{}");
    if (res) GlobalFree(res);
}

extern "C" void __cdecl webview2_fnAdvPageMetrics(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u || !u->ready || !u->wv) { setRetText(ret, "{}"); return; }
    const char* js = "(function(){try{if(!window.__yjLongTasks){window.__yjLongTasks=[];try{new PerformanceObserver(function(l){l.getEntries().forEach(function(e){window.__yjLongTasks.push({start:e.startTime,duration:e.duration});});}).observe({entryTypes:['longtask']});}catch(e){}}var t=performance.timing||{};var nav=performance.getEntriesByType('navigation')[0]||{};var fcp=(performance.getEntriesByName('first-contentful-paint')[0]||{});var res=performance.getEntriesByType('resource')||[];return JSON.stringify({href:location.href,title:document.title,loadMs:navigationStartMs(),domMs:domMs(),fcpMs:fcp.startTime||0,resourceCount:res.length,longTaskCount:window.__yjLongTasks.length,longTasks:window.__yjLongTasks.slice(-10)});}catch(e){return JSON.stringify({error:String(e&&e.message||e)});}function navigationStartMs(){try{var nav=performance.getEntriesByType('navigation')[0];return nav&&nav.loadEventEnd?Math.round(nav.loadEventEnd): (performance.timing.loadEventEnd&&performance.timing.navigationStart?performance.timing.loadEventEnd-performance.timing.navigationStart:0);}catch(x){return 0;}}function domMs(){try{var nav=performance.getEntriesByType('navigation')[0];return nav&&nav.domContentLoadedEventEnd?Math.round(nav.domContentLoadedEventEnd):(performance.timing.domContentLoadedEventEnd&&performance.timing.navigationStart?performance.timing.domContentLoadedEventEnd-performance.timing.navigationStart:0);}catch(x){return 0;}}})()";
    char* out = (char*)GlobalAlloc(GPTR, 32768); if (!out) { setRetText(ret, "{}"); return; }
    out[0] = 0;
    BOOL ok = advEval(u, 0, js, 5000, out, 32768);
    if (!ok) wvSetError(u, WV_ERR_FAILED, "Adv.PageMetrics", "evaluate page metrics failed");
    setRetText(ret, ok ? out : "{}");
    GlobalFree(out);
}

struct HarTmp {
    BOOL used;
    char id[128];
    char url[1024];
    char method[32];
    int startTs;
    int endTs;
    int status;
    char statusText[128];
    char mime[128];
    char reqHeaders[2048];
    char respHeaders[2048];
    int encodedLen;
    BOOL failed;
    char errorText[256];
};
static void harGetMapText(WMap* m, const char* key, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    WValue* v = wvCdpGet(m, key);
    if (v && v->type == WV_TEXT) copyA(out, v->text ? v->text : "", cap);
}
static void harGetInt(WMap* m, const char* key, int* out) {
    WValue* v = wvCdpGet(m, key);
    if (v && v->type == WV_INT) *out = v->i;
    else if (v && v->type == WV_DOUBLE) *out = (int)v->dbl;
}
static HarTmp* harFind(HarTmp* arr, int n, const char* id) {
    for (int i = 0; i < n; i++) if (arr[i].used && strEq(arr[i].id, id)) return &arr[i];
    return nullptr;
}
static void harAppendHeaders(SB* sb, const char* headersJson) {
    sbCh(sb, '[');
    BOOL first = TRUE;
    if (headersJson && headersJson[0]) {
        WValue hv; zeroBytes(&hv, (unsigned)sizeof(hv)); hv.type = WV_NULL;
        if (wParseJsonText(headersJson, &hv) && hv.type == WV_MAP && hv.map) {
            for (int i = 0; i < hv.map->count; i++) {
                WKV* kv = &hv.map->items[i];
                if (!first) sbCh(sb, ','); first = FALSE;
                sbApp(sb, "{\"name\":"); advJsonQuoted(sb, kv->key);
                sbApp(sb, ",\"value\":");
                if (kv->value.type == WV_TEXT) advJsonQuoted(sb, kv->value.text ? kv->value.text : "");
                else if (kv->value.type == WV_INT) { sbCh(sb, '"'); sbInt(sb, kv->value.i); sbCh(sb, '"'); }
                else advJsonQuoted(sb, "");
                sbCh(sb, '}');
            }
        }
        wvalFree(&hv);
    }
    sbCh(sb, ']');
}
extern "C" void __cdecl webview2_fnAdvLogExportHAR(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    const char* path = mArgText(argc, args, 0);
    if (!a || !path || !path[0]) { setRetBool(ret, FALSE); return; }
    const int maxHar = 128;
    HarTmp* arr = (HarTmp*)GlobalAlloc(GPTR, (SIZE_T)sizeof(HarTmp) * maxHar);
    if (!arr) { setRetBool(ret, FALSE); return; }
    int n = 0;
    for (int li = 0; li < a->logCount; li++) {
        AdvLogEntry* le = &a->logs[li];
        if (!le->name || !le->data) continue;
        BOOL isReq = strEq(le->name, "Network.requestWillBeSent");
        BOOL isResp = strEq(le->name, "Network.responseReceived");
        BOOL isFin = strEq(le->name, "Network.loadingFinished");
        BOOL isFail = strEq(le->name, "Network.loadingFailed");
        if (!isReq && !isResp && !isFin && !isFail) continue;
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (!wParseJsonText(le->data, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); continue; }
        char id[128]; id[0] = 0; harGetMapText(root.map, "requestId", id, sizeof(id));
        if (id[0]) {
            HarTmp* e = harFind(arr, n, id);
            if (isReq) {
                if (!e && n < maxHar) { e = &arr[n++]; zeroBytes(e, (unsigned)sizeof(HarTmp)); e->used = TRUE; copyA(e->id, id, sizeof(e->id)); }
                if (e) {
                    e->startTs = le->ts;
                    WValue* req = wvCdpGet(root.map, "request");
                    if (req && req->type == WV_MAP && req->map) {
                        harGetMapText(req->map, "url", e->url, sizeof(e->url));
                        char tm[32]; tm[0] = 0; harGetMapText(req->map, "method", tm, sizeof(tm)); copyA(e->method, tm[0] ? tm : "GET", sizeof(e->method));
                        WValue* hdrs = wvCdpGet(req->map, "headers");
                        if (hdrs) wvalToJsonText(hdrs, e->reqHeaders, sizeof(e->reqHeaders));
                    }
                }
            } else if (e) {
                if (isResp) {
                    WValue* resp = wvCdpGet(root.map, "response");
                    if (resp && resp->type == WV_MAP && resp->map) {
                        harGetInt(resp->map, "status", &e->status);
                        harGetMapText(resp->map, "statusText", e->statusText, sizeof(e->statusText));
                        harGetMapText(resp->map, "mimeType", e->mime, sizeof(e->mime));
                        WValue* hdrs = wvCdpGet(resp->map, "headers");
                        if (hdrs) wvalToJsonText(hdrs, e->respHeaders, sizeof(e->respHeaders));
                    }
                } else if (isFin) {
                    e->endTs = le->ts; harGetInt(root.map, "encodedDataLength", &e->encodedLen);
                } else if (isFail) {
                    e->endTs = le->ts; e->failed = TRUE; harGetMapText(root.map, "errorText", e->errorText, sizeof(e->errorText));
                }
            }
        }
        wvalFree(&root);
    }
    SB out; sbInit(&out);
    sbApp(&out, "{\"log\":{\"version\":\"1.2\",\"creator\":{\"name\":\"WebView2SupportLib\",\"version\":\"4.11\"},\"entries\":[");
    BOOL first = TRUE;
    for (int i = 0; i < n; i++) {
        HarTmp* e = &arr[i];
        if (!e->used) continue;
        if (!first) sbCh(&out, ','); first = FALSE;
        int timeMs = (e->endTs >= e->startTs) ? (e->endTs - e->startTs) : 0;
        sbApp(&out, "{\"startedDateTime\":\"ts:"); sbInt(&out, e->startTs); sbApp(&out, "\",\"time\":"); sbInt(&out, timeMs);
        sbApp(&out, ",\"request\":{\"method\":"); advJsonQuoted(&out, e->method[0] ? e->method : "GET");
        sbApp(&out, ",\"url\":"); advJsonQuoted(&out, e->url);
        sbApp(&out, ",\"httpVersion\":\"HTTP/1.1\",\"headers\":"); harAppendHeaders(&out, e->reqHeaders);
        sbApp(&out, ",\"queryString\":[],\"cookies\":[],\"headersSize\":-1,\"bodySize\":-1}");
        sbApp(&out, ",\"response\":{\"status\":"); sbInt(&out, e->status);
        sbApp(&out, ",\"statusText\":"); advJsonQuoted(&out, e->statusText);
        sbApp(&out, ",\"httpVersion\":\"HTTP/1.1\",\"headers\":"); harAppendHeaders(&out, e->respHeaders);
        sbApp(&out, ",\"content\":{\"size\":"); sbInt(&out, e->encodedLen); sbApp(&out, ",\"mimeType\":"); advJsonQuoted(&out, e->mime);
        sbApp(&out, "},\"redirectURL\":\"\",\"headersSize\":-1,\"bodySize\":-1}");
        sbApp(&out, ",\"cache\":{},\"timings\":{\"wait\":"); sbInt(&out, timeMs); sbApp(&out, ",\"receive\":0,\"send\":0}");
        if (e->failed) { sbApp(&out, ",\"_error\":"); advJsonQuoted(&out, e->errorText); }
        sbCh(&out, '}');
    }
    sbApp(&out, "]}}");
    wchar_t* wp = utf8Dup(path); BOOL ok = FALSE;
    if (wp) {
        HANDLE hf = CreateFileW(wp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf != INVALID_HANDLE_VALUE) { DWORD wr = 0; DWORD wn = (DWORD)(out.len > 0 ? out.len : 0); ok = (wn == 0) ? TRUE : (WriteFile(hf, out.p, wn, &wr, nullptr) && wr == wn); CloseHandle(hf); }
        GlobalFree(wp);
    }
    sbFree(&out); GlobalFree(arr); setRetBool(ret, ok);
}
