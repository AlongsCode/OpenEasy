#include "browser.hpp"

#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <WebView2.h>
#include <wrl.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <utility>

#pragma comment(lib, "ole32")
#pragma comment(lib, "shell32")
#pragma comment(lib, "shlwapi")

namespace htmlview {
namespace {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

struct TaskMemory {
    void operator()(wchar_t* value) const noexcept { CoTaskMemFree(value); }
};
using TaskString = std::unique_ptr<wchar_t, TaskMemory>;

template<class Get>
std::wstring read_text(Get&& get) {
    LPWSTR text = nullptr;
    const auto result = get(&text);
    TaskString buffer(text);
    return SUCCEEDED(result) && buffer ? std::wstring(buffer.get()) : std::wstring{};
}

struct Apartment {
    Apartment() noexcept : status(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
    ~Apartment() {
        if (SUCCEEDED(status))
            CoUninitialize();
    }
    HRESULT status;
};

std::wstring user_data_folder() {
    wchar_t local[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, local)))
        return {};
    std::wstring exe(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    if (!length || length == exe.size())
        return {};
    exe.resize(length);
    const auto identity = std::hash<std::wstring_view>{}(exe);
    const auto folder = std::filesystem::path(local) / L"EasyToolchain" / L"HtmlView" / std::to_wstring(identity);
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    return error ? std::wstring{} : folder.native();
}

struct Request {
    std::wstring url;
    std::wstring target;
    bool post;
    std::wstring headers;
    std::vector<unsigned char> body;
};

std::wstring js_string(std::wstring_view input) {
    std::wstring result = L"\"";
    constexpr wchar_t hex[] = L"0123456789abcdef";
    for (wchar_t c : input) {
        if (c == L'"' || c == L'\\') {
            result += L'\\';
            result += c;
        } else if (c < 0x20 || c == 0x2028 || c == 0x2029) {
            result += L"\\u";
            for (int shift = 12; shift >= 0; shift -= 4)
                result += hex[(static_cast<unsigned>(c) >> shift) & 15];
        } else {
            result += c;
        }
    }
    result += L'"';
    return result;
}

bool top_level(std::wstring_view target) {
    return target.empty() || CompareStringOrdinal(target.data(), static_cast<int>(target.size()),
        L"_self", -1, TRUE) == CSTR_EQUAL || CompareStringOrdinal(target.data(),
        static_cast<int>(target.size()), L"_top", -1, TRUE) == CSTR_EQUAL ||
        CompareStringOrdinal(target.data(), static_cast<int>(target.size()),
        L"_parent", -1, TRUE) == CSTR_EQUAL;
}

} // namespace

struct Browser::State : std::enable_shared_from_this<State> {
    explicit State(Notify notify) : notify(std::move(notify)) {}

    bool alive(std::uint64_t epoch) const noexcept {
        return generation == epoch && parent && IsWindow(parent);
    }

    bool emit(Event type, std::wstring_view text = {}, int first = 0, int second = 0) const noexcept {
        if (!notify || !parent || !IsWindow(parent))
            return false;
        try {
            return notify({type, text, first, second});
        } catch (...) {
            return false;
        }
    }

    void failed(HRESULT result) {
        error = result;
        initializing = false;
        loading = false;
        document_ready = false;
        pending.reset();
        emit(Event::Failure, {}, static_cast<int>(result));
    }

    void apply_settings() {
        if (!view)
            return;
        constexpr std::array zoom{0.75, 0.90, 1.0, 1.15, 1.35};
        if (controller)
            controller->put_ZoomFactor(zoom[static_cast<std::size_t>(std::clamp(font_size, 0, 4))]);
        ComPtr<ICoreWebView2Settings> settings;
        if (SUCCEEDED(view->get_Settings(&settings))) {
            settings->put_AreDefaultScriptDialogsEnabled(!silent);
            settings->put_IsStatusBarEnabled(TRUE);
        }
        configure_network();
    }

    void configure_network() {
        if (!view || changing_network || applied_offline == offline)
            return;
        const auto requested = offline;
        changing_network = true;
        const auto epoch = generation;
        const HRESULT result = view->CallDevToolsProtocolMethod(
            L"Network.emulateNetworkConditions",
            requested ? L"{\"offline\":true,\"latency\":0,\"downloadThroughput\":-1,\"uploadThroughput\":-1}"
                      : L"{\"offline\":false,\"latency\":0,\"downloadThroughput\":-1,\"uploadThroughput\":-1}",
            Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
                [weak = weak_from_this(), requested, epoch](HRESULT hr, LPCWSTR) noexcept -> HRESULT {
                    const auto state = weak.lock();
                    if (!state || !state->alive(epoch))
                        return S_OK;
                    state->changing_network = false;
                    if (FAILED(hr)) {
                        state->error = hr;
                        state->pending.reset();
                        return S_OK;
                    }
                    state->applied_offline = requested;
                    state->configure_network();
                    state->flush();
                    return S_OK;
                }).Get());
        if (FAILED(result)) {
            changing_network = false;
            error = result;
            pending.reset();
        }
    }

    void resize() const {
        if (controller) {
            RECT area{};
            if (GetClientRect(parent, &area))
                controller->put_Bounds(area);
            controller->NotifyParentWindowPositionChanged();
        }
    }

    void flush() {
        if (!view || !pending || changing_network || offline != applied_offline)
            return;
        Request request = std::move(*pending);
        pending.reset();
        error = submit(request);
    }

    HRESULT submit(const Request& request) {
        if (!top_level(request.target)) {
            if (request.post || !request.headers.empty())
                return E_NOTIMPL;
            std::wstring script = L"window.open(" + js_string(request.url) + L"," +
                                  js_string(request.target) + L")";
            return view->ExecuteScript(script.c_str(), nullptr);
        }
        if (!request.post && request.headers.empty()) {
            const auto result = view->Navigate(request.url.c_str());
            if (SUCCEEDED(result)) {
                loading = true;
                document_ready = false;
            }
            return result;
        }

        ComPtr<ICoreWebView2Environment2> env;
        HRESULT result = environment.As(&env);
        if (FAILED(result))
            return result;
        ComPtr<ICoreWebView2_2> web;
        result = view.As(&web);
        if (FAILED(result))
            return result;

        ComPtr<IStream> stream;
        if (!request.body.empty()) {
            if (request.body.size() > (std::numeric_limits<UINT>::max)())
                return E_INVALIDARG;
            stream.Attach(SHCreateMemStream(request.body.data(), static_cast<UINT>(request.body.size())));
            if (!stream)
                return E_OUTOFMEMORY;
        }

        ComPtr<ICoreWebView2WebResourceRequest> native_request;
        result = env->CreateWebResourceRequest(request.url.c_str(), request.post ? L"POST" : L"GET",
                                              stream.Get(), request.headers.c_str(), &native_request);
        if (SUCCEEDED(result))
            result = web->NavigateWithWebResourceRequest(native_request.Get());
        if (SUCCEEDED(result)) {
            loading = true;
            document_ready = false;
        }
        return result;
    }

    void started(ICoreWebView2NavigationStartingEventArgs& args) {
        UINT64 nav = 0;
        args.get_NavigationId(&nav);
        auto uri = read_text([&](LPWSTR* out) { return args.get_Uri(out); });
        const auto epoch = generation;
        if (!emit(Event::BeforeNavigate, uri) || !alive(epoch)) {
            args.put_Cancel(TRUE);
            if (alive(epoch) && (!active || active == nav)) {
                active.reset();
                loading = false;
                document_ready = loaded_document;
            }
            return;
        }
        if (active != nav) {
            active = nav;
            loading = true;
            document_ready = false;
            navigated = false;
            emit(Event::LoadStarted);
            if (alive(epoch) && active == nav)
                emit(Event::Progress, {}, 0);
        }
    }

    void address_changed() {
        if (!view)
            return;
        auto address = read_text([&](LPWSTR* out) { return view->get_Source(out); });
        navigated = true;
        emit(Event::Navigated, address);
    }

    void completed(ICoreWebView2NavigationCompletedEventArgs& args) {
        UINT64 nav = 0;
        args.get_NavigationId(&nav);
        if (active != nav)
            return;

        BOOL success = FALSE;
        args.get_IsSuccess(&success);
        const auto epoch = generation;
        loading = false;

        if (success && !navigated)
            address_changed();
        if (!alive(epoch) || active != nav)
            return;
        if (success)
            emit(Event::Progress, {}, 100);
        if (!alive(epoch) || active != nav)
            return;
        emit(Event::LoadCompleted);
        if (!alive(epoch) || active != nav)
            return;
        if (!success) {
            active.reset();
            document_ready = false;
            return;
        }

        const auto result = view->ExecuteScript(L"document.contentType",
            Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
                [weak = weak_from_this(), nav, epoch](HRESULT hr, LPCWSTR json) noexcept -> HRESULT {
                    if (const auto state = weak.lock(); state && state->alive(epoch) && state->active == nav) {
                        try {
                            state->finished(nav, SUCCEEDED(hr) && json ? std::wstring_view(json) : std::wstring_view{});
                        } catch (...) {
                            return E_OUTOFMEMORY;
                        }
                    }
                    return S_OK;
                }).Get());
        if (FAILED(result))
            finished(nav, {});
    }

    void finished(UINT64 nav, std::wstring_view json) {
        if (active != nav)
            return;
        if (json.size() >= 2 && json.front() == L'"' && json.back() == L'"')
            mime.assign(json.substr(1, json.size() - 2));
        else
            mime.clear();
        active.reset();
        loaded_document = true;
        document_ready = true;
        auto address = read_text([&](LPWSTR* out) { return view->get_Source(out); });
        emit(Event::Ready, address);
    }

    void history_changed() {
        const auto epoch = generation;
        BOOL forward = FALSE, back = FALSE;
        view->get_CanGoForward(&forward);
        view->get_CanGoBack(&back);
        if (can_forward != (forward != FALSE)) {
            can_forward = (forward != FALSE);
            emit(Event::CommandStateChanged, {}, 0, can_forward);
        }
        if (alive(epoch) && can_back != (back != FALSE)) {
            can_back = (back != FALSE);
            emit(Event::CommandStateChanged, {}, 1, can_back);
        }
    }

    template<class Handler, class Sender, class Register, class Call>
    HRESULT subscribe(Sender& sender, Register register_event, Call call) {
        const auto epoch = generation;
        EventRegistrationToken token{};
        return (sender.*register_event)(Callback<Handler>(
            [weak = weak_from_this(), sta = apartment, epoch, call](auto*, auto* args) noexcept -> HRESULT {
                if (const auto state = weak.lock(); state && state->alive(epoch)) {
                    try {
                        call(*state, *args);
                    } catch (...) {
                        return E_FAIL;
                    }
                }
                return S_OK;
            }).Get(), &token);
    }

    // Several WebView2 notifications have no event-argument object.
    template<class Handler, class Sender, class Register, class Call>
    HRESULT subscribe_simple(Sender& sender, Register register_event, Call call) {
        const auto epoch = generation;
        EventRegistrationToken token{};
        return (sender.*register_event)(Callback<Handler>(
            [weak = weak_from_this(), sta = apartment, epoch, call](auto*, auto*) noexcept -> HRESULT {
                if (const auto state = weak.lock(); state && state->alive(epoch)) {
                    try {
                        call(*state);
                    } catch (...) {
                        return E_FAIL;
                    }
                }
                return S_OK;
            }).Get(), &token);
    }

    HRESULT set_handlers() {
        HRESULT result = subscribe<ICoreWebView2NavigationStartingEventHandler>(
            *view.Get(), &ICoreWebView2::add_NavigationStarting,
            [](State& state, auto& args) { state.started(args); });
        if (FAILED(result))
            return result;
        result = subscribe<ICoreWebView2NavigationCompletedEventHandler>(
            *view.Get(), &ICoreWebView2::add_NavigationCompleted,
            [](State& state, auto& args) { state.completed(args); });
        if (FAILED(result))
            return result;
        subscribe<ICoreWebView2SourceChangedEventHandler>(
            *view.Get(), &ICoreWebView2::add_SourceChanged,
            [](State& state, auto&) { state.address_changed(); });
        subscribe_simple<ICoreWebView2HistoryChangedEventHandler>(
            *view.Get(), &ICoreWebView2::add_HistoryChanged,
            [](State& state) { state.history_changed(); });
        subscribe_simple<ICoreWebView2DocumentTitleChangedEventHandler>(
            *view.Get(), &ICoreWebView2::add_DocumentTitleChanged, [](State& state) {
                auto title = read_text([&](LPWSTR* out) { return state.view->get_DocumentTitle(out); });
                state.emit(Event::TitleChanged, title);
            });
        subscribe<ICoreWebView2NewWindowRequestedEventHandler>(
            *view.Get(), &ICoreWebView2::add_NewWindowRequested, [](State& state, auto& args) {
                auto address = read_text([&](LPWSTR* out) { return args.get_Uri(out); });
                if (!state.emit(Event::NewWindow, address))
                    args.put_Handled(TRUE);
            });
        ComPtr<ICoreWebView2_12> status;
        if (SUCCEEDED(view.As(&status))) {
            subscribe_simple<ICoreWebView2StatusBarTextChangedEventHandler>(
                *status.Get(), &ICoreWebView2_12::add_StatusBarTextChanged, [](State& state) {
                    ComPtr<ICoreWebView2_12> web;
                    if (SUCCEEDED(state.view.As(&web))) {
                        auto text = read_text([&](LPWSTR* out) { return web->get_StatusBarText(out); });
                        state.emit(Event::StatusChanged, text);
                    }
                });
        }
        return S_OK;
    }

    void attach(HRESULT status, ICoreWebView2Controller* native_controller) {
        if (FAILED(status) || !native_controller) {
            failed(FAILED(status) ? status : E_UNEXPECTED);
            return;
        }
        controller = native_controller;
        status = controller->get_CoreWebView2(&view);
        if (SUCCEEDED(status))
            status = set_handlers();
        if (FAILED(status)) {
            controller->Close();
            controller.Reset();
            view.Reset();
            failed(status);
            return;
        }
        initializing = false;
        loaded_document = true;
        document_ready = !pending || !top_level(pending->target);
        error = S_OK;
        resize();
        controller->put_IsVisible(visible);
        apply_settings();
        flush();
    }

    void create_controller(HRESULT status, ICoreWebView2Environment* env) {
        if (FAILED(status) || !env) {
            failed(FAILED(status) ? status : E_UNEXPECTED);
            return;
        }
        environment = env;
        const auto epoch = generation;
        status = environment->CreateCoreWebView2Controller(parent,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [weak = weak_from_this(), sta = apartment, epoch](
                    HRESULT result, ICoreWebView2Controller* native_controller) noexcept -> HRESULT {
                    const auto state = weak.lock();
                    if (!state || !state->alive(epoch)) {
                        if (native_controller) native_controller->Close();
                        return S_OK;
                    }
                    try {
                        state->attach(result, native_controller);
                    } catch (...) {
                        state->failed(E_FAIL);
                    }
                    return S_OK;
                }).Get());
        if (FAILED(status))
            failed(status);
    }

    void clear() noexcept {
        ++generation;
        parent = nullptr;
        pending.reset();
        active.reset();
        initializing = changing_network = loading = loaded_document = document_ready = false;
        applied_offline = can_forward = can_back = navigated = false;
        mime.clear();
        if (controller)
            controller->Close();
        view.Reset();
        controller.Reset();
        environment.Reset();
        apartment.reset();
        error = S_OK;
    }

    Notify notify;
    HWND parent{};
    std::shared_ptr<Apartment> apartment;
    ComPtr<ICoreWebView2Environment> environment;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> view;
    std::uint64_t generation{};
    std::optional<Request> pending;
    std::optional<UINT64> active;
    std::wstring mime;
    HRESULT error = S_OK;
    int font_size = 2;
    bool offline = false;
    bool silent = false;
    bool applied_offline = false;
    bool changing_network = false;
    bool initializing = false;
    bool loading = false;
    bool loaded_document = false;
    bool document_ready = false;
    bool navigated = false;
    bool can_forward = false;
    bool can_back = false;
    bool visible = true;
};

Browser::Browser(Notify notify) : state_(std::make_shared<State>(std::move(notify))) {}
Browser::~Browser() { close(); }

void Browser::start(HWND parent) {
    auto state = state_;
    if (!parent || state->initializing || state->view)
        return;
    state->parent = parent;
    state->apartment = std::make_shared<Apartment>();
    if (FAILED(state->apartment->status)) {
        state->failed(state->apartment->status);
        return;
    }
    state->initializing = true;
    state->error = S_OK;
    const auto epoch = ++state->generation;
    const auto profile = user_data_folder();
    const auto status = CreateCoreWebView2EnvironmentWithOptions(nullptr, profile.empty() ? nullptr : profile.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [weak = std::weak_ptr<State>(state), sta = state->apartment, epoch](
                HRESULT result, ICoreWebView2Environment* environment) noexcept -> HRESULT {
                if (const auto active = weak.lock(); active && active->alive(epoch)) {
                    try {
                        active->create_controller(result, environment);
                    } catch (...) {
                        active->failed(E_FAIL);
                    }
                }
                return S_OK;
            }).Get());
    if (FAILED(status))
        state->failed(status);
}

void Browser::close() noexcept { state_->clear(); }
void Browser::resize() { state_->resize(); }

void Browser::set_visible(bool visible) {
    state_->visible = visible;
    if (state_->controller)
        state_->controller->put_IsVisible(visible);
}

void Browser::focus() {
    if (state_->controller)
        state_->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

void Browser::configure(int font_size, bool offline, bool silent) {
    state_->font_size = font_size;
    state_->offline = offline;
    state_->silent = silent;
    state_->apply_settings();
}

bool Browser::navigate(std::wstring url, std::wstring target, bool post,
                       std::wstring headers, std::vector<unsigned char> body) {
    if (url.empty())
        return false;
    Request request{std::move(url), std::move(target), post, std::move(headers), std::move(body)};
    auto state = state_;
    if (!state->view) {
        if (!state->initializing && FAILED(state->error))
            return false;
        if (top_level(request.target))
            state->document_ready = false;
        state->pending = std::move(request);
        return true;
    }
    if (state->changing_network || state->offline != state->applied_offline) {
        state->configure_network();
        if (!state->changing_network && state->offline != state->applied_offline)
            return false;
        state->pending = std::move(request);
        return true;
    }
    state->error = state->submit(request);
    return SUCCEEDED(state->error);
}

void Browser::execute(int action) {
    auto state = state_;
    if (action == 2 || action == 3) {
        navigate(action == 2 ? L"about:blank" : L"https://www.bing.com/");
        return;
    }
    if (action == 5)
        state->pending.reset();
    auto view = state->view;
    if (!view)
        return;
    HRESULT result = S_OK;
    switch (action) {
    case 0: result = view->GoForward(); break;
    case 1: result = view->GoBack(); break;
    case 4: result = view->Reload(); break;
    case 5: result = view->Stop(); break;
    case 6: {
        ComPtr<ICoreWebView2_25> save;
        result = view.As(&save);
        if (SUCCEEDED(result))
            result = save->ShowSaveAsUI(Callback<ICoreWebView2ShowSaveAsUICompletedHandler>(
                [](HRESULT, COREWEBVIEW2_SAVE_AS_UI_RESULT) -> HRESULT { return S_OK; }).Get());
        break;
    }
    case 7:
    case 8:
    case 9: {
        ComPtr<ICoreWebView2_16> print;
        result = view.As(&print);
        if (SUCCEEDED(result))
            result = print->ShowPrintUI(action == 7 ? COREWEBVIEW2_PRINT_DIALOG_KIND_SYSTEM
                                                    : COREWEBVIEW2_PRINT_DIALOG_KIND_BROWSER);
        break;
    }
    default: return;
    }
    state->error = result;
}

bool Browser::busy() const noexcept { return state_->loading || state_->pending.has_value(); }
bool Browser::ready() const noexcept { return state_->document_ready; }
std::wstring_view Browser::document_type() const noexcept { return state_->mime; }
HRESULT Browser::last_error() const noexcept { return state_->error; }

} // namespace htmlview
