// wv_cmd_envstate.inc - environment templates, storage state import/export
static EnvTemplateObj* etFromThis(std::int32_t argc, mdata_inf* args) {
    uintptr_t* obj = thisObj(argc, args);
    return obj ? getEnvTemplate((int)obj[0]) : nullptr;
}
static BOOL ecoWriteFileAll(const char* path, const char* data, int len) {
    if (!path || !path[0]) return FALSE;
    wchar_t* wp = utf8Dup(path);
    if (!wp) return FALSE;
    HANDLE h = CreateFileW(wp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    GlobalFree(wp);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    DWORD wr = 0;
    BOOL ok = (len <= 0) ? TRUE : (WriteFile(h, data, (DWORD)len, &wr, nullptr) && wr == (DWORD)len);
    CloseHandle(h);
    return ok;
}
static long long ecoParseLongLong(const char* s) {
    if (!s) return 0;
    while (*s == ' ' || *s == '\t') s++;
    int neg = 0; if (*s == '-') { neg = 1; s++; }
    unsigned long v = 0;
    while (*s >= '0' && *s <= '9') { v = v * 10u + (unsigned)(*s - '0'); s++; }
    return neg ? -(long long)v : (long long)v;
}
static double ecoParseDouble(const char* s) {
    if (!s) return 0.0;
    while (*s == ' ' || *s == '\t') s++;
    int neg = 0; if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') s++;
    double v = 0.0;
    while (*s >= '0' && *s <= '9') { v = v * 10.0 + (double)(*s - '0'); s++; }
    if (*s == '.') {
        s++; double f = 0.1;
        while (*s >= '0' && *s <= '9') { v += (double)(*s - '0') * f; f *= 0.1; s++; }
    }
    if (*s == 'e' || *s == 'E') {
        s++; int eneg = 0; if (*s == '-') { eneg = 1; s++; } else if (*s == '+') s++;
        int e = 0; while (*s >= '0' && *s <= '9') { e = e * 10 + (*s - '0'); s++; }
        while (e-- > 0) v = eneg ? v / 10.0 : v * 10.0;
    }
    return neg ? -v : v;
}
static const char* ecoMapText(WMap* m, const char* key, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!m || !key) return "";
    WValue* v = wvCdpGet(m, key);
    if (!v) return "";
    if (v->type == WV_TEXT) { copyA(out, v->text ? v->text : "", cap); return out; }
    if (v->type == WV_INT) { wsprintfA(out, "%d", v->i); return out; }
    if (v->type == WV_DOUBLE) { SB tb; sbInit(&tb); wwriteJsonDouble(&tb, v->dbl); copyA(out, tb.p ? tb.p : "0", cap); sbFree(&tb); return out; }
    if (v->type == WV_BOOL) { copyA(out, v->b ? "true" : "false", cap); return out; }
    return "";
}
static int ecoMapInt(WMap* m, const char* key, int defVal) {
    if (!m || !key) return defVal;
    WValue* v = wvCdpGet(m, key);
    if (!v) return defVal;
    if (v->type == WV_INT) return v->i;
    if (v->type == WV_DOUBLE) return (int)v->dbl;
    if (v->type == WV_TEXT) return (int)ecoParseLongLong(v->text);
    return defVal;
}
static double ecoMapDouble(WMap* m, const char* key, double defVal) {
    if (!m || !key) return defVal;
    WValue* v = wvCdpGet(m, key);
    if (!v) return defVal;
    if (v->type == WV_DOUBLE) return v->dbl;
    if (v->type == WV_INT) return (double)v->i;
    if (v->type == WV_TEXT) return ecoParseDouble(v->text);
    return defVal;
}
static BOOL ecoMapBool(WMap* m, const char* key, BOOL defVal) {
    if (!m || !key) return defVal;
    WValue* v = wvCdpGet(m, key);
    if (!v) return defVal;
    if (v->type == WV_BOOL) return v->b ? TRUE : FALSE;
    if (v->type == WV_INT) return v->i != 0 ? TRUE : FALSE;
    return defVal;
}
static void ecoValueJson(WMap* m, const char* key, char* out, int cap, const char* defVal) {
    if (out && cap > 0) out[0] = 0;
    if (!m || !key) { if (out && cap > 0) copyA(out, defVal ? defVal : "", cap); return; }
    WValue* v = wvCdpGet(m, key);
    if (!v || v->type == WV_NULL) { if (out && cap > 0) copyA(out, defVal ? defVal : "", cap); return; }
    if (v->type == WV_TEXT) { copyA(out, v->text ? v->text : "", cap); return; }
    if (v->type == WV_MAP || v->type == WV_LIST) { wvalToJsonText(v, out, cap); return; }
    if (v->type == WV_BOOL) { copyA(out, v->b ? "true" : "false", cap); return; }
    if (v->type == WV_INT) { wsprintfA(out, "%d", v->i); return; }
    if (v->type == WV_DOUBLE) { SB tb; sbInit(&tb); wwriteJsonDouble(&tb, v->dbl); copyA(out, tb.p ? tb.p : "0", cap); sbFree(&tb); return; }
}

extern "C" void __cdecl webview2_fn_EnvTemplateCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = (uintptr_t)createEnvTemplateObj();
}
extern "C" void __cdecl webview2_fn_EnvTemplateDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]);
}
extern "C" void __cdecl webview2_fn_EnvTemplateCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    EnvTemplateObj* src = (s && s[0]) ? getEnvTemplate((int)s[0]) : nullptr;
    if (!src) { d[0] = 0; return; }
    int h = createEnvTemplateObj(); d[0] = (uintptr_t)h;
    EnvTemplateObj* dst = h ? getEnvTemplate(h) : nullptr;
    if (dst) { *dst = *src; dst->used = TRUE; dst->handle = h; }
}
extern "C" void __cdecl webview2_fnEtReset(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    EnvTemplateObj* o = etFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; }
    int h = o->handle; zeroBytes(o, (unsigned)sizeof(EnvTemplateObj));
    o->used = TRUE; o->handle = h; o->viewportScale = 1.0; o->geoAcc = 100.0;
    copyA(o->extraHeaders, "{}", sizeof(o->extraHeaders));
    copyA(o->permissions, "[]", sizeof(o->permissions));
    copyA(o->extensions, "[]", sizeof(o->extensions));
    setRetBool(ret, TRUE);
}
#define ET_STR_METHODS(fnName, field) \
extern "C" void __cdecl webview2_fnEtSet##fnName(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { \
    EnvTemplateObj* o = etFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; } \
    copyA(o->field, mArgText(argc, args, 0), sizeof(o->field)); setRetBool(ret, TRUE); \
} \
extern "C" void __cdecl webview2_fnEtGet##fnName(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { \
    EnvTemplateObj* o = etFromThis(argc, args); setRetText(ret, o ? o->field : ""); \
}
ET_STR_METHODS(ProfileName, profileName)
ET_STR_METHODS(CacheDir, cacheDir)
ET_STR_METHODS(Args, args)
ET_STR_METHODS(Proxy, proxy)
ET_STR_METHODS(UserAgent, userAgent)
ET_STR_METHODS(Locale, locale)
ET_STR_METHODS(Timezone, timezone)
ET_STR_METHODS(DownloadDir, downloadDir)
ET_STR_METHODS(ExtraHeadersJSON, extraHeaders)
ET_STR_METHODS(PermissionsJSON, permissions)
ET_STR_METHODS(ExtensionsJSON, extensions)
ET_STR_METHODS(UserTag, userTag)
ET_STR_METHODS(ExtraData, extraData)
#undef ET_STR_METHODS
extern "C" void __cdecl webview2_fnEtSetViewport(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    EnvTemplateObj* o = etFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; }
    o->viewportW = mArgInt(argc, args, 0); o->viewportH = mArgInt(argc, args, 1);
    if (o->viewportW < 0) o->viewportW = 0; if (o->viewportH < 0) o->viewportH = 0;
    o->viewportScale = argc > 2 ? mArgDouble(argc, args, 2) : 1.0;
    if (o->viewportScale <= 0) o->viewportScale = 1.0;
    o->viewportMobile = argc > 3 ? mArgBool(argc, args, 3) : FALSE;
    o->viewportSet = (o->viewportW > 0 && o->viewportH > 0) ? TRUE : FALSE;
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnEtGetViewportJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    EnvTemplateObj* o = etFromThis(argc, args);
    SB sb; sbInit(&sb);
    sbApp(&sb, "{\"width\":"); sbInt(&sb, o ? o->viewportW : 0);
    sbApp(&sb, ",\"height\":"); sbInt(&sb, o ? o->viewportH : 0);
    sbApp(&sb, ",\"scale\":"); wwriteJsonDouble(&sb, o ? o->viewportScale : 1.0);
    sbApp(&sb, ",\"mobile\":"); sbApp(&sb, (o && o->viewportMobile) ? "true" : "false");
    sbApp(&sb, ",\"set\":"); sbApp(&sb, (o && o->viewportSet) ? "true" : "false"); sbCh(&sb, '}');
    setRetText(ret, sb.p ? sb.p : "{}"); sbFree(&sb);
}
extern "C" void __cdecl webview2_fnEtSetGeolocation(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    EnvTemplateObj* o = etFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; }
    o->geoLat = mArgDouble(argc, args, 0); o->geoLng = mArgDouble(argc, args, 1);
    o->geoAcc = argc > 2 ? mArgDouble(argc, args, 2) : 100.0;
    o->geoSet = TRUE; setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnEtGetGeolocationJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    EnvTemplateObj* o = etFromThis(argc, args);
    SB sb; sbInit(&sb);
    sbApp(&sb, "{\"latitude\":"); wwriteJsonDouble(&sb, o ? o->geoLat : 0.0);
    sbApp(&sb, ",\"longitude\":"); wwriteJsonDouble(&sb, o ? o->geoLng : 0.0);
    sbApp(&sb, ",\"accuracy\":"); wwriteJsonDouble(&sb, o ? o->geoAcc : 100.0);
    sbApp(&sb, ",\"set\":"); sbApp(&sb, (o && o->geoSet) ? "true" : "false"); sbCh(&sb, '}');
    setRetText(ret, sb.p ? sb.p : "{}"); sbFree(&sb);
}
extern "C" void __cdecl webview2_fnEtLoadJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    EnvTemplateObj* o = etFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; }
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(mArgText(argc, args, 0), &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); setRetBool(ret, FALSE); return; }
    WMap* m = root.map;
    ecoMapText(m, "profileName", o->profileName, sizeof(o->profileName));
    ecoMapText(m, "cacheDir", o->cacheDir, sizeof(o->cacheDir));
    ecoMapText(m, "args", o->args, sizeof(o->args));
    ecoMapText(m, "proxy", o->proxy, sizeof(o->proxy));
    ecoMapText(m, "userAgent", o->userAgent, sizeof(o->userAgent));
    ecoMapText(m, "locale", o->locale, sizeof(o->locale));
    ecoMapText(m, "timezone", o->timezone, sizeof(o->timezone));
    ecoMapText(m, "downloadDir", o->downloadDir, sizeof(o->downloadDir));
    ecoMapText(m, "userTag", o->userTag, sizeof(o->userTag));
    ecoMapText(m, "extraData", o->extraData, sizeof(o->extraData));
    ecoValueJson(m, "extraHeaders", o->extraHeaders, sizeof(o->extraHeaders), "{}");
    ecoValueJson(m, "permissions", o->permissions, sizeof(o->permissions), "[]");
    ecoValueJson(m, "extensions", o->extensions, sizeof(o->extensions), "[]");
    o->incognito = ecoMapBool(m, "incognito", FALSE);
    WValue* vp = wvCdpGet(m, "viewport");
    if (vp && vp->type == WV_MAP && vp->map) {
        o->viewportW = ecoMapInt(vp->map, "width", 0); o->viewportH = ecoMapInt(vp->map, "height", 0);
        o->viewportScale = ecoMapDouble(vp->map, "scale", 1.0); if (o->viewportScale <= 0) o->viewportScale = 1.0;
        o->viewportMobile = ecoMapBool(vp->map, "mobile", FALSE);
        o->viewportSet = (o->viewportW > 0 && o->viewportH > 0) ? TRUE : FALSE;
    }
    WValue* geo = wvCdpGet(m, "geolocation");
    if (geo && geo->type == WV_MAP && geo->map) {
        o->geoLat = ecoMapDouble(geo->map, "latitude", 0.0); o->geoLng = ecoMapDouble(geo->map, "longitude", 0.0);
        o->geoAcc = ecoMapDouble(geo->map, "accuracy", 100.0); o->geoSet = TRUE;
    }
    wvalFree(&root); setRetBool(ret, TRUE);
}
static void ecoEtAppendString(SB* sb, const char* key, const char* val) {
    sbCh(sb, '"'); sbApp(sb, key); sbApp(sb, "\":\""); sbJsonEsc(sb, val ? val : ""); sbCh(sb, '"');
}
extern "C" void __cdecl webview2_fnEtToJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    EnvTemplateObj* o = etFromThis(argc, args);
    if (!o) { setRetText(ret, "{}"); return; }
    SB sb; sbInit(&sb); sbCh(&sb, '{');
    ecoEtAppendString(&sb, "profileName", o->profileName); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "cacheDir", o->cacheDir); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "args", o->args); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "proxy", o->proxy); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "userAgent", o->userAgent); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "locale", o->locale); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "timezone", o->timezone); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "downloadDir", o->downloadDir); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "userTag", o->userTag); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "extraData", o->extraData); sbCh(&sb, ',');
    sbApp(&sb, "\"incognito\":"); sbApp(&sb, o->incognito ? "true" : "false"); sbCh(&sb, ',');
    sbApp(&sb, "\"extraHeaders\":"); sbApp(&sb, o->extraHeaders[0] ? o->extraHeaders : "{}"); sbCh(&sb, ',');
    sbApp(&sb, "\"permissions\":"); sbApp(&sb, o->permissions[0] ? o->permissions : "[]"); sbCh(&sb, ',');
    sbApp(&sb, "\"extensions\":"); sbApp(&sb, o->extensions[0] ? o->extensions : "[]"); sbCh(&sb, ',');
    sbApp(&sb, "\"viewport\":{\"width\":"); sbInt(&sb, o->viewportW);
    sbApp(&sb, ",\"height\":"); sbInt(&sb, o->viewportH);
    sbApp(&sb, ",\"scale\":"); wwriteJsonDouble(&sb, o->viewportScale);
    sbApp(&sb, ",\"mobile\":"); sbApp(&sb, o->viewportMobile ? "true" : "false"); sbApp(&sb, "},");
    sbApp(&sb, "\"geolocation\":{\"latitude\":"); wwriteJsonDouble(&sb, o->geoLat);
    sbApp(&sb, ",\"longitude\":"); wwriteJsonDouble(&sb, o->geoLng);
    sbApp(&sb, ",\"accuracy\":"); wwriteJsonDouble(&sb, o->geoAcc); sbApp(&sb, "}}");
    setRetText(ret, sb.p ? sb.p : "{}"); sbFree(&sb);
}
extern "C" void __cdecl webview2_fnEtLoadFile(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    EnvTemplateObj* o = etFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; }
    int len = 0; char* data = advReadFileAll(mArgText(argc, args, 0), &len);
    if (!data) { setRetBool(ret, FALSE); return; }
    mdata_inf tmp[2]; zeroBytes(tmp, (unsigned)sizeof(tmp));
    tmp[0].m_uintptr = (uintptr_t)thisObj(argc, args); tmp[0].m_dtDataType = sdt_int_ptr;
    tmp[1].m_pText = data; tmp[1].m_dtDataType = sdt_text;
    mdata_inf rr; zeroBytes(&rr, (unsigned)sizeof(rr)); webview2_fnEtLoadJSON(&rr, 2, tmp);
    GlobalFree(data); setRetBool(ret, rr.m_bool ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnEtSaveFile(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    EnvTemplateObj* o = etFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; }
    const char* path = mArgText(argc, args, 0);
    SB sb; sbInit(&sb); sbCh(&sb, '{');
    ecoEtAppendString(&sb, "profileName", o->profileName); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "cacheDir", o->cacheDir); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "args", o->args); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "proxy", o->proxy); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "userAgent", o->userAgent); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "locale", o->locale); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "timezone", o->timezone); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "downloadDir", o->downloadDir); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "userTag", o->userTag); sbCh(&sb, ',');
    ecoEtAppendString(&sb, "extraData", o->extraData); sbCh(&sb, ',');
    sbApp(&sb, "\"incognito\":"); sbApp(&sb, o->incognito ? "true" : "false"); sbCh(&sb, ',');
    sbApp(&sb, "\"extraHeaders\":"); sbApp(&sb, o->extraHeaders[0] ? o->extraHeaders : "{}"); sbCh(&sb, ',');
    sbApp(&sb, "\"permissions\":"); sbApp(&sb, o->permissions[0] ? o->permissions : "[]"); sbCh(&sb, ',');
    sbApp(&sb, "\"extensions\":"); sbApp(&sb, o->extensions[0] ? o->extensions : "[]"); sbCh(&sb, ',');
    sbApp(&sb, "\"viewport\":{\"width\":"); sbInt(&sb, o->viewportW);
    sbApp(&sb, ",\"height\":"); sbInt(&sb, o->viewportH);
    sbApp(&sb, ",\"scale\":"); wwriteJsonDouble(&sb, o->viewportScale);
    sbApp(&sb, ",\"mobile\":"); sbApp(&sb, o->viewportMobile ? "true" : "false"); sbApp(&sb, "},");
    sbApp(&sb, "\"geolocation\":{\"latitude\":"); wwriteJsonDouble(&sb, o->geoLat);
    sbApp(&sb, ",\"longitude\":"); wwriteJsonDouble(&sb, o->geoLng);
    sbApp(&sb, ",\"accuracy\":"); wwriteJsonDouble(&sb, o->geoAcc); sbApp(&sb, "}}");
    BOOL ok = ecoWriteFileAll(path, sb.p ? sb.p : "{}", sb.len);
    sbFree(&sb); setRetBool(ret, ok);
}

// ---- storage state capture / restore JS ----
static const char kStorageCaptureJS[] =
"(async function(){"
"function b64(u){var s='';for(var i=0;i<u.length;i+=0x8000){s+=String.fromCharCode.apply(null,u.subarray(i,i+0x8000));}return btoa(s);}"
"function ser(v,seen){"
"if(v===undefined)return {__t:'u'};"
"if(v===null||typeof v==='number'||typeof v==='string'||typeof v==='boolean')return v;"
"if(typeof v==='bigint')return {__t:'bigint',v:v.toString()};"
"if(v instanceof Date)return {__t:'date',v:v.toISOString()};"
"if(v instanceof ArrayBuffer)return {__t:'bin',v:b64(new Uint8Array(v))};"
"if(ArrayBuffer.isView(v))return {__t:'bin',v:b64(new Uint8Array(v.buffer,v.byteOffset,v.byteLength))};"
"if(typeof Blob!=='undefined'&&v instanceof Blob)return {__t:'blob',type:v.type,size:v.size};"
"if(v instanceof Map)return {__t:'map',v:Array.from(v.entries()).map(function(e){return [ser(e[0],seen),ser(e[1],seen)];})};"
"if(v instanceof Set)return {__t:'set',v:Array.from(v).map(function(x){return ser(x,seen);})};"
"if(seen.indexOf(v)>=0)return {__t:'circ'};seen.push(v);"
"if(Array.isArray(v))return v.map(function(x){return ser(x,seen);});"
"var o={};for(var k of Object.keys(v)){try{o[k]=ser(v[k],seen);}catch(e){o[k]=null;}}return o;}"
"var out={url:location.href,origin:location.origin,localStorage:{},sessionStorage:{},indexedDB:[]};"
"try{for(var i=0;i<localStorage.length;i++){var k=localStorage.key(i);out.localStorage[k]=localStorage.getItem(k);}}catch(e){}"
"try{for(var i=0;i<sessionStorage.length;i++){var k=sessionStorage.key(i);out.sessionStorage[k]=sessionStorage.getItem(k);}}catch(e){}"
"try{if(window.indexedDB&&indexedDB.databases){"
"var dbs=await indexedDB.databases();"
"for(var d of dbs){if(!d.name)continue;"
"var db=await new Promise(function(res,rej){var r=indexedDB.open(d.name);r.onsuccess=function(){res(r.result);};r.onerror=function(){rej(r.error);};});"
"var stores=[];"
"for(var si=0;si<db.objectStoreNames.length;si++){var sn=db.objectStoreNames[si];"
"var tx=db.transaction(sn,'readonly');var st=tx.objectStore(sn);"
"var keys=await new Promise(function(res,rej){var r=st.getAllKeys();r.onsuccess=function(){res(r.result);};r.onerror=function(){rej(r.error);};});"
"var vals=await new Promise(function(res,rej){var r=st.getAll();r.onsuccess=function(){res(r.result);};r.onerror=function(){rej(r.error);};});"
"var recs=[];for(var i=0;i<vals.length;i++){recs.push({key:ser(keys[i],[]),value:ser(vals[i],[])});}"
"stores.push({name:sn,keyPath:st.keyPath,autoIncrement:!!st.autoIncrement,records:recs});}"
"db.close();out.indexedDB.push({name:d.name,version:d.version,stores:stores});}"
"}}catch(e){}"
"return JSON.stringify(out);})()";
static const char kStorageRestorePrefix[] =
"(async function(st){"
"function ub64(s){var b=atob(s);var u=new Uint8Array(b.length);for(var i=0;i<b.length;i++)u[i]=b.charCodeAt(i);return u;}"
"function deser(v){"
"if(v===null||typeof v!=='object')return v;"
"if(Array.isArray(v))return v.map(deser);"
"if(v.__t){"
"if(v.__t==='u')return undefined;"
"if(v.__t==='date')return new Date(v.v);"
"if(v.__t==='bigint')return BigInt(v.v);"
"if(v.__t==='bin')return ub64(v.v).buffer;"
"if(v.__t==='map')return new Map((v.v||[]).map(function(e){return [deser(e[0]),deser(e[1])];}));"
"if(v.__t==='set')return new Set((v.v||[]).map(deser));"
"return null;}"
"var o={};for(var k of Object.keys(v))o[k]=deser(v[k]);return o;}"
"var s=(st&&st.storage)?st.storage:st;if(!s)return '0';"
"try{if(s.localStorage){localStorage.clear();for(var k in s.localStorage)localStorage.setItem(k,s.localStorage[k]);}}catch(e){}"
"try{if(s.sessionStorage){sessionStorage.clear();for(var k in s.sessionStorage)sessionStorage.setItem(k,s.sessionStorage[k]);}}catch(e){}"
"try{var dbs=s.indexedDB||[];for(var di=0;di<dbs.length;di++){var d=dbs[di];"
"var db=await new Promise(function(res,rej){var r=indexedDB.open(d.name,d.version||1);"
"r.onupgradeneeded=function(){var q=r.result;for(var i=0;i<d.stores.length;i++){var st=d.stores[i];if(!q.objectStoreNames.contains(st.name)){if(st.keyPath!==null&&st.keyPath!==undefined)q.createObjectStore(st.name,{keyPath:st.keyPath,autoIncrement:!!st.autoIncrement});else q.createObjectStore(st.name,{autoIncrement:!!st.autoIncrement});}}};"
"r.onsuccess=function(){res(r.result);};r.onerror=function(){rej(r.error);};});"
"for(var si=0;si<d.stores.length;si++){var st=d.stores[si];if(!db.objectStoreNames.contains(st.name))continue;"
"var tx=db.transaction(st.name,'readwrite');var os=tx.objectStore(st.name);"
"for(var i=0;i<st.records.length;i++){var rec=st.records[i];var val=deser(rec.value);try{if(st.keyPath!==null&&st.keyPath!==undefined)os.put(val);else os.put(val,deser(rec.key));}catch(e){}}"
"await new Promise(function(res){tx.oncomplete=res;tx.onerror=res;tx.onabort=res;});}"
"db.close();"
"}}catch(e){return '2';}"
"return '1';})(";
static const char kStorageRestoreSuffix[] = ")";

static void ecoGetAllCookiesValue(Unit* u, SB* out, BOOL* okOut) {
    if (okOut) *okOut = FALSE;
    if (!out) return;
    BOOL ok = FALSE;
    char* raw = advCdpCallDyn(u, "Network.getAllCookies", "{}", 5000, &ok);
    if (!raw || !ok) { if (raw) GlobalFree(raw); raw = advCdpCallDyn(u, "Storage.getCookies", "{}", 5000, &ok); }
    if (!raw || !ok) { if (raw) GlobalFree(raw); sbApp(out, "[]"); return; }
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    BOOL parsed = wParseJsonText(raw, &root) && root.type == WV_MAP && root.map;
    if (parsed) {
        WValue* cv = wvCdpGet(root.map, "cookies");
        if (cv && cv->type == WV_LIST) { wwriteJsonValue(out, cv); if (okOut) *okOut = TRUE; }
        else sbApp(out, "[]");
    } else sbApp(out, "[]");
    wvalFree(&root); GlobalFree(raw);
}
static BOOL ecoExportStorageJSON(Unit* u, char* out, int cap) {
    if (!u || !out || cap <= 0) return FALSE;
    out[0] = 0;
    if (!u->ready || !u->wv) return FALSE;
    char* jsOut = wvOutBuf(2 * 1024 * 1024);
    if (!jsOut) return FALSE;
    jsOut[0] = 0;
    BOOL evalOk = advEval(u, 0, kStorageCaptureJS, 10000, jsOut, 2 * 1024 * 1024);
    SB sb; sbInit(&sb);
    sbApp(&sb, "{\"url\":"); advJsonQuoted(&sb, u->curUrl);
    sbApp(&sb, ",\"cookies\":");
    BOOL ck = FALSE; ecoGetAllCookiesValue(u, &sb, &ck);
    sbApp(&sb, ",\"storage\":");
    if (evalOk && jsOut[0] == '{') sbApp(&sb, jsOut); else sbApp(&sb, "null");
    sbCh(&sb, '}');
    BOOL ok = sb.len > 0 && sb.len < cap;
    if (ok) copyA(out, sb.p ? sb.p : "", cap);
    sbFree(&sb); GlobalFree(jsOut);
    return ok;
}
static BOOL ecoImportCookieObject(Unit* u, WValue* cv) {
    if (!u || !cv || cv->type != WV_MAP || !cv->map) return FALSE;
    WMap* m = cv->map; SB p; sbInit(&p); sbCh(&p, '{');
    const char* keys[] = { "name", "value", "domain", "path", "url", "sameSite", "priority" };
    BOOL first = TRUE;
    for (int ki = 0; ki < 7; ki++) {
        WValue* v = wvCdpGet(m, keys[ki]);
        if (!v || v->type != WV_TEXT || !v->text || !v->text[0]) continue;
        if (!first) sbCh(&p, ','); first = FALSE;
        advJsonQuoted(&p, keys[ki]); sbCh(&p, ':'); advJsonQuoted(&p, v->text);
    }
    BOOL bval = ecoMapBool(m, "secure", FALSE);
    if (bval) { if (!first) sbCh(&p, ','); first = FALSE; sbApp(&p, "\"secure\":true"); }
    bval = ecoMapBool(m, "httpOnly", FALSE);
    if (bval) { if (!first) sbCh(&p, ','); first = FALSE; sbApp(&p, "\"httpOnly\":true"); }
    WValue* ev = wvCdpGet(m, "expires");
    if (ev) {
        double ex = (ev->type == WV_DOUBLE) ? ev->dbl : (ev->type == WV_INT ? (double)ev->i : 0.0);
        if (ex > 0) {
            if (!first) sbCh(&p, ','); first = FALSE;
            sbApp(&p, "\"expires\":"); wwriteJsonDouble(&p, ex);
        }
    }
    sbCh(&p, '}');
    BOOL ok = FALSE; char* res = advCdpCallDyn(u, "Network.setCookie", p.p ? p.p : "{}", 5000, &ok);
    BOOL success = ok && res && advStrContains(res, "\"success\":true");
    if (res) GlobalFree(res);
    sbFree(&p);
    return success;
}
static BOOL ecoImportStorageJSON(Unit* u, const char* json, BOOL reload) {
    if (!u || !json || !json[0]) return FALSE;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(json, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return FALSE; }
    BOOL ok = TRUE;
    WValue* cookies = wvCdpGet(root.map, "cookies");
    if (cookies && cookies->type == WV_LIST && cookies->list) {
        for (int i = 0; i < cookies->list->count; i++) ecoImportCookieObject(u, &cookies->list->items[i]);
    }
    WValue* storage = wvCdpGet(root.map, "storage");
    if ((!storage || storage->type == WV_NULL) && (wvCdpGet(root.map, "localStorage") || wvCdpGet(root.map, "indexedDB"))) storage = &root;
    if (storage && storage->type != WV_NULL && u->ready) {
        SB sb; sbInit(&sb);
        sbApp(&sb, kStorageRestorePrefix);
        SB st; sbInit(&st); wwriteJsonValue(&st, storage);
        sbApp(&sb, st.p ? st.p : "{}");
        sbApp(&sb, kStorageRestoreSuffix);
        char* out = wvOutBuf(8192);
        BOOL ev = out ? advEval(u, 0, sb.p ? sb.p : "", 10000, out, 8192) : FALSE;
        if (!ev || !out || out[0] != '1') ok = FALSE;
        if (out) GlobalFree(out);
        sbFree(&st); sbFree(&sb);
    }
    wvalFree(&root);
    if (reload && u->ready && u->wv) u->wv->Reload();
    return ok;
}

// ---- EnvTemplate apply ----
static void ecoFillConfigFromUnit(BrowserConfigObj* c, Unit* u) {
    browserConfigDefaults(c);
    if (!u) return;
    c->cacheMode = u->cfgCacheMode; copyA(c->cacheDir, u->cfgCacheDir, sizeof(c->cacheDir));
    copyA(c->args, u->cfgArgs, sizeof(c->args)); copyA(c->profileName, u->cfgProfileName, sizeof(c->profileName));
    copyA(c->userTag, u->userTag, sizeof(c->userTag)); copyA(c->extraData, u->extraData, sizeof(c->extraData));
    c->disableCache = (u->cfgDisableCache || u->cfgCacheMode == 3) ? TRUE : FALSE;
    c->zoom = u->propInt[P_ZOOM]; c->muted = u->propBool[P_MUTED];
    copyA(c->userAgent, u->userAgent, sizeof(c->userAgent));
    c->ctxMenu = u->propBool[P_CTXMENU]; c->devtools = u->propBool[P_DEVTOOLS];
    c->zoomCtl = u->propBool[P_ZOOMCTL]; c->statusBar = u->propBool[P_STATUSBAR];
    c->scriptDialogs = u->propBool[P_DIALOGS];
    copyA(c->newWinMode, u->propStr[P_NEWWIN], sizeof(c->newWinMode));
    copyA(c->downloadDir, u->propStr[P_DLDIR], sizeof(c->downloadDir));
    c->browserAccel = u->cfgBrowserAccel; c->passwordAutosave = u->cfgPasswordAutosave;
    c->autofill = u->cfgAutofill; c->pinchZoom = u->cfgPinchZoom; c->swipeNav = u->cfgSwipeNav;
    c->reputation = u->cfgReputation; c->nonClient = u->cfgNonClient; c->hiddenPdfToolbar = u->cfgHiddenPdfToolbar;
}
static BOOL ecoWaitUnitReady(Unit* u, int timeoutMs) {
    DWORD start = GetTickCount();
    while (u && u->used && !u->ready) {
        DWORD el = (DWORD)(GetTickCount() - start);
        if (timeoutMs >= 0 && el >= (DWORD)timeoutMs) break;
        wvWaitPump(nullptr, 20);
    }
    return (u && u->ready) ? TRUE : FALSE;
}
static void ecoCdpJson(Unit* u, const char* method, SB* p) {
    if (!u || !u->ready || !p) return;
    BOOL ok = FALSE;
    char* r = advCdpCallDyn(u, method, p->p ? p->p : "{}", 4000, &ok);
    if (r) GlobalFree(r);
}
static BOOL ecoApplyPermissions(Unit* u, const char* permsJson) {
    if (!u || !u->ready || !permsJson || !permsJson[0]) return TRUE;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(permsJson, &root) || root.type != WV_LIST || !root.list) { wvalFree(&root); return TRUE; }
    BOOL ok = TRUE;
    SB names; sbInit(&names);
    for (int i = 0; i < root.list->count; i++) {
        WValue* item = &root.list->items[i];
        if (item->type == WV_TEXT) {
            if (names.len) sbCh(&names, ',');
            advJsonQuoted(&names, item->text ? item->text : "");
            continue;
        }
        if (item->type != WV_MAP || !item->map) continue;
        WValue* originV = wvCdpGet(item->map, "origin");
        WValue* pv = wvCdpGet(item->map, "permissions");
        if (!pv) pv = wvCdpGet(item->map, "permission");
        if (!originV || originV->type != WV_TEXT || !originV->text) continue;
        SB p; sbInit(&p); sbApp(&p, "{\"origin\":"); advJsonQuoted(&p, originV->text);
        sbApp(&p, ",\"permissions\":");
        if (pv && pv->type == WV_LIST) wwriteJsonValue(&p, pv);
        else if (pv && pv->type == WV_TEXT) { sbCh(&p, '['); advJsonQuoted(&p, pv->text ? pv->text : ""); sbCh(&p, ']'); }
        else { sbApp(&p, "[]"); }
        sbCh(&p, '}');
        BOOL cok = FALSE; char* r = advCdpCallDyn(u, "Browser.grantPermissions", p.p ? p.p : "{}", 4000, &cok);
        if (r) GlobalFree(r); if (!cok) ok = FALSE;
        sbFree(&p);
    }
    if (names.len) {
        SB p; sbInit(&p); sbApp(&p, "{\"permissions\":["); sbApp(&p, names.p ? names.p : ""); sbApp(&p, "]}");
        BOOL cok = FALSE; char* r = advCdpCallDyn(u, "Browser.grantPermissions", p.p ? p.p : "{}", 4000, &cok);
        if (r) GlobalFree(r); if (!cok) ok = FALSE;
        sbFree(&p);
    }
    sbFree(&names); wvalFree(&root);
    return ok;
}
static BOOL ecoApplyExtensions(Unit* u, const char* extJson) {
    if (!u || !u->ready || !extJson || !extJson[0]) return TRUE;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(extJson, &root) || root.type != WV_LIST || !root.list) { wvalFree(&root); return TRUE; }
    ComRef<ICoreWebView2Profile> p; p.attach(upGetProfile(u));
    ComRef<ICoreWebView2Profile7> p7;
    if (!p || FAILED(p->QueryInterface(__uuidof(ICoreWebView2Profile7), (void**)p7.addr())) || !p7) { wvalFree(&root); return TRUE; }
    BOOL ok = TRUE;
    for (int i = 0; i < root.list->count; i++) {
        WValue* item = &root.list->items[i];
        const char* path = nullptr;
        if (item->type == WV_TEXT) path = item->text;
        else if (item->type == WV_MAP && item->map) {
            WValue* pv = wvCdpGet(item->map, "path"); if (pv && pv->type == WV_TEXT) path = pv->text;
        }
        if (!path || !path[0]) continue;
        wchar_t* wf = utf8Dup(path); if (!wf) continue;
        WvCallContext* c = wvCtxCreate();
        if (c) {
            wvCtxAddRef(c);
            ExtAddH* h = wvHeapHandler<ExtAddH>(c);
            HRESULT hr = h ? p7->AddBrowserExtension(wf, h) : E_OUTOFMEMORY;
            if (h) h->Release();
            if (FAILED(hr) || !wvCtxWait(c, 10000) || !c->ok) ok = FALSE;
            wvCtxRelease(c);
        }
        GlobalFree(wf);
    }
    wvalFree(&root);
    return ok;
}
extern "C" void __cdecl webview2_fnEtApply(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    EnvTemplateObj* o = etFromThis(argc, args);
    Unit* u = nullptr;
    if (argc > 1) { uintptr_t* ob = (uintptr_t*)args[1].m_uintptr; if (ob) u = (Unit*)ob[0]; }
    if (!u || !u->used || !o) { setRetBool(ret, FALSE); return; }
    BOOL found = FALSE;
    for (int i = 0; i < g_units.cap(); i++) { Unit* c = g_units.at(i); if (c && c->used && c == u) { found = TRUE; break; } }
    if (!found) { setRetBool(ret, FALSE); return; }
    BrowserConfigObj* c = (BrowserConfigObj*)GlobalAlloc(GPTR, (SIZE_T)sizeof(BrowserConfigObj));
    if (!c) { setRetBool(ret, FALSE); return; }
    zeroBytes(c, (unsigned)sizeof(BrowserConfigObj));
    ecoFillConfigFromUnit(c, u);
    if (o->incognito) c->cacheMode = 2;
    if (o->profileName[0]) copyA(c->profileName, o->profileName, sizeof(c->profileName));
    if (o->cacheDir[0]) { copyA(c->cacheDir, o->cacheDir, sizeof(c->cacheDir)); if (c->cacheMode == 0) c->cacheMode = 1; }
    if (o->args[0]) copyA(c->args, o->args, sizeof(c->args));
    if (o->userAgent[0]) copyA(c->userAgent, o->userAgent, sizeof(c->userAgent));
    if (o->downloadDir[0]) copyA(c->downloadDir, o->downloadDir, sizeof(c->downloadDir));
    if (o->userTag[0]) copyA(c->userTag, o->userTag, sizeof(c->userTag));
    if (o->extraData[0]) copyA(c->extraData, o->extraData, sizeof(c->extraData));
    BOOL cfgOk = wvApplyConfigToUnit(u, c);
    GlobalFree(c);
    if (!cfgOk) { setRetBool(ret, FALSE); return; }
    AdvState* a = advPeek(u);
    if (o->proxy[0]) { advSetProxy(u, o->proxy, "", ""); }
    else if (a && a->proxy[0]) { advClearProxy(u); }
    if (!ecoWaitUnitReady(u, 8000)) { setRetBool(ret, FALSE); return; }
    BOOL ok = TRUE;
    if (o->locale[0]) {
        SB p; sbInit(&p); sbApp(&p, "{\"locale\":"); advJsonQuoted(&p, o->locale); sbCh(&p, '}');
        ecoCdpJson(u, "Emulation.setLocaleOverride", &p); sbFree(&p);
    }
    if (o->timezone[0]) {
        SB p; sbInit(&p); sbApp(&p, "{\"timezoneId\":"); advJsonQuoted(&p, o->timezone); sbCh(&p, '}');
        ecoCdpJson(u, "Emulation.setTimezoneOverride", &p); sbFree(&p);
    }
    if (o->viewportSet) {
        SB p; sbInit(&p); char nb[64];
        sbApp(&p, "{\"width\":"); sbInt(&p, o->viewportW); sbApp(&p, ",\"height\":"); sbInt(&p, o->viewportH);
        sbApp(&p, ",\"deviceScaleFactor\":"); wwriteJsonDouble(&p, o->viewportScale);
        sbApp(&p, ",\"mobile\":"); sbApp(&p, o->viewportMobile ? "true" : "false"); sbCh(&p, '}');
        ecoCdpJson(u, "Emulation.setDeviceMetricsOverride", &p); sbFree(&p);
    }
    if (o->geoSet) {
        SB p; sbInit(&p); char nb[64];
        sbApp(&p, "{\"latitude\":"); wwriteJsonDouble(&p, o->geoLat);
        sbApp(&p, ",\"longitude\":"); wwriteJsonDouble(&p, o->geoLng);
        sbApp(&p, ",\"accuracy\":"); wwriteJsonDouble(&p, o->geoAcc); sbCh(&p, '}');
        ecoCdpJson(u, "Emulation.setGeolocationOverride", &p); sbFree(&p);
    }
    if (o->extraHeaders[0]) {
        SB p; sbInit(&p); sbApp(&p, "{\"headers\":"); sbApp(&p, o->extraHeaders); sbCh(&p, '}');
        BOOL ev = FALSE; char* r = advCdpCallDyn(u, "Network.setExtraHTTPHeaders", p.p ? p.p : "{}", 4000, &ev);
        if (r) GlobalFree(r); if (!ev) ok = FALSE; sbFree(&p);
    }
    if (!ecoApplyPermissions(u, o->permissions)) ok = FALSE;
    if (!ecoApplyExtensions(u, o->extensions)) ok = FALSE;
    setRetBool(ret, ok);
}

// ---- Browser storage state methods ----
extern "C" void __cdecl webview2_fnBrExportStorageStateJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetText(ret, "{}"); return; }
    char* out = wvOutBuf(2 * 1024 * 1024);
    if (!out) { setRetText(ret, "{}"); return; }
    ecoExportStorageJSON(u, out, 2 * 1024 * 1024);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnBrExportStorageStateFile(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    const int cap = 2 * 1024 * 1024;
    char* out = wvOutBuf(cap); if (!out) { setRetBool(ret, FALSE); return; }
    BOOL ok = ecoExportStorageJSON(u, out, cap) && ecoWriteFileAll(mArgText(argc, args, 0), out, cLenA(out));
    GlobalFree(out); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnBrImportStorageStateJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, ecoImportStorageJSON(u, mArgText(argc, args, 0), argc > 2 && mArgBool(argc, args, 1)));
}
extern "C" void __cdecl webview2_fnBrImportStorageStateFile(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    int len = 0; char* data = advReadFileAll(mArgText(argc, args, 0), &len);
    if (!data) { setRetBool(ret, FALSE); return; }
    BOOL ok = ecoImportStorageJSON(u, data, argc > 2 && mArgBool(argc, args, 1));
    GlobalFree(data); setRetBool(ret, ok);
}

// ---- popup relationship / environment inheritance ----
extern "C" void __cdecl webview2_fnNwGetParentBrowserId(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    NewWindowObj* o = newWindowFromThis(argc, args);
    setRetInt(ret, (o && o->u) ? o->u->browserUid : 0);
}
extern "C" void __cdecl webview2_fnNwOpenInBrowser(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    NewWindowObj* o = newWindowFromThis(argc, args);
    if (!o) { setRetBool(ret, FALSE); return; }
    Unit* target = nullptr;
    if (argc > 1) { uintptr_t* ob = (uintptr_t*)args[1].m_uintptr; if (ob) target = (Unit*)ob[0]; }
    if (!target || !target->used) { setRetBool(ret, FALSE); return; }
    o->targetUnit = target; o->action = 4; setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnNwOpenInTag(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    NewWindowObj* o = newWindowFromThis(argc, args);
    if (!o) { setRetBool(ret, FALSE); return; }
    const char* tag = mArgText(argc, args, 0);
    if (!tag || !tag[0]) { setRetBool(ret, FALSE); return; }
    for (int i = 0; i < g_units.cap(); i++) {
        Unit* c = g_units.at(i);
        if (c && c->used && strEq(c->userTag, tag)) { o->targetUnit = c; o->action = 4; setRetBool(ret, TRUE); return; }
    }
    setRetBool(ret, FALSE);
}
static void ecoCopyUa(Unit* dst, const char* ua) {
    copyA(dst->userAgent, ua ? ua : "", sizeof(dst->userAgent));
    if (dst->ready && dst->wv) {
        ICoreWebView2Settings* st = nullptr;
        if (SUCCEEDED(dst->wv->get_Settings(&st)) && st) {
            ICoreWebView2Settings2* s2 = nullptr;
            if (SUCCEEDED(st->QueryInterface(__uuidof(ICoreWebView2Settings2), (void**)&s2)) && s2) {
                wchar_t* w = utf8Dup(dst->userAgent);
                if (w) { s2->put_UserAgent(w); GlobalFree(w); }
                s2->Release();
            }
            st->Release();
        }
    }
}
extern "C" void __cdecl webview2_fnBrInheritFrom(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* dst = unitFromThis(argc, args);
    Unit* src = nullptr;
    if (argc > 1) { uintptr_t* ob = (uintptr_t*)args[1].m_uintptr; if (ob) src = (Unit*)ob[0]; }
    if (!dst || !src || !dst->used || !src->used || dst == src) { setRetBool(ret, FALSE); return; }
    copyA(dst->userTag, src->userTag, sizeof(dst->userTag));
    copyA(dst->extraData, src->extraData, sizeof(dst->extraData));
    ecoCopyUa(dst, src->userAgent);
    copyA(dst->propStr[P_DLDIR], src->propStr[P_DLDIR], sizeof(dst->propStr[P_DLDIR]));
    BOOL withState = argc > 2 ? mArgBool(argc, args, 1) : TRUE;
    BOOL withProxy = argc > 3 ? mArgBool(argc, args, 2) : TRUE;
    if (withProxy) {
        AdvState* sa = advPeek(src);
        if (sa && sa->proxy[0]) advSetProxy(dst, sa->proxy, "", "");
        else { AdvState* da = advPeek(dst); if (da && da->proxy[0]) advClearProxy(dst); }
    }
    BOOL ok = TRUE;
    if (withState && src->ready && dst->ready) {
        const int cap = 2 * 1024 * 1024;
        char* json = wvOutBuf(cap);
        if (json && ecoExportStorageJSON(src, json, cap)) ok = ecoImportStorageJSON(dst, json, FALSE);
        if (json) GlobalFree(json);
    }
    setRetBool(ret, ok);
}
