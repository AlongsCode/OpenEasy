#pragma once
#include "library.hpp"
#include <variant>
#include <array>

namespace THIRDRT_UNIT_NAMESPACE {
using Field = std::variant<int, double, edk::bytes, std::string>;
using Reply = std::optional<LRESULT>;
struct UnitId {
    abi::dword_t form, unit;
    abi::bool_t design;
};
HWND window_of(abi::hunit_t unit) noexcept;

struct Unit {
    HWND window{}, owner{};
    UnitId id{};
    HFONT font{};
    std::vector<Field> props;
    Unit(std::initializer_list<Field> defaults) : props(defaults) {}
    virtual ~Unit();
    unsigned version{};
    bool ready{};
    virtual void after_change(int) {}
    void archive_version(edk::archive_reader *, edk::archive_writer *, unsigned latest);
    int &num(int p) {
        return std::get<int>(props.at(p));
    }
    edk::bytes &blob(int p) {
        return std::get<edk::bytes>(props.at(p));
    }
    std::string &str(int p) {
        return std::get<std::string>(props.at(p));
    }
    virtual LPCWSTR window_class() const = 0;
    virtual DWORD style() = 0;
    virtual DWORD ex_style() {
        return 0;
    }
    virtual void apply(int property) = 0; // -1 表示首次载入
    virtual void snapshot(int) {}
    virtual Reply message(UINT, WPARAM, LPARAM) {
        return {};
    }
    virtual Reply parent(UINT, WPARAM, LPARAM) {
        return {};
    }
    virtual void archive(edk::archive_reader *, edk::archive_writer *) = 0;
    virtual void convert(abi::pfn_cnv_t, intptr_t) = 0;
    virtual bool enabled(int) {
        return true;
    }
    void reserved(edk::archive_reader *, edk::archive_writer *, size_t size, edk::bytes &);
    void fields(edk::archive_reader *, edk::archive_writer *, std::initializer_list<int>);
    bool fire(int event, std::initializer_list<int> args = {}) const;
    void restyle(DWORD mask);
    void set_font(int p);
};
void set_border(HWND, int);
void update_font(HWND, HFONT &, const edk::bytes &);
void convert_font(edk::bytes &, abi::pfn_cnv_t, intptr_t);
void convert_string(std::string &, abi::pfn_cnv_t, intptr_t);
std::shared_ptr<Unit> find(HWND);

using Factory = std::shared_ptr<Unit> (*)();
using Create = abi::pfn_create_unit_t;
abi::hunit_t create(Factory, abi::byte_t *, int, DWORD, HWND, unsigned, int, int, int, int, DWORD, DWORD, bool);
abi::handle_t convert(Factory, abi::byte_t *, int *, abi::pfn_cnv_t, intptr_t);
abi::pfn_interface_t interface_for(abi::InterfaceId, Create, abi::pfn_interface_t);

template <class T> std::shared_ptr<Unit> make() {
    return std::make_shared<T>();
}
template <class T>
abi::handle_t EDK_WINAPI convert_for(abi::byte_t *data, int *size, abi::pfn_cnv_t fn, intptr_t arg) {
    return convert(make<T>, data, size, fn, arg);
}
} // namespace THIRDRT_UNIT_NAMESPACE
