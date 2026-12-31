#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#include <objbase.h>
#include <commctrl.h>
#include <shellapi.h>

#include "fne_bridge_protocol.hpp"
#include "fne_meta_export.hpp"
#include "fne_prop_codec.hpp"
#include "fne_text_codec.hpp"

#include <edk/abi.hpp>
#include <edk/runtime_identity.hpp>
#include <edk/attributes.hpp>
#include <edk/platform.hpp>
#include <edk/ids.hpp>
#include <eobjparse/text.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

static_assert(sizeof(void*) == 4 || sizeof(void*) == 8,
              "easy_fne_host must be compiled as 32-bit x86 or 64-bit x64");

namespace abi = edk::abi;
using namespace easycore_ide::fne_bridge;

namespace {

constexpr uint32_t kHostBitness         = static_cast<uint32_t>(sizeof(void*) * 8u);
constexpr int32_t  kHostPublicPropCount = 8;
constexpr uint32_t kWin32ClrDefault     = 0xFF000000u;
constexpr uint32_t kPropColorDefault    = 0xFF000000u;
constexpr uint32_t kPropColorUnset      = 0xFE000000u;
// 原版 e.exe 0x519A00：核心库画完窗体底色后向宿主画布发此消息以绘制 8x8 点阵
constexpr UINT     kDesignerPaintMsg    = 0x83E8u;
// 原版 e.exe / ert 选择夹设计态切换子夹后向设计宿主发此消息同步子组件可见性
constexpr UINT     kDesignerChkTabVisibleMsg = 0x83F2u;

void on_host_chk_tab_visible_by_id(uint32_t form_id, uint32_t tab_unit_id);

std::string file_name_from_utf8(std::string_view path_utf8) {
    const size_t pos = path_utf8.find_last_of("/\\");
    return std::string(pos == std::string_view::npos ? path_utf8 : path_utf8.substr(pos + 1));
}

std::wstring utf8_to_wide(std::string_view s) {
    return easycore_ide::fne_codec::utf8_to_wide_explicit(s);
}

std::string decode_lib_str(const char* raw, abi::lang lang_val) {
    return easycore_ide::fne_codec::decode_lib_str(raw, lang_val);
}

std::string encode_lib_str(std::string_view utf8, abi::lang lang_val) {
    return easycore_ide::fne_codec::encode_lib_str(utf8, lang_val);
}

uint32_t rgb_from_colorref(uint32_t clr) noexcept {
    if (clr == kWin32ClrDefault) return kPropColorDefault;
    const uint32_t r = clr & 0xFFu;
    const uint32_t g = (clr >> 8) & 0xFFu;
    const uint32_t b = (clr >> 16) & 0xFFu;
    return (r << 16) | (g << 8) | b;
}

uint32_t colorref_from_rgb(uint32_t rgb) noexcept {
    const uint32_t r = (rgb >> 16) & 0xFFu;
    const uint32_t g = (rgb >> 8) & 0xFFu;
    const uint32_t b = rgb & 0xFFu;
    return (b << 16) | (g << 8) | r;
}

bool parse_strict_int32(const std::string& s, int32_t& out) noexcept {
    if (s.empty()) return false;
    char* endp = nullptr;
    errno = 0;
    const long v = std::strtol(s.c_str(), &endp, 10);
    if (errno != 0 || endp == s.c_str()) return false;
    while (*endp == ' ' || *endp == '\t') ++endp;
    if (*endp != '\0') return false;
    out = static_cast<int32_t>(v);
    return true;
}

bool parse_strict_double(const std::string& s, double& out) noexcept {
    if (s.empty()) return false;
    char* endp = nullptr;
    errno = 0;
    const double v = std::strtod(s.c_str(), &endp);
    if (errno != 0 || endp == s.c_str() || !std::isfinite(v)) return false;
    while (*endp == ' ' || *endp == '\t') ++endp;
    if (*endp != '\0') return false;
    out = v;
    return true;
}

bool parse_strict_bool(const std::string& s, bool& out) noexcept {
    if (s == "真" || s == "1" || s == "true" || s == "TRUE" || s == "True") { out = true; return true; }
    if (s == "假" || s == "0" || s == "false" || s == "FALSE" || s == "False") { out = false; return true; }
    return false;
}

bool parse_hex_rgb(const std::string& s, uint32_t& out_rgb) noexcept {
    if (s.size() == 7 && s[0] == '#') {
        char* endp = nullptr;
        const unsigned long v = std::strtoul(s.c_str() + 1, &endp, 16);
        if (endp == s.c_str() + 7) {
            out_rgb = static_cast<uint32_t>(v & 0x00FFFFFFu);
            return true;
        }
    }
    return false;
}

bool is_property_kind_editable(abi::PropertyKind kind) noexcept {
    switch (kind) {
        case abi::PropertyKind::Bool:
        case abi::PropertyKind::Int:
        case abi::PropertyKind::Double:
        case abi::PropertyKind::DateTime:
        case abi::PropertyKind::PickInt:
        case abi::PropertyKind::PickSpecInt:
        case abi::PropertyKind::PickText:
        case abi::PropertyKind::EditPickText:
        case abi::PropertyKind::Cursor:
        case abi::PropertyKind::Font:
        case abi::PropertyKind::Color:
        case abi::PropertyKind::ColorTrans:
        case abi::PropertyKind::FileName:
        case abi::PropertyKind::ColorBack:
            return true;
        default:
            return abi::IsUnitTextProperty(kind);
    }
}

bool is_property_kind_blob_editable(abi::PropertyKind kind) noexcept {
    switch (kind) {
        case abi::PropertyKind::Pic:
        case abi::PropertyKind::Icon:
        case abi::PropertyKind::Cursor:
        case abi::PropertyKind::Music:
        case abi::PropertyKind::Font:
        case abi::PropertyKind::ImageList:
            return true;
        default:
            return false;
    }
}

using easycore_ide::fne_codec::decode_logfont_bytes;
using easycore_ide::fne_codec::encode_logfont_bytes;

std::string unimplemented_kind_label(abi::PropertyKind kind) {
    switch (kind) {
        case abi::PropertyKind::DateTime:  return "(未实现: 日期时间)";
        case abi::PropertyKind::Pic:       return "(未实现: 图片)";
        case abi::PropertyKind::Icon:      return "(未实现: 图标)";
        case abi::PropertyKind::Cursor:    return "(未实现: 鼠标指针)";
        case abi::PropertyKind::Music:     return "(未实现: 音乐)";
        case abi::PropertyKind::Font:      return "(未实现: 字体)";
        case abi::PropertyKind::FileName:  return "(未实现: 文件名)";
        case abi::PropertyKind::ImageList: return "(未实现: 图片组)";
        default:                           return "(只读)";
    }
}

void parse_pick_options(abi::PropertyKind kind, const char* szz, abi::lang lang_val,
                        std::vector<std::string>& choices, std::vector<int32_t>& choice_values) {
    choices.clear();
    choice_values.clear();
    if (!szz || !*szz) return;
    if (kind == abi::PropertyKind::PickSpecInt) {
        const char* p = szz;
        while (*p) {
            const char* val_s = p;
            p += std::strlen(p) + 1;
            if (!*p) break;
            const char* label_s = p;
            p += std::strlen(p) + 1;
            int32_t parsed_val = 0;
            if (parse_strict_int32(val_s, parsed_val)) {
                choice_values.push_back(parsed_val);
                choices.push_back(decode_lib_str(label_s, lang_val));
            }
        }
    } else if (kind == abi::PropertyKind::PickInt) {
        const char* p = szz;
        int32_t idx = 0;
        while (*p) {
            choices.push_back(decode_lib_str(p, lang_val));
            choice_values.push_back(idx++);
            p += std::strlen(p) + 1;
        }
    } else if (kind == abi::PropertyKind::PickText || kind == abi::PropertyKind::EditPickText) {
        const char* p = szz;
        while (*p) {
            choices.push_back(decode_lib_str(p, lang_val));
            p += std::strlen(p) + 1;
        }
    }
}

struct CoreSlot {
    HMODULE              module = nullptr;
    const abi::lib_info* info = nullptr;
    abi::lang            language = abi::lang::gbk;
    std::string          file_name;
    std::string          path_utf8;
};
CoreSlot g_core{};
std::unordered_map<uint16_t, CoreSlot> g_extra_libs; // slot >= 1 -> 常驻已载入第三方 .fne

const CoreSlot* lib_slot_for(uint16_t slot) {
    if (slot == 0u) return g_core.info ? &g_core : nullptr;
    auto it = g_extra_libs.find(slot);
    return (it != g_extra_libs.end() && it->second.info) ? &it->second : nullptr;
}

bool is_win32_provider(const abi::lib_info* info) {
    return info && info->m_szGuid && edk::runtime::same_id(info->m_szGuid, abi::kWin32LibraryGuid);
}

bool is_legacy_core(const abi::lib_info* info) {
    return info && info->m_szGuid && edk::runtime::from_guid(info->m_szGuid) == edk::runtime::CoreKind::Legacy;
}

uint32_t window_root_type() {
    if (is_legacy_core(g_core.info)) return 0x00010001u;
    for (const auto& [slot, lib] : g_extra_libs)
        if (is_win32_provider(lib.info)) return ((static_cast<uint32_t>(slot) + 1u) << 16) | 1u;
    return 0;
}

const CoreSlot* lib_for_data_type(uint32_t data_type) {
    const uint32_t slot1 = data_type >> 16;
    if (slot1 == 0u) return nullptr;
    return lib_slot_for(static_cast<uint16_t>(slot1 - 1u));
}

abi::lang lang_for_data_type(uint32_t data_type) {
    if (const auto* lib = lib_for_data_type(data_type)) return lib->language;
    return g_core.language;
}

struct DesignFormMap {
    uintptr_t vtable = 0;
    uint32_t  count = 0;
    uint32_t  u8 = 0;
    uint32_t  u12 = 0;
    void*     base = nullptr;
    uint32_t  u20 = 0;
    uint32_t  flag = 0;
};
DesignFormMap g_empty_form_map{};
HWND g_ide_main_hwnd = nullptr;
// 同进程主窗口代理句柄：供支持库通过 NES_GET_MAIN_HWND 获取并执行 SetWindowLong(GWL_WNDPROC) 子类化
// 及接收外部属性编辑器进程（如 ExuiPlugin.dll -> ExuiAttributeEditor.exe）的回传消息；
// 跨进程的 EasyLens 主窗口句柄无法被 32 位宿主内支持库子类化。
HWND g_host_main_proxy_hwnd = nullptr;
constexpr wchar_t kHostMainProxyClass[] = L"EasyCoreFneMainProxy";

struct StagedLibCwd {
    std::wstring junction_dir;
    std::wstring lib_dir;
    std::wstring root_dir;
};
std::vector<StagedLibCwd> g_staged_lib_cwds;
bool g_staged_exe_dir = false;

bool create_ntfs_directory_junction(const std::wstring& junction_dir, const std::wstring& target_dir) {
    wchar_t full_buf[4096]{};
    const DWORD full_len = ::GetFullPathNameW(target_dir.c_str(), static_cast<DWORD>(std::size(full_buf)), full_buf, nullptr);
    if (full_len == 0 || full_len >= std::size(full_buf)) return false;
    std::wstring target(full_buf, full_len);
    while (target.size() > 3 && (target.back() == L'\\' || target.back() == L'/')) {
        target.pop_back();
    }
    const std::wstring sub_name = L"\\??\\" + target;
    const std::wstring print_name = target;

    if (!::CreateDirectoryW(junction_dir.c_str(), nullptr) && ::GetLastError() != ERROR_ALREADY_EXISTS) {
        return false;
    }
    HANDLE h = ::CreateFileW(
        junction_dir.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        ::RemoveDirectoryW(junction_dir.c_str());
        return false;
    }

    const size_t sub_bytes = sub_name.size() * sizeof(wchar_t);
    const size_t print_bytes = print_name.size() * sizeof(wchar_t);
    const size_t data_bytes = 8u + sub_bytes + sizeof(wchar_t) + print_bytes + sizeof(wchar_t);
    const size_t total_bytes = 8u + data_bytes;
    std::vector<uint8_t> buf(total_bytes, 0u);

    auto write_u16 = [&](size_t off, uint16_t v) { std::memcpy(buf.data() + off, &v, sizeof(v)); };
    auto write_u32 = [&](size_t off, uint32_t v) { std::memcpy(buf.data() + off, &v, sizeof(v)); };
    write_u32(0, IO_REPARSE_TAG_MOUNT_POINT);
    write_u16(4, static_cast<uint16_t>(data_bytes));
    write_u16(6, 0u);
    write_u16(8, 0u);
    write_u16(10, static_cast<uint16_t>(sub_bytes));
    write_u16(12, static_cast<uint16_t>(sub_bytes + sizeof(wchar_t)));
    write_u16(14, static_cast<uint16_t>(print_bytes));
    std::memcpy(buf.data() + 16, sub_name.data(), sub_bytes);
    std::memcpy(buf.data() + 16 + sub_bytes + sizeof(wchar_t), print_name.data(), print_bytes);

    DWORD bytes_ret = 0;
    const BOOL ok = ::DeviceIoControl(
        h, FSCTL_SET_REPARSE_POINT, buf.data(), static_cast<DWORD>(buf.size()),
        nullptr, 0, &bytes_ret, nullptr);
    ::CloseHandle(h);
    if (!ok) {
        ::RemoveDirectoryW(junction_dir.c_str());
        return false;
    }
    return true;
}

void cleanup_staged_lib_cwds() {
    // 切换工作目录离开临时目录后再移除目录联接（RemoveDirectoryW 仅解除联接，不会删目标目录内容）
    wchar_t tmp[MAX_PATH]{};
    if (::GetTempPathW(MAX_PATH, tmp) > 0) {
        ::SetCurrentDirectoryW(tmp);
    }
    for (auto it = g_staged_lib_cwds.rbegin(); it != g_staged_lib_cwds.rend(); ++it) {
        if (!it->junction_dir.empty()) ::RemoveDirectoryW(it->junction_dir.c_str());
        if (!it->lib_dir.empty()) ::RemoveDirectoryW(it->lib_dir.c_str());
        if (!it->root_dir.empty()) ::RemoveDirectoryW(it->root_dir.c_str());
    }
    g_staged_lib_cwds.clear();
}

// 部分传统 32 位支持库（如 ExuiKrnln.fne）在 DllMain 中以相对工作目录的路径
// `"lib\\<stem>\\..."` 载入伴生插件 DLL。加载前确保工作目录满足该约定：
//   1. 若库位于 `<root>\\lib\\<stem>.fne`，直接切换 CWD 到 `<root>`；
//   2. 若库位于 `libs\\`、`libs\\<pkg>\\native\\win32\\` 或工程目录且存在伴生文件，
//      在 %TEMP% 下创建仅当前宿主进程存活的只读目录联接 `<stage>\\lib` 指向库目录并切入。
void prepare_library_cwd_for_load(const std::wstring& fne_wpath, uint16_t slot) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path fne_path(fne_wpath);
    const fs::path fne_dir = fne_path.parent_path();
    const std::wstring stem = fne_path.stem().wstring();
    if (fne_dir.empty() || stem.empty()) return;

    const fs::path sibling_companion_dir = fne_dir / stem;
    const bool has_sibling_companion_dir = fs::is_directory(sibling_companion_dir, ec) && !ec;
    bool has_flat_companion_files = false;
    if (!has_sibling_companion_dir) {
        const fs::path parent_dir = fne_dir.parent_path();
        const bool is_native_target_dir = !parent_dir.empty() && _wcsicmp(parent_dir.filename().c_str(), L"native") == 0;
        const bool is_stem_named_dir = _wcsicmp(fne_dir.filename().c_str(), stem.c_str()) == 0;
        if (is_native_target_dir || is_stem_named_dir) {
            ec.clear();
            for (const auto& entry : fs::directory_iterator(fne_dir, ec)) {
                if (ec) break;
                std::error_code fec;
                if (!entry.is_regular_file(fec) || fec) continue;
                const std::wstring ext = entry.path().extension().wstring();
                if (_wcsicmp(ext.c_str(), L".dll") == 0 || _wcsicmp(ext.c_str(), L".exe") == 0) {
                    has_flat_companion_files = true;
                    break;
                }
            }
        }
    }

    // 优先使用交互宿主的独立临时运行目录（--staged-exe-dir）：
    // 将 <exe_dir>\lib\<stem> 联接到伴生目录并切 CWD 到 <exe_dir>，
    // 同时满足支持库对相对 CWD 的 "lib\<stem>\..." 与相对宿主运行目录的 "<exe_dir>\lib\<stem>\..." 访问。
    if (g_staged_exe_dir && (has_sibling_companion_dir || has_flat_companion_files)) {
        wchar_t exe_buf[MAX_PATH]{};
        const DWORD exe_len = ::GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
        if (exe_len > 0 && exe_len < MAX_PATH) {
            const fs::path exe_dir = fs::path(exe_buf).parent_path();
            const fs::path lib_dir = exe_dir / L"lib";
            if (::CreateDirectoryW(lib_dir.c_str(), nullptr) || ::GetLastError() == ERROR_ALREADY_EXISTS) {
                const fs::path jdir = lib_dir / stem;
                const fs::path target_dir = has_sibling_companion_dir ? sibling_companion_dir : fne_dir;
                ::RemoveDirectoryW(jdir.c_str());
                if (create_ntfs_directory_junction(jdir.wstring(), target_dir.wstring())) {
                    g_staged_lib_cwds.push_back(StagedLibCwd{jdir.wstring(), lib_dir.wstring(), {}});
                    ::SetCurrentDirectoryW(exe_dir.c_str());
                    return;
                }
            }
        }
    }

    const std::wstring dir_name = fne_dir.filename().wstring();
    if (_wcsicmp(dir_name.c_str(), L"lib") == 0 && fne_dir.has_parent_path()) {
        ::SetCurrentDirectoryW(fne_dir.parent_path().c_str());
        return;
    }

    if (!has_sibling_companion_dir && !has_flat_companion_files) {
        return;
    }

    wchar_t tmp_buf[MAX_PATH]{};
    const DWORD tmp_len = ::GetTempPathW(MAX_PATH, tmp_buf);
    if (tmp_len == 0 || tmp_len >= MAX_PATH) return;

    const fs::path stage_root = fs::path(tmp_buf) /
        (L"easy_fne_cwd_" + std::to_wstring(::GetCurrentProcessId()) + L"_" +
         std::to_wstring(slot) + L"_" + std::to_wstring(g_staged_lib_cwds.size()));
    if (!::CreateDirectoryW(stage_root.c_str(), nullptr) && ::GetLastError() != ERROR_ALREADY_EXISTS) {
        return;
    }

    if (has_sibling_companion_dir) {
        const fs::path jdir = stage_root / L"lib";
        if (create_ntfs_directory_junction(jdir.wstring(), fne_dir.wstring())) {
            g_staged_lib_cwds.push_back(StagedLibCwd{jdir.wstring(), {}, stage_root.wstring()});
            ::SetCurrentDirectoryW(stage_root.c_str());
            return;
        }
    } else if (has_flat_companion_files) {
        const fs::path ldir = stage_root / L"lib";
        if (::CreateDirectoryW(ldir.c_str(), nullptr) || ::GetLastError() == ERROR_ALREADY_EXISTS) {
            const fs::path jdir = ldir / stem;
            if (create_ntfs_directory_junction(jdir.wstring(), fne_dir.wstring())) {
                g_staged_lib_cwds.push_back(StagedLibCwd{jdir.wstring(), ldir.wstring(), stage_root.wstring()});
                ::SetCurrentDirectoryW(stage_root.c_str());
                return;
            }
            ::RemoveDirectoryW(ldir.c_str());
        }
    }
    ::RemoveDirectoryW(stage_root.c_str());
}

static HWND find_visible_embedded_editor_child(HWND proxy_hwnd, DWORD self_pid) {
    if (!proxy_hwnd || !::IsWindow(proxy_hwnd)) return nullptr;
    for (HWND ch = ::GetWindow(proxy_hwnd, GW_CHILD); ch; ch = ::GetWindow(ch, GW_HWNDNEXT)) {
        const LONG style = ::GetWindowLongW(ch, GWL_STYLE);
        // 父窗口尚未显示时 IsWindowVisible(ch) 恒为 FALSE，必须检查子窗口自身的 WS_VISIBLE 样式位。
        if ((style & WS_VISIBLE) == 0) continue;
        RECT rc{};
        const bool has_rc = (::GetWindowRect(ch, &rc) != FALSE);
        const int w = has_rc ? (rc.right - rc.left) : 0;
        const int h = has_rc ? (rc.bottom - rc.top) : 0;
        DWORD child_pid = 0;
        ::GetWindowThreadProcessId(ch, &child_pid);
        if (child_pid != 0 && child_pid != self_pid) {
            if (w >= 64 && h >= 64) return ch;
            continue;
        }
        wchar_t cls[64]{};
        ::GetClassNameW(ch, cls, 64);
        if (::_wcsicmp(cls, L"#32770") != 0 && w >= 120 && h >= 80) {
            return ch;
        }
    }
    return nullptr;
}

static ULONGLONG g_proxy_last_sc_close_tick = 0;

LRESULT CALLBACK host_main_proxy_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SYSCOMMAND && (wp & 0xFFF0u) == SC_CLOSE) {
        // 第三方插件（如 ExuiPlugin.dll）把顶层主窗的 WM_CLOSE 视为“宿主 IDE 退出”，
        // 会销毁常驻编辑会话导致下次再点属性无效；优先把关闭请求转发给嵌入子窗口走常规取消流程，
        // 若子窗口 1.5 秒内未关闭且用户再次点击 ×，再回退到 WM_CLOSE 兜底取消。
        if (HWND child = find_visible_embedded_editor_child(hwnd, ::GetCurrentProcessId())) {
            const ULONGLONG now = ::GetTickCount64();
            if (g_proxy_last_sc_close_tick == 0 || (now - g_proxy_last_sc_close_tick) > 1500ull) {
                g_proxy_last_sc_close_tick = now;
                ::PostMessageW(child, WM_CLOSE, 0, 0);
                return 0;
            }
            g_proxy_last_sc_close_tick = 0;
        }
    }
    if (msg == WM_CLOSE) {
        // 第三方支持库插件（如 ExuiPlugin.dll）会长期子类化并缓存该代理句柄；
        // 若插件未拦截 WM_CLOSE，仅隐藏而不销毁窗口，避免后续再次编辑属性时句柄失效。
        ::ShowWindow(hwnd, SW_HIDE);
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

HWND ensure_host_main_proxy_window(HINSTANCE hinst) {
    if (g_host_main_proxy_hwnd && ::IsWindow(g_host_main_proxy_hwnd)) {
        return g_host_main_proxy_hwnd;
    }
    WNDCLASSW wc{};
    if (!::GetClassInfoW(hinst, kHostMainProxyClass, &wc)) {
        wc.lpfnWndProc = &host_main_proxy_wndproc;
        wc.hInstance = hinst;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = kHostMainProxyClass;
        ::RegisterClassW(&wc);
    }
    // 默认保持隐藏（无 WS_VISIBLE）；当第三方外部属性编辑器（如 ExuiAttributeEditor.exe）
    // 以 SetParent 嵌入该代理窗口时，由 CustomizeProxyHostScope 自动显式呈现。
    // 采用标准可缩放标题栏窗口（client_h != win_h），既可让编辑器铺满整个客户区（避免顶部留黑条），
    // 也支持用户拖拽、缩放及通过标题栏关闭按钮安全取消。
    g_host_main_proxy_hwnd = ::CreateWindowExW(
        0,
        kHostMainProxyClass,
        L"自定义属性编辑器",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1280, 760,
        nullptr, nullptr, hinst, nullptr);
    return g_host_main_proxy_hwnd;
}

void destroy_host_main_proxy_window() {
    if (g_host_main_proxy_hwnd && ::IsWindow(g_host_main_proxy_hwnd)) {
        ::DestroyWindow(g_host_main_proxy_hwnd);
    }
    g_host_main_proxy_hwnd = nullptr;
}

struct CustomizeProxyWatchState {
    HWND         proxy_hwnd = nullptr;
    HWND         ide_hwnd = nullptr;
    std::wstring fallback_title;
    bool         shown = false;
    DWORD        self_pid = 0;
};

static void position_proxy_for_customize(HWND proxy_hwnd, HWND ide_hwnd) {
    if (!proxy_hwnd || !::IsWindow(proxy_hwnd)) return;
    RECT work{0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN)};
    HMONITOR mon = (ide_hwnd && ::IsWindow(ide_hwnd))
        ? ::MonitorFromWindow(ide_hwnd, MONITOR_DEFAULTTONEAREST)
        : ::MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    if (mon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (::GetMonitorInfoW(mon, &mi)) {
            work = mi.rcWork;
        }
    }
    const int work_w = std::max<int>(480, static_cast<int>(work.right - work.left));
    const int work_h = std::max<int>(360, static_cast<int>(work.bottom - work.top));
    int want_w = std::min(work_w, 1300);
    int want_h = std::min(work_h, 780);
    int x = work.left + (work_w - want_w) / 2;
    int y = work.top + (work_h - want_h) / 2;
    RECT orc{};
    if (ide_hwnd && ::IsWindow(ide_hwnd) && ::GetWindowRect(ide_hwnd, &orc)) {
        const int ow = static_cast<int>(orc.right - orc.left);
        const int oh = static_cast<int>(orc.bottom - orc.top);
        if (ow >= 480 && oh >= 360) {
            want_w = std::clamp(std::max(ow, 1280), 480, work_w);
            want_h = std::clamp(std::max(oh, 760), 360, work_h);
            const int cx = orc.left + ow / 2;
            const int cy = orc.top + oh / 2;
            x = std::clamp(cx - want_w / 2, static_cast<int>(work.left), static_cast<int>(work.right) - want_w);
            y = std::clamp(cy - want_h / 2, static_cast<int>(work.top), static_cast<int>(work.bottom) - want_h);
        }
    }
    ::SetWindowPos(proxy_hwnd, nullptr, x, y, want_w, want_h,
                   SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
}

constexpr wchar_t kCustomizeWatchClass[] = L"EasyCoreFneProxyWatcher";
constexpr UINT_PTR kCustomizeWatchTimerId = 0x45435057u;

LRESULT CALLBACK customize_proxy_watch_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TIMER && wp == kCustomizeWatchTimerId) {
        auto* st = reinterpret_cast<CustomizeProxyWatchState*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (st && st->proxy_hwnd && ::IsWindow(st->proxy_hwnd)) {
            HWND child = find_visible_embedded_editor_child(st->proxy_hwnd, st->self_pid);
            if (child) {
                if (!st->shown || !::IsWindowVisible(st->proxy_hwnd)) {
                    wchar_t ctitle[256]{};
                    const int tlen = ::GetWindowTextW(child, ctitle, 256);
                    if (tlen > 0) {
                        ::SetWindowTextW(st->proxy_hwnd, ctitle);
                    } else if (!st->fallback_title.empty()) {
                        ::SetWindowTextW(st->proxy_hwnd, st->fallback_title.c_str());
                    }
                    ::EnableWindow(st->proxy_hwnd, TRUE);
                    ::ShowWindow(st->proxy_hwnd, SW_SHOW);
                    ::SetWindowPos(st->proxy_hwnd, HWND_TOP, 0, 0, 0, 0,
                                   SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                    ::SetForegroundWindow(st->proxy_hwnd);
                    RECT cr{};
                    if (::GetClientRect(st->proxy_hwnd, &cr)) {
                        ::PostMessageW(st->proxy_hwnd, WM_SIZE, SIZE_RESTORED,
                                       MAKELPARAM(cr.right - cr.left, cr.bottom - cr.top));
                    }
                    st->shown = true;
                }
            } else if (st->shown) {
                // 若外部属性编辑器进程异常退出或已隐藏，发送 WM_NULL 触发支持库子类窗体的存活检查并结束模态循环。
                ::PostMessageW(st->proxy_hwnd, WM_NULL, 0, 0);
            }
        }
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

struct CustomizeProxyHostScope {
    CustomizeProxyWatchState st{};
    HWND watcher = nullptr;

    CustomizeProxyHostScope(HINSTANCE hinst, HWND proxy_hwnd, HWND ide_hwnd, const std::wstring& title) {
        st.proxy_hwnd = proxy_hwnd;
        st.ide_hwnd = ide_hwnd;
        st.fallback_title = title.empty() ? L"自定义属性编辑器" : title;
        st.self_pid = ::GetCurrentProcessId();
        if (!proxy_hwnd || !::IsWindow(proxy_hwnd)) return;
        ::SetWindowTextW(proxy_hwnd, st.fallback_title.c_str());
        position_proxy_for_customize(proxy_hwnd, ide_hwnd);

        WNDCLASSW wc{};
        if (!::GetClassInfoW(hinst, kCustomizeWatchClass, &wc)) {
            wc.lpfnWndProc = &customize_proxy_watch_wndproc;
            wc.hInstance = hinst;
            wc.lpszClassName = kCustomizeWatchClass;
            ::RegisterClassW(&wc);
        }
        watcher = ::CreateWindowExW(0, kCustomizeWatchClass, L"", 0, 0, 0, 0, 0,
                                    HWND_MESSAGE, nullptr, hinst, nullptr);
        if (watcher) {
            ::SetWindowLongPtrW(watcher, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
            ::SetTimer(watcher, kCustomizeWatchTimerId, 40u, nullptr);
        }
    }

    ~CustomizeProxyHostScope() {
        g_proxy_last_sc_close_tick = 0;
        if (watcher && ::IsWindow(watcher)) {
            ::KillTimer(watcher, kCustomizeWatchTimerId);
            ::SetWindowLongPtrW(watcher, GWLP_USERDATA, 0);
            ::DestroyWindow(watcher);
        }
        if (st.proxy_hwnd && ::IsWindow(st.proxy_hwnd) && ::IsWindowVisible(st.proxy_hwnd)) {
            ::ShowWindow(st.proxy_hwnd, SW_HIDE);
        }
    }
};

const abi::lib_data_type_info* core_type_for(uint32_t data_type) {
    const auto* lib = lib_for_data_type(data_type);
    if (!lib || !lib->info || !lib->info->m_pDataType) return nullptr;
    const uint32_t idx = (data_type & 0xFFFFu) - 1u;
    if (idx >= static_cast<uint32_t>(lib->info->m_nDataTypeCount)) return nullptr;
    return &lib->info->m_pDataType[idx];
}

// SEH 探测：逐个触碰组件类型属性表里的名称 / 说明 / 候选串指针。
// 部分第三方界面库（如 EXUI++ 自绘组件）的属性表含无效指针，直接解码会让 32 位沙盒崩溃，
// 之后所有 RPC 全部失败、属性表停留在上一个对象。探测失败时改走基础几何占位模式。
static bool seh_touch_cstr(const char* s) {
    if (!s) return true;
    if (reinterpret_cast<uintptr_t>(s) < 0x10000u) return false;
    __try {
        for (int n = 0; n < 65536; ++n) {
            if (s[n] == '\0') return true;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool seh_touch_zz(const char* s) {
    if (!s) return true;
    if (reinterpret_cast<uintptr_t>(s) < 0x10000u) return false;
    __try {
        int n = 0;
        while (n < 262144) {
            if (s[n] == '\0') {
                if (s[n + 1] == '\0') return true;
            }
            ++n;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool seh_touch_bytes(const void* p, size_t n) {
    if (!p || n == 0) return true;
    if (reinterpret_cast<uintptr_t>(p) < 0x10000u || n > 64u * 1024u * 1024u) return false;
    __try {
        const auto* b = static_cast<const volatile uint8_t*>(p);
        for (size_t off = 0; off < n; off += 4096) {
            (void)b[off];
        }
        (void)b[n - 1];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool seh_probe_arg_table(const abi::arg_info* args, int32_t count) {
    if (!args || count <= 0) return true;
    if (count > 256 || !seh_touch_bytes(args, static_cast<size_t>(count) * sizeof(abi::arg_info))) {
        return false;
    }
    for (int32_t i = 0; i < count; ++i) {
        const auto& a = args[i];
        if (!seh_touch_cstr(a.m_szName) || !seh_touch_cstr(a.m_szExplain)) {
            return false;
        }
    }
    return true;
}

static bool seh_probe_property_table(const abi::lib_data_type_info* dt) {
    if (!dt || !dt->m_pPropertyBegin || dt->m_nPropertyCount <= 0) return true;
    if (dt->m_nPropertyCount > 4096) return false;
    for (int32_t i = 0; i < dt->m_nPropertyCount; ++i) {
        const abi::unit_property* p = nullptr;
        __try {
            p = &dt->m_pPropertyBegin[i];
            volatile int16_t t = static_cast<int16_t>(p->m_shtType);
            (void)t;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
        if (!seh_touch_cstr(p->m_szName) || !seh_touch_cstr(p->m_szEgName) ||
            !seh_touch_cstr(p->m_szExplain) || !seh_touch_zz(p->m_szzPickStr)) {
            return false;
        }
    }
    return true;
}

template <typename Fn>
static Fn seh_get_interface(const abi::lib_data_type_info* dt, abi::InterfaceId id) {
    if (!dt || !dt->m_pfnGetInterface) return nullptr;
    __try {
        return abi::GetInterface<Fn>(dt, id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

static bool seh_get_property_data(abi::pfn_get_property_data_t fn, abi::hunit_t hunit,
                                  int32_t prop_idx, abi::unit_property_value* out_val,
                                  DWORD* out_exc = nullptr) {
    if (out_exc) *out_exc = 0;
    if (!fn || !hunit || !out_val) return false;
    __try {
        return fn(hunit, prop_idx, out_val) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (out_exc) *out_exc = ::GetExceptionCode();
        return false;
    }
}

static bool seh_set_property_data(abi::pfn_notify_property_changed_t fn, abi::hunit_t hunit,
                                  int32_t prop_idx, abi::unit_property_value* val,
                                  char** tip_raw, abi::bool_t* out_need_recreate,
                                  DWORD* out_exc = nullptr) {
    if (out_exc) *out_exc = 0;
    if (out_need_recreate) *out_need_recreate = 0;
    if (!fn || !hunit || !val) return false;
    __try {
        const abi::bool_t r = fn(hunit, prop_idx, val, tip_raw);
        if (out_need_recreate) *out_need_recreate = r;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (out_exc) *out_exc = ::GetExceptionCode();
        return false;
    }
}

static HGLOBAL seh_get_all_property_data(abi::pfn_get_all_property_data_t fn, abi::hunit_t hunit) {
    if (!fn || !hunit) return nullptr;
    __try {
        return reinterpret_cast<HGLOBAL>(fn(hunit));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

using PfnWin32ConvertDesignProperties = HGLOBAL(__cdecl*)(int32_t, abi::byte_t*, int32_t*, int32_t);

static HGLOBAL seh_convert_design_properties(PfnWin32ConvertDesignProperties fn, int32_t type_idx,
                                             abi::byte_t* data, int32_t* size, int32_t to_gbk) {
    if (!fn || !data || !size || *size <= 0) return nullptr;
    __try {
        return fn(type_idx, data, size, to_gbk);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *size = 0;
        return nullptr;
    }
}

static bool seh_invoke_customize(abi::pfn_dlg_init_customize_data_t fn, abi::hunit_t hunit,
                                 int32_t prop_idx, abi::bool_t* modified) {
    if (!fn || !hunit || !modified) return false;
    __try {
        fn(hunit, prop_idx, modified, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *modified = 0;
        return false;
    }
}

// 无 C++ 展开对象的 SEH 包装：安全调用支持库的 GetNewInf / SysNotifyFunction，避免坏库打崩沙盒
bool seh_query_lib_info(HMODULE mod, abi::pfn_notify_sys_t notify_sys,
                        const abi::lib_info*& out_info, DWORD& out_exc_code) {
    out_info = nullptr;
    out_exc_code = 0;
    __try {
        auto get_inf = reinterpret_cast<abi::pfn_get_lib_info_t>(
            ::GetProcAddress(mod, abi::kFuncNameGetLibInfo));
        if (!get_inf) return false;
        const abi::lib_info* info = get_inf();
        if (!info || !abi::is_supported_lib_format_ver(info->m_dwLibFormatVer)) return false;
        if (notify_sys && info->m_pfnNotify) {
            info->m_pfnNotify(abi::NotifyLib::SysNotifyFunction,
                              reinterpret_cast<abi::notify_param_t>(notify_sys), 0);
        }
        out_info = info;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_exc_code = ::GetExceptionCode();
        out_info = nullptr;
        return false;
    }
}

abi::notify_ret_t notify_window(abi::NotifyLib code, abi::notify_param_t a0, abi::notify_param_t a1) {
    const auto* lib = lib_for_data_type(window_root_type());
    if (!lib || !lib->info->m_pfnNotify) return 0;
    return lib->info->m_pfnNotify(code, a0, a1);
}

abi::notify_ret_t WINAPI host_notify_sys(abi::NotifySys cmd, abi::notify_param_t a0, abi::notify_param_t a1) {
    switch (cmd) {
        case abi::NotifySys::NesGetMainHwnd:
            if (g_host_main_proxy_hwnd && ::IsWindow(g_host_main_proxy_hwnd)) {
                return abi::NotifyPtr(g_host_main_proxy_hwnd);
            }
            return abi::NotifyPtr(g_ide_main_hwnd);
        case abi::NotifySys::NasGetFormObjectMap:
            return abi::NotifyPtr(&g_empty_form_map);
        case abi::NotifySys::NasGetLibDataTypeInfo:
            return abi::NotifyPtr(core_type_for(static_cast<uint32_t>(a0)));
        case abi::NotifySys::NasGetLangId:
            return static_cast<abi::notify_ret_t>(g_core.language);
        case abi::NotifySys::NasGetVer:
            return static_cast<abi::notify_ret_t>(0x00060000u);
        case abi::NotifySys::NasGetHbitmap: {
            if (!a0 || static_cast<int>(a1) <= 0) return 0;
            // 位图与 HUNIT 均归加载该窗体的窗口提供者所有。
            if (const auto r = notify_window(abi::NotifyLib::NasGetHbitmap, a0, a1); r != 0) {
                return r;
            }
            // 兼容传统 32 位 krnln.fne 导出函数 GetHBitmap
            if (!g_core.module || !is_legacy_core(g_core.info)) return 0;
            using GetHBitmapFn = HBITMAP(WINAPI*)(const void*, int);
            auto fn = reinterpret_cast<GetHBitmapFn>(::GetProcAddress(g_core.module, "GetHBitmap"));
            return fn ? abi::NotifyPtr(fn(reinterpret_cast<const void*>(a0), static_cast<int>(a1))) : 0;
        }
        case abi::NotifySys::NasGetJsonVTable:
            return g_core.info && g_core.info->m_pfnNotify ?
                g_core.info->m_pfnNotify(abi::NotifyLib::NasGetJsonVTable, a0, a1) : 0;
        case abi::NotifySys::NasGetPicDataType:
        case abi::NotifySys::NasDecodeImageRgba:
        case abi::NotifySys::NasFreeDecodedImage:
        case abi::NotifySys::NasCreateCwndObjectFromHwnd:
        case abi::NotifySys::NasDeleteCwndObject:
        case abi::NotifySys::NasDetachCwndObject:
        case abi::NotifySys::NasGetHwndOfCwndObject:
        case abi::NotifySys::NasAttachCwndObject:
            return notify_window(static_cast<abi::NotifyLib>(abi::Raw(cmd)), a0, a1);
        case abi::NotifySys::NrsChkTabVisible:
            on_host_chk_tab_visible_by_id(static_cast<uint32_t>(a0), static_cast<uint32_t>(a1));
            return 0;
        default:
            return 0;
    }
}

bool probe_core_cwnd(abi::pfn_notify_lib_t notify) {
    if (!notify || notify(abi::NotifyLib::NasGetHwndOfCwndObject, 0, 0) != 0) return false;
    HWND w = ::CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
    if (!w) return false;
    const auto hwnd = abi::NotifyPtr(w);
    const auto first = notify(abi::NotifyLib::NasCreateCwndObjectFromHwnd, hwnd, 0);
    bool ok = false;
    if (first && first != abi::nr_err) {
        const auto got = notify(abi::NotifyLib::NasGetHwndOfCwndObject, first, 0);
        const auto det = notify(abi::NotifyLib::NasDetachCwndObject, first, 0);
        notify(abi::NotifyLib::NasDeleteCwndObject, first, 0);
        ok = (got == hwnd && det == hwnd);
    }
    ::DestroyWindow(w);
    return ok;
}

bool is_legacy_format_for_data_type(uint32_t data_type) {
    const auto* lib = lib_for_data_type(data_type);
    return lib && lib->info && abi::is_legacy_lib_format_ver(lib->info->m_dwLibFormatVer);
}

HWND seh_read_legacy_cwnd_hwnd(abi::hunit_t hunit) {
#if defined(_WIN32) && !defined(_WIN64)
    if (hunit < 0x10000u) return nullptr;
    HWND candidate = nullptr;
    __try {
        // 老 32 位 VC6/MFC42 支持库（m_dwLibFormatVer <= 20000101）未调 1007 而是直接返回 CWnd* 时，
        // m_hWnd 固定位于对象起始地址 +0x1C 偏移处。
        candidate = *reinterpret_cast<HWND const*>(static_cast<uintptr_t>(hunit) + 0x1Cu);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
    return (candidate && ::IsWindow(candidate)) ? candidate : nullptr;
#else
    (void)hunit;
    return nullptr;
#endif
}

HWND hwnd_of_hunit(abi::hunit_t hunit, uint32_t data_type = 0) {
    if (!hunit) return nullptr;
    if (HWND hw = reinterpret_cast<HWND>(notify_window(abi::NotifyLib::NasGetHwndOfCwndObject, hunit, 0))) {
        return hw;
    }
    if (data_type != 0 && is_legacy_format_for_data_type(data_type)) {
        return seh_read_legacy_cwnd_hwnd(hunit);
    }
    return nullptr;
}

void destroy_hunit(abi::hunit_t hunit, uint32_t data_type = 0) {
    if (!hunit) return;
    if (notify_window(abi::NotifyLib::NasGetHwndOfCwndObject, hunit, 0) != 0) {
        notify_window(abi::NotifyLib::NasDeleteCwndObject, hunit, 0);
        return;
    }
    if (data_type != 0 && is_legacy_format_for_data_type(data_type)) {
        if (HWND hw = seh_read_legacy_cwnd_hwnd(hunit); hw && ::IsWindow(hw)) {
            ::DestroyWindow(hw);
        }
    }
}

static bool is_readable_mem_range(const void* ptr, size_t bytes) {
    if (!ptr || bytes == 0) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (::VirtualQuery(ptr, &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) return false;
    constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & kReadMask) == 0) return false;
    const auto base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
    const auto addr = reinterpret_cast<uintptr_t>(ptr);
    return addr >= base && (base + mbi.RegionSize - addr) >= bytes;
}

static const edk::platform::platform_support_table* seh_query_platform_table(const abi::lib_info* info) {
    if (!info || !info->m_pfnNotify) return nullptr;
    __try {
        const auto r = info->m_pfnNotify(abi::NotifyLib::NasGetPlatformTable, 0, 0);
        const auto raw = static_cast<uintptr_t>(r);
        if (r == 0 || r == abi::Raw(abi::NotifyResult::Err) || raw < 0x10000u ||
            raw > (static_cast<uintptr_t>(-1) - 0x10000u)) {
            return nullptr;
        }
        return reinterpret_cast<const edk::platform::platform_support_table*>(raw);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

static std::optional<edk::platform::TableSnapshot> query_platform_table_safe(const abi::lib_info* info) {
    const auto* tbl = seh_query_platform_table(info);
    if (!tbl || !is_readable_mem_range(tbl, sizeof(edk::platform::platform_support_table))) return std::nullopt;
    if (!edk::platform::is_valid_table(tbl)) return std::nullopt;
    if (tbl->override_count > 0u &&
        !is_readable_mem_range(tbl->overrides,
                               static_cast<size_t>(tbl->override_count) * sizeof(edk::platform::platform_override))) {
        return std::nullopt;
    }
    return edk::platform::TableSnapshot::from_abi_table(*tbl);
}

void write_lib_summary(WireWriter& w, const abi::lib_info* info, const std::string& file_name,
                       const std::string& path_utf8, uint32_t slot, bool cwnd_ok) {
    const abi::lang lang = info ? static_cast<abi::lang>(info->m_nLanguage) : abi::lang::gbk;
    auto safe_dec = [&](const char* s) -> std::string {
        if (!s || !seh_touch_cstr(s)) return {};
        return decode_lib_str(s, lang);
    };
    w.str(file_name);
    w.str(path_utf8);
    w.str(info ? safe_dec(info->m_szName) : std::string{});
    w.str(info ? safe_dec(info->m_szGuid) : std::string{});
    w.str(info ? safe_dec(info->m_szExplain) : std::string{});
    w.i32(info ? info->m_nMajorVersion : 0);
    w.i32(info ? info->m_nMinorVersion : 0);
    w.u32(static_cast<uint32_t>(lang));
    w.i32(info ? info->m_nCmdCount : 0);
    w.i32(info ? info->m_nDataTypeCount : 0);
    w.i32(info ? info->m_nLibConstCount : 0);
    w.b(cwnd_ok);

    // Categories (m_szzCategory double-NUL list)
    std::vector<std::string> cats;
    if (info && info->m_szzCategory && seh_touch_zz(info->m_szzCategory)) {
        const char* p = info->m_szzCategory;
        while (*p) {
            cats.push_back(safe_dec(p));
            p += std::strlen(p) + 1;
        }
    }
    w.u32(static_cast<uint32_t>(cats.size()));
    for (const auto& c : cats) w.str(c);

    // Window units
    struct Wu {
        uint32_t dt; std::string name, en, exp; bool cont, win; int32_t pc, ec; uint8_t extra_flags;
    };
    std::vector<Wu> units;
    if (info && info->m_pDataType && info->m_nDataTypeCount > 0 &&
        seh_touch_bytes(info->m_pDataType, static_cast<size_t>(info->m_nDataTypeCount) * sizeof(abi::lib_data_type_info))) {
        for (int32_t i = 0; i < info->m_nDataTypeCount; ++i) {
            const auto& dt = info->m_pDataType[i];
            if (!abi::HasFlag(dt.m_dwState, abi::DataTypeState::WindowUnit)) continue;
            if (abi::HasFlag(dt.m_dwState, abi::DataTypeState::Hidden)) continue;
            const uint32_t code = (slot << 16) | static_cast<uint32_t>(i + 1);
            const bool is_win = i == 0 && (is_win32_provider(info) || is_legacy_core(info));
            uint8_t extra_fl = 0;
            if (abi::HasFlag(dt.m_dwState, abi::DataTypeState::FunctionProvider)) extra_fl |= 0x01u;
            if (abi::HasFlag(dt.m_dwState, abi::DataTypeState::TabUnit)) extra_fl |= 0x02u;
            units.push_back(Wu{
                code,
                safe_dec(dt.m_szName),
                safe_dec(dt.m_szEgName),
                safe_dec(dt.m_szExplain),
                abi::HasFlag(dt.m_dwState, abi::DataTypeState::Container),
                is_win,
                dt.m_nPropertyCount,
                dt.m_nEventCount,
                extra_fl
            });
        }
    }
    w.u32(static_cast<uint32_t>(units.size()));
    for (const auto& u : units) {
        w.u32(u.dt);
        w.str(u.name);
        w.str(u.en);
        w.str(u.exp);
        w.b(u.cont);
        w.b(u.win);
        w.i32(u.pc);
        w.i32(u.ec);
    }
    for (const auto& u : units) {
        w.u8(u.extra_flags);
    }
    w.u32(info ? abi::Raw(info->m_dwState) : 0u);
    uint64_t ext_os = 0ull;
    if (info) {
        if (const auto pt = query_platform_table_safe(info)) {
            const auto abi_tbl = pt->as_abi_table();
            ext_os = edk::platform::resolve_library_os(abi::Raw(info->m_dwState), &abi_tbl);
        } else {
            ext_os = edk::platform::resolve_library_os(abi::Raw(info->m_dwState), nullptr);
        }
    }
    w.u64(ext_os);
}

struct LiveUnit {
    uint32_t             id = 0;
    uint32_t             parent_id = 0;
    uint32_t             data_type = 0;
    std::string          name;
    std::string          type_name;
    abi::hunit_t         hunit = 0;
    HWND                 hwnd = nullptr;
    int32_t              left = 0, top = 0, width = 0, height = 0;
    std::string          tag;
    bool                 visible = true;
    bool                 disabled = false;
    std::vector<uint8_t> cursor_data = {0, 0, 0, 0};
    bool                 is_placeholder = false;
    std::vector<uint8_t> raw_props;
    int32_t              tab_page = 0;       // 所在父选择夹的子夹页索引（0 起）
    int32_t              tab_page_count = 0; // 选择夹自身的子夹总数（非选择夹为 0）
    bool                 design_visible = true; // 设计态有效可见性（处于非当前子夹时为 false）
};

constexpr wchar_t kMissingUnitPlaceholderClass[] = L"EasyCoreMissingUnitPlaceholder";

LRESULT CALLBACK missing_unit_placeholder_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = ::BeginPaint(hwnd, &ps);
        RECT rc{};
        ::GetClientRect(hwnd, &rc);
        HBRUSH bg = ::CreateSolidBrush(RGB(255, 255, 255));
        ::FillRect(hdc, &rc, bg);
        ::DeleteObject(bg);
        HPEN pen = ::CreatePen(PS_SOLID, 1, RGB(145, 145, 145));
        HGDIOBJ old_pen = ::SelectObject(hdc, pen);
        HGDIOBJ old_br = ::SelectObject(hdc, ::GetStockObject(HOLLOW_BRUSH));
        ::Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        ::SelectObject(hdc, old_br);
        ::SelectObject(hdc, old_pen);
        ::DeleteObject(pen);

        static HFONT s_ph_font = []() {
            LOGFONTW lf{};
            lf.lfHeight = -14;
            lf.lfWeight = FW_BOLD;
            lf.lfCharSet = DEFAULT_CHARSET;
            lf.lfQuality = CLEARTYPE_QUALITY;
            wcsncpy_s(lf.lfFaceName, L"Microsoft YaHei UI", _TRUNCATE);
            return ::CreateFontIndirectW(&lf);
        }();
        HGDIOBJ old_font = s_ph_font ? ::SelectObject(hdc, s_ph_font) : nullptr;
        ::SetBkMode(hdc, TRANSPARENT);
        ::SetTextColor(hdc, RGB(208, 24, 24));
        RECT tr = rc;
        ::InflateRect(&tr, -4, -1);
        wchar_t label[256]{};
        if (::GetWindowTextW(hwnd, label, 256) <= 0) {
            wcsncpy_s(label, L"因所在支持库载入出错而无法创建", _TRUNCATE);
        }
        ::DrawTextW(hdc, label, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (old_font) ::SelectObject(hdc, old_font);
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

struct LiveForm {
    uint32_t                  form_id = 0;
    HWND                      host_hwnd = nullptr;
    std::vector<LiveUnit>     units;
    uint32_t                  next_unit_id = 0x16010002u;
    int32_t                   width = 480;
    int32_t                   height = 320;
    bool                      show_grid = true;
    int32_t                   grid_w = 8;
    int32_t                   grid_h = 8;
    bool                      has_loaded_props = false;
    bool                      client_changed = false;
    bool                      flushing_children = false;
    bool                      syncing_tab_vis = false;
    LONG_PTR                  base_wndproc = 0;
    std::string               title;
    std::vector<std::wstring> design_menu_titles;

    void destroy();
    ~LiveForm() { destroy(); }
};

constexpr int32_t  kDesignMenuBarHeight  = 20;
constexpr UINT_PTR kDesignMenuSubclassId = 0x45434D42u;

void paint_design_menu_bar(HWND hwnd, HDC hdc, const LiveForm* form) {
    if (!hwnd || !hdc || !form || form->design_menu_titles.empty()) return;
    RECT wr{}, cr{};
    POINT c0{0, 0};
    if (!::GetWindowRect(hwnd, &wr) || !::GetClientRect(hwnd, &cr) || !::ClientToScreen(hwnd, &c0)) return;
    const int bar_left   = static_cast<int>(c0.x - wr.left);
    const int bar_right  = bar_left + static_cast<int>(cr.right - cr.left);
    const int bar_bottom = static_cast<int>(c0.y - wr.top);
    const int bar_top    = bar_bottom - kDesignMenuBarHeight;
    if (bar_right <= bar_left || bar_top < 0) return;

    const RECT bar_rc{bar_left, bar_top, bar_right, bar_bottom};
    HBRUSH bg = ::CreateSolidBrush(::GetSysColor(COLOR_MENU));
    ::FillRect(hdc, &bar_rc, bg);
    ::DeleteObject(bg);

    HPEN line_pen = ::CreatePen(PS_SOLID, 1, RGB(212, 212, 212));
    HGDIOBJ old_pen = ::SelectObject(hdc, line_pen);
    ::MoveToEx(hdc, bar_left, bar_bottom - 1, nullptr);
    ::LineTo(hdc, bar_right, bar_bottom - 1);
    ::SelectObject(hdc, old_pen);
    ::DeleteObject(line_pen);

    static HFONT s_menu_font = []() {
        LOGFONTW lf{};
        lf.lfHeight = -12;
        lf.lfWeight = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = CLEARTYPE_QUALITY;
        wcsncpy_s(lf.lfFaceName, L"Microsoft YaHei UI", _TRUNCATE);
        return ::CreateFontIndirectW(&lf);
    }();
    HGDIOBJ old_font = s_menu_font ? ::SelectObject(hdc, s_menu_font) : nullptr;
    ::SetBkMode(hdc, TRANSPARENT);
    ::SetTextColor(hdc, ::GetSysColor(COLOR_MENUTEXT));

    int x = bar_left + 7;
    for (const auto& title : form->design_menu_titles) {
        if (x >= bar_right - 4) break;
        RECT calc{0, 0, 0, kDesignMenuBarHeight};
        ::DrawTextW(hdc, title.c_str(), -1, &calc, DT_CALCRECT | DT_SINGLELINE);
        const int tw = static_cast<int>(calc.right - calc.left);
        RECT item_rc{x, bar_top, std::min(bar_right - 2, x + tw + 4), bar_bottom - 1};
        ::DrawTextW(hdc, title.c_str(), -1, &item_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        x += tw + 14;
    }
    if (old_font) ::SelectObject(hdc, old_font);
}

LRESULT CALLBACK design_form_menu_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                                UINT_PTR uid, DWORD_PTR dwRef) {
    auto* form = reinterpret_cast<LiveForm*>(dwRef);
    if (msg == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, design_form_menu_subclass_proc, uid);
        return ::DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (msg == WM_NCCALCSIZE) {
        const LRESULT r = ::DefSubclassProc(hwnd, msg, wp, lp);
        if (form && !form->design_menu_titles.empty()) {
            RECT* rc = wp ? &reinterpret_cast<NCCALCSIZE_PARAMS*>(lp)->rgrc[0]
                          : reinterpret_cast<RECT*>(lp);
            if (rc && rc->top + kDesignMenuBarHeight < rc->bottom) {
                rc->top += kDesignMenuBarHeight;
            }
        }
        return r;
    }
    if (msg == WM_NCPAINT) {
        const LRESULT r = ::DefSubclassProc(hwnd, msg, wp, lp);
        if (form && !form->design_menu_titles.empty()) {
            if (HDC hdc = ::GetWindowDC(hwnd)) {
                paint_design_menu_bar(hwnd, hdc, form);
                ::ReleaseDC(hwnd, hdc);
            }
        }
        return r;
    }
    if (msg == WM_PRINT) {
        const LRESULT r = ::DefSubclassProc(hwnd, msg, wp, lp);
        if (form && !form->design_menu_titles.empty() && (lp & PRF_NONCLIENT) != 0) {
            paint_design_menu_bar(hwnd, reinterpret_cast<HDC>(wp), form);
        }
        return r;
    }
    return ::DefSubclassProc(hwnd, msg, wp, lp);
}

void install_or_refresh_design_menu_bar(LiveForm& form, bool repaint = true) {
    if (form.units.empty() || !form.units.front().hwnd || !::IsWindow(form.units.front().hwnd)) return;
    HWND fhwnd = form.units.front().hwnd;
    ::SetWindowSubclass(fhwnd, design_form_menu_subclass_proc, kDesignMenuSubclassId,
                        reinterpret_cast<DWORD_PTR>(&form));
    if (form.base_wndproc == 0) {
        form.base_wndproc = ::GetWindowLongPtrW(fhwnd, GWLP_WNDPROC);
    }
    const UINT swp_flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED |
                           (repaint ? 0u : SWP_NOREDRAW);
    ::SetWindowPos(fhwnd, nullptr, 0, 0, 0, 0, swp_flags);
    if (repaint) {
        ::RedrawWindow(fhwnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    }
}

void LiveForm::destroy() {
    if (!units.empty() && units.front().hwnd && ::IsWindow(units.front().hwnd)) {
        ::RemoveWindowSubclass(units.front().hwnd, design_form_menu_subclass_proc, kDesignMenuSubclassId);
    }
    for (size_t i = units.size(); i-- > 0;) {
        if (units[i].hunit) {
            destroy_hunit(units[i].hunit, units[i].data_type);
        } else if (units[i].hwnd && ::IsWindow(units[i].hwnd)) {
            ::DestroyWindow(units[i].hwnd);
        }
    }
    units.clear();
    if (host_hwnd && ::IsWindow(host_hwnd)) {
        ::SetWindowLongPtrW(host_hwnd, GWLP_USERDATA, 0);
        ::DestroyWindow(host_hwnd);
    }
    host_hwnd = nullptr;
}

bool is_win32_auto_dock_control(HWND hwnd) {
    if (!hwnd || !::IsWindow(hwnd)) return false;
    wchar_t cls[64]{};
    if (::GetClassNameW(hwnd, cls, 64) <= 0) return false;
    if (::_wcsicmp(cls, L"ToolbarWindow32") == 0 ||
        ::_wcsicmp(cls, L"msctls_statusbar32") == 0) {
        const LONG style = ::GetWindowLongW(hwnd, GWL_STYLE);
        return (style & CCS_NOPARENTALIGN) == 0;
    }
    return false;
}

void reposition_docked_children(LiveForm& form) {
    if (form.units.size() <= 1) return;
    for (size_t i = 1; i < form.units.size(); ++i) {
        HWND h = form.units[i].hwnd;
        if (is_win32_auto_dock_control(h)) {
            ::SendMessageW(h, WM_SIZE, 0, 0);
        }
    }
}

// IsWindowVisible 还会检查设计窗体以外的祖先，隔离桌面上会漏掉已停靠的工具条。
// 只同步窗体内可见的子项，隐藏容器中的控件仍保留设计坐标。
bool visible_in_design_form(HWND child, HWND root) {
    for (HWND h = child; h; h = ::GetAncestor(h, GA_PARENT)) {
        if (!(::GetWindowLongW(h, GWL_STYLE) & WS_VISIBLE)) return false;
        if (h == root) return true;
    }
    return false;
}

void sync_child_rects_from_hwnds(LiveForm& form) {
    if (form.units.size() <= 1) return;
    HWND root_hwnd = form.units.front().hwnd;
    if (!root_hwnd || !::IsWindow(root_hwnd)) return;
    std::unordered_set<HWND> owned_hwnds;
    owned_hwnds.reserve(form.units.size());
    owned_hwnds.insert(root_hwnd);
    for (size_t i = 1; i < form.units.size(); ++i) {
        if (form.units[i].hwnd) owned_hwnds.insert(form.units[i].hwnd);
    }
    for (size_t i = 1; i < form.units.size(); ++i) {
        auto& u = form.units[i];
        if (!visible_in_design_form(u.hwnd, root_hwnd)) continue;
        HWND parent_hwnd = ::GetParent(u.hwnd);
        if (!parent_hwnd || !::IsWindow(parent_hwnd)) continue;
        if (owned_hwnds.find(parent_hwnd) == owned_hwnds.end()) continue;
        RECT wr{};
        if (!::GetWindowRect(u.hwnd, &wr)) continue;
        const int32_t rw = static_cast<int32_t>(wr.right - wr.left);
        const int32_t rh = static_cast<int32_t>(wr.bottom - wr.top);
        if (rw <= 0 || rh <= 0) continue;
        ::MapWindowPoints(nullptr, parent_hwnd, reinterpret_cast<LPPOINT>(&wr), 2);
        u.left = static_cast<int32_t>(wr.left);
        u.top = static_cast<int32_t>(wr.top);
        u.width = rw;
        u.height = rh;
    }
}

void sync_form_zorder(const LiveForm& form) {
    if (form.units.size() <= 1) return;
    // Align Win32 child Z-order with .e form.units order and ert runtime:
    // smaller index = higher Z-order (GW_CHILD / topmost), larger index = lower (bottommost).
    std::unordered_map<HWND, HWND> prev_by_parent;
    prev_by_parent.reserve(form.units.size());
    for (size_t i = 1; i < form.units.size(); ++i) {
        HWND chwnd = form.units[i].hwnd;
        if (!chwnd || !::IsWindow(chwnd)) continue;
        HWND parent = ::GetParent(chwnd);
        if (!parent || !::IsWindow(parent)) continue;
        auto it = prev_by_parent.find(parent);
        HWND insert_after = (it != prev_by_parent.end()) ? it->second : HWND_TOP;
        ::SetWindowPos(chwnd, insert_after, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOREDRAW);
        prev_by_parent[parent] = chwnd;
    }
}

std::vector<uint32_t> compute_unit_zorder_ranks(const LiveForm& form) {
    std::vector<uint32_t> ranks(form.units.size(), 0u);
    if (form.units.size() <= 1) return ranks;
    std::unordered_map<HWND, size_t> hwnd_to_idx;
    hwnd_to_idx.reserve(form.units.size());
    std::vector<HWND> parents;
    for (size_t i = 1; i < form.units.size(); ++i) {
        ranks[i] = static_cast<uint32_t>(i);
        HWND chwnd = form.units[i].hwnd;
        if (!chwnd || !::IsWindow(chwnd)) continue;
        hwnd_to_idx[chwnd] = i;
        HWND parent = ::GetParent(chwnd);
        if (parent && ::IsWindow(parent) &&
            std::find(parents.begin(), parents.end(), parent) == parents.end()) {
            parents.push_back(parent);
        }
    }
    for (HWND parent : parents) {
        uint32_t rank = 0;
        for (HWND ch = ::GetTopWindow(parent); ch; ch = ::GetWindow(ch, GW_HWNDNEXT)) {
            auto it = hwnd_to_idx.find(ch);
            if (it != hwnd_to_idx.end()) {
                ranks[it->second] = rank++;
            }
        }
    }
    return ranks;
}

bool is_tab_unit_type(uint32_t data_type) {
    const abi::lib_data_type_info* dt = core_type_for(data_type);
    return dt && abi::HasFlag(dt->m_dwState, abi::DataTypeState::TabUnit);
}

bool is_tab_cur_prop(const abi::lib_data_type_info* dt, int32_t prop_index) {
    if (!dt || !abi::HasFlag(dt->m_dwState, abi::DataTypeState::TabUnit)) return false;
    if (!dt->m_pPropertyBegin || prop_index < kHostPublicPropCount || prop_index >= dt->m_nPropertyCount) {
        return false;
    }
    const auto& p = dt->m_pPropertyBegin[prop_index];
    if (p.m_shtType != abi::PropertyKind::Int) return false;
    if (prop_index == kHostPublicPropCount + 4) return true;
    const char* eg = p.m_szEgName;
    return eg && seh_touch_cstr(eg) && (std::strcmp(eg, "CurTab") == 0 || std::strcmp(eg, "PageIndex") == 0);
}

int32_t query_tab_count(const LiveUnit& u) {
    int32_t cnt = 0;
    if (u.hwnd && ::IsWindow(u.hwnd)) {
        cnt = static_cast<int32_t>(::SendMessageW(u.hwnd, TCM_GETITEMCOUNT, 0, 0));
    }
    if (cnt <= 0) cnt = u.tab_page_count;
    return std::max<int32_t>(0, cnt);
}

int32_t query_tab_cur_sel(const LiveUnit& u) {
    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
    if (dt && u.hunit && is_tab_cur_prop(dt, kHostPublicPropCount + 4)) {
        if (auto get_prop = seh_get_interface<abi::pfn_get_property_data_t>(dt, abi::InterfaceId::GetPropertyData)) {
            abi::unit_property_value val{};
            DWORD exc = 0;
            if (seh_get_property_data(get_prop, u.hunit, 4, &val, &exc) && val.m_int >= 0) {
                return val.m_int;
            }
        }
    }
    if (u.hwnd && ::IsWindow(u.hwnd)) {
        const int32_t sel = static_cast<int32_t>(::SendMessageW(u.hwnd, TCM_GETCURSEL, 0, 0));
        if (sel >= 0) return sel;
    }
    return 0;
}

void sync_tab_children_visibility(LiveForm& form) {
    if (form.units.size() <= 1 || form.syncing_tab_vis) return;
    form.syncing_tab_vis = true;
    std::unordered_map<uint32_t, size_t> id_to_idx;
    id_to_idx.reserve(form.units.size());
    for (size_t i = 0; i < form.units.size(); ++i) {
        if (form.units[i].id != 0u) id_to_idx[form.units[i].id] = i;
    }
    std::unordered_map<size_t, int32_t> tab_cur_sel;
    for (size_t i = 1; i < form.units.size(); ++i) {
        if (is_tab_unit_type(form.units[i].data_type)) {
            const int32_t cnt = query_tab_count(form.units[i]);
            if (cnt > 0) form.units[i].tab_page_count = cnt;
            tab_cur_sel[i] = query_tab_cur_sel(form.units[i]);
        }
    }
    form.units[0].design_visible = true;
    if (tab_cur_sel.empty()) {
        for (size_t i = 1; i < form.units.size(); ++i) form.units[i].design_visible = true;
        form.syncing_tab_vis = false;
        return;
    }
    std::unordered_set<HWND> dirty_tabs;
    for (size_t i = 1; i < form.units.size(); ++i) {
        auto& u = form.units[i];
        auto pit = id_to_idx.find(u.parent_id);
        if (pit == id_to_idx.end()) continue;
        auto tit = tab_cur_sel.find(pit->second);
        if (tit == tab_cur_sel.end()) continue;
        const bool on_cur = (std::max<int32_t>(0, u.tab_page) == tit->second);
        if (u.hwnd && ::IsWindow(u.hwnd)) {
            const bool is_vis = (::GetWindowLongW(u.hwnd, GWL_STYLE) & WS_VISIBLE) != 0;
            if (is_vis != on_cur) {
                ::ShowWindow(u.hwnd, on_cur ? SW_SHOWNA : SW_HIDE);
                HWND th = form.units[pit->second].hwnd;
                if (th && ::IsWindow(th)) dirty_tabs.insert(th);
            }
        }
    }
    for (HWND th : dirty_tabs) {
        ::InvalidateRect(th, nullptr, TRUE);
    }
    for (size_t i = 1; i < form.units.size(); ++i) {
        bool vis = true;
        size_t cur = i;
        for (int hop = 0; hop < 32; ++hop) {
            const uint32_t pid = form.units[cur].parent_id;
            if (pid == 0u || pid == form.units[0].id) break;
            auto pit = id_to_idx.find(pid);
            if (pit == id_to_idx.end() || pit->second == cur) break;
            const size_t pidx = pit->second;
            if (auto tit = tab_cur_sel.find(pidx); tit != tab_cur_sel.end()) {
                if (std::max<int32_t>(0, form.units[cur].tab_page) != tit->second) {
                    vis = false;
                    break;
                }
            }
            cur = pidx;
        }
        form.units[i].design_visible = vis;
    }
    form.syncing_tab_vis = false;
}

std::vector<uint32_t> build_tab_child_ids(const LiveForm& form, size_t tab_idx,
                                          const std::vector<uint32_t>& ranks) {
    const auto& tab = form.units[tab_idx];
    const int32_t live_cnt = query_tab_count(tab);
    int32_t total_pages = std::max<int32_t>(1, std::max(live_cnt, tab.tab_page_count));
    std::vector<size_t> direct_children;
    for (size_t i = 1; i < form.units.size(); ++i) {
        if (form.units[i].parent_id == tab.id) {
            direct_children.push_back(i);
            const int32_t p = std::max<int32_t>(0, form.units[i].tab_page);
            if (p + 1 > total_pages) total_pages = p + 1;
        }
    }
    std::stable_sort(direct_children.begin(), direct_children.end(), [&](size_t a, size_t b) {
        const uint32_t za = a < ranks.size() ? ranks[a] : static_cast<uint32_t>(a);
        const uint32_t zb = b < ranks.size() ? ranks[b] : static_cast<uint32_t>(b);
        return za < zb;
    });
    std::vector<uint32_t> out;
    for (int32_t p = 0; p < total_pages; ++p) {
        if (p > 0) out.push_back(0u);
        for (size_t ci : direct_children) {
            if (std::max<int32_t>(0, form.units[ci].tab_page) == p) {
                out.push_back(form.units[ci].id);
            }
        }
    }
    return out;
}

void write_tab_child_ids_trailer(WireWriter& rep, const LiveForm& form,
                                 const std::vector<uint32_t>& ranks) {
    std::vector<std::pair<uint32_t, std::vector<uint32_t>>> tab_entries;
    for (size_t i = 1; i < form.units.size(); ++i) {
        if (!is_tab_unit_type(form.units[i].data_type)) continue;
        tab_entries.emplace_back(static_cast<uint32_t>(i), build_tab_child_ids(form, i, ranks));
    }
    rep.u32(static_cast<uint32_t>(tab_entries.size()));
    for (const auto& [uidx, cids] : tab_entries) {
        rep.u32(uidx);
        rep.u32(static_cast<uint32_t>(cids.size()));
        for (uint32_t cid : cids) rep.u32(cid);
    }
}

void write_live_units(WireWriter& w, const LiveForm& form) {
    w.u32(form.form_id);
    w.i32(form.width);
    w.i32(form.height);
    w.u32(static_cast<uint32_t>(form.units.size()));
    for (const auto& u : form.units) {
        w.u32(u.id);
        w.u32(u.parent_id);
        w.u32(u.data_type);
        w.str(u.name);
        w.str(u.type_name);
        w.i32(u.left);
        w.i32(u.top);
        w.i32(u.width);
        w.i32(u.height);
    }
    const auto ranks = compute_unit_zorder_ranks(form);
    for (uint32_t r : ranks) w.u32(r);
    for (const auto& u : form.units) w.u8(u.design_visible ? 1u : 0u);
}

struct GridDotBrushCache {
    int    step_x = 0;
    int    step_y = 0;
    HBRUSH brush = nullptr;

    HBRUSH get(int sx, int sy) {
        if (brush && step_x == sx && step_y == sy) return brush;
        if (brush) {
            ::DeleteObject(brush);
            brush = nullptr;
        }
        step_x = sx;
        step_y = sy;
        const size_t pixel_count = static_cast<size_t>(sx) * static_cast<size_t>(sy);
        std::vector<uint8_t> dib(sizeof(BITMAPINFOHEADER) + pixel_count * sizeof(uint32_t), 0u);
        auto* bih = reinterpret_cast<BITMAPINFOHEADER*>(dib.data());
        bih->biSize = sizeof(BITMAPINFOHEADER);
        bih->biWidth = sx;
        bih->biHeight = sy; // Bottom-up DIB: visual (0, 0) is row (sy - 1), col 0
        bih->biPlanes = 1;
        bih->biBitCount = 32;
        bih->biCompression = BI_RGB;
        auto* px = reinterpret_cast<uint32_t*>(dib.data() + sizeof(BITMAPINFOHEADER));
        std::fill(px, px + pixel_count, 0xFFFFFFFFu);
        px[static_cast<size_t>(sy - 1) * static_cast<size_t>(sx)] = 0xFF000000u;
        brush = ::CreateDIBPatternBrushPt(dib.data(), DIB_RGB_COLORS);
        return brush;
    }

    ~GridDotBrushCache() {
        if (brush) ::DeleteObject(brush);
    }
};

POINT compute_offscreen_host_pos(int32_t w, int32_t h) {
    // 禁止使用 (-32000, -32000)：该坐标既是 Windows 最小化哨兵，
    // 在 96-DPI 虚拟化与多屏负坐标桌面下经 DPI 放大还可能溢出 int16 范围，
    // 导致 DWM/PrintWindow 跳过子组件合成并呈现纯黑矩形。
    const int32_t vx = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int32_t vy = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int32_t vw = std::max<int32_t>(::GetSystemMetrics(SM_CXVIRTUALSCREEN), 1920);
    const int32_t vh = std::max<int32_t>(::GetSystemMetrics(SM_CYVIRTUALSCREEN), 1080);
    constexpr int32_t kSafeLimit = 15000;
    const int32_t right_x = vx + vw + 1024;
    if (right_x >= 0 && right_x + w <= kSafeLimit && vy >= -kSafeLimit && vy + h <= kSafeLimit) {
        return POINT{right_x, std::max<int32_t>(0, vy)};
    }
    const int32_t bottom_y = vy + vh + 1024;
    if (bottom_y >= 0 && bottom_y + h <= kSafeLimit) {
        return POINT{0, bottom_y};
    }
    return POINT{-12000, -12000};
}

bool is_dib_rect_all_black(const uint32_t* dib, int32_t dib_w, int32_t dib_h,
                           int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    x0 = std::clamp(x0, 0, dib_w);
    y0 = std::clamp(y0, 0, dib_h);
    x1 = std::clamp(x1, 0, dib_w);
    y1 = std::clamp(y1, 0, dib_h);
    if (x1 - x0 < 2 || y1 - y0 < 2) return false;
    for (int32_t y = y0; y < y1; ++y) {
        const uint32_t* row = dib + static_cast<size_t>(y) * static_cast<size_t>(dib_w);
        for (int32_t x = x0; x < x1; ++x) {
            if ((row[x] & 0x00FFFFFFu) != 0u) return false;
        }
    }
    return true;
}

uint64_t hash_dib_rect(const uint32_t* dib, int32_t dib_w, int32_t dib_h,
                       int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    x0 = std::clamp(x0, 0, dib_w);
    y0 = std::clamp(y0, 0, dib_h);
    x1 = std::clamp(x1, 0, dib_w);
    y1 = std::clamp(y1, 0, dib_h);
    uint64_t h = 14695981039346656037ull;
    for (int32_t y = y0; y < y1; ++y) {
        const uint32_t* row = dib + static_cast<size_t>(y) * static_cast<size_t>(dib_w);
        for (int32_t x = x0; x < x1; ++x) {
            h ^= static_cast<uint64_t>(row[x] & 0x00FFFFFFu);
            h *= 1099511628211ull;
        }
    }
    return h;
}

void paint_children_pure_gdi_rec(HWND parent, const RECT& form_wr, const RECT& clip_screen,
                                 HDC mem_dc, const uint32_t* dib,
                                 HDC fb_dc, const uint32_t* fb_bits, bool fb_valid,
                                 int32_t dib_w, int32_t dib_h, int depth = 0,
                                 bool skip_transparent_children = false) {
    if (!parent || depth > 16) return;
    HWND first = ::GetWindow(parent, GW_CHILD);
    if (!first) return;
    for (HWND hw = ::GetWindow(first, GW_HWNDLAST); hw && ::GetParent(hw) == parent;
         hw = ::GetWindow(hw, GW_HWNDPREV)) {
        if (!::IsWindow(hw) || !::IsWindowVisible(hw)) continue;
        RECT wr{};
        if (!::GetWindowRect(hw, &wr)) continue;
        RECT vis{};
        if (!::IntersectRect(&vis, &wr, &clip_screen)) continue;
        const int32_t x0 = std::clamp<int32_t>(vis.left - form_wr.left, 0, dib_w);
        const int32_t y0 = std::clamp<int32_t>(vis.top - form_wr.top, 0, dib_h);
        const int32_t x1 = std::clamp<int32_t>(vis.right - form_wr.left, 0, dib_w);
        const int32_t y1 = std::clamp<int32_t>(vis.bottom - form_wr.top, 0, dib_h);
        if (x1 <= x0 || y1 <= y0) continue;

        // 单独计算客户区矩形并校验客户区哈希，避免仅有 3D 非客户区边框的 WM_PAINT-only 控件（如农历日期框）误判为已绘制。
        int32_t cx0 = x0, cy0 = y0, cx1 = x1, cy1 = y1;
        RECT child_clip_screen = vis;
        RECT cr{};
        POINT c0{0, 0};
        if (::GetClientRect(hw, &cr) && ::ClientToScreen(hw, &c0)) {
            RECT cli_screen{c0.x + cr.left, c0.y + cr.top, c0.x + cr.right, c0.y + cr.bottom};
            RECT cli_vis{};
            if (::IntersectRect(&cli_vis, &cli_screen, &vis)) {
                child_clip_screen = cli_vis;
                const int32_t tx0 = std::clamp<int32_t>(cli_vis.left - form_wr.left, 0, dib_w);
                const int32_t ty0 = std::clamp<int32_t>(cli_vis.top - form_wr.top, 0, dib_h);
                const int32_t tx1 = std::clamp<int32_t>(cli_vis.right - form_wr.left, 0, dib_w);
                const int32_t ty1 = std::clamp<int32_t>(cli_vis.bottom - form_wr.top, 0, dib_h);
                if (tx1 > tx0 && ty1 > ty0) {
                    cx0 = tx0; cy0 = ty0; cx1 = tx1; cy1 = ty1;
                }
            }
        }

        const bool is_transparent_proxy =
            skip_transparent_children && ((::GetWindowLongPtrW(hw, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0);
        if (!is_transparent_proxy) {
            const uint64_t before_hash = hash_dib_rect(dib, dib_w, dib_h, cx0, cy0, cx1, cy1);
            const int saved = ::SaveDC(mem_dc);
            ::IntersectClipRect(mem_dc, x0, y0, x1, y1);
            ::SetViewportOrgEx(mem_dc, wr.left - form_wr.left, wr.top - form_wr.top, nullptr);
            ::SendMessageW(hw, WM_PRINT, reinterpret_cast<WPARAM>(mem_dc),
                           PRF_NONCLIENT | PRF_ERASEBKGND | PRF_CLIENT);
            if (saved) ::RestoreDC(mem_dc, saved);
            ::GdiFlush();

            const uint64_t after_hash = hash_dib_rect(dib, dib_w, dib_h, cx0, cy0, cx1, cy1);
            if (after_hash == before_hash && fb_valid && fb_dc && fb_bits) {
                if (!is_dib_rect_all_black(fb_bits, dib_w, dib_h, cx0, cy0, cx1, cy1)) {
                    const uint64_t fb_hash = hash_dib_rect(fb_bits, dib_w, dib_h, cx0, cy0, cx1, cy1);
                    if (fb_hash != before_hash) {
                        ::BitBlt(mem_dc, cx0, cy0, cx1 - cx0, cy1 - cy0, fb_dc, cx0, cy0, SRCCOPY);
                        ::GdiFlush();
                    }
                }
            }
        }

        // 严格按底到顶 Z 序递归绘制容器内子控件以及原生复合子控件（如表头 SysHeader32、组合框 EDIT、农历框按钮）
        if (::GetWindow(hw, GW_CHILD) != nullptr && !::IsRectEmpty(&child_clip_screen)) {
            paint_children_pure_gdi_rec(hw, form_wr, child_clip_screen, mem_dc, dib,
                                        fb_dc, fb_bits, fb_valid, dib_w, dib_h, depth + 1,
                                        skip_transparent_children);
        }
    }
}

bool render_form_pure_gdi(LiveForm& form, HWND target, HDC mem_dc, void* dib_raw,
                          HDC fb_dc, void* fb_raw, int32_t w, int32_t h) {
    if (!target || !mem_dc || !dib_raw || w <= 0 || h <= 0) return false;
    const auto* dib = static_cast<const uint32_t*>(dib_raw);
    const auto* fb_bits = static_cast<const uint32_t*>(fb_raw);

    // 1. 先用 PrintWindow(target) 采集一份到 fb_dc：保留激活态蓝色标题栏、边框、设计菜单栏，
    //    同时为第三方自绘/换肤窗体（如 Exui 窗口Ex）和仅处理 WM_PAINT 的自定义控件保留整帧快照。
    bool fb_valid = false;
    if (fb_dc && fb_raw) {
        std::memset(fb_raw, 0x00, static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
        if (::PrintWindow(target, fb_dc, 0) != FALSE) {
            ::GdiFlush();
            if (!is_dib_rect_all_black(fb_bits, w, h, 0, 0, w, h)) {
                ::BitBlt(mem_dc, 0, 0, w, h, fb_dc, 0, 0, SRCCOPY);
                ::GdiFlush();
                fb_valid = true;
            }
        }
    }
    if (!fb_valid) {
        const bool prev_flush = form.flushing_children;
        form.flushing_children = true;
        ::SendMessageW(target, WM_PRINT, reinterpret_cast<WPARAM>(mem_dc),
                       PRF_NONCLIENT | PRF_ERASEBKGND | PRF_CLIENT);
        form.flushing_children = prev_flush;
        ::GdiFlush();
    }

    RECT form_wr{};
    if (!::GetWindowRect(target, &form_wr)) return true;
    RECT form_clip = form_wr;
    RECT cr{};
    POINT c0{0, 0};
    int32_t cli_x = 0, cli_y = 0, cli_w = w, cli_h = h;
    if (::GetClientRect(target, &cr) && ::ClientToScreen(target, &c0)) {
        RECT cli_screen{c0.x + cr.left, c0.y + cr.top, c0.x + cr.right, c0.y + cr.bottom};
        ::IntersectRect(&form_clip, &form_wr, &cli_screen);
        cli_x = static_cast<int32_t>(c0.x - form_wr.left);
        cli_y = static_cast<int32_t>(c0.y - form_wr.top);
        cli_w = static_cast<int32_t>(cr.right - cr.left);
        cli_h = static_cast<int32_t>(cr.bottom - cr.top);
    }

    // 若第三方界面库（如 Exui 窗口Ex）子类化了设计窗体并接管 WM_PAINT/WM_NCCALCSIZE，
    // 其子类通常不处理 WM_PRINTCLIENT，发送 WM_PRINTCLIENT 会穿透回底层 WTWindow 并用灰底+8x8点阵
    // 冲掉整个自绘标题栏、皮肤和画布。此时直接保留第 1 步 PrintWindow 采集的完整自绘画布，
    // 并仅对非 WS_EX_TRANSPARENT 的原生 Win32 子控件继续走纯 CPU WM_PRINT 叠加。
    const LONG_PTR cur_wndproc = ::GetWindowLongPtrW(target, GWLP_WNDPROC);
    const bool form_subclassed = (form.base_wndproc != 0 && cur_wndproc != form.base_wndproc);

    // 2. 对未被第三方子类化的标准 Win32 窗体，用纯 CPU WM_PRINTCLIENT 重刷干净底色与 8x8 网格点：
    //    保留第 1 步的激活蓝标题栏与设计菜单栏，同时彻底清除多屏下 PrintWindow 留下的
    //    WS_CLIPCHILDREN 纯黑镂空或旧帧残留，为透明标签/分组框/圆角按钮提供干净画布。
    if (!(form_subclassed && fb_valid) && cli_w > 0 && cli_h > 0) {
        const bool prev_flush = form.flushing_children;
        form.flushing_children = true;
        const int saved = ::SaveDC(mem_dc);
        ::IntersectClipRect(mem_dc, cli_x, cli_y, cli_x + cli_w, cli_y + cli_h);
        ::SetViewportOrgEx(mem_dc, cli_x, cli_y, nullptr);
        ::SendMessageW(target, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(mem_dc), PRF_CLIENT);
        if (saved) ::RestoreDC(mem_dc, saved);
        form.flushing_children = prev_flush;
        ::GdiFlush();
    }

    // 3. 严格按底到顶 Z 序对所有可见子控件执行纯 CPU WM_PRINT，
    //    彻底摆脱多屏/混合 DPI 离屏 DWM 重定向依赖（新增/拖动/重载全部实时清晰可见）。
    paint_children_pure_gdi_rec(target, form_wr, form_clip, mem_dc, dib,
                                fb_dc, fb_bits, fb_valid, w, h, 0,
                                form_subclassed && fb_valid);
    return true;
}

LRESULT CALLBACK offscreen_form_host_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == kDesignerPaintMsg) {
        // 原版 e.exe 0x519A00：krnln.fne 画完设计窗体背景后回调，此处直接绘制 8x8 黑色点阵
        auto* form = reinterpret_cast<LiveForm*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (form && !form->units.empty() && form->units.front().hwnd) {
            // 按底层到顶层处理已有的子窗口绘制请求，不再次使其失效。
            if (!form->flushing_children) {
                form->flushing_children = true;
                HWND parent = form->units.front().hwnd;
                HWND first = ::GetWindow(parent, GW_CHILD);
                for (HWND child = first ? ::GetWindow(first, GW_HWNDLAST) : nullptr;
                     child && ::GetParent(child) == parent;) {
                    HWND prev = ::GetWindow(child, GW_HWNDPREV);
                    if (::GetUpdateRect(child, nullptr, FALSE)) ::UpdateWindow(child);
                    child = prev;
                }
                form->flushing_children = false;
            }
            if (!form->show_grid) return 0;
            if (form->base_wndproc != 0 &&
                ::GetWindowLongPtrW(form->units.front().hwnd, GWLP_WNDPROC) != form->base_wndproc) {
                return 0;
            }
            HDC dc = reinterpret_cast<HDC>(lp);
            RECT clip{};
            if (wp != 0) ::CopyRect(&clip, reinterpret_cast<const RECT*>(wp));
            else ::GetClientRect(form->units.front().hwnd, &clip);
            if (dc && !::IsRectEmpty(&clip)) {
                const int stepX = std::clamp(form->grid_w, 2, 64);
                const int stepY = std::clamp(form->grid_h, 2, 64);
                static GridDotBrushCache s_grid_brush;
                if (HBRUSH br = s_grid_brush.get(stepX, stepY)) {
                    const int saved = ::SaveDC(dc);
                    POINT org{0, 0};
                    ::LPtoDP(dc, &org, 1);
                    ::SetBrushOrgEx(dc, org.x, org.y, nullptr);
                    ::SelectObject(dc, br);
                    // DPa (Dest AND Pattern): 0xFFFFFFFF preserves any custom form background/image,
                    // while 0xFF000000 at pattern (0,0) stamps crisp black grid dots in 1 GDI call.
                    ::PatBlt(dc, clip.left, clip.top,
                             clip.right - clip.left, clip.bottom - clip.top,
                             0x00A000C9u);
                    if (saved) ::RestoreDC(dc, saved);
                } else {
                    for (int y = clip.top - (clip.top % stepY); y <= clip.bottom; y += stepY) {
                        for (int x = clip.left - (clip.left % stepX); x <= clip.right; x += stepX) {
                            if (x >= clip.left && y >= clip.top) {
                                ::SetPixelV(dc, x, y, RGB(0, 0, 0));
                            }
                        }
                    }
                }
            }
        }
        return 0;
    }
    if (msg == kDesignerChkTabVisibleMsg) {
        auto* form = reinterpret_cast<LiveForm*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (form) {
            sync_tab_children_visibility(*form);
        }
        return 0;
    }
    if (msg == WM_ERASEBKGND) {
        RECT rc{};
        ::GetClientRect(hwnd, &rc);
        ::FillRect(reinterpret_cast<HDC>(wp), &rc, reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1));
        return 1;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

// 仅跟踪 IDE 最近显示的窗体。一次通知只请求一次取帧，直到下一次 RenderForm，并限频避免动画刷屏。
struct FrameWatch {
    HWND target = nullptr;
    HWND root = nullptr;
    uint32_t form_id = 0;
    bool pending = false;
    ULONGLONG last_post_ms = 0;

    void painted() {
        if (pending || !target) return;
        const ULONGLONG now = ::GetTickCount64();
        if (last_post_ms != 0 && now - last_post_ms < 33u) return;
        if (::PostMessageW(target, kDesignerFrameDirty, ::GetCurrentProcessId(), form_id) != FALSE) {
            pending = true;
            last_post_ms = now;
        }
    }
};

bool pump_messages_brief(HWND root = nullptr) {
    MSG msg{};
    bool painted = false;
    // 连续动画不能饿死管道上的操作或关闭请求。
    for (int i = 0; i < 128 && ::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE); ++i) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
        if (root && msg.message == WM_PAINT && ::GetAncestor(msg.hwnd, GA_ROOT) == root) painted = true;
    }
    return painted;
}

// 组件接管父窗体的客户区时，首帧可能要等其异步布局完成。只等该窗体的绘制，
// 40ms 内未完成时，交给空闲消息循环继续接收重绘。
void settle_client_frame(HWND root) {
    const auto deadline = ::GetTickCount64() + 40;
    while (!pump_messages_brief(root)) {
        const auto now = ::GetTickCount64();
        if (now >= deadline || ::MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(deadline - now),
                                                            QS_ALLINPUT, MWMO_INPUTAVAILABLE) != WAIT_OBJECT_0) break;
    }
}

std::string wide_to_utf8(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

bool decode_tab_string_array(const uint8_t* data, int32_t size, abi::lang unit_lang,
                             std::vector<std::string>& out) {
    out.clear();
    if (!data || size <= 0) return true;
    size_t pos = 0;
    const size_t total = static_cast<size_t>(size);
    if (pos + 2 > total) return false;
    uint16_t wcnt = 0;
    std::memcpy(&wcnt, data + pos, 2);
    pos += 2;
    uint32_t cnt = wcnt;
    if (wcnt == 0xFFFFu) {
        if (pos + 4 > total) return false;
        std::memcpy(&cnt, data + pos, 4);
        pos += 4;
    }
    if (cnt > 4096u) return false;
    out.reserve(cnt);
    for (uint32_t i = 0; i < cnt; ++i) {
        if (pos + 4 > total) return false;
        int32_t slen = 0;
        std::memcpy(&slen, data + pos, 4);
        pos += 4;
        if (slen < 0 || pos + static_cast<size_t>(slen) > total) return false;
        std::string raw(reinterpret_cast<const char*>(data + pos), static_cast<size_t>(slen));
        pos += static_cast<size_t>(slen);
        const size_t nul = raw.find('\0');
        if (nul != std::string::npos) raw.resize(nul);
        out.push_back(decode_lib_str(raw.c_str(), unit_lang));
    }
    return true;
}

std::vector<uint8_t> encode_tab_string_array(const std::vector<std::string>& items, abi::lang unit_lang) {
    std::vector<uint8_t> buf;
    auto push_bytes = [&](const void* p, size_t n) {
        const size_t off = buf.size();
        buf.resize(off + n);
        std::memcpy(buf.data() + off, p, n);
    };
    const uint32_t cnt = static_cast<uint32_t>(items.size());
    if (cnt < 0xFFFFu) {
        const uint16_t w = static_cast<uint16_t>(cnt);
        push_bytes(&w, 2);
    } else {
        const uint16_t m = 0xFFFFu;
        push_bytes(&m, 2);
        push_bytes(&cnt, 4);
    }
    for (const auto& s : items) {
        const std::string enc = encode_lib_str(s, unit_lang);
        const int32_t len = static_cast<int32_t>(enc.size());
        push_bytes(&len, 4);
        if (len > 0) push_bytes(enc.data(), static_cast<size_t>(len));
    }
    return buf;
}

// 子夹管理对话框的自绘辅助：白底刷子、颜色压暗与圆角填充/描边。
constexpr UINT_PTR kTabManageBtnSubclassId = 0x544D4242u;

HBRUSH dialog_white_brush() {
    static HBRUSH s_white = ::CreateSolidBrush(RGB(255, 255, 255));
    return s_white;
}

COLORREF darken_color(COLORREF c, int percent) {
    auto adjust = [percent](int v) { return (v * (100 - percent)) / 100; };
    return RGB(adjust(GetRValue(c)), adjust(GetGValue(c)), adjust(GetBValue(c)));
}

void fill_round_rect_color(HDC hdc, const RECT& rc, int radius, COLORREF color) {
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    HRGN rgn = ::CreateRoundRectRgn(rc.left, rc.top, rc.right + 1, rc.bottom + 1, radius, radius);
    if (!rgn) return;
    HBRUSH br = ::CreateSolidBrush(color);
    ::FillRgn(hdc, rgn, br);
    ::DeleteObject(br);
    ::DeleteObject(rgn);
}

void stroke_round_rect_color(HDC hdc, const RECT& rc, int radius, COLORREF color) {
    HPEN pen = ::CreatePen(PS_SOLID, 1, color);
    HGDIOBJ old_pen = ::SelectObject(hdc, pen);
    HGDIOBJ old_br = ::SelectObject(hdc, ::GetStockObject(HOLLOW_BRUSH));
    ::RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    ::SelectObject(hdc, old_br);
    ::SelectObject(hdc, old_pen);
    ::DeleteObject(pen);
}

struct TabManageDlgState {
    HWND owner = nullptr;
    HFONT font = nullptr;
    HFONT font_title = nullptr;
    int hover_button = 0;
    std::wstring title;
    std::vector<std::string> items;
    std::vector<int> orig_indices;
    int current = -1;
    bool loading = false;

    static constexpr int kList = 1001, kEdit = 1002, kAdd = 1003, kDel = 1004, kUp = 1005, kDown = 1006;

    std::wstring format_row(size_t i) const {
        return std::to_wstring(i) + L": " +
               (items[i].empty() ? L"(无标题)" : utf8_to_wide(items[i]));
    }

    void save_cur(HWND dlg) {
        if (loading || current < 0 || current >= static_cast<int>(items.size())) return;
        HWND ed = ::GetDlgItem(dlg, kEdit);
        const int len = ::GetWindowTextLengthW(ed);
        std::wstring w(static_cast<size_t>(std::max(0, len)) + 1, L'\0');
        const int got = ::GetWindowTextW(ed, w.data(), len + 1);
        w.resize(static_cast<size_t>(std::max(0, got)));
        items[static_cast<size_t>(current)] = wide_to_utf8(w);
    }

    void load_cur(HWND dlg) {
        loading = true;
        const bool has = (current >= 0 && current < static_cast<int>(items.size()));
        ::EnableWindow(::GetDlgItem(dlg, kEdit), has);
        ::SetDlgItemTextW(dlg, kEdit, has ? utf8_to_wide(items[static_cast<size_t>(current)]).c_str() : L"");
        loading = false;
    }

    void update_row_label(HWND dlg, int idx) {
        if (idx < 0 || idx >= static_cast<int>(items.size())) return;
        HWND lb = ::GetDlgItem(dlg, kList);
        if (!lb) return;
        const int count = static_cast<int>(::SendMessageW(lb, LB_GETCOUNT, 0, 0));
        if (idx >= count) return;
        const int top = static_cast<int>(::SendMessageW(lb, LB_GETTOPINDEX, 0, 0));
        ::SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
        ::SendMessageW(lb, LB_DELETESTRING, static_cast<WPARAM>(idx), 0);
        const std::wstring row = format_row(static_cast<size_t>(idx));
        ::SendMessageW(lb, LB_INSERTSTRING, static_cast<WPARAM>(idx), reinterpret_cast<LPARAM>(row.c_str()));
        ::SendMessageW(lb, LB_SETCURSEL, static_cast<WPARAM>(idx), 0);
        if (top >= 0) ::SendMessageW(lb, LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
        ::SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
        ::InvalidateRect(lb, nullptr, FALSE);
    }

    void refresh(HWND dlg, int sel) {
        HWND lb = ::GetDlgItem(dlg, kList);
        ::SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < items.size(); ++i) {
            const std::wstring row = format_row(i);
            ::SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        current = items.empty() ? -1 : std::clamp(sel, 0, static_cast<int>(items.size()) - 1);
        if (current >= 0) ::SendMessageW(lb, LB_SETCURSEL, current, 0);
        load_cur(dlg);
    }

    // 首/尾行时置灰上移/下移。
    void sync_nav_buttons(HWND dlg) {
        const int count = static_cast<int>(items.size());
        ::EnableWindow(::GetDlgItem(dlg, kUp), current > 0);
        ::EnableWindow(::GetDlgItem(dlg, kDown), current >= 0 && current + 1 < count);
    }
};

LRESULT CALLBACK tab_manage_button_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                                 UINT_PTR uid, DWORD_PTR ref) {
    auto* st = reinterpret_cast<TabManageDlgState*>(ref);
    if (msg == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, tab_manage_button_subclass_proc, uid);
        return ::DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (st && msg == WM_MOUSEMOVE) {
        const int id = ::GetDlgCtrlID(hwnd);
        if (st->hover_button != id) {
            st->hover_button = id;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        ::TrackMouseEvent(&tme);
    } else if (st && msg == WM_MOUSELEAVE) {
        const int id = ::GetDlgCtrlID(hwnd);
        if (st->hover_button == id) {
            st->hover_button = 0;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
    }
    return ::DefSubclassProc(hwnd, msg, wp, lp);
}

INT_PTR CALLBACK tab_manage_dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<TabManageDlgState*>(::GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        st = reinterpret_cast<TabManageDlgState*>(lp);
        ::SetWindowLongPtrW(dlg, DWLP_USER, lp);
        LOGFONTW lf{};
        lf.lfHeight = -16;
        lf.lfWeight = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = CLEARTYPE_QUALITY;
        wcsncpy_s(lf.lfFaceName, L"Microsoft YaHei UI", _TRUNCATE);
        st->font = ::CreateFontIndirectW(&lf);
        lf.lfHeight = -22;
        lf.lfWeight = FW_SEMIBOLD;
        st->font_title = ::CreateFontIndirectW(&lf);
        ::SetWindowTextW(dlg, st->title.empty() ? L"子夹管理" : st->title.c_str());
        RECT rc{0, 0, 560, 484};
        ::AdjustWindowRectEx(&rc, static_cast<DWORD>(::GetWindowLongPtrW(dlg, GWL_STYLE)), FALSE,
                             static_cast<DWORD>(::GetWindowLongPtrW(dlg, GWL_EXSTYLE)));
        const int dw = rc.right - rc.left, dh = rc.bottom - rc.top;
        int x = (::GetSystemMetrics(SM_CXSCREEN) - dw) / 2;
        int y = (::GetSystemMetrics(SM_CYSCREEN) - dh) / 2;
        RECT pr{};
        if (st->owner && ::IsWindow(st->owner) && ::IsWindowVisible(st->owner) && ::GetWindowRect(st->owner, &pr)) {
            x = pr.left + ((pr.right - pr.left) - dw) / 2;
            y = pr.top + ((pr.bottom - pr.top) - dh) / 2;
        }
        ::SetWindowPos(dlg, nullptr, x, y, dw, dh, SWP_NOZORDER);

        auto mk = [&](LPCWSTR cls, LPCWSTR txt, DWORD sty, DWORD ex, int cx, int cy, int cw, int ch, int id) {
            HWND h = ::CreateWindowExW(ex, cls, txt, sty | WS_CHILD | WS_VISIBLE, cx, cy, cw, ch,
                                       dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            if (h && st->font) ::SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), FALSE);
            return h;
        };
        auto hover = [&](HWND h) {
            if (h) ::SetWindowSubclass(h, tab_manage_button_subclass_proc, kTabManageBtnSubclassId,
                                       reinterpret_cast<DWORD_PTR>(st));
        };
        // 列表按外框内缩 3px 摆放，让对话框自绘的 1px 圆角边框可见。
        mk(L"LISTBOX", L"", LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                WS_VSCROLL | WS_TABSTOP, 0, 23, 87, 324, 294, TabManageDlgState::kList);
        mk(L"STATIC", L"子夹名称", 0, 0, 20, 402, 70, 20, -1);
        mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 96, 394, 444, 32, TabManageDlgState::kEdit);
        hover(mk(L"BUTTON", L"新增子夹", BS_OWNERDRAW | WS_TABSTOP, 0, 370, 92, 170, 34, TabManageDlgState::kAdd));
        hover(mk(L"BUTTON", L"删除子夹", BS_OWNERDRAW | WS_TABSTOP, 0, 370, 138, 170, 34, TabManageDlgState::kDel));
        hover(mk(L"BUTTON", L"上移", BS_OWNERDRAW | WS_TABSTOP, 0, 370, 184, 170, 34, TabManageDlgState::kUp));
        hover(mk(L"BUTTON", L"下移", BS_OWNERDRAW | WS_TABSTOP, 0, 370, 230, 170, 34, TabManageDlgState::kDown));
        hover(mk(L"BUTTON", L"取消", BS_OWNERDRAW | WS_TABSTOP, 0, 364, 436, 84, 32, IDCANCEL));
        hover(mk(L"BUTTON", L"确定", BS_OWNERDRAW | BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 460, 436, 84, 32, IDOK));
        st->refresh(dlg, 0);
        st->sync_nav_buttons(dlg);
        return TRUE;
    }
    if (msg == WM_ERASEBKGND) {
        RECT rc{};
        ::GetClientRect(dlg, &rc);
        HBRUSH bg = ::CreateSolidBrush(RGB(255, 255, 255));
        ::FillRect(reinterpret_cast<HDC>(wp), &rc, bg);
        ::DeleteObject(bg);
        return TRUE;
    }
    if (msg == WM_CTLCOLORDLG) return reinterpret_cast<INT_PTR>(dialog_white_brush());
    if (msg == WM_CTLCOLORSTATIC) {
        HDC hdc = reinterpret_cast<HDC>(lp);
        ::SetTextColor(hdc, RGB(0x33, 0x33, 0x33));
        ::SetBkColor(hdc, RGB(255, 255, 255));
        return reinterpret_cast<INT_PTR>(dialog_white_brush());
    }
    if (msg == WM_MEASUREITEM) {
        auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
        if (mis && mis->CtlID == static_cast<UINT>(TabManageDlgState::kList)) {
            mis->itemHeight = 30;
            return TRUE;
        }
        return FALSE;
    }
    if (msg == WM_DRAWITEM && st) {
        auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if (!dis) return FALSE;
        if (dis->CtlID == static_cast<UINT>(TabManageDlgState::kList)) {
            RECT item = dis->rcItem;
            HBRUSH def = ::CreateSolidBrush(RGB(255, 255, 255));
            ::FillRect(dis->hDC, &item, def);
            ::DeleteObject(def);
            wchar_t text[512]{};
            int len = 0;
            if (dis->itemID != static_cast<UINT>(-1)) {
                len = static_cast<int>(::SendMessageW(dis->hwndItem, LB_GETTEXT, dis->itemID,
                                                      reinterpret_cast<LPARAM>(text)));
            }
            const bool sel = (dis->itemState & ODS_SELECTED) != 0;
            if (sel) {
                RECT hr = item;
                hr.left += 6;
                hr.right -= 6;
                hr.top += 4;
                hr.bottom -= 4;
                fill_round_rect_color(dis->hDC, hr, 6, RGB(0x2D, 0x7F, 0xF9));
            }
            if (len > 0) {
                HGDIOBJ old_font = st->font ? ::SelectObject(dis->hDC, st->font) : nullptr;
                ::SetBkMode(dis->hDC, TRANSPARENT);
                ::SetTextColor(dis->hDC, sel ? RGB(255, 255, 255) : RGB(0x33, 0x33, 0x33));
                RECT tr = item;
                tr.left += 16;
                tr.right -= 8;
                ::DrawTextW(dis->hDC, text, len, &tr,
                            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                if (old_font) ::SelectObject(dis->hDC, old_font);
            }
            return TRUE;
        }
        if (dis->CtlType == ODT_BUTTON) {
            const bool primary = (dis->CtlID == static_cast<UINT>(IDOK));
            const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
            const bool disabled = (dis->itemState & ODS_DISABLED) != 0;
            COLORREF back = RGB(0xF2, 0xF3, 0xF5), fore = RGB(0x33, 0x33, 0x33);
            if (disabled) {
                back = RGB(0xF7, 0xF7, 0xF7);
                fore = RGB(0xB0, 0xB0, 0xB0);
            } else if (primary) {
                back = RGB(0x2D, 0x7F, 0xF9);
                fore = RGB(255, 255, 255);
            } else if (st->hover_button == static_cast<int>(dis->CtlID)) {
                back = RGB(0xE9, 0xEB, 0xEF);
            }
            if (pressed) back = darken_color(back, 8);
            HBRUSH def = ::CreateSolidBrush(RGB(255, 255, 255));
            ::FillRect(dis->hDC, &dis->rcItem, def);
            ::DeleteObject(def);
            fill_round_rect_color(dis->hDC, dis->rcItem, 6, back);
            wchar_t label[128]{};
            ::GetWindowTextW(dis->hwndItem, label, 128);
            HGDIOBJ old_font = st->font ? ::SelectObject(dis->hDC, st->font) : nullptr;
            ::SetBkMode(dis->hDC, TRANSPARENT);
            ::SetTextColor(dis->hDC, fore);
            RECT tr = dis->rcItem;
            ::DrawTextW(dis->hDC, label, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            if (old_font) ::SelectObject(dis->hDC, old_font);
            return TRUE;
        }
        return FALSE;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = ::BeginPaint(dlg, &ps);
        RECT rc{};
        ::GetClientRect(dlg, &rc);
        HBRUSH bg = ::CreateSolidBrush(RGB(255, 255, 255));
        ::FillRect(hdc, &rc, bg);
        ::DeleteObject(bg);
        ::SetBkMode(hdc, TRANSPARENT);
        if (st && st->font_title) {
            HGDIOBJ old_font = ::SelectObject(hdc, st->font_title);
            ::SetTextColor(hdc, RGB(0x1A, 0x1A, 0x1A));
            RECT tr{20, 14, rc.right - 20, 46};
            ::DrawTextW(hdc, L"子夹管理", -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            ::SelectObject(hdc, old_font);
        }
        if (st && st->font) {
            HGDIOBJ old_font = ::SelectObject(hdc, st->font);
            ::SetTextColor(hdc, RGB(0x8A, 0x8A, 0x8A));
            RECT sr{20, 46, rc.right - 20, 70};
            ::DrawTextW(hdc, L"管理页签名称与排列顺序", -1, &sr,
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            ::SelectObject(hdc, old_font);
        }
        HPEN pen = ::CreatePen(PS_SOLID, 1, RGB(0xE8, 0xE8, 0xE8));
        HGDIOBJ old_pen = ::SelectObject(hdc, pen);
        ::MoveToEx(hdc, 20, 76, nullptr);
        ::LineTo(hdc, rc.right - 20, 76);
        ::SelectObject(hdc, old_pen);
        ::DeleteObject(pen);
        RECT lr{20, 84, 350, 384};
        stroke_round_rect_color(hdc, lr, 6, RGB(0xE0, 0xE0, 0xE0));
        ::EndPaint(dlg, &ps);
        return TRUE;
    }
    if (msg == WM_DESTROY && st) {
        if (st->font) { ::DeleteObject(st->font); st->font = nullptr; }
        if (st->font_title) { ::DeleteObject(st->font_title); st->font_title = nullptr; }
        return FALSE;
    }
    if (msg != WM_COMMAND || !st) return FALSE;
    const int id = LOWORD(wp), code = HIWORD(wp);
    if (id == TabManageDlgState::kList && code == LBN_SELCHANGE) {
        st->save_cur(dlg);
        st->current = static_cast<int>(::SendDlgItemMessageW(dlg, TabManageDlgState::kList, LB_GETCURSEL, 0, 0));
        st->load_cur(dlg);
        st->sync_nav_buttons(dlg);
        return TRUE;
    }
    if (id == TabManageDlgState::kEdit && code == EN_CHANGE && !st->loading && st->current >= 0) {
        st->save_cur(dlg);
        st->update_row_label(dlg, st->current);
        return TRUE;
    }
    switch (id) {
        case TabManageDlgState::kAdd: {
            st->save_cur(dlg);
            const std::string nm = "子夹" + std::to_string(st->items.size() + 1);
            const int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->items.size());
            st->items.insert(st->items.begin() + pos, nm);
            st->orig_indices.insert(st->orig_indices.begin() + pos, -1);
            st->refresh(dlg, pos);
            st->sync_nav_buttons(dlg);
            return TRUE;
        }
        case TabManageDlgState::kDel:
            if (st->items.size() > 1 && st->current >= 0 && st->current < static_cast<int>(st->items.size())) {
                const int pos = st->current;
                st->items.erase(st->items.begin() + pos);
                st->orig_indices.erase(st->orig_indices.begin() + pos);
                st->refresh(dlg, pos);
            }
            st->sync_nav_buttons(dlg);
            return TRUE;
        case TabManageDlgState::kUp:
            st->save_cur(dlg);
            if (st->current > 0) {
                std::swap(st->items[static_cast<size_t>(st->current)], st->items[static_cast<size_t>(st->current - 1)]);
                std::swap(st->orig_indices[static_cast<size_t>(st->current)], st->orig_indices[static_cast<size_t>(st->current - 1)]);
                st->refresh(dlg, st->current - 1);
            }
            st->sync_nav_buttons(dlg);
            return TRUE;
        case TabManageDlgState::kDown:
            st->save_cur(dlg);
            if (st->current >= 0 && st->current + 1 < static_cast<int>(st->items.size())) {
                std::swap(st->items[static_cast<size_t>(st->current)], st->items[static_cast<size_t>(st->current + 1)]);
                std::swap(st->orig_indices[static_cast<size_t>(st->current)], st->orig_indices[static_cast<size_t>(st->current + 1)]);
                st->refresh(dlg, st->current + 1);
            }
            st->sync_nav_buttons(dlg);
            return TRUE;
        case IDOK:
            st->save_cur(dlg);
            if (st->items.empty()) {
                st->items.push_back("子夹1");
                st->orig_indices.push_back(-1);
            }
            ::EndDialog(dlg, IDOK);
            return TRUE;
        case IDCANCEL:
            ::EndDialog(dlg, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

bool run_tab_manage_dialog(HWND owner, const std::string& prop_name_utf8,
                           std::vector<std::string>& io_items,
                           std::vector<int>* out_orig_indices = nullptr) {
    if (io_items.empty()) io_items.push_back("子夹1");
    TabManageDlgState st{};
    st.owner = owner;
    st.title = prop_name_utf8.empty() ? L"子夹管理" : utf8_to_wide(prop_name_utf8);
    st.items = io_items;
    st.orig_indices.resize(st.items.size());
    for (size_t i = 0; i < st.orig_indices.size(); ++i) st.orig_indices[i] = static_cast<int>(i);
    alignas(4) struct {
        DLGTEMPLATE tmpl;
        WORD menu;
        WORD wndClass;
        WORD title;
    } mem{};
    mem.tmpl.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    mem.tmpl.cx = 280;
    mem.tmpl.cy = 230;
    if (::DialogBoxIndirectParamW(::GetModuleHandleW(nullptr), &mem.tmpl, owner, tab_manage_dlg_proc,
                                  reinterpret_cast<LPARAM>(&st)) == IDOK) {
        io_items = std::move(st.items);
        if (out_orig_indices) *out_orig_indices = std::move(st.orig_indices);
        return true;
    }
    return false;
}

// [local-patch] 列表框家族（列表框/组合框/选择列表框）的宿主兜底设计对话框：
// 统一编辑「列表项目」文本与「项目数值」，提供 新增/删除/上移/下移 等管理功能。
struct ListItemsDlgState {
    HWND owner = nullptr;
    HFONT font = nullptr;
    std::wstring title;
    std::vector<std::string> texts;   // 列表项目
    std::vector<int32_t> values;      // 项目数值（与 texts 一一对应）
    int current = -1;
    bool loading = false;

    static constexpr int kList = 1301, kText = 1302, kValue = 1303,
                         kAdd = 1304, kDel = 1305, kUp = 1306, kDown = 1307;

    std::wstring format_row(size_t i) const {
        std::wstring row = std::to_wstring(i) + L": " +
                           (texts[i].empty() ? L"(空)" : utf8_to_wide(texts[i]));
        if (i < values.size()) row += L"  [" + std::to_wstring(values[i]) + L"]";
        return row;
    }

    void save_cur(HWND dlg) {
        if (loading || current < 0 || current >= static_cast<int>(texts.size())) return;
        const size_t idx = static_cast<size_t>(current);
        auto read_edit = [&](int id) {
            const HWND ed = ::GetDlgItem(dlg, id);
            const int len = ::GetWindowTextLengthW(ed);
            std::wstring w(static_cast<size_t>(std::max(0, len)) + 1, L'\0');
            const int got = ::GetWindowTextW(ed, w.data(), len + 1);
            w.resize(static_cast<size_t>(std::max(0, got)));
            return w;
        };
        texts[idx] = wide_to_utf8(read_edit(kText));
        values[idx] = static_cast<int32_t>(::wcstol(read_edit(kValue).c_str(), nullptr, 10));
    }

    void load_cur(HWND dlg) {
        loading = true;
        const bool has = (current >= 0 && current < static_cast<int>(texts.size()));
        ::EnableWindow(::GetDlgItem(dlg, kText), has);
        ::EnableWindow(::GetDlgItem(dlg, kValue), has);
        ::SetDlgItemTextW(dlg, kText, has ? utf8_to_wide(texts[static_cast<size_t>(current)]).c_str() : L"");
        ::SetDlgItemTextW(dlg, kValue, has ? std::to_wstring(values[static_cast<size_t>(current)]).c_str() : L"");
        loading = false;
    }

    void update_row_label(HWND dlg, int idx) {
        if (idx < 0 || idx >= static_cast<int>(texts.size())) return;
        const HWND lb = ::GetDlgItem(dlg, kList);
        if (!lb) return;
        const int count = static_cast<int>(::SendMessageW(lb, LB_GETCOUNT, 0, 0));
        if (idx >= count) return;
        const int top = static_cast<int>(::SendMessageW(lb, LB_GETTOPINDEX, 0, 0));
        ::SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
        ::SendMessageW(lb, LB_DELETESTRING, static_cast<WPARAM>(idx), 0);
        const std::wstring row = format_row(static_cast<size_t>(idx));
        ::SendMessageW(lb, LB_INSERTSTRING, static_cast<WPARAM>(idx), reinterpret_cast<LPARAM>(row.c_str()));
        ::SendMessageW(lb, LB_SETCURSEL, static_cast<WPARAM>(idx), 0);
        if (top >= 0) ::SendMessageW(lb, LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
        ::SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
        ::InvalidateRect(lb, nullptr, FALSE);
    }

    void refresh(HWND dlg, int sel) {
        const HWND lb = ::GetDlgItem(dlg, kList);
        ::SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < texts.size(); ++i) {
            const std::wstring row = format_row(i);
            ::SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        current = texts.empty() ? -1 : std::clamp(sel, 0, static_cast<int>(texts.size()) - 1);
        if (current >= 0) ::SendMessageW(lb, LB_SETCURSEL, current, 0);
        load_cur(dlg);
    }
};

INT_PTR CALLBACK list_items_dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<ListItemsDlgState*>(::GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        st = reinterpret_cast<ListItemsDlgState*>(lp);
        ::SetWindowLongPtrW(dlg, DWLP_USER, lp);
        LOGFONTW lf{};
        lf.lfHeight = -14;
        lf.lfWeight = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = CLEARTYPE_QUALITY;
        wcsncpy_s(lf.lfFaceName, L"Microsoft YaHei UI", _TRUNCATE);
        st->font = ::CreateFontIndirectW(&lf);
        ::SetWindowTextW(dlg, st->title.empty() ? L"列表项目管理" : st->title.c_str());
        RECT rc{0, 0, 442, 338};
        ::AdjustWindowRectEx(&rc, static_cast<DWORD>(::GetWindowLongPtrW(dlg, GWL_STYLE)), FALSE,
                             static_cast<DWORD>(::GetWindowLongPtrW(dlg, GWL_EXSTYLE)));
        const int dw = rc.right - rc.left, dh = rc.bottom - rc.top;
        int x = (::GetSystemMetrics(SM_CXSCREEN) - dw) / 2;
        int y = (::GetSystemMetrics(SM_CYSCREEN) - dh) / 2;
        RECT pr{};
        if (st->owner && ::IsWindow(st->owner) && ::IsWindowVisible(st->owner) && ::GetWindowRect(st->owner, &pr)) {
            x = pr.left + ((pr.right - pr.left) - dw) / 2;
            y = pr.top + ((pr.bottom - pr.top) - dh) / 2;
        }
        ::SetWindowPos(dlg, nullptr, x, y, dw, dh, SWP_NOZORDER);

        auto mk = [&](LPCWSTR cls, LPCWSTR txt, DWORD sty, DWORD ex, int cx, int cy, int cw, int ch, int id) {
            HWND h = ::CreateWindowExW(ex, cls, txt, sty | WS_CHILD | WS_VISIBLE, cx, cy, cw, ch,
                                       dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            if (h && st->font) ::SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), FALSE);
            return h;
        };
        mk(L"STATIC", L"项目列表:", 0, 0, 14, 12, 160, 20, -1);
        mk(L"LISTBOX", L"", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
           14, 34, 208, 266, ListItemsDlgState::kList);
        mk(L"STATIC", L"项目文本:", 0, 0, 236, 38, 70, 20, -1);
        mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
           308, 34, 120, 24, ListItemsDlgState::kText);
        mk(L"STATIC", L"项目数值:", 0, 0, 236, 74, 70, 20, -1);
        mk(L"EDIT", L"", ES_AUTOHSCROLL | ES_NUMBER | WS_TABSTOP, WS_EX_CLIENTEDGE,
           308, 70, 120, 24, ListItemsDlgState::kValue);
        mk(L"BUTTON", L"新增项目", BS_PUSHBUTTON | WS_TABSTOP, 0, 236, 110, 92, 28, ListItemsDlgState::kAdd);
        mk(L"BUTTON", L"删除项目", BS_PUSHBUTTON | WS_TABSTOP, 0, 336, 110, 92, 28, ListItemsDlgState::kDel);
        mk(L"BUTTON", L"上移", BS_PUSHBUTTON | WS_TABSTOP, 0, 236, 146, 92, 28, ListItemsDlgState::kUp);
        mk(L"BUTTON", L"下移", BS_PUSHBUTTON | WS_TABSTOP, 0, 336, 146, 92, 28, ListItemsDlgState::kDown);
        mk(L"BUTTON", L"确定", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 236, 292, 92, 28, IDOK);
        mk(L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 0, 336, 292, 92, 28, IDCANCEL);
        st->refresh(dlg, st->texts.empty() ? -1 : 0);
        return TRUE;
    }
    if (msg == WM_DESTROY && st && st->font) { ::DeleteObject(st->font); st->font = nullptr; return FALSE; }
    if (msg != WM_COMMAND || !st) return FALSE;
    const int id = LOWORD(wp), code = HIWORD(wp);
    if (id == ListItemsDlgState::kList && code == LBN_SELCHANGE) {
        st->save_cur(dlg);
        st->current = static_cast<int>(::SendDlgItemMessageW(dlg, ListItemsDlgState::kList, LB_GETCURSEL, 0, 0));
        st->load_cur(dlg);
        return TRUE;
    }
    if ((id == ListItemsDlgState::kText || id == ListItemsDlgState::kValue) &&
        code == EN_CHANGE && !st->loading && st->current >= 0) {
        st->save_cur(dlg);
        st->update_row_label(dlg, st->current);
        return TRUE;
    }
    switch (id) {
        case ListItemsDlgState::kAdd: {
            st->save_cur(dlg);
            const std::string nm = "项目" + std::to_string(st->texts.size() + 1);
            const int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->texts.size());
            st->texts.insert(st->texts.begin() + pos, nm);
            st->values.insert(st->values.begin() + pos, 0);
            st->refresh(dlg, pos);
            return TRUE;
        }
        case ListItemsDlgState::kDel:
            if (st->current >= 0 && st->current < static_cast<int>(st->texts.size())) {
                const int pos = st->current;
                st->texts.erase(st->texts.begin() + pos);
                st->values.erase(st->values.begin() + pos);
                st->refresh(dlg, pos);
            }
            return TRUE;
        case ListItemsDlgState::kUp:
            st->save_cur(dlg);
            if (st->current > 0) {
                std::swap(st->texts[static_cast<size_t>(st->current)], st->texts[static_cast<size_t>(st->current - 1)]);
                std::swap(st->values[static_cast<size_t>(st->current)], st->values[static_cast<size_t>(st->current - 1)]);
                st->refresh(dlg, st->current - 1);
            }
            return TRUE;
        case ListItemsDlgState::kDown:
            st->save_cur(dlg);
            if (st->current >= 0 && st->current + 1 < static_cast<int>(st->texts.size())) {
                std::swap(st->texts[static_cast<size_t>(st->current)], st->texts[static_cast<size_t>(st->current + 1)]);
                std::swap(st->values[static_cast<size_t>(st->current)], st->values[static_cast<size_t>(st->current + 1)]);
                st->refresh(dlg, st->current + 1);
            }
            return TRUE;
        case IDOK:
            st->save_cur(dlg);
            ::EndDialog(dlg, IDOK);
            return TRUE;
        case IDCANCEL:
            ::EndDialog(dlg, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

bool run_list_items_dialog(HWND owner, const std::string& title_utf8,
                           std::vector<std::string>& io_texts, std::vector<int32_t>& io_values) {
    ListItemsDlgState st{};
    st.owner = owner;
    st.title = utf8_to_wide(title_utf8);
    if (st.title.empty()) st.title = L"列表项目管理";
    st.texts = io_texts;
    st.values = io_values;
    alignas(4) struct {
        DLGTEMPLATE tmpl;
        WORD menu;
        WORD wndClass;
        WORD title;
    } mem{};
    mem.tmpl.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    mem.tmpl.cx = 221;
    mem.tmpl.cy = 169;
    if (::DialogBoxIndirectParamW(::GetModuleHandleW(nullptr), &mem.tmpl, owner, list_items_dlg_proc,
                                  reinterpret_cast<LPARAM>(&st)) == IDOK) {
        io_texts = std::move(st.texts);
        io_values = std::move(st.values);
        return true;
    }
    return false;
}

struct ServerState {
    HINSTANCE                                           hinst = nullptr;
    std::unordered_map<uint32_t, std::unique_ptr<LiveForm>> forms;
    uint32_t                                            frame_gen = 0;
    FrameWatch                                          watch;
    uint8_t*                                            shm_base = nullptr;

    HDC                                                 mem_dc = nullptr;
    HBITMAP                                             dib = nullptr;
    HGDIOBJ                                             old_bmp = nullptr;
    void*                                               dib_bits = nullptr;
    int32_t                                             dib_w = 0;
    int32_t                                             dib_h = 0;

    HDC                                                 fb_dc = nullptr;
    HBITMAP                                             fb_dib = nullptr;
    HGDIOBJ                                             fb_old_bmp = nullptr;
    void*                                               fb_bits = nullptr;
    int32_t                                             fb_w = 0;
    int32_t                                             fb_h = 0;

    void ensure_dib(int32_t w, int32_t h) {
        if (dib && dib_w == w && dib_h == h) return;
        if (mem_dc && old_bmp) ::SelectObject(mem_dc, old_bmp);
        if (dib) { ::DeleteObject(dib); dib = nullptr; }
        if (!mem_dc) mem_dc = ::CreateCompatibleDC(nullptr);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // Top-down BGRA32
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        dib = ::CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &dib_bits, nullptr, 0);
        old_bmp = ::SelectObject(mem_dc, dib);
        dib_w = w;
        dib_h = h;
    }

    void ensure_fb_dib(int32_t w, int32_t h) {
        if (fb_dib && fb_w == w && fb_h == h) return;
        if (fb_dc && fb_old_bmp) ::SelectObject(fb_dc, fb_old_bmp);
        if (fb_dib) { ::DeleteObject(fb_dib); fb_dib = nullptr; }
        if (!fb_dc) fb_dc = ::CreateCompatibleDC(nullptr);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        fb_dib = ::CreateDIBSection(fb_dc, &bmi, DIB_RGB_COLORS, &fb_bits, nullptr, 0);
        fb_old_bmp = ::SelectObject(fb_dc, fb_dib);
        fb_w = w;
        fb_h = h;
    }

    LiveForm* find_form(uint32_t form_id) {
        auto it = forms.find(form_id);
        return it == forms.end() ? nullptr : it->second.get();
    }

    ~ServerState() {
        forms.clear();
        if (fb_dc && fb_old_bmp) ::SelectObject(fb_dc, fb_old_bmp);
        if (fb_dib) ::DeleteObject(fb_dib);
        if (fb_dc) ::DeleteDC(fb_dc);
        if (mem_dc && old_bmp) ::SelectObject(mem_dc, old_bmp);
        if (dib) ::DeleteObject(dib);
        if (mem_dc) ::DeleteDC(mem_dc);
    }
};

ServerState* g_server_state = nullptr;

void on_host_chk_tab_visible_by_id(uint32_t form_id, uint32_t /*tab_unit_id*/) {
    if (!g_server_state) return;
    if (LiveForm* form = g_server_state->find_form(form_id)) {
        sync_tab_children_visibility(*form);
    }
}

uint32_t find_window_type_by_name(std::string_view name_utf8) {
    const uint32_t root = window_root_type();
    const auto* provider = lib_for_data_type(root);
    if (!provider || !provider->info->m_pDataType) return 0;
    for (int32_t i = 0; i < provider->info->m_nDataTypeCount; ++i) {
        const auto& dt = provider->info->m_pDataType[i];
        if (dt.m_szName && decode_lib_str(dt.m_szName, provider->language) == name_utf8) {
            return (root & 0xffff0000u) | static_cast<uint32_t>(i + 1);
        }
    }
    return 0;
}

void ensure_container_clip_children(HWND hwnd, const abi::lib_data_type_info* dt, uint32_t data_type) {
    if (!hwnd || !::IsWindow(hwnd) || !dt || data_type == window_root_type()) return;
    if (!abi::HasFlag(dt->m_dwState, abi::DataTypeState::Container)) return;
    // 跳过 WS_EX_TRANSPARENT 自绘/直绘透明容器（如 Exui 选择夹Ex/分组框Ex），避免 WS_CLIPCHILDREN 裁切透明子控件
    if ((::GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0) return;
    const LONG_PTR style = ::GetWindowLongPtrW(hwnd, GWL_STYLE);
    if ((style & WS_CLIPCHILDREN) == 0) {
        ::SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_CLIPCHILDREN);
    }
}

struct NonVisualIconState {
    HMODULE  mod = nullptr;
    uint32_t bmp_id = 0;
};
constexpr UINT_PTR kNonVisualIconSubclassId = 0x45434E56u; // 'ECNV'

void paint_nonvisual_icon_dc(HDC hdc, HWND hwnd, HMODULE mod, uint32_t bmp_id) {
    if (!hdc || !hwnd) return;
    RECT rc{};
    ::GetClientRect(hwnd, &rc);
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    ::FillRect(hdc, &rc, ::GetSysColorBrush(COLOR_BTNFACE));
    ::DrawEdge(hdc, &rc, EDGE_RAISED, BF_RECT);
    if (!mod || bmp_id == 0u) return;
    HBITMAP hbmp = static_cast<HBITMAP>(
        ::LoadImageW(mod, MAKEINTRESOURCEW(bmp_id), IMAGE_BITMAP, 0, 0, LR_DEFAULTCOLOR));
    if (!hbmp) return;
    BITMAP bm{};
    if (::GetObjectW(hbmp, sizeof(bm), &bm) == sizeof(bm) && bm.bmWidth > 0 && bm.bmHeight > 0) {
        HDC src_dc = ::CreateCompatibleDC(hdc);
        if (src_dc) {
            HGDIOBJ old_src = ::SelectObject(src_dc, hbmp);
            const int w = bm.bmWidth;
            const int h = bm.bmHeight;
            const int dx = rc.left + ((rc.right - rc.left) - w) / 2;
            const int dy = rc.top + ((rc.bottom - rc.top) - h) / 2;
            const COLORREF key = ::GetPixel(src_dc, 0, 0);
            HBITMAP mask_bmp = ::CreateBitmap(w, h, 1, 1, nullptr);
            HBITMAP fg_bmp = ::CreateCompatibleBitmap(hdc, w, h);
            HDC mask_dc = ::CreateCompatibleDC(hdc);
            HDC fg_dc = ::CreateCompatibleDC(hdc);
            if (mask_bmp && fg_bmp && mask_dc && fg_dc) {
                HGDIOBJ old_m = ::SelectObject(mask_dc, mask_bmp);
                HGDIOBJ old_f = ::SelectObject(fg_dc, fg_bmp);
                ::SetBkColor(src_dc, key);
                ::BitBlt(mask_dc, 0, 0, w, h, src_dc, 0, 0, SRCCOPY);
                ::BitBlt(fg_dc, 0, 0, w, h, src_dc, 0, 0, SRCCOPY);
                ::SetTextColor(fg_dc, RGB(0, 0, 0));
                ::SetBkColor(fg_dc, RGB(255, 255, 255));
                ::BitBlt(fg_dc, 0, 0, w, h, mask_dc, 0, 0, 0x00220326u); // DSna
                const int saved = ::SaveDC(hdc);
                ::SetTextColor(hdc, RGB(0, 0, 0));
                ::SetBkColor(hdc, RGB(255, 255, 255));
                ::BitBlt(hdc, dx, dy, w, h, mask_dc, 0, 0, SRCAND);
                ::BitBlt(hdc, dx, dy, w, h, fg_dc, 0, 0, SRCPAINT);
                if (saved) ::RestoreDC(hdc, saved);
                ::SelectObject(fg_dc, old_f);
                ::SelectObject(mask_dc, old_m);
            } else {
                ::BitBlt(hdc, dx, dy, w, h, src_dc, 0, 0, SRCCOPY);
            }
            if (fg_dc) ::DeleteDC(fg_dc);
            if (mask_dc) ::DeleteDC(mask_dc);
            if (fg_bmp) ::DeleteObject(fg_bmp);
            if (mask_bmp) ::DeleteObject(mask_bmp);
            ::SelectObject(src_dc, old_src);
            ::DeleteDC(src_dc);
        }
    }
    ::DeleteObject(hbmp);
}

LRESULT CALLBACK nonvisual_icon_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                              UINT_PTR id, DWORD_PTR data) {
    auto* st = reinterpret_cast<NonVisualIconState*>(data);
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = ::BeginPaint(hwnd, &ps);
        if (hdc && st) paint_nonvisual_icon_dc(hdc, hwnd, st->mod, st->bmp_id);
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_PRINTCLIENT) {
        if (wp && st) paint_nonvisual_icon_dc(reinterpret_cast<HDC>(wp), hwnd, st->mod, st->bmp_id);
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, nonvisual_icon_subclass_proc, id);
        delete st;
    }
    return ::DefSubclassProc(hwnd, msg, wp, lp);
}

void install_nonvisual_icon_if_needed(HWND chwnd, uint32_t data_type, const abi::lib_data_type_info* dt) {
    if (!chwnd || !::IsWindow(chwnd) || !dt) return;
    if (!abi::HasFlag(dt->m_dwState, abi::DataTypeState::FunctionProvider)) return;
    if (dt->m_dwUnitBmpID == 0u) return;
    const CoreSlot* lib = lib_for_data_type(data_type);
    if (!lib || !lib->module) return;
    wchar_t cls[64]{};
    if (::GetClassNameW(chwnd, cls, 64) <= 0) return;
    // 仅对使用裸 Win32 STATIC 占位的非可视功能组件（如 vclbase 对话框、jedi 每日一贴等）兜底绘制 3D 图标框，
    // 不干扰 ert 等已自带定制窗口类（_EL_*）与图标绘制的非可视组件。
    if (_wcsicmp(cls, L"Static") != 0) return;
    if (!::FindResourceW(lib->module, MAKEINTRESOURCEW(dt->m_dwUnitBmpID), RT_BITMAP)) return;
    DWORD_PTR existing = 0;
    if (::GetWindowSubclass(chwnd, nonvisual_icon_subclass_proc, kNonVisualIconSubclassId, &existing)) return;
    auto* st = new NonVisualIconState{lib->module, dt->m_dwUnitBmpID};
    if (!::SetWindowSubclass(chwnd, nonvisual_icon_subclass_proc, kNonVisualIconSubclassId,
                             reinterpret_cast<DWORD_PTR>(st))) {
        delete st;
    }
}

struct UnitBasePropsInput {
    std::string          tag;
    bool                 visible = true;
    bool                 disabled = false;
    std::vector<uint8_t> cursor_data;
    int32_t              tab_page = -1;
};

bool add_unit_to_form(LiveForm& form, uint32_t data_type, int32_t x, int32_t y, int32_t w, int32_t h,
                      std::string& out_err,
                      const std::string& preferred_name = {},
                      const std::vector<uint8_t>* prop_blob = nullptr,
                      uint32_t requested_parent_id = 0,
                      const UnitBasePropsInput* base_props = nullptr) {
    if (form.units.empty() || !form.host_hwnd) {
        out_err = "尚未创建设计窗体";
        return false;
    }
    const abi::lib_data_type_info* dt = core_type_for(data_type);
    auto create_fn = abi::GetInterface<abi::pfn_create_unit_t>(dt, abi::InterfaceId::CreateUnit);
    if (!dt || !create_fn) {
        out_err = "该组件没有 ITF_CREATE_UNIT";
        return false;
    }
    HWND parent_hwnd = form.units.front().hwnd;
    uint32_t actual_parent_id = form.units.front().id;
    int32_t new_tab_page = 0;
    const bool is_func_provider = abi::HasFlag(dt->m_dwState, abi::DataTypeState::FunctionProvider);
    if (!is_func_provider && requested_parent_id != 0 && requested_parent_id != actual_parent_id) {
        for (size_t i = 1; i < form.units.size(); ++i) {
            const auto& cand = form.units[i];
            if (cand.id != requested_parent_id || !cand.hwnd || !::IsWindow(cand.hwnd)) continue;
            const abi::lib_data_type_info* cdt = core_type_for(cand.data_type);
            if (cdt && abi::HasFlag(cdt->m_dwState, abi::DataTypeState::Container)) {
                parent_hwnd = cand.hwnd;
                actual_parent_id = cand.id;
                if (abi::HasFlag(cdt->m_dwState, abi::DataTypeState::TabUnit)) {
                    new_tab_page = (base_props && base_props->tab_page >= 0)
                                       ? base_props->tab_page
                                       : std::max<int32_t>(0, query_tab_cur_sel(cand));
                }
                ensure_container_clip_children(parent_hwnd, cdt, cand.data_type);
                break;
            }
        }
    }
    const uint32_t uid = form.next_unit_id++;
    RECT before{}, after{};
    ::GetClientRect(form.units.front().hwnd, &before);
    const bool has_blob = (prop_blob && !prop_blob->empty());
    const abi::hunit_t hu = create_fn(
        has_blob ? const_cast<abi::byte_t*>(prop_blob->data()) : nullptr,
        has_blob ? static_cast<int32_t>(prop_blob->size()) : 0,
        WS_CLIPSIBLINGS, parent_hwnd, static_cast<UINT>(uid & 0xFFFFu), nullptr,
        x, y, w, h, form.form_id, uid, form.host_hwnd, TRUE);
    if (!hu) {
        out_err = "ITF_CREATE_UNIT 返回 0";
        return false;
    }
    HWND chwnd = hwnd_of_hunit(hu, data_type);
    if (chwnd && ::IsWindow(chwnd)) {
        ensure_container_clip_children(chwnd, dt, data_type);
        install_nonvisual_icon_if_needed(chwnd, data_type, dt);
        ::MoveWindow(chwnd, x, y, w, h, TRUE);
        // 新创建组件置于同级 Z 序最前，避免被先创建的容器/兄弟遮挡
        ::SetWindowPos(chwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (is_win32_auto_dock_control(chwnd)) {
            ::SendMessageW(chwnd, WM_SIZE, 0, 0);
        }
        ::ShowWindow(chwnd, SW_SHOWNA);
        ::UpdateWindow(chwnd);
    }
    if (parent_hwnd && ::IsWindow(parent_hwnd)) {
        ::InvalidateRect(parent_hwnd, nullptr, TRUE);
        ::UpdateWindow(parent_hwnd);
    }
    LiveUnit lu;
    lu.id = uid;
    lu.parent_id = actual_parent_id;
    lu.data_type = data_type;
    lu.type_name = decode_lib_str(dt->m_szName, lang_for_data_type(data_type));
    auto ascii_ieq = [](const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            unsigned char ca = static_cast<unsigned char>(a[i]);
            unsigned char cb = static_cast<unsigned char>(b[i]);
            if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + 32);
            if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + 32);
            if (ca != cb) return false;
        }
        return true;
    };
    auto name_used = [&](const std::string& cand) {
        for (const auto& existing : form.units) {
            if (ascii_ieq(existing.name, cand)) return true;
        }
        return false;
    };
    if (!preferred_name.empty()) {
        if (!name_used(preferred_name)) {
            lu.name = preferred_name;
        } else {
            // 对齐原版易语言：保留自定义前缀，剥离尾部数字后递增最小可用编号
            std::string base = preferred_name;
            while (!base.empty() && base.back() >= '0' && base.back() <= '9') {
                base.pop_back();
            }
            if (base.empty()) base = lu.type_name;
            for (int n = 1;; ++n) {
                std::string cand = base + std::to_string(n);
                if (!name_used(cand)) { lu.name = std::move(cand); break; }
            }
        }
    } else {
        for (int n = 1;; ++n) {
            std::string cand = lu.type_name + std::to_string(n);
            if (!name_used(cand)) { lu.name = std::move(cand); break; }
        }
    }
    lu.hunit = hu;
    lu.hwnd = chwnd;
    lu.left = x;
    lu.top = y;
    lu.width = w;
    lu.height = h;
    if (base_props) {
        lu.tag = base_props->tag;
        lu.visible = base_props->visible;
        lu.disabled = base_props->disabled;
        lu.cursor_data = base_props->cursor_data.empty()
                             ? std::vector<uint8_t>(4u, 0u)
                             : base_props->cursor_data;
    }
    lu.tab_page = new_tab_page;
    if (is_tab_unit_type(data_type)) {
        lu.tab_page_count = std::max<int32_t>(1, query_tab_count(lu));
    }
    form.units.push_back(std::move(lu));
    sync_tab_children_visibility(form);
    pump_messages_brief();
    if (::GetClientRect(form.units.front().hwnd, &after) && !::EqualRect(&before, &after))
        form.client_changed = true;
    sync_child_rects_from_hwnds(form);
    return true;
}

bool recreate_live_unit(LiveForm& form, size_t unit_index) {
    if (unit_index == 0 || unit_index >= form.units.size() || !form.host_hwnd) return false;
    auto& u = form.units[unit_index];
    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
    auto create_fn = abi::GetInterface<abi::pfn_create_unit_t>(dt, abi::InterfaceId::CreateUnit);
    auto get_all_fn = abi::GetInterface<abi::pfn_get_all_property_data_t>(dt, abi::InterfaceId::GetAllPropertyData);
    if (!create_fn) return false;

    std::vector<uint8_t> prop_blob;
    if (get_all_fn && u.hunit) {
        HGLOBAL hg = reinterpret_cast<HGLOBAL>(get_all_fn(u.hunit));
        if (hg) {
            const SIZE_T sz = ::GlobalSize(hg);
            const void* locked = ::GlobalLock(hg);
            if (locked && sz > 0) {
                prop_blob.resize(sz);
                std::memcpy(prop_blob.data(), locked, sz);
            }
            if (locked) ::GlobalUnlock(hg);
            ::GlobalFree(hg);
        }
    }
    HWND parent_hwnd = form.units.front().hwnd;
    if (u.parent_id != 0) {
        for (const auto& cand : form.units) {
            if (cand.id == u.parent_id && cand.hwnd && ::IsWindow(cand.hwnd)) {
                parent_hwnd = cand.hwnd;
                break;
            }
        }
    }
    // 对齐 MFC SupportLibrary.cpp:3061-3078：容器重建前先暂存所有子 HWND，避免 DestroyWindow 级联销毁子组件！
    struct SavedChild {
        HWND hwnd = nullptr;
        size_t unit_idx = 0;
        int32_t left = 0, top = 0, width = 0, height = 0;
    };
    std::vector<SavedChild> saved_children;
    if (dt && abi::HasFlag(dt->m_dwState, abi::DataTypeState::Container) && u.hwnd && ::IsWindow(u.hwnd)) {
        for (HWND ch = ::GetTopWindow(u.hwnd); ch; ch = ::GetWindow(ch, GW_HWNDNEXT)) {
            SavedChild sc;
            sc.hwnd = ch;
            for (size_t k = 1; k < form.units.size(); ++k) {
                if (form.units[k].hwnd == ch) {
                    sc.unit_idx = k;
                    sc.left = form.units[k].left;
                    sc.top = form.units[k].top;
                    sc.width = form.units[k].width;
                    sc.height = form.units[k].height;
                    break;
                }
            }
            saved_children.push_back(sc);
        }
        for (const auto& sc : saved_children) {
            if (sc.hwnd && ::IsWindow(sc.hwnd)) {
                ::SetParent(sc.hwnd, form.host_hwnd);
            }
        }
    }
    HWND prev_sibling = (u.hwnd && ::IsWindow(u.hwnd)) ? ::GetWindow(u.hwnd, GW_HWNDPREV) : nullptr;

    const UINT ctrl_id = static_cast<UINT>(u.id & 0xFFFFu);
    destroy_hunit(u.hunit, u.data_type);
    u.hunit = 0;
    u.hwnd = nullptr;

    const abi::hunit_t new_hunit = create_fn(
        prop_blob.empty() ? nullptr : prop_blob.data(),
        static_cast<int32_t>(prop_blob.size()),
        WS_CLIPSIBLINGS, parent_hwnd, ctrl_id, nullptr,
        u.left, u.top, std::max<int32_t>(1, u.width), std::max<int32_t>(1, u.height),
        form.form_id, u.id, form.host_hwnd, TRUE);
    HWND new_hwnd = hwnd_of_hunit(new_hunit, u.data_type);
    u.hunit = new_hunit;
    u.hwnd = new_hwnd;
    if (new_hwnd && ::IsWindow(new_hwnd)) {
        ensure_container_clip_children(new_hwnd, dt, u.data_type);
        ::MoveWindow(new_hwnd, u.left, u.top, std::max<int32_t>(1, u.width), std::max<int32_t>(1, u.height), TRUE);
        ::SetWindowPos(new_hwnd, (prev_sibling && ::IsWindow(prev_sibling)) ? prev_sibling : HWND_TOP,
                       0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (is_win32_auto_dock_control(new_hwnd)) {
            ::SendMessageW(new_hwnd, WM_SIZE, 0, 0);
        }
        ::ShowWindow(new_hwnd, SW_SHOWNA);
        for (auto it = saved_children.rbegin(); it != saved_children.rend(); ++it) {
            if (it->hwnd && ::IsWindow(it->hwnd)) {
                ::SetParent(it->hwnd, new_hwnd);
                if (it->unit_idx > 0) {
                    ::MoveWindow(it->hwnd, it->left, it->top,
                                 std::max<int32_t>(1, it->width), std::max<int32_t>(1, it->height), TRUE);
                }
                ::SetWindowPos(it->hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                ::ShowWindow(it->hwnd, SW_SHOWNA);
            }
        }
        sync_tab_children_visibility(form);
        ::InvalidateRect(new_hwnd, nullptr, TRUE);
        ::UpdateWindow(new_hwnd);
    }
    pump_messages_brief();
    sync_child_rects_from_hwnds(form);
    return new_hunit != 0 && new_hwnd != nullptr;
}

// 管道每次只有一个未决操作。仅在等下一条请求时调度窗口消息，避免嵌套执行 RPC。
bool read_exact(HANDLE h, void* buf, size_t n, FrameWatch* watch = nullptr) {
    auto* p = static_cast<uint8_t*>(buf);
    size_t got = 0;
    while (got < n) {
        DWORD chunk = 0;
        OVERLAPPED io{};
        if (!::ReadFile(h, p + got, static_cast<DWORD>(n - got), &chunk, &io)) {
            if (::GetLastError() != ERROR_IO_PENDING) return false;
            while (watch) {
                const DWORD result = ::MsgWaitForMultipleObjectsEx(
                    1, &h, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                if (result == WAIT_OBJECT_0) break;
                if (result != WAIT_OBJECT_0 + 1) {
                    ::CancelIoEx(h, &io);
                    ::GetOverlappedResult(h, &io, &chunk, TRUE);
                    return false;
                }
                if (pump_messages_brief(watch->root)) watch->painted();
            }
            if (!::GetOverlappedResult(h, &io, &chunk, TRUE)) return false;
        }
        if (!chunk) return false;
        got += chunk;
    }
    return true;
}

bool write_exact(HANDLE h, const void* buf, size_t n) {
    const auto* p = static_cast<const uint8_t*>(buf);
    size_t sent = 0;
    while (sent < n) {
        DWORD chunk = 0;
        OVERLAPPED io{};
        if (!::WriteFile(h, p + sent, static_cast<DWORD>(n - sent), &chunk, &io) &&
            (::GetLastError() != ERROR_IO_PENDING || !::GetOverlappedResult(h, &io, &chunk, TRUE))) return false;
        if (!chunk) return false;
        sent += chunk;
    }
    return true;
}

bool send_reply(HANDLE pipe, uint32_t op, uint32_t seq, int32_t status,
                uint32_t server_us, const void* payload, uint32_t payload_bytes) {
    RpcReplyHeader rh{kRpcMagic, op, seq, status, server_us, payload_bytes};
    if (!write_exact(pipe, &rh, sizeof(rh))) return false;
    if (payload_bytes > 0 && payload && !write_exact(pipe, payload, payload_bytes)) return false;
    return true;
}

bool send_error(HANDLE pipe, uint32_t op, uint32_t seq, int32_t status, uint32_t us, std::string_view msg) {
    return send_reply(pipe, op, seq, status, us, msg.data(), static_cast<uint32_t>(msg.size()));
}

void write_unit_properties_wire(const LiveForm& form, uint32_t unit_index, WireWriter& rep,
                                std::unordered_map<const abi::lib_data_type_info*, bool>* probe_cache = nullptr) {
    const auto& u = form.units[unit_index];
    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
    bool table_ok = false;
    if (dt) {
        if (probe_cache) {
            auto it = probe_cache->find(dt);
            if (it != probe_cache->end()) {
                table_ok = it->second;
            } else {
                table_ok = seh_probe_property_table(dt);
                probe_cache->emplace(dt, table_ok);
            }
        } else {
            table_ok = seh_probe_property_table(dt);
        }
    }
    const bool placeholder_mode = (u.is_placeholder || !dt || !table_ok ||
                                   !dt->m_pPropertyBegin || dt->m_nPropertyCount <= 0);
    auto get_prop = (!placeholder_mode && dt)
        ? seh_get_interface<abi::pfn_get_property_data_t>(dt, abi::InterfaceId::GetPropertyData)
        : nullptr;
    struct PropOut {
        int32_t index;
        int16_t kind;
        uint16_t state;
        std::string name, desc, val, extra;
        uint32_t color_argb = kPropColorDefault;
        std::vector<std::string> choices;
        std::vector<int32_t> choice_vals;
        bool is_cust = false, is_ro = false;
    };
    const abi::lang unit_lang = lang_for_data_type(u.data_type);
    std::vector<PropOut> items;
    // 原版 e.exe / MFC 属性表第 0 行恒为合成宿主行「名称」(index = -1)，其后才是 m_pPropertyBegin[0..7] (左边/顶边/宽度/高度/标记/可视/禁止/鼠标指针)
    {
        PropOut name_item{};
        name_item.index = -1;
        name_item.kind = static_cast<int16_t>(abi::PropertyKind::Text);
        name_item.state = 0;
        name_item.name = "名称";
        name_item.desc = "窗口或组件在代码中的唯一标识名称。";
        name_item.val = u.name;
        name_item.is_ro = (unit_index == 0);
        items.push_back(std::move(name_item));
    }
    if (placeholder_mode) {
        const char* host_names[8] = {"左边", "顶边", "宽度", "高度", "标记", "可视", "禁止", "鼠标指针"};
        const int16_t host_kinds[8] = {
            static_cast<int16_t>(abi::PropertyKind::Int),
            static_cast<int16_t>(abi::PropertyKind::Int),
            static_cast<int16_t>(abi::PropertyKind::Int),
            static_cast<int16_t>(abi::PropertyKind::Int),
            static_cast<int16_t>(abi::PropertyKind::Text),
            static_cast<int16_t>(abi::PropertyKind::Bool),
            static_cast<int16_t>(abi::PropertyKind::Bool),
            static_cast<int16_t>(abi::PropertyKind::Cursor),
        };
        for (int32_t i = 0; i < 8; ++i) {
            PropOut item{};
            item.index = i;
            item.kind = host_kinds[i];
            item.name = host_names[i];
            item.desc = "该组件所在支持库未能载入，当前仅保留基础几何与原始属性数据。";
            item.is_ro = false;
            if (i == 0) item.val = std::to_string(u.left);
            else if (i == 1) item.val = std::to_string(u.top);
            else if (i == 2) item.val = std::to_string(u.width);
            else if (i == 3) item.val = std::to_string(u.height);
            else if (i == 4) item.val = u.tag;
            else if (i == 5) item.val = u.visible ? "真" : "假";
            else if (i == 6) item.val = u.disabled ? "真" : "假";
            else if (i == 7) {
                for (const auto& ce : easycore_ide::fne_codec::kPropertyCursors) {
                    item.choices.emplace_back(ce.name);
                    item.choice_vals.push_back(ce.id);
                }
                item.val = easycore_ide::fne_codec::cursor_display_from_bytes(u.cursor_data);
                item.extra = std::to_string(u.cursor_data.size());
            }
            items.push_back(std::move(item));
        }
        PropOut status_item{};
        status_item.index = 8;
        status_item.kind = static_cast<int16_t>(abi::PropertyKind::Text);
        status_item.name = "载入状态";
        status_item.desc = "组件所在支持库缺失或载入失败，原有扩展属性字节已完整保留，不会在保存时丢失。";
        status_item.val = "因所在支持库载入出错而无法创建";
        status_item.is_ro = true;
        items.push_back(std::move(status_item));
    }
    for (int32_t i = 0; !placeholder_mode && i < dt->m_nPropertyCount; ++i) {
        const auto& p = dt->m_pPropertyBegin[i];
        if (abi::HasFlag(p.m_wState, abi::PropertyState::Hidden)) continue;
        PropOut item{};
        item.index = i;
        item.kind = static_cast<int16_t>(p.m_shtType);
        item.state = abi::Raw(p.m_wState);
        item.name = decode_lib_str(p.m_szName, unit_lang);
        item.desc = decode_lib_str(p.m_szExplain, unit_lang);
        item.is_cust = (p.m_shtType == abi::PropertyKind::Customize);
        const bool allow_cannot_init = is_tab_cur_prop(dt, i);
        const bool design_ro = abi::HasFlag(p.m_wState, abi::PropertyState::ReadOnly) ||
                               (abi::HasFlag(p.m_wState, abi::PropertyState::CannotInit) && !allow_cannot_init);
        const bool can_edit_kind = item.is_cust || is_property_kind_editable(p.m_shtType) ||
                                   is_property_kind_blob_editable(p.m_shtType);
        item.is_ro = design_ro || !can_edit_kind;
        parse_pick_options(p.m_shtType, p.m_szzPickStr, unit_lang, item.choices, item.choice_vals);

        if (i < kHostPublicPropCount) {
            const bool editable_host_prop =
                ((i == 0 || i == 1) && unit_index > 0) ||
                (i >= 2 && i <= 7);
            item.is_ro = !editable_host_prop;
            if (i == 0) item.val = std::to_string(u.left);
            else if (i == 1) item.val = std::to_string(u.top);
            else if (i == 2) item.val = std::to_string(u.width);
            else if (i == 3) item.val = std::to_string(u.height);
            else if (i == 4) item.val = u.tag;
            else if (i == 5) item.val = u.visible ? "真" : "假";
            else if (i == 6) item.val = u.disabled ? "真" : "假";
            else if (i == 7) {
                item.choices.clear();
                item.choice_vals.clear();
                for (const auto& ce : easycore_ide::fne_codec::kPropertyCursors) {
                    item.choices.emplace_back(ce.name);
                    item.choice_vals.push_back(ce.id);
                }
                item.val = easycore_ide::fne_codec::cursor_display_from_bytes(u.cursor_data);
                item.extra = std::to_string(u.cursor_data.size());
            }
        } else if (get_prop && u.hunit) {
            if (!can_edit_kind) {
                item.val = unimplemented_kind_label(p.m_shtType);
            } else {
                abi::unit_property_value val{};
                DWORD exc_code = 0;
                if (seh_get_property_data(get_prop, u.hunit, i - kHostPublicPropCount, &val, &exc_code)) {
                    switch (p.m_shtType) {
                        case abi::PropertyKind::Bool:
                            item.val = val.m_bool ? "真" : "假";
                            break;
                        case abi::PropertyKind::Int:
                            item.val = std::to_string(val.m_int);
                            break;
                        case abi::PropertyKind::Double: {
                            char buf[64]{};
                            std::snprintf(buf, sizeof(buf), "%.12g", val.m_double);
                            item.val = buf;
                            break;
                        }
                        case abi::PropertyKind::DateTime:
                            item.val = easycore_ide::fne_codec::format_ole_date_utf8(val.m_dtDateTime);
                            break;
                        case abi::PropertyKind::FileName:
                            if (seh_touch_cstr(val.m_szFileName))
                                item.val = decode_lib_str(val.m_szFileName, unit_lang);
                            break;
                        case abi::PropertyKind::Font: {
                            easycore_ide::fne_codec::UnitFontSpec fs{};
                            const bool data_ok = val.m_data.m_pData && val.m_data.m_nDataSize > 0 &&
                                seh_touch_bytes(val.m_data.m_pData, static_cast<size_t>(val.m_data.m_nDataSize));
                            if (data_ok && decode_logfont_bytes(val.m_data.m_pData, val.m_data.m_nDataSize, unit_lang, fs)) {
                                item.val = easycore_ide::fne_codec::format_unit_font_display(fs);
                                item.extra = easycore_ide::fne_codec::encode_unit_font_spec(fs);
                            } else {
                                item.val = "(默认字体)";
                                item.extra = "__DEFAULT__";
                            }
                            break;
                        }
                        case abi::PropertyKind::Pic:
                        case abi::PropertyKind::Icon:
                        case abi::PropertyKind::Cursor:
                        case abi::PropertyKind::Music:
                        case abi::PropertyKind::ImageList: {
                            const bool data_ok = val.m_data.m_pData && val.m_data.m_nDataSize > 0 &&
                                seh_touch_bytes(val.m_data.m_pData, static_cast<size_t>(val.m_data.m_nDataSize));
                            const size_t nbytes = data_ok ? static_cast<size_t>(val.m_data.m_nDataSize) : 0u;
                            item.val = easycore_ide::fne_codec::format_binary_prop_summary(
                                data_ok ? val.m_data.m_pData : nullptr, nbytes, p.m_shtType);
                            item.extra = std::to_string(nbytes);
                            break;
                        }
                        case abi::PropertyKind::PickInt:
                            if (val.m_int >= 0 && static_cast<size_t>(val.m_int) < item.choices.size())
                                item.val = item.choices[static_cast<size_t>(val.m_int)];
                            else item.val = std::to_string(val.m_int);
                            break;
                        case abi::PropertyKind::PickSpecInt: {
                            bool matched = false;
                            for (size_t k = 0; k < item.choice_vals.size() && k < item.choices.size(); ++k) {
                                if (item.choice_vals[k] == val.m_int) {
                                    item.val = item.choices[k];
                                    matched = true;
                                    break;
                                }
                            }
                            if (!matched) item.val = std::to_string(val.m_int);
                            break;
                        }
                        case abi::PropertyKind::Color:
                        case abi::PropertyKind::ColorTrans:
                        case abi::PropertyKind::ColorBack:
                            item.color_argb = rgb_from_colorref(val.m_clr);
                            if (item.color_argb == kPropColorDefault)
                                item.val = (p.m_shtType == abi::PropertyKind::ColorTrans) ? "透明色" : "默认底色";
                            break;
                        case abi::PropertyKind::Customize:
                            item.val = "(点击 ... 自定义)";
                            break;
                        default:
                            if (abi::IsUnitTextProperty(p.m_shtType)) {
                                if (seh_touch_cstr(val.m_szText))
                                    item.val = decode_lib_str(val.m_szText, unit_lang);
                            } else {
                                item.val = unimplemented_kind_label(p.m_shtType);
                                item.is_ro = true;
                            }
                            break;
                    }
                } else if (exc_code != 0) {
                    item.is_ro = true;
                }
            }
        }
        items.push_back(std::move(item));
    }
    rep.u32(static_cast<uint32_t>(items.size()));
    for (const auto& it : items) {
        rep.i32(it.index);
        rep.u16(static_cast<uint16_t>(it.kind));
        rep.u16(it.state);
        rep.str(it.name);
        rep.str(it.desc);
        rep.str(it.val);
        rep.u32(it.color_argb);
        rep.u32(static_cast<uint32_t>(it.choices.size()));
        for (const auto& ch : it.choices) rep.str(ch);
        rep.u32(static_cast<uint32_t>(it.choice_vals.size()));
        for (int32_t cv : it.choice_vals) rep.i32(cv);
        rep.b(it.is_cust);
        rep.b(it.is_ro);
        rep.str(it.extra);
    }
}

void write_unit_dsl_props_wire(const LiveForm& form, uint32_t unit_index, WireWriter& rep,
                               std::unordered_map<const abi::lib_data_type_info*, bool>& probe_cache) {
    const auto& u = form.units[unit_index];
    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
    bool table_ok = false;
    if (dt) {
        auto it = probe_cache.find(dt);
        if (it != probe_cache.end()) {
            table_ok = it->second;
        } else {
            table_ok = seh_probe_property_table(dt);
            probe_cache.emplace(dt, table_ok);
        }
    }
    if (u.is_placeholder || !u.hunit || !dt || !table_ok ||
        !dt->m_pPropertyBegin || dt->m_nPropertyCount <= kHostPublicPropCount) {
        rep.u32(0u);
        return;
    }
    auto get_prop = seh_get_interface<abi::pfn_get_property_data_t>(dt, abi::InterfaceId::GetPropertyData);
    if (!get_prop) {
        rep.u32(0u);
        return;
    }
    const abi::lang unit_lang = lang_for_data_type(u.data_type);
    std::vector<std::pair<std::string, std::string>> dsl_props;
    for (int32_t i = kHostPublicPropCount; i < dt->m_nPropertyCount; ++i) {
        const auto& p = dt->m_pPropertyBegin[i];
        if (abi::HasFlag(p.m_wState, abi::PropertyState::Hidden) ||
            abi::HasFlag(p.m_wState, abi::PropertyState::ReadOnly) ||
            abi::HasFlag(p.m_wState, abi::PropertyState::CannotInit)) {
            continue;
        }
        const auto kind = p.m_shtType;
        if (kind != abi::PropertyKind::Text &&
            kind != abi::PropertyKind::EditPickText &&
            kind != abi::PropertyKind::Bool &&
            kind != abi::PropertyKind::PickInt &&
            kind != abi::PropertyKind::PickText) {
            continue;
        }
        std::string name = decode_lib_str(p.m_szName, unit_lang);
        if (kind == abi::PropertyKind::Bool) {
            if (name != "是否允许多行" && name != "选中" && name != "默认按钮" &&
                name != "文件必须存在" && name != "文件覆盖提示" &&
                name != "最大化按钮" && name != "最小化按钮") {
                continue;
            }
        } else if (kind == abi::PropertyKind::PickInt || kind == abi::PropertyKind::PickText) {
            if (name != "边框" && name != "位置" && name != "滚动条" &&
                name != "对齐方式" && name != "输入方式" && name != "类型") {
                continue;
            }
        }
        abi::unit_property_value val{};
        DWORD exc_code = 0;
        if (!seh_get_property_data(get_prop, u.hunit, i - kHostPublicPropCount, &val, &exc_code)) {
            continue;
        }
        std::string val_utf8;
        if (kind == abi::PropertyKind::Bool) {
            val_utf8 = val.m_bool ? "真" : "假";
        } else if (kind == abi::PropertyKind::PickInt) {
            std::vector<std::string> choices;
            std::vector<int32_t> choice_vals;
            parse_pick_options(kind, p.m_szzPickStr, unit_lang, choices, choice_vals);
            if (val.m_int >= 0 && static_cast<size_t>(val.m_int) < choices.size())
                val_utf8 = std::move(choices[static_cast<size_t>(val.m_int)]);
            else
                val_utf8 = std::to_string(val.m_int);
        } else if (abi::IsUnitTextProperty(kind)) {
            if (seh_touch_cstr(val.m_szText)) {
                val_utf8 = decode_lib_str(val.m_szText, unit_lang);
            }
        }
        if (!val_utf8.empty()) {
            dsl_props.emplace_back(std::move(name), std::move(val_utf8));
        }
    }
    rep.u32(static_cast<uint32_t>(dsl_props.size()));
    for (const auto& kv : dsl_props) {
        rep.str(kv.first);
        rep.str(kv.second);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE, LPWSTR, int) {
    // 禁用崩溃弹窗，保证发生第三方 .fne 内存异常时立即退出由 64 位宿主秒级自愈
    ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES | ICC_TAB_CLASSES |
                                          ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_PROGRESS_CLASS};
    ::InitCommonControlsEx(&icc);

    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    std::wstring pipe_name;
    std::wstring shm_name;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"--pipe") == 0 && i + 1 < argc) pipe_name = argv[++i];
        else if (std::wcscmp(argv[i], L"--shm") == 0 && i + 1 < argc) shm_name = argv[++i];
        else if (std::wcscmp(argv[i], L"--staged-exe-dir") == 0) g_staged_exe_dir = true;
    }
    if (argv) ::LocalFree(argv);
    if (pipe_name.empty() || shm_name.empty()) return 2;

    WNDCLASSW wc{};
    wc.lpfnWndProc = &offscreen_form_host_wndproc;
    wc.hInstance = hinst;
    wc.lpszClassName = L"EasyCoreFneOffscreenHost";
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    ::RegisterClassW(&wc);

    WNDCLASSW pwc{};
    pwc.style = CS_HREDRAW | CS_VREDRAW;
    pwc.lpfnWndProc = &missing_unit_placeholder_wndproc;
    pwc.hInstance = hinst;
    pwc.lpszClassName = kMissingUnitPlaceholderClass;
    pwc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    ::RegisterClassW(&pwc);

    HANDLE shm = ::OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, shm_name.c_str());
    if (!shm) return 3;
    auto* shm_base = static_cast<uint8_t*>(::MapViewOfFile(shm, FILE_MAP_ALL_ACCESS, 0, 0, kShmMaxBytes));
    if (!shm_base) { ::CloseHandle(shm); return 4; }

    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int tries = 0; tries < 100; ++tries) {
        pipe = ::CreateFileW(pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                             FILE_FLAG_OVERLAPPED, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) break;
        ::Sleep(10);
    }
    if (pipe == INVALID_HANDLE_VALUE) {
        ::UnmapViewOfFile(shm_base);
        ::CloseHandle(shm);
        return 5;
    }

    ServerState state;
    state.hinst = hinst;
    state.shm_base = shm_base;
    g_server_state = &state;
    ensure_host_main_proxy_window(hinst);
    std::vector<uint8_t> req_buf;
    WireWriter rep;
    bool running = true;

    while (running) {
        RpcRequestHeader hdr{};
        if (!read_exact(pipe, &hdr, sizeof(hdr), &state.watch)) break;
        if (hdr.magic != kRpcMagic || hdr.payload_bytes > 16u * 1024u * 1024u) break;
        req_buf.resize(hdr.payload_bytes);
        if (hdr.payload_bytes > 0 && !read_exact(pipe, req_buf.data(), hdr.payload_bytes)) break;

        const auto t0 = std::chrono::steady_clock::now();
        auto elapsed_us = [&]() -> uint32_t {
            return static_cast<uint32_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - t0).count());
        };

        WireReader rd(req_buf.data(), req_buf.size());
        rep.clear();

        switch (static_cast<RpcOp>(hdr.op)) {
            case RpcOp::Ping: {
                rep.u32(kHostBitness);
                rep.u32(::GetCurrentProcessId());
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::LoadCore: {
                const std::string path_utf8 = rd.str();
                if (!rd.ok() || path_utf8.empty()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "核心支持库路径无效");
                    break;
                }
                const std::string core_fname = file_name_from_utf8(path_utf8);
                if (g_core.module && g_core.info && g_core.path_utf8 == path_utf8) {
                    write_lib_summary(rep, g_core.info, g_core.file_name, path_utf8, 1u, is_legacy_core(g_core.info));
                    send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                    break;
                }
                if (g_core.module) {
                    state.forms.clear();
                    ::FreeLibrary(g_core.module);
                    g_core = {};
                }
                const std::wstring wpath = utf8_to_wide(path_utf8);
                HMODULE mod = ::LoadLibraryExW(wpath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
                if (!mod) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(),
                               "LoadLibraryExW 载入核心库 " + core_fname + " 失败 (err=" + std::to_string(::GetLastError()) + ")");
                    break;
                }
                const abi::lib_info* info = nullptr;
                DWORD exc_code = 0;
                if (!seh_query_lib_info(mod, &host_notify_sys, info, exc_code) ||
                    !info || !info->m_pDataType || info->m_nDataTypeCount <= 0) {
                    ::FreeLibrary(mod);
                    if (exc_code != 0) {
                        char hex[32]{};
                        std::snprintf(hex, sizeof(hex), "0x%08lX", static_cast<unsigned long>(exc_code));
                        send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(),
                                   "核心库 " + core_fname + " GetNewInf 发生异常 (" + hex + ")");
                    } else {
                        send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(),
                                   "核心库 " + core_fname + " 返回无效 LIB_INFO");
                    }
                    break;
                }
                g_core.module = mod;
                g_core.info = info;
                g_core.language = static_cast<abi::lang>(info->m_nLanguage);
                g_core.file_name = core_fname;
                g_core.path_utf8 = path_utf8;
                const bool is_ert = edk::runtime::from_guid(decode_lib_str(info->m_szGuid, g_core.language)) ==
                                    edk::runtime::CoreKind::Ert;
                const bool cwnd_ok = !is_ert && probe_core_cwnd(info->m_pfnNotify);
                if (!is_ert && !cwnd_ok) {
                    send_error(pipe, hdr.op, hdr.seq, -4, elapsed_us(),
                               "核心库 " + core_fname + " 缺少 NAS_CREATE_CWND_OBJECT_FROM_HWND 通知支持");
                    break;
                }
                write_lib_summary(rep, info, g_core.file_name, path_utf8, 1u, cwnd_ok);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::ProbeLibrary: {
                const std::string file_name = rd.str();
                const std::string path_utf8 = rd.str();
                if (!rd.ok() || path_utf8.empty()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "支持库路径无效");
                    break;
                }
                const std::wstring wpath = utf8_to_wide(path_utf8);
                HMODULE mod = ::LoadLibraryExW(wpath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
                if (!mod) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(),
                               "LoadLibraryExW 载入失败 (" + std::to_string(::GetLastError()) + ")");
                    break;
                }
                const abi::lib_info* info = nullptr;
                DWORD exc_code = 0;
                if (!seh_query_lib_info(mod, nullptr, info, exc_code) || !info) {
                    ::FreeLibrary(mod);
                    if (exc_code != 0) {
                        char hex[32]{};
                        std::snprintf(hex, sizeof(hex), "0x%08lX", static_cast<unsigned long>(exc_code));
                        send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(),
                                   std::string("GetNewInf 发生异常 (") + hex + ")");
                    } else {
                        send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(), "无效的 LIB_INFO");
                    }
                    break;
                }
                write_lib_summary(rep, info, file_name, path_utf8, 2u, false);
                ::FreeLibrary(mod);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::ProbeMetaJson: {
                const std::string file_stem = rd.str();
                const std::string path_utf8 = rd.str();
                const bool pretty = rd.remaining() > 0 ? rd.b() : true;
                if (!rd.ok() || path_utf8.empty()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "支持库路径无效");
                    break;
                }
                const std::wstring wpath = utf8_to_wide(path_utf8);
                HMODULE mod = ::LoadLibraryExW(wpath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
                if (!mod) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(),
                               "LoadLibraryExW 载入失败 (" + std::to_string(::GetLastError()) + ")");
                    break;
                }
                const abi::lib_info* info = nullptr;
                DWORD exc_code = 0;
                if (!seh_query_lib_info(mod, nullptr, info, exc_code) || !info) {
                    ::FreeLibrary(mod);
                    if (exc_code != 0) {
                        char hex[32]{};
                        std::snprintf(hex, sizeof(hex), "0x%08lX", static_cast<unsigned long>(exc_code));
                        send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(),
                                   std::string("GetNewInf 发生异常 (") + hex + ")");
                    } else {
                        send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(), "无效的 LIB_INFO");
                    }
                    break;
                }
                std::string stem = file_stem;
                if (stem.empty()) {
                    stem = file_name_from_utf8(path_utf8);
                    const size_t dot = stem.rfind('.');
                    if (dot != std::string::npos && dot > 0) stem.resize(dot);
                }
                std::string meta_json;
                std::string export_err;
                try {
                    meta_json = export_probed_lib_to_meta_json(*info, stem, pretty);
                } catch (const std::exception& ex) {
                    export_err = ex.what();
                } catch (...) {
                    export_err = "导出 lib.meta.json 时发生未知异常";
                }
                ::FreeLibrary(mod);
                if (!export_err.empty() || meta_json.empty()) {
                    send_error(pipe, hdr.op, hdr.seq, -4, elapsed_us(),
                               export_err.empty() ? "导出元数据为空" : export_err);
                    break;
                }
                rep.u32(kHostBitness);
                rep.str(meta_json);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::LoadLibrarySlot: {
                const uint16_t slot = static_cast<uint16_t>(rd.u32());
                const std::string file_name = rd.str();
                const std::string path_utf8 = rd.str();
                if (!rd.ok() || slot == 0u || path_utf8.empty()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "支持库槽位或路径无效");
                    break;
                }
                if (auto it = g_extra_libs.find(slot); it != g_extra_libs.end()) {
                    if (it->second.info && it->second.path_utf8 == path_utf8) {
                        write_lib_summary(rep, it->second.info, file_name, path_utf8,
                                          static_cast<uint32_t>(slot) + 1u, window_root_type() >> 16 == slot + 1u);
                        send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                        break;
                    }
                    if (is_win32_provider(it->second.info)) state.forms.clear();
                    destroy_host_main_proxy_window();
                    ensure_host_main_proxy_window(state.hinst);
                    if (it->second.module) ::FreeLibrary(it->second.module);
                    g_extra_libs.erase(it);
                }
                const std::wstring wpath = utf8_to_wide(path_utf8);
                prepare_library_cwd_for_load(wpath, slot);
                HMODULE mod = ::LoadLibraryExW(wpath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
                if (!mod) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(),
                               "LoadLibraryExW 载入失败 (" + std::to_string(::GetLastError()) + ")");
                    break;
                }
                const abi::lib_info* info = nullptr;
                DWORD exc_code = 0;
                if (!seh_query_lib_info(mod, &host_notify_sys, info, exc_code) || !info) {
                    ::FreeLibrary(mod);
                    if (exc_code != 0) {
                        char hex[32]{};
                        std::snprintf(hex, sizeof(hex), "0x%08lX", static_cast<unsigned long>(exc_code));
                        send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(),
                                   std::string("支持库初始化异常 (") + hex + ")");
                    } else {
                        send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(), "无效的 LIB_INFO");
                    }
                    break;
                }
                if (is_win32_provider(info) && window_root_type() != 0u) {
                    ::FreeLibrary(mod);
                    send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(), "已有窗口提供者，不能重复加载 Win32 基础支持库");
                    break;
                }
                CoreSlot cs{};
                cs.module = mod;
                cs.info = info;
                cs.language = static_cast<abi::lang>(info->m_nLanguage);
                cs.file_name = file_name;
                cs.path_utf8 = path_utf8;
                g_extra_libs[slot] = std::move(cs);
                write_lib_summary(rep, info, file_name, path_utf8,
                                  static_cast<uint32_t>(slot) + 1u, window_root_type() >> 16 == slot + 1u);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::UnloadLibrarySlot: {
                const uint16_t slot = static_cast<uint16_t>(rd.u32());
                if (!rd.ok() || slot == 0u) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "不可卸载核心支持库槽位 0");
                    break;
                }
                const uint32_t dt_hi = static_cast<uint32_t>(slot) + 1u;
                for (auto& kv : state.forms) {
                    if (!kv.second) continue;
                    auto& units = kv.second->units;
                    for (size_t i = units.size(); i-- > 1; ) {
                        if ((units[i].data_type >> 16) == dt_hi) {
                            if (units[i].hwnd && ::IsWindow(units[i].hwnd)) {
                                ::DestroyWindow(units[i].hwnd);
                            }
                            units.erase(units.begin() + static_cast<ptrdiff_t>(i));
                        }
                    }
                }
                if (auto it = g_extra_libs.find(slot); it != g_extra_libs.end()) {
                    if (is_win32_provider(it->second.info)) state.forms.clear();
                    // 销毁并重建主窗口代理，使待卸载支持库挂在代理窗体上的 WndProc 子类在 FreeLibrary 前安全解绑
                    destroy_host_main_proxy_window();
                    ensure_host_main_proxy_window(state.hinst);
                    if (it->second.module) ::FreeLibrary(it->second.module);
                    g_extra_libs.erase(it);
                }
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), nullptr, 0);
                break;
            }
            case RpcOp::CreateDemoForm: {
                const uint32_t form_id = rd.u32();
                const int32_t w = std::max<int32_t>(120, rd.i32());
                const int32_t h = std::max<int32_t>(100, rd.i32());
                const std::string title = rd.str();
                const bool show_grid = rd.b();
                const int32_t grid_w = rd.i32();
                const int32_t grid_h = rd.i32();
                if (!rd.ok() || !g_core.info) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "核心库未载入或参数无效");
                    break;
                }
                const uint32_t root_type = window_root_type();
                if (!root_type) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), "未加载 Win32 基础支持库，无法创建设计窗口");
                    break;
                }
                const abi::lib_data_type_info* fdt = core_type_for(root_type);
                auto create_fn = abi::GetInterface<abi::pfn_create_unit_t>(fdt, abi::InterfaceId::CreateUnit);
                if (!create_fn) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), "窗口提供者缺少 ITF_CREATE_UNIT");
                    break;
                }
                auto form = std::make_unique<LiveForm>();
                form->form_id = form_id ? form_id : 0x52010001u;
                form->width = w;
                form->height = h;
                form->show_grid = show_grid;
                form->grid_w = grid_w > 0 ? grid_w : 8;
                form->grid_h = grid_h > 0 ? grid_h : 8;
                const POINT host_pos = compute_offscreen_host_pos(w, h);
                form->host_hwnd = ::CreateWindowExW(
                    WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                    L"EasyCoreFneOffscreenHost", L"",
                    WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                    host_pos.x, host_pos.y, w, h, nullptr, nullptr, state.hinst, nullptr);
                if (!form->host_hwnd) {
                    send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(), "创建离屏宿主窗体失败");
                    break;
                }
                ::SetWindowLongPtrW(form->host_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(form.get()));
                ::ShowWindow(form->host_hwnd, SW_SHOWNOACTIVATE);

                const uint32_t form_uid = 0x06010000u;
                const abi::hunit_t hu = create_fn(nullptr, 0, 0, form->host_hwnd, 1, nullptr,
                                                  0, 0, w, h, form->form_id, form_uid, form->host_hwnd, TRUE);
                HWND fhwnd = hwnd_of_hunit(hu);
                if (!hu || !fhwnd || !::IsWindow(fhwnd)) {
                    destroy_hunit(hu);
                    send_error(pipe, hdr.op, hdr.seq, -4, elapsed_us(), "创建真实设计窗口失败");
                    break;
                }
                ::MoveWindow(fhwnd, 0, 0, w, h, TRUE);
                if (!title.empty()) {
                    form->title = title;
                    ::SetWindowTextW(fhwnd, utf8_to_wide(title).c_str());
                }
                ::ShowWindow(fhwnd, SW_SHOWNA);
                ::SendMessageW(fhwnd, WM_NCACTIVATE, TRUE, 0);

                LiveUnit root{};
                root.id = form_uid;
                root.parent_id = 0;
                root.data_type = root_type;
                root.name = "_启动窗口";
                root.type_name = "窗口";
                root.hunit = hu;
                root.hwnd = fhwnd;
                root.width = w;
                root.height = h;
                form->units.push_back(std::move(root));
                install_or_refresh_design_menu_bar(*form);

                std::string ignored;
                if (const uint32_t dt_btn = find_window_type_by_name("按钮"))
                    add_unit_to_form(*form, dt_btn, 18, 16, 92, 30, ignored);
                if (const uint32_t dt_edit = find_window_type_by_name("编辑框"))
                    add_unit_to_form(*form, dt_edit, 126, 16, 188, 28, ignored);
                if (const uint32_t dt_tab = find_window_type_by_name("选择夹"))
                    add_unit_to_form(*form, dt_tab, 18, 60, 296, 126, ignored);

                sync_form_zorder(*form);
                pump_messages_brief();
                write_live_units(rep, *form);
                state.forms[form->form_id] = std::move(form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::SetFormMenus: {
                const uint32_t form_id = rd.u32();
                const uint32_t mcnt = rd.u32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || mcnt > 256u) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "设计窗体或菜单参数无效");
                    break;
                }
                std::vector<std::wstring> titles;
                titles.reserve(mcnt);
                for (uint32_t i = 0; i < mcnt && rd.ok(); ++i) {
                    const std::string t = rd.str();
                    if (!t.empty()) titles.push_back(utf8_to_wide(t));
                }
                if (!rd.ok()) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), "菜单列表解码失败");
                    break;
                }
                form->design_menu_titles = std::move(titles);
                install_or_refresh_design_menu_bar(*form);
                reposition_docked_children(*form);
                pump_messages_brief();
                sync_child_rects_from_hwnds(*form);
                write_live_units(rep, *form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::LoadForm: {
                const uint32_t form_id = rd.u32();
                const std::string form_name = rd.str();
                const bool show_grid = rd.b();
                const int32_t grid_w = rd.i32();
                const int32_t grid_h = rd.i32();
                const uint32_t unit_count = rd.u32();
                struct InUnit {
                    uint32_t id, parent, data_type;
                    std::string name;
                    int32_t left, top, width, height;
                    std::vector<uint8_t> props;
                    std::string tag;
                    bool visible = true;
                    bool disabled = false;
                    std::vector<uint8_t> cursor_data;
                    std::vector<uint32_t> child_ids;
                };
                std::vector<InUnit> in_units;
                in_units.reserve(unit_count);
                for (uint32_t i = 0; i < unit_count && rd.ok(); ++i) {
                    InUnit u;
                    u.id = rd.u32();
                    u.parent = rd.u32();
                    u.data_type = rd.u32();
                    u.name = rd.str();
                    u.left = rd.i32();
                    u.top = rd.i32();
                    u.width = rd.i32();
                    u.height = rd.i32();
                    u.props = rd.blob();
                    u.tag = rd.str();
                    u.visible = rd.b();
                    u.disabled = rd.b();
                    u.cursor_data = rd.blob();
                    if (u.cursor_data.empty()) u.cursor_data.assign(4u, 0u);
                    in_units.push_back(std::move(u));
                }
                std::vector<std::wstring> menu_titles;
                if (rd.ok() && rd.remaining() >= 4) {
                    const uint32_t mcnt = rd.u32();
                    if (mcnt <= 256u) {
                        menu_titles.reserve(mcnt);
                        for (uint32_t mi = 0; mi < mcnt && rd.ok(); ++mi) {
                            const std::string mt = rd.str();
                            if (!mt.empty()) menu_titles.push_back(utf8_to_wide(mt));
                        }
                    }
                }
                if (rd.ok() && rd.remaining() >= 4) {
                    const uint32_t cid_units = rd.u32();
                    if (cid_units == in_units.size()) {
                        for (uint32_t i = 0; i < cid_units && rd.ok(); ++i) {
                            const uint32_t ccnt = rd.u32();
                            if (ccnt > 65536u) break;
                            in_units[i].child_ids.reserve(ccnt);
                            for (uint32_t k = 0; k < ccnt && rd.ok(); ++k) {
                                in_units[i].child_ids.push_back(rd.u32());
                            }
                        }
                    }
                }
                if (!rd.ok() || !g_core.info) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "核心库未载入或表单数据无效");
                    break;
                }
                const uint32_t root_type = window_root_type();
                if (!root_type) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), "未加载 Win32 基础支持库，无法创建设计窗口");
                    break;
                }
                const abi::lib_data_type_info* fdt = core_type_for(root_type);
                auto create_form_fn = abi::GetInterface<abi::pfn_create_unit_t>(fdt, abi::InterfaceId::CreateUnit);
                if (!create_form_fn) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), "窗口提供者缺少 ITF_CREATE_UNIT");
                    break;
                }
                InUnit fallback_root{0x06010000u, 0u, root_type,
                                     form_name.empty() ? "_启动窗口" : form_name, 0, 0, 380, 250, {},
                                     "", true, false, {0, 0, 0, 0}};
                const InUnit& root = in_units.empty() ? fallback_root : in_units.front();
                if (root.data_type && root.data_type != root_type) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), "窗口根类型与当前加载的窗口库不匹配");
                    break;
                }
                const int32_t rw = std::max<int32_t>(120, root.width > 0 ? root.width : 380);
                const int32_t rh = std::max<int32_t>(100, root.height > 0 ? root.height : 250);
                const uint32_t root_id = root.id ? root.id : 0x06010000u;

                auto form = std::make_unique<LiveForm>();
                form->form_id = form_id ? form_id : 0x52010001u;
                form->width = rw;
                form->height = rh;
                form->show_grid = show_grid;
                form->grid_w = grid_w > 0 ? grid_w : 8;
                form->grid_h = grid_h > 0 ? grid_h : 8;
                form->has_loaded_props = !root.props.empty();
                const POINT host_pos = compute_offscreen_host_pos(rw, rh);
                form->host_hwnd = ::CreateWindowExW(
                    WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                    L"EasyCoreFneOffscreenHost", L"",
                    WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                    host_pos.x, host_pos.y, rw, rh, nullptr, nullptr, state.hinst, nullptr);
                if (!form->host_hwnd) {
                    send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(), "创建离屏宿主窗体失败");
                    break;
                }
                ::SetWindowLongPtrW(form->host_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(form.get()));
                // Keep host_hwnd hidden while creating & Z-ordering all children so Win32 does not
                // synchronously paint 79+ controls one-by-one before the form layout is complete.

                const abi::hunit_t fhu = create_form_fn(
                    root.props.empty() ? nullptr : const_cast<abi::byte_t*>(root.props.data()),
                    static_cast<int32_t>(root.props.size()),
                    0, form->host_hwnd, 1, nullptr,
                    0, 0, rw, rh, form->form_id, root_id, form->host_hwnd, TRUE);
                HWND fhwnd = hwnd_of_hunit(fhu);
                if (!fhu || !fhwnd || !::IsWindow(fhwnd)) {
                    destroy_hunit(fhu);
                    send_error(pipe, hdr.op, hdr.seq, -4, elapsed_us(), "核心库载入工程设计窗口失败");
                    break;
                }
                ::MoveWindow(fhwnd, 0, 0, rw, rh, FALSE);
                if (root.props.empty()) {
                    const std::string ft = root.name.empty() ? form_name : root.name;
                    if (!ft.empty()) {
                        form->title = ft;
                        ::SetWindowTextW(fhwnd, utf8_to_wide(ft).c_str());
                    }
                }
                ::ShowWindow(fhwnd, SW_SHOWNA);

                std::unordered_map<uint32_t, HWND> id_to_hwnd;
                id_to_hwnd[root_id] = fhwnd;
                uint32_t max_low24 = std::max<uint32_t>(0x010001u, edk::ids::Low24(root_id));

                LiveUnit form_u{};
                form_u.id = root_id;
                form_u.parent_id = 0;
                form_u.data_type = root.data_type ? root.data_type : root_type;
                form_u.name = root.name.empty() ? (form_name.empty() ? "_启动窗口" : form_name) : root.name;
                form_u.type_name = "窗口";
                form_u.hunit = fhu;
                form_u.hwnd = fhwnd;
                form_u.left = root.left;
                form_u.top = root.top;
                form_u.width = rw;
                form_u.height = rh;
                form_u.tag = root.tag;
                form_u.visible = root.visible;
                form_u.disabled = root.disabled;
                form_u.cursor_data = root.cursor_data.empty() ? std::vector<uint8_t>(4u, 0u) : root.cursor_data;
                form->units.resize(in_units.empty() ? 1u : in_units.size());
                form->units[0] = std::move(form_u);
                form->design_menu_titles = std::move(menu_titles);
                install_or_refresh_design_menu_bar(*form, false);

                RECT before{}, after{};
                ::GetClientRect(fhwnd, &before);
                // 解析各选择夹 childIds 中的 0 分页分隔符，还原每个子组件所属子夹页索引
                std::unordered_map<uint32_t, int32_t> child_tab_page;
                std::unordered_map<uint32_t, int32_t> tab_sep_pages;
                for (const auto& src : in_units) {
                    if (src.child_ids.empty()) continue;
                    const bool has_zero = std::find(src.child_ids.begin(), src.child_ids.end(), 0u) != src.child_ids.end();
                    if (!has_zero && !is_tab_unit_type(src.data_type)) continue;
                    int32_t page = 0;
                    for (uint32_t cid : src.child_ids) {
                        if (cid == 0u) {
                            ++page;
                        } else {
                            child_tab_page[cid] = page;
                        }
                    }
                    tab_sep_pages[src.id] = page + 1;
                }
                // 按父容器优先且由底层到顶层（逆序，对齐原版 e.exe：units[N-1] 最底层先创建、
                // units[1] 最顶层后创建）的拓扑序创建子组件，保证如 Exui 窗口Ex 等底盘组件先于同级子控件
                // 初始化窗体宿主，同时保持 form->units 与 .e 原始索引一一对应；创建完成后统一同步 Win32 Z 序。
                std::vector<bool> created(in_units.size(), false);
                if (!created.empty()) created[0] = true;
                for (size_t pass = 0; pass < in_units.size(); ++pass) {
                    bool progressed = false;
                    const bool force_remaining = (pass + 1 == in_units.size());
                    for (size_t i = in_units.size(); i-- > 1;) {
                        if (created[i]) continue;
                        const auto& src = in_units[i];
                        const bool needs_parent = (src.parent != 0 && src.parent != root_id);
                        if (needs_parent && !force_remaining && id_to_hwnd.find(src.parent) == id_to_hwnd.end()) {
                            continue;
                        }
                        created[i] = true;
                        progressed = true;
                        max_low24 = std::max(max_low24, edk::ids::Low24(src.id));
                        const abi::lib_data_type_info* dt = core_type_for(src.data_type);
                        auto cfn = abi::GetInterface<abi::pfn_create_unit_t>(dt, abi::InterfaceId::CreateUnit);
                        HWND parent_hwnd = fhwnd;
                        if (auto it = id_to_hwnd.find(src.parent); it != id_to_hwnd.end() && ::IsWindow(it->second)) {
                            parent_hwnd = it->second;
                        }
                        // Replay the stored geometry verbatim.  A design can
                        // legitimately use 1-3px controls (222's sudoku board
                        // uses 3px-wide DrawPanels as grid separators).  The
                        // old 8px minimum here was written back by
                        // ExportSnapshot and made IDE builds visibly bolder
                        // than the same source compiled from the CLI.
                        const int32_t uw = src.width > 0 ? src.width : 80;
                        const int32_t uh = src.height > 0 ? src.height : 28;
                        abi::hunit_t chu = 0;
                        if (dt && cfn) {
                            chu = cfn(
                                src.props.empty() ? nullptr : const_cast<abi::byte_t*>(src.props.data()),
                                static_cast<int32_t>(src.props.size()),
                                WS_CLIPSIBLINGS, parent_hwnd, static_cast<UINT>(src.id & 0xFFFFu), nullptr,
                                src.left, src.top, uw, uh, form->form_id, src.id, form->host_hwnd, TRUE);
                        }
                        if (!dt || !cfn || !chu) {
                            // 对齐原版易语言：缺失支持库或创建失败时不静默丢弃组件，创建红色占位框并完整保留原始属性字节
                            HWND ph_hwnd = ::CreateWindowExW(
                                0, kMissingUnitPlaceholderClass, L"因所在支持库载入出错而无法创建",
                                WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                                src.left, src.top, uw, uh, parent_hwnd,
                                reinterpret_cast<HMENU>(static_cast<UINT_PTR>(src.id & 0xFFFFu)),
                                state.hinst, nullptr);
                            if (ph_hwnd && ::IsWindow(ph_hwnd)) {
                                ::ShowWindow(ph_hwnd, SW_SHOWNA);
                                id_to_hwnd[src.id] = ph_hwnd;
                            }
                            LiveUnit lu{};
                            lu.id = src.id;
                            lu.parent_id = src.parent ? src.parent : root_id;
                            lu.data_type = src.data_type;
                            lu.type_name = dt ? decode_lib_str(dt->m_szName, lang_for_data_type(src.data_type))
                                              : std::string("缺失支持库组件");
                            lu.name = src.name.empty() ? ("缺失组件" + std::to_string(i)) : src.name;
                            lu.hunit = 0;
                            lu.hwnd = ph_hwnd;
                            lu.left = src.left;
                            lu.top = src.top;
                            lu.width = uw;
                            lu.height = uh;
                            lu.tag = src.tag;
                            lu.visible = src.visible;
                            lu.disabled = src.disabled;
                            lu.cursor_data = src.cursor_data.empty() ? std::vector<uint8_t>(4u, 0u) : src.cursor_data;
                            lu.is_placeholder = true;
                            lu.raw_props = src.props;
                            if (auto pit = child_tab_page.find(src.id); pit != child_tab_page.end()) {
                                lu.tab_page = pit->second;
                            }
                            if (auto sit = tab_sep_pages.find(src.id); sit != tab_sep_pages.end()) {
                                lu.tab_page_count = sit->second;
                            }
                            form->units[i] = std::move(lu);
                            continue;
                        }
                        HWND chwnd = hwnd_of_hunit(chu, src.data_type);
                        if (chwnd && ::IsWindow(chwnd)) {
                            ensure_container_clip_children(chwnd, dt, src.data_type);
                            install_nonvisual_icon_if_needed(chwnd, src.data_type, dt);
                            ::MoveWindow(chwnd, src.left, src.top, uw, uh, FALSE);
                            ::ShowWindow(chwnd, SW_SHOWNA);
                            id_to_hwnd[src.id] = chwnd;
                        }
                        LiveUnit lu{};
                        lu.id = src.id;
                        lu.parent_id = src.parent ? src.parent : root_id;
                        lu.data_type = src.data_type;
                        lu.type_name = decode_lib_str(dt->m_szName, lang_for_data_type(src.data_type));
                        lu.name = src.name.empty() ? (lu.type_name + std::to_string(i)) : src.name;
                        lu.hunit = chu;
                        lu.hwnd = chwnd;
                        lu.left = src.left;
                        lu.top = src.top;
                        lu.width = uw;
                        lu.height = uh;
                        lu.tag = src.tag;
                        lu.visible = src.visible;
                        lu.disabled = src.disabled;
                        lu.cursor_data = src.cursor_data.empty() ? std::vector<uint8_t>(4u, 0u) : src.cursor_data;
                        if (auto pit = child_tab_page.find(src.id); pit != child_tab_page.end()) {
                            lu.tab_page = pit->second;
                        }
                        if (is_tab_unit_type(src.data_type)) {
                            int32_t sep_cnt = 1;
                            if (auto sit = tab_sep_pages.find(src.id); sit != tab_sep_pages.end()) {
                                sep_cnt = sit->second;
                            }
                            lu.tab_page_count = std::max<int32_t>(1, std::max(query_tab_count(lu), sep_cnt));
                        }
                        form->units[i] = std::move(lu);
                    }
                    if (!progressed && !force_remaining) {
                        bool any_left = false;
                        for (size_t i = 1; i < in_units.size(); ++i) if (!created[i]) { any_left = true; break; }
                        if (!any_left) break;
                        pass = in_units.size() - 2; // 下一轮 force_remaining 收尾孤儿组件
                    }
                }
                sync_form_zorder(*form);
                sync_tab_children_visibility(*form);
                form->next_unit_id = edk::ids::kKindFormUnit | ((max_low24 + 1u) & edk::ids::kLow24Mask);
                reposition_docked_children(*form);
                ::ShowWindow(form->host_hwnd, SW_SHOWNOACTIVATE);
                ::SendMessageW(fhwnd, WM_NCACTIVATE, TRUE, 0);
                pump_messages_brief();
                form->client_changed = ::GetClientRect(fhwnd, &after) && !::EqualRect(&before, &after);
                sync_child_rects_from_hwnds(*form);
                write_live_units(rep, *form);
                state.forms[form->form_id] = std::move(form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::SyncForm: {
                const uint32_t form_id = rd.u32();
                const int32_t w = std::max<int32_t>(120, rd.i32());
                const int32_t h = std::max<int32_t>(100, rd.i32());
                const std::string title = rd.str();
                const bool show_grid = rd.b();
                const int32_t grid_w = rd.i32();
                const int32_t grid_h = rd.i32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || form->units.empty()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "设计窗体不存在");
                    break;
                }
                const int32_t eff_gw = grid_w > 0 ? grid_w : 8;
                const int32_t eff_gh = grid_h > 0 ? grid_h : 8;
                const bool size_changed = (form->width != w || form->height != h);
                const bool grid_changed = (form->show_grid != show_grid || form->grid_w != eff_gw || form->grid_h != eff_gh);
                const bool title_changed = (!title.empty() && !form->has_loaded_props && form->title != title);
                form->width = w;
                form->height = h;
                form->show_grid = show_grid;
                form->grid_w = eff_gw;
                form->grid_h = eff_gh;
                if (size_changed || grid_changed || title_changed) {
                    if (size_changed) {
                        const POINT host_pos = compute_offscreen_host_pos(w, h);
                        ::MoveWindow(form->host_hwnd, host_pos.x, host_pos.y, w, h, TRUE);
                    }
                    HWND fhwnd = form->units.front().hwnd;
                    if (fhwnd && ::IsWindow(fhwnd)) {
                        if (size_changed) {
                            ::MoveWindow(fhwnd, 0, 0, w, h, TRUE);
                        }
                        if (title_changed) {
                            form->title = title;
                            ::SetWindowTextW(fhwnd, utf8_to_wide(title).c_str());
                        }
                        ::InvalidateRect(fhwnd, nullptr, TRUE);
                    }
                    form->units.front().width = w;
                    form->units.front().height = h;
                    if (size_changed) {
                        reposition_docked_children(*form);
                        pump_messages_brief();
                        sync_child_rects_from_hwnds(*form);
                    }
                }
                write_live_units(rep, *form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::DestroyForm: {
                const uint32_t form_id = rd.u32();
                if (!form_id || form_id == state.watch.form_id) state.watch = {};
                if (form_id == 0) state.forms.clear();
                else state.forms.erase(form_id);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), nullptr, 0);
                break;
            }
            case RpcOp::AddUnit: {
                const uint32_t form_id = rd.u32();
                const uint32_t data_type = rd.u32();
                const int32_t x = rd.i32();
                const int32_t y = rd.i32();
                const int32_t w = rd.i32();
                const int32_t h = rd.i32();
                const uint32_t parent_id = (rd.remaining() >= 4) ? rd.u32() : 0u;
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "设计窗体不存在");
                    break;
                }
                std::string err;
                if (!add_unit_to_form(*form, data_type, x, y, w, h, err, {}, nullptr, parent_id)) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), err);
                    break;
                }
                write_live_units(rep, *form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::AddUnitWithData: {
                const uint32_t form_id = rd.u32();
                const uint32_t data_type = rd.u32();
                const std::string pref_name = rd.str();
                const int32_t x = rd.i32();
                const int32_t y = rd.i32();
                const int32_t w = rd.i32();
                const int32_t h = rd.i32();
                const std::vector<uint8_t> prop_blob = rd.blob();
                const uint32_t parent_id = (rd.remaining() >= 4) ? rd.u32() : 0u;
                UnitBasePropsInput base_props{};
                const UnitBasePropsInput* base_ptr = nullptr;
                if (rd.ok() && rd.remaining() > 0) {
                    const bool has_base = rd.b();
                    if (has_base && rd.ok()) {
                        base_props.tag = rd.str();
                        base_props.visible = rd.b();
                        base_props.disabled = rd.b();
                        base_props.cursor_data = rd.blob();
                        if (rd.ok() && rd.remaining() >= 4) {
                            base_props.tab_page = rd.i32();
                        }
                        base_ptr = &base_props;
                    }
                }
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "设计窗体不存在");
                    break;
                }
                std::string err;
                if (!add_unit_to_form(*form, data_type, x, y, w, h, err, pref_name, &prop_blob, parent_id, base_ptr)) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), err);
                    break;
                }
                write_live_units(rep, *form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::RemoveUnit: {
                const uint32_t form_id = rd.u32();
                const uint32_t unit_index = rd.u32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || unit_index == 0u || unit_index >= form->units.size()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "不可删除主窗口或控件索引越界");
                    break;
                }
                // 级联收集被删容器的全部后代组件（先销毁子组件再销毁容器，避免悬空 HWND 留在 form->units）
                std::vector<uint32_t> doomed_ids;
                doomed_ids.push_back(form->units[unit_index].id);
                for (size_t di = 0; di < doomed_ids.size(); ++di) {
                    const uint32_t pid = doomed_ids[di];
                    for (size_t k = 1; k < form->units.size(); ++k) {
                        if (form->units[k].parent_id == pid &&
                            std::find(doomed_ids.begin(), doomed_ids.end(), form->units[k].id) == doomed_ids.end()) {
                            doomed_ids.push_back(form->units[k].id);
                        }
                    }
                }
                for (auto it = doomed_ids.rbegin(); it != doomed_ids.rend(); ++it) {
                    for (size_t k = 1; k < form->units.size(); ++k) {
                        if (form->units[k].id == *it) {
                            if (form->units[k].hunit) {
                                destroy_hunit(form->units[k].hunit, form->units[k].data_type);
                            } else if (form->units[k].hwnd && ::IsWindow(form->units[k].hwnd)) {
                                ::DestroyWindow(form->units[k].hwnd);
                            }
                            form->units[k].hunit = 0;
                            form->units[k].hwnd = nullptr;
                            break;
                        }
                    }
                }
                form->units.erase(
                    std::remove_if(form->units.begin() + 1, form->units.end(), [&](const LiveUnit& lu) {
                        return std::find(doomed_ids.begin(), doomed_ids.end(), lu.id) != doomed_ids.end();
                    }),
                    form->units.end());
                if (!form->units.empty() && form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
                    ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
                }
                pump_messages_brief();
                write_live_units(rep, *form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::RemoveUnitsBatch: {
                const uint32_t form_id = rd.u32();
                const uint32_t id_count = rd.u32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || form->units.size() <= 1u || id_count == 0u || id_count > 4096u) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "批量删除参数无效");
                    break;
                }
                std::vector<uint32_t> doomed_ids;
                doomed_ids.reserve(id_count);
                for (uint32_t i = 0; i < id_count && rd.ok(); ++i) {
                    const uint32_t uid = rd.u32();
                    if (uid == 0u || uid == form->units.front().id) continue;
                    bool exists = false;
                    for (size_t k = 1; k < form->units.size(); ++k) {
                        if (form->units[k].id == uid) { exists = true; break; }
                    }
                    if (exists && std::find(doomed_ids.begin(), doomed_ids.end(), uid) == doomed_ids.end()) {
                        doomed_ids.push_back(uid);
                    }
                }
                if (!rd.ok()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "批量删除载荷解析失败");
                    break;
                }
                // 级联收集所有被删容器的后代组件（先毁子组件再毁容器）
                for (size_t di = 0; di < doomed_ids.size(); ++di) {
                    const uint32_t pid = doomed_ids[di];
                    for (size_t k = 1; k < form->units.size(); ++k) {
                        if (form->units[k].parent_id == pid &&
                            std::find(doomed_ids.begin(), doomed_ids.end(), form->units[k].id) == doomed_ids.end()) {
                            doomed_ids.push_back(form->units[k].id);
                        }
                    }
                }
                uint32_t removed = 0u;
                for (auto it = doomed_ids.rbegin(); it != doomed_ids.rend(); ++it) {
                    for (size_t k = 1; k < form->units.size(); ++k) {
                        if (form->units[k].id == *it) {
                            if (form->units[k].hunit) {
                                destroy_hunit(form->units[k].hunit, form->units[k].data_type);
                            } else if (form->units[k].hwnd && ::IsWindow(form->units[k].hwnd)) {
                                ::DestroyWindow(form->units[k].hwnd);
                            }
                            form->units[k].hunit = 0;
                            form->units[k].hwnd = nullptr;
                            ++removed;
                            break;
                        }
                    }
                }
                if (removed > 0u) {
                    form->units.erase(
                        std::remove_if(form->units.begin() + 1, form->units.end(), [&](const LiveUnit& lu) {
                            return std::find(doomed_ids.begin(), doomed_ids.end(), lu.id) != doomed_ids.end();
                        }),
                        form->units.end());
                    if (!form->units.empty() && form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
                        ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
                    }
                    pump_messages_brief();
                }
                rep.u32(removed);
                write_live_units(rep, *form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::MoveUnit: {
                const uint32_t form_id = rd.u32();
                const uint32_t unit_index = rd.u32();
                const int32_t x = rd.i32();
                const int32_t y = rd.i32();
                const int32_t w = std::max<int32_t>(1, rd.i32());
                const int32_t h = std::max<int32_t>(1, rd.i32());
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || unit_index >= form->units.size()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "控件索引越界");
                    break;
                }
                auto& u = form->units[unit_index];
                u.left = x; u.top = y; u.width = w; u.height = h;
                if (u.hwnd && ::IsWindow(u.hwnd)) {
                    ::MoveWindow(u.hwnd, x, y, w, h, TRUE);
                    if (is_win32_auto_dock_control(u.hwnd)) {
                        ::SendMessageW(u.hwnd, WM_SIZE, 0, 0);
                    }
                }
                pump_messages_brief();
                sync_child_rects_from_hwnds(*form);
                write_live_units(rep, *form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::MoveUnitsBatch: {
                const uint32_t form_id = rd.u32();
                const uint32_t move_count = rd.u32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || move_count == 0u || move_count > 4096u) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "批量移动参数无效");
                    break;
                }
                bool any_moved = false;
                for (uint32_t i = 0; i < move_count && rd.ok(); ++i) {
                    const uint32_t unit_index = rd.u32();
                    const int32_t x = rd.i32();
                    const int32_t y = rd.i32();
                    const int32_t w = std::max<int32_t>(1, rd.i32());
                    const int32_t h = std::max<int32_t>(1, rd.i32());
                    if (unit_index >= form->units.size()) continue;
                    auto& u = form->units[unit_index];
                    u.left = x; u.top = y; u.width = w; u.height = h;
                    if (u.hwnd && ::IsWindow(u.hwnd)) {
                        ::MoveWindow(u.hwnd, x, y, w, h, TRUE);
                        if (is_win32_auto_dock_control(u.hwnd)) {
                            ::SendMessageW(u.hwnd, WM_SIZE, 0, 0);
                        }
                    }
                    any_moved = true;
                }
                if (!rd.ok()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "批量移动载荷解析失败");
                    break;
                }
                if (any_moved) {
                    pump_messages_brief();
                    sync_child_rects_from_hwnds(*form);
                }
                write_live_units(rep, *form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::SetUnitsZOrder: {
                const uint32_t form_id = rd.u32();
                const bool bring_to_front = rd.b();
                const uint32_t req_count = rd.u32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || req_count == 0u || req_count > 4096u) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "调整层次参数无效");
                    break;
                }
                std::vector<size_t> req_indices;
                req_indices.reserve(req_count);
                for (uint32_t i = 0; i < req_count && rd.ok(); ++i) {
                    const uint32_t uidx = rd.u32();
                    if (uidx > 0u && uidx < form->units.size() &&
                        std::find(req_indices.begin(), req_indices.end(), static_cast<size_t>(uidx)) == req_indices.end()) {
                        req_indices.push_back(static_cast<size_t>(uidx));
                    }
                }
                if (!rd.ok()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "调整层次载荷解析失败");
                    break;
                }
                const auto cur_ranks = compute_unit_zorder_ranks(*form);
                std::unordered_map<HWND, std::vector<size_t>> by_parent;
                for (size_t idx : req_indices) {
                    HWND chwnd = form->units[idx].hwnd;
                    if (!chwnd || !::IsWindow(chwnd)) continue;
                    HWND parent = ::GetParent(chwnd);
                    if (!parent || !::IsWindow(parent)) continue;
                    by_parent[parent].push_back(idx);
                }
                bool any_reordered = false;
                for (auto& [parent, group] : by_parent) {
                    // 保持多选组件之间的原有相对层叠顺序（按当前自顶向下的 Z 序排列）
                    std::stable_sort(group.begin(), group.end(), [&](size_t a, size_t b) {
                        const uint32_t ra = a < cur_ranks.size() ? cur_ranks[a] : static_cast<uint32_t>(a);
                        const uint32_t rb = b < cur_ranks.size() ? cur_ranks[b] : static_cast<uint32_t>(b);
                        return ra < rb;
                    });
                    if (bring_to_front) {
                        HWND insert_after = HWND_TOP;
                        for (size_t idx : group) {
                            HWND chwnd = form->units[idx].hwnd;
                            ::SetWindowPos(chwnd, insert_after, 0, 0, 0, 0,
                                           SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                            insert_after = chwnd;
                            any_reordered = true;
                        }
                    } else {
                        for (size_t idx : group) {
                            HWND chwnd = form->units[idx].hwnd;
                            ::SetWindowPos(chwnd, HWND_BOTTOM, 0, 0, 0, 0,
                                           SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                            any_reordered = true;
                        }
                    }
                    ::RedrawWindow(parent, nullptr, nullptr,
                                   RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                }
                if (any_reordered) {
                    pump_messages_brief();
                }
                write_live_units(rep, *form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::ExportSnapshot: {
                const uint32_t form_id = rd.u32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || form->units.empty()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "设计窗体不存在");
                    break;
                }
                sync_child_rects_from_hwnds(*form);
                rep.u32(static_cast<uint32_t>(form->units.size()));
                for (const auto& u : form->units) {
                    rep.u32(u.id);
                    rep.u32(u.data_type);
                    rep.u32(u.parent_id);
                    rep.str(u.name);
                    rep.i32(u.left);
                    rep.i32(u.top);
                    rep.i32(u.width);
                    rep.i32(u.height);
                    std::vector<uint8_t> blob;
                    if (u.is_placeholder || (!u.hunit && !u.raw_props.empty())) {
                        blob = u.raw_props;
                    } else {
                        const abi::lib_data_type_info* dt = core_type_for(u.data_type);
                        auto get_all_fn = seh_get_interface<abi::pfn_get_all_property_data_t>(
                            dt, abi::InterfaceId::GetAllPropertyData);
                        if (get_all_fn && u.hunit) {
                            HGLOBAL hg = seh_get_all_property_data(get_all_fn, u.hunit);
                            if (hg) {
                                const SIZE_T sz = ::GlobalSize(hg);
                                const void* locked = ::GlobalLock(hg);
                                if (locked && sz > 0) {
                                    blob.resize(sz);
                                    std::memcpy(blob.data(), locked, sz);
                                }
                                if (locked) ::GlobalUnlock(hg);
                                ::GlobalFree(hg);
                            } else if (!u.raw_props.empty()) {
                                blob = u.raw_props;
                            }
                        } else if (!u.raw_props.empty()) {
                            blob = u.raw_props;
                        }
                    }
                    rep.blob(blob.data(), blob.size());
                    rep.str(u.tag);
                    rep.b(u.visible);
                    rep.b(u.disabled);
                    rep.blob(u.cursor_data.data(), u.cursor_data.size());
                }
                const auto ranks = compute_unit_zorder_ranks(*form);
                for (uint32_t r : ranks) rep.u32(r);
                write_tab_child_ids_trailer(rep, *form, ranks);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::ReadProperties: {
                const uint32_t form_id = rd.u32();
                const uint32_t unit_index = rd.u32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || unit_index >= form->units.size()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "控件索引越界");
                    break;
                }
                write_unit_properties_wire(*form, unit_index, rep);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::ReadPropertiesBatch: {
                const uint32_t form_id = rd.u32();
                const uint32_t req_count = rd.u32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || form->units.empty()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "设计窗体不存在");
                    break;
                }
                std::vector<uint32_t> indices;
                if (req_count == 0u) {
                    indices.resize(form->units.size());
                    for (uint32_t i = 0; i < static_cast<uint32_t>(form->units.size()); ++i) {
                        indices[i] = i;
                    }
                } else {
                    if (req_count > 4096u) {
                        send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), "批量属性请求数量超限");
                        break;
                    }
                    indices.reserve(req_count);
                    bool valid = true;
                    for (uint32_t i = 0; i < req_count && rd.ok(); ++i) {
                        const uint32_t uidx = rd.u32();
                        if (uidx >= form->units.size()) {
                            valid = false;
                            break;
                        }
                        indices.push_back(uidx);
                    }
                    if (!rd.ok() || !valid) {
                        send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "控件索引越界");
                        break;
                    }
                }
                std::unordered_map<const abi::lib_data_type_info*, bool> probe_cache;
                rep.u32(static_cast<uint32_t>(indices.size()));
                for (uint32_t uidx : indices) {
                    write_unit_properties_wire(*form, uidx, rep, &probe_cache);
                }
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::ExportDslSnapshot: {
                const uint32_t form_id = rd.u32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || form->units.empty()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "设计窗体不存在");
                    break;
                }
                sync_child_rects_from_hwnds(*form);
                std::unordered_map<const abi::lib_data_type_info*, bool> probe_cache;
                rep.u32(static_cast<uint32_t>(form->units.size()));
                for (uint32_t ui = 0; ui < static_cast<uint32_t>(form->units.size()); ++ui) {
                    const auto& u = form->units[ui];
                    rep.u32(u.id);
                    rep.u32(u.data_type);
                    rep.u32(u.parent_id);
                    rep.str(u.name);
                    rep.i32(u.left);
                    rep.i32(u.top);
                    rep.i32(u.width);
                    rep.i32(u.height);
                    rep.str(u.tag);
                    rep.b(u.visible);
                    rep.b(u.disabled);
                    write_unit_dsl_props_wire(*form, ui, rep, probe_cache);
                }
                const auto ranks = compute_unit_zorder_ranks(*form);
                for (uint32_t r : ranks) rep.u32(r);
                write_tab_child_ids_trailer(rep, *form, ranks);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::SetProperty: {
                const uint32_t form_id = rd.u32();
                const uint32_t unit_index = rd.u32();
                const int32_t prop_index = rd.i32();
                const std::string value_utf8 = rd.str();
                const uint32_t color_argb = rd.u32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || unit_index >= form->units.size() || prop_index < -1) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "属性参数无效");
                    break;
                }
                auto& u = form->units[unit_index];
                if (prop_index < kHostPublicPropCount) {
                    bool ok_host = false;
                    if (prop_index == -1 && unit_index > 0) {
                        std::string trimmed = value_utf8;
                        while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t')) trimmed.erase(trimmed.begin());
                        while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t')) trimmed.pop_back();
                        bool dup = false;
                        for (size_t k = 0; k < form->units.size(); ++k) {
                            if (k != unit_index && form->units[k].name == trimmed) { dup = true; break; }
                        }
                        if (!trimmed.empty() && !dup) {
                            u.name = trimmed;
                            ok_host = true;
                        }
                    } else if ((prop_index == 0 || prop_index == 1) && unit_index > 0) {
                        int32_t v = 0;
                        if (parse_strict_int32(value_utf8, v)) {
                            if (prop_index == 0) u.left = v;
                            else u.top = v;
                            if (u.hwnd && ::IsWindow(u.hwnd)) {
                                ::MoveWindow(u.hwnd, u.left, u.top, std::max<int32_t>(1, u.width), std::max<int32_t>(1, u.height), TRUE);
                            }
                            ok_host = true;
                        }
                    } else if (prop_index == 2 || prop_index == 3) {
                        int32_t v = 0;
                        if (parse_strict_int32(value_utf8, v)) {
                            if (unit_index == 0) {
                                if (prop_index == 2) { u.width = std::max<int32_t>(120, v); form->width = u.width; }
                                else { u.height = std::max<int32_t>(100, v); form->height = u.height; }
                                if (form->host_hwnd && ::IsWindow(form->host_hwnd)) {
                                    const POINT host_pos = compute_offscreen_host_pos(form->width, form->height);
                                    ::MoveWindow(form->host_hwnd, host_pos.x, host_pos.y, form->width, form->height, TRUE);
                                }
                                if (u.hwnd && ::IsWindow(u.hwnd)) {
                                    ::MoveWindow(u.hwnd, 0, 0, form->width, form->height, TRUE);
                                }
                            } else {
                                if (prop_index == 2) u.width = std::max<int32_t>(1, v);
                                else u.height = std::max<int32_t>(1, v);
                                if (u.hwnd && ::IsWindow(u.hwnd)) {
                                    ::MoveWindow(u.hwnd, u.left, u.top, u.width, u.height, TRUE);
                                }
                            }
                            ok_host = true;
                        }
                    } else if (prop_index == 4) {
                        u.tag = value_utf8;
                        ok_host = true;
                    } else if (prop_index == 5) {
                        bool b = true;
                        if (parse_strict_bool(value_utf8, b)) {
                            u.visible = b;
                            ok_host = true;
                        }
                    } else if (prop_index == 6) {
                        bool b = false;
                        if (parse_strict_bool(value_utf8, b)) {
                            u.disabled = b;
                            ok_host = true;
                        }
                    } else if (prop_index == 7) {
                        int32_t cid = -1;
                        if (easycore_ide::fne_codec::find_cursor_id_by_name(value_utf8, cid) && cid >= 0) {
                            u.cursor_data = easycore_ide::fne_codec::cursor_bytes_from_id(static_cast<uint32_t>(cid));
                            ok_host = true;
                        } else if (parse_strict_int32(value_utf8, cid) && cid >= 0) {
                            u.cursor_data = easycore_ide::fne_codec::cursor_bytes_from_id(static_cast<uint32_t>(cid));
                            ok_host = true;
                        }
                    }
                    if (!ok_host) {
                        send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(), "宿主公共属性不可写或数值/名称无效");
                        break;
                    }
                    if (form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
                        ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
                    }
                    reposition_docked_children(*form);
                    pump_messages_brief();
                    sync_child_rects_from_hwnds(*form);
                    rep.b(false);
                    rep.str("");
                    write_live_units(rep, *form);
                    send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                    break;
                }
                const abi::lib_data_type_info* dt = core_type_for(u.data_type);
                if (!dt || !dt->m_pPropertyBegin || prop_index >= dt->m_nPropertyCount) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), "属性索引越界");
                    break;
                }
                const auto& p = dt->m_pPropertyBegin[prop_index];
                const bool allow_cannot_init = is_tab_cur_prop(dt, prop_index);
                if (abi::HasFlag(p.m_wState, abi::PropertyState::ReadOnly) ||
                    (abi::HasFlag(p.m_wState, abi::PropertyState::CannotInit) && !allow_cannot_init) ||
                    abi::HasFlag(p.m_wState, abi::PropertyState::Hidden) ||
                    !is_property_kind_editable(p.m_shtType)) {
                    send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(), "属性不可写");
                    break;
                }
                auto set_fn = u.hunit ? abi::GetInterface<abi::pfn_notify_property_changed_t>(
                                            dt, abi::InterfaceId::NotifyPropertyChanged) : nullptr;
                if (!set_fn) {
                    send_error(pipe, hdr.op, hdr.seq, -4, elapsed_us(), "缺少 ITF_NOTIFY_PROPERTY_CHANGED");
                    break;
                }
                const abi::lang unit_lang = lang_for_data_type(u.data_type);
                abi::unit_property_value val{};
                std::string encoded;
                std::vector<uint8_t> font_blob;
                bool valid = true;
                switch (p.m_shtType) {
                    case abi::PropertyKind::Bool: {
                        bool b = false;
                        valid = parse_strict_bool(value_utf8, b);
                        val.m_bool = b ? 1 : 0;
                        break;
                    }
                    case abi::PropertyKind::Int: {
                        int32_t n = 0;
                        valid = parse_strict_int32(value_utf8, n);
                        val.m_int = n;
                        break;
                    }
                    case abi::PropertyKind::Double: {
                        double d = 0.0;
                        valid = parse_strict_double(value_utf8, d);
                        val.m_double = d;
                        break;
                    }
                    case abi::PropertyKind::DateTime: {
                        double ole = 0.0;
                        valid = easycore_ide::fne_codec::parse_ole_date_utf8(value_utf8, ole);
                        val.m_dtDateTime = ole;
                        break;
                    }
                    case abi::PropertyKind::FileName: {
                        encoded = encode_lib_str(value_utf8, unit_lang);
                        val.m_szFileName = encoded.data();
                        break;
                    }
                    case abi::PropertyKind::Font: {
                        easycore_ide::fne_codec::UnitFontSpec fs{};
                        valid = easycore_ide::fne_codec::decode_unit_font_spec(value_utf8, fs);
                        if (valid) {
                            font_blob = encode_logfont_bytes(fs, unit_lang);
                            val.m_data.m_pData = font_blob.empty() ? nullptr : font_blob.data();
                            val.m_data.m_nDataSize = static_cast<int32_t>(font_blob.size());
                        }
                        break;
                    }
                    case abi::PropertyKind::PickInt: {
                        std::vector<std::string> ch; std::vector<int32_t> cv;
                        parse_pick_options(p.m_shtType, p.m_szzPickStr, unit_lang, ch, cv);
                        bool matched = false;
                        for (size_t k = 0; k < ch.size(); ++k) {
                            if (ch[k] == value_utf8) { val.m_int = static_cast<int32_t>(k); matched = true; break; }
                        }
                        if (!matched) {
                            int32_t n = 0;
                            valid = parse_strict_int32(value_utf8, n) && (ch.empty() || (n >= 0 && static_cast<size_t>(n) < ch.size()));
                            val.m_int = n;
                        }
                        break;
                    }
                    case abi::PropertyKind::PickSpecInt: {
                        std::vector<std::string> ch; std::vector<int32_t> cv;
                        parse_pick_options(p.m_shtType, p.m_szzPickStr, unit_lang, ch, cv);
                        bool matched = false;
                        for (size_t k = 0; k < ch.size() && k < cv.size(); ++k) {
                            if (ch[k] == value_utf8) { val.m_int = cv[k]; matched = true; break; }
                        }
                        if (!matched) {
                            int32_t n = 0;
                            valid = parse_strict_int32(value_utf8, n) &&
                                    (cv.empty() || std::find(cv.begin(), cv.end(), n) != cv.end());
                            val.m_int = n;
                        }
                        break;
                    }
                    case abi::PropertyKind::Color:
                    case abi::PropertyKind::ColorTrans:
                    case abi::PropertyKind::ColorBack: {
                        const bool allow_def = (p.m_shtType != abi::PropertyKind::Color);
                        if (color_argb == kPropColorDefault || value_utf8 == "默认底色" || value_utf8 == "透明色") {
                            valid = allow_def;
                            val.m_clr = kWin32ClrDefault;
                        } else if (color_argb != kPropColorUnset) {
                            val.m_clr = colorref_from_rgb(color_argb & 0x00FFFFFFu);
                        } else {
                            uint32_t rgb = 0;
                            valid = parse_hex_rgb(value_utf8, rgb);
                            val.m_clr = colorref_from_rgb(rgb);
                        }
                        break;
                    }
                    case abi::PropertyKind::Cursor: {
                        int32_t cid = -1;
                        if ((easycore_ide::fne_codec::find_cursor_id_by_name(value_utf8, cid) && cid >= 0) ||
                            (parse_strict_int32(value_utf8, cid) && cid >= 0)) {
                            font_blob = easycore_ide::fne_codec::cursor_bytes_from_id(static_cast<uint32_t>(cid));
                            val.m_data.m_pData = font_blob.data();
                            val.m_data.m_nDataSize = static_cast<int32_t>(font_blob.size());
                        } else {
                            valid = false;
                        }
                        break;
                    }
                    default:
                        encoded = encode_lib_str(value_utf8, unit_lang);
                        val.m_szText = encoded.data();
                        break;
                }
                if (!valid) {
                    send_error(pipe, hdr.op, hdr.seq, -5, elapsed_us(), "属性值格式不合法");
                    break;
                }
                char* tip_raw = nullptr;
                abi::bool_t need_recreate = 0;
                DWORD set_exc = 0;
                if (!seh_set_property_data(set_fn, u.hunit, prop_index - kHostPublicPropCount, &val,
                                           &tip_raw, &need_recreate, &set_exc)) {
                    send_error(pipe, hdr.op, hdr.seq, -6, elapsed_us(), "支持库属性修改接口发生异常");
                    break;
                }
                std::string tip_utf8 = (tip_raw && seh_touch_cstr(tip_raw)) ? decode_lib_str(tip_raw, unit_lang) : std::string{};
                bool recreated = false;
                if (need_recreate != 0 && unit_index > 0) {
                    recreated = recreate_live_unit(*form, unit_index);
                } else {
                    if (is_tab_unit_type(u.data_type)) {
                        sync_tab_children_visibility(*form);
                    }
                    if (u.hwnd && ::IsWindow(u.hwnd)) {
                        ::InvalidateRect(u.hwnd, nullptr, TRUE);
                        ::UpdateWindow(u.hwnd);
                    }
                }
                if (form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
                    ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
                }
                reposition_docked_children(*form);
                pump_messages_brief();
                sync_child_rects_from_hwnds(*form);
                rep.b(recreated);
                rep.str(tip_utf8);
                write_live_units(rep, *form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::SetPropertyBlob: {
                const uint32_t form_id = rd.u32();
                const uint32_t unit_index = rd.u32();
                const int32_t prop_index = rd.i32();
                const std::vector<uint8_t> blob = rd.blob();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || unit_index >= form->units.size() || prop_index < 0) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "二进制属性参数无效");
                    break;
                }
                auto& u = form->units[unit_index];
                if (prop_index == 7) {
                    u.cursor_data = blob.empty() ? std::vector<uint8_t>(4u, 0u) : blob;
                    rep.b(false);
                    rep.str("");
                    send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                    break;
                }
                const abi::lib_data_type_info* dt = core_type_for(u.data_type);
                if (!dt || !dt->m_pPropertyBegin || prop_index < kHostPublicPropCount || prop_index >= dt->m_nPropertyCount) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), "二进制属性索引越界");
                    break;
                }
                const auto& p = dt->m_pPropertyBegin[prop_index];
                if (abi::HasFlag(p.m_wState, abi::PropertyState::ReadOnly) ||
                    abi::HasFlag(p.m_wState, abi::PropertyState::CannotInit) ||
                    abi::HasFlag(p.m_wState, abi::PropertyState::Hidden) ||
                    !is_property_kind_blob_editable(p.m_shtType)) {
                    send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(), "该属性不支持二进制数据写回");
                    break;
                }
                auto set_fn = u.hunit ? abi::GetInterface<abi::pfn_notify_property_changed_t>(
                                            dt, abi::InterfaceId::NotifyPropertyChanged) : nullptr;
                if (!set_fn) {
                    send_error(pipe, hdr.op, hdr.seq, -4, elapsed_us(), "缺少 ITF_NOTIFY_PROPERTY_CHANGED");
                    break;
                }
                const abi::lang unit_lang = lang_for_data_type(u.data_type);
                abi::unit_property_value val{};
                val.m_data.m_pData = blob.empty() ? nullptr : const_cast<abi::byte_t*>(blob.data());
                val.m_data.m_nDataSize = static_cast<int32_t>(blob.size());
                char* tip_raw = nullptr;
                abi::bool_t need_recreate = 0;
                DWORD set_exc = 0;
                if (!seh_set_property_data(set_fn, u.hunit, prop_index - kHostPublicPropCount, &val,
                                           &tip_raw, &need_recreate, &set_exc)) {
                    send_error(pipe, hdr.op, hdr.seq, -6, elapsed_us(), "支持库属性修改接口发生异常");
                    break;
                }
                std::string tip_utf8 = (tip_raw && seh_touch_cstr(tip_raw)) ? decode_lib_str(tip_raw, unit_lang) : std::string{};
                bool recreated = false;
                if (need_recreate != 0 && unit_index > 0) {
                    recreated = recreate_live_unit(*form, unit_index);
                } else if (u.hwnd && ::IsWindow(u.hwnd)) {
                    ::InvalidateRect(u.hwnd, nullptr, TRUE);
                    ::UpdateWindow(u.hwnd);
                }
                if (form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
                    ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
                }
                reposition_docked_children(*form);
                pump_messages_brief();
                sync_child_rects_from_hwnds(*form);
                rep.b(recreated);
                rep.str(tip_utf8);
                write_live_units(rep, *form);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::InvokeCustomize: {
                const uint32_t form_id = rd.u32();
                const uint32_t unit_index = rd.u32();
                const int32_t prop_index = rd.i32();
                const uint64_t owner_raw = (rd.remaining() >= 8) ? rd.u64() : 0ull;
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || unit_index >= form->units.size() || prop_index < kHostPublicPropCount) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "自定义属性参数无效");
                    break;
                }
                const auto& u = form->units[unit_index];
                const abi::lib_data_type_info* dt = core_type_for(u.data_type);
                auto dlg_fn = (dt && u.hunit) ? seh_get_interface<abi::pfn_dlg_init_customize_data_t>(
                                                    dt, abi::InterfaceId::DlgInitCustomizeData) : nullptr;
                const bool is_tab_fallback = (!dlg_fn && dt && u.hunit &&
                                              abi::HasFlag(dt->m_dwState, abi::DataTypeState::TabUnit));
                // [local-patch] 列表框家族（列表框/组合框/选择列表框）无库内定制对话框时，
                // 由宿主兜底弹出「列表项目 / 项目数值」编辑器。
                std::string cust_pname;
                bool is_list_fallback = false;
                if (!dlg_fn && !is_tab_fallback && dt && u.hunit && dt->m_pPropertyBegin &&
                    prop_index >= 0 && prop_index < dt->m_nPropertyCount &&
                    dt->m_pPropertyBegin[prop_index].m_szName) {
                    cust_pname = decode_lib_str(dt->m_pPropertyBegin[prop_index].m_szName,
                                                lang_for_data_type(u.data_type));
                    is_list_fallback = (cust_pname == "列表项目" || cust_pname == "项目数值");
                }
                if (!dlg_fn && !is_tab_fallback && !is_list_fallback) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), "缺少 ITF_DLG_INIT_CUSTOMIZE_DATA");
                    break;
                }
                HWND owner_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(owner_raw));
                g_ide_main_hwnd = (owner_hwnd && ::IsWindow(owner_hwnd)) ? owner_hwnd : nullptr;
                ensure_host_main_proxy_window(state.hinst);
                std::wstring proxy_title = L"自定义属性编辑器";
                if (dt && dt->m_pPropertyBegin && prop_index >= 0 && prop_index < dt->m_nPropertyCount &&
                    dt->m_pPropertyBegin[prop_index].m_szName) {
                    const std::string pn = decode_lib_str(dt->m_pPropertyBegin[prop_index].m_szName,
                                                          lang_for_data_type(u.data_type));
                    if (!pn.empty()) {
                        proxy_title = L"自定义属性 - " + utf8_to_wide(pn);
                    }
                }
                abi::bool_t modified = 0;
                if (dlg_fn) {
                    CustomizeProxyHostScope proxy_scope(state.hinst, g_host_main_proxy_hwnd, g_ide_main_hwnd, proxy_title);
                    if (!seh_invoke_customize(dlg_fn, u.hunit, prop_index - kHostPublicPropCount, &modified)) {
                        send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(), "支持库自定义属性对话框发生异常");
                        break;
                    }
                } else if (is_list_fallback) {
                    // [local-patch] 宿主兜底：统一编辑「列表项目」（字符串数组）与「项目数值」（i32 数组）
                    auto get_prop = abi::GetInterface<abi::pfn_get_property_data_t>(dt, abi::InterfaceId::GetPropertyData);
                    auto set_prop = abi::GetInterface<abi::pfn_notify_property_changed_t>(dt, abi::InterfaceId::NotifyPropertyChanged);
                    const abi::lang unit_lang = lang_for_data_type(u.data_type);
                    // 按属性名在属性表中定位两个定制属性的下标（不同组件的属性顺序可能不同）
                    int32_t items_idx = -1, values_idx = -1;
                    if (dt->m_pPropertyBegin) {
                        for (int32_t pi = 0; pi < dt->m_nPropertyCount; ++pi) {
                            if (!dt->m_pPropertyBegin[pi].m_szName) continue;
                            const std::string nm = decode_lib_str(dt->m_pPropertyBegin[pi].m_szName, unit_lang);
                            if (nm == "列表项目") items_idx = pi;
                            else if (nm == "项目数值") values_idx = pi;
                        }
                    }
                    std::vector<std::string> texts;
                    std::vector<int32_t> values;
                    if (get_prop && items_idx >= 0) {
                        abi::unit_property_value cur{};
                        if (get_prop(u.hunit, items_idx - kHostPublicPropCount, &cur) &&
                            cur.m_data.m_pData && cur.m_data.m_nDataSize > 0) {
                            decode_tab_string_array(reinterpret_cast<const uint8_t*>(cur.m_data.m_pData),
                                                    cur.m_data.m_nDataSize, unit_lang, texts);
                        }
                    }
                    if (get_prop && values_idx >= 0) {
                        abi::unit_property_value cur{};
                        if (get_prop(u.hunit, values_idx - kHostPublicPropCount, &cur) &&
                            cur.m_data.m_pData && cur.m_data.m_nDataSize >= 4) {
                            const int32_t n = cur.m_data.m_nDataSize / 4;
                            for (int32_t k = 0; k < n; ++k) {
                                int32_t v = 0;
                                std::memcpy(&v, cur.m_data.m_pData + static_cast<size_t>(k) * 4, sizeof(int32_t));
                                values.push_back(v);
                            }
                        }
                    }
                    values.resize(texts.size(), 0);
                    const auto before_texts = texts;
                    const auto before_values = values;
                    if (run_list_items_dialog(g_ide_main_hwnd, cust_pname, texts, values)) {
                        const bool items_changed = (texts != before_texts);
                        const bool values_changed = (values != before_values);
                        if ((items_changed || values_changed) && set_prop) {
                            char* tip_raw = nullptr;
                            abi::bool_t need_recreate = 0;
                            if (values_changed && values_idx >= 0) {
                                std::vector<uint8_t> vb;
                                vb.reserve(values.size() * sizeof(int32_t));
                                for (const int32_t v : values) {
                                    const auto* p = reinterpret_cast<const uint8_t*>(&v);
                                    vb.insert(vb.end(), p, p + sizeof(int32_t));
                                }
                                abi::unit_property_value nv{};
                                nv.m_data.m_pData = vb.empty() ? nullptr : vb.data();
                                nv.m_data.m_nDataSize = static_cast<int32_t>(vb.size());
                                need_recreate = set_prop(u.hunit, values_idx - kHostPublicPropCount, &nv, &tip_raw);
                            }
                            if (items_changed && items_idx >= 0) {
                                std::vector<uint8_t> blob = encode_tab_string_array(texts, unit_lang);
                                abi::unit_property_value nv{};
                                nv.m_data.m_pData = blob.empty() ? nullptr : blob.data();
                                nv.m_data.m_nDataSize = static_cast<int32_t>(blob.size());
                                need_recreate |= set_prop(u.hunit, items_idx - kHostPublicPropCount, &nv, &tip_raw);
                            }
                            modified = 1;
                            // 「列表项目/项目数值」修改后需要重建单元，设计器才会重新渲染
                            if (need_recreate != 0 && unit_index > 0) {
                                (void)recreate_live_unit(*form, unit_index);
                            }
                        }
                    }
                } else {
                    auto get_prop = abi::GetInterface<abi::pfn_get_property_data_t>(dt, abi::InterfaceId::GetPropertyData);
                    auto set_prop = abi::GetInterface<abi::pfn_notify_property_changed_t>(dt, abi::InterfaceId::NotifyPropertyChanged);
                    const abi::lang unit_lang = lang_for_data_type(u.data_type);
                    std::vector<std::string> captions;
                    if (get_prop) {
                        abi::unit_property_value cur{};
                        if (get_prop(u.hunit, prop_index - kHostPublicPropCount, &cur)) {
                            decode_tab_string_array(cur.m_data.m_pData, cur.m_data.m_nDataSize, unit_lang, captions);
                        }
                    }
                    std::string pname = "子夹管理";
                    if (dt->m_pPropertyBegin && prop_index >= 0 && prop_index < dt->m_nPropertyCount &&
                        dt->m_pPropertyBegin[prop_index].m_szName) {
                        pname = decode_lib_str(dt->m_pPropertyBegin[prop_index].m_szName, unit_lang);
                    }
                    const auto before_captions = captions;
                    std::vector<int> orig_indices;
                    if (run_tab_manage_dialog(g_ide_main_hwnd, pname, captions, &orig_indices) && set_prop) {
                        bool order_changed = (orig_indices.size() != before_captions.size());
                        for (size_t k = 0; !order_changed && k < orig_indices.size(); ++k) {
                            if (orig_indices[k] != static_cast<int>(k)) order_changed = true;
                        }
                        if (captions != before_captions || order_changed) {
                            const int32_t new_cnt = std::max<int32_t>(1, static_cast<int32_t>(captions.size()));
                            std::unordered_map<int32_t, int32_t> old_to_new;
                            for (size_t ni = 0; ni < orig_indices.size(); ++ni) {
                                if (orig_indices[ni] >= 0) {
                                    old_to_new[orig_indices[ni]] = static_cast<int32_t>(ni);
                                }
                            }
                            const uint32_t tab_id = form->units[unit_index].id;
                            for (size_t ci = 1; ci < form->units.size(); ++ci) {
                                if (form->units[ci].parent_id != tab_id) continue;
                                const int32_t old_p = std::max<int32_t>(0, form->units[ci].tab_page);
                                if (auto mit = old_to_new.find(old_p); mit != old_to_new.end()) {
                                    form->units[ci].tab_page = mit->second;
                                } else {
                                    form->units[ci].tab_page = std::clamp(old_p, 0, new_cnt - 1);
                                }
                            }
                            form->units[unit_index].tab_page_count = new_cnt;
                            std::vector<uint8_t> blob = encode_tab_string_array(captions, unit_lang);
                            abi::unit_property_value nv{};
                            nv.m_data.m_pData = blob.empty() ? nullptr : blob.data();
                            nv.m_data.m_nDataSize = static_cast<int32_t>(blob.size());
                            char* tip_raw = nullptr;
                            const abi::bool_t need_recreate = set_prop(u.hunit, prop_index - kHostPublicPropCount, &nv, &tip_raw);
                            modified = 1;
                            if (need_recreate != 0 && unit_index > 0) {
                                (void)recreate_live_unit(*form, unit_index);
                            }
                        }
                    }
                }
                if (modified != 0) {
                    sync_tab_children_visibility(*form);
                    if (unit_index < form->units.size() && form->units[unit_index].hwnd && ::IsWindow(form->units[unit_index].hwnd)) {
                        ::InvalidateRect(form->units[unit_index].hwnd, nullptr, TRUE);
                        ::UpdateWindow(form->units[unit_index].hwnd);
                    }
                    if (!form->units.empty() && form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
                        ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
                    }
                }
                reposition_docked_children(*form);
                pump_messages_brief();
                sync_child_rects_from_hwnds(*form);
                if (g_ide_main_hwnd && ::IsWindow(g_ide_main_hwnd)) {
                    ::SetForegroundWindow(g_ide_main_hwnd);
                }
                rep.b(true);
                rep.b(modified != 0);
                if (modified != 0) {
                    write_live_units(rep, *form);
                }
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::ClickTabHeader: {
                const uint32_t form_id = rd.u32();
                const uint32_t unit_index = rd.u32();
                const int32_t local_x = rd.i32();
                const int32_t local_y = rd.i32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || unit_index == 0u || unit_index >= form->units.size()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "选择夹点击参数无效");
                    break;
                }
                auto& u = form->units[unit_index];
                if (!is_tab_unit_type(u.data_type) || !u.hwnd || !::IsWindow(u.hwnd)) {
                    rep.b(false);
                    rep.b(false);
                    rep.i32(-1);
                    send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                    break;
                }
                POINT pt{local_x, local_y};
                RECT wr{};
                if (::GetWindowRect(u.hwnd, &wr)) {
                    pt.x = wr.left + local_x;
                    pt.y = wr.top + local_y;
                    ::ScreenToClient(u.hwnd, &pt);
                }
                const CoreSlot* tab_lib = lib_for_data_type(u.data_type);
                const bool is_core_tab = (tab_lib == &g_core) || (tab_lib && is_win32_provider(tab_lib->info));
                const int32_t prev = query_tab_cur_sel(u);
                const int32_t cur_tcm = static_cast<int32_t>(::SendMessageW(u.hwnd, TCM_GETCURSEL, 0, 0));
                TCHITTESTINFO hti{};
                hti.pt = pt;
                const int32_t hit = static_cast<int32_t>(
                    ::SendMessageW(u.hwnd, TCM_HITTEST, 0, reinterpret_cast<LPARAM>(&hti)));
                bool hit_header = (hit >= 0);
                bool switched = false;
                auto apply_prop_or_tcm = [&](int32_t target_idx) {
                    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
                    auto set_fn = (dt && u.hunit)
                        ? seh_get_interface<abi::pfn_notify_property_changed_t>(
                              dt, abi::InterfaceId::NotifyPropertyChanged)
                        : nullptr;
                    if (set_fn && is_tab_cur_prop(dt, kHostPublicPropCount + 4)) {
                        abi::unit_property_value val{};
                        val.m_int = target_idx;
                        char* tip_raw = nullptr;
                        abi::bool_t need_recreate = 0;
                        DWORD set_exc = 0;
                        (void)seh_set_property_data(set_fn, u.hunit, 4, &val, &tip_raw, &need_recreate, &set_exc);
                    }
                    if (query_tab_cur_sel(u) != target_idx) {
                        ::SendMessageW(u.hwnd, TCM_SETCURSEL, static_cast<WPARAM>(target_idx), 0);
                    }
                };
                auto send_lclick = [&]() {
                    const LPARAM lpt = MAKELPARAM(static_cast<short>(pt.x), static_cast<short>(pt.y));
                    ::SendMessageW(u.hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lpt);
                    ::SendMessageW(u.hwnd, WM_LBUTTONUP, 0, lpt);
                    if (::GetCapture() == u.hwnd) ::ReleaseCapture();
                };
                if (hit >= 0) {
                    if (is_core_tab) {
                        if (hit != prev) {
                            apply_prop_or_tcm(hit);
                        }
                    } else {
                        // 非核心 TabUnit（如 iext3 高级选择夹含隐藏页或第三方 .fne 选择夹）优先走控件自身点击逻辑，
                        // 以正确映射可见表头索引 -> 逻辑子夹索引并触发 NrsChkTabVisible；若未响应再回退属性/TCM_SETCURSEL。
                        send_lclick();
                        const int32_t after_click = query_tab_cur_sel(u);
                        const int32_t after_tcm = static_cast<int32_t>(::SendMessageW(u.hwnd, TCM_GETCURSEL, 0, 0));
                        if (after_click == prev && after_tcm == cur_tcm && hit != cur_tcm) {
                            apply_prop_or_tcm(hit);
                        }
                    }
                    switched = (query_tab_cur_sel(u) != prev);
                } else if (!is_core_tab) {
                    // 非 SysTabControl32 自绘第三方 TabUnit：TCM_HITTEST 无效时尝试派发点击检测是否切换了现行子夹
                    wchar_t cls[64]{};
                    const int clen = ::GetClassNameW(u.hwnd, cls, 64);
                    const bool is_sys_tab = (clen > 0 && _wcsicmp(cls, WC_TABCONTROLW) == 0);
                    const int32_t tcm_cnt = is_sys_tab
                        ? static_cast<int32_t>(::SendMessageW(u.hwnd, TCM_GETITEMCOUNT, 0, 0))
                        : 0;
                    if (!is_sys_tab || tcm_cnt <= 0) {
                        send_lclick();
                        if (query_tab_cur_sel(u) != prev) {
                            hit_header = true;
                            switched = true;
                        }
                    }
                }
                if (switched) {
                    sync_tab_children_visibility(*form);
                    if (u.hwnd && ::IsWindow(u.hwnd)) {
                        ::InvalidateRect(u.hwnd, nullptr, TRUE);
                        ::UpdateWindow(u.hwnd);
                    }
                    if (!form->units.empty() && form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
                        ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
                    }
                    pump_messages_brief();
                    sync_child_rects_from_hwnds(*form);
                }
                const int32_t cur_after = query_tab_cur_sel(u);
                rep.b(hit_header);
                rep.b(switched);
                rep.i32(cur_after);
                if (hit_header) {
                    write_live_units(rep, *form);
                }
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::ConvertUnitProperties: {
                const uint32_t data_type = rd.u32();
                const bool to_gbk = rd.b();
                std::vector<uint8_t> props = rd.blob();
                if (!rd.ok()) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "属性转码请求无效");
                    break;
                }
                bool converted = false;
                const CoreSlot* lib = lib_for_data_type(data_type);
                const abi::lib_data_type_info* dt = core_type_for(data_type);
                if (lib && lib->module && lib->info && lib->info->m_pDataType && dt &&
                    lib->language == abi::lang::utf8 && !props.empty() &&
                    props.size() <= static_cast<size_t>(INT32_MAX) &&
                    seh_get_interface<abi::pfn_lang_cnv_t>(dt, abi::InterfaceId::LangCnv)) {
                    auto fn = reinterpret_cast<PfnWin32ConvertDesignProperties>(
                        ::GetProcAddress(lib->module, "win32_ConvertDesignProperties"));
                    if (fn) {
                        const int32_t type_idx = static_cast<int32_t>(dt - lib->info->m_pDataType);
                        int32_t len = static_cast<int32_t>(props.size());
                        HGLOBAL hg = seh_convert_design_properties(
                            fn, type_idx, props.data(), &len, to_gbk ? 1 : 0);
                        if (hg) {
                            const SIZE_T gsz = ::GlobalSize(hg);
                            if (void* ptr = ::GlobalLock(hg)) {
                                if (len > 0 && static_cast<SIZE_T>(len) <= gsz) {
                                    props.assign(
                                        static_cast<const uint8_t*>(ptr),
                                        static_cast<const uint8_t*>(ptr) + static_cast<size_t>(len));
                                    converted = true;
                                }
                                ::GlobalUnlock(hg);
                            }
                            ::GlobalFree(hg);
                        }
                    }
                }
                rep.b(converted);
                rep.blob(props.data(), props.size());
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::RenderForm: {
                const uint32_t form_id = rd.u32();
                LiveForm* form = state.find_form(form_id);
                if (!rd.ok() || !form || form->units.empty() || !form->units.front().hwnd) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "设计窗体不存在");
                    break;
                }
                const int32_t w = std::max<int32_t>(1, form->width);
                const int32_t h = std::max<int32_t>(1, form->height);
                const uint32_t stride = static_cast<uint32_t>(w) * 4u;
                const uint32_t img_bytes = stride * static_cast<uint32_t>(h);
                if (kShmPixelOffset + img_bytes > kShmMaxBytes) {
                    send_error(pipe, hdr.op, hdr.seq, -2, elapsed_us(), "设计窗体尺寸超出共享内存上限");
                    break;
                }
                state.ensure_dib(w, h);
                std::memset(state.dib_bits, 0xFF, img_bytes);
                HWND target = form->units.front().hwnd;
                const auto rt0 = std::chrono::steady_clock::now();
                // 可选的预览位仅影响本次同步绘制，旧 IDE 只传 form_id。
                const bool grid = form->show_grid;
                const bool preview = rd.remaining() && rd.b();
                if (preview) form->show_grid = false;
                bool hide_nonvisual = preview;
                if (!preview) {
                    const auto sink = rd.remaining() >= 8 ? static_cast<UINT_PTR>(rd.u64()) : 0;
                    state.watch.target = reinterpret_cast<HWND>(sink);
                    state.watch.root = form->host_hwnd;
                    state.watch.form_id = form_id;
                    state.watch.pending = false;
                    if (rd.remaining() >= 1) hide_nonvisual = rd.b();
                }
                if (form->client_changed) {
                    form->client_changed = false;
                    settle_client_frame(form->host_hwnd);
                }
                std::vector<HWND> hidden_nonvisual;
                if (hide_nonvisual && form->units.size() > 1) {
                    hidden_nonvisual.reserve(form->units.size() - 1);
                    for (size_t i = 1; i < form->units.size(); ++i) {
                        const auto& u = form->units[i];
                        if (!u.hwnd || !::IsWindow(u.hwnd) || !::IsWindowVisible(u.hwnd)) continue;
                        const abi::lib_data_type_info* dt = core_type_for(u.data_type);
                        if (dt && abi::HasFlag(dt->m_dwState, abi::DataTypeState::FunctionProvider)) {
                            ::SetWindowPos(u.hwnd, nullptr, 0, 0, 0, 0,
                                           SWP_HIDEWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE |
                                           SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOREDRAW);
                            hidden_nonvisual.push_back(u.hwnd);
                        }
                    }
                }
                // 纯 CPU WM_PRINT 渲染窗体与全部可见子控件树，彻底绕开多屏/混合 DPI 下 DWM
                // 离屏重定向表面导致的子控件变黑及新增/拖动后变透明问题；对仅处理 WM_PAINT 的
                // 第三方自定义控件再按需走懒加载 PrintWindow 回退拷贝。
                state.ensure_fb_dib(w, h);
                const BOOL printed = render_form_pure_gdi(
                    *form, target, state.mem_dc, state.dib_bits, state.fb_dc, state.fb_bits, w, h)
                    ? TRUE : FALSE;
                for (HWND hw : hidden_nonvisual) {
                    if (::IsWindow(hw)) {
                        ::SetWindowPos(hw, nullptr, 0, 0, 0, 0,
                                       SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE |
                                       SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOREDRAW);
                    }
                }
                form->show_grid = grid;
                if (!printed) {
                    send_error(pipe, hdr.op, hdr.seq, -3, elapsed_us(), "设计窗体取帧失败");
                    break;
                }
                // PrintWindow 已完成离屏整帧采集，清除之前 MoveWindow/RemoveUnit 遗留的无效区域，
                // 避免空闲循环紧接着因旧 WM_PAINT 误报一次冗余的 kDesignerFrameDirty。
                if (form->host_hwnd && ::IsWindow(form->host_hwnd)) {
                    ::RedrawWindow(form->host_hwnd, nullptr, nullptr, RDW_VALIDATE | RDW_ALLCHILDREN);
                }
                ::RedrawWindow(target, nullptr, nullptr, RDW_VALIDATE | RDW_ALLCHILDREN);
                ::GdiFlush();

                uint32_t* __restrict dst = reinterpret_cast<uint32_t*>(state.shm_base + kShmPixelOffset);
                const uint32_t* __restrict src = reinterpret_cast<const uint32_t*>(state.dib_bits);
                const size_t px_count = static_cast<size_t>(w) * static_cast<size_t>(h);
                for (size_t i = 0; i < px_count; ++i) {
                    dst[i] = src[i] | 0xFF000000u;
                }
                const uint32_t r_us = static_cast<uint32_t>(
                    std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - rt0).count());

                ++state.frame_gen;
                ShmFrameHeader sh{};
                sh.magic = kShmMagic;
                sh.generation = state.frame_gen;
                sh.form_id = form->form_id;
                sh.width = static_cast<uint32_t>(w);
                sh.height = static_cast<uint32_t>(h);
                sh.stride = stride;
                sh.render_us = r_us;
                std::memcpy(state.shm_base, &sh, sizeof(sh));

                RECT wr{}, cr{};
                POINT c0{0, 0};
                int32_t cli_x = 0, cli_y = 0, cli_w = w, cli_h = h;
                if (::GetWindowRect(target, &wr) && ::GetClientRect(target, &cr) && ::ClientToScreen(target, &c0)) {
                    cli_x = static_cast<int32_t>(c0.x - wr.left);
                    cli_y = static_cast<int32_t>(c0.y - wr.top);
                    cli_w = static_cast<int32_t>(cr.right - cr.left);
                    cli_h = static_cast<int32_t>(cr.bottom - cr.top);
                }

                rep.u32(sh.generation);
                rep.u32(sh.width);
                rep.u32(sh.height);
                rep.u32(sh.stride);
                rep.u32(sh.render_us);
                rep.i32(cli_x);
                rep.i32(cli_y);
                rep.i32(cli_w);
                rep.i32(cli_h);
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::SimulateCrash: {
                volatile int* boom = nullptr;
                *boom = 0xDEAD;
                break;
            }
            case RpcOp::ExportSdkMeta: {
                const uint16_t lib_slot = static_cast<uint16_t>(rd.u32());
                const uint32_t proj_cs_raw = rd.u32(); // 0 = GBK, 1 = UTF-8
                const CoreSlot* slot_ptr = lib_slot_for(lib_slot);
                if (!rd.ok() || !slot_ptr || !slot_ptr->info) {
                    send_error(pipe, hdr.op, hdr.seq, -1, elapsed_us(), "目标支持库槽位未载入");
                    break;
                }
                const auto* info = slot_ptr->info;
                const auto lib_lang = slot_ptr->language;
                const auto proj_cs = (proj_cs_raw == 1u) ? eobjparse::text::Charset::Utf8 : eobjparse::text::Charset::Gbk;
                auto dec = [&](const char* s) -> std::string {
                    if (!s || !seh_touch_cstr(s)) return {};
                    return decode_lib_str(s, lib_lang);
                };
                auto qualify = [&](uint32_t dt) -> uint32_t {
                    if (dt == 0u) return 0u;
                    if (edk::ids::IsLibraryDataType(dt) && (dt >> 16u) == 0u) {
                        return dt | (static_cast<uint32_t>(lib_slot + 1u) << 16u);
                    }
                    return dt;
                };
                auto push_u16_b = [](std::vector<uint8_t>& b, uint16_t v) {
                    b.push_back(static_cast<uint8_t>(v & 0xFFu));
                    b.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
                };
                auto push_u32_b = [](std::vector<uint8_t>& b, uint32_t v) {
                    b.push_back(static_cast<uint8_t>(v & 0xFFu));
                    b.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
                    b.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
                    b.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
                };
                auto push_f64_b = [](std::vector<uint8_t>& b, double d) {
                    uint64_t bits = 0; std::memcpy(&bits, &d, 8);
                    for (int i = 0; i < 8; ++i) b.push_back(static_cast<uint8_t>((bits >> (i * 8)) & 0xFFu));
                };

                // 0. Library header info
                rep.str(dec(info->m_szName));
                rep.str(dec(info->m_szGuid));
                rep.str(dec(info->m_szExplain));
                rep.i32(info->m_nMajorVersion);
                rep.i32(info->m_nMinorVersion);
                rep.u32(abi::Raw(info->m_dwState));
                rep.i32(static_cast<int32_t>(info->m_nLanguage));
                rep.i32(info->m_nRqSysMajorVer);
                rep.i32(info->m_nRqSysMinorVer);
                rep.str(dec(info->m_szAuthor));
                rep.str(dec(info->m_szZipCode));
                rep.str(dec(info->m_szAddress));
                rep.str(dec(info->m_szPhoto));
                rep.str(dec(info->m_szFax));
                rep.str(dec(info->m_szEmail));
                rep.str(dec(info->m_szHomePage));
                rep.str(dec(info->m_szOther));
                std::vector<std::string> cats;
                if (info->m_szzCategory && seh_touch_zz(info->m_szzCategory)) {
                    const char* p = info->m_szzCategory;
                    while (*p) {
                        cats.push_back(dec(p));
                        p += std::strlen(p) + 1;
                    }
                }
                rep.u32(static_cast<uint32_t>(cats.size()));
                for (const auto& c : cats) rep.str(c);

                // 1. Commands
                const int32_t cmd_n = (info->m_pBeginCmdInfo && info->m_nCmdCount > 0 &&
                                       seh_touch_bytes(info->m_pBeginCmdInfo,
                                                       static_cast<size_t>(info->m_nCmdCount) * sizeof(abi::cmd_info)))
                                      ? info->m_nCmdCount : 0;
                rep.u32(static_cast<uint32_t>(cmd_n));
                for (int32_t k = 0; k < cmd_n; ++k) {
                    const auto& e = info->m_pBeginCmdInfo[k];
                    // 部分第三方库（如 e2ee.fne 的隐藏命令 #576）将非 ARG_INFO 数组填进 m_pBeginArgInfo；
                    // 通过 SEH 探测跳过坏参数表，避免导出 SDK 元数据时打崩 32 位沙盒。
                    const int32_t an = (e.m_pBeginArgInfo && e.m_nArgCount > 0 &&
                                        seh_probe_arg_table(e.m_pBeginArgInfo, e.m_nArgCount))
                                       ? e.m_nArgCount : 0;
                    rep.u32(static_cast<uint32_t>(k));
                    rep.u16(abi::Raw(e.m_wState));
                    rep.u16(e.m_wReserved);
                    rep.u32(qualify(e.m_dtRetValType));
                    rep.i32(an);
                    rep.i32(static_cast<int32_t>(e.m_shtCategory));
                    rep.i32(static_cast<int32_t>(e.m_shtUserLevel));
                    rep.b(e.m_shtCategory == -1 ||
                          abi::HasFlag(e.m_wState, abi::CommandState::Hidden | abi::CommandState::Error));
                    rep.str(dec(e.m_szName));
                    rep.str(dec(e.m_szEgName));
                    rep.str(dec(e.m_szExplain));
                    rep.u32(static_cast<uint32_t>(an));
                    for (int32_t n = 0; n < an; ++n) {
                        const auto& arg = e.m_pBeginArgInfo[n];
                        rep.u32(qualify(arg.m_dtType));
                        rep.u32(abi::Raw(arg.m_dwState));
                        rep.str(dec(arg.m_szName));
                        rep.str(dec(arg.m_szExplain));
                        std::vector<uint8_t> def_tok;
                        if (abi::HasFlag(arg.m_dwState, abi::ArgState::HasDefaultValue)) {
                            if ((arg.m_dtType & 0xFFFF0000u) == 0x80000000u && (arg.m_dtType & 0xFFu) == 1u) {
                                def_tok.push_back(0x17u);
                                push_f64_b(def_tok, static_cast<double>(arg.m_nDefault));
                            } else if (arg.m_dtType == abi::sdt_bool) {
                                def_tok.push_back(0x18u);
                                push_u16_b(def_tok, arg.m_nDefault ? 0xFFFFu : 0x0000u);
                            } else if (arg.m_dtType == abi::sdt_text && arg.m_nDefault != 0) {
                                const char* raw_s = reinterpret_cast<const char*>(static_cast<intptr_t>(arg.m_nDefault));
                                if (seh_touch_cstr(raw_s)) {
                                    const std::string u8 = dec(raw_s);
                                    const std::string enc = eobjparse::text::EncodeFromUtf8(u8, proj_cs);
                                    def_tok.push_back(0x1Au);
                                    push_u32_b(def_tok, static_cast<uint32_t>(enc.size() + 1u));
                                    def_tok.insert(def_tok.end(),
                                                   reinterpret_cast<const uint8_t*>(enc.data()),
                                                   reinterpret_cast<const uint8_t*>(enc.data() + enc.size()));
                                    def_tok.push_back(0u);
                                }
                            }
                        }
                        rep.blob(def_tok.data(), def_tok.size());
                    }
                }

                // 2. Types + Properties/Elements + Events + Methods
                auto decode_ary_spec_b = [](const uint8_t* spec) -> std::string {
                    if (!spec || !seh_touch_bytes(spec, 1u) || spec[0] == 0 || spec[0] > 200) return {};
                    const int dims = spec[0];
                    if (!seh_touch_bytes(spec, 1u + static_cast<size_t>(dims) * sizeof(int32_t))) return {};
                    std::string out;
                    for (int i = 0; i < dims; ++i) {
                        int32_t d = 0;
                        std::memcpy(&d, spec + 1 + 4 * i, sizeof(int32_t));
                        if (dims == 1 && d == 0) return "0";
                        if (d > 0) out += std::to_string(d);
                        if (i != dims - 1) out.push_back(',');
                    }
                    return out;
                };
                const int32_t type_n = (info->m_pDataType && info->m_nDataTypeCount > 0 &&
                                        seh_touch_bytes(info->m_pDataType,
                                                        static_cast<size_t>(info->m_nDataTypeCount) * sizeof(abi::lib_data_type_info)))
                                       ? info->m_nDataTypeCount : 0;
                rep.u32(static_cast<uint32_t>(type_n));
                for (int32_t ti = 0; ti < type_n; ++ti) {
                    const auto& dt = info->m_pDataType[ti];
                    const uint32_t tid = (static_cast<uint32_t>(lib_slot + 1u) << 16u) | static_cast<uint32_t>(ti + 1u);
                    const bool is_enum = abi::HasFlag(dt.m_dwState, abi::DataTypeState::Enum);
                    rep.u32(tid);
                    rep.u32(abi::Raw(dt.m_dwState));
                    rep.b(is_enum);
                    rep.b(abi::HasFlag(dt.m_dwState, abi::DataTypeState::WindowUnit));
                    rep.b(abi::HasFlag(dt.m_dwState, abi::DataTypeState::Hidden | abi::DataTypeState::Error));
                    rep.str(dec(dt.m_szName));
                    rep.str(dec(dt.m_szEgName));
                    rep.str(dec(dt.m_szExplain));

                    struct Pm {
                        uint32_t mid = 0, vt = 0, el_state = 0;
                        uint16_t pr_state = 0;
                        int16_t pr_kind = 0;
                        bool is_el = false;
                        int32_t def_v = 0;
                        std::string def_txt, ary_spec, nm, en, ex;
                        std::vector<std::string> picks;
                    };
                    std::vector<Pm> props;
                    if (dt.m_pPropertyBegin && dt.m_nPropertyCount > 0 && seh_probe_property_table(&dt)) {
                        for (int32_t i = 0; i < dt.m_nPropertyCount; ++i) {
                            const auto& pr = dt.m_pPropertyBegin[i];
                            if (abi::HasFlag(pr.m_wState, abi::PropertyState::Hidden) || !pr.m_szName) continue;
                            Pm pm;
                            pm.mid = static_cast<uint32_t>(i + 1);
                            pm.vt = abi::UnitPropertyDataType(pr.m_shtType);
                            pm.pr_state = abi::Raw(pr.m_wState);
                            pm.pr_kind = static_cast<int16_t>(pr.m_shtType);
                            pm.is_el = false;
                            pm.nm = dec(pr.m_szName);
                            pm.en = dec(pr.m_szEgName);
                            pm.ex = dec(pr.m_szExplain);
                            if (pr.m_szzPickStr && seh_touch_zz(pr.m_szzPickStr) && pr.m_szzPickStr[0] != '\0' &&
                                (pr.m_shtType == abi::PropertyKind::PickSpecInt ||
                                 pr.m_shtType == abi::PropertyKind::PickInt ||
                                 pr.m_shtType == abi::PropertyKind::PickText ||
                                 pr.m_shtType == abi::PropertyKind::EditPickText)) {
                                const char* p = pr.m_szzPickStr;
                                while (*p) {
                                    pm.picks.push_back(dec(p));
                                    p += std::strlen(p) + 1;
                                }
                            }
                            props.push_back(std::move(pm));
                        }
                    }
                    if (dt.m_pElementBegin && dt.m_nElementCount > 0 &&
                        !abi::HasFlag(dt.m_dwState, abi::DataTypeState::NoElementTable) &&
                        seh_touch_bytes(dt.m_pElementBegin,
                                        static_cast<size_t>(dt.m_nElementCount) * sizeof(abi::lib_data_type_element))) {
                        for (int32_t i = 0; i < dt.m_nElementCount; ++i) {
                            const auto& el = dt.m_pElementBegin[i];
                            if (abi::HasFlag(el.m_dwState, abi::ElementState::Hidden) || !el.m_szName || !seh_touch_cstr(el.m_szName)) continue;
                            Pm pm;
                            pm.mid = static_cast<uint32_t>(i + 1);
                            pm.vt = qualify(el.m_dtType);
                            pm.is_el = true;
                            pm.el_state = abi::Raw(el.m_dwState);
                            pm.def_v = static_cast<int32_t>(el.m_nDefault);
                            if (abi::HasFlag(el.m_dwState, abi::ElementState::HasDefaultValue) &&
                                el.m_dtType == abi::sdt_text && el.m_nDefault != 0) {
                                pm.def_txt = dec(reinterpret_cast<const char*>(static_cast<intptr_t>(el.m_nDefault)));
                            }
                            if (!is_enum) pm.ary_spec = decode_ary_spec_b(el.m_pArySpec);
                            pm.nm = dec(el.m_szName);
                            pm.en = dec(el.m_szEgName);
                            pm.ex = dec(el.m_szExplain);
                            props.push_back(std::move(pm));
                        }
                    }
                    rep.u32(static_cast<uint32_t>(props.size()));
                    for (const auto& pm : props) {
                        rep.u32(pm.mid);
                        rep.u32(pm.vt);
                        rep.u16(pm.pr_state);
                        rep.i32(static_cast<int32_t>(pm.pr_kind));
                        rep.b(pm.is_el);
                        rep.u32(pm.el_state);
                        rep.i32(pm.def_v);
                        rep.str(pm.def_txt);
                        rep.str(pm.ary_spec);
                        rep.u32(static_cast<uint32_t>(pm.picks.size()));
                        for (const auto& opt : pm.picks) rep.str(opt);
                        rep.str(pm.nm);
                        rep.str(pm.en);
                        rep.str(pm.ex);
                    }

                    struct EvArgB { uint32_t dt = 0; bool by_ref = false; std::string nm, ex; };
                    struct EvB { uint32_t st = 0, ret = 0; std::string nm, ex; std::vector<EvArgB> args; };
                    std::vector<EvB> events;
                    if (dt.m_pEventBegin && dt.m_nEventCount > 0) {
                        const bool ev_v2 = abi::HasFlag(dt.m_pEventBegin[0].m_dwState, abi::EventState::Version2);
                        const auto* evs1 = reinterpret_cast<const abi::event_info*>(dt.m_pEventBegin);
                        for (int32_t i = 0; i < dt.m_nEventCount; ++i) {
                            EvB eb;
                            if (ev_v2) {
                                const auto& ev = dt.m_pEventBegin[i];
                                if (!ev.m_szName || abi::HasFlag(ev.m_dwState, abi::EventState::Hidden)) continue;
                                eb.st = abi::Raw(ev.m_dwState);
                                eb.ret = qualify(ev.m_dtRetDataType);
                                eb.nm = dec(ev.m_szName);
                                eb.ex = dec(ev.m_szExplain);
                                if (ev.m_pEventArgInfo && ev.m_nArgCount > 0) {
                                    for (int32_t a = 0; a < ev.m_nArgCount; ++a) {
                                        const auto& ea = ev.m_pEventArgInfo[a];
                                        if (!ea.m_szName) break;
                                        eb.args.push_back(EvArgB{
                                            qualify(ea.m_dtDataType),
                                            abi::HasFlag(ea.m_dwState, abi::EventArgState::ByRef),
                                            dec(ea.m_szName), dec(ea.m_szExplain)});
                                    }
                                }
                            } else {
                                const auto& ev = evs1[i];
                                if (!ev.m_szName || abi::HasFlag(ev.m_dwState, abi::EventState::Hidden)) continue;
                                eb.st = abi::Raw(ev.m_dwState);
                                if (abi::HasFlag(ev.m_dwState, abi::EventState::ReturnInt)) eb.ret = abi::sdt_int;
                                else if (abi::HasFlag(ev.m_dwState, abi::EventState::ReturnBool)) eb.ret = abi::sdt_bool;
                                eb.nm = dec(ev.m_szName);
                                eb.ex = dec(ev.m_szExplain);
                                if (ev.m_pEventArgInfo && ev.m_nArgCount > 0) {
                                    for (int32_t a = 0; a < ev.m_nArgCount; ++a) {
                                        const auto& ea = ev.m_pEventArgInfo[a];
                                        if (!ea.m_szName) break;
                                        eb.args.push_back(EvArgB{
                                            abi::HasFlag(ea.m_dwState, abi::EventArgState::Bool) ? abi::sdt_bool : abi::sdt_int,
                                            abi::HasFlag(ea.m_dwState, abi::EventArgState::ByRef),
                                            dec(ea.m_szName), dec(ea.m_szExplain)});
                                    }
                                }
                            }
                            events.push_back(std::move(eb));
                        }
                    }
                    rep.u32(static_cast<uint32_t>(events.size()));
                    for (const auto& ev : events) {
                        rep.u32(ev.st);
                        rep.u32(ev.ret);
                        rep.str(ev.nm);
                        rep.str(ev.ex);
                        rep.u32(static_cast<uint32_t>(ev.args.size()));
                        for (const auto& ea : ev.args) {
                            rep.u32(ea.dt);
                            rep.b(ea.by_ref);
                            rep.str(ea.nm);
                            rep.str(ea.ex);
                        }
                    }

                    std::vector<uint32_t> mids;
                    if (dt.m_pnCmdsIndex && dt.m_nCmdCount > 0 &&
                        seh_touch_bytes(dt.m_pnCmdsIndex, static_cast<size_t>(dt.m_nCmdCount) * sizeof(int32_t))) {
                        for (int32_t k = 0; k < dt.m_nCmdCount; ++k) {
                            if (dt.m_pnCmdsIndex[k] >= 0) mids.push_back(static_cast<uint32_t>(dt.m_pnCmdsIndex[k]));
                        }
                    }
                    rep.u32(static_cast<uint32_t>(mids.size()));
                    for (uint32_t m : mids) rep.u32(m);
                }

                // 3. Constants
                const int32_t const_n = (info->m_pLibConst && info->m_nLibConstCount > 0 &&
                                         seh_touch_bytes(info->m_pLibConst,
                                                         static_cast<size_t>(info->m_nLibConstCount) * sizeof(abi::lib_const_info)))
                                        ? info->m_nLibConstCount : 0;
                rep.u32(static_cast<uint32_t>(const_n));
                for (int32_t n = 0; n < const_n; ++n) {
                    const auto& lc = info->m_pLibConst[n];
                    rep.u32((static_cast<uint32_t>(n + 1) << 16u) | static_cast<uint32_t>(lib_slot + 1u));
                    rep.i32(static_cast<int32_t>(lc.m_shtType));
                    uint64_t db_bits = 0;
                    std::memcpy(&db_bits, &lc.m_dbValue, sizeof(db_bits));
                    rep.u32(static_cast<uint32_t>(db_bits & 0xFFFFFFFFull));
                    rep.u32(static_cast<uint32_t>((db_bits >> 32u) & 0xFFFFFFFFull));
                    rep.str((lc.m_shtType == abi::ConstType::Text && lc.m_szText) ? dec(lc.m_szText) : std::string{});
                    rep.str(dec(lc.m_szName));
                    rep.str(dec(lc.m_szEgName));
                    rep.str(dec(lc.m_szExplain));
                }

                // 4. Extension Attribute Schemas (NotifyLib::NasGetAttrSchema = 1040)
                struct WireAttrSchema {
                    std::string name, alias, group, doc, default_value, enum_options, ns;
                    uint32_t target_mask = 0;
                    uint8_t value_kind = 0;
                    uint8_t origin = static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension);
                    uint16_t flags = 0;
                    int32_t hook_cmd_slot = edk::attrs::kNoHookCmdSlot;
                    uint32_t hook_flags = 0;
                };
                std::vector<WireAttrSchema> attr_schemas;
                if (info->m_pfnNotify) {
                    const auto query_attr_table = [&]() -> const edk::attrs::attr_schema_table* {
                        __try {
                            const auto r = info->m_pfnNotify(abi::NotifyLib::NasGetAttrSchema, 0, 0);
                            if (r == 0 || r == abi::Raw(abi::NotifyResult::Err)) return nullptr;
                            return reinterpret_cast<const edk::attrs::attr_schema_table*>(static_cast<uintptr_t>(r));
                        } __except (EXCEPTION_EXECUTE_HANDLER) {
                            return nullptr;
                        }
                    };
                    const auto* tbl = query_attr_table();
                    if (tbl && is_readable_mem_range(tbl, edk::attrs::kAttrSchemaTableV1Size) &&
                        (tbl->abi_version == edk::attrs::kAttrSchemaAbiVersionV1 ||
                         is_readable_mem_range(tbl, sizeof(edk::attrs::attr_schema_table))) &&
                        edk::attrs::is_valid_attr_schema_table(tbl, 512u) &&
                        tbl->items && tbl->count > 0 &&
                        is_readable_mem_range(tbl->items,
                                              static_cast<size_t>(tbl->count) * edk::attrs::attr_schema_item_stride(*tbl))) {
                        const std::string ns = (tbl->namespace_utf8 && tbl->namespace_utf8[0])
                            ? std::string(tbl->namespace_utf8)
                            : dec(info->m_szName);
                        attr_schemas.reserve(tbl->count);
                        for (uint32_t ai = 0; ai < tbl->count; ++ai) {
                            const auto it = edk::attrs::read_attr_schema_item_at(*tbl, ai);
                            if (!it.name_utf8 || !it.name_utf8[0]) continue;
                            WireAttrSchema ws;
                            ws.name = it.name_utf8;
                            if (it.alias_utf8) ws.alias = it.alias_utf8;
                            if (it.group_utf8) ws.group = it.group_utf8;
                            if (it.doc_utf8) ws.doc = it.doc_utf8;
                            if (it.default_value_utf8) ws.default_value = it.default_value_utf8;
                            if (it.enum_options_utf8) ws.enum_options = it.enum_options_utf8;
                            ws.ns = ns;
                            ws.target_mask = it.target_mask;
                            ws.value_kind = it.value_kind;
                            ws.origin = static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension);
                            ws.flags = it.flags;
                            ws.hook_cmd_slot = it.hook_cmd_slot;
                            ws.hook_flags = it.hook_flags;
                            attr_schemas.push_back(std::move(ws));
                        }
                    }
                }
                rep.u32(static_cast<uint32_t>(attr_schemas.size()));
                for (const auto& ws : attr_schemas) {
                    rep.str(ws.name);
                    rep.str(ws.alias);
                    rep.str(ws.group);
                    rep.str(ws.doc);
                    rep.str(ws.default_value);
                    rep.str(ws.enum_options);
                    rep.str(ws.ns);
                    rep.u32(ws.target_mask);
                    rep.u8(ws.value_kind);
                    rep.u8(ws.origin);
                    rep.u16(ws.flags);
                }

                // 5. Extended Target Platform Support Table (NotifyLib::NasGetPlatformTable = 1055)
                if (const auto pt = query_platform_table_safe(info)) {
                    rep.u8(1u);
                    rep.u64(pt->lib_os);
                    rep.u64(pt->default_cmd_os);
                    rep.u64(pt->default_type_os);
                    rep.u32(pt->table_flags);
                    rep.u32(static_cast<uint32_t>(pt->overrides.size()));
                    for (const auto& ov : pt->overrides) {
                        rep.u32(ov.kind);
                        rep.u32(ov.index);
                        rep.u32(ov.mode);
                        rep.u64(ov.os_mask);
                    }
                } else {
                    rep.u8(0u);
                }

                // 6. Extension Attribute Schema Hook Metadata (optional trailing block for backward compatibility)
                rep.u32(static_cast<uint32_t>(attr_schemas.size()));
                for (const auto& ws : attr_schemas) {
                    rep.i32(ws.hook_cmd_slot);
                    rep.u32(ws.hook_flags);
                }

                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
                break;
            }
            case RpcOp::Shutdown: {
                send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), nullptr, 0);
                running = false;
                break;
            }
            default:
                send_error(pipe, hdr.op, hdr.seq, -99, elapsed_us(), "未知 RPC 指令");
                break;
        }
    }

    g_server_state = nullptr;
    state.forms.clear();
    destroy_host_main_proxy_window();
    for (auto& kv : g_extra_libs) {
        if (kv.second.module) ::FreeLibrary(kv.second.module);
    }
    g_extra_libs.clear();
    if (g_core.module) {
        ::FreeLibrary(g_core.module);
        g_core = {};
    }
    cleanup_staged_lib_cwds();
    ::CloseHandle(pipe);
    ::UnmapViewOfFile(shm_base);
    ::CloseHandle(shm);
    ::CoUninitialize();
    return 0;
}
