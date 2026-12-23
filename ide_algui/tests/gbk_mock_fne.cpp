// Test-only 32-bit GBK (.fne) fixture for EasyLens Form Designer property transcoding verification.
// Explicitly uses CP936 hex escapes so /utf-8 builds emit exact GBK wire bytes.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <edk/abi.hpp>

#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace abi = edk::abi;

namespace {

// Exact CP936 GBK string literals:
constexpr char kGbkLibName[]     = "\x47\x42\x4B\xB2\xE2\xCA\xD4\xBF\xE2";             // GBK测试库
constexpr char kGbkUnitName[]    = "\x47\x42\x4B\xB2\xE2\xCA\xD4\xBF\xD8\xBC\xFE";     // GBK测试控件
constexpr char kGbkPropCaption[] = "\xB1\xEA\xCC\xE2";                                 // 标题
constexpr char kGbkDefCaption[]  = "\xC4\xAC\xC8\xCF\xB1\xEA\xCC\xE2";                 // 默认标题
constexpr char kGbkPropPath[]    = "\xC2\xB7\xBE\xB6";                                 // 路径
constexpr char kGbkPropFont[]    = "\xD7\xD6\xCC\xE5";                                 // 字体
constexpr char kGbkDefFontFace[] = "\xCB\xCE\xCC\xE5";                                 // 宋体
constexpr char kGbkPropAlign[]   = "\xB6\xD4\xC6\xEB";                                 // 对齐
constexpr char kGbkDefAlign[]    = "\xD7\xF3\xB6\xD4\xC6\xEB";                         // 左对齐
constexpr char kGbkAlignPicks[]  = "\xD7\xF3\xB6\xD4\xC6\xEB\0\xBE\xD3\xD6\xD0\0\xD3\xD2\xB6\xD4\xC6\xEB\0"; // 左对齐\0居中\0右对齐\0\0
constexpr char kGbkTipUpdated[]  = "\xD2\xD1\xB8\xFC\xD0\xC2";                         // 已更新

abi::pfn_notify_sys_t g_notify_sys = nullptr;

struct GbkUnitState {
    HWND        hwnd = nullptr;
    std::string caption_gbk = kGbkDefCaption;
    std::string path_gbk;
    std::string align_gbk = kGbkDefAlign;
    LOGFONTA    font{};

    GbkUnitState() {
        font.lfHeight = -12; // ~9pt at 96 DPI
        font.lfWeight = 400;
        font.lfCharSet = GB2312_CHARSET;
        std::memcpy(font.lfFaceName, kGbkDefFontFace, sizeof(kGbkDefFontFace));
    }
};

std::unordered_map<abi::hunit_t, GbkUnitState*> g_units;

void load_blob(GbkUnitState& st, const uint8_t* data, int32_t size) {
    if (!data || size < 16) return;
    size_t pos = 0;
    const size_t total = static_cast<size_t>(size);
    auto read_u32 = [&](uint32_t& out) -> bool {
        if (pos + 4 > total) return false;
        std::memcpy(&out, data + pos, 4);
        pos += 4;
        return true;
    };
    auto read_str = [&](std::string& out) -> bool {
        uint32_t len = 0;
        if (!read_u32(len) || pos + len > total) return false;
        out.assign(reinterpret_cast<const char*>(data + pos), len);
        pos += len;
        return true;
    };
    uint32_t magic = 0;
    if (!read_u32(magic) || magic != 0x47424B31u) return;
    (void)read_str(st.caption_gbk);
    (void)read_str(st.path_gbk);
    (void)read_str(st.align_gbk);
    if (pos + sizeof(LOGFONTA) <= total) {
        std::memcpy(&st.font, data + pos, sizeof(LOGFONTA));
    }
}

std::vector<uint8_t> save_blob(const GbkUnitState& st) {
    std::vector<uint8_t> out;
    auto push_bytes = [&](const void* p, size_t n) {
        const size_t off = out.size();
        out.resize(off + n);
        std::memcpy(out.data() + off, p, n);
    };
    const uint32_t magic = 0x47424B31u;
    push_bytes(&magic, 4);
    auto push_str = [&](const std::string& s) {
        const uint32_t n = static_cast<uint32_t>(s.size());
        push_bytes(&n, 4);
        if (n > 0) push_bytes(s.data(), n);
    };
    push_str(st.caption_gbk);
    push_str(st.path_gbk);
    push_str(st.align_gbk);
    push_bytes(&st.font, sizeof(LOGFONTA));
    return out;
}

abi::hunit_t __stdcall mock_create_unit(
    abi::byte_t* pAllData, std::int32_t nAllDataSize,
    abi::dword_t dwStyle, abi::handle_t hParentWnd, std::uint32_t uId, abi::handle_t,
    std::int32_t x, std::int32_t y, std::int32_t cx, std::int32_t cy,
    abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t) {
    auto* st = new GbkUnitState();
    if (pAllData && nAllDataSize > 0) {
        load_blob(*st, pAllData, nAllDataSize);
    }
    HWND parent = reinterpret_cast<HWND>(hParentWnd);
    // Intentionally use CreateWindowExA with raw CP936 GBK bytes to verify the host process
    // does NOT force activeCodePage=UTF-8.
    HWND hwnd = ::CreateWindowExA(
        0, "STATIC", st->caption_gbk.c_str(),
        static_cast<DWORD>(dwStyle) | WS_CHILD | WS_VISIBLE,
        x, y, cx > 0 ? cx : 100, cy > 0 ? cy : 28,
        parent, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(uId)), nullptr, nullptr);
    if (!hwnd) {
        delete st;
        return 0;
    }
    st->hwnd = hwnd;
    abi::hunit_t hu = 0;
    if (g_notify_sys) {
        hu = static_cast<abi::hunit_t>(
            g_notify_sys(abi::NotifySys::NasCreateCwndObjectFromHwnd, abi::NotifyPtr(hwnd), 0));
    }
    if (!hu) {
        ::DestroyWindow(hwnd);
        delete st;
        return 0;
    }
    g_units[hu] = st;
    return hu;
}

abi::bool_t __stdcall mock_get_property_data(
    abi::hunit_t hUnit, std::int32_t nPropertyIndex, abi::unit_property_value* pVal) {
    auto it = g_units.find(hUnit);
    if (it == g_units.end() || !it->second || !pVal) return 0;
    auto* st = it->second;
    switch (nPropertyIndex) {
        case 0:
            pVal->m_szText = st->caption_gbk.data();
            return 1;
        case 1:
            pVal->m_szFileName = st->path_gbk.data();
            return 1;
        case 2:
            pVal->m_data.m_pData = reinterpret_cast<abi::byte_t*>(&st->font);
            pVal->m_data.m_nDataSize = static_cast<std::int32_t>(sizeof(LOGFONTA));
            return 1;
        case 3:
            pVal->m_szText = st->align_gbk.data();
            return 1;
        case 4:
            pVal->m_int = static_cast<std::int32_t>(::GetACP());
            return 1;
        case 5: {
            const UINT acp = ::GetACP();
            if (acp == CP_UTF8) {
                pVal->m_int = 0;
                return 1;
            }
            if (acp == 936u && st->hwnd && ::IsWindow(st->hwnd)) {
                wchar_t actual[256]{};
                const int got = ::GetWindowTextW(st->hwnd, actual, 256);
                std::wstring actual_w(actual, static_cast<size_t>(got > 0 ? got : 0));
                std::wstring expected_w;
                if (!st->caption_gbk.empty()) {
                    const int wn = ::MultiByteToWideChar(
                        936u, 0, st->caption_gbk.data(), static_cast<int>(st->caption_gbk.size()), nullptr, 0);
                    if (wn > 0) {
                        expected_w.resize(static_cast<size_t>(wn));
                        ::MultiByteToWideChar(
                            936u, 0, st->caption_gbk.data(), static_cast<int>(st->caption_gbk.size()),
                            expected_w.data(), wn);
                    }
                }
                pVal->m_int = (actual_w == expected_w) ? 1 : 0;
                return 1;
            }
            pVal->m_int = 1;
            return 1;
        }
        default:
            return 0;
    }
}

abi::bool_t __stdcall mock_notify_property_changed(
    abi::hunit_t hUnit, std::int32_t nPropertyIndex,
    abi::unit_property_value* pVal, char** ppszTipText) {
    auto it = g_units.find(hUnit);
    if (it == g_units.end() || !it->second || !pVal) return 0;
    auto* st = it->second;
    switch (nPropertyIndex) {
        case 0:
            st->caption_gbk = pVal->m_szText ? pVal->m_szText : "";
            if (st->hwnd && ::IsWindow(st->hwnd)) {
                ::SetWindowTextA(st->hwnd, st->caption_gbk.c_str());
            }
            if (ppszTipText) *ppszTipText = const_cast<char*>(kGbkTipUpdated);
            return 0; // no recreate needed
        case 1:
            st->path_gbk = pVal->m_szFileName ? pVal->m_szFileName : "";
            return 0;
        case 2:
            if (pVal->m_data.m_pData && pVal->m_data.m_nDataSize == static_cast<std::int32_t>(sizeof(LOGFONTA))) {
                std::memcpy(&st->font, pVal->m_data.m_pData, sizeof(LOGFONTA));
            }
            return 0;
        case 3:
            st->align_gbk = pVal->m_szText ? pVal->m_szText : "";
            return 0;
        default:
            return 0;
    }
}

abi::handle_t __stdcall mock_get_all_property_data(abi::hunit_t hUnit) {
    auto it = g_units.find(hUnit);
    if (it == g_units.end() || !it->second) return 0;
    const auto bytes = save_blob(*it->second);
    HGLOBAL hg = ::GlobalAlloc(GMEM_MOVEABLE, bytes.size());
    if (!hg) return 0;
    if (void* p = ::GlobalLock(hg)) {
        std::memcpy(p, bytes.data(), bytes.size());
        ::GlobalUnlock(hg);
    }
    return reinterpret_cast<abi::handle_t>(hg);
}

abi::pfn_interface_t __stdcall mock_get_interface(abi::InterfaceId id) {
    switch (id) {
        case abi::InterfaceId::CreateUnit:
            return reinterpret_cast<abi::pfn_interface_t>(&mock_create_unit);
        case abi::InterfaceId::GetPropertyData:
            return reinterpret_cast<abi::pfn_interface_t>(&mock_get_property_data);
        case abi::InterfaceId::NotifyPropertyChanged:
            return reinterpret_cast<abi::pfn_interface_t>(&mock_notify_property_changed);
        case abi::InterfaceId::GetAllPropertyData:
            return reinterpret_cast<abi::pfn_interface_t>(&mock_get_all_property_data);
        default:
            return nullptr;
    }
}

abi::notify_ret_t __stdcall mock_notify_lib(
    abi::NotifyLib msg, abi::notify_param_t p1, abi::notify_param_t) {
    if (msg == abi::NotifyLib::SysNotifyFunction) {
        g_notify_sys = reinterpret_cast<abi::pfn_notify_sys_t>(static_cast<uintptr_t>(p1));
        return 0;
    }
    if (msg == abi::NotifyLib::FreeLibData) {
        for (auto& kv : g_units) delete kv.second;
        g_units.clear();
        return 0;
    }
    return 0;
}

const abi::unit_property kProps[] = {
    // 0..7: Host public properties
    {"left", "left", "", abi::PropertyKind::Int, abi::PropertyState::OsWindows, nullptr},
    {"top", "top", "", abi::PropertyKind::Int, abi::PropertyState::OsWindows, nullptr},
    {"width", "width", "", abi::PropertyKind::Int, abi::PropertyState::OsWindows, nullptr},
    {"height", "height", "", abi::PropertyKind::Int, abi::PropertyState::OsWindows, nullptr},
    {"tag", "tag", "", abi::PropertyKind::Text, abi::PropertyState::OsWindows, nullptr},
    {"visible", "visible", "", abi::PropertyKind::Bool, abi::PropertyState::OsWindows, nullptr},
    {"disabled", "disabled", "", abi::PropertyKind::Bool, abi::PropertyState::OsWindows, nullptr},
    {"cursor", "cursor", "", abi::PropertyKind::Cursor, abi::PropertyState::OsWindows, nullptr},
    // 8..13: Custom GBK properties
    {kGbkPropCaption, "caption", kGbkPropCaption, abi::PropertyKind::Text, abi::PropertyState::OsWindows, nullptr},
    {kGbkPropPath, "path", kGbkPropPath, abi::PropertyKind::FileName, abi::PropertyState::OsWindows, nullptr},
    {kGbkPropFont, "font", kGbkPropFont, abi::PropertyKind::Font, abi::PropertyState::OsWindows, nullptr},
    {kGbkPropAlign, "align", kGbkPropAlign, abi::PropertyKind::PickText, abi::PropertyState::OsWindows, kGbkAlignPicks},
    {"HostACP", "host_acp", "Host GetACP()", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"AnsiHwndMatch", "ansi_hwnd_match", "ANSI SetWindowTextA roundtrip", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
};

const abi::lib_data_type_info kTypes[] = {{
    kGbkUnitName,
    "GbkMockControl",
    kGbkUnitName,
    0,
    nullptr,
    abi::DataTypeState::WindowUnit,
    0,
    0,
    nullptr,
    static_cast<std::int32_t>(sizeof(kProps) / sizeof(kProps[0])),
    kProps,
    &mock_get_interface,
    0,
    nullptr,
}};

const abi::lib_info kLibInfo = {
    abi::legacy_lib_format_ver,
    "a1b2c3d4e5f6478990123456789abcde",
    1, 0, 0,
    3, 6,
    3, 6,
    kGbkLibName,
    abi::lang::gbk,
    kGbkLibName,
    abi::LibState::None,
    "Test", "", "", "", "", "", "", "",
    1, kTypes,
    0, nullptr,
    0, nullptr, nullptr,
    nullptr, nullptr,
    &mock_notify_lib,
    nullptr, nullptr,
    0, nullptr,
    nullptr,
};

} // namespace

#if defined(_M_IX86)
#pragma comment(linker, "/EXPORT:GetNewInf=_GetNewInf@0")
#endif

extern "C" __declspec(dllexport) const abi::lib_info* __stdcall GetNewInf() {
    return &kLibInfo;
}
