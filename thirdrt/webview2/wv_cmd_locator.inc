// wv_cmd_locator.inc - Locator, declarative form fill, batch runner, manual takeover
static const char kFfHelperScript[] = R"JS((function(){
if(window.__wvff)return;
var H={};
function txt(el){try{return (el.innerText!==undefined&&el.innerText!==null?el.innerText:(el.textContent||'')).trim();}catch(e){return '';}}
function vis(el){try{if(!el||!el.getBoundingClientRect)return false;var s=window.getComputedStyle(el);if(!s||s.display==='none'||s.visibility==='hidden'||s.visibility==='collapse')return false;var r=el.getBoundingClientRect();return r.width>0&&r.height>0;}catch(e){return false;}}
function ena(el){try{if(!el)return false;if(el.disabled)return false;if(el.getAttribute&&el.getAttribute('aria-disabled')==='true')return false;return true;}catch(e){return true;}}
function impRole(el){var t=(el.tagName||'').toLowerCase();var ty=(el.getAttribute&&el.getAttribute('type')||'').toLowerCase();if(t==='button')return 'button';if(t==='a'&&el.hasAttribute('href'))return 'link';if(t==='select')return 'combobox';if(t==='textarea')return 'textbox';if(t==='input'){if(ty==='checkbox')return 'checkbox';if(ty==='radio')return 'radio';if(ty==='button'||ty==='submit'||ty==='reset')return 'button';if(ty==='range')return 'slider';return 'textbox';}if(/^h[1-6]$/.test(t))return 'heading';if(t==='img')return 'img';if(t==='nav')return 'navigation';if(t==='main')return 'main';if(t==='form')return 'form';return '';}
function shadowCollect(root,sel,out){var list;try{list=root.querySelectorAll('*');}catch(e){list=[];}for(var i=0;i<list.length;i++){var el=list[i];try{if(el.matches&&el.matches(sel))out.push(el);}catch(e){}if(el.shadowRoot){try{shadowCollect(el.shadowRoot,sel,out);}catch(e){}}}}
function resolveIn(spec,doc){
 if(!spec)return [];
 if(typeof spec==='string'){try{return Array.prototype.slice.call(doc.querySelectorAll(spec));}catch(e){return [];}}
 var t=spec;
 var kind=t.kind||t.by||(t.xpath!==undefined?'xpath':t.placeholder!==undefined?'placeholder':t.label!==undefined?'label':t.role!==undefined?'role':t.testid!==undefined?'testid':t.text!==undefined?'text':t.name!==undefined?'name':'css');
 var val='';
 if(kind==='role'){val=t.role!==undefined?t.role:(t.value!==undefined?t.value:'');}
 else if(kind==='placeholder'){val=t.placeholder!==undefined?t.placeholder:(t.value!==undefined?t.value:'');}
 else if(kind==='label'){val=t.label!==undefined?t.label:(t.value!==undefined?t.value:'');}
 else if(kind==='testid'){val=t.testid!==undefined?t.testid:(t.value!==undefined?t.value:'');}
 else if(kind==='text'){val=t.text!==undefined?t.text:(t.value!==undefined?t.value:'');}
 else if(kind==='name'){val=t.name!==undefined?t.name:(t.value!==undefined?t.value:'');}
 else if(kind==='xpath'){val=t.xpath!==undefined?t.xpath:(t.value!==undefined?t.value:'');}
 else {val=t.css!==undefined?t.css:(t.selector!==undefined?t.selector:(t.value!==undefined?t.value:''));}
 val=val===undefined||val===null?'':String(val);
 var out=[];
 if(kind==='css'){
  if(val.indexOf('>>>')>=0){var parts=val.split('>>>');var cur=[doc];for(var pi=0;pi<parts.length;pi++){var sel=parts[pi].trim();if(!sel)continue;var nxt=[];for(var ci=0;ci<cur.length;ci++){var root=cur[ci];var list=[];try{if(root.querySelectorAll)list=root.querySelectorAll(sel);}catch(e){}for(var li=0;li<list.length;li++)nxt.push(list[li]);try{if(root.shadowRoot){var sl=root.shadowRoot.querySelectorAll(sel);for(var si=0;si<sl.length;si++)nxt.push(sl[si]);}}catch(e){}}cur=nxt;}out=cur;}
  else if(t.pierce||t.shadow){shadowCollect(doc,val,out);}
  else {try{out=Array.prototype.slice.call(doc.querySelectorAll(val));}catch(e){out=[];}}
 } else if(kind==='xpath'){
  try{var r=doc.evaluate(val,doc,null,XPathResult.ORDERED_NODE_SNAPSHOT_TYPE,null);for(var i=0;i<r.snapshotLength;i++){var n=r.snapshotItem(i);if(n&&n.nodeType===1)out.push(n);}}catch(e){}
 } else if(kind==='text'){
  var exact=!!t.exact;var all=doc.querySelectorAll('*');for(var i=0;i<all.length;i++){var el=all[i];var tag=el.tagName;if(tag==='SCRIPT'||tag==='STYLE'||tag==='NOSCRIPT'||tag==='HEAD'||tag==='META'||tag==='LINK')continue;var tx=txt(el);if(!tx)continue;if((exact&&tx===val)||(!exact&&tx.indexOf(val)>=0))out.push(el);}
 } else if(kind==='role'){
  var rname=t.name!==undefined&&t.name!==null?String(t.name):null;var all=doc.querySelectorAll('*');for(var i=0;i<all.length;i++){var el=all[i];var rr=(el.getAttribute&&el.getAttribute('role'))||impRole(el);if(rr!==val)continue;if(rname!==null){var an=(el.getAttribute('aria-label')||el.getAttribute('title')||txt(el)||el.value||el.getAttribute('placeholder')||'').trim();if(an.indexOf(rname)<0)continue;}out.push(el);}
 } else if(kind==='placeholder'){
  var exact=!!t.exact;var all=doc.querySelectorAll('[placeholder]');for(var i=0;i<all.length;i++){var p=all[i].getAttribute('placeholder')||'';if((exact&&p===val)||(!exact&&p.indexOf(val)>=0))out.push(all[i]);}
 } else if(kind==='label'){
  var exact=!!t.exact;var labs=doc.querySelectorAll('label');for(var i=0;i<labs.length;i++){var lt=txt(labs[i]);if(!lt)continue;if(!((exact&&lt===val)||(!exact&&lt.indexOf(val)>=0)))continue;var c=null;if(labs[i].htmlFor){try{c=doc.getElementById(labs[i].htmlFor);}catch(e){}}if(!c)c=labs[i].querySelector('input,select,textarea,button');if(c)out.push(c);}
 } else if(kind==='testid'){
  var all=doc.querySelectorAll('[data-testid],[data-test],[data-qa],[data-cy]');for(var i=0;i<all.length;i++){var el=all[i];if(el.getAttribute('data-testid')===val||el.getAttribute('data-test')===val||el.getAttribute('data-qa')===val||el.getAttribute('data-cy')===val)out.push(el);}
 } else if(kind==='name'){
  try{out=Array.prototype.slice.call(doc.querySelectorAll('[name="'+val.replace(/"/g,'\\"')+'"]'));}catch(e){out=[];}
 }
 return out;
}
function resolveAll(spec){
 var doc=document;var frames=null;var target=spec;
 if(spec&&typeof spec==='object'){
  if(Array.isArray(spec.frames))frames=spec.frames;else if(Array.isArray(spec.frame))frames=spec.frame;
  if(spec.target){target=spec.target;}
  else if(frames){target={};for(var k in spec){if(k!=='frames'&&k!=='frame'&&k!=='target'&&k!=='index')target[k]=spec[k];}}
 }
 if(frames){
  for(var fi=0;fi<frames.length;fi++){
   var fs=frames[fi];var fe=resolveIn(fs,doc)[0];
   if(!fe)return [];
   try{doc=fe.contentDocument||(fe.contentWindow&&fe.contentWindow.document);}catch(e){return [];}
   if(!doc)return [];
  }
 }
 var res=resolveIn(target,doc);
 if(spec&&typeof spec==='object'&&spec.index!==undefined&&spec.index!==null){
  var idx=Number(spec.index);if(idx<0)idx=res.length+idx;res=(idx>=0&&idx<res.length)?[res[idx]]:[];
 }
 return res;
}
function resolve(spec){var a=resolveAll(spec);return a.length?a[0]:null;}
function rectStr(el){try{var r=el.getBoundingClientRect();return r.left+','+r.top+','+r.width+','+r.height;}catch(e){return '';}}
function probe(spec,needV,needE){var el=resolve(spec);if(!el)return '0';if(needV&&!vis(el))return '0';if(needE&&!ena(el))return '0';return '1';}
function getText(spec){var el=resolve(spec);if(!el)return '';var t=(el.value!==undefined&&(el.tagName==='INPUT'||el.tagName==='TEXTAREA'||el.tagName==='SELECT'))?String(el.value):txt(el);return t;}
function getValue(spec){var el=resolve(spec);if(!el)return '';return el.value!==undefined&&el.value!==null?String(el.value):'';}
function getAttr(spec,name){var el=resolve(spec);if(!el)return '';var v=el.getAttribute(name);return v===null||v===undefined?'':String(v);}
function setAttr(spec,name,val){var el=resolve(spec);if(!el)return '0';try{el.setAttribute(name,val);return '1';}catch(e){return '0';}}
function scrollTo(spec,top){var el=resolve(spec);if(!el)return '0';try{el.scrollIntoView({block:top?'start':'center',inline:'center'});return '1';}catch(e){try{el.scrollIntoView();return '1';}catch(x){return '0';}}}
function nativeSet(el,prop,val){var proto=Object.getPrototypeOf(el);while(proto){var d=Object.getOwnPropertyDescriptor(proto,prop);if(d&&d.set){try{d.set.call(el,val);return;}catch(e){}}proto=Object.getPrototypeOf(proto);}el[prop]=val;}
function fire(el,type,data){try{var ev;if(type==='input'&&typeof InputEvent!=='undefined'){ev=new InputEvent('input',{bubbles:true,cancelable:false,inputType:'insertText',data:data===undefined?'':String(data)});}else if(type==='beforeinput'&&typeof InputEvent!=='undefined'){ev=new InputEvent('beforeinput',{bubbles:true,cancelable:true,inputType:'insertText',data:data===undefined?'':String(data)});}else if(type==='change'||type==='blur'||type==='focus'){ev=new Event(type,{bubbles:true});}else{ev=new MouseEvent(type,{bubbles:true,cancelable:true,view:window});}el.dispatchEvent(ev);}catch(e){try{el.dispatchEvent(new Event(type,{bubbles:true}));}catch(x){}}}
function click(spec){var el=resolve(spec);if(!el)return '0';try{el.scrollIntoView({block:'center',inline:'center'});}catch(e){}try{if(el.focus)el.focus();}catch(e){}if(el.click){try{el.click();return '1';}catch(e){}}try{fire(el,'mousedown');fire(el,'mouseup');fire(el,'click');return '1';}catch(e){return '0';}}
function fill(spec,val){var el=resolve(spec);if(!el)return '0';val=val===undefined||val===null?'':String(val);var tag=(el.tagName||'').toUpperCase();if(tag==='SELECT'){return select(spec,val);}if(el.isContentEditable){try{el.focus();}catch(e){}var done=false;try{document.execCommand('selectAll',false,null);}catch(e){}if(val===''){el.textContent='';done=true;}else{try{done=document.execCommand('insertText',false,val);}catch(e){}}if(!done){el.textContent=val;}fire(el,'beforeinput',val);fire(el,'input',val);fire(el,'change',val);try{el.blur();fire(el,'blur');}catch(e){}return '1';}if(tag==='INPUT'&&(el.type==='checkbox'||el.type==='radio')){var want=!(val===''||val==='0'||val==='false'||val==='off'||val==='no');if(el.type==='radio'){if(want){try{el.click();}catch(e){}fire(el,'change');}return '1';}if(el.checked!==want){try{el.click();}catch(e){nativeSet(el,'checked',want);}}fire(el,'change');return '1';}try{el.focus();}catch(e){}fire(el,'beforeinput',val);try{nativeSet(el,'value',val);}catch(e){try{el.value=val;}catch(x){}}fire(el,'input',val);fire(el,'change',val);try{el.blur();fire(el,'blur');}catch(e){}return '1';}
function select(spec,val){var el=resolve(spec);if(!el)return '0';val=val===undefined||val===null?'':String(val);var tag=(el.tagName||'').toUpperCase();if(tag==='SELECT'){var opts=el.options||[];var hit=-1;for(var i=0;i<opts.length;i++){if(String(opts[i].value)===val){hit=i;break;}}if(hit<0){for(var i=0;i<opts.length;i++){var t=(opts[i].textContent||opts[i].text||'').trim();if(t===val||t.indexOf(val)>=0){hit=i;break;}}}if(hit<0)return '0';try{nativeSet(el,'selectedIndex',hit);}catch(e){el.selectedIndex=hit;}fire(el,'input',opts[hit].value);fire(el,'change',opts[hit].value);return '1';}try{el.scrollIntoView({block:'center'});}catch(e){}try{el.click();}catch(e){}var cand=document.querySelectorAll('[role="option"],[role="menuitem"],li,.el-select-dropdown__item,.ant-select-item-option');for(var i=0;i<cand.length;i++){var tx=txt(cand[i]);if(!tx)continue;if(tx===val||tx.indexOf(val)>=0){try{cand[i].click();return '1';}catch(e){}}}return '0';}
function check(spec,want){var el=resolve(spec);if(!el)return '0';if(want===undefined||want===null)want=!el.checked;if(el.type==='radio'){if(want){try{el.click();}catch(e){el.checked=true;}}fire(el,'change');return '1';}if(el.checked!==!!want){try{el.click();}catch(e){nativeSet(el,'checked',!!want);fire(el,'change');}}return '1';}
function trigger(spec,evn){var el=resolve(spec);if(!el)return '0';evn=String(evn||'click');if(evn.indexOf('on')===0)evn=evn.substring(2);evn=evn.toLowerCase();if(evn==='click'){try{el.click();return '1';}catch(e){}}fire(el,evn);return '1';}
function count(spec){return String(resolveAll(spec).length);}
function exists(spec){return resolve(spec)?'1':'0';}
function rect(spec){var el=resolve(spec);return el?rectStr(el):'';}
function info(spec){var el=resolve(spec);if(!el)return JSON.stringify({exists:false,count:resolveAll(spec).length});var r=null;try{var b=el.getBoundingClientRect();r={left:b.left,top:b.top,width:b.width,height:b.height};}catch(e){}return JSON.stringify({exists:true,visible:vis(el),enabled:ena(el),tag:el.tagName,text:txt(el),rect:r,count:resolveAll(spec).length});}
H.probe=probe;H.resolve=resolve;H.resolveAll=resolveAll;H.click=click;H.fill=fill;H.select=select;H.check=check;H.trigger=trigger;H.getText=getText;H.getValue=getValue;H.getAttr=getAttr;H.setAttr=setAttr;H.scrollTo=scrollTo;H.count=count;H.exists=exists;H.rect=rect;H.info=info;
window.__wvff=H;
})())JS";

static FrameObj* lcFrame(LocatorObj* o) {
    if (!o || !o->frameHandle) return nullptr;
    FrameObj* f = getFrame(o->frameHandle);
    if (!f || !f->used || f->destroyed || !f->u || !f->u->used || !f->u->ready) return nullptr;
    if (!f->isMain && !f->frame) return nullptr;
    return f;
}
static LocatorObj* lcFromThis(std::int32_t argc, mdata_inf* args) {
    uintptr_t* obj = thisObj(argc, args);
    return obj ? getLocator((int)obj[0]) : nullptr;
}
static BOOL ffEnsureHelper(FrameObj* f) {
    if (!f) return FALSE;
    char b[32]; b[0] = 0;
    frameExecScriptSync(f, "(window.__wvff?1:0)", 3000, b, sizeof(b));
    if (strEq(b, "1")) return TRUE;
    char* tmp = wvOutBuf(64);
    BOOL ok = frameExecScriptSync(f, kFfHelperScript, 5000, tmp ? tmp : b, tmp ? 64 : (int)sizeof(b));
    if (tmp) GlobalFree(tmp);
    return ok;
}
static BOOL ffEvalHelper(FrameObj* f, const char* specRaw, const char* extraVars, const char* body, int timeoutMs, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!f || !ffEnsureHelper(f)) return FALSE;
    SB sb; sbInit(&sb);
    sbApp(&sb, "(function(){try{var __h=window.__wvff;if(!__h)return 'ERR:no-helper';var __spec=(");
    sbApp(&sb, specRaw ? specRaw : "''");
    sbApp(&sb, ");");
    if (extraVars) sbApp(&sb, extraVars);
    sbApp(&sb, body ? body : "");
    sbApp(&sb, "}catch(e){return 'ERR:'+String(e&&e.message||e);}})()");
    BOOL ok = frameExecScriptSync(f, sb.p ? sb.p : "", timeoutMs > 0 ? timeoutMs : 5000, out, cap);
    sbFree(&sb);
    return ok;
}
static BOOL ffEvalBoolSpec(FrameObj* f, const char* specRaw, const char* extraVars, const char* body, int timeoutMs) {
    char out[128]; out[0] = 0;
    ffEvalHelper(f, specRaw, extraVars, body, timeoutMs, out, sizeof(out));
    return strEq(out, "1");
}
static BOOL ffWaitSpec(FrameObj* f, const char* specRaw, int timeoutMs, BOOL needVisible, BOOL needEnabled, BOOL needStable, char* err, int errCap) {
    if (err && errCap > 0) err[0] = 0;
    if (!f) { if (err && errCap > 0) copyA(err, "无效框架", errCap); return FALSE; }
    if (timeoutMs <= 0) timeoutMs = 1;
    DWORD start = GetTickCount();
    char keyRect[160]; keyRect[0] = 0;
    DWORD stableAt = 0;
    while (TRUE) {
        char vars[96];
        wsprintfA(vars, "var __pr=__h.probe(__spec,%d,%d);if(__pr!=='1')return '0';", needVisible ? 1 : 0, needEnabled ? 1 : 0);
        char out[128]; out[0] = 0;
        ffEvalHelper(f, specRaw, vars, "return __pr;", 3000, out, sizeof(out));
        if (strEq(out, "1")) {
            if (!needStable) return TRUE;
            char r[160]; r[0] = 0;
            ffEvalHelper(f, specRaw, nullptr, "return __h.rect(__spec);", 2000, r, sizeof(r));
            if (r[0]) {
                if (!keyRect[0]) { copyA(keyRect, r, sizeof(keyRect)); stableAt = GetTickCount(); }
                else if (strEq(keyRect, r)) { if ((DWORD)(GetTickCount() - stableAt) >= 50) return TRUE; }
                else { copyA(keyRect, r, sizeof(keyRect)); stableAt = GetTickCount(); }
            }
        }
        DWORD el = (DWORD)(GetTickCount() - start);
        if (el >= (DWORD)timeoutMs) break;
        wvWaitPump(nullptr, 30);
    }
    if (err && errCap > 0) copyA(err, "等待元素超时", errCap);
    return FALSE;
}
static void lcSpecCopy(LocatorObj* o, const char* spec, char* out, int cap) {
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (o && o->spec) copyA(out, o->spec, cap);
    else if (spec) copyA(out, spec, cap);
}
static BOOL lcWaitFrame(LocatorObj* o, BOOL needV, BOOL needE, BOOL needS, int timeoutMs) {
    FrameObj* f = lcFrame(o); if (!f || !o->spec) return FALSE;
    return ffWaitSpec(f, o->spec, timeoutMs > 0 ? timeoutMs : o->timeoutMs, needV, needE, needS, nullptr, 0);
}
static BOOL ffUploadSpec(Unit* u, const char* specRaw, const char* filesText, char* err, int errCap) {
    if (err && errCap > 0) err[0] = 0;
    if (!u || !u->ready || !u->wv || !specRaw) return FALSE;
    FrameObj* mf = getFrame(wvMainFrameHandle(u));
    if (!mf || !ffEnsureHelper(mf)) { if (err && errCap) copyA(err, "主框架未就绪", errCap); return FALSE; }
    SB expr; sbInit(&expr);
    sbApp(&expr, "(function(){try{var __h=window.__wvff;if(!__h)return null;return __h.resolve((");
    sbApp(&expr, specRaw);
    sbApp(&expr, "));}catch(e){return null;}})()");
    SB p; sbInit(&p);
    sbApp(&p, "{\"expression\":"); advJsonQuoted(&p, expr.p ? expr.p : "");
    sbApp(&p, ",\"returnByValue\":false,\"awaitPromise\":true,\"userGesture\":true}");
    sbFree(&expr);
    BOOL ok = FALSE;
    char* res = advCdpCallDyn(u, "Runtime.evaluate", p.p ? p.p : "{}", 4000, &ok);
    sbFree(&p);
    if (ok && res && advStrContains(res, "objectId")) {
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        char oid[256]; oid[0] = 0;
        if (wParseJsonText(res, &root) && root.type == WV_MAP && root.map) {
            WValue* r = wvCdpGet(root.map, "result");
            if (r && r->type == WV_MAP && r->map) {
                WValue* ov = wvCdpGet(r->map, "objectId");
                if (ov && ov->type == WV_TEXT) copyA(oid, ov->text ? ov->text : "", sizeof(oid));
            }
        }
        wvalFree(&root);
        if (oid[0]) {
            SB fp; sbInit(&fp);
            sbApp(&fp, "{\"files\":[");
            const char* t = filesText ? filesText : "";
            while (*t == ' ' || *t == '\t' || *t == '\r' || *t == '\n') t++;
            if (*t == '[') {
                WValue arr; zeroBytes(&arr, (unsigned)sizeof(arr)); arr.type = WV_NULL;
                if (wParseJsonText(t, &arr) && arr.type == WV_LIST) wwriteJsonValue(&fp, &arr);
                wvalFree(&arr);
            } else {
                BOOL first = TRUE;
                const char* q = t;
                while (*q) {
                    const char* st = q;
                    while (*q && *q != '\n' && *q != '\r') q++;
                    int len = (int)(q - st);
                    if (len > 0) {
                        char* tmp = (char*)GlobalAlloc(GPTR, (SIZE_T)(len + 1));
                        if (tmp) { copyBytes(tmp, st, (unsigned)len); tmp[len] = 0; if (!first) sbCh(&fp, ','); first = FALSE; advJsonQuoted(&fp, tmp); GlobalFree(tmp); }
                    }
                    while (*q == '\r' || *q == '\n') q++;
                }
            }
            sbApp(&fp, "],\"objectId\":"); advJsonQuoted(&fp, oid); sbCh(&fp, '}');
            BOOL fok = FALSE; char* fr = advCdpCallDyn(u, "DOM.setFileInputFiles", fp.p ? fp.p : "{}", 5000, &fok);
            if (fr) GlobalFree(fr);
            sbFree(&fp);
            if (fok) { if (res) GlobalFree(res); return TRUE; }
            if (err && errCap) copyA(err, "DOM.setFileInputFiles 失败", errCap);
        }
    }
    if (res) GlobalFree(res);
    if (err && errCap && !err[0]) copyA(err, "未找到文件输入元素", errCap);
    return FALSE;
}

// ---- Locator lifecycle ----
extern "C" void __cdecl webview2_fn_LocatorCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_LocatorDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_LocatorCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    LocatorObj* src = (s && s[0]) ? getLocator((int)s[0]) : nullptr;
    FrameObj* f = src ? lcFrame(src) : nullptr;
    d[0] = f ? (uintptr_t)createLocatorObj(f, src->spec, src->timeoutMs) : 0;
}
extern "C" void __cdecl webview2_fnLcWait(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; }
    int t = argc > 1 ? mArgInt(argc, args, 0) : 0;
    setRetBool(ret, lcWaitFrame(o, TRUE, FALSE, FALSE, t > 0 ? t : o->timeoutMs));
}
extern "C" void __cdecl webview2_fnLcExists(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    const char* spec = (o && o->spec) ? o->spec : "";
    char out[32]; out[0] = 0;
    if (f && ffEvalHelper(f, spec, nullptr, "return __h.exists(__spec);", 3000, out, sizeof(out))) setRetBool(ret, strEq(out, "1"));
    else setRetBool(ret, FALSE);
}
extern "C" void __cdecl webview2_fnLcIsVisible(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    setRetBool(ret, f && ffEvalBoolSpec(f, o->spec, nullptr, "return __h.probe(__spec,1,0);", 3000));
}
extern "C" void __cdecl webview2_fnLcIsEnabled(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    setRetBool(ret, f && ffEvalBoolSpec(f, o->spec, nullptr, "return __h.probe(__spec,0,1);", 3000));
}
extern "C" void __cdecl webview2_fnLcCount(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    char out[32]; out[0] = 0; int n = 0;
    if (f && ffEvalHelper(f, o->spec, nullptr, "return __h.count(__spec);", 3000, out, sizeof(out))) n = (int)ecoParseLongLong(out);
    setRetInt(ret, n);
}
extern "C" void __cdecl webview2_fnLcClick(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    if (!f || !lcWaitFrame(o, TRUE, TRUE, TRUE, o->timeoutMs)) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, ffEvalBoolSpec(f, o->spec, nullptr, "return __h.click(__spec);", 3000));
}
extern "C" void __cdecl webview2_fnLcFill(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    if (!f || !lcWaitFrame(o, TRUE, TRUE, TRUE, o->timeoutMs)) { setRetBool(ret, FALSE); return; }
    SB vals; sbInit(&vals); sbApp(&vals, "var __val="); advJsonQuoted(&vals, mArgText(argc, args, 0)); sbCh(&vals, ';');
    setRetBool(ret, ffEvalBoolSpec(f, o->spec, vals.p ? vals.p : "", "return __h.fill(__spec,__val);", 3000));
    sbFree(&vals);
}
extern "C" void __cdecl webview2_fnLcSelect(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    if (!f || !lcWaitFrame(o, TRUE, TRUE, TRUE, o->timeoutMs)) { setRetBool(ret, FALSE); return; }
    SB vals; sbInit(&vals); sbApp(&vals, "var __val="); advJsonQuoted(&vals, mArgText(argc, args, 0)); sbCh(&vals, ';');
    setRetBool(ret, ffEvalBoolSpec(f, o->spec, vals.p ? vals.p : "", "return __h.select(__spec,__val);", 3000));
    sbFree(&vals);
}
extern "C" void __cdecl webview2_fnLcCheck(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    if (!f || !lcWaitFrame(o, TRUE, TRUE, FALSE, o->timeoutMs)) { setRetBool(ret, FALSE); return; }
    BOOL want = argc > 1 ? mArgBool(argc, args, 0) : TRUE;
    char vals[64]; wsprintfA(vals, "var __want=%s;", want ? "true" : "false");
    setRetBool(ret, ffEvalBoolSpec(f, o->spec, vals, "return __h.check(__spec,__want);", 3000));
}
extern "C" void __cdecl webview2_fnLcUploadFile(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    if (!f || !ffWaitSpec(f, o->spec, o->timeoutMs, FALSE, FALSE, FALSE, nullptr, 0)) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, ffUploadSpec(f->u, o->spec, mArgText(argc, args, 0), nullptr, 0));
}
extern "C" void __cdecl webview2_fnLcTrigger(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    if (!f || !lcWaitFrame(o, TRUE, FALSE, FALSE, o->timeoutMs)) { setRetBool(ret, FALSE); return; }
    SB vals; sbInit(&vals); sbApp(&vals, "var __evn="); advJsonQuoted(&vals, mArgText(argc, args, 0)); sbCh(&vals, ';');
    setRetBool(ret, ffEvalBoolSpec(f, o->spec, vals.p ? vals.p : "", "return __h.trigger(__spec,__evn);", 3000));
    sbFree(&vals);
}
extern "C" void __cdecl webview2_fnLcGetText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    const char* spec = (o && o->spec) ? o->spec : "";
    char* out = wvOutBuf(65536);
    if (f && out) { if (!ffWaitSpec(f, spec, o->timeoutMs, FALSE, FALSE, FALSE, nullptr, 0)) out[0] = 0; else ffEvalHelper(f, spec, nullptr, "return __h.getText(__spec);", 3000, out, 65536); }
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnLcGetValue(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    const char* spec = (o && o->spec) ? o->spec : "";
    char* out = wvOutBuf(65536);
    if (f && out) { if (!ffWaitSpec(f, spec, o->timeoutMs, FALSE, FALSE, FALSE, nullptr, 0)) out[0] = 0; else ffEvalHelper(f, spec, nullptr, "return __h.getValue(__spec);", 3000, out, 65536); }
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnLcGetAttr(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    const char* spec = (o && o->spec) ? o->spec : "";
    char* out = wvOutBuf(65536);
    if (f && out) {
        SB vals; sbInit(&vals); sbApp(&vals, "var __name="); advJsonQuoted(&vals, mArgText(argc, args, 0)); sbCh(&vals, ';');
        ffEvalHelper(f, spec, vals.p ? vals.p : "", "return __h.getAttr(__spec,__name);", 3000, out, 65536);
        sbFree(&vals);
    }
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnLcSetAttr(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    if (!f || !lcWaitFrame(o, FALSE, FALSE, FALSE, o->timeoutMs)) { setRetBool(ret, FALSE); return; }
    SB vals; sbInit(&vals); sbApp(&vals, "var __name="); advJsonQuoted(&vals, mArgText(argc, args, 0)); sbCh(&vals, ';');
    sbApp(&vals, ";var __val="); advJsonQuoted(&vals, mArgText(argc, args, 1)); sbCh(&vals, ';');
    setRetBool(ret, ffEvalBoolSpec(f, o->spec, vals.p ? vals.p : "", "return __h.setAttr(__spec,__name,__val);", 3000));
    sbFree(&vals);
}
extern "C" void __cdecl webview2_fnLcScrollIntoView(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    if (!f || !lcWaitFrame(o, FALSE, FALSE, FALSE, o->timeoutMs)) { setRetBool(ret, FALSE); return; }
    char vals[64]; wsprintfA(vals, "var __top=%s;", (argc > 1 && mArgBool(argc, args, 0)) ? "true" : "false");
    setRetBool(ret, ffEvalBoolSpec(f, o->spec, vals, "return __h.scrollTo(__spec,__top);", 3000));
}
extern "C" void __cdecl webview2_fnLcGetRectJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); FrameObj* f = lcFrame(o);
    const char* spec = (o && o->spec) ? o->spec : "";
    char* out = wvOutBuf(8192); if (out) out[0] = 0;
    if (f && out) ffEvalHelper(f, spec, nullptr, "return __h.info(__spec);", 3000, out, 8192);
    if (!out || !out[0]) { if (out) GlobalFree(out); setRetText(ret, "{\"exists\":false}"); return; }
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnLcSetTimeout(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); if (!o) { setRetBool(ret, FALSE); return; }
    int t = mArgInt(argc, args, 0); if (t < 0) t = 0; o->timeoutMs = t; setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnLcGetSpec(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    LocatorObj* o = lcFromThis(argc, args); setRetText(ret, (o && o->spec) ? o->spec : "");
}

// ---- FormFill locator / declarative fill ----
static void ffNormalizeSpec(const char* text, SB* out) {
    if (!text) { advJsonQuoted(out, ""); return; }
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n') text++;
    if (*text == '{' || *text == '[' || *text == '"') {
        sbApp(out, text);
    } else {
        advJsonQuoted(out, text);
    }
}
extern "C" void __cdecl webview2_fnFfLocate(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetClassVal(ret, 0); return; }
    SB spec; sbInit(&spec); ffNormalizeSpec(mArgText(argc, args, 0), &spec);
    int h = createLocatorObj(f, spec.p ? spec.p : "\"\"", 5000);
    sbFree(&spec);
    setRetClassVal(ret, (uintptr_t)h);
}
static BOOL ffBuildFieldSpec(WMap* fm, SB* out) {
    if (!fm || !out) return FALSE;
    WValue* lv = wvCdpGet(fm, "locator");
    if (lv) {
        if (lv->type == WV_TEXT) { advJsonQuoted(out, lv->text ? lv->text : ""); return TRUE; }
        if (lv->type == WV_MAP || lv->type == WV_LIST) { wwriteJsonValue(out, lv); return TRUE; }
    }
    WValue* sel = wvCdpGet(fm, "selector"); if (sel && sel->type == WV_TEXT) { advJsonQuoted(out, sel->text ? sel->text : ""); return TRUE; }
    WValue* css = wvCdpGet(fm, "css"); if (css && css->type == WV_TEXT) { advJsonQuoted(out, css->text ? css->text : ""); return TRUE; }
    sbCh(out, '{'); BOOL first = TRUE;
    const char* strKeys[] = { "role", "xpath", "text", "placeholder", "label", "testid", "name" };
    const char* kindFor[] = { "role", "xpath", "text", "placeholder", "label", "testid", "name" };
    for (int i = 0; i < 7; i++) {
        WValue* v = wvCdpGet(fm, strKeys[i]);
        if (!v || v->type != WV_TEXT) continue;
        if (!first) sbCh(out, ','); first = FALSE;
        sbApp(out, "\"kind\":\""); sbApp(out, kindFor[i]); sbApp(out, "\",\"");
        sbApp(out, strKeys[i]); sbApp(out, "\":"); advJsonQuoted(out, v->text ? v->text : "");
        if (strEq(strKeys[i], "role")) {
            WValue* nm = wvCdpGet(fm, "name");
            if (nm && nm->type == WV_TEXT) { sbApp(out, ",\"name\":"); advJsonQuoted(out, nm->text ? nm->text : ""); }
        }
        break;
    }
    WValue* idx = wvCdpGet(fm, "index");
    if (idx) {
        if (!first) sbCh(out, ','); first = FALSE;
        sbApp(out, "\"index\":"); if (idx->type == WV_INT) sbInt(out, idx->i); else if (idx->type == WV_DOUBLE) sbInt(out, (int)idx->dbl); else sbApp(out, "0");
    }
    WValue* fr = wvCdpGet(fm, "frames"); if (!fr) fr = wvCdpGet(fm, "frame");
    if (fr && (fr->type == WV_LIST || fr->type == WV_TEXT)) {
        if (!first) sbCh(out, ','); first = FALSE;
        sbApp(out, "\"frames\":"); wwriteJsonValue(out, fr);
    }
    WValue* ex = wvCdpGet(fm, "exact");
    if (ex && ex->type == WV_BOOL && ex->b) { if (!first) sbCh(out, ','); first = FALSE; sbApp(out, "\"exact\":true"); }
    WValue* pi = wvCdpGet(fm, "pierce"); if (!pi) pi = wvCdpGet(fm, "shadow");
    if (pi && pi->type == WV_BOOL && pi->b) { if (!first) sbCh(out, ','); first = FALSE; sbApp(out, "\"pierce\":true"); }
    sbCh(out, '}');
    return !first;
}
static BOOL ffFillJSONInternal(FrameObj* f, const char* fieldsJson, int defTimeout, char* out, int cap) {
    if (!out || cap <= 0) return FALSE;
    out[0] = 0;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (!wParseJsonText(fieldsJson, &root)) { wvalFree(&root); copyA(out, "[]", cap); return FALSE; }
    WValue* listVal = &root;
    if (root.type == WV_MAP && root.map) { WValue* fv = wvCdpGet(root.map, "fields"); if (fv) listVal = fv; }
    else if (root.type == WV_MAP) {
        // single field object: wrap via temporary WList not needed; handle below through manual array
    }
    SB res; sbInit(&res); sbCh(&res, '[');
    int count = 0;
    int listCount = (listVal->type == WV_LIST && listVal->list) ? listVal->list->count : (listVal->type == WV_MAP ? 1 : 0);
    BOOL allOk = TRUE;
    for (int i = 0; i < listCount; i++) {
        WValue* fv = (listVal->type == WV_LIST && listVal->list) ? &listVal->list->items[i] : listVal;
        if (fv->type != WV_MAP || !fv->map) {
            if (count++) sbCh(&res, ',');
            sbApp(&res, "{\"index\":"); sbInt(&res, i); sbApp(&res, ",\"ok\":false,\"error\":\"字段格式错误\"}"); allOk = FALSE; continue;
        }
        WMap* fm = fv->map;
        SB spec; sbInit(&spec); ffBuildFieldSpec(fm, &spec);
        const char* specRaw = spec.p && spec.p[0] ? spec.p : "\"\"";
        char type[32]; copyA(type, "text", sizeof(type));
        WValue* tv = wvCdpGet(fm, "type");
        if (tv && tv->type == WV_TEXT && tv->text && tv->text[0]) copyA(type, tv->text, sizeof(type));
        char* valBuf = (char*)GlobalAlloc(GPTR, 8192);
        if (!valBuf) { sbFree(&spec); continue; }
        valBuf[0] = 0;
        WValue* vv = wvCdpGet(fm, "value");
        if (!vv) vv = wvCdpGet(fm, "text");
        if (vv && vv->type == WV_TEXT) copyA(valBuf, vv->text ? vv->text : "", 8192);
        else if (vv && vv->type == WV_INT) wsprintfA(valBuf, "%d", vv->i);
        else if (vv && vv->type == WV_BOOL) copyA(valBuf, vv->b ? "true" : "false", 8192);
        else if (vv && vv->type == WV_DOUBLE) { SB tb; sbInit(&tb); wwriteJsonDouble(&tb, vv->dbl); copyA(valBuf, tb.p ? tb.p : "", 8192); sbFree(&tb); }
        else if (vv && (vv->type == WV_MAP || vv->type == WV_LIST)) wvalToJsonText(vv, valBuf, 8192);
        WValue* cv = wvCdpGet(fm, "checked");
        if (!valBuf[0] && cv && cv->type == WV_BOOL) copyA(valBuf, cv->b ? "true" : "false", 8192);
        int timeout = defTimeout > 0 ? defTimeout : 5000;
        WValue* wtv = wvCdpGet(fm, "timeoutMs"); if (!wtv) wtv = wvCdpGet(fm, "waitMs");
        if (wtv) { if (wtv->type == WV_INT && wtv->i > 0) timeout = wtv->i; else if (wtv->type == WV_DOUBLE && wtv->dbl > 0) timeout = (int)wtv->dbl; }
        char err[256]; err[0] = 0;
        BOOL ok = FALSE;
        BOOL isClick = strEqI(type, "click"); BOOL isFile = strEqI(type, "file"); BOOL isSelect = strEqI(type, "select");
        BOOL isCheck = strEqI(type, "checkbox") || strEqI(type, "check") || strEqI(type, "radio");
        BOOL isTrigger = strEqI(type, "trigger") || strEqI(type, "event");
        BOOL isWait = strEqI(type, "wait") || strEqI(type, "exists") || strEqI(type, "none");
        BOOL needV = !(isWait || isFile); BOOL needE = !(isWait || isFile);
        if (!ffWaitSpec(f, specRaw, timeout, needV, needE, isClick || (!isFile && !isWait && !isSelect && !isCheck && !isTrigger), err, sizeof(err))) {
            ok = FALSE;
        } else if (isWait) {
            ok = TRUE;
        } else if (isClick) {
            ok = ffEvalBoolSpec(f, specRaw, nullptr, "return __h.click(__spec);", 3000);
            if (!ok) copyA(err, "点击失败", sizeof(err));
        } else if (isFile) {
            ok = ffUploadSpec(f->u, specRaw, valBuf, err, sizeof(err));
        } else if (isSelect) {
            SB vars; sbInit(&vars); sbApp(&vars, "var __val="); advJsonQuoted(&vars, valBuf); sbCh(&vars, ';');
            ok = ffEvalBoolSpec(f, specRaw, vars.p ? vars.p : "", "return __h.select(__spec,__val);", 3000);
            sbFree(&vars); if (!ok) copyA(err, "选择失败", sizeof(err));
        } else if (isCheck) {
            BOOL want = !(strEqI(valBuf, "false") || strEqI(valBuf, "0") || strEqI(valBuf, "off") || strEqI(valBuf, "no"));
            char vars[64]; wsprintfA(vars, "var __want=%s;", want ? "true" : "false");
            ok = ffEvalBoolSpec(f, specRaw, vars, "return __h.check(__spec,__want);", 3000);
            if (!ok) copyA(err, "勾选失败", sizeof(err));
        } else if (isTrigger) {
            SB vars; sbInit(&vars); sbApp(&vars, "var __evn="); advJsonQuoted(&vars, valBuf[0] ? valBuf : "click"); sbCh(&vars, ';');
            ok = ffEvalBoolSpec(f, specRaw, vars.p ? vars.p : "", "return __h.trigger(__spec,__evn);", 3000);
            sbFree(&vars); if (!ok) copyA(err, "触发事件失败", sizeof(err));
        } else {
            SB vars; sbInit(&vars); sbApp(&vars, "var __val="); advJsonQuoted(&vars, valBuf); sbCh(&vars, ';');
            ok = ffEvalBoolSpec(f, specRaw, vars.p ? vars.p : "", "return __h.fill(__spec,__val);", 3000);
            sbFree(&vars); if (!ok) copyA(err, "填充失败", sizeof(err));
        }
        if (!ok) allOk = FALSE;
        if (count++) sbCh(&res, ',');
        sbApp(&res, "{\"index\":"); sbInt(&res, i);
        sbApp(&res, ",\"ok\":"); sbApp(&res, ok ? "true" : "false");
        sbApp(&res, ",\"type\":"); advJsonQuoted(&res, type);
        if (!ok) { sbApp(&res, ",\"error\":"); advJsonQuoted(&res, err[0] ? err : "字段填写失败"); }
        sbCh(&res, '}');
        if (valBuf) GlobalFree(valBuf);
        sbFree(&spec);
    }
    sbCh(&res, ']');
    BOOL fits = res.len < cap;
    if (fits) copyA(out, res.p ? res.p : "[]", cap);
    sbFree(&res); wvalFree(&root);
    return allOk && fits;
}
extern "C" void __cdecl webview2_fnFfFillJSON(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    char* out = wvOutBuf(262144);
    if (out && f) ffFillJSONInternal(f, mArgText(argc, args, 0), argc > 2 ? mArgInt(argc, args, 1) : 5000, out, 262144);
    if (out && !out[0]) copyA(out, "[]", 262144);
    wvRetOwnedText(ret, out);
}

// ---- Manual takeover ----
extern "C" void __cdecl webview2_fnBrIsManualPaused(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); setRetBool(ret, u ? u->manualPaused : FALSE);
}
extern "C" void __cdecl webview2_fnBrManualResume(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    u->manualPaused = FALSE; setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnBrManualPause(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    const char* reason = mArgText(argc, args, 0); if (!reason || !reason[0]) reason = "人工接管";
    int timeout = argc > 2 ? mArgInt(argc, args, 1) : 300000;
    if (timeout <= 0) timeout = 300000;
    copyA(u->manualReason, reason, sizeof(u->manualReason));
    u->manualPaused = TRUE;
    fireBrowserText(u, EV_MANUAL_PAUSE, reason);
    DWORD start = GetTickCount();
    while (u->used && u->manualPaused) {
        DWORD el = (DWORD)(GetTickCount() - start);
        if (el >= (DWORD)timeout) break;
        wvWaitPump(nullptr, 40);
    }
    BOOL resumed = !u->manualPaused;
    u->manualPaused = FALSE;
    setRetBool(ret, resumed);
}

// ---- Batch form fill runner ----
struct BatchRowCursor { const char* p; char (*headers)[128]; BOOL firstRow; BOOL firstRowDone; BOOL outStarted; };
static void ecoCsvEscapeAppend(SB* sb, const char* s) { sbCh(sb, '"'); sbJsonEsc(sb, s ? s : ""); sbCh(sb, '"'); }
static BOOL ecoCsvToJson(const char* text, char** outJson) {
    if (outJson) *outJson = nullptr;
    if (!text) return FALSE;
    const char* p = text;
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
    char (*headers)[128] = (char(*)[128])GlobalAlloc(GPTR, (SIZE_T)(64 * 128));
    if (!headers) return FALSE;
    SB out; sbInit(&out); sbCh(&out, '[');
    BOOL firstRow = TRUE;
    BOOL firstOutRow = TRUE;
    while (*p) {
        while (*p == '\r' || *p == '\n') p++;
        if (!*p) break;
        int col = 0;
        BOOL firstField = TRUE;
        if (!firstRow) { sbCh(&out, '{'); }
        while (TRUE) {
            char cell[2048]; int ci = 0; cell[0] = 0;
            if (*p == '"') {
                p++;
                while (*p) {
                    if (*p == '"' && p[1] == '"') { if (ci < 2047) cell[ci++] = '"'; p += 2; }
                    else if (*p == '"') { p++; break; }
                    else { if (ci < 2047) cell[ci++] = *p; p++; }
                }
            } else {
                while (*p && *p != ',' && *p != '\r' && *p != '\n') { if (ci < 2047) cell[ci++] = *p; p++; }
            }
            cell[ci] = 0;
            if (firstRow) {
                if (col < 64) copyA(headers[col], cell[0] ? cell : "col", 128);
            } else {
                if (!firstField) sbCh(&out, ','); firstField = FALSE;
                char key[128];
                if (col < 64 && headers[col][0]) copyA(key, headers[col], sizeof(key)); else wsprintfA(key, "col%d", col + 1);
                ecoCsvEscapeAppend(&out, key); sbCh(&out, ':'); ecoCsvEscapeAppend(&out, cell);
            }
            col++;
            if (*p == ',') { p++; continue; }
            if (*p == '\r') p++; if (*p == '\n') p++;
            break;
        }
        if (!firstRow) {
            sbCh(&out, '}');
            if (!firstOutRow) { /* comma already appended before object? */ }
            firstOutRow = FALSE;
        }
        // add comma before next row object when next loop sees data; do it after row detection
        if (!firstRow) {
            const char* q = p; while (*q == '\r' || *q == '\n') q++;
            if (*q) sbCh(&out, ',');
        }
        firstRow = FALSE;
    }
    sbCh(&out, ']');
    GlobalFree(headers);
    if (outJson) *outJson = out.p ? dupCStrGlobal(out.p) : nullptr;
    sbFree(&out);
    return (outJson && *outJson) ? TRUE : FALSE;
}
static void ecoJsonGetTextFromRow(WMap* row, const char* key, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!row || !key) return;
    WValue* v = wvCdpGet(row, key);
    if (!v) return;
    if (v->type == WV_TEXT) copyA(out, v->text ? v->text : "", cap);
    else if (v->type == WV_INT) wsprintfA(out, "%d", v->i);
    else if (v->type == WV_DOUBLE) { SB tb; sbInit(&tb); wwriteJsonDouble(&tb, v->dbl); copyA(out, tb.p ? tb.p : "", cap); sbFree(&tb); }
    else if (v->type == WV_BOOL) copyA(out, v->b ? "true" : "false", cap);
}
static void ecoSubstUrlTemplate(const char* tpl, WMap* row, char* out, int cap) {
    if (!out || cap <= 0) return;
    out[0] = 0; if (!tpl) return;
    int oi = 0;
    for (int i = 0; tpl[i] && oi < cap - 1; ) {
        if (tpl[i] == '{') {
            int j = i + 1; while (tpl[j] && tpl[j] != '}' && j - i < 64) j++;
            if (tpl[j] == '}') {
                char key[64]; int kl = j - i - 1; BOOL bad = FALSE;
                if (kl <= 0 || kl > 63) bad = TRUE;
                for (int k = 0; k < kl && !bad; k++) {
                    char c = tpl[i + 1 + k];
                    if (c == '"' || c == '\'' || c == ':' || c == '{' || c == '}' || c == ' ' || c == '\n' || c == '\r') bad = TRUE;
                    key[k] = c;
                }
                key[kl] = 0;
                if (!bad && row && wvCdpGet(row, key)) {
                    char val[512]; ecoJsonGetTextFromRow(row, key, val, sizeof(val));
                    for (int k = 0; val[k] && oi < cap - 1; k++) out[oi++] = val[k];
                    i = j + 1; continue;
                }
            }
        }
        out[oi++] = tpl[i++];
    }
    out[oi] = 0;
}
static BOOL ecoWaitPageReady(Unit* u, int timeoutMs, const char* waitSelector) {
    DWORD start = GetTickCount();
    wvWaitPump(nullptr, 120);
    while (u && u->used) {
        if (u->ready) {
            FrameObj* f = getFrame(wvMainFrameHandle(u));
            if (f) {
                char b[64]; b[0] = 0;
                frameExecScriptSync(f, "(document.readyState||'')", 2000, b, sizeof(b));
                BOOL ready = strEq(b, "complete") && !u->loading;
                if (ready && waitSelector && waitSelector[0]) {
                    SB spec; sbInit(&spec); ffNormalizeSpec(waitSelector, &spec);
                    ready = ffWaitSpec(f, spec.p ? spec.p : "\"\"", 500, TRUE, FALSE, FALSE, nullptr, 0);
                    sbFree(&spec);
                }
                if (ready) return TRUE;
            }
        }
        DWORD el = (DWORD)(GetTickCount() - start);
        if (el >= (DWORD)timeoutMs) break;
        wvWaitPump(nullptr, 50);
    }
    return FALSE;
}
static BOOL ecoSaveBatchResult(const char* path, SB* results, int total, int okCount, int failCount, int skipCount) {
    if (!path || !path[0] || !results) return TRUE;
    SB full; sbInit(&full);
    sbApp(&full, "{\"total\":"); sbInt(&full, total);
    sbApp(&full, ",\"ok\":"); sbInt(&full, okCount);
    sbApp(&full, ",\"failed\":"); sbInt(&full, failCount);
    sbApp(&full, ",\"skipped\":"); sbInt(&full, skipCount);
    sbApp(&full, ",\"results\":["); sbApp(&full, results->p ? results->p : ""); sbApp(&full, "]}");
    BOOL ok = ecoWriteFileAll(path, full.p ? full.p : "{}", full.len);
    sbFree(&full);
    return ok;
}
extern "C" void __cdecl webview2_fnBrBatchFormFill(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = unitFromThis(argc, args);
    if (!u || !u->ready) { setRetText(ret, "{\"total\":0,\"ok\":0,\"failed\":0,\"results\":[]}"); return; }
    const char* src = mArgText(argc, args, 0);
    const char* fieldsJson = mArgText(argc, args, 1);
    const char* optionsJson = mArgText(argc, args, 2);
    char* fileData = nullptr;
    const char* rowsText = src;
    while (*rowsText == ' ' || *rowsText == '\t' || *rowsText == '\r' || *rowsText == '\n') rowsText++;
    if (*rowsText != '[' && *rowsText != '{') {
        int flen = 0; fileData = advReadFileAll(src, &flen);
        if (!fileData) { setRetText(ret, "{\"total\":0,\"ok\":0,\"failed\":0,\"error\":\"cannot read data file\"}"); return; }
        rowsText = fileData;
        while (*rowsText == ' ' || *rowsText == '\t' || *rowsText == '\r' || *rowsText == '\n') rowsText++;
        if (*rowsText != '[' && *rowsText != '{') {
            char* csvJson = nullptr;
            if (!ecoCsvToJson(fileData, &csvJson)) { GlobalFree(fileData); setRetText(ret, "{\"total\":0,\"ok\":0,\"failed\":0,\"error\":\"invalid csv\"}"); return; }
            rowsText = csvJson;
            // keep csvJson pointer in fileData variable scope via separate free at end
            GlobalFree(fileData); fileData = csvJson;
        }
    }
    WValue rowsRoot; zeroBytes(&rowsRoot, (unsigned)sizeof(rowsRoot)); rowsRoot.type = WV_NULL;
    WValue* rowList = nullptr;
    if (wParseJsonText(rowsText, &rowsRoot)) {
        if (rowsRoot.type == WV_LIST) rowList = &rowsRoot;
        else if (rowsRoot.type == WV_MAP && rowsRoot.map) {
            WValue* rv = wvCdpGet(rowsRoot.map, "rows"); if (rv && rv->type == WV_LIST) rowList = rv;
        }
    }
    // single object wrapped as one row: build synthetic list via temporary JSON not needed; if map and no rows use one-item handling by constructing list JSON? simple treat as zero unless list; support object rows {rows:[...]}.
    WValue opts; zeroBytes(&opts, (unsigned)sizeof(opts)); opts.type = WV_NULL;
    WMap* om = nullptr;
    if (wParseJsonText(optionsJson && optionsJson[0] ? optionsJson : "{}", &opts) && opts.type == WV_MAP) om = opts.map;
    char* optBuf = (char*)GlobalAlloc(GPTR, 8192);
    if (!optBuf) { if (fileData) GlobalFree(fileData); setRetText(ret, "{}"); return; }
    char* urlTpl = optBuf;
    char* submitSel = optBuf + 2048;
    char* waitSel = optBuf + 2560;
    char* resultPath = optBuf + 3072;
    char* snapshotDir = optBuf + 4096;
    char* checkScript = optBuf + 6656;
    ecoMapText(om, "url", urlTpl, 2048);
    BOOL doNav = om ? ecoMapBool(om, "navigate", urlTpl[0] ? TRUE : FALSE) : FALSE;
    ecoMapText(om, "submitSelector", submitSel, 512);
    ecoMapText(om, "waitSelector", waitSel, 512);
    int waitMs = om ? ecoMapInt(om, "waitMs", 600) : 600;
    int retry = om ? ecoMapInt(om, "retry", 1) : 1; if (retry < 0) retry = 0; if (retry > 10) retry = 10;
    int pageTimeout = om ? ecoMapInt(om, "pageTimeoutMs", 15000) : 15000;
    int fieldTimeout = om ? ecoMapInt(om, "timeoutMs", 5000) : 5000;
    BOOL resume = om ? ecoMapBool(om, "resume", FALSE) : FALSE;
    BOOL manualOnFail = om ? ecoMapBool(om, "manualOnFail", FALSE) : FALSE;
    int startIndex = om ? ecoMapInt(om, "startIndex", 0) : 0;
    ecoMapText(om, "resultPath", resultPath, 1024);
    ecoMapText(om, "snapshotDir", snapshotDir, 512);
    ecoMapText(om, "checkScript", checkScript, 1024);
    int totalRows = (rowList && rowList->list) ? rowList->list->count : 0;
    BOOL* skip = (BOOL*)GlobalAlloc(GPTR, (SIZE_T)(totalRows > 0 ? totalRows : 1));
    int prevResultsCount = 0;
    if (resume && skip && resultPath[0]) {
        int rlen = 0; char* prev = advReadFileAll(resultPath, &rlen);
        if (prev) {
            WValue pr; zeroBytes(&pr, (unsigned)sizeof(pr)); pr.type = WV_NULL;
            if (wParseJsonText(prev, &pr) && pr.type == WV_MAP && pr.map) {
                WValue* arr = wvCdpGet(pr.map, "results");
                if (arr && arr->type == WV_LIST && arr->list) {
                    for (int i = 0; i < arr->list->count; i++) {
                        WValue* it = &arr->list->items[i];
                        if (it->type != WV_MAP || !it->map) continue;
                        int idx = ecoMapInt(it->map, "index", -1);
                        BOOL ok = ecoMapBool(it->map, "ok", FALSE);
                        if (ok && idx >= 0 && idx < totalRows) skip[idx] = TRUE;
                    }
                }
            }
            wvalFree(&pr); GlobalFree(prev);
        }
    }
    SB results; sbInit(&results);
    int doneCount = 0, okCount = 0, failCount = 0, skipCount = 0;
    for (int ri = 0; ri < totalRows; ri++) {
        if (skip && skip[ri]) { skipCount++; continue; }
        if (ri < startIndex) { skipCount++; continue; }
        WValue* rv = &rowList->list->items[ri];
        if (rv->type != WV_MAP || !rv->map) { failCount++; continue; }
        char* url = wvOutBuf(4096); if (url) url[0] = 0;
        if (doNav && urlTpl[0] && url) ecoSubstUrlTemplate(urlTpl, rv->map, url, 4096);
        char* rowFields = wvOutBuf(65536);
        if (rowFields) ecoSubstUrlTemplate(fieldsJson ? fieldsJson : "[]", rv->map, rowFields, 65536);
        char* rowCheck = wvOutBuf(1024);
        if (rowCheck) ecoSubstUrlTemplate(checkScript, rv->map, rowCheck, 1024);
        BOOL rowOk = FALSE; char* rowErr = optBuf + 4608; rowErr[0] = 0; char* fieldsOut = wvOutBuf(65536); if (fieldsOut) fieldsOut[0] = 0;
        int attempts = 0; int maxAttempts = retry + 1;
        char* snapPath = optBuf + 5632; snapPath[0] = 0;
        for (attempts = 1; attempts <= maxAttempts; attempts++) {
            rowErr[0] = 0;
            if (doNav && url && url[0]) {
                if (!wvNavigate(u, url)) { copyA(rowErr, "导航失败", sizeof(rowErr)); }
                else if (!ecoWaitPageReady(u, pageTimeout, waitSel)) { copyA(rowErr, "页面等待超时", sizeof(rowErr)); }
            }
            if (!rowErr[0]) {
                FrameObj* f = getFrame(wvMainFrameHandle(u));
                if (!f) copyA(rowErr, "主框架不可用", sizeof(rowErr));
                else {
                    BOOL fok = (fieldsOut && rowFields) ? ffFillJSONInternal(f, rowFields, fieldTimeout, fieldsOut, 65536) : FALSE;
                    if (!fok) copyA(rowErr, "字段填写失败", sizeof(rowErr));
                    else if (submitSel[0]) {
                        SB spec; sbInit(&spec); ffNormalizeSpec(submitSel, &spec);
                        if (!ffWaitSpec(f, spec.p ? spec.p : "\"\"", 5000, TRUE, TRUE, FALSE, nullptr, 0) || !ffEvalBoolSpec(f, spec.p ? spec.p : "\"\"", nullptr, "return __h.click(__spec);", 3000)) {
                            copyA(rowErr, "提交失败", sizeof(rowErr));
                        }
                        sbFree(&spec);
                        if (!rowErr[0]) {
                            if (waitMs > 0) { DWORD st = GetTickCount(); while ((DWORD)(GetTickCount() - st) < (DWORD)waitMs) wvWaitPump(nullptr, 40); }
                            if (u->loading) ecoWaitPageReady(u, pageTimeout, nullptr);
                        }
                    }
                    if (!rowErr[0] && rowCheck && rowCheck[0]) {
                        char cb[128]; cb[0] = 0;
                        frameExecScriptSync(f, rowCheck, 4000, cb, sizeof(cb));
                        if (!(strEq(cb, "1") || strEq(cb, "true") || (cb[0] && !strEq(cb, "false") && !strEq(cb, "0") && !strEq(cb, "null")))) copyA(rowErr, "校验失败", sizeof(rowErr));
                    }
                }
            }
            if (!rowErr[0]) { rowOk = TRUE; break; }
            if (attempts < maxAttempts) {
                if (waitMs > 0) { DWORD st = GetTickCount(); while ((DWORD)(GetTickCount() - st) < (DWORD)waitMs) wvWaitPump(nullptr, 40); }
                if (!doNav || !url || !url[0]) {
                    FrameObj* f = getFrame(wvMainFrameHandle(u));
                    if (f) ffWaitSpec(f, "\"body\"", 1500, FALSE, FALSE, FALSE, nullptr, 0);
                }
            }
        }
        if (!rowOk && snapshotDir[0]) {
            wsprintfA(snapPath, "%s\\batch_fail_%d.png", snapshotDir, ri);
            if (advScreenshot(u, "png", 100, 0, 0, 0, 0, 100, TRUE, TRUE, snapPath)) { /* saved */ }
            else snapPath[0] = 0;
        }
        if (!rowOk && manualOnFail) {
            u->manualPaused = TRUE; fireBrowserText(u, EV_MANUAL_PAUSE, rowErr);
            DWORD st = GetTickCount();
            while (u->used && u->manualPaused && (DWORD)(GetTickCount() - st) < 300000u) wvWaitPump(nullptr, 40);
            u->manualPaused = FALSE;
        }
        if (rowOk) okCount++; else failCount++;
        if (doneCount++) sbCh(&results, ',');
        sbApp(&results, "{\"index\":"); sbInt(&results, ri);
        sbApp(&results, ",\"ok\":"); sbApp(&results, rowOk ? "true" : "false");
        sbApp(&results, ",\"attempts\":"); sbInt(&results, attempts);
        if (rowOk && fieldsOut && fieldsOut[0]) { sbApp(&results, ",\"fields\":"); sbApp(&results, fieldsOut); }
        if (!rowOk) { sbApp(&results, ",\"error\":"); advJsonQuoted(&results, rowErr); }
        if (snapPath[0]) { sbApp(&results, ",\"snapshot\":"); advJsonQuoted(&results, snapPath); }
        sbCh(&results, '}');
        if (url) { GlobalFree(url); url = nullptr; }
        if (rowFields) { GlobalFree(rowFields); rowFields = nullptr; }
        if (rowCheck) { GlobalFree(rowCheck); rowCheck = nullptr; }
        if (fieldsOut) { GlobalFree(fieldsOut); fieldsOut = nullptr; }
        if (resultPath[0]) ecoSaveBatchResult(resultPath, &results, totalRows, okCount, failCount, skipCount);
    }
    SB finalSb; sbInit(&finalSb);
    sbApp(&finalSb, "{\"total\":"); sbInt(&finalSb, totalRows);
    sbApp(&finalSb, ",\"ok\":"); sbInt(&finalSb, okCount);
    sbApp(&finalSb, ",\"failed\":"); sbInt(&finalSb, failCount);
    sbApp(&finalSb, ",\"skipped\":"); sbInt(&finalSb, skipCount);
    sbApp(&finalSb, ",\"results\":["); sbApp(&finalSb, results.p ? results.p : ""); sbApp(&finalSb, "]}");
    if (resultPath[0]) ecoSaveBatchResult(resultPath, &results, totalRows, okCount, failCount, skipCount);
    setRetText(ret, finalSb.p ? finalSb.p : "{}");
    sbFree(&finalSb); sbFree(&results);
    if (skip) GlobalFree(skip);
    wvalFree(&opts); wvalFree(&rowsRoot);
    if (optBuf) GlobalFree(optBuf);
    if (fileData) GlobalFree(fileData);
}
