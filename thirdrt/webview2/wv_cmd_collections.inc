// auto-split from wv_commands.inc v4.10
// ---------------------------------------------------------------------------
// WebMap / WebList classes
// ---------------------------------------------------------------------------
static WebMapObj* wmFromThis(std::int32_t argc, mdata_inf* args) {
    uintptr_t* obj = thisObj(argc, args);
    return obj ? getWebMapObj((int)obj[0]) : nullptr;
}
static WebListObj* wlFromThis(std::int32_t argc, mdata_inf* args) {
    uintptr_t* obj = thisObj(argc, args);
    return obj ? getWebListObj((int)obj[0]) : nullptr;
}
static void wvalReturnText(mdata_inf* ret, const WValue* v) {
    if (!v || v->type == WV_NULL) { setRetText(ret, ""); return; }
    if (v->type == WV_TEXT) { setRetText(ret, v->text ? v->text : ""); return; }
    if (v->type == WV_INT) { char b[32]; wsprintfA(b, "%d", v->i); setRetText(ret, b); return; }
    if (v->type == WV_BOOL) { setRetText(ret, v->b ? "true" : "false"); return; }
    if (v->type == WV_DOUBLE) { SB sb; sbInit(&sb); wwriteJsonDouble(&sb, v->dbl); setRetText(ret, sb.p ? sb.p : ""); sbFree(&sb); return; }
    char* out = wvOutBuf(65536); if (out) wvalToJsonText(v, out, 65536); wvRetOwnedText(ret, out);
}
static void wmRetMapClone(mdata_inf* ret, WMap* m) {
    if (!m) { setRetClassVal(ret, 0); return; }
    int h = createWebMapObj(); WebMapObj* o = getWebMapObj(h);
    if (o) { if (o->map) webMapFree(o->map); o->map = webMapClone(m); if (!o->map) o->map = webMapNew(); }
    setRetClassVal(ret, (uintptr_t)h);
}
static void wlRetListClone(mdata_inf* ret, WList* l) {
    if (!l) { setRetClassVal(ret, 0); return; }
    int h = createWebListObj(); WebListObj* o = getWebListObj(h);
    if (o) { if (o->list) webListFree(o->list); o->list = webListClone(l); if (!o->list) o->list = webListNew(); }
    setRetClassVal(ret, (uintptr_t)h);
}
static int wmCloneFromHandle(int srcH) {
    WebMapObj* s = getWebMapObj(srcH); if (!s) return 0;
    int h = createWebMapObj(); WebMapObj* o = getWebMapObj(h); if (!o) return 0;
    if (o->map) webMapFree(o->map); o->map = webMapClone(s->map); if (!o->map) o->map = webMapNew();
    return h;
}
static int wlCloneFromHandle(int srcH) {
    WebListObj* s = getWebListObj(srcH); if (!s) return 0;
    int h = createWebListObj(); WebListObj* o = getWebListObj(h); if (!o) return 0;
    if (o->list) webListFree(o->list); o->list = webListClone(s->list); if (!o->list) o->list = webListNew();
    return h;
}
extern "C" void __cdecl webview2_fn_WebMapCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = (uintptr_t)createWebMapObj(); }
extern "C" void __cdecl webview2_fn_WebMapDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_WebMapCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    d[0] = (s && s[0]) ? (uintptr_t)wmCloneFromHandle((int)s[0]) : 0;
}
extern "C" void __cdecl webview2_fnWmIsEmpty(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); setRetBool(ret, !o || !o->map || o->map->count == 0);
}
extern "C" void __cdecl webview2_fnWmClear(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); if (!o || !o->map) { setRetBool(ret, FALSE); return; }
    for (int i = 0; i < o->map->count; i++) { if (o->map->items[i].key) GlobalFree(o->map->items[i].key); wvalFree(&o->map->items[i].value); }
    o->map->count = 0; setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnWmCount(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); setRetInt(ret, (o && o->map) ? o->map->count : 0);
}
extern "C" void __cdecl webview2_fnWmExists(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); setRetBool(ret, o && o->map && wmapFind(o->map, mArgText(argc, args, 0)) >= 0);
}
extern "C" void __cdecl webview2_fnWmDelete(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); setRetBool(ret, o && o->map && wmapDelete(o->map, mArgText(argc, args, 0)));
}
extern "C" void __cdecl webview2_fnWmGetText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); WValue d; WValue* v = wvalByKeyMap(o ? o->map : nullptr, mArgText(argc, args, 0), &d);
    wvalReturnText(ret, v);
}
extern "C" void __cdecl webview2_fnWmGetInt(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); WValue d; WValue* v = wvalByKeyMap(o ? o->map : nullptr, mArgText(argc, args, 0), &d);
    setRetInt(ret, wvalToInt(v));
}
extern "C" void __cdecl webview2_fnWmGetDouble(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); WValue d; WValue* v = wvalByKeyMap(o ? o->map : nullptr, mArgText(argc, args, 0), &d);
    setRetDouble(ret, wvalToDouble(v));
}
extern "C" void __cdecl webview2_fnWmGetBool(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); WValue d; WValue* v = wvalByKeyMap(o ? o->map : nullptr, mArgText(argc, args, 0), &d);
    setRetBool(ret, wvalToBool(v));
}
extern "C" void __cdecl webview2_fnWmGetKeys(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args);
    int h = createWebListObj(); WebListObj* l = getWebListObj(h);
    if (l && l->list && o && o->map) {
        for (int i = 0; i < o->map->count; i++) {
            WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL;
            wvalSetText(&v, o->map->items[i].key);
            wlistAppend(l->list, &v);
            wvalFree(&v);
        }
    }
    setRetClassVal(ret, (uintptr_t)h);
}
extern "C" void __cdecl webview2_fnWmGetMap(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); WValue d; WValue* v = wvalByKeyMap(o ? o->map : nullptr, mArgText(argc, args, 0), &d);
    wmRetMapClone(ret, (v && v->type == WV_MAP) ? v->map : nullptr);
}
extern "C" void __cdecl webview2_fnWmGetList(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); WValue d; WValue* v = wvalByKeyMap(o ? o->map : nullptr, mArgText(argc, args, 0), &d);
    wlRetListClone(ret, (v && v->type == WV_LIST) ? v->list : nullptr);
}
extern "C" void __cdecl webview2_fnWmGetJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); WValue d; WValue* v = wvalByKeyMap(o ? o->map : nullptr, mArgText(argc, args, 0), &d);
    char* out = wvOutBuf(65536); if (out) wvalToJsonText(v, out, 65536); wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnWmSetText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); if (!o || !o->map) { setRetBool(ret, FALSE); return; }
    WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetText(&v, mArgText(argc, args, 1));
    BOOL ok = wmapSet(o->map, mArgText(argc, args, 0), &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWmSetInt(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); if (!o || !o->map) { setRetBool(ret, FALSE); return; }
    WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetInt(&v, mArgInt(argc, args, 1));
    BOOL ok = wmapSet(o->map, mArgText(argc, args, 0), &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWmSetDouble(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); if (!o || !o->map) { setRetBool(ret, FALSE); return; }
    WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetDouble(&v, mArgDouble(argc, args, 1));
    BOOL ok = wmapSet(o->map, mArgText(argc, args, 0), &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWmSetBool(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); if (!o || !o->map) { setRetBool(ret, FALSE); return; }
    WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetBool(&v, mArgBool(argc, args, 1));
    BOOL ok = wmapSet(o->map, mArgText(argc, args, 0), &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWmSetNull(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); if (!o || !o->map) { setRetBool(ret, FALSE); return; }
    WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL;
    setRetBool(ret, wmapSet(o->map, mArgText(argc, args, 0), &v));
}
extern "C" void __cdecl webview2_fnWmSetJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); if (!o || !o->map) { setRetBool(ret, FALSE); return; }
    WValue v; if (!wParseJsonText(mArgText(argc, args, 1), &v)) { setRetBool(ret, FALSE); return; }
    BOOL ok = wmapSet(o->map, mArgText(argc, args, 0), &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWmFromJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); if (!o || !o->map) { setRetBool(ret, FALSE); return; }
    WValue v; if (!wParseJsonText(mArgText(argc, args, 0), &v) || v.type != WV_MAP || !v.map) { wvalFree(&v); setRetBool(ret, FALSE); return; }
    webMapFree(o->map); o->map = v.map; v.map = nullptr; wvalFree(&v); setRetBool(ret, TRUE);
}
static void wmToJsonRet(mdata_inf* ret, WebMapObj* o) {
    char* out = wvOutBuf(65536);
    if (out && o && o->map) {
        WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_MAP; v.map = o->map;
        wvalToJsonText(&v, out, 65536);
    }
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnWmToJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { wmToJsonRet(ret, wmFromThis(argc, args)); }
extern "C" void __cdecl webview2_fnWmToText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { wmToJsonRet(ret, wmFromThis(argc, args)); }
extern "C" void __cdecl webview2_fnWmMerge(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebMapObj* o = wmFromThis(argc, args); if (!o || !o->map) { setRetBool(ret, FALSE); return; }
    uintptr_t* srcObj = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    WebMapObj* s = (srcObj && srcObj[0]) ? getWebMapObj((int)srcObj[0]) : nullptr;
    if (!s || !s->map) { setRetBool(ret, FALSE); return; }
    BOOL ok = TRUE;
    for (int i = 0; i < s->map->count; i++) { if (!wmapSet(o->map, s->map->items[i].key, &s->map->items[i].value)) { ok = FALSE; break; } }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fn_WebListCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = (uintptr_t)createWebListObj(); }
extern "C" void __cdecl webview2_fn_WebListDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_WebListCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    d[0] = (s && s[0]) ? (uintptr_t)wlCloneFromHandle((int)s[0]) : 0;
}
extern "C" void __cdecl webview2_fnWlIsEmpty(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); setRetBool(ret, !o || !o->list || o->list->count == 0);
}
extern "C" void __cdecl webview2_fnWlClear(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); if (!o || !o->list) { setRetBool(ret, FALSE); return; }
    for (int i = 0; i < o->list->count; i++) wvalFree(&o->list->items[i]);
    o->list->count = 0; setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnWlCount(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); setRetInt(ret, (o && o->list) ? o->list->count : 0);
}
static BOOL wlAppendVal(WebListObj* o, WValue* v) { return (o && o->list && wlistAppend(o->list, v)) ? TRUE : FALSE; }
extern "C" void __cdecl webview2_fnWlAddText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetText(&v, mArgText(argc, args, 0));
    BOOL ok = wlAppendVal(o, &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWlAddInt(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetInt(&v, mArgInt(argc, args, 0));
    BOOL ok = wlAppendVal(o, &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWlAddDouble(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetDouble(&v, mArgDouble(argc, args, 0));
    BOOL ok = wlAppendVal(o, &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWlAddBool(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetBool(&v, mArgBool(argc, args, 0));
    BOOL ok = wlAppendVal(o, &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWlAddNull(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL;
    setRetBool(ret, wlAppendVal(o, &v));
}
extern "C" void __cdecl webview2_fnWlAddJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); WValue v; if (!wParseJsonText(mArgText(argc, args, 0), &v)) { setRetBool(ret, FALSE); return; }
    BOOL ok = wlAppendVal(o, &v); wvalFree(&v); setRetBool(ret, ok);
}
static BOOL wlInsertVal(WebListObj* o, int idx, WValue* v) { return (o && o->list && wlistInsert(o->list, idx, v)) ? TRUE : FALSE; }
extern "C" void __cdecl webview2_fnWlInsertText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetText(&v, mArgText(argc, args, 1));
    BOOL ok = wlInsertVal(o, mArgInt(argc, args, 0), &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWlInsertInt(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetInt(&v, mArgInt(argc, args, 1));
    BOOL ok = wlInsertVal(o, mArgInt(argc, args, 0), &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWlInsertDouble(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetDouble(&v, mArgDouble(argc, args, 1));
    BOOL ok = wlInsertVal(o, mArgInt(argc, args, 0), &v); wvalFree(&v); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnWlInsertBool(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_NULL; wvalSetBool(&v, mArgBool(argc, args, 1));
    BOOL ok = wlInsertVal(o, mArgInt(argc, args, 0), &v); wvalFree(&v); setRetBool(ret, ok);
}
static WValue* wlAt(WebListObj* o, std::int32_t argc, mdata_inf* args, WValue* d) {
    return wvalByIdxList(o ? o->list : nullptr, mArgInt(argc, args, 0), d);
}
extern "C" void __cdecl webview2_fnWlGetText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue d; WValue* v = wlAt(wlFromThis(argc, args), argc, args, &d); wvalReturnText(ret, v);
}
extern "C" void __cdecl webview2_fnWlGetInt(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue d; WValue* v = wlAt(wlFromThis(argc, args), argc, args, &d); setRetInt(ret, wvalToInt(v));
}
extern "C" void __cdecl webview2_fnWlGetDouble(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue d; WValue* v = wlAt(wlFromThis(argc, args), argc, args, &d); setRetDouble(ret, wvalToDouble(v));
}
extern "C" void __cdecl webview2_fnWlGetBool(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue d; WValue* v = wlAt(wlFromThis(argc, args), argc, args, &d); setRetBool(ret, wvalToBool(v));
}
extern "C" void __cdecl webview2_fnWlGetMap(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue d; WValue* v = wlAt(wlFromThis(argc, args), argc, args, &d); wmRetMapClone(ret, (v && v->type == WV_MAP) ? v->map : nullptr);
}
extern "C" void __cdecl webview2_fnWlGetList(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue d; WValue* v = wlAt(wlFromThis(argc, args), argc, args, &d); wlRetListClone(ret, (v && v->type == WV_LIST) ? v->list : nullptr);
}
extern "C" void __cdecl webview2_fnWlGetJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue d; WValue* v = wlAt(wlFromThis(argc, args), argc, args, &d); char* out = wvOutBuf(65536); if (out) wvalToJsonText(v, out, 65536); wvRetOwnedText(ret, out);
}
static WValue* wlSetAt(WebListObj* o, std::int32_t argc, mdata_inf* args) {
    if (!o || !o->list) return nullptr;
    int idx = mArgInt(argc, args, 0);
    if (idx < 0 || idx >= o->list->count) return nullptr;
    return &o->list->items[idx];
}
extern "C" void __cdecl webview2_fnWlSetText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue* p = wlSetAt(wlFromThis(argc, args), argc, args); if (!p) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, wvalSetText(p, mArgText(argc, args, 1)));
}
extern "C" void __cdecl webview2_fnWlSetInt(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue* p = wlSetAt(wlFromThis(argc, args), argc, args); if (!p) { setRetBool(ret, FALSE); return; }
    wvalSetInt(p, mArgInt(argc, args, 1)); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnWlSetDouble(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue* p = wlSetAt(wlFromThis(argc, args), argc, args); if (!p) { setRetBool(ret, FALSE); return; }
    wvalSetDouble(p, mArgDouble(argc, args, 1)); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnWlSetBool(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue* p = wlSetAt(wlFromThis(argc, args), argc, args); if (!p) { setRetBool(ret, FALSE); return; }
    wvalSetBool(p, mArgBool(argc, args, 1)); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnWlSetNull(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue* p = wlSetAt(wlFromThis(argc, args), argc, args); if (!p) { setRetBool(ret, FALSE); return; }
    wvalSetNull(p); setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnWlSetJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WValue* p = wlSetAt(wlFromThis(argc, args), argc, args); if (!p) { setRetBool(ret, FALSE); return; }
    WValue v; if (!wParseJsonText(mArgText(argc, args, 1), &v)) { setRetBool(ret, FALSE); return; }
    wvalFree(p); *p = v; setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnWlDelete(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); setRetBool(ret, o && o->list && wlistDelete(o->list, mArgInt(argc, args, 0)));
}
extern "C" void __cdecl webview2_fnWlFromJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); if (!o || !o->list) { setRetBool(ret, FALSE); return; }
    WValue v; if (!wParseJsonText(mArgText(argc, args, 0), &v) || v.type != WV_LIST || !v.list) { wvalFree(&v); setRetBool(ret, FALSE); return; }
    webListFree(o->list); o->list = v.list; v.list = nullptr; wvalFree(&v); setRetBool(ret, TRUE);
}
static void wlToJsonRet(mdata_inf* ret, WebListObj* o) {
    char* out = wvOutBuf(65536);
    if (out && o && o->list) { WValue v; zeroBytes(&v, (unsigned)sizeof(v)); v.type = WV_LIST; v.list = o->list; wvalToJsonText(&v, out, 65536); }
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnWlToJson(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { wlToJsonRet(ret, wlFromThis(argc, args)); }
extern "C" void __cdecl webview2_fnWlToText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { wlToJsonRet(ret, wlFromThis(argc, args)); }
extern "C" void __cdecl webview2_fnWlFindText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); if (!o || !o->list) { setRetInt(ret, -1); return; }
    const char* needle = mArgText(argc, args, 0); int start = mArgInt(argc, args, 1); if (start < 0) start = 0;
    int found = -1;
    for (int i = start; i < o->list->count; i++) {
        WValue* v = &o->list->items[i];
        if (v->type == WV_TEXT && strEq(v->text ? v->text : "", needle)) { found = i; break; }
    }
    setRetInt(ret, found);
}
extern "C" void __cdecl webview2_fnWlJoinText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    WebListObj* o = wlFromThis(argc, args); const char* sep = mArgText(argc, args, 0);
    SB sb; sbInit(&sb);
    if (o && o->list) {
        for (int i = 0; i < o->list->count; i++) {
            if (i) sbApp(&sb, sep);
            WValue* v = &o->list->items[i];
            if (v->type == WV_TEXT) sbApp(&sb, v->text ? v->text : "");
            else if (v->type == WV_INT) { char b[32]; wsprintfA(b, "%d", v->i); sbApp(&sb, b); }
            else if (v->type == WV_BOOL) sbApp(&sb, v->b ? "true" : "false");
            else if (v->type == WV_DOUBLE) wwriteJsonDouble(&sb, v->dbl);
        }
    }
    setRetText(ret, sb.p ? sb.p : ""); sbFree(&sb);
}

