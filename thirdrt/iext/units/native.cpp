#include "native.hpp"

namespace iext::units {
namespace {
using State = std::shared_ptr<Unit>;
constexpr UINT_PTR subclass_id = 1;
thread_local bool g_raw_lang_cnv = false;
LRESULT CALLBACK child_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK parent_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

void rebind_parent(HWND hwnd, Unit& state) {
    HWND cur = GetParent(hwnd);
    if (!cur || cur == state.owner || cur == GetDesktopWindow() || !IsWindow(cur)) return;
    const auto key = reinterpret_cast<UINT_PTR>(hwnd);
    if (!SetWindowSubclass(cur, parent_proc, key, 0)) return;
    const HWND old_owner = state.owner;
    const HWND old_notify = state.notify_owner;
    state.owner = cur;
    if (state.reparent(cur)) {
        state.notify_owner = cur;
        if (old_owner && old_owner != cur && IsWindow(old_owner))
            RemoveWindowSubclass(old_owner, parent_proc, key);
        if (old_notify && old_notify != cur && old_notify != old_owner && IsWindow(old_notify))
            RemoveWindowSubclass(old_notify, parent_proc, key);
    } else if (old_owner && old_owner != cur && old_owner != old_notify && IsWindow(old_owner)) {
        RemoveWindowSubclass(old_owner, parent_proc, key);
    }
}

LRESULT CALLBACK parent_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR) {
    auto child = reinterpret_cast<HWND>(key);
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, parent_proc, key);
        if (IsWindow(child)) {
            if (auto state = find(child)) {
                if (state->owner == hwnd) state->owner = nullptr;
                if (state->notify_owner == hwnd) state->notify_owner = nullptr;
            }
        }
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (msg == WM_SIZE) {
        if (IsWindow(child)) {
            if (auto state = find(child)) {
                rebind_parent(child, *state);
                if (state->owner == hwnd) {
                    try {
                        if (auto result = state->parent(msg, wp, lp)) return *result;
                    } catch (const std::exception& e) {
                        edk::host::report_error(e.what());
                    }
                }
            }
        }
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if ((msg == WM_NOTIFY && lp && reinterpret_cast<NMHDR*>(lp)->hwndFrom == child) ||
        (msg == WM_COMMAND && reinterpret_cast<HWND>(lp) == child)) {
        if (IsWindow(child)) {
            if (auto state = find(child)) {
                try {
                    if (auto result = state->parent(msg, wp, lp)) return *result;
                } catch (const std::exception& e) {
                    edk::host::report_error(e.what());
                }
            }
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}
LRESULT CALLBACK child_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    auto slot = reinterpret_cast<State*>(data);
    auto state = *slot;
    if (msg == WM_NCDESTROY) {
        const auto parent_key = reinterpret_cast<UINT_PTR>(hwnd);
        const HWND owner = std::exchange(state->owner, nullptr);
        const HWND notify_owner = std::exchange(state->notify_owner, nullptr);
        if (owner && IsWindow(owner)) RemoveWindowSubclass(owner, parent_proc, parent_key);
        if (notify_owner && notify_owner != owner && IsWindow(notify_owner))
            RemoveWindowSubclass(notify_owner, parent_proc, parent_key);
        RemoveWindowSubclass(hwnd, child_proc, key);
        delete slot;
    } else {
        if (msg != WM_DESTROY) rebind_parent(hwnd, *state);
        try {
            if (auto result = state->message(msg, wp, lp)) return *result;
        } catch (const std::exception& e) {
            edk::host::report_error(e.what());
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}
void load(Unit& state, abi::byte_t* data, int size) {
    if (!size) return;
    if (size < 0 || !data) throw edk::archive_error("组件属性长度无效");
    edk::archive_reader in(edk::bytes_view(data, size));
    state.archive(&in, nullptr);
}
HGLOBAL save(Unit& state, int* size = nullptr) {
    edk::bytes data;
    edk::archive_writer out(data);
    state.archive(nullptr, &out);
    if (data.size() > INT_MAX) return nullptr;
    auto handle = GlobalAlloc(GMEM_MOVEABLE, data.size());
    if (!handle) return nullptr;
    if (void* address = GlobalLock(handle)) {
        memcpy(address, data.data(), data.size());
        GlobalUnlock(handle);
        if (size) *size = static_cast<int>(data.size());
        return handle;
    }
    GlobalFree(handle);
    return nullptr;
}
abi::handle_t EDK_WINAPI save_unit(abi::hunit_t unit) {
    try {
        if (auto s = find(list_view::window_of(unit))) {
            s->snapshot(-1);
            return save(*s);
        }
    } catch (const std::exception&) {
    }
    return nullptr;
}
abi::bool_t EDK_WINAPI enabled(abi::hunit_t unit, int index) {
    auto s = find(list_view::window_of(unit));
    return s && s->enabled(index);
}
abi::bool_t EDK_WINAPI get(abi::hunit_t unit, int index, abi::unit_property_value* v) {
    auto s = find(list_view::window_of(unit));
    if (!s || !v || static_cast<size_t>(index) >= s->props.size()) return FALSE;
    try {
        s->snapshot(index);
        auto& f = s->props[index];
        if (auto n = std::get_if<int>(&f))
            v->m_int = *n;
        else if (auto b = std::get_if<edk::bytes>(&f))
            v->m_data = {b->empty() ? nullptr : &(*b)[0], static_cast<int>(b->size())};
        else
            v->m_szText = std::get<std::string>(f).data();
        return TRUE;
    } catch (const std::exception&) {
        return FALSE;
    }
}
abi::bool_t EDK_WINAPI change(abi::hunit_t unit, int index, abi::unit_property_value* v, char** tip) {
    if (tip) *tip = nullptr;
    auto s = find(list_view::window_of(unit));
    if (!s || !v || static_cast<size_t>(index) >= s->props.size()) return FALSE;
    try {
        auto& f = s->props[index];
        if (auto n = std::get_if<int>(&f))
            *n = v->m_int;
        else if (auto b = std::get_if<edk::bytes>(&f)) {
            auto [ptr, len] = v->m_data;
            if (len < 0 || (len && !ptr)) return FALSE;
            *b = len ? edk::bytes(ptr, ptr + len) : edk::bytes{};
        } else
            std::get<std::string>(f) = v->m_szText ? v->m_szText : "";
        s->apply(index);
    } catch (const std::exception&) {
    }
    return FALSE; // 已原位更新，无需宿主重建窗口。
}
} // namespace

std::shared_ptr<Unit> find(HWND hwnd) {
    DWORD_PTR data{};
    if (hwnd && GetWindowSubclass(hwnd, child_proc, subclass_id, &data)) return *reinterpret_cast<State*>(data);
    return {};
}
Unit::~Unit() {
    if (font) DeleteObject(font);
}
void Unit::restyle(DWORD mask) {
    SetWindowLongW(window, GWL_STYLE, (GetWindowLongW(window, GWL_STYLE) & ~mask) | (style() & mask));
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED);
}
void Unit::set_font(int p) { update_font(window, font, blob(p)); }
bool Unit::fire(int event, std::initializer_list<int> args) const {
    if (id.design) return true;
    abi::event_notify e{};
    e.m_dwFormId = id.form;
    e.m_dwUnitId = id.unit;
    e.m_nEventIndex = event;
    e.m_nArgCount = static_cast<int>(args.size());
    std::copy(args.begin(), args.end(), e.m_nArgValue);
    auto handled = edk::host::notify(abi::NotifySys::NrsEventNotify, abi::NotifyPtr(&e));
    return !(handled && e.m_blHasRetVal && !e.m_nRetVal);
}
void Unit::fields(edk::archive_reader* in, edk::archive_writer* out, std::initializer_list<int> order) {
    for (int p : order) {
        std::visit(
            [&](auto& val) {
                if constexpr (std::is_same_v<std::decay_t<decltype(val)>, std::string>) {
                    if (in) {
                        edk::bytes bytes;
                        *in >> bytes;
                        val.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                        if (!g_raw_lang_cnv) val = normalize_text(val);
                    } else
                        *out << edk::bytes_view(reinterpret_cast<const abi::byte_t*>(val.data()), val.size());
                } else if (in)
                    *in >> val;
                else
                    *out << val;
            },
            props[p]);
    }
}
namespace {
bool is_strict_utf8(std::string_view raw) {
    if (raw.empty()) return true;
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(), static_cast<int>(raw.size()), nullptr, 0) > 0;
}
std::string gbk_to_utf8(std::string_view raw) {
    if (raw.empty()) return {};
    int wlen = MultiByteToWideChar(936, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
    if (wlen <= 0) return std::string(raw);
    std::wstring wide(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(936, 0, raw.data(), static_cast<int>(raw.size()), wide.data(), wlen);
    return edk::os::from_wide(wide);
}
// 检查整组字符串是否看起来像旧版 GBK（只要任意一条非法 UTF-8，或者整组全无 3+ 字节 UTF-8
// 但存在落入 GBK 汉字双字节区间的 2 字节序列——例如 GBK "小学"(D0 A1 D1 A7) 恰好合法为西里尔 UTF-8 "Сѧ"）。
bool batch_looks_gbk(const std::vector<std::string*>& texts) {
    bool has_3plus_utf8 = false;
    bool has_ambiguous_2byte_gbk = false;
    for (const std::string* p : texts) {
        if (!p || p->empty()) continue;
        const std::string_view s = *p;
        bool has_non_ascii = false;
        for (unsigned char c : s) {
            if (c >= 0x80) { has_non_ascii = true; break; }
        }
        if (!has_non_ascii) continue;
        if (!is_strict_utf8(s)) return true;
        for (size_t i = 0; i < s.size();) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < 0x80) {
                ++i;
            } else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
                const unsigned char c2 = static_cast<unsigned char>(s[i + 1]);
                if (c >= 0xC2 && c <= 0xDF && c2 >= 0xA1 && c2 <= 0xBF) has_ambiguous_2byte_gbk = true;
                i += 2;
            } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
                has_3plus_utf8 = true;
                i += 3;
            } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
                has_3plus_utf8 = true;
                i += 4;
            } else {
                return true;
            }
        }
    }
    return !has_3plus_utf8 && has_ambiguous_2byte_gbk;
}
} // namespace
void normalize_text_batch(std::vector<std::string*>& texts) {
    if (g_raw_lang_cnv || texts.empty()) return;
    if (batch_looks_gbk(texts)) {
        for (std::string* p : texts) {
            if (p && !p->empty()) *p = gbk_to_utf8(*p);
        }
    }
}
std::string normalize_text(std::string_view raw) {
    if (raw.empty()) return {};
    std::string tmp(raw);
    std::vector<std::string*> one{&tmp};
    normalize_text_batch(one);
    return tmp;
}
std::string read_string(edk::archive_reader& in) {
    auto probe = in;
    auto tail = probe.read_raw(probe.remaining());
    auto end = std::find(tail.begin(), tail.end(), 0);
    if (end == tail.end()) throw edk::archive_error("组件文本缺少结束符");
    auto data = in.read_raw(end - tail.begin() + 1);
    return std::string(reinterpret_cast<const char*>(data.data()), data.size() - 1);
}
void write_string(edk::archive_writer& out, const std::string& s) {
    out.write_raw({reinterpret_cast<const abi::byte_t*>(s.c_str()), s.size() + 1});
}
void convert_string(std::string& s, abi::pfn_cnv_t fn, intptr_t arg) {
    fn(s.data(), abi::Raw(abi::LangCnvFlag::None), arg);
    s.resize(strlen(s.c_str()));
}
void convert_font(edk::bytes& b, abi::pfn_cnv_t fn, intptr_t arg) {
    if (b.size() != sizeof(LOGFONTA)) return;
    LOGFONTA f{};
    memcpy(&f, b.data(), sizeof(f));
    f.lfFaceName[LF_FACESIZE - 1] = 0;
    fn(f.lfFaceName, abi::Raw(abi::LangCnvFlag::FontName), arg);
    memcpy(&b[0], &f, sizeof(f));
}
abi::handle_t convert(Factory factory, abi::byte_t* data, int* size, abi::pfn_cnv_t fn, intptr_t arg) {
    if (!size || !fn) return nullptr;
    struct Guard {
        bool prev = g_raw_lang_cnv;
        Guard() { g_raw_lang_cnv = true; }
        ~Guard() { g_raw_lang_cnv = prev; }
    } guard;
    try {
        auto s = factory();
        load(*s, data, std::exchange(*size, 0));
        s->convert(fn, arg);
        return save(*s, size);
    } catch (const std::exception&) {
        return nullptr;
    }
}
abi::hunit_t create(Factory factory, abi::byte_t* data, int size, DWORD style, HWND parent, unsigned id, int x, int y,
                    int w, int h, DWORD form, DWORD unit, bool design) {
    try {
        auto s = factory();
        load(*s, data, size);
        s->owner = parent;
        s->notify_owner = parent;
        s->id = {form, unit, TRUE};
        INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_BAR_CLASSES | ICC_TREEVIEW_CLASSES};
        if (!InitCommonControlsEx(&icc)) return 0;
        std::unique_ptr<HWND__, decltype(&DestroyWindow)> window(
            CreateWindowExW(s->ex_style(), s->window_class(), L"", style | s->style() | WS_CHILD, x, y, w, h, parent,
                            reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), GetModuleHandleW(nullptr), nullptr),
            DestroyWindow);
        if (!window) return 0;
        s->window = window.get();
        auto slot = std::make_unique<State>(s);
        if (!SetWindowSubclass(s->window, child_proc, subclass_id, reinterpret_cast<DWORD_PTR>(slot.get()))) return 0;
        slot.release();
        if (!SetWindowSubclass(parent, parent_proc, reinterpret_cast<UINT_PTR>(s->window), 0)) return 0;
        s->apply(-1);
        s->id.design = design;
        auto result = edk::host::notify(abi::NotifySys::NasCreateCwndObjectFromHwnd, abi::NotifyPtr(s->window),
                                        abi::NotifyPtr(&s->id));
        if (!result || result == abi::nr_err) return 0;
        window.release();
        return result;
    } catch (const std::exception&) {
        return 0;
    }
}
abi::pfn_interface_t interface_for(abi::InterfaceId id, Create create_fn, abi::pfn_interface_t cnv) {
    using I = abi::InterfaceId;
    switch (id) {
    case I::DlgInitCustomizeData:
        return reinterpret_cast<abi::pfn_interface_t>(customize_dialog);
    case I::CreateUnit:
        return reinterpret_cast<abi::pfn_interface_t>(create_fn);
    case I::PropertyUpdateUi:
        return reinterpret_cast<abi::pfn_interface_t>(enabled);
    case I::GetAllPropertyData:
        return reinterpret_cast<abi::pfn_interface_t>(save_unit);
    case I::GetPropertyData:
        return reinterpret_cast<abi::pfn_interface_t>(get);
    case I::NotifyPropertyChanged:
        return reinterpret_cast<abi::pfn_interface_t>(change);
    case I::LangCnv:
        return cnv;
    default:
        return nullptr;
    }
}
} // namespace iext::units
