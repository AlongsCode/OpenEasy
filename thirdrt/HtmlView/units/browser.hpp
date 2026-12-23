#pragma once

#include <Windows.h>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace htmlview {

enum class Event : int {
    Failure = -1,
    BeforeNavigate = 0,
    Navigated,
    LoadStarted,
    Progress,
    LoadCompleted,
    Ready,
    StatusChanged,
    TitleChanged,
    CommandStateChanged,
    NewWindow
};

struct BrowserNotice {
    Event event;
    std::wstring_view text{};
    int first{};
    int second{};
};

class Browser {
public:
    using Notify = std::function<bool(const BrowserNotice&)>;

    explicit Browser(Notify notify);
    ~Browser();

    Browser(const Browser&) = delete;
    Browser& operator=(const Browser&) = delete;

    void start(HWND parent);
    void close() noexcept;
    void resize();
    void set_visible(bool visible);
    void focus();
    void configure(int font_size, bool offline, bool silent);

    bool navigate(std::wstring url, std::wstring target = {}, bool post = false,
                  std::wstring headers = {}, std::vector<unsigned char> body = {});
    void execute(int action);

    bool busy() const noexcept;
    bool ready() const noexcept;
    std::wstring_view document_type() const noexcept;
    HRESULT last_error() const noexcept;

private:
    struct State;
    std::shared_ptr<State> state_;
};

} // namespace htmlview
