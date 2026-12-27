#pragma once
#include "properties.hpp"
#include <memory>

namespace iext::list_view {

// 1007 的可选参数，与 ert::ui_host::ForeignUnitMeta 同布局。
struct UnitId {
    abi::dword_t form, unit;
    abi::bool_t design;
};

struct Window : Control {
    UnitId id{};
    Properties props;
    HWND owner{};
    HWND notify_owner{};
    HFONT font{};
    HIMAGELIST headerImages{};
    HIMAGELIST savedCheckImages{}; // 自定义状态图片组替换下来的系统复选框
    std::vector<std::wstring> tips; // 按实际行索引保存，省略最后一个提示之后的空项。
    std::string editingText;

    ~Window();
    void set_font();
    void set_border() const;
    void set_images(Property target);
    void fill_columns();
    void fill_items();
    void select_current() const;
    void initialize();
    bool update(Property target);

    bool fire(int event, std::initializer_list<int> args = {}) const;
    static std::optional<LRESULT> on_notify(const std::shared_ptr<Window>& route, const NMHDR& notification);
};

DWORD list_style(const Properties& p);
std::shared_ptr<Window> window_state(HWND hwnd);
bool watch_window(const std::shared_ptr<Window>& state);
abi::bool_t EDK_WINAPI customize_dialog(abi::hunit_t, int, abi::bool_t*, void*);

} // namespace iext::list_view
