#include "components.hpp"
#include "arguments.hpp"

#include <atomic>
#include <charconv>
#include <ole2.h>
#include <shellapi.h>

// 静态支持库由易语言链接器直接消费。
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shlwapi.lib")

namespace support_components {
namespace {
namespace native = edroptarget_native;
constexpr UINT all_files = 0xFFFFFFFFu;
// EDK 组件属性回调传入从 0 开始的私有属性索引，而 Unit::props 按完整属性表（含 8 个宿主固定槽位）索引。
constexpr int first_private_property = abi::kHostDesignPropertyCount;
constexpr int private_property_count = 4;

DWORD choose_effect(DWORD allowed) noexcept {
    if (allowed & DROPEFFECT_COPY)
        return DROPEFFECT_COPY;
    if (allowed & DROPEFFECT_LINK)
        return DROPEFFECT_LINK;
    if (allowed & DROPEFFECT_MOVE)
        return DROPEFFECT_MOVE;
    return DROPEFFECT_NONE;
}

struct DropUnit final : native::Unit {
    DropUnit() : Unit({0, 0, 32, 32, std::string{}, TRUE, FALSE, 0, FALSE, FALSE, FALSE, FALSE}) {}
    ~DropUnit() override;

    LPCWSTR window_class() const override { return WC_STATICW; }
    DWORD style() override { return SS_BITMAP; }
    void apply(int property) override;
    void archive(edk::archive_reader* in, edk::archive_writer* out) override;
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    native::Reply message(UINT message, WPARAM, LPARAM) override;

    bool register_window(HWND hwnd, const std::shared_ptr<DropUnit>& self);
    void unregister_window(HWND hwnd);
    bool accepts(HWND hwnd, int event) {
        return ready && !id.design && target == hwnd && event >= 0 && event < private_property_count &&
               num(first_private_property + event) != FALSE;
    }
    void receive(int index, std::string& paths) const;

    HWND target{};
    bool ole_initialized{};
    HBITMAP icon{};
    edk::bytes archive_tail;
};

abi::bool_t EDK_WINAPI get_property(abi::hunit_t hunit, std::int32_t property, abi::unit_property_value* value) {
    if (!value || property < 0 || property >= private_property_count)
        return FALSE;
    auto unit = std::dynamic_pointer_cast<DropUnit>(native::find(native::window_of(hunit)));
    if (!unit)
        return FALSE;
    value->m_bool = unit->num(first_private_property + property) ? TRUE : FALSE;
    return TRUE;
}

abi::bool_t EDK_WINAPI set_property(abi::hunit_t hunit, std::int32_t property, abi::unit_property_value* value, char** tip) {
    if (tip)
        *tip = nullptr;
    if (!value || property < 0 || property >= private_property_count)
        return FALSE;
    if (auto unit = std::dynamic_pointer_cast<DropUnit>(native::find(native::window_of(hunit))))
        unit->num(first_private_property + property) = value->m_bool ? TRUE : FALSE;
    return FALSE; // 已原位更新，无需宿主重建窗口。
}

abi::bool_t EDK_WINAPI property_enabled(abi::hunit_t hunit, std::int32_t property) {
    if (property < 0 || property >= private_property_count)
        return FALSE;
    return std::dynamic_pointer_cast<DropUnit>(native::find(native::window_of(hunit))) ? TRUE : FALSE;
}

// A drag source often offers several versions of one item. Choose one enabled event.
struct Format { CLIPFORMAT code; int event; bool wide; };
const auto& formats() {
    static const Format items[] = {
        {CF_HDROP, 3, false},
        {CLIPFORMAT(RegisterClipboardFormatW(L"UniformResourceLocatorW")), 2, true},
        {CLIPFORMAT(RegisterClipboardFormatW(L"UniformResourceLocator")), 2, false},
        {CLIPFORMAT(RegisterClipboardFormatW(L"HTML Format")), 1, false},
        {CF_UNICODETEXT, 0, true}, {CF_TEXT, 0, false}
    };
    return items;
}
FORMATETC descriptor(Format f) { return {f.code, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; }

std::string_view fragment(std::string_view s) {
    auto offset = [&](std::string_view key) {
        size_t i = s.find(key), v{};
        if (i == s.npos) return s.npos;
        i = s.find_first_not_of(" \t", i + key.size());
        if (i == s.npos) return s.npos;
        auto [tail, ec] = std::from_chars(s.data()+i, s.data()+s.size(), v);
        return ec == std::errc{} && v <= s.size() ? v : s.npos;
    };
    const auto a = offset("StartFragment:"), b = offset("EndFragment:");
    if (a <= b && b != s.npos) return s.substr(a,b-a);
    constexpr std::string_view marker = "<!--StartFragment-->";
    auto start = s.find(marker), end = s.find("<!--EndFragment-->");
    if (start != s.npos && end != s.npos && start+marker.size()<=end)
        return s.substr(start+marker.size(),end-start-marker.size());
    const auto first = offset("StartHTML:"), last = offset("EndHTML:");
    if (first <= last && last != s.npos) return s.substr(first,last-first);
    return s.starts_with("Version:") ? std::string_view{} : s;
}
std::string read_string(HGLOBAL h, Format f) {
    auto n = GlobalSize(h);
    const auto p = GlobalLock(h);
    if (!p) return {};
    struct Unlock { HGLOBAL h; ~Unlock(){GlobalUnlock(h);} } unlock{h};
    if (f.wide) {
        std::wstring_view w(static_cast<wchar_t*>(p), n/sizeof(wchar_t));
        return edk::os::detail::encode_code_page(w.substr(0,w.find(L'\0')), CP_UTF8);
    }
    std::string_view s(static_cast<char*>(p), n);
    s = s.substr(0,s.find('\0'));
    if (f.event==1) return std::string(fragment(s));
    if (s.empty() || s.size()>INT_MAX) return {};
    if (edk::text::validate_utf8(s).valid) return std::string(s);
    int count = MultiByteToWideChar(CP_ACP,0,s.data(),int(s.size()),nullptr,0);
    std::wstring w(count,0);
    if (!count || !MultiByteToWideChar(CP_ACP,0,s.data(),int(s.size()),w.data(),count)) return {};
    return edk::os::detail::encode_code_page(w,CP_UTF8);
}
std::string read_paths(HDROP drop) {
    std::wstring paths;
    const UINT count = DragQueryFileW(drop, all_files, nullptr, 0);
    for (UINT index = 0; index < count; ++index) {
        const UINT length = DragQueryFileW(drop, index, nullptr, 0);
        if (!length)
            return {};
        std::wstring path(static_cast<size_t>(length) + 1, L'\0');
        if (DragQueryFileW(drop, index, path.data(), length + 1) != length)
            return {};
        if (!paths.empty())
            paths += L"\r\n";
        paths.append(path.data(), length);
    }
    return edk::os::detail::encode_code_page(paths, CP_UTF8);
}

class DropTarget final : public IDropTarget {
public:
    DropTarget(const std::shared_ptr<DropUnit>& unit, HWND hwnd) : unit_(unit), hwnd_(hwnd) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (iid != __uuidof(IUnknown) && iid != __uuidof(IDropTarget))
            return E_NOINTERFACE;
        *out = static_cast<IDropTarget*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG remaining = --references_;
        if (!remaining)
            delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* object, DWORD, POINTL, DWORD* effect) override {
        offered_ = 0;
        if (object) for (auto f : formats()) {
            auto format = descriptor(f);
            if (f.code && object->QueryGetData(&format)==S_OK) offered_ |= 1u << f.event;
        }
        return DragOver(0,{},effect);
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD* effect) override {
        if (!effect) return E_POINTER;
        const auto possible = *effect;
        *effect = DROPEFFECT_NONE;
        if (auto unit = unit_.lock()) for (int i=0;i<4;++i)
            if ((offered_ & (1u<<i)) && unit->accepts(hwnd_,i)) {
                *effect = choose_effect(possible);
                break;
            }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override { offered_ = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* object, DWORD, POINTL, DWORD* effect) override {
        if (!effect) return E_POINTER;
        const DWORD chosen = choose_effect(*effect);
        *effect = DROPEFFECT_NONE;
        offered_ = 0;
        auto unit = unit_.lock();
        if (!object || chosen == DROPEFFECT_NONE || !unit) return S_OK;
        // Events can revoke registration and destroy the window synchronously.
        AddRef();
        const std::unique_ptr<DropTarget, decltype(&release)> self(this, release);
        try {
            for (auto f : formats()) {
                if (!f.code || !unit->accepts(hwnd_,f.event)) continue;
                auto format = descriptor(f);
                STGMEDIUM medium{};
                if (FAILED(object->GetData(&format,&medium))) continue;
                std::string data;
                {
                    const std::unique_ptr<STGMEDIUM, decltype(&ReleaseStgMedium)> storage(&medium,ReleaseStgMedium);
                    if (medium.tymed!=TYMED_HGLOBAL || !medium.hGlobal) continue;
                    data = f.event==3 ? read_paths(reinterpret_cast<HDROP>(medium.hGlobal))
                                      : read_string(medium.hGlobal,f);
                }
                if (!data.empty() && unit->accepts(hwnd_,f.event)) {
                    unit->receive(f.event,data);
                    *effect = chosen;
                    break;
                }
            }
        } catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
          catch (...) { return E_FAIL; }
        return S_OK;
    }

private:
    static void release(DropTarget* target) { target->Release(); }
    std::atomic<ULONG> references_{1};
    std::weak_ptr<DropUnit> unit_;
    HWND hwnd_;
    unsigned offered_{};
};

LRESULT CALLBACK target_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    if (message == WM_NCDESTROY)
        reinterpret_cast<DropUnit*>(data)->unregister_window(hwnd);
    return DefSubclassProc(hwnd, message, wp, lp);
}

DropUnit::~DropUnit() {
    unregister_window(target);
    if (ole_initialized)
        OleUninitialize();
    if (icon)
        DeleteObject(icon);
}

void DropUnit::apply(int property) {
    if (property != -1)
        return;
    if (!id.design) {
        ShowWindow(window, SW_HIDE);
        return;
    }
    HMODULE module{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&target_proc), &module);
    icon = static_cast<HBITMAP>(LoadImageW(module, MAKEINTRESOURCEW(2000), IMAGE_BITMAP, 0, 0,
                                          LR_CREATEDIBSECTION));
    if (icon)
        SendMessageW(window, STM_SETIMAGE, IMAGE_BITMAP, reinterpret_cast<LPARAM>(icon));
}

void DropUnit::archive(edk::archive_reader* in, edk::archive_writer* out) {
    if (in) {
        *in >> version;
        fields(in, nullptr, {8, 9, 10, 11});
        if (in->remaining())
            reserved(in, nullptr, in->remaining(), archive_tail);
    } else {
        *out << (version ? version : 1u);
        fields(nullptr, out, {8, 9, 10, 11});
        out->write_raw(archive_tail);
    }
}

native::Reply DropUnit::message(UINT message, WPARAM, LPARAM) {
    if (message == WM_NCDESTROY)
        unregister_window(target);
    return {};
}

bool DropUnit::register_window(HWND hwnd, const std::shared_ptr<DropUnit>& self) {
    if (!ready || id.design || GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId())
        return false;
    if (target == hwnd)
        return true;
    if (!ole_initialized) {
        if (FAILED(OleInitialize(nullptr)))
            return false;
        ole_initialized = true;
    }
    auto* drop = new DropTarget(self, hwnd);
    const HRESULT registered = RegisterDragDrop(hwnd, drop);
    drop->Release();
    if (FAILED(registered))
        return false;
    if (!SetWindowSubclass(hwnd, target_proc, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this))) {
        RevokeDragDrop(hwnd);
        return false;
    }
    unregister_window(target);
    target = hwnd;
    return true;
}

void DropUnit::unregister_window(HWND hwnd) {
    if (!hwnd || hwnd != target)
        return;
    target = nullptr;
    RemoveWindowSubclass(hwnd, target_proc, reinterpret_cast<UINT_PTR>(this));
    RevokeDragDrop(hwnd);
}

void DropUnit::receive(int index, std::string& paths) const {
    abi::event_notify2 event{};
    event.m_dwFormId = id.form;
    event.m_dwUnitId = id.unit;
    event.m_nEventIndex = index;
    event.m_nArgCount = 1;
    event.m_arg[0].m_inf.m_dtDataType = abi::sdt_text;
    event.m_arg[0].m_inf.m_pText = paths.data();
    edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&event));
}

HWND window_arg(const native::Arguments& args) {
    if (!args.has(1))
        return nullptr;
    const auto& value = args.data[1];
    if (value.m_dtDataType == abi::sdt_int_ptr)
        return reinterpret_cast<HWND>(value.m_intptr);
    if (value.m_dtDataType == abi::sdt_ptr)
        return reinterpret_cast<HWND>(value.m_uintptr);
    // easycl 可将 Win64 的平台整数以长整数标签传给支持库。
    if (sizeof(HWND) == sizeof(std::int64_t) && value.m_dtDataType == abi::sdt_int64)
        return reinterpret_cast<HWND>(static_cast<UINT_PTR>(value.m_int64));
    if (sizeof(HWND) == sizeof(std::int64_t) && value.m_dtDataType == abi::sdt_uint64)
        return reinterpret_cast<HWND>(static_cast<UINT_PTR>(value.m_uint64));
    if (value.m_dtDataType == abi::sdt_int || value.m_dtDataType == abi::sdt_uint32)
        return reinterpret_cast<HWND>(static_cast<UINT_PTR>(static_cast<std::uint32_t>(value.m_int)));
    return nullptr;
}
} // namespace

abi::hunit_t EDK_WINAPI Type0::edroptarget_DropTarget_CreateUnit(
    abi::byte_t* propertyData, std::int32_t propertySize, abi::dword_t style, abi::handle_t parent,
    std::uint32_t id, abi::handle_t, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height,
    abi::dword_t formId, abi::dword_t unitId, abi::handle_t, abi::bool_t designMode) {
    return native::create(native::make<DropUnit>, propertyData, propertySize, style, static_cast<HWND>(parent),
                          id, x, y, width, height, formId, unitId, designMode != FALSE);
}

abi::pfn_interface_t EDK_WINAPI Type0::GetInterface(abi::InterfaceId interfaceId) {
    switch (interfaceId) {
    case abi::InterfaceId::PropertyUpdateUi:
        return reinterpret_cast<abi::pfn_interface_t>(&property_enabled);
    case abi::InterfaceId::GetPropertyData:
        return reinterpret_cast<abi::pfn_interface_t>(&get_property);
    case abi::InterfaceId::NotifyPropertyChanged:
        return reinterpret_cast<abi::pfn_interface_t>(&set_property);
    default:
        return native::interface_for(interfaceId, edroptarget_DropTarget_CreateUnit,
                                     reinterpret_cast<abi::pfn_interface_t>(&native::convert_for<DropUnit>));
    }
}

void register_drop_target(abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept {
    abi::mdata_inf discarded{};
    if (!result)
        result = &discarded;
    *result = {};
    result->m_dtDataType = abi::sdt_bool;
    const native::Arguments arguments{args, argc};
    try {
        if (auto unit = arguments.unit<DropUnit>())
            result->m_bool = unit->register_window(window_arg(arguments), unit);
    } catch (const std::bad_alloc&) {
        // 返回假表示注册失败。
    }
}

void unregister_drop_target(abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept {
    if (result)
        *result = {};
    const native::Arguments arguments{args, argc};
    if (auto unit = arguments.unit<DropUnit>())
        unit->unregister_window(window_arg(arguments));
}
} // namespace support_components

extern "C" abi::pfn_interface_t EDK_WINAPI edroptarget_GetInterface_DropTarget(abi::InterfaceId id) {
    return support_components::Type0::GetInterface(id);
}
