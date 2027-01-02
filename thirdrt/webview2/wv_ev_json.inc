// auto-split from wv_events.inc v4.10
// ---------------------------------------------------------------------------
// JSON helpers for CDP / menu / client certificate
// ---------------------------------------------------------------------------
static void sbAppJsonInt(SB* sb, long long v) { char b[32]; wsprintfA(b, "%I64d", v); sbApp(sb, b); }

static void fireBrowserText3(Unit* u, int evt, const char* a, const char* b, const char* c) {
    uintptr_t objs[4] = { (uintptr_t)u, 0, 0, 0 }; int kinds[4] = { 3, 0, 0, 0 };
    const char* t[4] = { nullptr, a, b, c };
    fireEventHookEx(u, evt, 4, t, nullptr, kinds, objs, nullptr, nullptr);
}
static void fireBrowserText2Int(Unit* u, int evt, const char* a, const char* b, long long n) {
    uintptr_t objs[4] = { (uintptr_t)u, 0, 0, 0 }; int kinds[4] = { 3, 0, 0, 1 };
    const char* t[4] = { nullptr, a, b, nullptr }; long long nums[4] = { 0, 0, 0, n };
    fireEventHookEx(u, evt, 4, t, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserText3Int(Unit* u, int evt, const char* a, const char* b, const char* c, long long n) {
    uintptr_t objs[5] = { (uintptr_t)u, 0, 0, 0, 0 }; int kinds[5] = { 3, 0, 0, 0, 1 };
    const char* t[5] = { nullptr, a, b, c, nullptr }; long long nums[5] = { 0, 0, 0, 0, n };
    fireEventHookEx(u, evt, 5, t, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserText4Int(Unit* u, int evt, const char* a, const char* b, const char* c, const char* d, long long n) {
    uintptr_t objs[6] = { (uintptr_t)u, 0, 0, 0, 0, 0 }; int kinds[6] = { 3, 0, 0, 0, 0, 1 };
    const char* t[6] = { nullptr, a, b, c, d, nullptr }; long long nums[6] = { 0, 0, 0, 0, 0, n };
    fireEventHookEx(u, evt, 6, t, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserText2Bool(Unit* u, int evt, const char* a, const char* b, BOOL v) {
    uintptr_t objs[4] = { (uintptr_t)u, 0, 0, 0 }; int kinds[4] = { 3, 0, 0, 2 };
    const char* t[4] = { nullptr, a, b, nullptr }; long long nums[4] = { 0, 0, 0, v ? 1 : 0 };
    fireEventHookEx(u, evt, 4, t, nums, kinds, objs, nullptr, nullptr);
}
static void fireBrowserText4Bool(Unit* u, int evt, const char* a, const char* b, const char* c, const char* d, BOOL v) {
    uintptr_t objs[6] = { (uintptr_t)u, 0, 0, 0, 0, 0 }; int kinds[6] = { 3, 0, 0, 0, 0, 2 };
    const char* t[6] = { nullptr, a, b, c, d, nullptr }; long long nums[6] = { 0, 0, 0, 0, 0, v ? 1 : 0 };
    fireEventHookEx(u, evt, 6, t, nums, kinds, objs, nullptr, nullptr);
}

