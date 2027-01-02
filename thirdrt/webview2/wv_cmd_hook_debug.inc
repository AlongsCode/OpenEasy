// wv_cmd_hook_debug.inc - JS hook framework, reproducible debugging, worker targets,
// script search/breakpoints, request replay and signature calculator export.

static const char kHookInstallBody[] = R"JS(
var G=(typeof window!=='undefined')?window:((typeof self!=='undefined')?self:this);
var __cfg=__WV_CFG__;
if(G.__wvh){G.__wvhCfg=__cfg;G.__wvhOff=false;return;}
G.__wvhCfg=__cfg;G.__wvhOff=false;G.__wvh=1;
function CFG(){return G.__wvhCfg||__cfg;}
function has(n){var c=CFG();var T=c.targets||[];return T.length>0&&(T.indexOf('*')>=0||T.indexOf('all')>=0||T.indexOf(n)>=0);}
function rawHas(n){var c=CFG();var T=c.targets||[];return T.length>0&&(T.indexOf('*')>=0||T.indexOf('all')>=0||T.indexOf(n)>=0);}
function b64(buf){try{var u=new Uint8Array(buf),s='';for(var i=0;i<u.length;i+=0x8000)s+=String.fromCharCode.apply(null,u.subarray(i,i+0x8000));return btoa(s);}catch(e){return '';}}
function safe(v,d){
 if(v===undefined)return null;
 if(v===null||typeof v==='number'||typeof v==='boolean')return v;
 if(typeof v==='string')return v.length>2048?v.slice(0,2048)+'...':v;
 if(typeof v==='function')return '[Function '+(v.name||'')+']';
 if(typeof v==='bigint'||typeof v==='symbol')return String(v);
 if(typeof ArrayBuffer!=='undefined'&&v instanceof ArrayBuffer){try{return {__bin:b64(v),len:v.byteLength};}catch(e){}}
 if(typeof ArrayBuffer!=='undefined'&&ArrayBuffer.isView&&ArrayBuffer.isView(v)){try{return {__bin:b64(v.buffer.slice(v.byteOffset,v.byteOffset+v.byteLength)),len:v.byteLength};}catch(e){}}
 if(v instanceof Error)return {name:v.name,message:v.message};
 if(typeof Headers!=='undefined'&&v instanceof Headers){try{var oo={};v.forEach(function(x,k){oo[k]=x;});return oo;}catch(e){}}
 if(typeof URL!=='undefined'&&v instanceof URL)return String(v);
 if(v&&v.nodeType===1)return '<'+(v.tagName||'')+'>';
 if(d>2)return '[Object]';
 if(Array.isArray(v)){var a=[];for(var i=0;i<v.length&&i<50;i++)a.push(safe(v[i],d+1));return a;}
 try{var o={},n=0;for(var k in v){if(n++>=50)break;try{o[k]=safe(v[k],d+1);}catch(e){o[k]=null;}}return o;}catch(e){return String(v);}
}
var __inPost=0;
function post(name,op,args,ret){
 if(__inPost)return;__inPost=1;
 try{
  var stack='';try{stack=(new Error()).stack||'';}catch(e){}
  var rec={__wv_hook:1,name:name,op:op,args:safe(args,0),ret:safe(ret,0),stack:stack,ts:Date.now()};
  if(typeof chrome!=='undefined'&&chrome.webview&&chrome.webview.postMessage){chrome.webview.postMessage(rec);}
  else if(typeof console!=='undefined'){var __s=G.__origStringify||JSON.stringify;console.log('__WvHook__'+__s(rec));}
 }catch(e){}
 __inPost=0;
}
function rep(name,orig,args,self){if(G.__wvhOff)return undefined;try{var c=CFG();var body=c.replaces&&c.replaces[name];if(!body)return undefined;var fn=new Function('orig','args','self',body);return fn(orig,args,self);}catch(e){return undefined;}}
var __realNow=Date.now;
var __RealDate=Date;
try{
 var __DateWrap=function(){
  var c=CFG();
  if(!(this instanceof __RealDate))return c.repro?new __RealDate(c.fixed).toString():__RealDate.apply(null,arguments);
  var args=[].slice.call(arguments);
  if(c.repro&&args.length===0)return new __RealDate(c.fixed);
  return new (Function.prototype.bind.apply(__RealDate,[null].concat(args)))();
 };
 __DateWrap.prototype=__RealDate.prototype;__DateWrap.now=function(){var c=CFG();if(c.repro)return c.fixed;return __realNow.apply(__RealDate,arguments);};__DateWrap.parse=__RealDate.parse;__DateWrap.UTC=__RealDate.UTC;
 Date=__DateWrap;
}catch(e){}
var __origRandom=Math.random;var __randSeed=0;var __randInited=0;
Math.random=function(){var c=CFG();if(!c.repro)return __origRandom.apply(Math,arguments);if(!__randInited){__randSeed=(c.seed>>>0)||1;__randInited=1;}__randSeed=(Math.imul?Math.imul(__randSeed,1664525)+1013904223:(__randSeed*1664525+1013904223))>>>0;return __randSeed/4294967296;};
if(typeof G.fetch==='function'){
 var __of=G.fetch;
 G.fetch=function(input,init){
  if(G.__wvhOff||!rawHas('fetch'))return __of.apply(this,arguments);
  var url=typeof input==='string'?input:(input&&input.url)||String(input);
  var recArgs=[url,init?{method:init.method,headers:init.headers,body:safe(init.body,0)}:null];
  var r=rep('fetch',__of,recArgs,this);if(r!==undefined){post('fetch','replace',recArgs,r);return r;}
  post('fetch','call',recArgs,null);
  var p=__of.apply(this,arguments);
  try{if(p&&p.then)p=p.then(function(res){post('fetch','return',recArgs,{status:res.status,statusText:res.statusText,url:res.url});return res;},function(err){post('fetch','error',recArgs,String(err&&err.message||err));throw err;});}catch(e){}
  return p;
 };
}
var __XP=G.XMLHttpRequest&&G.XMLHttpRequest.prototype;
if(__XP){
 var __xo=__XP.open,__xs=__XP.send,__xsh=__XP.setRequestHeader;
 __XP.open=function(m,u){try{this.__wvh={method:m,url:String(u),headers:{}};}catch(e){}return __xo.apply(this,arguments);};
 __XP.setRequestHeader=function(k,v){try{if(this.__wvh)this.__wvh.headers[k]=v;}catch(e){}return __xsh.apply(this,arguments);};
 __XP.send=function(body){
  if(G.__wvhOff||!rawHas('xhr'))return __xs.apply(this,arguments);
  try{if(this.__wvh){
   this.__wvh.body=safe(body,0);
   if(!this.__wvh._h){this.__wvh._h=1;var self=this;this.addEventListener('loadend',function(){try{post('xhr','return',{method:self.__wvh.method,url:self.__wvh.url,headers:self.__wvh.headers,body:self.__wvh.body},{status:self.status,responseText:(self.responseText||'').slice(0,2048)});}catch(e){}});}
   var recArgs={method:this.__wvh.method,url:this.__wvh.url,headers:this.__wvh.headers,body:this.__wvh.body};
   var r=rep('xhr',__xs,[recArgs],this);if(r!==undefined){post('xhr','replace',recArgs,r);return r;}
   post('xhr','call',recArgs,null);
  }}catch(e){}
  return __xs.apply(this,arguments);
 };
}
if(typeof G.WebSocket==='function'){
 var __OWS=G.WebSocket;
 var __WS=function(url,protocols){
  if(G.__wvhOff||!rawHas('ws'))return protocols?new __OWS(url,protocols):new __OWS(url);
  var recArgs=[String(url),protocols||null];post('ws','connect',recArgs,null);
  var ws=protocols?new __OWS(url,protocols):new __OWS(url);
  try{
   var os=ws.send;ws.send=function(d){if(G.__wvhOff||!rawHas('ws'))return os.apply(ws,arguments);var r=rep('ws.send',os,[safe(d,0)],ws);post('ws','send',safe(d,0),r!==undefined?r:null);return r!==undefined?r:os.apply(ws,arguments);};
   ws.addEventListener('message',function(ev){if(!G.__wvhOff&&rawHas('ws'))post('ws','message',safe(ev.data,0),null);});
  }catch(e){}
  return ws;
 };
 __WS.prototype=__OWS.prototype;__WS.CONNECTING=__OWS.CONNECTING;__WS.OPEN=__OWS.OPEN;__WS.CLOSING=__OWS.CLOSING;__WS.CLOSED=__OWS.CLOSED;G.WebSocket=__WS;
}
if(G.crypto&&G.crypto.subtle){
 var __names=['sign','verify','encrypt','decrypt','digest','importKey','exportKey','wrapKey','unwrapKey','generateKey','deriveKey','deriveBits'];
 for(var __i=0;__i<__names.length;__i++){
  (function(nm,orig){
   if(typeof orig!=='function')return;
   G.crypto.subtle[nm]=function(){
    if(G.__wvhOff||!rawHas('subtle'))return orig.apply(this,arguments);
    var args=[];for(var i=0;i<arguments.length;i++)args.push(safe(arguments[i],0));
    var r=rep('subtle.'+nm,orig,args,this);if(r!==undefined){post('subtle.'+nm,'replace',args,r);return r;}
    post('subtle.'+nm,'call',args,null);
    var p=orig.apply(this,arguments);
    try{if(p&&p.then)p=p.then(function(v){post('subtle.'+nm,'return',args,v);return v;},function(e){post('subtle.'+nm,'error',args,String(e&&e.message||e));throw e;});}catch(e){}
    return p;
   };
  })(__names[__i],G.crypto.subtle[__names[__i]]);
 }
}
if(G.CryptoJS){
 try{
  var __C=G.CryptoJS;
  ['MD5','SHA1','SHA256','SHA512'].forEach(function(nm){
   if(typeof __C[nm]!=='function')return;var orig=__C[nm];
   __C[nm]=function(){if(G.__wvhOff||!rawHas('cryptojs'))return orig.apply(this,arguments);var args=[];for(var i=0;i<arguments.length;i++)args.push(safe(arguments[i],0));var r=rep('cryptojs.'+nm,orig,args,this);if(r!==undefined){post('cryptojs.'+nm,'replace',args,r);return r;}var out=orig.apply(this,arguments);post('cryptojs.'+nm,'return',args,String(out));return out;};
  });
  if(__C.AES){['encrypt','decrypt'].forEach(function(nm){if(typeof __C.AES[nm]!=='function')return;var orig=__C.AES[nm];__C.AES[nm]=function(){if(G.__wvhOff||!rawHas('cryptojs'))return orig.apply(this,arguments);var args=[];for(var i=0;i<arguments.length;i++)args.push(safe(arguments[i],0));var out=orig.apply(this,arguments);post('cryptojs.AES.'+nm,'return',args,String(out));return out;};});}
 }catch(e){}
}
if(typeof G.JSON==='object'&&typeof G.JSON.stringify==='function'){
 var __oj=G.JSON.stringify;G.__origStringify=__oj;
 G.JSON.stringify=function(){if(G.__wvhOff||__inPost||!rawHas('json'))return __oj.apply(G.JSON,arguments);var args=[];for(var i=0;i<arguments.length;i++)args.push(safe(arguments[i],0));var out=__oj.apply(G.JSON,arguments);post('json.stringify','return',args,out&&out.length>2048?out.slice(0,2048)+'...':out);return out;};
}
var __dateCnt=0;
try{var __on=Date.now;Date.now=function(){var c=CFG();if(c.repro)return c.fixed;if(!G.__wvhOff&&rawHas('date')){var r=rep('date.now',__on,[],Date);if(r!==undefined)return r;var v=__on.apply(Date,arguments);if((++__dateCnt%20)===0)post('date.now','return',[],v);return v;}return __on.apply(Date,arguments);};}catch(e){}
var __randCnt=0;
try{var __om=Math.random;Math.random=function(){var c=CFG();if(c.repro)return __om.apply(Math,arguments);if(!G.__wvhOff&&rawHas('random')){var r=rep('math.random',__om,[],Math);if(r!==undefined)return r;var v=__om.apply(Math,arguments);if((++__randCnt%20)===0)post('math.random','return',[],v);return v;}return __om.apply(Math,arguments);};}catch(e){}
)JS";

static void hookJsonValueToSb(const WValue* v, SB* out) {
    if (!out) return;
    if (!v || v->type == WV_NULL) { sbApp(out, "null"); return; }
    if (v->type == WV_TEXT) { advJsonQuoted(out, v->text ? v->text : ""); return; }
    if (v->type == WV_BOOL) { sbApp(out, v->b ? "true" : "false"); return; }
    if (v->type == WV_INT) { sbInt(out, v->i); return; }
    if (v->type == WV_DOUBLE) { wwriteJsonDouble(out, v->dbl); return; }
    wwriteJsonValue(out, v);
}
static void hookFireEvent(Unit* u, const char* name, const char* op, const char* argsJson, const char* retJson, const char* stackJson, long long ts) {
    uintptr_t objs[8] = { (uintptr_t)u, 0, 0, 0, 0, 0, 0, 0 };
    int kinds[7] = { 3, 0, 0, 0, 0, 0, 1 };
    const char* t[7] = { nullptr, name ? name : "", op ? op : "", argsJson ? argsJson : "null", retJson ? retJson : "null", stackJson ? stackJson : "null", nullptr };
    long long nums[7] = { 0, 0, 0, 0, 0, 0, ts };
    fireEventHookEx(u, EV_JS_HOOK, 7, t, nums, kinds, objs, nullptr, nullptr);
}
static void hookAddRecord(Unit* u, AdvState* a, const char* name, const char* op, const char* argsJson, const char* retJson, const char* stackJson, long long ts) {
    if (!u || !a) return;
    const int maxRec = 400;
    if (!a->hookRecs) {
        a->hookRecCap = 64;
        a->hookRecs = (AdvHookRec*)GlobalAlloc(GPTR, (SIZE_T)sizeof(AdvHookRec) * (SIZE_T)a->hookRecCap);
        if (!a->hookRecs) { a->hookRecCap = 0; return; }
    }
    if (a->hookRecCount >= a->hookRecCap) {
        if (a->hookRecCap < maxRec) {
            int nc = a->hookRecCap * 2; if (nc > maxRec) nc = maxRec;
            AdvHookRec* nr = (AdvHookRec*)GlobalAlloc(GPTR, (SIZE_T)sizeof(AdvHookRec) * (SIZE_T)nc);
            if (nr) {
                copyBytes(nr, a->hookRecs, (unsigned)(sizeof(AdvHookRec) * (SIZE_T)a->hookRecCount));
                GlobalFree(a->hookRecs); a->hookRecs = nr; a->hookRecCap = nc;
            }
        }
        if (a->hookRecCount >= a->hookRecCap) {
            AdvHookRec* old = &a->hookRecs[0];
            if (old->name) GlobalFree(old->name); if (old->op) GlobalFree(old->op);
            if (old->args) GlobalFree(old->args); if (old->ret) GlobalFree(old->ret); if (old->stack) GlobalFree(old->stack);
            if (a->hookRecCap > 1) copyBytes(&a->hookRecs[0], &a->hookRecs[1], (unsigned)(sizeof(AdvHookRec) * (SIZE_T)(a->hookRecCap - 1)));
            zeroBytes(&a->hookRecs[a->hookRecCap - 1], (unsigned)sizeof(AdvHookRec));
            a->hookRecCount--;
        }
    }
    AdvHookRec* r = &a->hookRecs[a->hookRecCount++];
    r->name = dupCStrGlobal(name ? name : "");
    r->op = dupCStrGlobal(op ? op : "");
    r->args = dupCStrGlobal(argsJson ? argsJson : "null");
    r->ret = dupCStrGlobal(retJson ? retJson : "null");
    r->stack = dupCStrGlobal(stackJson ? stackJson : "null");
    r->ts = GetTickCount();
    hookFireEvent(u, name, op, argsJson, retJson, stackJson, (long long)r->ts);
}
static void hookProcessParsed(Unit* u, WMap* m) {
    if (!u || !m) return;
    AdvState* a = advGet(u);
    if (!a) return;
    char name[128], op[64]; name[0] = op[0] = 0;
    ecoMapText(m, "name", name, sizeof(name));
    ecoMapText(m, "op", op, sizeof(op));
    SB args, ret, stack; sbInit(&args); sbInit(&ret); sbInit(&stack);
    hookJsonValueToSb(wvCdpGet(m, "args"), &args);
    hookJsonValueToSb(wvCdpGet(m, "ret"), &ret);
    hookJsonValueToSb(wvCdpGet(m, "stack"), &stack);
    hookAddRecord(u, a, name[0] ? name : "unknown", op, args.p ? args.p : "null", ret.p ? ret.p : "null", stack.p ? stack.p : "null", 0);
    sbFree(&args); sbFree(&ret); sbFree(&stack);
}
static void hookProcessRecordJson(Unit* u, const char* recJson) {
    if (!u || !recJson) return;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (wParseJsonText(recJson, &root) && root.type == WV_MAP && root.map) hookProcessParsed(u, root.map);
    wvalFree(&root);
}
static BOOL hookHandleMessage(Unit* u, const char* json) {
    if (!u || !json || !advStrContains(json, "__wv_hook")) return FALSE;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(json, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return FALSE; }
    WValue* hv = wvCdpGet(root.map, "__wv_hook");
    if (!hv) { wvalFree(&root); return FALSE; }
    hookProcessParsed(u, root.map);
    wvalFree(&root);
    return TRUE;
}
static void advEcoCleanup(void* advState) {
    AdvState* a = (AdvState*)advState;
    if (!a) return;
    for (int i = 0; i < ADV_MAX_HOOK_REPL; i++) if (a->hookReplaces[i].body) { GlobalFree(a->hookReplaces[i].body); a->hookReplaces[i].body = nullptr; }
    for (int i = 0; i < a->hookRecCount && a->hookRecs; i++) {
        if (a->hookRecs[i].name) GlobalFree(a->hookRecs[i].name);
        if (a->hookRecs[i].op) GlobalFree(a->hookRecs[i].op);
        if (a->hookRecs[i].args) GlobalFree(a->hookRecs[i].args);
        if (a->hookRecs[i].ret) GlobalFree(a->hookRecs[i].ret);
        if (a->hookRecs[i].stack) GlobalFree(a->hookRecs[i].stack);
    }
    if (a->hookRecs) { GlobalFree(a->hookRecs); a->hookRecs = nullptr; }
    a->hookRecCount = 0; a->hookRecCap = 0;
    if (a->workerPendingResult) { GlobalFree(a->workerPendingResult); a->workerPendingResult = nullptr; }
    a->workerPendingDone = TRUE; a->workerPendingId = 0;
}
static BOOL hookAddInitScript(Unit* u, const char* script, char* outId, int idCap) {
    if (outId && idCap > 0) outId[0] = 0;
    if (!u || !u->wv || !script) return FALSE;
    wchar_t* ws = utf8Dup(script);
    if (!ws) return FALSE;
    WvCallContext* c = wvCtxCreate();
    if (!c) { GlobalFree(ws); return FALSE; }
    wvCtxAddRef(c);
    AddScriptHandler* h = wvHeapHandler<AddScriptHandler>(c);
    HRESULT hr = h ? u->wv->AddScriptToExecuteOnDocumentCreated(ws, h) : E_OUTOFMEMORY;
    if (h) h->Release();
    GlobalFree(ws);
    if (FAILED(hr)) { wvCtxRelease(c); wvCtxRelease(c); return FALSE; }
    BOOL done = wvCtxWait(c, 4000);
    BOOL ok = done && c->success;
    if (ok && outId && idCap > 0 && c->text) copyA(outId, c->text, idCap);
    wvCtxRelease(c);
    return ok;
}
static void hookRemoveInitScript(Unit* u, AdvState* a) {
    if (!u || !a || !a->hookScriptId[0]) return;
    if (u->ready && u->wv) {
        wchar_t* wid = utf8Dup(a->hookScriptId);
        if (wid) { u->wv->RemoveScriptToExecuteOnDocumentCreated(wid); GlobalFree(wid); }
    }
    a->hookScriptId[0] = 0;
}
static void hookBuildConfig(AdvState* a, SB* cfg) {
    sbApp(cfg, "{\"targets\":[");
    const char* t = a->hookTargets;
    BOOL first = TRUE;
    while (t && *t) {
        while (*t == ',' || *t == ' ' || *t == '\t' || *t == '\r' || *t == '\n') t++;
        if (!*t) break;
        const char* st = t;
        while (*t && *t != ',' && *t != ' ' && *t != '\t' && *t != '\r' && *t != '\n') t++;
        int len = (int)(t - st);
        if (len > 0) {
            char tmp[64]; if (len > 63) len = 63;
            for (int i = 0; i < len; i++) tmp[i] = (st[i] >= 'A' && st[i] <= 'Z') ? (char)(st[i] - 'A' + 'a') : st[i];
            tmp[len] = 0;
            if (!first) sbCh(cfg, ',');
            first = FALSE;
            advJsonQuoted(cfg, tmp);
        }
    }
    sbApp(cfg, "],\"repro\":"); sbApp(cfg, a->hookRepro ? "true" : "false");
    sbApp(cfg, ",\"fixed\":"); sbApp(cfg, a->hookFixedTime[0] ? a->hookFixedTime : "1700000000000");
    sbApp(cfg, ",\"seed\":"); sbInt(cfg, a->hookRandomSeed);
    sbApp(cfg, ",\"replaces\":{");
    first = TRUE;
    for (int i = 0; i < ADV_MAX_HOOK_REPL; i++) {
        if (!a->hookReplaces[i].used) continue;
        if (!first) sbCh(cfg, ',');
        first = FALSE;
        advJsonQuoted(cfg, a->hookReplaces[i].target);
        sbCh(cfg, ':');
        advJsonQuoted(cfg, a->hookReplaces[i].body ? a->hookReplaces[i].body : "");
    }
    sbApp(cfg, "}}");
}
static void hookBuildScript(AdvState* a, SB* out) {
    SB cfg; sbInit(&cfg); hookBuildConfig(a, &cfg);
    sbApp(out, "(function(){var __WV_CFG__=");
    sbApp(out, cfg.p ? cfg.p : "{}");
    sbApp(out, ";");
    sbApp(out, kHookInstallBody);
    sbApp(out, "})()");
    sbFree(&cfg);
}
static BOOL hookInstall(Unit* u, AdvState* a, BOOL executeNow) {
    if (!u || !a || !u->wv) return FALSE;
    hookRemoveInitScript(u, a);
    SB script; sbInit(&script); hookBuildScript(a, &script);
    BOOL ok = hookAddInitScript(u, script.p ? script.p : "", a->hookScriptId, sizeof(a->hookScriptId));
    if (ok && executeNow && u->ready && u->hasPage) {
        Task* t = startExecuteScript(u, script.p ? script.p : "", FALSE, FALSE);
        if (t) { pumpWait(t, 3000); taskFree(t); }
    }
    sbFree(&script);
    return ok;
}
static void advEcoOnControllerReady(Unit* u) {
    AdvState* a = advPeek(u);
    if (!a || !a->hookEnabled || !u || !u->ready || !u->wv) return;
    hookInstall(u, a, u->hasPage ? TRUE : FALSE);
}

extern "C" void __cdecl webview2_fnAdvHookEnable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    AdvState* a = advGet(u); if (!a) { setRetBool(ret, FALSE); return; }
    copyA(a->hookTargets, mArgText(argc, args, 0), sizeof(a->hookTargets));
    a->hookRepro = argc > 2 ? mArgBool(argc, args, 1) : FALSE;
    const char* fixed = mArgText(argc, args, 2);
    if (fixed && fixed[0]) {
        BOOL valid = TRUE; const char* q = fixed; if (*q == '-') q++;
        if (!*q) valid = FALSE;
        while (*q && valid) { if (*q < '0' || *q > '9') valid = FALSE; q++; }
        if (valid) copyA(a->hookFixedTime, fixed, sizeof(a->hookFixedTime));
    }
    if (!a->hookFixedTime[0]) copyA(a->hookFixedTime, "1700000000000", sizeof(a->hookFixedTime));
    a->hookRandomSeed = argc > 3 ? mArgInt(argc, args, 3) : 12345;
    if (a->hookRandomSeed == 0) a->hookRandomSeed = 12345;
    if (!u->ready) { a->hookEnabled = TRUE; setRetBool(ret, TRUE); return; }
    a->hookEnabled = TRUE;
    BOOL ok = hookInstall(u, a, TRUE);
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvHookDisable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    AdvState* a = advPeek(u); if (!a) { setRetBool(ret, FALSE); return; }
    a->hookEnabled = FALSE;
    hookRemoveInitScript(u, a);
    if (u->ready && u->hasPage) {
        Task* t = startExecuteScript(u, "(function(){try{if(window.__wvh){window.__wvhOff=true;}}catch(e){}})()", FALSE, FALSE);
        if (t) { pumpWait(t, 1500); taskFree(t); }
    }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnAdvHookIsEnabled(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u); setRetBool(ret, a && a->hookEnabled);
}
extern "C" void __cdecl webview2_fnAdvHookClearRecords(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!a) { setRetBool(ret, FALSE); return; }
    for (int i = 0; i < a->hookRecCount && a->hookRecs; i++) {
        if (a->hookRecs[i].name) GlobalFree(a->hookRecs[i].name);
        if (a->hookRecs[i].op) GlobalFree(a->hookRecs[i].op);
        if (a->hookRecs[i].args) GlobalFree(a->hookRecs[i].args);
        if (a->hookRecs[i].ret) GlobalFree(a->hookRecs[i].ret);
        if (a->hookRecs[i].stack) GlobalFree(a->hookRecs[i].stack);
        zeroBytes(&a->hookRecs[i], (unsigned)sizeof(AdvHookRec));
    }
    a->hookRecCount = 0; setRetBool(ret, TRUE);
}
static void hookRecordsToSb(AdvState* a, SB* out) {
    sbCh(out, '[');
    for (int i = 0; i < a->hookRecCount && a->hookRecs; i++) {
        AdvHookRec* r = &a->hookRecs[i];
        if (i) sbCh(out, ',');
        sbApp(out, "{\"ts\":"); sbInt(out, (int)r->ts);
        sbApp(out, ",\"name\":"); advJsonQuoted(out, r->name ? r->name : "");
        sbApp(out, ",\"op\":"); advJsonQuoted(out, r->op ? r->op : "");
        sbApp(out, ",\"args\":"); sbApp(out, r->args ? r->args : "null");
        sbApp(out, ",\"ret\":"); sbApp(out, r->ret ? r->ret : "null");
        sbApp(out, ",\"stack\":"); sbApp(out, r->stack ? r->stack : "null");
        sbCh(out, '}');
    }
    sbCh(out, ']');
}
extern "C" void __cdecl webview2_fnAdvHookGetRecordsJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    SB out; sbInit(&out);
    if (a) hookRecordsToSb(a, &out); else sbApp(&out, "[]");
    setRetText(ret, out.p ? out.p : "[]"); sbFree(&out);
}
extern "C" void __cdecl webview2_fnAdvHookExportRecords(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!a) { setRetBool(ret, FALSE); return; }
    SB out; sbInit(&out);
    hookRecordsToSb(a, &out);
    BOOL ok = out.p && ecoWriteFileAll(mArgText(argc, args, 0), out.p, out.len);
    sbFree(&out); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvHookSetReplace(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advGet(u);
    if (!a) { setRetBool(ret, FALSE); return; }
    const char* target = mArgText(argc, args, 0);
    const char* body = mArgText(argc, args, 1);
    if (!target || !target[0]) { setRetBool(ret, FALSE); return; }
    int idx = -1;
    for (int i = 0; i < ADV_MAX_HOOK_REPL; i++) {
        if (a->hookReplaces[i].used && strEq(a->hookReplaces[i].target, target)) { idx = i; break; }
        if (!a->hookReplaces[i].used && idx < 0) idx = i;
    }
    if (idx < 0) { setRetBool(ret, FALSE); return; }
    AdvHookReplace* r = &a->hookReplaces[idx];
    if (body && body[0]) {
        r->used = TRUE; copyA(r->target, target, sizeof(r->target));
        if (r->body) GlobalFree(r->body);
        r->body = dupCStrGlobal(body);
    } else {
        if (r->body) GlobalFree(r->body); zeroBytes(r, (unsigned)sizeof(AdvHookReplace));
    }
    if (a->hookEnabled && u->ready) hookInstall(u, a, TRUE);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnAdvHookGetConfigJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!a) { setRetText(ret, "{}"); return; }
    SB out; sbInit(&out); hookBuildConfig(a, &out);
    setRetText(ret, out.p ? out.p : "{}"); sbFree(&out);
}

// ---- Debugger script metadata & search ----
static void advOnScriptParsed(Unit* u, const char* json, const char* sessionId) {
    if (!u || !json) return;
    AdvState* a = advGet(u); if (!a) return;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(json, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return; }
    WMap* m = root.map;
    char id[128], url[1024]; id[0] = url[0] = 0;
    ecoMapText(m, "scriptId", id, sizeof(id));
    ecoMapText(m, "url", url, sizeof(url));
    int sl = ecoMapInt(m, "startLine", 0), el = ecoMapInt(m, "endLine", 0);
    if (id[0]) {
        int slot = -1;
        for (int i = 0; i < ADV_MAX_SCRIPTS; i++) {
            if (a->scripts[i].used && strEq(a->scripts[i].id, id) && strEq(a->scripts[i].session, sessionId ? sessionId : "")) { slot = i; break; }
            if (!a->scripts[i].used && slot < 0) slot = i;
        }
        if (slot < 0) slot = 0;
        AdvScriptRec* s = &a->scripts[slot];
        zeroBytes(s, (unsigned)sizeof(AdvScriptRec));
        s->used = TRUE; copyA(s->session, sessionId ? sessionId : "", sizeof(s->session));
        copyA(s->id, id, sizeof(s->id)); copyA(s->url, url, sizeof(s->url));
        s->startLine = sl; s->endLine = el;
    }
    wvalFree(&root);
}
static char* debuggerGetSource(Unit* u, const char* scriptId, int* outLen) {
    if (outLen) *outLen = 0;
    if (!u || !scriptId || !scriptId[0]) return nullptr;
    SB p; sbInit(&p); sbApp(&p, "{\"scriptId\":"); advJsonQuoted(&p, scriptId); sbCh(&p, '}');
    BOOL ok = FALSE; char* res = advCdpCallDyn(u, "Debugger.getScriptSource", p.p ? p.p : "{}", 8000, &ok);
    sbFree(&p);
    if (!ok || !res) { if (res) GlobalFree(res); return nullptr; }
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    char* src = nullptr;
    if (wParseJsonText(res, &root) && root.type == WV_MAP && root.map) {
        WValue* sv = wvCdpGet(root.map, "scriptSource");
        if (sv && sv->type == WV_TEXT && sv->text) { src = dupCStrGlobal(sv->text); if (outLen) *outLen = cLenA(src); }
    }
    wvalFree(&root); GlobalFree(res);
    return src;
}
static void debugEnsureEnabled(Unit* u, AdvState* a) {
    if (!u || !a || !u->ready || !u->wv) return;
    if (!a->debugEnabled) {
        cdpSubscribe(u, "Debugger.paused", TRUE);
        cdpSubscribe(u, "Debugger.resumed", TRUE);
        cdpSubscribe(u, "Debugger.scriptParsed", TRUE);
        if (advCdpOk(u, "Debugger.enable", "{}", 3000)) a->debugEnabled = TRUE;
    } else cdpSubscribe(u, "Debugger.scriptParsed", TRUE);
}
static void debugSearchScriptsSb(Unit* u, AdvState* a, const char* keyword, const char* session, SB* out) {
    sbCh(out, '[');
    int hits = 0;
    for (int i = 0; i < ADV_MAX_SCRIPTS && hits < 50; i++) {
        AdvScriptRec* s = &a->scripts[i];
        if (!s->used || !strEq(s->session, session ? session : "")) continue;
        if (!s->url[0] || s->url[0] == ' ' ) { if (!advStrContains(s->url, "http") && !advStrContains(s->url, ".js")) continue; }
        int slen = 0; char* src = debuggerGetSource(u, s->id, &slen);
        if (!src) continue;
        if (!keyword || !keyword[0] || advStrContains(src, keyword)) {
            int line = 1; const char* snipStart = src; const char* found = nullptr;
            if (keyword && keyword[0]) {
                int kl = cLenA(keyword);
                for (const char* q = src; *q; q++) {
                    if (*q == '\n') line++;
                    if (!found && q + kl <= src + slen) {
                        int j = 0; for (; j < kl; j++) if (q[j] != keyword[j]) break;
                        if (j == kl) { found = q; const char* ls = q; while (ls > src && ls[-1] != '\n') ls--; snipStart = ls; break; }
                    }
                }
            } else line = s->startLine + 1;
            char snip[300]; int si = 0;
            for (const char* q = snipStart; *q && *q != '\n' && *q != '\r' && si < 280; q++) snip[si++] = *q;
            snip[si] = 0;
            if (hits++) sbCh(out, ',');
            sbApp(out, "{\"scriptId\":"); advJsonQuoted(out, s->id);
            sbApp(out, ",\"url\":"); advJsonQuoted(out, s->url);
            sbApp(out, ",\"line\":"); sbInt(out, line);
            sbApp(out, ",\"snippet\":"); advJsonQuoted(out, snip); sbCh(out, '}');
            if (hits >= 50) { if (src) GlobalFree(src); break; }
        }
        if (src) GlobalFree(src);
    }
    sbCh(out, ']');
}
extern "C" void __cdecl webview2_fnAdvDebugSearchScripts(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advGet(u);
    if (!a) { setRetText(ret, "[]"); return; }
    debugEnsureEnabled(u, a);
    SB out; sbInit(&out); debugSearchScriptsSb(u, a, mArgText(argc, args, 0), "", &out);
    setRetText(ret, out.p ? out.p : "[]"); sbFree(&out);
}
extern "C" void __cdecl webview2_fnAdvDebugGetScriptSource(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args);
    char* src = debuggerGetSource(u, mArgText(argc, args, 0), nullptr);
    setRetText(ret, src ? src : "");
    if (src) GlobalFree(src);
}
extern "C" void __cdecl webview2_fnAdvDebugSetBreakpointEx(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    const char* cond = mArgText(argc, args, 2);
    const char* logmsg = mArgText(argc, args, 3);
    SB condition; sbInit(&condition);
    if (logmsg && logmsg[0]) {
        sbApp(&condition, "console.log("); advJsonQuoted(&condition, logmsg); sbApp(&condition, "),false");
        if (cond && cond[0]) { sbApp(&condition, " && ("); sbApp(&condition, cond); sbApp(&condition, ")"); }
    } else if (cond && cond[0]) sbApp(&condition, cond);
    SB p; sbInit(&p);
    sbApp(&p, "{\"url\":"); advJsonQuoted(&p, mArgText(argc, args, 0));
    sbApp(&p, ",\"lineNumber\":"); sbInt(&p, mArgInt(argc, args, 1));
    if (condition.len) { sbApp(&p, ",\"condition\":"); advJsonQuoted(&p, condition.p ? condition.p : ""); }
    sbCh(&p, '}');
    BOOL ok = FALSE; char* res = advCdpCallDyn(u, "Debugger.setBreakpointByUrl", p.p ? p.p : "{}", 5000, &ok);
    char id[256]; id[0] = 0;
    if (ok && res) {
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (wParseJsonText(res, &root) && root.type == WV_MAP && root.map) { WValue* v = wvCdpGet(root.map, "breakpointId"); if (v && v->type == WV_TEXT) copyA(id, v->text ? v->text : "", sizeof(id)); }
        wvalFree(&root);
    }
    if (res) GlobalFree(res); sbFree(&p); sbFree(&condition);
    setRetText(ret, id);
}
extern "C" void __cdecl webview2_fnAdvDebugGetPauseStackJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!a || !a->debugPauseJson) { setRetText(ret, "[]"); return; }
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    SB out; sbInit(&out); sbCh(&out, '[');
    if (wParseJsonText(a->debugPauseJson, &root) && root.type == WV_MAP && root.map) {
        WValue* cf = wvCdpGet(root.map, "callFrames");
        if (cf && cf->type == WV_LIST && cf->list) {
            for (int i = 0; i < cf->list->count; i++) {
                WValue* f = &cf->list->items[i]; if (f->type != WV_MAP || !f->map) continue;
                if (i) sbCh(&out, ',');
                char fn[256], fid[128]; fn[0] = fid[0] = 0;
                ecoMapText(f->map, "functionName", fn, sizeof(fn));
                ecoMapText(f->map, "callFrameId", fid, sizeof(fid));
                sbApp(&out, "{\"functionName\":"); advJsonQuoted(&out, fn);
                sbApp(&out, ",\"callFrameId\":"); advJsonQuoted(&out, fid);
                WValue* loc = wvCdpGet(f->map, "location");
                sbApp(&out, ",\"location\":");
                if (loc) wwriteJsonValue(&out, loc); else sbApp(&out, "null");
                WValue* sc = wvCdpGet(f->map, "scopeChain");
                sbApp(&out, ",\"scopeChain\":");
                if (sc) wwriteJsonValue(&out, sc); else sbApp(&out, "[]");
                sbCh(&out, '}');
            }
        }
    }
    sbCh(&out, ']'); wvalFree(&root);
    setRetText(ret, out.p ? out.p : "[]"); sbFree(&out);
}
extern "C" void __cdecl webview2_fnAdvDebugGetLocalsJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!u || !a || !a->debugPauseJson) { setRetText(ret, "[]"); return; }
    int frameIdx = argc > 1 ? mArgInt(argc, args, 0) : 0; if (frameIdx < 0) frameIdx = 0;
    char objId[256]; objId[0] = 0;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (wParseJsonText(a->debugPauseJson, &root) && root.type == WV_MAP && root.map) {
        WValue* cf = wvCdpGet(root.map, "callFrames");
        if (cf && cf->type == WV_LIST && cf->list && frameIdx < cf->list->count) {
            WValue* f = &cf->list->items[frameIdx];
            if (f->type == WV_MAP && f->map) {
                WValue* sc = wvCdpGet(f->map, "scopeChain");
                if (sc && sc->type == WV_LIST && sc->list) {
                    for (int i = 0; i < sc->list->count && !objId[0]; i++) {
                        WValue* scp = &sc->list->items[i]; if (scp->type != WV_MAP || !scp->map) continue;
                        char st[64]; ecoMapText(scp->map, "type", st, sizeof(st));
                        if (!(strEq(st, "local") || strEq(st, "closure") || strEq(st, "block"))) continue;
                        WValue* o = wvCdpGet(scp->map, "object");
                        if (o && o->type == WV_MAP && o->map) { WValue* oid = wvCdpGet(o->map, "objectId"); if (oid && oid->type == WV_TEXT) copyA(objId, oid->text ? oid->text : "", sizeof(objId)); }
                    }
                }
            }
        }
    }
    wvalFree(&root);
    if (!objId[0]) { setRetText(ret, "[]"); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"objectId\":"); advJsonQuoted(&p, objId); sbApp(&p, ",\"ownProperties\":true,\"generatePreview\":false}");
    BOOL ok = FALSE; char* res = advCdpCallDyn(u, "Runtime.getProperties", p.p ? p.p : "{}", 5000, &ok);
    sbFree(&p);
    SB out; sbInit(&out); sbCh(&out, '[');
    if (ok && res) {
        WValue r; zeroBytes(&r, (unsigned)sizeof(r)); r.type = WV_NULL;
        if (wParseJsonText(res, &r) && r.type == WV_MAP && r.map) {
            WValue* arr = wvCdpGet(r.map, "result");
            if (arr && arr->type == WV_LIST && arr->list) {
                BOOL first = TRUE;
                for (int i = 0; i < arr->list->count; i++) {
                    WValue* it = &arr->list->items[i]; if (it->type != WV_MAP || !it->map) continue;
                    if (!first) sbCh(&out, ','); first = FALSE;
                    char nm[256], ty[64], desc[512]; nm[0] = ty[0] = desc[0] = 0;
                    ecoMapText(it->map, "name", nm, sizeof(nm));
                    WValue* v = wvCdpGet(it->map, "value");
                    if (v && v->type == WV_MAP && v->map) {
                        ecoMapText(v->map, "type", ty, sizeof(ty));
                        ecoMapText(v->map, "description", desc, sizeof(desc));
                        WValue* vv = wvCdpGet(v->map, "value");
                        if (vv) {
                            if (vv->type == WV_TEXT) copyA(desc, vv->text ? vv->text : "", sizeof(desc));
                            else { SB tmp; sbInit(&tmp); wwriteJsonValue(&tmp, vv); copyA(desc, tmp.p ? tmp.p : "", sizeof(desc)); sbFree(&tmp); }
                        }
                    }
                    sbApp(&out, "{\"name\":"); advJsonQuoted(&out, nm);
                    sbApp(&out, ",\"type\":"); advJsonQuoted(&out, ty);
                    sbApp(&out, ",\"value\":"); advJsonQuoted(&out, desc); sbCh(&out, '}');
                }
            }
        }
        wvalFree(&r); GlobalFree(res);
    }
    sbCh(&out, ']'); setRetText(ret, out.p ? out.p : "[]"); sbFree(&out);
}
extern "C" void __cdecl webview2_fnAdvDebugSetBlackbox(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    const char* pat = mArgText(argc, args, 0);
    BOOL en = argc > 2 ? mArgBool(argc, args, 1) : TRUE;
    SB p; sbInit(&p); sbApp(&p, "{\"patterns\":[");
    if (en && pat && pat[0]) { advJsonQuoted(&p, pat); }
    sbApp(&p, "]}");
    BOOL ok = advCdpOk(u, "Debugger.setBlackboxPatterns", p.p ? p.p : "{}", 5000);
    sbFree(&p); setRetBool(ret, ok);
}

// ---- Worker target management ----
static void advOnWorkerSessionMessage(Unit* u, const char* sessionId, const char* messageJson);
static AdvWorkerSess* workerFind(AdvState* a, const char* sessionId) {
    if (!a || !sessionId) return nullptr;
    for (int i = 0; i < ADV_MAX_WORKERS; i++) if (a->workers[i].used && strEq(a->workers[i].sessionId, sessionId)) return &a->workers[i];
    return nullptr;
}
static AdvWorkerSess* workerAdd(AdvState* a, const char* sessionId, const char* targetId, const char* type, const char* url) {
    if (!a || !sessionId || !sessionId[0]) return nullptr;
    AdvWorkerSess* s = workerFind(a, sessionId);
    if (!s) {
        for (int i = 0; i < ADV_MAX_WORKERS; i++) if (!a->workers[i].used) { s = &a->workers[i]; break; }
    }
    if (!s) return nullptr;
    zeroBytes(s, (unsigned)sizeof(AdvWorkerSess));
    s->used = TRUE; copyA(s->sessionId, sessionId, sizeof(s->sessionId));
    if (targetId) copyA(s->targetId, targetId, sizeof(s->targetId));
    if (type) copyA(s->type, type, sizeof(s->type));
    if (url) copyA(s->url, url, sizeof(s->url));
    return s;
}
static void workerSendInner(Unit* u, const char* sessionId, const char* innerJson) {
    if (!u || !sessionId || !innerJson) return;
    SB p; sbInit(&p);
    sbApp(&p, "{\"sessionId\":"); advJsonQuoted(&p, sessionId);
    sbApp(&p, ",\"message\":"); advJsonQuoted(&p, innerJson); sbCh(&p, '}');
    advCdpNoop(u, "Target.sendMessageToTarget", p.p ? p.p : "{}");
    sbFree(&p);
}
static void workerSendCmd(Unit* u, AdvState* a, const char* sessionId, const char* method, const char* paramsJson) {
    int id = ++a->workerNextId;
    SB inner; sbInit(&inner);
    sbApp(&inner, "{\"id\":"); sbInt(&inner, id);
    sbApp(&inner, ",\"method\":"); advJsonQuoted(&inner, method);
    sbApp(&inner, ",\"params\":"); sbApp(&inner, paramsJson && paramsJson[0] ? paramsJson : "{}"); sbCh(&inner, '}');
    workerSendInner(u, sessionId, inner.p ? inner.p : "{}");
    sbFree(&inner);
}
static BOOL workerCall(Unit* u, AdvState* a, const char* sessionId, const char* method, const char* paramsJson, int timeoutMs, char* out, int outCap) {
    if (out && outCap > 0) out[0] = 0;
    if (!u || !a || !sessionId || !sessionId[0] || !u->ready) return FALSE;
    if (a->workerPendingId != 0) { // nested worker call: minimal fallback
        if (out && outCap > 0) copyA(out, "{}", outCap);
        return FALSE;
    }
    int id = ++a->workerNextId;
    a->workerPendingId = id;
    copyA(a->workerPendingSession, sessionId, sizeof(a->workerPendingSession));
    a->workerPendingDone = FALSE; a->workerPendingOk = FALSE;
    if (a->workerPendingResult) { GlobalFree(a->workerPendingResult); a->workerPendingResult = nullptr; }
    SB inner; sbInit(&inner);
    sbApp(&inner, "{\"id\":"); sbInt(&inner, id);
    sbApp(&inner, ",\"method\":"); advJsonQuoted(&inner, method);
    sbApp(&inner, ",\"params\":"); sbApp(&inner, paramsJson && paramsJson[0] ? paramsJson : "{}"); sbCh(&inner, '}');
    workerSendInner(u, sessionId, inner.p ? inner.p : "{}");
    sbFree(&inner);
    DWORD start = GetTickCount();
    while (!a->workerPendingDone) {
        DWORD el = (DWORD)(GetTickCount() - start);
        if (timeoutMs > 0 && el >= (DWORD)timeoutMs) break;
        wvWaitPump(nullptr, 30);
    }
    BOOL ok = a->workerPendingDone && a->workerPendingOk;
    if (a->workerPendingResult) {
        if (out && outCap > 0) copyA(out, a->workerPendingResult, outCap);
        GlobalFree(a->workerPendingResult); a->workerPendingResult = nullptr;
    }
    a->workerPendingId = 0; a->workerPendingSession[0] = 0; a->workerPendingDone = FALSE;
    return ok;
}
static void workerHookInject(Unit* u, AdvState* a, const char* sessionId) {
    SB script; sbInit(&script); hookBuildScript(a, &script);
    SB p; sbInit(&p);
    sbApp(&p, "{\"expression\":"); advJsonQuoted(&p, script.p ? script.p : "");
    sbApp(&p, ",\"returnByValue\":true,\"awaitPromise\":true}");
    workerSendCmd(u, a, sessionId, "Runtime.evaluate", p.p ? p.p : "{}");
    sbFree(&p); sbFree(&script);
}
static void workerSetup(Unit* u, AdvState* a, AdvWorkerSess* s) {
    if (!u || !a || !s) return;
    workerSendCmd(u, a, s->sessionId, "Runtime.enable", "{}");
    workerSendCmd(u, a, s->sessionId, "Debugger.enable", "{}");
    workerSendCmd(u, a, s->sessionId, "Network.enable", "{}");
    workerSendCmd(u, a, s->sessionId, "Runtime.runIfWaitingForDebugger", "{}");
    if (a->workerAutoHook) { workerHookInject(u, a, s->sessionId); s->hookInjected = TRUE; }
}
static void advOnTargetEvent(Unit* u, const char* name, const char* json) {
    if (!u || !json) return;
    AdvState* a = advGet(u); if (!a) return;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(json, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return; }
    WMap* m = root.map;
    if (strEq(name, "Target.attachedToTarget")) {
        char sid[128]; sid[0] = 0; ecoMapText(m, "sessionId", sid, sizeof(sid));
        WValue* ti = wvCdpGet(m, "targetInfo");
        char tid[128], typ[64], url[1024]; tid[0] = typ[0] = url[0] = 0;
        if (ti && ti->type == WV_MAP && ti->map) {
            ecoMapText(ti->map, "targetId", tid, sizeof(tid));
            ecoMapText(ti->map, "type", typ, sizeof(typ));
            ecoMapText(ti->map, "url", url, sizeof(url));
        }
        if (sid[0] && (strEq(typ, "worker") || strEq(typ, "service_worker") || strEq(typ, "shared_worker"))) {
            AdvWorkerSess* s = workerAdd(a, sid, tid, typ, url);
            if (s) workerSetup(u, a, s);
        }
    } else if (strEq(name, "Target.detachedFromTarget")) {
        char sid[128]; sid[0] = 0; ecoMapText(m, "sessionId", sid, sizeof(sid));
        if (sid[0]) {
            AdvWorkerSess* s = workerFind(a, sid);
            if (s) zeroBytes(s, (unsigned)sizeof(AdvWorkerSess));
            for (int i = 0; i < ADV_MAX_SCRIPTS; i++) if (a->scripts[i].used && strEq(a->scripts[i].session, sid)) zeroBytes(&a->scripts[i], (unsigned)sizeof(AdvScriptRec));
        }
    } else if (strEq(name, "Target.receivedMessageFromTarget")) {
        char sid[128], msgJson[512]; sid[0] = 0;
        ecoMapText(m, "sessionId", sid, sizeof(sid));
        WValue* mv = wvCdpGet(m, "message");
        if (mv && mv->type == WV_TEXT && mv->text && sid[0]) {
            advOnWorkerSessionMessage(u, sid, mv->text);
        }
    }
    wvalFree(&root);
}
static void advOnWorkerSessionMessage(Unit* u, const char* sessionId, const char* messageJson) {
    if (!u || !sessionId || !messageJson) return;
    AdvState* a = advGet(u); if (!a) return;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(messageJson, &root) || root.type != WV_MAP || !root.map) { wvalFree(&root); return; }
    WMap* m = root.map;
    int id = ecoMapInt(m, "id", 0);
    if (id > 0 && a->workerPendingId == id && strEq(a->workerPendingSession, sessionId)) {
        a->workerPendingOk = !wvCdpGet(m, "error");
        if (a->workerPendingResult) GlobalFree(a->workerPendingResult);
        a->workerPendingResult = dupCStrGlobal(messageJson);
        a->workerPendingDone = TRUE;
        wvalFree(&root);
        return;
    }
    char method[128]; method[0] = 0; ecoMapText(m, "method", method, sizeof(method));
    WValue* pv = wvCdpGet(m, "params");
    if (method[0] && pv) {
        SB pj; sbInit(&pj); wwriteJsonValue(&pj, pv);
        const char* params = pj.p ? pj.p : "{}";
        if (strEq(method, "Debugger.scriptParsed")) advOnScriptParsed(u, params, sessionId);
        else if (strEq(method, "Debugger.paused")) {
            char reason[64]; reason[0] = 0; ecoMapText(pv->type == WV_MAP ? pv->map : nullptr, "reason", reason, sizeof(reason));
            fireBrowserTextText(u, EV_DEBUG_PAUSED, reason, params);
        } else if (strEq(method, "Runtime.consoleAPICalled")) {
            WValue* args = (pv->type == WV_MAP && pv->map) ? wvCdpGet(pv->map, "args") : nullptr;
            if (args && args->type == WV_LIST && args->list) {
                for (int i = 0; i < args->list->count; i++) {
                    WValue* it = &args->list->items[i]; if (it->type != WV_MAP || !it->map) continue;
                    WValue* val = wvCdpGet(it->map, "value");
                    if (val && val->type == WV_TEXT && val->text && advStrContains(val->text, "__WvHook__")) {
                        const char* rec = val->text;
                        const char* marker = "__WvHook__";
                        while (*rec && !(rec[0] == marker[0] && advStrContains(rec, marker))) rec++;
                        // locate marker
                        int ml = cLenA(marker);
                        for (const char* q = val->text; *q; q++) { int j = 0; for (; j < ml; j++) if (q[j] != marker[j]) break; if (j == ml) { hookProcessRecordJson(u, q + ml); break; } }
                        break;
                    }
                }
            }
        } else if (advStrContains(method, "Network.")) {
            SB evName; sbInit(&evName); sbApp(&evName, "worker."); sbApp(&evName, method);
            advDebugLogEvent(u, evName.p ? evName.p : method, params);
            fireBrowserTextText(u, EV_CDP_EVENT, evName.p ? evName.p : method, params);
            if (strEq(method, "Network.requestWillBeSent") && pv->type == WV_MAP && pv->map) {
                char rid[128], rurl[2048], rmethod[32]; rid[0] = rurl[0] = rmethod[0] = 0;
                ecoMapText(pv->map, "requestId", rid, sizeof(rid));
                WValue* rq = wvCdpGet(pv->map, "request");
                if (rq && rq->type == WV_MAP && rq->map) { ecoMapText(rq->map, "url", rurl, sizeof(rurl)); ecoMapText(rq->map, "method", rmethod, sizeof(rmethod)); }
                SB init, stack; sbInit(&init); sbInit(&stack);
                WValue* iv = wvCdpGet(pv->map, "initiator"); if (iv) wwriteJsonValue(&init, iv); else sbApp(&init, "null");
                WValue* sv = nullptr; if (iv && iv->type == WV_MAP && iv->map) sv = wvCdpGet(iv->map, "stack");
                if (sv) wwriteJsonValue(&stack, sv); else sbApp(&stack, "null");
                fireNetRequestEv(u, rid, rurl, rmethod[0] ? rmethod : "GET", init.p ? init.p : "null", stack.p ? stack.p : "null");
                sbFree(&init); sbFree(&stack);
            }
            sbFree(&evName);
        }
        sbFree(&pj);
    }
    wvalFree(&root);
}
extern "C" void __cdecl webview2_fnAdvWorkerEnable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    AdvState* a = advGet(u); if (!a) { setRetBool(ret, FALSE); return; }
    a->workerAutoHook = argc > 1 ? mArgBool(argc, args, 0) : TRUE;
    if (!u->ready) { a->workerEnabled = TRUE; setRetBool(ret, TRUE); return; }
    cdpSubscribe(u, "Target.attachedToTarget", TRUE);
    cdpSubscribe(u, "Target.detachedFromTarget", TRUE);
    cdpSubscribe(u, "Target.receivedMessageFromTarget", TRUE);
    BOOL ok = advCdpOk(u, "Target.setAutoAttach", "{\"autoAttach\":true,\"waitForDebuggerOnStart\":false,\"flatten\":false}", 4000);
    if (ok) a->workerEnabled = TRUE;
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvWorkerDisable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    AdvState* a = advGet(u); if (!a) { setRetBool(ret, FALSE); return; }
    if (u->ready) advCdpNoop(u, "Target.setAutoAttach", "{\"autoAttach\":false,\"waitForDebuggerOnStart\":false,\"flatten\":false}");
    for (int i = 0; i < ADV_MAX_WORKERS; i++) if (a->workers[i].used) zeroBytes(&a->workers[i], (unsigned)sizeof(AdvWorkerSess));
    a->workerEnabled = FALSE;
    cdpUnsubscribe(u, "Target.attachedToTarget");
    cdpUnsubscribe(u, "Target.detachedFromTarget");
    cdpUnsubscribe(u, "Target.receivedMessageFromTarget");
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnAdvWorkerListJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); if (!u || !u->ready) { setRetText(ret, "{}"); return; }
    BOOL ok = FALSE; char* res = advCdpCallDyn(u, "Target.getTargets", "{}", 5000, &ok);
    setRetText(ret, (ok && res) ? res : "{}");
    if (res) GlobalFree(res);
}
extern "C" void __cdecl webview2_fnAdvWorkerAttach(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advGet(u);
    const char* targetId = mArgText(argc, args, 0);
    if (!a || !u || !u->ready || !targetId || !targetId[0]) { setRetBool(ret, FALSE); return; }
    cdpSubscribe(u, "Target.attachedToTarget", TRUE);
    cdpSubscribe(u, "Target.detachedFromTarget", TRUE);
    cdpSubscribe(u, "Target.receivedMessageFromTarget", TRUE);
    SB p; sbInit(&p); sbApp(&p, "{\"targetId\":"); advJsonQuoted(&p, targetId); sbApp(&p, ",\"flatten\":false}");
    BOOL ok = FALSE; char* res = advCdpCallDyn(u, "Target.attachToTarget", p.p ? p.p : "{}", 5000, &ok);
    sbFree(&p);
    char sid[128]; sid[0] = 0;
    if (ok && res) {
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (wParseJsonText(res, &root) && root.type == WV_MAP && root.map) { WValue* v = wvCdpGet(root.map, "sessionId"); if (v && v->type == WV_TEXT) copyA(sid, v->text ? v->text : "", sizeof(sid)); }
        wvalFree(&root);
    }
    if (res) GlobalFree(res);
    if (!sid[0]) { setRetBool(ret, FALSE); return; }
    AdvWorkerSess* s = workerAdd(a, sid, targetId, "worker", "");
    if (s) workerSetup(u, a, s);
    setRetBool(ret, s != nullptr);
}
extern "C" void __cdecl webview2_fnAdvWorkerDetach(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    const char* sid = mArgText(argc, args, 0);
    if (!a || !u || !sid || !sid[0]) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"sessionId\":"); advJsonQuoted(&p, sid); sbCh(&p, '}');
    advCdpNoop(u, "Target.detachFromTarget", p.p ? p.p : "{}");
    sbFree(&p);
    AdvWorkerSess* s = workerFind(a, sid); if (s) zeroBytes(s, (unsigned)sizeof(AdvWorkerSess));
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnAdvWorkerExec(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!a || !u) { setRetText(ret, ""); return; }
    SB p; sbInit(&p);
    sbApp(&p, "{\"expression\":"); advJsonQuoted(&p, mArgText(argc, args, 1));
    sbApp(&p, ",\"returnByValue\":true,\"awaitPromise\":true,\"userGesture\":true}");
    char* res = wvOutBuf(65536);
    if (!res) { sbFree(&p); setRetText(ret, ""); return; }
    BOOL ok = workerCall(u, a, mArgText(argc, args, 0), "Runtime.evaluate", p.p ? p.p : "{}", 8000, res, 65536);
    sbFree(&p);
    char* val = wvOutBuf(65536); if (val) val[0] = 0;
    if (ok && res && val) {
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (wParseJsonText(res, &root) && root.type == WV_MAP && root.map) {
            WValue* r = wvCdpGet(root.map, "result");
            if (r && r->type == WV_MAP && r->map) {
                WValue* rv = wvCdpGet(r->map, "result");
                if (rv) advParseEvalResult(res, val, 65536);
            }
        }
        wvalFree(&root);
    }
    GlobalFree(res);
    wvRetOwnedText(ret, val);
}
static void workerSearchSb(Unit* u, AdvState* a, const char* sessionId, const char* keyword, SB* out) {
    sbCh(out, '[');
    if (!a || !u) { sbCh(out, ']'); return; }
    int hits = 0;
    for (int i = 0; i < ADV_MAX_SCRIPTS && hits < 50; i++) {
        AdvScriptRec* s = &a->scripts[i];
        if (!s->used || !strEq(s->session, sessionId ? sessionId : "")) continue;
        if (!s->url[0]) continue;
        SB p; sbInit(&p); sbApp(&p, "{\"scriptId\":"); advJsonQuoted(&p, s->id); sbCh(&p, '}');
        char* res = wvOutBuf(2 * 1024 * 1024); if (!res) { sbFree(&p); break; }
        BOOL ok = workerCall(u, a, sessionId, "Debugger.getScriptSource", p.p ? p.p : "{}", 8000, res, 2 * 1024 * 1024);
        sbFree(&p);
        if (!ok || !res) { if (res) GlobalFree(res); continue; }
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        char* src = nullptr;
        if (wParseJsonText(res, &root) && root.type == WV_MAP && root.map) {
            WValue* r = wvCdpGet(root.map, "result");
            if (r && r->type == WV_MAP && r->map) { WValue* sv = wvCdpGet(r->map, "scriptSource"); if (sv && sv->type == WV_TEXT) src = dupCStrGlobal(sv->text ? sv->text : ""); }
        }
        wvalFree(&root); GlobalFree(res);
        if (src) {
            if (!keyword || !keyword[0] || advStrContains(src, keyword)) {
                int line = 1; const char* snipStart = src; int kl = keyword ? cLenA(keyword) : 0;
                int srclen = cLenA(src);
                if (kl > 0) {
                    for (const char* q = src; *q; q++) {
                        if (*q == '\n') line++;
                        if (q + kl <= src + srclen) { int j = 0; for (; j < kl; j++) if (q[j] != keyword[j]) break; if (j == kl) { snipStart = q; while (snipStart > src && snipStart[-1] != '\n') snipStart--; break; } }
                    }
                }
                char snip[300]; int si = 0; for (const char* q = snipStart; *q && *q != '\n' && *q != '\r' && si < 280; q++) snip[si++] = *q; snip[si] = 0;
                if (hits++) sbCh(out, ',');
                sbApp(out, "{\"scriptId\":"); advJsonQuoted(out, s->id);
                sbApp(out, ",\"url\":"); advJsonQuoted(out, s->url);
                sbApp(out, ",\"line\":"); sbInt(out, line);
                sbApp(out, ",\"snippet\":"); advJsonQuoted(out, snip); sbCh(out, '}');
            }
            GlobalFree(src);
            if (hits >= 50) break;
        }
    }
    sbCh(out, ']');
}
extern "C" void __cdecl webview2_fnAdvWorkerSearchScripts(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    SB out; sbInit(&out); workerSearchSb(u, a, mArgText(argc, args, 0), mArgText(argc, args, 1), &out);
    setRetText(ret, out.p ? out.p : "[]"); sbFree(&out);
}
extern "C" void __cdecl webview2_fnAdvWorkerGetScriptSource(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!a || !u) { setRetText(ret, ""); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"scriptId\":"); advJsonQuoted(&p, mArgText(argc, args, 1)); sbCh(&p, '}');
    char* res = wvOutBuf(2 * 1024 * 1024);
    if (!res) { sbFree(&p); setRetText(ret, ""); return; }
    BOOL ok = workerCall(u, a, mArgText(argc, args, 0), "Debugger.getScriptSource", p.p ? p.p : "{}", 8000, res, 2 * 1024 * 1024);
    sbFree(&p);
    char* out = nullptr;
    if (ok && res) {
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (wParseJsonText(res, &root) && root.type == WV_MAP && root.map) {
            WValue* r = wvCdpGet(root.map, "result");
            if (r && r->type == WV_MAP && r->map) { WValue* sv = wvCdpGet(r->map, "scriptSource"); if (sv && sv->type == WV_TEXT) out = dupCStrGlobal(sv->text ? sv->text : ""); }
        }
        wvalFree(&root);
    }
    if (res) GlobalFree(res);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnAdvWorkerSetBreakpoint(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!a || !u) { setRetText(ret, ""); return; }
    SB p; sbInit(&p);
    sbApp(&p, "{\"url\":"); advJsonQuoted(&p, mArgText(argc, args, 1));
    sbApp(&p, ",\"lineNumber\":"); sbInt(&p, mArgInt(argc, args, 2)); sbCh(&p, '}');
    char* res = wvOutBuf(8192);
    if (!res) { sbFree(&p); setRetText(ret, ""); return; }
    BOOL ok = workerCall(u, a, mArgText(argc, args, 0), "Debugger.setBreakpointByUrl", p.p ? p.p : "{}", 8000, res, 8192);
    sbFree(&p);
    char id[256]; id[0] = 0;
    if (ok && res) {
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (wParseJsonText(res, &root) && root.type == WV_MAP && root.map) {
            WValue* r = wvCdpGet(root.map, "result");
            if (r && r->type == WV_MAP && r->map) { WValue* v = wvCdpGet(r->map, "breakpointId"); if (v && v->type == WV_TEXT) copyA(id, v->text ? v->text : "", sizeof(id)); }
        }
        wvalFree(&root);
    }
    if (res) GlobalFree(res);
    setRetText(ret, id);
}
extern "C" void __cdecl webview2_fnAdvWorkerRemoveBreakpoint(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    if (!a || !u) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"breakpointId\":"); advJsonQuoted(&p, mArgText(argc, args, 1)); sbCh(&p, '}');
    char* res = wvOutBuf(4096);
    BOOL ok = res && workerCall(u, a, mArgText(argc, args, 0), "Debugger.removeBreakpoint", p.p ? p.p : "{}", 8000, res, 4096);
    if (res) GlobalFree(res);
    sbFree(&p); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvWorkerGetStateJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args); AdvState* a = advPeek(u);
    SB out; sbInit(&out); sbApp(&out, "{\"enabled\":"); sbApp(&out, (a && a->workerEnabled) ? "true" : "false");
    sbApp(&out, ",\"autoHook\":"); sbApp(&out, (a && a->workerAutoHook) ? "true" : "false");
    sbApp(&out, ",\"workers\":[");
    BOOL first = TRUE;
    if (a) for (int i = 0; i < ADV_MAX_WORKERS; i++) {
        AdvWorkerSess* s = &a->workers[i]; if (!s->used) continue;
        if (!first) sbCh(&out, ','); first = FALSE;
        sbApp(&out, "{\"sessionId\":"); advJsonQuoted(&out, s->sessionId);
        sbApp(&out, ",\"targetId\":"); advJsonQuoted(&out, s->targetId);
        sbApp(&out, ",\"type\":"); advJsonQuoted(&out, s->type);
        sbApp(&out, ",\"url\":"); advJsonQuoted(&out, s->url);
        sbApp(&out, ",\"hookInjected\":"); sbApp(&out, s->hookInjected ? "true" : "false"); sbCh(&out, '}');
    }
    sbApp(&out, "],\"scripts\":[");
    first = TRUE;
    if (a) for (int i = 0; i < ADV_MAX_SCRIPTS; i++) {
        AdvScriptRec* s = &a->scripts[i]; if (!s->used) continue;
        if (!first) sbCh(&out, ','); first = FALSE;
        sbApp(&out, "{\"sessionId\":"); advJsonQuoted(&out, s->session);
        sbApp(&out, ",\"scriptId\":"); advJsonQuoted(&out, s->id);
        sbApp(&out, ",\"url\":"); advJsonQuoted(&out, s->url); sbCh(&out, '}');
    }
    sbApp(&out, "]}");
    setRetText(ret, out.p ? out.p : "{}"); sbFree(&out);
}

// ---- request replay / signature calculator ----
static void replayBuildScript(const char* reqJson, SB* js) {
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    char* url = (char*)GlobalAlloc(GPTR, 4096); if (!url) { sbApp(js, "''"); return; }
    url[0] = 0; char method[32]; copyA(method, "GET", sizeof(method));
    SB headers, body; sbInit(&headers); sbApp(&headers, "{}"); sbInit(&body); body.p = nullptr;
    BOOL hasBody = FALSE;
    if (wParseJsonText(reqJson ? reqJson : "{}", &root) && root.type == WV_MAP && root.map) {
        WMap* m = root.map;
        ecoMapText(m, "url", url, 4096);
        ecoMapText(m, "method", method, sizeof(method));
        WValue* hv = wvCdpGet(m, "headers");
        if (hv) { sbFree(&headers); sbInit(&headers); wwriteJsonValue(&headers, hv); }
        WValue* bv = wvCdpGet(m, "body");
        if (bv) {
            sbInit(&body);
            if (bv->type == WV_TEXT) advJsonQuoted(&body, bv->text ? bv->text : "");
            else wwriteJsonValue(&body, bv);
            hasBody = TRUE;
        }
    }
    sbApp(js, "(async function(){try{var __h="); sbApp(js, headers.p ? headers.p : "{}");
    sbApp(js, ";var __o={method:"); advJsonQuoted(js, method); sbApp(js, ",headers:__h,credentials:'include'");
    if (hasBody) { sbApp(js, ",body:"); sbApp(js, body.p ? body.p : "\"\""); }
    sbApp(js, "};var __r=await fetch("); advJsonQuoted(js, url);
    sbApp(js, ",__o);var __t=await __r.text();var __hs={};__r.headers.forEach(function(v,k){__hs[k]=v;});return JSON.stringify({ok:true,status:__r.status,statusText:__r.statusText,url:__r.url,headers:__hs,body:__t});}catch(e){return JSON.stringify({ok:false,error:String(e&&e.message||e)});}})()");
    sbFree(&headers); sbFree(&body); wvalFree(&root); if (url) GlobalFree(url);
}
static BOOL replayExec(Unit* u, const char* reqJson, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!u || !u->ready) return FALSE;
    SB js; sbInit(&js); replayBuildScript(reqJson, &js);
    BOOL ok = advEval(u, 0, js.p ? js.p : "", 15000, out, cap);
    sbFree(&js);
    return ok;
}
static unsigned fnv1a(const char* s) {
    unsigned h = 2166136261u;
    if (!s) return h;
    while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
    return h;
}
extern "C" void __cdecl webview2_fnAdvReplayRequest(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args);
    char* out = wvOutBuf(1024 * 1024);
    if (!out) { setRetText(ret, "{}"); return; }
    if (!replayExec(u, mArgText(argc, args, 0), out, 1024 * 1024)) copyA(out, "{\"ok\":false,\"error\":\"replay failed\"}", 1024 * 1024);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnAdvReplayCompare(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args);
    char* a = wvOutBuf(1024 * 1024); char* b = wvOutBuf(1024 * 1024);
    if (!a || !b) { if (a) GlobalFree(a); if (b) GlobalFree(b); setRetText(ret, "{}"); return; }
    replayExec(u, mArgText(argc, args, 0), a, 1024 * 1024);
    replayExec(u, mArgText(argc, args, 1), b, 1024 * 1024);
    // extract status/body from each response
    SB out; sbInit(&out);
    WValue ra, rb; zeroBytes(&ra, (unsigned)sizeof(ra)); ra.type = WV_NULL; zeroBytes(&rb, (unsigned)sizeof(rb)); rb.type = WV_NULL;
    wParseJsonText(a, &ra); wParseJsonText(b, &rb);
    WMap* ma = (ra.type == WV_MAP) ? ra.map : nullptr; WMap* mb = (rb.type == WV_MAP) ? rb.map : nullptr;
    int sa = ma ? ecoMapInt(ma, "status", 0) : 0; int sbv = mb ? ecoMapInt(mb, "status", 0) : 0;
    char* ba = nullptr; char* bb = nullptr;
    WValue* bva = ma ? wvCdpGet(ma, "body") : nullptr; WValue* bvb = mb ? wvCdpGet(mb, "body") : nullptr;
    const char* ta = (bva && bva->type == WV_TEXT) ? bva->text : ""; const char* tb = (bvb && bvb->type == WV_TEXT) ? bvb->text : "";
    unsigned ha = fnv1a(ta), hb = fnv1a(tb);
    BOOL sameBody = strEq(ta, tb);
    sbApp(&out, "{\"a\":{\"ok\":"); sbApp(&out, (ma && ecoMapBool(ma, "ok", FALSE)) ? "true" : "false");
    sbApp(&out, ",\"status\":"); sbInt(&out, sa); sbApp(&out, ",\"bodyLength\":"); sbInt(&out, cLenA(ta));
    sbApp(&out, ",\"bodyHash\":"); { char hb2[32]; wsprintfA(hb2, "%u", ha); sbApp(&out, hb2); }
    sbApp(&out, ",\"bodySnippet\":"); { char sn[220]; copyA(sn, ta, 200); advJsonQuoted(&out, sn); }
    sbApp(&out, "},\"b\":{\"ok\":"); sbApp(&out, (mb && ecoMapBool(mb, "ok", FALSE)) ? "true" : "false");
    sbApp(&out, ",\"status\":"); sbInt(&out, sbv); sbApp(&out, ",\"bodyLength\":"); sbInt(&out, cLenA(tb));
    sbApp(&out, ",\"bodyHash\":"); { char hb2[32]; wsprintfA(hb2, "%u", hb); sbApp(&out, hb2); }
    sbApp(&out, ",\"bodySnippet\":"); { char sn[220]; copyA(sn, tb, 200); advJsonQuoted(&out, sn); }
    sbApp(&out, "},\"sameStatus\":"); sbApp(&out, sa == sbv ? "true" : "false");
    sbApp(&out, ",\"sameBody\":"); sbApp(&out, sameBody ? "true" : "false");
    sbApp(&out, ",\"sameHash\":"); sbApp(&out, ha == hb ? "true" : "false"); sbCh(&out, '}');
    wvalFree(&ra); wvalFree(&rb);
    if (a) GlobalFree(a); if (b) GlobalFree(b);
    char* ta2 = nullptr; (void)ba; (void)bb; (void)ta2;
    setRetText(ret, out.p ? out.p : "{}"); sbFree(&out);
}
static void signRunInternal(Unit* u, const char* source, const char* argsJson, int timeoutMs, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!u || !u->ready || !source || !source[0]) { if (out && cap > 0) copyA(out, "{\"ok\":false,\"error\":\"empty source\"}", cap); return; }
    const char* s = source;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    SB js; sbInit(&js);
    sbApp(&js, "(async function(){try{");
    if (advStrContains(s, "=>") || (s[0] == 'f' && (advStrContains(s, "function") || advStrContains(s, "function*"))) || s[0] == '(' || s[0] == '[') {
        sbApp(&js, "var __fn=("); sbApp(&js, s); sbApp(&js, ");");
    } else {
        sbApp(&js, "var __fn=eval("); advJsonQuoted(&js, s); sbApp(&js, ");");
    }
    const char* aj = argsJson ? argsJson : "[]";
    while (*aj == ' ' || *aj == '\t' || *aj == '\r' || *aj == '\n') aj++;
    sbApp(&js, "if(typeof __fn!=='function')throw new Error('source is not a function');var __args=");
    if (*aj == '[') sbApp(&js, aj); else { sbCh(&js, '['); sbApp(&js, aj); sbCh(&js, ']'); }
    sbApp(&js, ";var __r=await __fn.apply(null,__args);var __out;try{__out=JSON.stringify(__r);if(__out===undefined)__out=JSON.stringify({ok:true,result:null});else __out=JSON.stringify({ok:true,result:JSON.parse(__out)});}catch(e){__out=JSON.stringify({ok:true,result:String(__r)});}return __out;}catch(e){return JSON.stringify({ok:false,error:String(e&&e.message||e)});}})()");
    advEval(u, 0, js.p ? js.p : "", timeoutMs > 0 ? timeoutMs : 8000, out, cap);
    sbFree(&js);
}
extern "C" void __cdecl webview2_fnAdvSignCalc(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args);
    char* out = wvOutBuf(256 * 1024);
    if (!out) { setRetText(ret, "{}"); return; }
    signRunInternal(u, mArgText(argc, args, 0), mArgText(argc, args, 1), argc > 3 ? mArgInt(argc, args, 2) : 8000, out, 256 * 1024);
    if (!out[0]) copyA(out, "{\"ok\":false,\"error\":\"calc failed\"}", 256 * 1024);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnAdvSignExport(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args);
    const char* name = mArgText(argc, args, 0);
    const char* source = mArgText(argc, args, 1);
    const char* sample = mArgText(argc, args, 2);
    const char* path = mArgText(argc, args, 3);
    if (!u || !path || !path[0] || !source || !source[0]) { setRetBool(ret, FALSE); return; }
    SB out; sbInit(&out);
    sbApp(&out, "{\"version\":1,\"name\":"); advJsonQuoted(&out, name ? name : "sign");
    sbApp(&out, ",\"source\":"); advJsonQuoted(&out, source);
    sbApp(&out, ",\"argsSample\":"); advJsonQuoted(&out, sample && sample[0] ? sample : "[]");
    sbApp(&out, ",\"createdAt\":"); { char tb[32]; wsprintfA(tb, "%u", (unsigned)GetTickCount()); sbApp(&out, tb); }
    sbCh(&out, '}');
    BOOL ok = ecoWriteFileAll(path, out.p ? out.p : "{}", out.len);
    sbFree(&out); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnAdvSignRunFile(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = advUnitFromThis(argc, args);
    const char* path = mArgText(argc, args, 0);
    const char* argsJson = mArgText(argc, args, 1);
    if (!u || !path || !path[0]) { setRetText(ret, "{}"); return; }
    int len = 0; char* data = advReadFileAll(path, &len);
    if (!data) { setRetText(ret, "{\"ok\":false,\"error\":\"cannot read file\"}"); return; }
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    char* out = wvOutBuf(256 * 1024);
    if (!out) { GlobalFree(data); setRetText(ret, "{}"); return; }
    out[0] = 0;
    if (wParseJsonText(data, &root) && root.type == WV_MAP && root.map) {
        WValue* sv = wvCdpGet(root.map, "source");
        WValue* av = wvCdpGet(root.map, "argsSample");
        const char* src = (sv && sv->type == WV_TEXT) ? sv->text : "";
        const char* aj = (argsJson && argsJson[0]) ? argsJson : ((av && av->type == WV_TEXT) ? av->text : "[]");
        signRunInternal(u, src, aj, 8000, out, 256 * 1024);
    }
    if (!out[0]) copyA(out, "{\"ok\":false,\"error\":\"invalid sign file\"}", 256 * 1024);
    wvalFree(&root); GlobalFree(data);
    wvRetOwnedText(ret, out);
}
