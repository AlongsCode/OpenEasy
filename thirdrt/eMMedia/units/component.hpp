#pragma once
#include "components.hpp"
#include "arguments.hpp"
#include <mmsystem.h>

namespace support_components {
namespace native = EMMediaNative;
using Arg = native::Arguments;
using Result = abi::mdata_inf;

struct Component : native::Unit {
    explicit Component(PCWSTR label) : Unit({}), label(label) {}
    LPCWSTR window_class() const override { return L"Static"; }
    DWORD style() override { return SS_CENTER | SS_CENTERIMAGE | WS_CLIPSIBLINGS; }
    void apply(int) override { SetWindowTextW(window, label); }
    void archive(edk::archive_reader*, edk::archive_writer*) override {}
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    virtual void run(int, Result&, const Arg&) = 0;
private:
    PCWSTR label;
};

template<class T>
abi::hunit_t EDK_WINAPI create_unit(abi::byte_t*, int, abi::dword_t style,
    abi::handle_t parent, std::uint32_t id, abi::handle_t, int x, int y, int w, int h,
    abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    // These original units have no serialized library properties.
    return native::create(native::make<T>, nullptr, 0, style, static_cast<HWND>(parent),
                          id, x, y, w, h, form, unit, design != FALSE);
}

template<class T>
abi::pfn_interface_t unit_interface(abi::InterfaceId id) {
    if (id != abi::InterfaceId::CreateUnit) return nullptr;
    return reinterpret_cast<abi::pfn_interface_t>(&create_unit<T>);
}

void return_text(Result&, std::wstring_view);
void return_text(Result&, std::string_view);
HWND argument_window(const Arg&, int);
WAVEFORMATEX pcm_format(int channels, int rate, int bits);
bool write_wave(std::wstring_view path, const WAVEFORMATEX& format, std::span<const BYTE> data,
                bool replace, std::optional<DWORD> frames = {});
}
