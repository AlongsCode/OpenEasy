#include "../components.hpp"
#include "viewer.hpp"

#include <filesystem>
#include <shlwapi.h>

#pragma comment(lib, "shlwapi")
#pragma comment(lib, "version")

namespace htmlview {
namespace {

enum Property {
    FontSize, Offline, Silent, Url, StatusText, Title, PreviewInDesignMode
};

std::wstring navigation_uri(std::wstring address) {
    if (address.empty()) return {};
    const bool windows_path = (address.size() > 1 && address[1] == L':') || address.front() == L'\\';
    if (!windows_path && PathIsURLW(address.c_str())) return address;

    std::error_code ignored;
    const std::filesystem::path path(address);
    const auto extension = path.extension().wstring();
    const bool local_file = windows_path || std::filesystem::is_regular_file(path, ignored)
        || _wcsicmp(extension.c_str(), L".htm") == 0
        || _wcsicmp(extension.c_str(), L".html") == 0
        || _wcsicmp(extension.c_str(), L".xhtml") == 0;
    if (local_file) {
        address = std::filesystem::absolute(path, ignored).wstring();
        if (ignored) return {};
    }

    const auto transform = [&](wchar_t* buffer, DWORD* size) {
        if (local_file) return UrlCreateFromPathW(address.c_str(), buffer, size, 0);
        return UrlApplySchemeW(address.c_str(), buffer, size, URL_APPLY_GUESSSCHEME | URL_APPLY_DEFAULT);
    };
    std::wstring uri(512, L'\0');
    DWORD size = static_cast<DWORD>(uri.size());
    HRESULT status = transform(uri.data(), &size);
    if (status == E_POINTER && size > uri.size()) {
        uri.resize(size);
        status = transform(uri.data(), &size);
    }
    if (FAILED(status)) return {};
    uri.resize(size);
    return uri;
}

class EventText {
public:
    EventText(std::optional<std::string>& current, std::optional<std::string> text)
        : current_(current), previous_(std::exchange(current, std::move(text))) {}
    ~EventText() { current_ = std::move(previous_); }

private:
    std::optional<std::string>& current_;
    std::optional<std::string> previous_;
};

} // namespace

HtmlViewer::HtmlViewer()
    : Unit({2, 0, 0, std::string{}, std::string{}, std::string{}, 0}),
      browser([this](const BrowserNotice& notice) {
          // 事件子程序可以释放组件，通知返回前保留 HWND 对应的状态。
          auto self = std::static_pointer_cast<HtmlViewer>(find(window));
          return !self || self->browser_event(notice);
      }) {}

bool HtmlViewer::preview_enabled() {
    return !id.design || num(PreviewInDesignMode) != 0;
}

bool HtmlViewer::navigate(std::string_view address, std::string_view target, bool post,
                          std::string_view headers, std::vector<unsigned char> body) {
    auto uri = navigation_uri(edk::os::to_wide(address));
    return !uri.empty() && browser.navigate(std::move(uri), edk::os::to_wide(target), post,
                                           edk::os::to_wide(headers), std::move(body));
}

void HtmlViewer::activate(std::string_view url) {
    if (!preview_enabled()) {
        if (started_) browser.close();
        started_ = false;
        SetWindowTextW(window, edk::os::to_wide(url).c_str());
        return;
    }

    SetWindowTextW(window, L"");
    if (!started_) {
        started_ = true;
        browser.configure(saved_.font_size, saved_.offline != 0, saved_.silent != 0);
        browser.start(window);
    }
    if (!url.empty()) navigate(url);
}

void HtmlViewer::apply(int property) {
    switch (property) {
    case -1:
        activate(saved_.url);
        break;
    case FontSize:
        saved_.font_size = num(FontSize) = std::clamp(num(FontSize), 0, 4);
        browser.configure(saved_.font_size, saved_.offline != 0, saved_.silent != 0);
        break;
    case Offline:
        saved_.offline = num(Offline);
        browser.configure(saved_.font_size, saved_.offline != 0, saved_.silent != 0);
        break;
    case Silent:
        saved_.silent = num(Silent);
        browser.configure(saved_.font_size, saved_.offline != 0, saved_.silent != 0);
        break;
    case Url:
        saved_.url = str(Url);
        activate(saved_.url);
        break;
    case PreviewInDesignMode:
        if (id.design) activate(saved_.url);
        break;
    default:
        break;
    }
}

void HtmlViewer::snapshot(int property) {
    switch (property) {
    case Url:
        if (!id.design) {
            if (event_location_) saved_.url = *event_location_;
            else if (!location_.empty()) saved_.url = location_;
        }
        str(Url) = saved_.url;
        break;
    case StatusText:
        str(StatusText) = event_status_.value_or(status_);
        break;
    case Title:
        str(Title) = caption_;
        break;
    case PreviewInDesignMode:
        if (!id.design) num(PreviewInDesignMode) = 0;
        break;
    default:
        break;
    }
}

void HtmlViewer::archive(edk::archive_reader* reader, edk::archive_writer* writer) {
    if (reader) {
        load_properties(*reader, saved_);
        num(FontSize) = saved_.font_size;
        num(Offline) = saved_.offline;
        num(Silent) = saved_.silent;
        str(Url) = saved_.url;
        num(PreviewInDesignMode) = 0;
    } else {
        save_properties(*writer, saved_);
    }
}

bool HtmlViewer::browser_event(const BrowserNotice& notice) {
    using enum Event;
    if (notice.event == Failure) {
        SetWindowTextW(window, L"WebView2 初始化失败，请检查 WebView2 Runtime。");
        return true;
    }
    const auto text = edk::os::from_wide(notice.text);
    if (notice.event == Navigated || notice.event == Ready) location_ = text;
    if (notice.event == StatusChanged) status_ = text;
    if (notice.event == TitleChanged) caption_ = text;
    if (!ready || id.design) return true;

    const bool exposes_address = notice.event == BeforeNavigate || notice.event == Navigated || notice.event == Ready;
    EventText active_location(event_location_, exposes_address ? std::optional(text) : std::nullopt);
    EventText active_status(event_status_, notice.event == NewWindow ? std::optional(text) : std::nullopt);
    abi::event_notify event{};
    event.m_dwFormId = id.form;
    event.m_dwUnitId = id.unit;
    event.m_nEventIndex = static_cast<int>(notice.event);
    if (notice.event == Progress) {
        event.m_nArgCount = 1;
        event.m_nArgValue[0] = notice.first;
    } else if (notice.event == CommandStateChanged) {
        event.m_nArgCount = 2;
        event.m_nArgValue[0] = notice.first;
        event.m_nArgValue[1] = notice.second;
    }
    const auto handled = edk::host::notify(abi::NotifySys::NrsEventNotify, abi::NotifyPtr(&event));
    const bool cancelable = notice.event == BeforeNavigate || notice.event == NewWindow;
    return !(cancelable && handled && handled != abi::nr_err && event.m_blHasRetVal && !event.m_nRetVal);
}

Reply HtmlViewer::message(UINT message, WPARAM wp, LPARAM) {
    switch (message) {
    case WM_SIZE: browser.resize(); break;
    case WM_SHOWWINDOW: browser.set_visible(wp != 0); break;
    case WM_SETFOCUS: browser.focus(); break;
    case WM_NCDESTROY: browser.close(); break;
    default: break;
    }
    return {};
}

} // namespace htmlview

abi::hunit_t EDK_WINAPI support_components::HtmlViewerControl::HtmlView_HtmlViewer_CreateUnit(
    abi::byte_t* data, std::int32_t size, abi::dword_t style, abi::handle_t parent,
    std::uint32_t id, abi::handle_t, std::int32_t x, std::int32_t y, std::int32_t width,
    std::int32_t height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return htmlview::create(htmlview::make<htmlview::HtmlViewer>, data, size, style,
        static_cast<HWND>(parent), id, x, y, width, height, form, unit, design);
}

abi::pfn_interface_t EDK_WINAPI support_components::HtmlViewerControl::GetInterface(abi::InterfaceId id) {
    using I = abi::InterfaceId;
    switch (id) {
    case I::CreateUnit:
    case I::NotifyPropertyChanged:
    case I::GetAllPropertyData:
    case I::GetPropertyData:
        return htmlview::interface_for(id, &HtmlView_HtmlViewer_CreateUnit, nullptr);
    default:
        return nullptr;
    }
}

extern "C" abi::pfn_interface_t EDK_WINAPI htmlview_GetInterface_HtmlViewer(abi::InterfaceId id) {
    return support_components::HtmlViewerControl::GetInterface(id);
}

extern "C" abi::pfn_interface_t EDK_WINAPI HtmlView_GetInterface_HtmlViewer(abi::InterfaceId id) {
    return htmlview_GetInterface_HtmlViewer(id);
}
