// webview2: Edge WebView2 browser component support library for OpenEasy/EasyLens.
// Copyright (c) 2026-2027 winxp001 (EasyWebView2 Author, QQ: 182325228)
// Contributed to OpenEasy (thirdrt) under MPL-2.0. The standalone EasyWebView2 project is also available under MIT.
// Standalone build is CRT-free; the OpenEasy thirdrt build embeds WebView2LoaderStatic + static CRT.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <commdlg.h>
#include <shlobj.h>
#include <new>
#include "WebView2.h"
#include "edk/abi.hpp"
#include "webview2_meta.inc"
#include "webview2_version.inc"

using namespace edk::abi;

#ifndef WEBVIEW2_STATIC_LOADER
extern "C" int __cdecl memcmp(const void* a, const void* b, size_t n) {
    const unsigned char* x = (const unsigned char*)a; const unsigned char* y = (const unsigned char*)b;
    for (size_t i = 0; i < n; i++) { if (x[i] != y[i]) return (int)x[i] - (int)y[i]; }
    return 0;
}
extern "C" void* __cdecl memcpy(void* d, const void* s, size_t n) {
    unsigned char* dd = (unsigned char*)d; const unsigned char* ss = (const unsigned char*)s;
    for (size_t i = 0; i < n; i++) dd[i] = ss[i];
    return d;
}
extern "C" int __cdecl _purecall(void) { return 0; }
extern "C" int _fltused = 0;

#endif

#include "wv_base.inc"
#include "wv_objects.inc"
#include "wv_webview.inc"
#include "wv_collections.inc"
#include "wv_com.inc"
#include "wv_events.inc"
#include "wv_callctx.inc"
#include "wv_resource.inc"
#include "wv_tasks.inc"
#include "wv_advanced.inc"
#include "wv_commands.inc"
#include "wv_taskq.inc"

static_assert(sizeof(edk::abi::mdata_inf) == (sizeof(void*) == 8 ? 20u : 12u), "mdata_inf ABI layout mismatch");
static_assert(sizeof(edk::abi::arg_info) == (sizeof(void*) == 8 ? 40u : 24u), "arg_info ABI layout mismatch");
static_assert(sizeof(edk::abi::cmd_info) == (sizeof(void*) == 8 ? 56u : 36u), "cmd_info ABI layout mismatch");
static_assert(sizeof(edk::abi::lib_info) == (sizeof(void*) == 8 ? 264u : 144u), "lib_info ABI layout mismatch");
