// wv_objects.inc - runtime object registry (handles) + object modules
#define OBJ_REQUEST 1
#define OBJ_RESPONSE 2
#define OBJ_FRAME 3
#define OBJ_DOWNLOAD 4
#define OBJ_SCRIPT_DIALOG 5
#define OBJ_PERMISSION 6
#define OBJ_AUTH 7
#define OBJ_CERT 8
#define OBJ_NEW_WINDOW 9
#define OBJ_MENU_REQUEST 10
#define OBJ_CLIENT_CERT 11
#define OBJ_BROWSER_CONFIG 12
#define OBJ_ADVANCED 13
#define OBJ_FORM_FILL 14
#define OBJ_DEVELOPER_DOM 15
#define OBJ_WEBMAP 16
#define OBJ_WEBLIST 17
#define OBJ_USER_PROFILE 18
#define OBJ_PRINT_SETTINGS 19
#define OBJ_SAVE_AS 20
#define OBJ_ENV_TEMPLATE 21
#define OBJ_LOCATOR 22
static void webMapReleaseIndex(int idx);
static void webListReleaseIndex(int idx);
#define REQ_KIND_NAV 1
#define REQ_KIND_RESOURCE 2

struct RequestObj {
    BOOL used;
    int handle;
    int kind;
    Unit* unit;
    char url[2048];
    char method[32];
    char headers[8192];
    char* postData;
    int postLen;
    BOOL userGesture;
    BOOL isRedirect;
    BOOL canceled;
    BOOL resolved;
    BOOL finalized;
    int customRespHandle;
    int eventRespHandle;
    int resourceContext;
    char redirectUrl[2048];
    // native (resource interception)
    ICoreWebView2WebResourceRequest* wrReq;
    ICoreWebView2WebResourceRequestedEventArgs* wrArgs;
    ICoreWebView2Deferral* deferral;
    ICoreWebView2Environment* env;
};
struct ResponseObj {
    BOOL used;
    BOOL modified;
    BOOL bodyFetched;
    int handle;
    int id;
    int status;
    char statusText[128];
    char mime[128];
    char charset[64];
    char headers[8192];
    char* body;
    int bodyLen;
    ICoreWebView2WebResourceResponseView* wrView;
};
struct FrameObj {
    BOOL used;
    BOOL isMain;
    BOOL destroyed;
    int handle;
    Unit* u;
    ICoreWebView2Frame* frame;
    char name[256];
    char url[1024];
    int pendingReqHandle;
};
struct DownloadObj {
    BOOL used;
    BOOL pathSet;
    BOOL canceled;
    BOOL doneFired;
    int handle;
    Unit* u;
    ICoreWebView2DownloadOperation* op;
    char uri[2048];
    char path[1024];
    int state;
    long long received;
    long long total;
    int interruptReason;
    BOOL canResume;
};
struct ScriptDialogObj {
    BOOL used;
    BOOL accepted;
    BOOL canceled;
    BOOL resultTextSet;
    int handle;
    int kind;
    Unit* u;
    char uri[1024];
    char message[2048];
    char defaultText[1024];
    char resultText[1024];
};
struct PermissionObj {
    BOOL used;
    BOOL userInitiated;
    BOOL stateSet;
    int handle;
    int kind;
    int state;
    Unit* u;
    char uri[1024];
};
struct AuthObj {
    BOOL used;
    BOOL credSet;
    BOOL canceled;
    int handle;
    Unit* u;
    char uri[1024];
    char challenge[1024];
    char user[512];
    char pass[512];
};
struct CertObj {
    BOOL used;
    BOOL actionSet;
    int handle;
    int errorCode;
    int action;
    Unit* u;
    char uri[1024];
    char info[2048];
};
struct NewWindowObj {
    BOOL used;
    int handle;
    int action; // 0=use legacy mode, 1=handled/block, 2=open current, 3=external, 4=delegate browser
    Unit* u;
    Unit* targetUnit;
    char uri[2048];
    BOOL userInitiated;
    char features[1024];
};
struct MenuRequestObj {
    BOOL used;
    int handle;
    Unit* u;
    int targetKind;
    BOOL editable;
    BOOL mainFrame;
    BOOL hasLinkUri;
    BOOL hasSelection;
    char pageUri[1024];
    char frameUri[1024];
    char linkUri[1024];
    char selectionText[2048];
    char itemsJson[8192];
    char targetJson[2048];
    int itemCount;
    BOOL handled;
    ICoreWebView2ContextMenuItemCollection* items;
};
struct ClientCertObj {
    BOOL used;
    int handle;
    Unit* u;
    char host[512];
    int port;
    BOOL isProxy;
    int certCount;
    int selectedIndex;
    BOOL cancel;
    BOOL handledSet;
    BOOL handled;
    char certsJson[8192];
    char certInfo[16][512];
    ICoreWebView2ClientCertificateCollection* certs;
};
struct BrowserConfigObj {
    BOOL used;
    int handle;
    Unit* unit;
    int cacheMode;
    char cacheDir[1024];
    char args[1024];
    char profileName[128];
    char userTag[256];
    char extraData[1024];
    BOOL disableCache;
    int zoom;
    BOOL muted;
    char userAgent[512];
    BOOL ctxMenu;
    BOOL devtools;
    BOOL zoomCtl;
    BOOL statusBar;
    BOOL scriptDialogs;
    char newWinMode[64];
    char downloadDir[512];
    BOOL browserAccel;
    BOOL passwordAutosave;
    BOOL autofill;
    BOOL pinchZoom;
    BOOL swipeNav;
    BOOL reputation;
    BOOL nonClient;
    int hiddenPdfToolbar;
};
struct AdvancedObj {
    BOOL used;
    int handle;
    Unit* unit;
    BOOL valid;
};
struct FormFillObj {
    BOOL used;
    int handle;
    int frameHandle;
    BOOL valid;
};
struct DeveloperDomObj {
    BOOL used;
    int handle;
    Unit* unit;
    BOOL valid;
};
struct UserProfileObj {
    BOOL used;
    int handle;
    Unit* unit;
    BOOL valid;
};
struct PrintSettingsObj {
    BOOL used;
    int handle;
    ICoreWebView2PrintSettings* settings;
};
struct SaveAsObj {
    BOOL used;
    int handle;
    Unit* u;
    char mime[128];
    int kind;
    char path[1024];
    BOOL cancel;
    BOOL suppress;
    BOOL allowReplace;
};
struct EnvTemplateObj {
    BOOL used;
    int handle;
    BOOL incognito;
    char profileName[128];
    char cacheDir[1024];
    char args[1024];
    char proxy[512];
    char userAgent[512];
    char locale[64];
    char timezone[64];
    char downloadDir[512];
    int viewportW, viewportH;
    double viewportScale;
    BOOL viewportMobile;
    BOOL viewportSet;
    BOOL geoSet;
    double geoLat, geoLng, geoAcc;
    char extraHeaders[4096];
    char permissions[4096];
    char extensions[2048];
    char userTag[256];
    char extraData[1024];
};
struct LocatorObj {
    BOOL used;
    int handle;
    int frameHandle;
    int timeoutMs;
    char* spec;
};
static WvPool<RequestObj> g_requests;
static WvPool<ResponseObj> g_responses;
static WvPool<FrameObj> g_frames;
static WvPool<DownloadObj> g_downloads;
static WvPool<ScriptDialogObj> g_dialogs;
static WvPool<PermissionObj> g_permissions;
static WvPool<AuthObj> g_auths;
static WvPool<CertObj> g_certs;
static WvPool<NewWindowObj> g_newwins;
static WvPool<MenuRequestObj, 32> g_menus;
static WvPool<ClientCertObj, 32> g_clientcerts;
static WvPool<BrowserConfigObj> g_bconfigs;
static WvPool<AdvancedObj> g_advanceds;
static WvPool<FormFillObj> g_formfills;
static WvPool<DeveloperDomObj> g_devdoms;
static WvPool<UserProfileObj> g_userprofiles;
static WvPool<PrintSettingsObj> g_printsettings;
static WvPool<SaveAsObj> g_saveas;
static WvPool<EnvTemplateObj> g_envtemplates;
static WvPool<LocatorObj> g_locators;

struct ObjHandle { BOOL used; int id; int type; int refs; int index; };
static ObjHandle* g_handles = nullptr;
static int g_handleCap = 0;
static int g_nextHandle = 1;
static int* g_handleHash = nullptr;
static int g_handleHashCap = 0;
static int g_handleHashUsed = 0;
static int g_handleHashTomb = 0;

static BOOL growHandles() {
    int nc = g_handleCap ? g_handleCap * 2 : 256;
    if (nc > 65536) return FALSE;
    ObjHandle* nh = (ObjHandle*)GlobalAlloc(GPTR, (SIZE_T)nc * sizeof(ObjHandle));
    if (!nh) return FALSE;
    if (g_handles) { copyBytes(nh, g_handles, (unsigned)(g_handleCap * sizeof(ObjHandle))); GlobalFree(g_handles); }
    g_handles = nh; g_handleCap = nc;
    return TRUE;
}
static unsigned handleHashKey(int id) {
    unsigned x = (unsigned)id;
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
static void handleHashInsertRaw(int id, int slot) {
    if (!g_handleHash || g_handleHashCap <= 0) return;
    int mask = g_handleHashCap - 1;
    int pos = (int)(handleHashKey(id) & (unsigned)mask);
    for (int n = 0; n < g_handleHashCap; n++) {
        int v = g_handleHash[pos];
        if (v <= 0) { g_handleHash[pos] = slot + 1; g_handleHashUsed++; return; }
        pos = (pos + 1) & mask;
    }
}
static BOOL handleHashRebuild(int ncap) {
    if (ncap < 256) ncap = 256;
    int* nh = (int*)GlobalAlloc(GPTR, (SIZE_T)ncap * sizeof(int));
    if (!nh) return FALSE;
    if (g_handleHash) GlobalFree(g_handleHash);
    g_handleHash = nh; g_handleHashCap = ncap; g_handleHashUsed = 0; g_handleHashTomb = 0;
    for (int i = 0; i < g_handleCap; i++) if (g_handles[i].used) handleHashInsertRaw(g_handles[i].id, i);
    return TRUE;
}
static BOOL handleHashInsert(int id, int slot) {
    if (!g_handleHash) { if (!handleHashRebuild(512)) return FALSE; }
    if ((g_handleHashUsed + g_handleHashTomb + 1) * 4 >= g_handleHashCap * 3) {
        if (!handleHashRebuild(g_handleHashCap * 2)) return FALSE;
    }
    int mask = g_handleHashCap - 1;
    int pos = (int)(handleHashKey(id) & (unsigned)mask);
    int firstTomb = -1;
    for (int n = 0; n < g_handleHashCap; n++) {
        int v = g_handleHash[pos];
        if (v == 0) {
            if (firstTomb >= 0) { g_handleHash[firstTomb] = slot + 1; g_handleHashTomb--; }
            else { g_handleHash[pos] = slot + 1; }
            g_handleHashUsed++;
            return TRUE;
        }
        if (v == -1 && firstTomb < 0) firstTomb = pos;
        pos = (pos + 1) & mask;
    }
    if (firstTomb >= 0) { g_handleHash[firstTomb] = slot + 1; g_handleHashTomb--; g_handleHashUsed++; return TRUE; }
    if (!handleHashRebuild(g_handleHashCap * 2)) return FALSE;
    return handleHashInsert(id, slot);
}
static int handleHashFind(int id) {
    if (!g_handleHash || g_handleHashCap <= 0) return -1;
    int mask = g_handleHashCap - 1;
    int pos = (int)(handleHashKey(id) & (unsigned)mask);
    for (int n = 0; n < g_handleHashCap; n++) {
        int v = g_handleHash[pos];
        if (v == 0) return -1;
        if (v > 0 && v - 1 < g_handleCap && g_handles[v - 1].used && g_handles[v - 1].id == id) return v - 1;
        pos = (pos + 1) & mask;
    }
    return -1;
}
static void handleHashErase(int id, int slot) {
    if (!g_handleHash || g_handleHashCap <= 0) return;
    int mask = g_handleHashCap - 1;
    int pos = (int)(handleHashKey(id) & (unsigned)mask);
    for (int n = 0; n < g_handleHashCap; n++) {
        int v = g_handleHash[pos];
        if (v == 0) return;
        if (v > 0 && v - 1 == slot) { g_handleHash[pos] = -1; g_handleHashUsed--; g_handleHashTomb++; break; }
        pos = (pos + 1) & mask;
    }
    if (g_handleHashCap > 0 && g_handleHashTomb > 64 && g_handleHashTomb * 2 > g_handleHashCap) handleHashRebuild(g_handleHashCap);
}
static int allocHandle(int type, int index) {
    int slot = -1;
    for (int i = 0; i < g_handleCap; i++) if (!g_handles[i].used) { slot = i; break; }
    if (slot < 0) {
        if (!growHandles()) return 0;
        for (int i = 0; i < g_handleCap; i++) if (!g_handles[i].used) { slot = i; break; }
        if (slot < 0) return 0;
    }
    int id = g_nextHandle++;
    if (id <= 0) { id = 1; g_nextHandle = 2; }
    g_handles[slot].used = TRUE; g_handles[slot].id = id; g_handles[slot].type = type; g_handles[slot].refs = 1; g_handles[slot].index = index;
    if (!handleHashInsert(id, slot)) { zeroBytes(&g_handles[slot], (unsigned)sizeof(ObjHandle)); return 0; }
    return id;
}
static ObjHandle* findHandle(int id) {
    if (id <= 0 || !g_handles) return nullptr;
    int slot = handleHashFind(id);
    if (slot < 0) return nullptr;
    return &g_handles[slot];
}
static RequestObj* getRequest(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_REQUEST) return nullptr;
    RequestObj* o = g_requests.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static ResponseObj* getResponse(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_RESPONSE) return nullptr;
    ResponseObj* o = g_responses.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static FrameObj* getFrame(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_FRAME) return nullptr;
    FrameObj* o = g_frames.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static DownloadObj* getDownload(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_DOWNLOAD) return nullptr;
    DownloadObj* o = g_downloads.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static ScriptDialogObj* getScriptDialog(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_SCRIPT_DIALOG) return nullptr;
    ScriptDialogObj* o = g_dialogs.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static PermissionObj* getPermission(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_PERMISSION) return nullptr;
    PermissionObj* o = g_permissions.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static AuthObj* getAuth(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_AUTH) return nullptr;
    AuthObj* o = g_auths.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static CertObj* getCert(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_CERT) return nullptr;
    CertObj* o = g_certs.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static NewWindowObj* getNewWindow(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_NEW_WINDOW) return nullptr;
    NewWindowObj* o = g_newwins.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static MenuRequestObj* getMenuRequest(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_MENU_REQUEST) return nullptr;
    MenuRequestObj* o = g_menus.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static ClientCertObj* getClientCert(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_CLIENT_CERT) return nullptr;
    ClientCertObj* o = g_clientcerts.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static BrowserConfigObj* getBrowserConfig(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_BROWSER_CONFIG) return nullptr;
    BrowserConfigObj* o = g_bconfigs.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static AdvancedObj* getAdvancedObj(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_ADVANCED) return nullptr;
    AdvancedObj* o = g_advanceds.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static int createAdvancedObj(Unit* u) {
    int i = g_advanceds.alloc(); if (i < 0) return 0;
    AdvancedObj* o = &g_advanceds[i]; zeroBytes(o, (unsigned)sizeof(AdvancedObj));
    o->used = TRUE; o->unit = u; o->valid = (u != nullptr);
    int h = allocHandle(OBJ_ADVANCED, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static void releaseHandle(int handle);
static void retainHandle(int handle);
static FormFillObj* getFormFill(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_FORM_FILL) return nullptr;
    FormFillObj* o = g_formfills.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static int createFormFillObj(FrameObj* f) {
    if (!f || !f->used || !f->handle) return 0;
    int i = g_formfills.alloc(); if (i < 0) return 0;
    FormFillObj* o = &g_formfills[i]; zeroBytes(o, (unsigned)sizeof(FormFillObj));
    o->used = TRUE; o->valid = TRUE; o->frameHandle = f->handle;
    retainHandle(f->handle);
    int h = allocHandle(OBJ_FORM_FILL, i);
    if (!h) { o->used = FALSE; releaseHandle(f->handle); return 0; }
    o->handle = h; return h;
}
static DeveloperDomObj* getDeveloperDomObj(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_DEVELOPER_DOM) return nullptr;
    DeveloperDomObj* o = g_devdoms.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static int createDeveloperDomObj(Unit* u) {
    int i = g_devdoms.alloc(); if (i < 0) return 0;
    DeveloperDomObj* o = &g_devdoms[i]; zeroBytes(o, (unsigned)sizeof(DeveloperDomObj));
    o->used = TRUE; o->unit = u; o->valid = (u != nullptr);
    int h = allocHandle(OBJ_DEVELOPER_DOM, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static UserProfileObj* getUserProfileObj(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_USER_PROFILE) return nullptr;
    UserProfileObj* o = g_userprofiles.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static int createUserProfileObj(Unit* u) {
    int i = g_userprofiles.alloc(); if (i < 0) return 0;
    UserProfileObj* o = &g_userprofiles[i]; zeroBytes(o, (unsigned)sizeof(UserProfileObj));
    o->used = TRUE; o->unit = u; o->valid = (u != nullptr);
    int h = allocHandle(OBJ_USER_PROFILE, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static PrintSettingsObj* getPrintSettingsObj(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_PRINT_SETTINGS) return nullptr;
    PrintSettingsObj* o = g_printsettings.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static int createPrintSettingsObj(ICoreWebView2PrintSettings* s) {
    int i = g_printsettings.alloc(); if (i < 0) return 0;
    PrintSettingsObj* o = &g_printsettings[i]; zeroBytes(o, (unsigned)sizeof(PrintSettingsObj));
    o->used = TRUE; o->settings = s;
    int h = allocHandle(OBJ_PRINT_SETTINGS, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static SaveAsObj* getSaveAs(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_SAVE_AS) return nullptr;
    SaveAsObj* o = g_saveas.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static int createSaveAsObj(Unit* u) {
    int i = g_saveas.alloc(); if (i < 0) return 0;
    SaveAsObj* o = &g_saveas[i]; zeroBytes(o, (unsigned)sizeof(SaveAsObj));
    o->used = TRUE; o->u = u;
    int h = allocHandle(OBJ_SAVE_AS, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static EnvTemplateObj* getEnvTemplate(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_ENV_TEMPLATE) return nullptr;
    EnvTemplateObj* o = g_envtemplates.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static int createEnvTemplateObj() {
    int i = g_envtemplates.alloc(); if (i < 0) return 0;
    EnvTemplateObj* o = &g_envtemplates[i]; zeroBytes(o, (unsigned)sizeof(EnvTemplateObj));
    o->used = TRUE; o->viewportScale = 1.0; o->geoAcc = 100.0;
    copyA(o->extraHeaders, "{}", sizeof(o->extraHeaders));
    copyA(o->permissions, "[]", sizeof(o->permissions));
    copyA(o->extensions, "[]", sizeof(o->extensions));
    int h = allocHandle(OBJ_ENV_TEMPLATE, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static LocatorObj* getLocator(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h || h->type != OBJ_LOCATOR) return nullptr;
    LocatorObj* o = g_locators.at(h->index);
    return (o && o->used) ? o : nullptr;
}
static int createLocatorObj(FrameObj* f, const char* spec, int timeoutMs) {
    if (!f || !f->used || !f->handle) return 0;
    int i = g_locators.alloc(); if (i < 0) return 0;
    LocatorObj* o = &g_locators[i]; zeroBytes(o, (unsigned)sizeof(LocatorObj));
    o->used = TRUE; o->frameHandle = f->handle; o->timeoutMs = timeoutMs > 0 ? timeoutMs : 5000;
    o->spec = dupCStrGlobal(spec ? spec : "");
    if (!o->spec) { o->used = FALSE; return 0; }
    retainHandle(f->handle);
    int h = allocHandle(OBJ_LOCATOR, i);
    if (!h) { o->used = FALSE; GlobalFree(o->spec); o->spec = nullptr; releaseHandle(f->handle); return 0; }
    o->handle = h; return h;
}
static void relRequest(int idx) {
    RequestObj* r = g_requests.at(idx); if (!r) return;
    if (r->postData) { GlobalFree(r->postData); r->postData = nullptr; }
    if (r->wrArgs) { r->wrArgs->Release(); r->wrArgs = nullptr; }
    if (r->wrReq) { r->wrReq->Release(); r->wrReq = nullptr; }
    if (r->deferral) { r->deferral->Release(); r->deferral = nullptr; }
    if (r->env) { r->env->Release(); r->env = nullptr; }
    zeroBytes(r, (unsigned)sizeof(RequestObj));
}
static void relResponse(int idx) {
    ResponseObj* r = g_responses.at(idx); if (!r) return;
    if (r->body) { GlobalFree(r->body); r->body = nullptr; }
    if (r->wrView) { r->wrView->Release(); r->wrView = nullptr; }
    zeroBytes(r, (unsigned)sizeof(ResponseObj));
}
static void relFrame(int idx) {
    FrameObj* f = g_frames.at(idx); if (!f) return;
    if (f->pendingReqHandle) { releaseHandle(f->pendingReqHandle); f->pendingReqHandle = 0; }
    if (f->frame) { f->frame->Release(); f->frame = nullptr; }
    zeroBytes(f, (unsigned)sizeof(FrameObj));
}
static void relDownload(int idx) { DownloadObj* o = g_downloads.at(idx); if (!o) return; if (o->op) { o->op->Release(); o->op = nullptr; } zeroBytes(o, (unsigned)sizeof(DownloadObj)); }
static void relDialog(int idx) { ScriptDialogObj* o = g_dialogs.at(idx); if (o) zeroBytes(o, (unsigned)sizeof(ScriptDialogObj)); }
static void relPermission(int idx) { PermissionObj* o = g_permissions.at(idx); if (o) zeroBytes(o, (unsigned)sizeof(PermissionObj)); }
static void relAuth(int idx) { AuthObj* o = g_auths.at(idx); if (o) zeroBytes(o, (unsigned)sizeof(AuthObj)); }
static void relCert(int idx) { CertObj* o = g_certs.at(idx); if (o) zeroBytes(o, (unsigned)sizeof(CertObj)); }
static void relNewWindow(int idx) { NewWindowObj* o = g_newwins.at(idx); if (o) zeroBytes(o, (unsigned)sizeof(NewWindowObj)); }
static void relMenu(int idx) { MenuRequestObj* o = g_menus.at(idx); if (!o) return; if (o->items) { o->items->Release(); o->items = nullptr; } zeroBytes(o, (unsigned)sizeof(MenuRequestObj)); }
static void relClientCert(int idx) { ClientCertObj* o = g_clientcerts.at(idx); if (!o) return; if (o->certs) { o->certs->Release(); o->certs = nullptr; } zeroBytes(o, (unsigned)sizeof(ClientCertObj)); }
static void relBrowserConfig(int idx) { BrowserConfigObj* o = g_bconfigs.at(idx); if (o) zeroBytes(o, (unsigned)sizeof(BrowserConfigObj)); }
static void relAdvanced(int idx) { AdvancedObj* o = g_advanceds.at(idx); if (o) zeroBytes(o, (unsigned)sizeof(AdvancedObj)); }
static void relFormFill(int idx) { FormFillObj* o = g_formfills.at(idx); if (!o) return; int fh = o->frameHandle; zeroBytes(o, (unsigned)sizeof(FormFillObj)); if (fh) releaseHandle(fh); }
static void relDevDom(int idx) { DeveloperDomObj* o = g_devdoms.at(idx); if (o) zeroBytes(o, (unsigned)sizeof(DeveloperDomObj)); }
static void relWebMap(int idx) { webMapReleaseIndex(idx); }
static void relWebList(int idx) { webListReleaseIndex(idx); }
static void relUserProfile(int idx) { UserProfileObj* o = g_userprofiles.at(idx); if (o) zeroBytes(o, (unsigned)sizeof(UserProfileObj)); }
static void relPrintSettings(int idx) { PrintSettingsObj* ps = g_printsettings.at(idx); if (!ps) return; if (ps->settings) { ps->settings->Release(); ps->settings = nullptr; } zeroBytes(ps, (unsigned)sizeof(PrintSettingsObj)); }
static void relSaveAs(int idx) { SaveAsObj* o = g_saveas.at(idx); if (o) zeroBytes(o, (unsigned)sizeof(SaveAsObj)); }
static void relEnvTemplate(int idx) { EnvTemplateObj* o = g_envtemplates.at(idx); if (o) zeroBytes(o, (unsigned)sizeof(EnvTemplateObj)); }
static void relLocator(int idx) { LocatorObj* o = g_locators.at(idx); if (!o) return; int fh = o->frameHandle; char* sp = o->spec; zeroBytes(o, (unsigned)sizeof(LocatorObj)); if (sp) GlobalFree(sp); if (fh) releaseHandle(fh); }
typedef void (*WvReleaseFn)(int idx);
static const WvReleaseFn kObjReleasers[] = {
    nullptr, relRequest, relResponse, relFrame, relDownload, relDialog, relPermission, relAuth, relCert,
    relNewWindow, relMenu, relClientCert, relBrowserConfig, relAdvanced, relFormFill, relDevDom,
    relWebMap, relWebList, relUserProfile, relPrintSettings, relSaveAs, relEnvTemplate, relLocator
};
static void releaseHandle(int handle) {
    ObjHandle* h = findHandle(handle);
    if (!h) return;
    h->refs--;
    if (h->refs > 0) return;
    int type = h->type, idx = h->index, id = h->id;
    int slot = (int)(h - g_handles);
    handleHashErase(id, slot);
    zeroBytes(h, (unsigned)sizeof(ObjHandle));
    if (type > 0 && type < (int)(sizeof(kObjReleasers) / sizeof(kObjReleasers[0])) && kObjReleasers[type]) kObjReleasers[type](idx);
}
static void retainHandle(int handle) { ObjHandle* h = findHandle(handle); if (h) h->refs++; }

static int createRequestObj(Unit* u, int kind) {
    int i = g_requests.alloc(); if (i < 0) return 0;
    RequestObj* r = &g_requests[i];
    zeroBytes(r, (unsigned)sizeof(RequestObj));
    r->used = TRUE; r->kind = kind; r->unit = u;
    int h = allocHandle(OBJ_REQUEST, i);
    if (!h) { r->used = FALSE; return 0; }
    r->handle = h;
    return h;
}
static int createResponseObj() {
    int i = g_responses.alloc(); if (i < 0) return 0;
    ResponseObj* r = &g_responses[i];
    zeroBytes(r, (unsigned)sizeof(ResponseObj));
    r->used = TRUE; r->status = 200; copyA(r->statusText, "OK", 128); copyA(r->mime, "text/plain", 128);
    int h = allocHandle(OBJ_RESPONSE, i);
    if (!h) { r->used = FALSE; return 0; }
    r->id = h;
    r->handle = h;
    return h;
}
static int createChildFrameObj(Unit* u, ICoreWebView2Frame* frame) {
    if (!u || !frame) return 0;
    int i = g_frames.alloc(); if (i < 0) return 0;
    FrameObj* f = &g_frames[i];
    zeroBytes(f, (unsigned)sizeof(FrameObj));
    f->used = TRUE; f->u = u; f->frame = frame; frame->AddRef();
    LPWSTR nm = nullptr;
    if (SUCCEEDED(frame->get_Name(&nm)) && nm) { char* s = wideDup(nm); if (s) { copyA(f->name, s, 256); GlobalFree(s); } CoTaskMemFree(nm); }
    int h = allocHandle(OBJ_FRAME, i);
    if (!h) { f->used = FALSE; if (f->frame) { f->frame->Release(); f->frame = nullptr; } return 0; }
    f->handle = h;
    return h;
}
static int wvMainFrameHandle(Unit* u) {
    if (!u) return 0;
    if (u->mainFrameHandle && getFrame(u->mainFrameHandle)) return u->mainFrameHandle;
    int i = g_frames.alloc(); if (i < 0) return 0;
    FrameObj* f = &g_frames[i];
    zeroBytes(f, (unsigned)sizeof(FrameObj));
    f->used = TRUE; f->isMain = TRUE; f->u = u; copyA(f->name, "main", 256);
    int h = allocHandle(OBJ_FRAME, i);
    if (!h) { f->used = FALSE; return 0; }
    f->handle = h; u->mainFrameHandle = h;
    return h;
}
static int createDownloadObj(Unit* u) {
    int i = g_downloads.alloc(); if (i < 0) return 0;
    DownloadObj* o = &g_downloads[i]; zeroBytes(o, (unsigned)sizeof(DownloadObj));
    o->used = TRUE; o->u = u;
    int h = allocHandle(OBJ_DOWNLOAD, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static int createScriptDialogObj(Unit* u) {
    int i = g_dialogs.alloc(); if (i < 0) return 0;
    ScriptDialogObj* o = &g_dialogs[i]; zeroBytes(o, (unsigned)sizeof(ScriptDialogObj));
    o->used = TRUE; o->u = u;
    int h = allocHandle(OBJ_SCRIPT_DIALOG, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static int createPermissionObj(Unit* u) {
    int i = g_permissions.alloc(); if (i < 0) return 0;
    PermissionObj* o = &g_permissions[i]; zeroBytes(o, (unsigned)sizeof(PermissionObj));
    o->used = TRUE; o->u = u;
    int h = allocHandle(OBJ_PERMISSION, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static int createAuthObj(Unit* u) {
    int i = g_auths.alloc(); if (i < 0) return 0;
    AuthObj* o = &g_auths[i]; zeroBytes(o, (unsigned)sizeof(AuthObj));
    o->used = TRUE; o->u = u;
    int h = allocHandle(OBJ_AUTH, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static int createCertObj(Unit* u) {
    int i = g_certs.alloc(); if (i < 0) return 0;
    CertObj* o = &g_certs[i]; zeroBytes(o, (unsigned)sizeof(CertObj));
    o->used = TRUE; o->u = u;
    int h = allocHandle(OBJ_CERT, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static int createNewWindowObj(Unit* u) {
    int i = g_newwins.alloc(); if (i < 0) return 0;
    NewWindowObj* o = &g_newwins[i]; zeroBytes(o, (unsigned)sizeof(NewWindowObj));
    o->used = TRUE; o->u = u;
    int h = allocHandle(OBJ_NEW_WINDOW, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static int createMenuRequestObj(Unit* u) {
    int i = g_menus.alloc(); if (i < 0) return 0;
    MenuRequestObj* o = &g_menus[i]; zeroBytes(o, (unsigned)sizeof(MenuRequestObj));
    o->used = TRUE; o->u = u;
    int h = allocHandle(OBJ_MENU_REQUEST, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static int createClientCertObj(Unit* u) {
    int i = g_clientcerts.alloc(); if (i < 0) return 0;
    ClientCertObj* o = &g_clientcerts[i]; zeroBytes(o, (unsigned)sizeof(ClientCertObj));
    o->used = TRUE; o->u = u; o->selectedIndex = -1;
    int h = allocHandle(OBJ_CLIENT_CERT, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static void browserConfigDefaults(BrowserConfigObj* o) {
    if (!o) return;
    o->cacheMode = 0;
    o->cacheDir[0] = 0;
    o->args[0] = 0;
    o->profileName[0] = 0;
    o->userTag[0] = 0;
    o->extraData[0] = 0;
    o->disableCache = FALSE;
    o->zoom = 100;
    o->muted = FALSE;
    o->userAgent[0] = 0;
    o->ctxMenu = TRUE;
    o->devtools = TRUE;
    o->zoomCtl = TRUE;
    o->statusBar = FALSE;
    o->scriptDialogs = TRUE;
    copyA(o->newWinMode, "当前窗口打开", sizeof(o->newWinMode));
    o->downloadDir[0] = 0;
    o->browserAccel = TRUE;
    o->passwordAutosave = TRUE;
    o->autofill = TRUE;
    o->pinchZoom = TRUE;
    o->swipeNav = TRUE;
    o->reputation = TRUE;
    o->nonClient = FALSE;
    o->hiddenPdfToolbar = 0;
}
static int createBrowserConfigObj(Unit* u) {
    int i = g_bconfigs.alloc(); if (i < 0) return 0;
    BrowserConfigObj* o = &g_bconfigs[i]; zeroBytes(o, (unsigned)sizeof(BrowserConfigObj));
    o->used = TRUE; o->unit = u; browserConfigDefaults(o);
    int h = allocHandle(OBJ_BROWSER_CONFIG, i);
    if (!h) { o->used = FALSE; return 0; }
    o->handle = h; return h;
}
static void releaseUnitOwnedObjects(Unit* u) {
    if (!u) return;
    for (int i = 0; i < g_frames.cap(); i++) { FrameObj* o = g_frames.at(i); if (o && o->used && o->u == u && o->handle) releaseHandle(o->handle); }
    u->mainFrameHandle = 0;
    for (int i = 0; i < g_downloads.cap(); i++) { DownloadObj* o = g_downloads.at(i); if (o && o->used && o->u == u && o->handle) releaseHandle(o->handle); }
    for (int i = 0; i < g_dialogs.cap(); i++) { ScriptDialogObj* o = g_dialogs.at(i); if (o && o->used && o->u == u && o->handle) releaseHandle(o->handle); }
    for (int i = 0; i < g_permissions.cap(); i++) { PermissionObj* o = g_permissions.at(i); if (o && o->used && o->u == u && o->handle) releaseHandle(o->handle); }
    for (int i = 0; i < g_auths.cap(); i++) { AuthObj* o = g_auths.at(i); if (o && o->used && o->u == u && o->handle) releaseHandle(o->handle); }
    for (int i = 0; i < g_certs.cap(); i++) { CertObj* o = g_certs.at(i); if (o && o->used && o->u == u && o->handle) releaseHandle(o->handle); }
    for (int i = 0; i < g_newwins.cap(); i++) { NewWindowObj* o = g_newwins.at(i); if (o && o->used && o->u == u && o->handle) releaseHandle(o->handle); }
    for (int i = 0; i < g_menus.cap(); i++) { MenuRequestObj* o = g_menus.at(i); if (o && o->used && o->u == u && o->handle) releaseHandle(o->handle); }
    for (int i = 0; i < g_clientcerts.cap(); i++) { ClientCertObj* o = g_clientcerts.at(i); if (o && o->used && o->u == u && o->handle) releaseHandle(o->handle); }
}

// ---------------------------------------------------------------------------
// header utilities ("Name: Value\r\n" storage)
// ---------------------------------------------------------------------------
static BOOL strEqI(const char* a, const char* b) {
    if (!a || !b) return FALSE;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return FALSE;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}
static void headersFromRequest(ICoreWebView2HttpRequestHeaders* h, char* out, int cap) {
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!h) return;
    ICoreWebView2HttpHeadersCollectionIterator* it = nullptr;
    if (FAILED(h->GetIterator(&it)) || !it) return;
    BOOL has = FALSE; it->get_HasCurrentHeader(&has);
    while (has) {
        LPWSTR n = nullptr, v = nullptr;
        if (SUCCEEDED(it->GetCurrentHeader(&n, &v))) {
            char nb[256], vb[2048];
            w2u(n ? n : L"", nb, sizeof(nb)); w2u(v ? v : L"", vb, sizeof(vb));
            catA(out, nb, cap); catA(out, ": ", cap); catA(out, vb, cap); catA(out, "\r\n", cap);
            if (n) CoTaskMemFree(n); if (v) CoTaskMemFree(v);
        }
        BOOL moved = FALSE; it->MoveNext(&moved); has = moved;
    }
    it->Release();
}
static void headersFromResponse(ICoreWebView2HttpResponseHeaders* h, char* out, int cap) {
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!h) return;
    ICoreWebView2HttpHeadersCollectionIterator* it = nullptr;
    if (FAILED(h->GetIterator(&it)) || !it) return;
    BOOL has = FALSE; it->get_HasCurrentHeader(&has);
    while (has) {
        LPWSTR n = nullptr, v = nullptr;
        if (SUCCEEDED(it->GetCurrentHeader(&n, &v))) {
            char nb[256], vb[2048];
            w2u(n ? n : L"", nb, sizeof(nb)); w2u(v ? v : L"", vb, sizeof(vb));
            catA(out, nb, cap); catA(out, ": ", cap); catA(out, vb, cap); catA(out, "\r\n", cap);
            if (n) CoTaskMemFree(n); if (v) CoTaskMemFree(v);
        }
        BOOL moved = FALSE; it->MoveNext(&moved); has = moved;
    }
    it->Release();
}
static void headerLineBounds(const char* p, const char** le, const char** next) {
    const char* q = p;
    while (*q && *q != '\r' && *q != '\n') q++;
    *le = q;
    while (*q == '\r' || *q == '\n') q++;
    *next = q;
}
static BOOL headerGetValue(const char* lines, const char* name, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!lines || !name) return FALSE;
    int nl = cLenA(name);
    const char* p = lines;
    while (*p) {
        const char* le, *next; headerLineBounds(p, &le, &next);
        if (le - p > nl && p[nl] == ':') {
            BOOL same = TRUE;
            for (int i = 0; i < nl; i++) {
                char a = p[i], b = name[i];
                if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
                if (a != b) { same = FALSE; break; }
            }
            if (same) {
                const char* v = p + nl + 1;
                while (v < le && (*v == ' ' || *v == '\t')) v++;
                int len = (int)(le - v); if (len >= cap) len = cap - 1;
                if (out && cap > 0) { for (int i = 0; i < len; i++) out[i] = v[i]; out[len] = 0; }
                return TRUE;
            }
        }
        p = next;
    }
    return FALSE;
}
static void headerSetValue(char* lines, int cap, const char* name, const char* value) {
    if (!lines || cap <= 0 || !name || !value) return;
    SB sb; sbInit(&sb);
    const char* p = lines;
    int nl = cLenA(name);
    while (*p) {
        const char* le, *next; headerLineBounds(p, &le, &next);
        BOOL skip = FALSE;
        if (le - p > nl && p[nl] == ':') {
            skip = TRUE;
            for (int i = 0; i < nl; i++) {
                char a = p[i], b = name[i];
                if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
                if (a != b) { skip = FALSE; break; }
            }
        }
        if (!skip) { sbAppN(&sb, p, (int)(next - p)); }
        p = next;
    }
    sbApp(&sb, name); sbApp(&sb, ": "); sbApp(&sb, value); sbApp(&sb, "\r\n");
    copyA(lines, sb.p ? sb.p : "", cap);
    sbFree(&sb);
}
static void headerRemoveValue(char* lines, int cap, const char* name) {
    if (!lines || cap <= 0 || !name) return;
    SB sb; sbInit(&sb);
    const char* p = lines;
    int nl = cLenA(name);
    while (*p) {
        const char* le, *next; headerLineBounds(p, &le, &next);
        BOOL skip = FALSE;
        if (le - p > nl && p[nl] == ':') {
            skip = TRUE;
            for (int i = 0; i < nl; i++) {
                char a = p[i], b = name[i];
                if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
                if (a != b) { skip = FALSE; break; }
            }
        }
        if (!skip) sbAppN(&sb, p, (int)(next - p));
        p = next;
    }
    copyA(lines, sb.p ? sb.p : "", cap);
    sbFree(&sb);
}
static void headersToJsonText(const char* lines, char* out, int cap) {
    if (!out || cap <= 0) return;
    SB sb; sbInit(&sb);
    sbCh(&sb, '{');
    BOOL first = TRUE;
    const char* p = lines ? lines : "";
    while (*p) {
        const char* le, *next; headerLineBounds(p, &le, &next);
        const char* colon = p; while (colon < le && *colon != ':') colon++;
        if (colon < le) {
            char name[256], val[2048];
            int nl = (int)(colon - p); if (nl > 255) nl = 255;
            for (int i = 0; i < nl; i++) name[i] = p[i]; name[nl] = 0;
            const char* v = colon + 1; while (v < le && (*v == ' ' || *v == '\t')) v++;
            int vl = (int)(le - v); if (vl > 2047) vl = 2047;
            for (int i = 0; i < vl; i++) val[i] = v[i]; val[vl] = 0;
            if (!first) sbCh(&sb, ','); first = FALSE;
            sbCh(&sb, '"'); sbJsonEsc(&sb, name); sbApp(&sb, "\":\""); sbJsonEsc(&sb, val); sbCh(&sb, '"');
        }
        p = next;
    }
    sbCh(&sb, '}');
    copyA(out, sb.p ? sb.p : "{}", cap);
    sbFree(&sb);
}
static int readStreamAlloc(IStream* st, char** out, int* outLen, int maxCap) {
    if (out) *out = nullptr;
    if (outLen) *outLen = 0;
    if (!st || !out || !outLen) return 0;
    if (maxCap <= 0 || maxCap > 64 * 1024 * 1024) maxCap = 16 * 1024 * 1024;
    LARGE_INTEGER zero; zero.QuadPart = 0;
    st->Seek(zero, STREAM_SEEK_SET, nullptr);
    int cap = 8192, total = 0;
    char* buf = (char*)GlobalAlloc(GPTR, (SIZE_T)cap + 1);
    if (!buf) return 0;
    while (total < maxCap) {
        if (cap - total < 4096) {
            int nc = cap * 2;
            if (nc > maxCap + 1) nc = maxCap + 1;
            if (nc <= cap) break;
            char* nb = (char*)GlobalAlloc(GPTR, (SIZE_T)nc);
            if (!nb) break;
            if (total > 0) copyBytes(nb, buf, (unsigned)total);
            GlobalFree(buf);
            buf = nb; cap = nc;
        }
        ULONG n = 0;
        ULONG want = (ULONG)(cap - 1 - total);
        if (want > 65536) want = 65536;
        if (FAILED(st->Read(buf + total, want, &n)) || n == 0) break;
        total += (int)n;
        if (total > maxCap) { total = maxCap; break; }
    }
    buf[total] = 0;
    *out = buf; *outLen = total;
    return total;
}
static int readStreamAll(IStream* st, char* out, int cap) {
    if (out && cap > 0) out[0] = 0;
    if (!st || !out || cap <= 0) return 0;
    LARGE_INTEGER zero; zero.QuadPart = 0;
    st->Seek(zero, STREAM_SEEK_SET, nullptr);
    int total = 0;
    while (total < cap - 1) {
        ULONG n = 0;
        if (FAILED(st->Read(out + total, (ULONG)(cap - 1 - total), &n)) || n == 0) break;
        total += (int)n;
    }
    out[total] = 0;
    return total;
}
static void responseStoreBody(ResponseObj* r, const char* data, int len) {
    if (!r) return;
    if (r->body) { GlobalFree(r->body); r->body = nullptr; r->bodyLen = 0; }
    if (!data || len <= 0) return;
    r->body = (char*)GlobalAlloc(GPTR, (SIZE_T)(len + 1));
    if (r->body) { copyBytes(r->body, data, (unsigned)len); r->body[len] = 0; r->bodyLen = len; }
}

static void requestApplyNative(RequestObj* r) {
    if (!r || !r->wrReq) return;
    if (r->url[0]) {
        wchar_t* w = utf8Dup(r->url); if (w) { r->wrReq->put_Uri(w); GlobalFree(w); }
    }
    if (r->method[0]) {
        wchar_t* w = utf8Dup(r->method); if (w) { r->wrReq->put_Method(w); GlobalFree(w); }
    }
    ICoreWebView2HttpRequestHeaders* hh = nullptr;
    if (SUCCEEDED(r->wrReq->get_Headers(&hh)) && hh) {
        const char* p = r->headers;
        while (*p) {
            const char* le, *next; headerLineBounds(p, &le, &next);
            const char* colon = p; while (colon < le && *colon != ':') colon++;
            if (colon < le) {
                char name[256], val[2048];
                int nl = (int)(colon - p); if (nl > 255) nl = 255;
                for (int i = 0; i < nl; i++) name[i] = p[i]; name[nl] = 0;
                const char* v = colon + 1; while (v < le && (*v == ' ' || *v == '\t')) v++;
                int vl = (int)(le - v); if (vl > 2047) vl = 2047;
                for (int i = 0; i < vl; i++) val[i] = v[i]; val[vl] = 0;
                wchar_t* wn = utf8Dup(name); wchar_t* wv = utf8Dup(val);
                if (wn && wv) hh->SetHeader(wn, wv);
                if (wn) GlobalFree(wn); if (wv) GlobalFree(wv);
            }
            p = next;
        }
        hh->Release();
    }
}

// navigation request correlation helpers (Unit.navIds/navHandles)
static void navMapAdd(Unit* u, long long id, int handle) {
    if (!u || !handle) return;
    if (u->navIdCount >= 8) {
        if (u->navHandles[0]) releaseHandle(u->navHandles[0]);
        for (int i = 1; i < 8; i++) { u->navIds[i - 1] = u->navIds[i]; u->navHandles[i - 1] = u->navHandles[i]; }
        u->navIdCount = 7;
    }
    u->navIds[u->navIdCount] = id;
    u->navHandles[u->navIdCount] = handle;
    u->navIdCount++;
}
static int navMapTake(Unit* u, long long id, BOOL anyIfMissing) {
    if (!u) return 0;
    for (int i = 0; i < u->navIdCount; i++) {
        if (u->navIds[i] == id) {
            int h = u->navHandles[i];
            for (int j = i + 1; j < u->navIdCount; j++) { u->navIds[j - 1] = u->navIds[j]; u->navHandles[j - 1] = u->navHandles[j]; }
            u->navIdCount--;
            return h;
        }
    }
    if (anyIfMissing && u->navIdCount > 0) {
        int h = u->navHandles[0];
        for (int j = 1; j < u->navIdCount; j++) { u->navIds[j - 1] = u->navIds[j]; u->navHandles[j - 1] = u->navHandles[j]; }
        u->navIdCount--;
        return h;
    }
    return 0;
}
static void navMapClear(Unit* u) {
    if (!u) return;
    for (int i = 0; i < u->navIdCount; i++) if (u->navHandles[i]) releaseHandle(u->navHandles[i]);
    u->navIdCount = 0;
}

static void requestSetPostBytes(RequestObj* r, const char* data, int len) {
    if (!r) return;
    if (len < 0) len = 0;
    if (r->postData) { GlobalFree(r->postData); r->postData = nullptr; r->postLen = 0; }
    if (!data || len <= 0) {
        if (r->wrReq) r->wrReq->put_Content(nullptr);
        return;
    }
    char* buf = (char*)GlobalAlloc(GPTR, (SIZE_T)len + 1);
    if (!buf) return;
    copyBytes(buf, data, (unsigned)len);
    buf[len] = 0;
    r->postData = buf; r->postLen = len;
    if (r->wrReq) {
        HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)len);
        if (hg) {
            void* p = GlobalLock(hg); if (p) { copyBytes(p, buf, (unsigned)len); GlobalUnlock(hg); }
            IStream* st = nullptr;
            if (SUCCEEDED(CreateStreamOnHGlobal(hg, TRUE, &st)) && st) {
                r->wrReq->put_Content(st);
                st->Release();
            } else GlobalFree(hg);
        }
    }
}
static void requestSetPostData(RequestObj* r, const char* data) {
    if (!r) return;
    requestSetPostBytes(r, data, data ? cLenA(data) : 0);
}
