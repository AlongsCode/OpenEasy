#include "editor.hpp"
#include "../components.hpp"

#include <windowsx.h>
#include <array>
#include <limits>
#include <mutex>
#include <unordered_map>

#ifdef __E_STATIC_LIB
#pragma comment(lib, "imm32")
#pragma comment(lib, "ole32")
#pragma comment(lib, "uuid")
#pragma comment(lib, "comctl32")
#endif

bool Scintilla_RegisterClasses(void *);
bool Scintilla_ReleaseResources();

namespace codestyleedit {
namespace {

enum Property {
    ReadOnly, Scroll, WhiteSpace, WhiteSpaceFore, WhiteSpaceBack, Cursor, EolMode, ViewEol,
    SelFore, SelBack, CaretFore, CaretLineVisible, CaretLineBack, CaretPeriod,
    CaretWidth, CodePage, IndentationGuides, WrapMode, PropertyCount
};

enum class Event : int {
    UpdateUi, NewCharacter, SavePointReached, SavePointLeft, ModifyReadOnly, MarginClick,
    Painted, UserListSelection, CallTipClick, AutoCompleteSelection
};

// Scintilla 的私有窗口通知按原版定义映射到宿主内置事件。
enum NativeEvent : unsigned {
    WideStringAdded = 3000, MouseFirst = 3006, MouseLast = 3011,
    FocusSet = 3012, FocusLost, KeyDown, KeyUp, BeforeCharacter, MouseWheel
};

struct Backend {
    HINSTANCE module{};
    bool ready{};
    Backend() {
        static const char module_anchor{};
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR>(&module_anchor), &module))
            ready = Scintilla_RegisterClasses(module);
    }
    ~Backend() {
        if (ready) Scintilla_ReleaseResources();
    }
};

const Backend &backend() {
    static const Backend instance;
    return instance;
}

int modifiers() {
    return (GetKeyState(VK_CONTROL) < 0 ? 1 : 0) | (GetKeyState(VK_SHIFT) < 0 ? 2 : 0) |
           (GetKeyState(VK_MENU) < 0 ? 4 : 0);
}

struct Documents {
    std::mutex mutex;
    std::unordered_map<std::int32_t, LPARAM> by_id;
    std::int32_t next{};
};

Documents &documents() {
    static Documents directory;
    return directory;
}

std::string project_text(std::wstring_view text) {
    return edk::os::from_wide(std::wstring(text));
}

std::string character_text(unsigned code, unsigned codepage) {
    if (!code) return {};
    if (codepage != SC_CP_UTF8) {
        if (code <= 0xff) return std::string(1, static_cast<char>(code));
        return {static_cast<char>((code >> 8) & 0xff), static_cast<char>(code & 0xff)};
    }
    if (code < 0x10000) {
        const wchar_t value = static_cast<wchar_t>(code);
        return project_text(std::wstring_view(&value, 1));
    }
    code -= 0x10000;
    const wchar_t units[]{static_cast<wchar_t>(0xd800 + (code >> 10)),
                          static_cast<wchar_t>(0xdc00 + (code & 0x3ff))};
    return project_text(std::wstring_view(units, 2));
}

abi::bool_t EDK_WINAPI get_property(abi::hunit_t unit, int index, abi::unit_property_value *value) {
    if (index != CodePage) {
        auto getter = reinterpret_cast<abi::pfn_get_property_data_t>(
            interface_for(abi::InterfaceId::GetPropertyData, nullptr, nullptr));
        return getter(unit, index, value);
    }
    if (!value) return FALSE;
    const auto editor = std::static_pointer_cast<Editor>(find(window_of(unit)));
    if (!editor) return FALSE;
    value->m_int = editor->send(SCI_GETCODEPAGE) == SC_CP_UTF8;
    return TRUE;
}

abi::bool_t EDK_WINAPI needs_key(abi::hunit_t unit, abi::word_t key) {
    return unit && (key == VK_RETURN || key == VK_TAB);
}

} // namespace

std::int32_t document_id(LRESULT doc) {
    if (!doc) return 0;
    if constexpr (sizeof(void *) == 4)
        return static_cast<std::int32_t>(doc);
    else {
        auto &table = documents();
        const std::lock_guard lock(table.mutex);
        for (const auto &[id, pointer] : table.by_id)
            if (pointer == doc) return id;
        if (table.next == INT_MAX) return 0;
        const auto id = ++table.next;
        table.by_id.emplace(id, doc);
        return id;
    }
}

LPARAM document_pointer(std::int32_t id) {
    if constexpr (sizeof(void *) == 4)
        return id;
    else {
        auto &table = documents();
        const std::lock_guard lock(table.mutex);
        const auto item = table.by_id.find(id);
        return item == table.by_id.end() ? 0 : item->second;
    }
}

void forget_document(void *pointer) noexcept {
    if constexpr (sizeof(void *) == 8) {
        auto &table = documents();
        const std::lock_guard lock(table.mutex);
        std::erase_if(table.by_id, [pointer](const auto &entry) {
            return entry.second == reinterpret_cast<LPARAM>(pointer);
        });
    }
}

std::int32_t utf8_length(const char *text) {
    if (!text || !*text) return 0;
    const std::string_view view(text);
    if (edk::text::validate_utf8(view).valid)
        return static_cast<std::int32_t>(view.size());
    const auto locale = MAKELCID(LOWORD(GetKeyboardLayout(0)), SORT_DEFAULT);
    wchar_t name[8]{};
    const UINT cp = GetLocaleInfoW(locale, LOCALE_IDEFAULTANSICODEPAGE, name, int(std::size(name)))
        ? static_cast<UINT>(wcstoul(name, nullptr, 10)) : GetACP();
    const auto count = MultiByteToWideChar(cp, 0, text, -1, nullptr, 0);
    if (!count) return 0;
    std::wstring wide(count, L'\0');
    MultiByteToWideChar(cp, 0, text, -1, wide.data(), count);
    return WideCharToMultiByte(CP_UTF8, 0, wide.data(), count, nullptr, 0, nullptr, nullptr) - 1;
}

Editor::Editor() : Unit({0, 0, 0, 0, 0xffffff, 0, 0, 0, 0xffffff, 0x800000, 0, 0,
                         0xffffff, -1, -1, -1, 0, 0}) {
    version = 1;
}

void Editor::archive(edk::archive_reader *in, edk::archive_writer *out) {
    // CPICodeStyleEdit v1 为版本号和连续十八项 32 位属性。
    archive_version(in, out, 1);
    if (in && version == 0) return;
    for (auto &property : props) {
        auto &value = std::get<int>(property);
        if (in) *in >> value;
        else *out << value;
    }
}

void Editor::after_change(int property) {
    auto &value = num(property);
    switch (property) {
    case Scroll:
    case CaretWidth:
        if (value < 0 || value > 3) value = 0;
        break;
    case WhiteSpace:
    case EolMode:
        if (value < 0 || value > 2) value = 0;
        break;
    case Cursor:
        if (value < 0 || value > 1) value = 0;
        break;
    case CaretPeriod:
        if (value < 0) value = 0;
        break;
    case CodePage:
        value = value ? SC_CP_UTF8 : 0;
        break;
    }
}

void Editor::snapshot(int property) {
    if (!editor) return;
    constexpr std::array<UINT, PropertyCount> queries{
        0, 0, 0, 0, 0, 0, 0, SCI_GETVIEWEOL, 0, 0, SCI_GETCARETFORE, SCI_GETCARETLINEVISIBLE,
        SCI_GETCARETLINEBACK, SCI_GETCARETPERIOD, SCI_GETCARETWIDTH, 0, SCI_GETINDENTATIONGUIDES, SCI_GETWRAPMODE
    };
    if (const auto message = queries[property])
        num(property) = static_cast<int>(send(message));
}

bool Editor::enabled(int property) {
    return property != CaretLineBack || send(SCI_GETCARETLINEVISIBLE);
}

void Editor::resize() const {
    RECT bounds{};
    GetClientRect(window, &bounds);
    if (editor) MoveWindow(editor, 0, 0, bounds.right, bounds.bottom, TRUE);
}

void Editor::apply(int property) {
    if (property < 0) {
        const auto &engine = backend();
        if (!engine.ready) throw std::runtime_error("无法注册 Scintilla 窗口");
        editor = CreateWindowExW(0, L"ThirdrtCodeStyleScintilla", L"", WS_CHILD | WS_VISIBLE |
            WS_CLIPCHILDREN | WS_HSCROLL | WS_VSCROLL, 0, 0, 0, 0, window, nullptr, engine.module, nullptr);
        if (!editor) throw std::runtime_error("无法创建 Scintilla 窗口");
        resize();
        send(SCI_SETMARGINWIDTHN, 1, 0);
        if (num(CaretPeriod) == -1) num(CaretPeriod) = static_cast<int>(send(SCI_GETCARETPERIOD));
        if (num(CaretWidth) == -1) num(CaretWidth) = static_cast<int>(send(SCI_GETCARETWIDTH));
        if (num(CodePage) == -1) num(CodePage) = static_cast<int>(send(SCI_GETCODEPAGE));
        for (int p = 0; p < PropertyCount; ++p) apply(p);
        return;
    }

    constexpr std::array<UINT, PropertyCount> setters{
        SCI_SETREADONLY, 0, SCI_SETVIEWWS, SCI_SETWHITESPACEFORE, SCI_SETWHITESPACEBACK,
        SCI_SETCURSOR, SCI_SETEOLMODE, SCI_SETVIEWEOL, SCI_SETSELFORE, SCI_SETSELBACK, SCI_SETCARETFORE,
        SCI_SETCARETLINEVISIBLE, SCI_SETCARETLINEBACK, SCI_SETCARETPERIOD, SCI_SETCARETWIDTH,
        SCI_SETCODEPAGE, SCI_SETINDENTATIONGUIDES, SCI_SETWRAPMODE
    };
    const int value = num(property);
    if (property == Scroll) {
        send(SCI_SETHSCROLLBAR, (value & 1) != 0);
        send(SCI_SETVSCROLLBAR, (value & 2) != 0);
    } else if (property == WhiteSpaceFore || property == WhiteSpaceBack || property == SelFore || property == SelBack) {
        send(setters[property], TRUE, value);
    } else if (property == Cursor) {
        send(SCI_SETCURSOR, value ? SC_CURSORWAIT : SC_CURSORNORMAL);
    } else {
        send(setters[property], value);
    }
}

LRESULT Editor::dispatch_event(int event, std::initializer_list<int> args, char **value, LRESULT fallback) const {
    if (!ready || id.design) return fallback;
    abi::event_notify2 notification{};
    notification.m_dwFormId = id.form;
    notification.m_dwUnitId = id.unit;
    notification.m_nEventIndex = event;
    for (const auto arg : args) {
        auto &slot = notification.m_arg[notification.m_nArgCount++].m_inf;
        slot.m_dtDataType = abi::sdt_int;
        slot.m_int = arg;
    }
    if (value) {
        auto &slot = notification.m_arg[notification.m_nArgCount++];
        slot.m_dwState = abi::EventArgValueFlag::IsPointer;
        slot.m_inf.m_dtDataType = abi::sdt_text;
        slot.m_inf.m_ppText = value;
    }
    auto handled = edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&notification));
    return handled && notification.m_blHasRetVal ? notification.m_infRetData.m_int : fallback;
}

Reply Editor::on_notify(const SCNotification &event) const {
    const auto simple = [this](Event which) { dispatch_event(static_cast<int>(which)); };
    const auto text_event = [this](Event which, std::string_view text, std::initializer_list<int> args = {}) {
        char *from_host = edk::host::clone_text(text);
        dispatch_event(static_cast<int>(which), args, &from_host);
        edk::host::free(from_host);
    };
    switch (event.nmhdr.code) {
    case SCN_UPDATEUI: simple(Event::UpdateUi); break;
    case SCN_CHARADDED:
        text_event(Event::NewCharacter, character_text(event.ch, static_cast<unsigned>(send(SCI_GETCODEPAGE))));
        break;
    case SCN_SAVEPOINTREACHED: simple(Event::SavePointReached); break;
    case SCN_SAVEPOINTLEFT: simple(Event::SavePointLeft); break;
    case SCN_MODIFYATTEMPTRO: simple(Event::ModifyReadOnly); break;
    case SCN_MARGINCLICK: dispatch_event(static_cast<int>(Event::MarginClick), {7, event.position, event.margin}); break;
    case SCN_PAINTED: simple(Event::Painted); break;
    case SCN_USERLISTSELECTION: text_event(Event::UserListSelection, event.text ? event.text : "",
                                         {static_cast<int>(event.wParam)}); break;
    case SCN_CALLTIPCLICK: dispatch_event(static_cast<int>(Event::CallTipClick), {event.position}); break;
    case SCN_AUTOCSELECTION: text_event(Event::AutoCompleteSelection, event.text ? event.text : "",
                                      {static_cast<int>(event.lParam)}); break;
    case WideStringAdded:
        if (event.wParam && event.length > 0) {
            auto *input = reinterpret_cast<const wchar_t *>(event.wParam);
            text_event(Event::NewCharacter, project_text({input, static_cast<size_t>(event.length)}));
        }
        break;
    case MouseFirst: case MouseFirst + 1: case MouseFirst + 2:
    case MouseFirst + 3: case MouseFirst + 4: case MouseLast: {
        const int mods = ((event.wParam & MK_CONTROL) ? 1 : 0) | ((event.wParam & MK_SHIFT) ? 2 : 0)
                       | ((GetKeyState(VK_MENU) < 0) ? 4 : 0);
        return dispatch_event(3005 - static_cast<int>(event.nmhdr.code),
            {GET_X_LPARAM(event.lParam), GET_Y_LPARAM(event.lParam), mods});
    }
    case FocusSet: case FocusLost:
        dispatch_event(3005 - static_cast<int>(event.nmhdr.code));
        break;
    case KeyDown: case KeyUp:
        return dispatch_event(3005 - static_cast<int>(event.nmhdr.code),
                              {static_cast<int>(event.wParam), modifiers()});
    case BeforeCharacter:
        return dispatch_event(-11, {static_cast<int>(event.wParam)}, nullptr,
                              static_cast<LRESULT>(event.wParam));
    case MouseWheel:
        return dispatch_event(-12, {GET_WHEEL_DELTA_WPARAM(event.lParam), modifiers()});
    default:
        break;
    }
    return {};
}

Reply Editor::message(UINT message, WPARAM, LPARAM lp) {
    if (message == WM_SIZE) resize();
    if (message == WM_SETFOCUS && editor) SetFocus(editor);
    if (message == WM_NOTIFY && lp) {
        const auto &notice = *reinterpret_cast<const SCNotification *>(lp);
        if (notice.nmhdr.hwndFrom == editor) return on_notify(notice);
    }
    return {};
}
} // namespace codestyleedit

extern "C" void codestyle_editor_document_destroyed(void *document) noexcept {
    codestyleedit::forget_document(document);
}

abi::hunit_t EDK_WINAPI support_components::CodeStyleEditControl::CodeStyleEdit_CodeStyleEdit_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return codestyleedit::create(codestyleedit::make<codestyleedit::Editor>, data, size, style,
        static_cast<HWND>(parent), id, x, y, width, height, form, unit, design);
}

extern "C" abi::pfn_interface_t EDK_WINAPI codestyleedit_GetInterface_CodeStyleEdit(abi::InterfaceId id) {
    if (id == abi::InterfaceId::IsNeedThisKey)
        return reinterpret_cast<abi::pfn_interface_t>(&codestyleedit::needs_key);
    if (id == abi::InterfaceId::GetPropertyData)
        return reinterpret_cast<abi::pfn_interface_t>(&codestyleedit::get_property);
    return codestyleedit::interface_for(id, &support_components::CodeStyleEditControl::CodeStyleEdit_CodeStyleEdit_CreateUnit, nullptr);
}

extern "C" abi::pfn_interface_t EDK_WINAPI CodeStyleEdit_GetInterface_CodeStyleEdit(abi::InterfaceId id) {
    return codestyleedit_GetInterface_CodeStyleEdit(id);
}

abi::pfn_interface_t EDK_WINAPI support_components::CodeStyleEditControl::GetInterface(abi::InterfaceId id) {
    return codestyleedit_GetInterface_CodeStyleEdit(id);
}
