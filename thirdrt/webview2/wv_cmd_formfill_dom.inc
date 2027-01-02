// auto-split from wv_commands.inc v4.10
// ---------------------------------------------------------------------------
// FormFill class
// ---------------------------------------------------------------------------
static FormFillObj* ffFromThis(std::int32_t argc, mdata_inf* args) {
    uintptr_t* obj = thisObj(argc, args);
    return obj ? getFormFill((int)obj[0]) : nullptr;
}
static FrameObj* ffFrame(FormFillObj* o) {
    if (!o || !o->valid || !o->frameHandle) return nullptr;
    FrameObj* f = getFrame(o->frameHandle);
    if (!f || !f->used || f->destroyed || !f->u || !f->u->used) return nullptr;
    if (!f->u->ready) return nullptr;
    if (!f->isMain && !f->frame) return nullptr;
    return f;
}
static void ffSelStart(SB* sb, const char* sel, int idx) {
    sbApp(sb, "(function(){try{var __els=document.querySelectorAll(");
    autoJsQuote(sb, sel ? sel : "");
    sbApp(sb, ");var e=__els[");
    sbInt(sb, idx < 0 ? 0 : idx);
    sbApp(sb, "];");
}
static void ffSelTail(SB* sb, const char* ret) {
    sbApp(sb, "}catch(__err){return '");
    sbApp(sb, ret ? ret : "");
    sbApp(sb, "';}})()");
}
static BOOL ffEvalBoolScript(FrameObj* f, const char* script) {
    if (!f || !script) return FALSE;
    char b[64]; b[0] = 0;
    frameExecScriptSync(f, script, 5000, b, sizeof(b));
    return strEq(b, "1") || strEq(b, "true");
}
static BOOL ffGetStr(FrameObj* f, const char* sel, int idx, const char* expr, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!f) return FALSE;
    SB sb; sbInit(&sb);
    ffSelStart(&sb, sel, idx);
    sbApp(&sb, "return e?("); sbApp(&sb, expr); sbApp(&sb, "||''):'';");
    ffSelTail(&sb, "");
    BOOL ok = frameExecScriptSync(f, sb.p ? sb.p : "", 5000, out, cap);
    sbFree(&sb);
    return ok;
}
static void ffGetUrlText(FrameObj* f, char* out, int cap) {
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!f) return;
    if (f->isMain && f->u) {
        Unit* u = f->u;
        if (u->ready && u->wv) {
            LPWSTR src = nullptr;
            if (SUCCEEDED(u->wv->get_Source(&src)) && src) { char* s = wideDup(src); if (s) { copyA(u->curUrl, s, 1024); GlobalFree(s); } CoTaskMemFree(src); }
        }
        copyA(out, u->curUrl, cap);
        return;
    }
    if (!f->url[0]) {
        char b[1024]; b[0] = 0;
        frameExecScriptSync(f, "location.href", 5000, b, sizeof(b));
        copyA(f->url, b, 1024);
    }
    copyA(out, f->url, cap);
}
extern "C" void __cdecl webview2_fn_FormFillCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_FormFillDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_FormFillCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (!s || !s[0]) { d[0] = 0; return; }
    FormFillObj* src = getFormFill((int)s[0]);
    if (!src || !src->valid || !src->frameHandle) { d[0] = 0; return; }
    FrameObj* f = getFrame(src->frameHandle);
    d[0] = (f && f->used) ? (uintptr_t)createFormFillObj(f) : 0;
}
extern "C" void __cdecl webview2_fnFfIsEmpty(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args);
    setRetBool(ret, (!o || !o->valid || !o->frameHandle) ? TRUE : FALSE);
}
extern "C" void __cdecl webview2_fnFfIsValid(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args);
    setRetBool(ret, ffFrame(o) != nullptr);
}
extern "C" void __cdecl webview2_fnFfIsMain(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    setRetBool(ret, f && f->isMain);
}
extern "C" void __cdecl webview2_fnFfIsFocused(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, ffEvalBoolScript(f, "(function(){try{return document.hasFocus()?'1':'0';}catch(e){return '0';}})()"));
}
extern "C" void __cdecl webview2_fnFfGetUrl(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    char url[1024]; ffGetUrlText(f, url, sizeof(url)); setRetText(ret, url);
}
extern "C" void __cdecl webview2_fnFfGetFrameId(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetText(ret, ""); return; }
    if (f->isMain) { setRetText(ret, "main"); return; }
    char id[64];
    if (f->name[0]) copyA(id, f->name, sizeof(id));
    else wsprintfA(id, "frame_%d", f->handle);
    setRetText(ret, id);
}
extern "C" void __cdecl webview2_fnFfGetFrameName(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f || f->isMain) { setRetText(ret, ""); return; }
    setRetText(ret, f->name);
}
extern "C" void __cdecl webview2_fnFfGetBrowser(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f || !f->u) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)f->u);
}
extern "C" void __cdecl webview2_fnFfGetFrame(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetClassVal(ret, 0); return; }
    retainHandle(f->handle);
    setRetClassVal(ret, (uintptr_t)f->handle);
}
extern "C" void __cdecl webview2_fnFfGetFormFill(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetClassVal(ret, 0); return; }
    setRetClassVal(ret, (uintptr_t)createFormFillObj(f));
}
extern "C" void __cdecl webview2_fnFfClear(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args);
    if (!o) { setRetBool(ret, FALSE); return; }
    o->valid = FALSE;
    int fh = o->frameHandle; o->frameHandle = 0;
    if (fh) releaseHandle(fh);
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnFfExecJS(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetBool(ret, FALSE); return; }
    char b[64]; b[0] = 0;
    BOOL ok = frameExecScriptSync(f, mArgText(argc, args, 0), 5000, b, sizeof(b));
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfExecJSRet(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetText(ret, ""); return; }
    char* out = wvOutBuf(65536);
    if (out) frameExecScriptSync(f, mArgText(argc, args, 0), 5000, out, 65536);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnFfTriggerEvent(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetBool(ret, FALSE); return; }
    const char* sel = mArgText(argc, args, 0);
    int idx = mArgInt(argc, args, 1); if (idx < 0) idx = 0;
    const char* evn = mArgText(argc, args, 2);
    int vk = mArgInt(argc, args, 3); if (vk <= 0) vk = 13;
    SB sb; sbInit(&sb);
    ffSelStart(&sb, sel, idx);
    sbApp(&sb, "if(!e)return '0';var n="); autoJsQuote(&sb, evn && evn[0] ? evn : "click");
    sbApp(&sb, ";if(n.indexOf('on')===0)n=n.substring(2);n=n.toLowerCase();var vk="); sbInt(&sb, vk);
    sbApp(&sb, ";var ev;if(n.indexOf('key')===0){var k=(vk===13?'Enter':vk===9?'Tab':vk===27?'Escape':vk===32?' ':String.fromCharCode(vk));ev=new KeyboardEvent(n,{bubbles:true,cancelable:true,key:k});try{Object.defineProperty(ev,'keyCode',{get:function(){return vk;}});Object.defineProperty(ev,'which',{get:function(){return vk;}});Object.defineProperty(ev,'charCode',{get:function(){return vk;}});}catch(_x){}}else if(n==='focus'||n==='blur'){ev=new FocusEvent(n,{bubbles:true});}else if(n==='input'||n==='change'){ev=new Event(n,{bubbles:true});}else{ev=new MouseEvent(n,{bubbles:true,cancelable:true,view:window});}e.dispatchEvent(ev);return '1';");
    ffSelTail(&sb, "0");
    BOOL ok = ffEvalBoolScript(f, sb.p ? sb.p : "");
    sbFree(&sb); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfClick(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb); ffSelStart(&sb, mArgText(argc, args, 0), mArgInt(argc, args, 1));
    sbApp(&sb, "if(!e)return '0';e.click();return '1';"); ffSelTail(&sb, "0");
    BOOL ok = ffEvalBoolScript(f, sb.p ? sb.p : ""); sbFree(&sb); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfScrollTo(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetBool(ret, FALSE); return; }
    BOOL align = mArgBool(argc, args, 2);
    SB sb; sbInit(&sb); ffSelStart(&sb, mArgText(argc, args, 0), mArgInt(argc, args, 1));
    sbApp(&sb, "if(!e)return '0';e.scrollIntoView("); sbApp(&sb, align ? "true" : "false"); sbApp(&sb, ");return '1';"); ffSelTail(&sb, "0");
    BOOL ok = ffEvalBoolScript(f, sb.p ? sb.p : ""); sbFree(&sb); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfExists(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb); ffSelStart(&sb, mArgText(argc, args, 0), mArgInt(argc, args, 1));
    sbApp(&sb, "return e?'1':'0';"); ffSelTail(&sb, "0");
    BOOL ok = ffEvalBoolScript(f, sb.p ? sb.p : ""); sbFree(&sb); setRetBool(ret, ok);
}
static void ffRetGetText(mdata_inf* ret, FormFillObj* o, const char* sel, int idx, const char* expr) {
    FrameObj* f = ffFrame(o);
    char* out = wvOutBuf(65536);
    if (f && out) ffGetStr(f, sel, idx, expr, out, 65536);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnFfGetInnerHTML(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ffRetGetText(ret, ffFromThis(argc, args), mArgText(argc, args, 0), mArgInt(argc, args, 1), "e.innerHTML||''");
}
extern "C" void __cdecl webview2_fnFfGetOuterHTML(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ffRetGetText(ret, ffFromThis(argc, args), mArgText(argc, args, 0), mArgInt(argc, args, 1), "e.outerHTML||''");
}
extern "C" void __cdecl webview2_fnFfGetValue(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ffRetGetText(ret, ffFromThis(argc, args), mArgText(argc, args, 0), mArgInt(argc, args, 1), "e.value!==undefined?String(e.value):''");
}
extern "C" void __cdecl webview2_fnFfGetInnerText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ffRetGetText(ret, ffFromThis(argc, args), mArgText(argc, args, 0), mArgInt(argc, args, 1), "e.innerText!==undefined?String(e.innerText):(e.textContent!==undefined?String(e.textContent):'')");
}
extern "C" void __cdecl webview2_fnFfGetOuterText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    ffRetGetText(ret, ffFromThis(argc, args), mArgText(argc, args, 0), mArgInt(argc, args, 1), "e.outerText!==undefined?String(e.outerText):(e.innerText!==undefined?String(e.innerText):'')");
}
extern "C" void __cdecl webview2_fnFfGetAttr(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetText(ret, ""); return; }
    char* out = wvOutBuf(65536);
    SB sb; sbInit(&sb); ffSelStart(&sb, mArgText(argc, args, 0), mArgInt(argc, args, 1));
    sbApp(&sb, "return e?(e.getAttribute("); autoJsQuote(&sb, mArgText(argc, args, 2)); sbApp(&sb, ")||''):'';");
    ffSelTail(&sb, "");
    if (out) frameExecScriptSync(f, sb.p ? sb.p : "", 5000, out, 65536);
    sbFree(&sb);
    wvRetOwnedText(ret, out);
}
extern "C" void __cdecl webview2_fnFfGetChecked(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb); ffSelStart(&sb, mArgText(argc, args, 0), mArgInt(argc, args, 1));
    sbApp(&sb, "return (e&&e.checked)?'1':'0';"); ffSelTail(&sb, "0");
    BOOL ok = ffEvalBoolScript(f, sb.p ? sb.p : ""); sbFree(&sb); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfGetSelectedIndex(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetInt(ret, -1); return; }
    SB sb; sbInit(&sb); ffSelStart(&sb, mArgText(argc, args, 0), mArgInt(argc, args, 1));
    sbApp(&sb, "return e?String(e.selectedIndex):'-1';"); ffSelTail(&sb, "-1");
    char out[64]; out[0] = 0;
    frameExecScriptSync(f, sb.p ? sb.p : "", 5000, out, sizeof(out)); sbFree(&sb);
    const char* p = out; int sign = 1, v = 0;
    if (*p == '-') { sign = -1; p++; }
    while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); p++; }
    setRetInt(ret, sign * v);
}
extern "C" void __cdecl webview2_fnFfGetPoint(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetText(ret, ""); return; }
    SB sb; sbInit(&sb); ffSelStart(&sb, mArgText(argc, args, 0), mArgInt(argc, args, 1));
    sbApp(&sb, "return e?(function(){var r=e.getBoundingClientRect();return '{\"x\":'+Math.round(r.left+r.width/2)+',\"y\":'+Math.round(r.top+r.height/2)+',\"left\":'+Math.round(r.left)+',\"top\":'+Math.round(r.top)+',\"width\":'+Math.round(r.width)+',\"height\":'+Math.round(r.height)+'}';})():'';");
    ffSelTail(&sb, "");
    char out[1024]; out[0] = 0;
    frameExecScriptSync(f, sb.p ? sb.p : "", 5000, out, sizeof(out)); sbFree(&sb);
    setRetText(ret, out);
}
static BOOL ffBoolAction(FormFillObj* o, const char* sel, int idx, const char* actionPrefix, const char* quotedVal, const char* actionSuffix) {
    FrameObj* f = ffFrame(o);
    if (!f) return FALSE;
    SB sb; sbInit(&sb); ffSelStart(&sb, sel, idx);
    sbApp(&sb, actionPrefix);
    if (quotedVal) autoJsQuote(&sb, quotedVal);
    sbApp(&sb, actionSuffix);
    ffSelTail(&sb, "0");
    BOOL ok = ffEvalBoolScript(f, sb.p ? sb.p : "");
    sbFree(&sb);
    return ok;
}
extern "C" void __cdecl webview2_fnFfSetFocus(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args);
    BOOL on = mArgBool(argc, args, 2);
    BOOL ok = ffBoolAction(o, mArgText(argc, args, 0), mArgInt(argc, args, 1), "if(!e)return '0';if(e.focus)", nullptr, on ? "e.focus();return '1';" : "e.blur();return '1';");
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfSetInnerHTML(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args);
    BOOL ok = ffBoolAction(o, mArgText(argc, args, 0), mArgInt(argc, args, 1), "if(!e)return '0';e.innerHTML=", mArgText(argc, args, 2), ";return '1';");
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfSetOuterHTML(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args);
    BOOL ok = ffBoolAction(o, mArgText(argc, args, 0), mArgInt(argc, args, 1), "if(!e)return '0';e.outerHTML=", mArgText(argc, args, 2), ";return '1';");
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfSetValue(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args);
    BOOL ok = ffBoolAction(o, mArgText(argc, args, 0), mArgInt(argc, args, 1),
        "if(!e)return '0';var v=", mArgText(argc, args, 2),
        ";if('value' in e){var tag=e.tagName;var proto=(tag==='TEXTAREA')?window.HTMLTextAreaElement.prototype:(tag==='SELECT'?window.HTMLSelectElement.prototype:window.HTMLInputElement.prototype);var d=proto?Object.getOwnPropertyDescriptor(proto,'value'):null;if(d&&d.set)d.set.call(e,v);else e.value=v;}else if(e.isContentEditable){e.textContent=v;}else{e.value=v;}e.dispatchEvent(new Event('input',{bubbles:true}));e.dispatchEvent(new Event('change',{bubbles:true}));return '1';");
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfSetInnerText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args);
    BOOL ok = ffBoolAction(o, mArgText(argc, args, 0), mArgInt(argc, args, 1),
        "if(!e)return '0';var v=", mArgText(argc, args, 2),
        ";if(e.innerText!==undefined)e.innerText=v;else e.textContent=v;return '1';");
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfSetOuterText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args);
    BOOL ok = ffBoolAction(o, mArgText(argc, args, 0), mArgInt(argc, args, 1),
        "if(!e)return '0';var v=", mArgText(argc, args, 2),
        ";if('outerText' in e)e.outerText=v;else e.textContent=v;return '1';");
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfSetAttr(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb); ffSelStart(&sb, mArgText(argc, args, 0), mArgInt(argc, args, 1));
    sbApp(&sb, "if(!e)return '0';e.setAttribute("); autoJsQuote(&sb, mArgText(argc, args, 2));
    sbApp(&sb, ","); autoJsQuote(&sb, mArgText(argc, args, 3)); sbApp(&sb, ");return '1';");
    ffSelTail(&sb, "0");
    BOOL ok = ffEvalBoolScript(f, sb.p ? sb.p : ""); sbFree(&sb); setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfSetChecked(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args);
    BOOL on = mArgBool(argc, args, 2);
    BOOL ok = ffBoolAction(o, mArgText(argc, args, 0), mArgInt(argc, args, 1),
        "if(!e)return '0';e.checked=", nullptr, on ? "true;e.dispatchEvent(new Event('input',{bubbles:true}));e.dispatchEvent(new Event('change',{bubbles:true}));return '1';" : "false;e.dispatchEvent(new Event('input',{bubbles:true}));e.dispatchEvent(new Event('change',{bubbles:true}));return '1';");
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnFfSetSelectedIndex(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    FormFillObj* o = ffFromThis(argc, args); FrameObj* f = ffFrame(o);
    if (!f) { setRetBool(ret, FALSE); return; }
    SB sb; sbInit(&sb); ffSelStart(&sb, mArgText(argc, args, 0), mArgInt(argc, args, 1));
    sbApp(&sb, "if(!e)return '0';e.selectedIndex="); sbInt(&sb, mArgInt(argc, args, 2));
    sbApp(&sb, ";e.dispatchEvent(new Event('input',{bubbles:true}));e.dispatchEvent(new Event('change',{bubbles:true}));return '1';");
    ffSelTail(&sb, "0");
    BOOL ok = ffEvalBoolScript(f, sb.p ? sb.p : ""); sbFree(&sb); setRetBool(ret, ok);
}

// ---------------------------------------------------------------------------
// DeveloperDOM class
// ---------------------------------------------------------------------------
static DeveloperDomObj* ddFromThis(std::int32_t argc, mdata_inf* args) {
    uintptr_t* obj = thisObj(argc, args);
    return obj ? getDeveloperDomObj((int)obj[0]) : nullptr;
}
static Unit* ddUnitFromThis(std::int32_t argc, mdata_inf* args) {
    DeveloperDomObj* o = ddFromThis(argc, args);
    if (!o || !o->valid || !o->unit) return nullptr;
    return advUnitAlive(o->unit) ? o->unit : nullptr;
}
static BOOL ddEnsureEnabled(Unit* u);
static char* ddCall(Unit* u, const char* method, const char* params);
static BOOL ddOk(Unit* u, const char* method, const char* params);
static BOOL ddEnsureEnabled(Unit* u) {
    if (!u || !u->ready || !u->wv || u->slot < 0 || u->slot >= 128) return FALSE;
    if (u->devDomEnabled) return TRUE;
    BOOL ok = ddOk(u, "DOM.enable", "{\"includeWhitespace\":\"none\"}");
    if (ok) u->devDomEnabled = TRUE;
    return ok;
}
static int ddResolveNode(Unit* u, int nodeId) {
    if (nodeId > 0) return nodeId;
    if (u && u != nullptr) return u->devDomRoot;
    return 0;
}
static BOOL ddIsErrorResult(const char* r) {
    if (!r) return TRUE;
    WValue v; if (!wParseJsonText(r, &v)) return TRUE;
    BOOL err = FALSE;
    if (v.type == WV_MAP && v.map) {
        for (int i = 0; i < v.map->count; i++) if (strEq(v.map->items[i].key, "error")) { err = TRUE; break; }
    }
    wvalFree(&v);
    return err;
}
static char* ddCall(Unit* u, const char* method, const char* params) {
    if (!u || !u->ready || !u->wv) return nullptr;
    BOOL ok = FALSE;
    char* r = advCdpCallDyn(u, method, params, 5000, &ok);
    if (!ok || ddIsErrorResult(r)) {
        if (r) { logLine(r); GlobalFree(r); }
        return nullptr;
    }
    return r;
}
static BOOL ddOk(Unit* u, const char* method, const char* params) {
    char* r = ddCall(u, method, params);
    if (!r) return FALSE;
    GlobalFree(r);
    return TRUE;
}
static int ddJsonIntField(const char* json, const char* key) {
    if (!json || !key) return 0;
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    int out = 0;
    if (wParseJsonText(json, &root) && root.type == WV_MAP && root.map) {
        for (int i = 0; i < root.map->count; i++) {
            if (strEq(root.map->items[i].key, key)) {
                WValue* v = &root.map->items[i].value;
                if (v->type == WV_INT) out = v->i;
                else if (v->type == WV_DOUBLE) out = (int)v->dbl;
                break;
            }
        }
    }
    wvalFree(&root);
    return out;
}
extern "C" void __cdecl webview2_fn_DeveloperDOMCtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o) o[0] = 0; }
extern "C" void __cdecl webview2_fn_DeveloperDOMDtor(mdata_inf* ret, std::int32_t argc, mdata_inf* args) { (void)ret; uintptr_t* o = thisObj(argc, args); if (o && o[0]) releaseHandle((int)o[0]); }
extern "C" void __cdecl webview2_fn_DeveloperDOMCopy(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    (void)ret; uintptr_t* d = thisObj(argc, args); if (!d) return;
    uintptr_t* s = argc >= 2 ? (uintptr_t*)args[1].m_uintptr : nullptr;
    if (s) { d[0] = s[0]; if (d[0]) retainHandle((int)d[0]); }
}
extern "C" void __cdecl webview2_fnDdIsEmpty(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    DeveloperDomObj* o = ddFromThis(argc, args);
    BOOL empty = (!o || !o->valid || !o->unit || !advUnitAlive(o->unit)) ? TRUE : FALSE;
    setRetBool(ret, empty);
}
extern "C" void __cdecl webview2_fnDdClear(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    DeveloperDomObj* o = ddFromThis(argc, args);
    if (!o) { setRetBool(ret, FALSE); return; }
    o->valid = FALSE; o->unit = nullptr;
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnDdEnable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    const char* ws = mArgText(argc, args, 0);
    BOOL all = (strEqI(ws, "all") || strEqI(ws, "全部")) ? TRUE : FALSE;
    BOOL ok = ddOk(u, "DOM.enable", all ? "{\"includeWhitespace\":\"all\"}" : "{\"includeWhitespace\":\"none\"}");
    if (ok && u != nullptr) u->devDomEnabled = TRUE;
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnDdDisable(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    advCdpNoop(u, "DOM.disable", "{}");
    if (u != nullptr) { u->devDomEnabled = FALSE; u->devDomRoot = 0; u->devDomSearchId[0] = 0; u->devDomSearchCount = 0; }
    setRetBool(ret, TRUE);
}
extern "C" void __cdecl webview2_fnDdGetDocument(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetText(ret, ""); return; }
    int depth = mArgInt(argc, args, 0);
    BOOL pierce = mArgBool(argc, args, 1);
    SB p; sbInit(&p);
    sbApp(&p, "{\"depth\":"); sbInt(&p, depth);
    sbApp(&p, ",\"pierce\":"); sbApp(&p, pierce ? "true" : "false"); sbCh(&p, '}');
    char* r = ddCall(u, "DOM.getDocument", p.p ? p.p : "{}"); sbFree(&p);
    if (!r) { setRetText(ret, ""); return; }
    WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
    if (u && wParseJsonText(r, &root) && root.type == WV_MAP && root.map) {
        for (int i = 0; i < root.map->count; i++) {
            if (strEq(root.map->items[i].key, "root")) {
                WValue* rv = &root.map->items[i].value;
                if (rv->type == WV_MAP && rv->map) {
                    for (int k = 0; k < rv->map->count; k++) {
                        if (strEq(rv->map->items[k].key, "nodeId") && rv->map->items[k].value.type == WV_INT) u->devDomRoot = rv->map->items[k].value.i;
                    }
                }
                break;
            }
        }
    }
    wvalFree(&root);
    setRetText(ret, r);
    GlobalFree(r);
}
extern "C" void __cdecl webview2_fnDdGetRootNodeId(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args);
    setRetInt(ret, (u && u != nullptr) ? u->devDomRoot : 0);
}
extern "C" void __cdecl webview2_fnDdQuerySelector(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetInt(ret, 0); return; }
    int nid = ddResolveNode(u, mArgInt(argc, args, 0)); if (nid <= 0) { setRetInt(ret, 0); return; }
    SB p; sbInit(&p);
    sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid);
    sbApp(&p, ",\"selector\":"); advJsonQuoted(&p, mArgText(argc, args, 1)); sbCh(&p, '}');
    char* r = ddCall(u, "DOM.querySelector", p.p ? p.p : "{}"); sbFree(&p);
    int out = ddJsonIntField(r, "nodeId");
    if (r) GlobalFree(r);
    setRetInt(ret, out);
}
extern "C" void __cdecl webview2_fnDdQuerySelectorAll(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetText(ret, ""); return; }
    int nid = ddResolveNode(u, mArgInt(argc, args, 0)); if (nid <= 0) { setRetText(ret, ""); return; }
    SB p; sbInit(&p);
    sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid);
    sbApp(&p, ",\"selector\":"); advJsonQuoted(&p, mArgText(argc, args, 1)); sbCh(&p, '}');
    char* r = ddCall(u, "DOM.querySelectorAll", p.p ? p.p : "{}"); sbFree(&p);
    setRetText(ret, r ? r : "");
    if (r) GlobalFree(r);
}
extern "C" void __cdecl webview2_fnDdGetAttributes(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetText(ret, ""); return; }
    int nid = ddResolveNode(u, mArgInt(argc, args, 0)); if (nid <= 0) { setRetText(ret, ""); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid); sbCh(&p, '}');
    char* r = ddCall(u, "DOM.getAttributes", p.p ? p.p : "{}"); sbFree(&p);
    setRetText(ret, r ? r : "");
    if (r) GlobalFree(r);
}
extern "C" void __cdecl webview2_fnDdGetOuterHTML(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetText(ret, ""); return; }
    int nid = ddResolveNode(u, mArgInt(argc, args, 0)); if (nid <= 0) { setRetText(ret, ""); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid); sbCh(&p, '}');
    char* r = ddCall(u, "DOM.getOuterHTML", p.p ? p.p : "{}"); sbFree(&p);
    setRetText(ret, r ? r : "");
    if (r) GlobalFree(r);
}
extern "C" void __cdecl webview2_fnDdGetContainer(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetInt(ret, 0); return; }
    int nid = ddResolveNode(u, mArgInt(argc, args, 0)); if (nid <= 0) { setRetInt(ret, 0); return; }
    const char* cname = mArgText(argc, args, 1);
    SB p; sbInit(&p); sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid);
    if (cname && cname[0]) { sbApp(&p, ",\"containerName\":"); advJsonQuoted(&p, cname); }
    sbCh(&p, '}');
    char* r = ddCall(u, "DOM.getContainerForNode", p.p ? p.p : "{}"); sbFree(&p);
    int out = ddJsonIntField(r, "nodeId");
    if (r) GlobalFree(r);
    setRetInt(ret, out);
}
extern "C" void __cdecl webview2_fnDdRemoveNode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetBool(ret, FALSE); return; }
    int nid = mArgInt(argc, args, 0); if (nid <= 0) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid); sbCh(&p, '}');
    BOOL ok = ddOk(u, "DOM.removeNode", p.p ? p.p : "{}"); sbFree(&p);
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnDdRemoveAttribute(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetBool(ret, FALSE); return; }
    int nid = mArgInt(argc, args, 0); if (nid <= 0) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid);
    sbApp(&p, ",\"name\":"); advJsonQuoted(&p, mArgText(argc, args, 1)); sbCh(&p, '}');
    BOOL ok = ddOk(u, "DOM.removeAttribute", p.p ? p.p : "{}"); sbFree(&p);
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnDdPerformSearch(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetText(ret, ""); return; }
    BOOL includeShadow = mArgBool(argc, args, 1);
    SB p; sbInit(&p); sbApp(&p, "{\"query\":"); advJsonQuoted(&p, mArgText(argc, args, 0));
    sbApp(&p, ",\"includeUserAgentShadowDOM\":"); sbApp(&p, includeShadow ? "true" : "false"); sbCh(&p, '}');
    char* r = ddCall(u, "DOM.performSearch", p.p ? p.p : "{}"); sbFree(&p);
    if (r && u) {
        WValue root; zeroBytes(&root, (unsigned)sizeof(root)); root.type = WV_NULL;
        if (wParseJsonText(r, &root) && root.type == WV_MAP && root.map) {
            for (int i = 0; i < root.map->count; i++) {
                WKV* kv = &root.map->items[i];
                if (strEq(kv->key, "searchId") && kv->value.type == WV_TEXT) copyA(u->devDomSearchId, kv->value.text ? kv->value.text : "", sizeof(u->devDomSearchId));
                else if (strEq(kv->key, "resultCount") && kv->value.type == WV_INT) u->devDomSearchCount = kv->value.i;
            }
        }
        wvalFree(&root);
    }
    setRetText(ret, r ? r : "");
    if (r) GlobalFree(r);
}
extern "C" void __cdecl webview2_fnDdGetSearchResults(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetText(ret, ""); return; }
    char sid[64]; sid[0] = 0;
    copyA(sid, mArgText(argc, args, 0), sizeof(sid));
    BOOL useStored = FALSE;
    if (!sid[0] && u != nullptr) { copyA(sid, u->devDomSearchId, sizeof(sid)); useStored = TRUE; }
    if (!sid[0]) { setRetText(ret, ""); return; }
    int from = mArgInt(argc, args, 1), to = mArgInt(argc, args, 2);
    if (from < 0) from = 0;
    if (useStored && u != nullptr) {
        int cnt = u->devDomSearchCount;
        if (cnt > 0) { if (to > cnt) to = cnt; if (from >= cnt) { setRetText(ret, ""); return; } }
    }
    if (to <= from) to = from + 1;
    SB p; sbInit(&p);
    sbApp(&p, "{\"searchId\":"); advJsonQuoted(&p, sid);
    sbApp(&p, ",\"fromIndex\":"); sbInt(&p, from);
    sbApp(&p, ",\"toIndex\":"); sbInt(&p, to); sbCh(&p, '}');
    char* r = ddCall(u, "DOM.getSearchResults", p.p ? p.p : "{}"); sbFree(&p);
    setRetText(ret, r ? r : "");
    if (r) GlobalFree(r);
}
extern "C" void __cdecl webview2_fnDdDiscardSearchResults(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetBool(ret, FALSE); return; }
    char sid[64]; sid[0] = 0;
    copyA(sid, mArgText(argc, args, 0), sizeof(sid));
    if (!sid[0] && u != nullptr) copyA(sid, u->devDomSearchId, sizeof(sid));
    if (!sid[0]) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"searchId\":"); advJsonQuoted(&p, sid); sbCh(&p, '}');
    BOOL ok = ddOk(u, "DOM.discardSearchResults", p.p ? p.p : "{}"); sbFree(&p);
    if (ok && u != nullptr && strEq(u->devDomSearchId, sid)) { u->devDomSearchId[0] = 0; u->devDomSearchCount = 0; }
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnDdFocus(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetBool(ret, FALSE); return; }
    int nid = mArgInt(argc, args, 0); if (nid <= 0) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid); sbCh(&p, '}');
    BOOL ok = ddOk(u, "DOM.focus", p.p ? p.p : "{}"); sbFree(&p);
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnDdSetNodeName(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetInt(ret, 0); return; }
    int nid = mArgInt(argc, args, 0); if (nid <= 0) { setRetInt(ret, 0); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid);
    sbApp(&p, ",\"name\":"); advJsonQuoted(&p, mArgText(argc, args, 1)); sbCh(&p, '}');
    char* r = ddCall(u, "DOM.setNodeName", p.p ? p.p : "{}"); sbFree(&p);
    int out = ddJsonIntField(r, "nodeId");
    if (r) GlobalFree(r);
    setRetInt(ret, out);
}
extern "C" void __cdecl webview2_fnDdSetAttributeValue(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetBool(ret, FALSE); return; }
    int nid = mArgInt(argc, args, 0); if (nid <= 0) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid);
    sbApp(&p, ",\"name\":"); advJsonQuoted(&p, mArgText(argc, args, 1));
    sbApp(&p, ",\"value\":"); advJsonQuoted(&p, mArgText(argc, args, 2)); sbCh(&p, '}');
    BOOL ok = ddOk(u, "DOM.setAttributeValue", p.p ? p.p : "{}"); sbFree(&p);
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnDdSetAttributesAsText(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetBool(ret, FALSE); return; }
    int nid = mArgInt(argc, args, 0); if (nid <= 0) { setRetBool(ret, FALSE); return; }
    const char* name = mArgText(argc, args, 1);
    const char* text = mArgText(argc, args, 2);
    SB full; sbInit(&full);
    BOOL hasEq = FALSE;
    for (const char* q = text; q && *q; q++) if (*q == '=') { hasEq = TRUE; break; }
    if (name && name[0] && !hasEq) { sbApp(&full, name); sbApp(&full, "=\""); sbApp(&full, text ? text : ""); sbApp(&full, "\""); }
    else sbApp(&full, text ? text : "");
    SB p; sbInit(&p); sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid);
    sbApp(&p, ",\"name\":"); advJsonQuoted(&p, name);
    sbApp(&p, ",\"text\":"); advJsonQuoted(&p, full.p ? full.p : ""); sbCh(&p, '}');
    BOOL ok = ddOk(u, "DOM.setAttributesAsText", p.p ? p.p : "{}"); sbFree(&p); sbFree(&full);
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnDdSetOuterHTML(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetBool(ret, FALSE); return; }
    int nid = mArgInt(argc, args, 0); if (nid <= 0) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid);
    sbApp(&p, ",\"outerHTML\":"); advJsonQuoted(&p, mArgText(argc, args, 1)); sbCh(&p, '}');
    BOOL ok = ddOk(u, "DOM.setOuterHTML", p.p ? p.p : "{}"); sbFree(&p);
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnDdSetNodeValue(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetBool(ret, FALSE); return; }
    int nid = mArgInt(argc, args, 0); if (nid <= 0) { setRetBool(ret, FALSE); return; }
    SB p; sbInit(&p); sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid);
    sbApp(&p, ",\"value\":"); advJsonQuoted(&p, mArgText(argc, args, 1)); sbCh(&p, '}');
    BOOL ok = ddOk(u, "DOM.setNodeValue", p.p ? p.p : "{}"); sbFree(&p);
    setRetBool(ret, ok);
}


// ---- CSS / layout / overlay debugging ----
static char* ddCssCall(Unit* u, const char* enableMethod, const char* method, int nodeId) {
    if (!u || !ddEnsureEnabled(u)) return nullptr;
    if (enableMethod) advCdpOk(u, enableMethod, "{}", 5000);
    SB p; sbInit(&p);
    sbApp(&p, "{\"nodeId\":"); sbInt(&p, nodeId); sbCh(&p, '}');
    char* r = ddCall(u, method, p.p ? p.p : "{}");
    sbFree(&p);
    return r;
}
extern "C" void __cdecl webview2_fnDdGetComputedStyle(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    int nid = ddResolveNode(u, mArgInt(argc, args, 0));
    char* r = ddCssCall(u, "CSS.enable", "CSS.getComputedStyleForNode", nid);
    setRetText(ret, r ? r : "");
    if (r) GlobalFree(r);
}
extern "C" void __cdecl webview2_fnDdGetMatchedStyles(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    int nid = ddResolveNode(u, mArgInt(argc, args, 0));
    char* r = ddCssCall(u, "CSS.enable", "CSS.getMatchedStylesForNode", nid);
    setRetText(ret, r ? r : "");
    if (r) GlobalFree(r);
}
extern "C" void __cdecl webview2_fnDdGetBoxModel(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u) { setRetText(ret, ""); return; }
    int nid = ddResolveNode(u, mArgInt(argc, args, 0));
    char* r = ddCssCall(u, nullptr, "DOM.getBoxModel", nid);
    setRetText(ret, r ? r : "");
    if (r) GlobalFree(r);
}
extern "C" void __cdecl webview2_fnDdGetLayoutMetrics(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetText(ret, ""); return; }
    char* r = ddCall(u, "Page.getLayoutMetrics", "{}");
    setRetText(ret, r ? r : "");
    if (r) GlobalFree(r);
}
extern "C" void __cdecl webview2_fnDdHighlightNode(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u || !ddEnsureEnabled(u)) { setRetBool(ret, FALSE); return; }
    int nid = ddResolveNode(u, mArgInt(argc, args, 0));
    advCdpOk(u, "Overlay.enable", "{}", 5000);
    SB p; sbInit(&p);
    sbApp(&p, "{\"nodeId\":"); sbInt(&p, nid);
    sbApp(&p, ",\"highlightConfig\":{\"showInfo\":true,\"contentColor\":{\"r\":111,\"g\":168,\"b\":220,\"a\":0.4},\"paddingColor\":{\"r\":147,\"g\":196,\"b\":125,\"a\":0.4},\"borderColor\":{\"r\":255,\"g\":229,\"b\":153,\"a\":0.6},\"marginColor\":{\"r\":246,\"g\":178,\"b\":107,\"a\":0.4}}}");
    BOOL ok = ddOk(u, "Overlay.highlightNode", p.p ? p.p : "{}");
    sbFree(&p);
    setRetBool(ret, ok);
}
extern "C" void __cdecl webview2_fnDdHideHighlight(mdata_inf* ret, std::int32_t argc, mdata_inf* args) {
    Unit* u = ddUnitFromThis(argc, args); if (!u) { setRetBool(ret, FALSE); return; }
    setRetBool(ret, ddOk(u, "Overlay.hideHighlight", "{}"));
}
