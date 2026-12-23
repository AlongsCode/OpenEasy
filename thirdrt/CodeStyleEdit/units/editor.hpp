#pragma once

#include "native.hpp"
#include <Scintilla.h>

namespace codestyleedit {

inline constexpr UINT sci_set_caret_line_underline = 6666;

class Editor final : public Unit {
public:
    Editor();
    LPCWSTR window_class() const override { return L"STATIC"; }
    DWORD style() override { return WS_TABSTOP | WS_CLIPCHILDREN; }
    void archive(edk::archive_reader *in, edk::archive_writer *out) override;
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    void apply(int property) override;
    void after_change(int property) override;
    void snapshot(int property) override;
    bool enabled(int property) override;
    Reply message(UINT msg, WPARAM wp, LPARAM lp) override;

    LRESULT send(UINT msg, WPARAM wp = 0, LPARAM lp = 0) const {
        return SendMessageW(editor, msg, wp, lp);
    }
    HWND handle() const { return editor; }

private:
    HWND editor{};
    void resize() const;
    LRESULT dispatch_event(int event, std::initializer_list<int> args = {}, char **value = nullptr,
                           LRESULT fallback = 1) const;
    Reply on_notify(const SCNotification &event) const;
};

std::int32_t document_id(LRESULT doc);
LPARAM document_pointer(std::int32_t id);
std::int32_t utf8_length(const char *text);

} // namespace codestyleedit
