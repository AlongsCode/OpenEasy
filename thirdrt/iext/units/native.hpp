#pragma once
#include "../list_view/window.hpp"
#include <variant>

namespace iext::units {
using Field = std::variant<int, edk::bytes, std::string>;
using Reply = std::optional<LRESULT>;
using list_view::UnitId;

struct Unit {
    HWND window{}, owner{}, notify_owner{};
    UnitId id{};
    HFONT font{};
    std::vector<Field> props;
    Unit(std::initializer_list<Field> defaults) : props(defaults) {}
    virtual ~Unit();
    int& num(int p) { return std::get<int>(props.at(p)); }
    edk::bytes& blob(int p) { return std::get<edk::bytes>(props.at(p)); }
    std::string& str(int p) { return std::get<std::string>(props.at(p)); }
    virtual LPCWSTR window_class() const = 0;
    virtual DWORD style() = 0;
    virtual DWORD ex_style() { return 0; }
    virtual void apply(int property) = 0; // -1 表示首次载入
    virtual void snapshot(int) {}
    virtual Reply message(UINT, WPARAM, LPARAM) { return {}; }
    virtual Reply parent(UINT, WPARAM, LPARAM) { return {}; }
    virtual bool reparent(HWND) { return false; }
    virtual void archive(edk::archive_reader*, edk::archive_writer*) = 0;
    virtual void convert(abi::pfn_cnv_t, intptr_t) = 0;
    virtual bool enabled(int) { return true; }
    void fields(edk::archive_reader*, edk::archive_writer*, std::initializer_list<int>);
    bool fire(int event, std::initializer_list<int> args = {}) const;
    void restyle(DWORD mask);
    void set_font(int p);
};
HIMAGELIST load_images(const edk::bytes&);
void set_border(HWND, int);
void update_font(HWND, HFONT&, const edk::bytes&);
void convert_font(edk::bytes&, abi::pfn_cnv_t, intptr_t);
void convert_string(std::string&, abi::pfn_cnv_t, intptr_t);
void write_string(edk::archive_writer&, const std::string&);
std::string read_string(edk::archive_reader&);
std::string normalize_text(std::string_view);
void normalize_text_batch(std::vector<std::string*>&);
std::shared_ptr<Unit> find(HWND);
abi::bool_t EDK_WINAPI customize_dialog(abi::hunit_t, int, abi::bool_t*, void*);

template <class T> struct Receiver {
    std::shared_ptr<T> state;
    T* operator->() const { return state.get(); }
};

using Factory = std::shared_ptr<Unit> (*)();
using Create = abi::pfn_create_unit_t;
abi::hunit_t create(Factory, abi::byte_t*, int, DWORD, HWND, unsigned, int, int, int, int, DWORD, DWORD, bool);
abi::handle_t convert(Factory, abi::byte_t*, int*, abi::pfn_cnv_t, intptr_t);
abi::pfn_interface_t interface_for(abi::InterfaceId, Create, abi::pfn_interface_t);

template <class T> std::shared_ptr<Unit> make() { return std::make_shared<T>(); }
template <class T>
abi::handle_t EDK_WINAPI convert_for(abi::byte_t* data, int* size, abi::pfn_cnv_t fn, intptr_t arg) {
    return convert(make<T>, data, size, fn, arg);
}
} // namespace iext::units
template <class T> struct edk::detail::scalar_traits<iext::units::Receiver<T>> {
    static iext::units::Receiver<T> read(const abi::mdata_inf& slot) {
        const auto unit =
            edk::host::notify(abi::NotifySys::NrsGetAndCheckUnitPtr, slot.m_unit.form_id, slot.m_unit.unit_id);
        auto state = std::dynamic_pointer_cast<T>(iext::units::find(iext::list_view::window_of(unit)));
        if (!state) throw edk::runtime_error("组件尚未创建");
        return {std::move(state)};
    }
};
