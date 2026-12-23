#include "native.hpp"
#include <array>

namespace THIRDRT_UNIT_NAMESPACE {
namespace {
using State = std::shared_ptr<Unit>;
constexpr UINT_PTR subclass_id = 1;
LRESULT CALLBACK child_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

LRESULT CALLBACK parent_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR) {
    auto child = reinterpret_cast<HWND>(key);
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, parent_proc, key);
    if ((msg == WM_DRAWITEM && lp && reinterpret_cast<DRAWITEMSTRUCT *>(lp)->hwndItem == child) ||
        (msg == WM_NOTIFY && lp && reinterpret_cast<NMHDR *>(lp)->hwndFrom == child) ||
        (msg == WM_COMMAND && reinterpret_cast<HWND>(lp) == child) || msg == WM_SIZE) {
        if (auto state = find(child)) {
            try {
                if (auto result = state->parent(msg, wp, lp))
                    return *result;
            } catch (const std::exception &e) {
                edk::host::report_error(e.what());
            }
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}
LRESULT CALLBACK child_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    auto slot = reinterpret_cast<State *>(data);
    auto state = *slot;
    if (msg == WM_NCDESTROY) {
        state->ready = false;
        state->message(WM_NCDESTROY, wp, lp);
        RemoveWindowSubclass(state->owner, parent_proc, reinterpret_cast<UINT_PTR>(hwnd));
        RemoveWindowSubclass(hwnd, child_proc, key);
        delete slot;
    } else {
        try {
            if (auto result = state->message(msg, wp, lp))
                return *result;
        } catch (const std::exception &e) {
            edk::host::report_error(e.what());
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}
void load(Unit &state, abi::byte_t *data, int size) {
    if (!size)
        return;
    if (size < 0 || !data)
        throw edk::archive_error("组件属性长度无效");
    edk::archive_reader in(edk::bytes_view(data, size));
    state.archive(&in, nullptr);
}
HGLOBAL save(Unit &state, int *size = nullptr) {
    edk::bytes data;
    edk::archive_writer out(data);
    state.archive(nullptr, &out);
    if (data.size() > INT_MAX)
        return nullptr;
    auto handle = GlobalAlloc(GMEM_MOVEABLE, data.size());
    if (!handle)
        return nullptr;
    if (void *address = GlobalLock(handle)) {
        memcpy(address, data.data(), data.size());
        GlobalUnlock(handle);
        if (size)
            *size = static_cast<int>(data.size());
        return handle;
    }
    GlobalFree(handle);
    return nullptr;
}
abi::handle_t EDK_WINAPI save_unit(abi::hunit_t unit) {
    try {
        if (auto s = find(window_of(unit))) {
            return save(*s);
        }
    } catch (const std::exception &) {
    }
    return nullptr;
}
abi::bool_t EDK_WINAPI enabled(abi::hunit_t unit, int index) {
    auto s = find(window_of(unit));
    return s && s->enabled(index);
}
abi::bool_t EDK_WINAPI get(abi::hunit_t unit, int index, abi::unit_property_value *v) {
    auto s = find(window_of(unit));
    if (!s || !v || static_cast<size_t>(index) >= s->props.size())
        return FALSE;
    try {
        s->snapshot(index);
        auto &f = s->props[index];
        if (auto n = std::get_if<int>(&f))
            v->m_int = *n;
        else if (auto d = std::get_if<double>(&f))
            v->m_double = *d;
        else if (auto b = std::get_if<edk::bytes>(&f))
            v->m_data = {b->empty() ? nullptr : &(*b)[0], static_cast<int>(b->size())};
        else
            v->m_szText = std::get<std::string>(f).data();
        return TRUE;
    } catch (const std::exception &) {
        return FALSE;
    }
}
abi::bool_t EDK_WINAPI change(abi::hunit_t unit, int index, abi::unit_property_value *v, char **tip) {
    if (tip)
        *tip = nullptr;
    auto s = find(window_of(unit));
    if (!s || !v || static_cast<size_t>(index) >= s->props.size())
        return FALSE;
    try {
        auto &f = s->props[index];
        if (auto n = std::get_if<int>(&f))
            *n = v->m_int;
        else if (auto d = std::get_if<double>(&f))
            *d = v->m_double;
        else if (auto b = std::get_if<edk::bytes>(&f)) {
            auto [ptr, len] = v->m_data;
            if (len < 0 || (len && !ptr))
                return FALSE;
            *b = len ? edk::bytes(ptr, ptr + len) : edk::bytes{};
        } else
            std::get<std::string>(f) = v->m_szText ? v->m_szText : "";
        s->after_change(index);
        s->apply(index);
    } catch (const std::exception &) {
    }
    return FALSE; // 已原位更新，无需宿主重建窗口。
}
} // namespace

HWND window_of(abi::hunit_t unit) noexcept {
    if (!unit || unit == abi::nr_err)
        return nullptr;
    auto hwnd = edk::host::notify(abi::NotifySys::NasGetHwndOfCwndObject, unit);
    return hwnd == abi::nr_err ? nullptr : reinterpret_cast<HWND>(hwnd);
}
void Unit::archive_version(edk::archive_reader *in, edk::archive_writer *out, unsigned latest) {
    if (in) {
        *in >> version;
        if (version > latest)
            throw edk::archive_error("Unsupported component property version");
    } else {
        *out << version;
    }
}
std::shared_ptr<Unit> find(HWND hwnd) {
    DWORD_PTR data{};
    if (GetWindowSubclass(hwnd, child_proc, subclass_id, &data))
        return *reinterpret_cast<State *>(data);
    return {};
}
Unit::~Unit() {
    if (font)
        DeleteObject(font);
}
void Unit::restyle(DWORD mask) {
    SetWindowLongW(window, GWL_STYLE, (GetWindowLongW(window, GWL_STYLE) & ~mask) | (style() & mask));
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED);
}
void Unit::set_font(int p) {
    update_font(window, font, blob(p));
}
bool Unit::fire(int event, std::initializer_list<int> args) const {
    if (!ready || id.design)
        return true;
    abi::event_notify2 e{};
    e.m_dwFormId = id.form;
    e.m_dwUnitId = id.unit;
    e.m_nEventIndex = event;
    e.m_nArgCount = int(args.size());
    int i = 0;
    for (int value : args) {
        auto &a = e.m_arg[i++].m_inf;
        a.m_int = value;
        a.m_dtDataType = abi::sdt_int;
    }
    auto handled = edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&e));
    return !(handled && e.m_blHasRetVal && !e.m_infRetData.m_bool);
}
void Unit::reserved(edk::archive_reader *in, edk::archive_writer *out, size_t size, edk::bytes &storage) {
    if (in) {
        auto view = in->read_raw(size);
        storage = edk::bytes(view.data(), view.data() + view.size());
    } else if (storage.size() == size)
        out->write_raw(storage);
    else {
        edk::bytes zeros;
        zeros.resize(size, 0);
        out->write_raw(zeros);
    }
}
void Unit::fields(edk::archive_reader *in, edk::archive_writer *out, std::initializer_list<int> order) {
    for (int p : order) {
        std::visit(
            [&](auto &val) {
                if constexpr (std::is_same_v<std::decay_t<decltype(val)>, std::string>) {
                    if (in) {
                        edk::bytes bytes;
                        *in >> bytes;
                        if (bytes.empty())
                            val.clear();
                        else
                            val.assign(reinterpret_cast<const char *>(bytes.data()), bytes.size());
                    } else
                        *out << edk::bytes_view(reinterpret_cast<const abi::byte_t *>(val.data()), val.size());
                } else if (in)
                    *in >> val;
                else
                    *out << val;
            },
            props[p]);
    }
}
void convert_string(std::string &s, abi::pfn_cnv_t fn, intptr_t arg) {
    fn(s.data(), abi::Raw(abi::LangCnvFlag::None), arg);
    s.resize(strlen(s.c_str()));
}
void convert_font(edk::bytes &b, abi::pfn_cnv_t fn, intptr_t arg) {
    if (b.size() != sizeof(LOGFONTA))
        return;
    LOGFONTA f{};
    memcpy(&f, b.data(), sizeof(f));
    std::array<char, LF_FACESIZE + 1> face{};
    std::copy_n(f.lfFaceName, LF_FACESIZE, face.begin());
    auto original = face;
    fn(face.data(), abi::Raw(abi::LangCnvFlag::FontName), arg);
    // 老存档常保留字体名终止符后的填充字节。转换没有改名时，整块原样保留。
    if (face != original) {
        size_t length = strnlen(face.data(), LF_FACESIZE - 1);
        std::copy_n(face.data(), length, f.lfFaceName);
        f.lfFaceName[length] = 0;
        memcpy(&b[0], &f, sizeof(f));
    }
}
abi::handle_t convert(Factory factory, abi::byte_t *data, int *size, abi::pfn_cnv_t fn, intptr_t arg) {
    if (!size || !fn)
        return nullptr;
    try {
        auto s = factory();
        load(*s, data, std::exchange(*size, 0));
        s->convert(fn, arg);
        return save(*s, size);
    } catch (const std::exception &) {
        return nullptr;
    }
}
abi::hunit_t create(Factory factory, abi::byte_t *data, int size, DWORD style, HWND parent, unsigned id, int x,
                    int y, int w, int h, DWORD form, DWORD unit, bool design) {
    try {
        auto s = factory();
        load(*s, data, size);
        s->owner = parent;
        s->id = {form, unit, design};
        INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_WIN95_CLASSES};
        if (!InitCommonControlsEx(&icc))
            return 0;
        std::unique_ptr<HWND__, decltype(&DestroyWindow)> window(
            CreateWindowExW(s->ex_style(), s->window_class(), L"", style | s->style() | WS_CHILD, x, y, w, h,
                            parent, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), GetModuleHandleW(nullptr),
                            nullptr),
            DestroyWindow);
        if (!window)
            return 0;
        s->window = window.get();
        auto slot = std::make_unique<State>(s);
        if (!SetWindowSubclass(s->window, child_proc, subclass_id, reinterpret_cast<DWORD_PTR>(slot.get())))
            return 0;
        slot.release();
        if (!SetWindowSubclass(parent, parent_proc, reinterpret_cast<UINT_PTR>(s->window), 0))
            return 0;
        s->apply(-1);
        s->ready = true;
        auto result = edk::host::notify(abi::NotifySys::NasCreateCwndObjectFromHwnd, abi::NotifyPtr(s->window),
                                        abi::NotifyPtr(&s->id));
        if (!result || result == abi::nr_err)
            return 0;
        window.release();
        return result;
    } catch (const std::exception &) {
        return 0;
    }
}
abi::pfn_interface_t interface_for(abi::InterfaceId id, Create create_fn, abi::pfn_interface_t cnv) {
    using I = abi::InterfaceId;
    switch (id) {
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
} // namespace THIRDRT_UNIT_NAMESPACE
