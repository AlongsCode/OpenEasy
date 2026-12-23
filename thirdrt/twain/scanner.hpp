#pragma once
#include "vendor/twain.h"
#include <algorithm>
#include <cmath>
#include <cstring>
namespace twain_native {
// Classic DSM native DIB transfers. A session owns all transitions up to state 3.
struct Manager {
    HMODULE module{};
    DSMENTRYPROC entry{};
    TW_IDENTITY app{};
    HWND owner{};
    std::vector<TW_IDENTITY> sources;
    ~Manager() { close(); }
    void close() {
        if (entry)
            entry(&app, nullptr, DG_CONTROL, DAT_PARENT, MSG_CLOSEDSM, &owner);
        entry = nullptr;
        sources.clear();
        if (module)
            FreeLibrary(std::exchange(module, nullptr));
    }
    bool open(HWND hwnd) {
        if (entry)
            return true;
        owner = hwnd;
        module = LoadLibraryExW(L"TWAINDSM.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
#ifndef _WIN64
        if (!module) {
            wchar_t path[MAX_PATH]{};
            auto n = GetWindowsDirectoryW(path, MAX_PATH);
            if (n && n < MAX_PATH)
                module = LoadLibraryExW((std::wstring(path) + L"\\twain_32.dll").c_str(), nullptr,
                                        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        }
#endif
        if (!module)
            return false;
        auto proc = (DSMENTRYPROC)GetProcAddress(module, "DSM_Entry");
        app = {};
        app.Version.MajorNum = 1;
        app.Version.Language = TWLG_USA;
        app.Version.Country = TWCY_USA;
        app.ProtocolMajor = 1;
        app.ProtocolMinor = 9;
        app.SupportedGroups = DG_CONTROL | DG_IMAGE;
        strcpy_s(app.Manufacturer, "OpenEasyCore");
        strcpy_s(app.ProductFamily, "Easy");
        strcpy_s(app.ProductName, "Easy TWAIN");
        if (!proc || proc(&app, nullptr, DG_CONTROL, DAT_PARENT, MSG_OPENDSM, &owner) != TWRC_SUCCESS) {
            close();
            return false;
        }
        entry = proc;
        TW_IDENTITY ds{};
        for (auto r = entry(&app, nullptr, DG_CONTROL, DAT_IDENTITY, MSG_GETFIRST, &ds);
             r == TWRC_SUCCESS && sources.size() < 512;
             r = entry(&app, nullptr, DG_CONTROL, DAT_IDENTITY, MSG_GETNEXT, &ds))
            sources.push_back(ds);
        return true;
    }
    int select(bool useDefault, int n) {
        if (!entry)
            return -1;
        if (!useDefault && n > 0)
            return n <= (int)sources.size() ? n : -1;
        TW_IDENTITY ds{};
        auto ret =
            entry(&app, nullptr, DG_CONTROL, DAT_IDENTITY, useDefault ? MSG_GETDEFAULT : MSG_USERSELECT, &ds);
        if (ret != TWRC_SUCCESS)
            return ret == TWRC_CANCEL ? 0 : -1;
        for (size_t i = 0; i < sources.size(); ++i)
            if (!strncmp(ds.ProductName, sources[i].ProductName, sizeof(ds.ProductName)))
                return int(i + 1);
        sources.push_back(ds);
        return int(sources.size());
    }
    static TW_FIX32 fix(double x) {
        x = std::isfinite(x) ? std::clamp(x, -32767., 32767.) : 0.;
        auto v = (int)std::round(x * 65536.);
        return {TW_INT16(v >> 16), TW_UINT16(v & 65535)};
    }
    edk::bytes scan(int n, bool show, const std::vector<Field> &p) {
        if (!entry || n <= 0 || n > int(sources.size()))
            return {};
        TW_IDENTITY ds = sources[n - 1];
        if (entry(&app, nullptr, DG_CONTROL, DAT_IDENTITY, MSG_OPENDS, &ds) != TWRC_SUCCESS)
            return {};
        TW_USERINTERFACE ui{TW_BOOL(show), TRUE, owner};
        struct Cleanup {
            Manager &m;
            TW_IDENTITY &ds;
            TW_USERINTERFACE &ui;
            bool enabled = false;
            ~Cleanup() {
                if (enabled)
                    m.entry(&m.app, &ds, DG_CONTROL, DAT_USERINTERFACE, MSG_DISABLEDS, &ui);
                m.entry(&m.app, nullptr, DG_CONTROL, DAT_IDENTITY, MSG_CLOSEDS, &ds);
            }
        } cleanup{*this, ds, ui};
        auto cap = [&](TW_UINT16 code, TW_UINT16 type, TW_UINT32 val) {
            auto h = GlobalAlloc(GHND, sizeof(TW_ONEVALUE));
            if (!h)
                return;
            if (auto ptr = (TW_ONEVALUE *)GlobalLock(h)) {
                ptr->ItemType = type;
                ptr->Item = val;
                GlobalUnlock(h);
                TW_CAPABILITY c{code, TWON_ONEVALUE, h};
                entry(&app, &ds, DG_CONTROL, DAT_CAPABILITY, MSG_SET, &c);
            }
            GlobalFree(h);
        };
        cap(ICAP_XFERMECH, TWTY_UINT16, TWSX_NATIVE);
        cap(CAP_XFERCOUNT, TWTY_INT16, 1);
        if (auto v = std::get<int>(p[12]); v >= 0 && v <= 8)
            cap(ICAP_PIXELTYPE, TWTY_UINT16, v);
        for (auto [idx, code] : {std::pair{13, ICAP_XRESOLUTION}, std::pair{18, ICAP_YRESOLUTION}}) {
            if (auto dpi = std::get<int>(p[idx]); dpi > 0 && dpi < 32768)
                cap(code, TWTY_FIX32, (unsigned)dpi);
        }
        auto d = [&](int i) { return std::get<double>(p[i]); };
        if (d(17) > d(16) && d(15) > d(14)) {
            cap(ICAP_UNITS, TWTY_UINT16, TWUN_INCHES);
            TW_IMAGELAYOUT layout{};
            layout.Frame = {fix(d(16)), fix(d(14)), fix(d(17)), fix(d(15))};
            entry(&app, &ds, DG_IMAGE, DAT_IMAGELAYOUT, MSG_SET, &layout);
        }
        if (entry(&app, &ds, DG_CONTROL, DAT_USERINTERFACE, MSG_ENABLEDS, &ui) != TWRC_SUCCESS)
            return {};
        cleanup.enabled = true;
        auto deadline = GetTickCount64() + 180000;
        while (GetTickCount64() < deadline && IsWindow(owner)) {
            MSG msg{};
            if (!PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
                continue;
            }
            if (msg.message == WM_QUIT) {
                PostQuitMessage((int)msg.wParam);
                break;
            }
            TW_EVENT ev{&msg, MSG_NULL};
            auto r = entry(&app, &ds, DG_CONTROL, DAT_EVENT, MSG_PROCESSEVENT, &ev);
            if (ev.TWMessage == MSG_CLOSEDSREQ || ev.TWMessage == MSG_CLOSEDSOK)
                break;
            if (ev.TWMessage == MSG_XFERREADY) {
                TW_HANDLE dib{};
                auto rc = entry(&app, &ds, DG_IMAGE, DAT_IMAGENATIVEXFER, MSG_GET, &dib);
                TW_PENDINGXFERS pending{};
                entry(&app, &ds, DG_CONTROL, DAT_PENDINGXFERS, MSG_ENDXFER, &pending);
                if (pending.Count)
                    entry(&app, &ds, DG_CONTROL, DAT_PENDINGXFERS, MSG_RESET, &pending);
                if (!dib)
                    break;
                auto release = [](void *h) { GlobalFree((HGLOBAL)h); };
                std::unique_ptr<void, decltype(release)> guard(dib, release);
                auto size = GlobalSize((HGLOBAL)dib);
                if (rc != TWRC_XFERDONE || size < 40 || size > 256u * 1024 * 1024)
                    break;
                edk::bytes data(size);
                auto ptr = GlobalLock((HGLOBAL)dib);
                if (!ptr)
                    break;
                memcpy(data.mutable_data(), ptr, size);
                GlobalUnlock((HGLOBAL)dib);
                return data;
            }
            if (r == TWRC_NOTDSEVENT) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        return {};
    }
};
} // namespace twain_native
