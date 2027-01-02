// wv_collections.inc - 精简 键值表/列表 (WebMap/WebList) JSON-backed collections
#define WV_NULL 0
#define WV_TEXT 1
#define WV_INT 2
#define WV_DOUBLE 3
#define WV_BOOL 4
#define WV_MAP 5
#define WV_LIST 6

struct WMap;
struct WList;
struct WValue {
    int type;
    char* text;
    int i;
    double dbl;
    BOOL b;
    WMap* map;
    WList* list;
};
struct WKV { char* key; WValue value; };
struct WMap { int count; int cap; WKV* items; };
struct WList { int count; int cap; WValue* items; };
struct WebMapObj { BOOL used; int handle; WMap* map; };
struct WebListObj { BOOL used; int handle; WList* list; };
static WvPool<WebMapObj> g_webmaps;
static WvPool<WebListObj> g_weblists;

static char* wstrDup(const char* s) {
    if (!s) s = "";
    int n = cLenA(s);
    char* p = (char*)GlobalAlloc(GPTR, (SIZE_T)(n + 1));
    if (p) { if (n > 0) copyBytes(p, s, (unsigned)n); p[n] = 0; }
    return p;
}
static WMap* webMapNew() { return (WMap*)GlobalAlloc(GPTR, (SIZE_T)sizeof(WMap)); }
static WList* webListNew() { return (WList*)GlobalAlloc(GPTR, (SIZE_T)sizeof(WList)); }
static void wvalFree(WValue* v);
static void webMapFree(WMap* m);
static void webListFree(WList* l);

static void webMapFree(WMap* m) {
    if (!m) return;
    for (int i = 0; i < m->count; i++) {
        if (m->items[i].key) GlobalFree(m->items[i].key);
        wvalFree(&m->items[i].value);
    }
    if (m->items) GlobalFree(m->items);
    GlobalFree(m);
}
static void webListFree(WList* l) {
    if (!l) return;
    for (int i = 0; i < l->count; i++) wvalFree(&l->items[i]);
    if (l->items) GlobalFree(l->items);
    GlobalFree(l);
}
static void wvalFree(WValue* v) {
    if (!v) return;
    if (v->type == WV_TEXT) { if (v->text) GlobalFree(v->text); }
    else if (v->type == WV_MAP) { if (v->map) webMapFree(v->map); }
    else if (v->type == WV_LIST) { if (v->list) webListFree(v->list); }
    zeroBytes(v, (unsigned)sizeof(WValue));
    v->type = WV_NULL;
}
static void wvalSetNull(WValue* v) { wvalFree(v); v->type = WV_NULL; }
static BOOL wvalSetText(WValue* v, const char* s) {
    char* d = wstrDup(s ? s : "");
    if (!d) return FALSE;
    wvalFree(v); v->type = WV_TEXT; v->text = d;
    return TRUE;
}
static void wvalSetInt(WValue* v, int n) { wvalFree(v); v->type = WV_INT; v->i = n; }
static void wvalSetDouble(WValue* v, double d) { wvalFree(v); v->type = WV_DOUBLE; v->dbl = d; }
static void wvalSetBool(WValue* v, BOOL b) { wvalFree(v); v->type = WV_BOOL; v->b = b ? TRUE : FALSE; }
static void wvalSetMap(WValue* v, WMap* m) { wvalFree(v); v->type = WV_MAP; v->map = m; }
static void wvalSetList(WValue* v, WList* l) { wvalFree(v); v->type = WV_LIST; v->list = l; }
static BOOL wvalCopy(WValue* dst, const WValue* src);
static WMap* webMapClone(const WMap* src) {
    WMap* m = webMapNew();
    if (!m) return nullptr;
    if (!src) return m;
    for (int i = 0; i < src->count; i++) {
        if (m->count >= m->cap) {
            int nc = m->cap ? m->cap * 2 : 8;
            WKV* ni = (WKV*)GlobalAlloc(GPTR, (SIZE_T)nc * sizeof(WKV));
            if (!ni) { webMapFree(m); return nullptr; }
            if (m->items) { copyBytes(ni, m->items, (unsigned)(m->count * sizeof(WKV))); GlobalFree(m->items); }
            m->items = ni; m->cap = nc;
        }
        m->items[m->count].key = wstrDup(src->items[i].key);
        wvalCopy(&m->items[m->count].value, &src->items[i].value);
        m->count++;
    }
    return m;
}
static WList* webListClone(const WList* src) {
    WList* l = webListNew();
    if (!l) return nullptr;
    if (!src) return l;
    for (int i = 0; i < src->count; i++) {
        if (l->count >= l->cap) {
            int nc = l->cap ? l->cap * 2 : 8;
            WValue* ni = (WValue*)GlobalAlloc(GPTR, (SIZE_T)nc * sizeof(WValue));
            if (!ni) { webListFree(l); return nullptr; }
            if (l->items) { copyBytes(ni, l->items, (unsigned)(l->count * sizeof(WValue))); GlobalFree(l->items); }
            l->items = ni; l->cap = nc;
        }
        wvalCopy(&l->items[l->count], &src->items[i]);
        l->count++;
    }
    return l;
}
static BOOL wvalCopy(WValue* dst, const WValue* src) {
    if (!dst || !src) return FALSE;
    if (src->type == WV_TEXT) return wvalSetText(dst, src->text);
    if (src->type == WV_INT) { wvalSetInt(dst, src->i); return TRUE; }
    if (src->type == WV_DOUBLE) { wvalSetDouble(dst, src->dbl); return TRUE; }
    if (src->type == WV_BOOL) { wvalSetBool(dst, src->b); return TRUE; }
    if (src->type == WV_MAP) { WMap* m = webMapClone(src->map); if (!m) return FALSE; wvalSetMap(dst, m); return TRUE; }
    if (src->type == WV_LIST) { WList* l = webListClone(src->list); if (!l) return FALSE; wvalSetList(dst, l); return TRUE; }
    wvalSetNull(dst);
    return TRUE;
}
static int wmapFind(WMap* m, const char* key) {
    if (!m || !key) return -1;
    for (int i = 0; i < m->count; i++) if (strEq(m->items[i].key, key)) return i;
    return -1;
}
static BOOL wmapGrow(WMap* m) {
    if (!m) return FALSE;
    if (m->count < m->cap) return TRUE;
    int nc = m->cap ? m->cap * 2 : 8;
    WKV* ni = (WKV*)GlobalAlloc(GPTR, (SIZE_T)nc * sizeof(WKV));
    if (!ni) return FALSE;
    if (m->items) { copyBytes(ni, m->items, (unsigned)(m->count * sizeof(WKV))); GlobalFree(m->items); }
    m->items = ni; m->cap = nc;
    return TRUE;
}
static BOOL wlistGrow(WList* l) {
    if (!l) return FALSE;
    if (l->count < l->cap) return TRUE;
    int nc = l->cap ? l->cap * 2 : 8;
    WValue* ni = (WValue*)GlobalAlloc(GPTR, (SIZE_T)nc * sizeof(WValue));
    if (!ni) return FALSE;
    if (l->items) { copyBytes(ni, l->items, (unsigned)(l->count * sizeof(WValue))); GlobalFree(l->items); }
    l->items = ni; l->cap = nc;
    return TRUE;
}
static BOOL wmapSet(WMap* m, const char* key, const WValue* val) {
    if (!m || !key) return FALSE;
    int idx = wmapFind(m, key);
    if (idx >= 0) return wvalCopy(&m->items[idx].value, val);
    if (!wmapGrow(m)) return FALSE;
    char* k = wstrDup(key); if (!k) return FALSE;
    m->items[m->count].key = k;
    m->items[m->count].value.type = WV_NULL;
    if (!wvalCopy(&m->items[m->count].value, val)) { GlobalFree(k); zeroBytes(&m->items[m->count], (unsigned)sizeof(WKV)); return FALSE; }
    m->count++;
    return TRUE;
}
static BOOL wmapDelete(WMap* m, const char* key) {
    int idx = wmapFind(m, key);
    if (idx < 0) return FALSE;
    if (m->items[idx].key) GlobalFree(m->items[idx].key);
    wvalFree(&m->items[idx].value);
    for (int i = idx; i + 1 < m->count; i++) m->items[i] = m->items[i + 1];
    m->count--;
    zeroBytes(&m->items[m->count], (unsigned)sizeof(WKV));
    return TRUE;
}
static BOOL wlistInsert(WList* l, int idx, const WValue* val) {
    if (!l || !val) return FALSE;
    if (idx < 0) idx = 0;
    if (idx > l->count) idx = l->count;
    if (!wlistGrow(l)) return FALSE;
    for (int i = l->count; i > idx; i--) l->items[i] = l->items[i - 1];
    zeroBytes(&l->items[idx], (unsigned)sizeof(WValue));
    if (!wvalCopy(&l->items[idx], val)) return FALSE;
    l->count++;
    return TRUE;
}
static BOOL wlistAppend(WList* l, const WValue* val) { return l ? wlistInsert(l, l->count, val) : FALSE; }
static BOOL wlistDelete(WList* l, int idx) {
    if (!l || idx < 0 || idx >= l->count) return FALSE;
    wvalFree(&l->items[idx]);
    for (int i = idx; i + 1 < l->count; i++) l->items[i] = l->items[i + 1];
    l->count--;
    zeroBytes(&l->items[l->count], (unsigned)sizeof(WValue));
    return TRUE;
}

// ---------------------------------------------------------------------------
// simple JSON parser / writer (UTF-8, no CRT)
// ---------------------------------------------------------------------------
struct WParser { const char* p; const char* end; };
static void wskip(WParser* ps) {
    while (ps->p < ps->end) {
        char c = *ps->p;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ps->p++;
        else break;
    }
}
static int whex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static void wappendUtf8(SB* sb, unsigned cp) {
    if (cp < 0x80) sbCh(sb, (char)cp);
    else if (cp < 0x800) { sbCh(sb, (char)(0xC0 | (cp >> 6))); sbCh(sb, (char)(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) { sbCh(sb, (char)(0xE0 | (cp >> 12))); sbCh(sb, (char)(0x80 | ((cp >> 6) & 0x3F))); sbCh(sb, (char)(0x80 | (cp & 0x3F))); }
    else { sbCh(sb, (char)(0xF0 | (cp >> 18))); sbCh(sb, (char)(0x80 | ((cp >> 12) & 0x3F))); sbCh(sb, (char)(0x80 | ((cp >> 6) & 0x3F))); sbCh(sb, (char)(0x80 | (cp & 0x3F))); }
}
static BOOL wparseString(WParser* ps, char** out) {
    if (out) *out = nullptr;
    if (!ps || ps->p >= ps->end || *ps->p != '"') return FALSE;
    ps->p++;
    SB sb; sbInit(&sb);
    while (ps->p < ps->end) {
        char c = *ps->p++;
        if (c == '"') {
            char* s = (char*)GlobalAlloc(GPTR, (SIZE_T)(sb.len + 1));
            if (!s) { sbFree(&sb); return FALSE; }
            if (sb.len > 0) copyBytes(s, sb.p, (unsigned)sb.len);
            s[sb.len] = 0;
            sbFree(&sb);
            if (out) *out = s; else GlobalFree(s);
            return TRUE;
        }
        if (c == '\\') {
            if (ps->p >= ps->end) { sbFree(&sb); return FALSE; }
            char e = *ps->p++;
            if (e == '"') sbCh(&sb, '"');
            else if (e == '\\') sbCh(&sb, '\\');
            else if (e == '/') sbCh(&sb, '/');
            else if (e == 'b') sbCh(&sb, '\b');
            else if (e == 'f') sbCh(&sb, '\f');
            else if (e == 'n') sbCh(&sb, '\n');
            else if (e == 'r') sbCh(&sb, '\r');
            else if (e == 't') sbCh(&sb, '\t');
            else if (e == 'u') {
                unsigned cp = 0;
                for (int i = 0; i < 4; i++) {
                    if (ps->p >= ps->end) { sbFree(&sb); return FALSE; }
                    int h = whex(*ps->p++); if (h < 0) { sbFree(&sb); return FALSE; }
                    cp = (cp << 4) | (unsigned)h;
                }
                if (cp >= 0xD800 && cp <= 0xDBFF && ps->p + 5 < ps->end && ps->p[0] == '\\' && ps->p[1] == 'u') {
                    ps->p += 2;
                    unsigned lo = 0;
                    for (int i = 0; i < 4; i++) { int h = whex(*ps->p++); if (h < 0) { sbFree(&sb); return FALSE; } lo = (lo << 4) | (unsigned)h; }
                    if (lo >= 0xDC00 && lo <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                wappendUtf8(&sb, cp);
            } else { sbFree(&sb); return FALSE; }
        } else sbCh(&sb, c);
    }
    sbFree(&sb);
    return FALSE;
}
static BOOL wparseValue(WParser* ps, WValue* out, int depth);
static BOOL wparseNumber(WParser* ps, WValue* out) {
    const char* start = ps->p;
    const char* p = ps->p;
    BOOL neg = FALSE, isDouble = FALSE;
    if (p < ps->end && *p == '-') { neg = TRUE; p++; }
    const char* ds = p;
    while (p < ps->end && *p >= '0' && *p <= '9') p++;
    if (p == ds) return FALSE;
    if (p < ps->end && *p == '.') { isDouble = TRUE; p++; while (p < ps->end && *p >= '0' && *p <= '9') p++; }
    if (p < ps->end && (*p == 'e' || *p == 'E')) {
        isDouble = TRUE; p++;
        if (p < ps->end && (*p == '+' || *p == '-')) p++;
        while (p < ps->end && *p >= '0' && *p <= '9') p++;
    }
    ps->p = p;
    if (isDouble) {
        double d = 0.0; const char* q = start; BOOL n = FALSE;
        if (*q == '-') { n = TRUE; q++; }
        while (q < p && *q >= '0' && *q <= '9') { d = d * 10.0 + (double)(*q - '0'); q++; }
        if (q < p && *q == '.') { q++; double base = 0.1; while (q < p && *q >= '0' && *q <= '9') { d += (*q - '0') * base; base *= 0.1; q++; } }
        if (q < p && (*q == 'e' || *q == 'E')) {
            q++; BOOL en = FALSE; if (q < p && (*q == '+' || *q == '-')) { en = (*q == '-'); q++; }
            int ex = 0; while (q < p && *q >= '0' && *q <= '9') { ex = ex * 10 + (*q - '0'); q++; }
            for (int i = 0; i < ex; i++) d = en ? d / 10.0 : d * 10.0;
        }
        if (n) d = -d;
        wvalSetDouble(out, d);
        return TRUE;
    }
    int v = 0; for (const char* q = ds; q < p; q++) v = v * 10 + (*q - '0'); if (neg) v = -v; wvalSetInt(out, v);
    return TRUE;
}
static BOOL wparseValue(WParser* ps, WValue* out, int depth) {
    if (!ps || !out) return FALSE;
    if (depth > 64) return FALSE;
    wskip(ps);
    if (ps->p >= ps->end) return FALSE;
    char c = *ps->p;
    if (c == '"') {
        char* s = nullptr;
        if (!wparseString(ps, &s)) return FALSE;
        wvalFree(out); out->type = WV_TEXT; out->text = s;
        return TRUE;
    }
    if (c == '{') {
        ps->p++;
        WMap* m = webMapNew(); if (!m) return FALSE;
        wvalSetMap(out, m);
        wskip(ps);
        if (ps->p < ps->end && *ps->p == '}') { ps->p++; return TRUE; }
        while (TRUE) {
            wskip(ps);
            char* key = nullptr;
            if (!wparseString(ps, &key)) { wvalFree(out); return FALSE; }
            wskip(ps);
            if (ps->p >= ps->end || *ps->p != ':') { if (key) GlobalFree(key); wvalFree(out); return FALSE; }
            ps->p++;
            WValue val; zeroBytes(&val, (unsigned)sizeof(val)); val.type = WV_NULL;
            if (!wparseValue(ps, &val, depth + 1)) { if (key) GlobalFree(key); wvalFree(&val); wvalFree(out); return FALSE; }
            if (!wmapSet(m, key, &val)) { if (key) GlobalFree(key); wvalFree(&val); wvalFree(out); return FALSE; }
            if (key) GlobalFree(key);
            wvalFree(&val);
            wskip(ps);
            if (ps->p < ps->end && *ps->p == ',') { ps->p++; continue; }
            if (ps->p < ps->end && *ps->p == '}') { ps->p++; return TRUE; }
            wvalFree(out); return FALSE;
        }
    }
    if (c == '[') {
        ps->p++;
        WList* l = webListNew(); if (!l) return FALSE;
        wvalSetList(out, l);
        wskip(ps);
        if (ps->p < ps->end && *ps->p == ']') { ps->p++; return TRUE; }
        while (TRUE) {
            WValue val; zeroBytes(&val, (unsigned)sizeof(val)); val.type = WV_NULL;
            if (!wparseValue(ps, &val, depth + 1)) { wvalFree(&val); wvalFree(out); return FALSE; }
            if (!wlistAppend(l, &val)) { wvalFree(&val); wvalFree(out); return FALSE; }
            wvalFree(&val);
            wskip(ps);
            if (ps->p < ps->end && *ps->p == ',') { ps->p++; continue; }
            if (ps->p < ps->end && *ps->p == ']') { ps->p++; return TRUE; }
            wvalFree(out); return FALSE;
        }
    }
    if (c == 't' && ps->p + 4 <= ps->end && memcmp(ps->p, "true", 4) == 0) { ps->p += 4; wvalSetBool(out, TRUE); return TRUE; }
    if (c == 'f' && ps->p + 5 <= ps->end && memcmp(ps->p, "false", 5) == 0) { ps->p += 5; wvalSetBool(out, FALSE); return TRUE; }
    if (c == 'n' && ps->p + 4 <= ps->end && memcmp(ps->p, "null", 4) == 0) { ps->p += 4; wvalSetNull(out); return TRUE; }
    if (c == '-' || (c >= '0' && c <= '9')) return wparseNumber(ps, out);
    return FALSE;
}
static BOOL wParseJsonText(const char* text, WValue* out) {
    if (out) { zeroBytes(out, (unsigned)sizeof(WValue)); out->type = WV_NULL; }
    if (!text) return FALSE;
    WParser ps; ps.p = text; ps.end = text + cLenA(text);
    wskip(&ps);
    if (!wparseValue(&ps, out, 0)) { wvalFree(out); return FALSE; }
    wskip(&ps);
    if (ps.p != ps.end) { wvalFree(out); return FALSE; }
    return TRUE;
}
static void wwriteJsonString(SB* sb, const char* s) {
    sbCh(sb, '"'); sbJsonEsc(sb, s ? s : ""); sbCh(sb, '"');
}
static void wwriteJsonDouble(SB* sb, double d) {
    if (d != d) { sbApp(sb, "null"); return; }
    if (d == 0.0) { sbCh(sb, '0'); return; }
    if (d < 0.0) { sbCh(sb, '-'); d = -d; }
    if (d > 2147483647.0) { d = 2147483647.0; }
    int ip = (int)d;
    double frac = d - (double)ip;
    char buf[32]; wsprintfA(buf, "%d", ip); sbApp(sb, buf);
    if (frac > 0.0000001) {
        sbCh(sb, '.');
        for (int i = 0; i < 6 && frac > 0.0000001; i++) {
            frac *= 10.0;
            int dig = (int)frac; if (dig < 0) dig = 0; if (dig > 9) dig = 9;
            sbCh(sb, (char)('0' + dig));
            frac -= (double)dig;
        }
    }
}
static void wwriteJsonValue(SB* sb, const WValue* v) {
    if (!sb || !v) { sbApp(sb, "null"); return; }
    if (v->type == WV_TEXT) wwriteJsonString(sb, v->text ? v->text : "");
    else if (v->type == WV_INT) { char b[32]; wsprintfA(b, "%d", v->i); sbApp(sb, b); }
    else if (v->type == WV_DOUBLE) wwriteJsonDouble(sb, v->dbl);
    else if (v->type == WV_BOOL) sbApp(sb, v->b ? "true" : "false");
    else if (v->type == WV_MAP && v->map) {
        sbCh(sb, '{');
        for (int i = 0; i < v->map->count; i++) {
            if (i) sbCh(sb, ',');
            wwriteJsonString(sb, v->map->items[i].key);
            sbCh(sb, ':');
            wwriteJsonValue(sb, &v->map->items[i].value);
        }
        sbCh(sb, '}');
    } else if (v->type == WV_LIST && v->list) {
        sbCh(sb, '[');
        for (int i = 0; i < v->list->count; i++) {
            if (i) sbCh(sb, ',');
            wwriteJsonValue(sb, &v->list->items[i]);
        }
        sbCh(sb, ']');
    } else sbApp(sb, "null");
}

// ---------------------------------------------------------------------------
// object registry helpers
// ---------------------------------------------------------------------------
static WebMapObj* getWebMapObj(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_WEBMAP) return nullptr;
    WebMapObj* o = g_webmaps.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static WebListObj* getWebListObj(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_WEBLIST) return nullptr;
    WebListObj* o = g_weblists.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static void webMapReleaseIndex(int idx) {
    WebMapObj* o = g_webmaps.at(idx);
    if (!o) return;
    if (o->map) webMapFree(o->map);
    zeroBytes(o, (unsigned)sizeof(WebMapObj));
}
static void webListReleaseIndex(int idx) {
    WebListObj* o = g_weblists.at(idx);
    if (!o) return;
    if (o->list) webListFree(o->list);
    zeroBytes(o, (unsigned)sizeof(WebListObj));
}
static int createWebMapObj() {
    int i = g_webmaps.alloc(); if (i < 0) return 0;
    WebMapObj* o = &g_webmaps[i]; zeroBytes(o, (unsigned)sizeof(WebMapObj));
    WMap* m = webMapNew(); if (!m) return 0;
    o->used = TRUE; o->map = m;
    int h = allocHandle(OBJ_WEBMAP, i);
    if (!h) { webMapFree(m); o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static int createWebListObj() {
    int i = g_weblists.alloc(); if (i < 0) return 0;
    WebListObj* o = &g_weblists[i]; zeroBytes(o, (unsigned)sizeof(WebListObj));
    WList* l = webListNew(); if (!l) return 0;
    o->used = TRUE; o->list = l;
    int h = allocHandle(OBJ_WEBLIST, i);
    if (!h) { webListFree(l); o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static WValue* wvalByIdxList(WList* l, int idx, WValue* dummy) {
    if (dummy) { zeroBytes(dummy, (unsigned)sizeof(WValue)); dummy->type = WV_NULL; }
    if (!l || idx < 0 || idx >= l->count) return dummy;
    return &l->items[idx];
}
static WValue* wvalByKeyMap(WMap* m, const char* key, WValue* dummy) {
    if (dummy) { zeroBytes(dummy, (unsigned)sizeof(WValue)); dummy->type = WV_NULL; }
    if (!m) return dummy;
    int idx = wmapFind(m, key);
    if (idx < 0) return dummy;
    return &m->items[idx].value;
}
static int wvalToInt(const WValue* v) {
    if (!v) return 0;
    if (v->type == WV_INT) return (int)v->i;
    if (v->type == WV_DOUBLE) return (int)v->dbl;
    if (v->type == WV_BOOL) return v->b ? 1 : 0;
    if (v->type == WV_TEXT && v->text) {
        const char* p = v->text; int sign = 1, n = 0;
        if (*p == '-') { sign = -1; p++; }
        while (*p >= '0' && *p <= '9') { n = n * 10 + (*p - '0'); p++; }
        return sign * n;
    }
    return 0;
}
static double wvalToDouble(const WValue* v) {
    if (!v) return 0.0;
    if (v->type == WV_DOUBLE) return v->dbl;
    if (v->type == WV_INT) return (double)v->i;
    if (v->type == WV_BOOL) return v->b ? 1.0 : 0.0;
    if (v->type == WV_TEXT && v->text) {
        WValue tmp; zeroBytes(&tmp, (unsigned)sizeof(tmp)); tmp.type = WV_NULL;
        WParser ps; ps.p = v->text; ps.end = v->text + cLenA(v->text);
        wskip(&ps);
        if (ps.p < ps.end && (*ps.p == '-' || (*ps.p >= '0' && *ps.p <= '9'))) {
            if (wparseNumber(&ps, &tmp)) { double d = tmp.type == WV_INT ? (double)tmp.i : tmp.dbl; wvalFree(&tmp); return d; }
        }
        wvalFree(&tmp);
    }
    return 0.0;
}
static BOOL wvalToBool(const WValue* v) {
    if (!v) return FALSE;
    if (v->type == WV_BOOL) return v->b;
    if (v->type == WV_INT) return v->i != 0;
    if (v->type == WV_DOUBLE) return v->dbl != 0.0;
    if (v->type == WV_TEXT && v->text) return (v->text[0] && !strEqI(v->text, "false") && !strEq(v->text, "0")) ? TRUE : FALSE;
    return FALSE;
}
static void wvalToJsonText(const WValue* v, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!v || !out || cap <= 0) return;
    SB sb; sbInit(&sb);
    wwriteJsonValue(&sb, v);
    copyA(out, sb.p ? sb.p : "", cap);
    sbFree(&sb);
}
