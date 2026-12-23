#pragma once

#include "archive.hpp"
#include "browser.hpp"
#include "native.hpp"

namespace htmlview {

class HtmlViewer final : public Unit {
public:
    HtmlViewer();

    LPCWSTR window_class() const override { return L"STATIC"; }
    DWORD style() override { return WS_CLIPCHILDREN | WS_TABSTOP | SS_LEFTNOWORDWRAP; }
    void apply(int property) override;
    void snapshot(int property) override;
    void archive(edk::archive_reader*, edk::archive_writer*) override;
    void convert(abi::pfn_cnv_t, std::intptr_t) override {}
    Reply message(UINT, WPARAM, LPARAM) override;

    bool navigate(std::string_view address, std::string_view target = {}, bool post = false,
                  std::string_view headers = {}, std::vector<unsigned char> body = {});
    Browser browser;

private:
    bool browser_event(const BrowserNotice&);
    bool preview_enabled();
    void activate(std::string_view url);

    SavedProperties saved_;
    std::string location_, status_, caption_;
    std::optional<std::string> event_location_, event_status_;
    bool started_ = false;
};

} // namespace htmlview
