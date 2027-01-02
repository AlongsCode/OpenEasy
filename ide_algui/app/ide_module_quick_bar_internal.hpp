#pragma once

#include "ide_app.hpp"
#include "ide_core/ide_module_catalog.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easycore_ide::module_quick_bar_detail {

struct ModuleQuickDropdownState {
    IdeApp*                                  app = nullptr;
    alg_widget                               popup = 0;
    alg_widget                               ctx_popup = 0;
    alg_widget                               search = 0;
    alg_widget                               tree = 0;
    alg_widget                               count_lbl = 0;
    TreeModelData                            model;
    std::vector<core::ModuleCatalogEntry>    catalog;
    std::unordered_map<std::string, size_t>  catalog_by_key;
    std::vector<std::function<void()>>       ctx_callbacks;

    struct CtxBtnSlot {
        std::weak_ptr<ModuleQuickDropdownState> state;
        size_t                                  index = 0;
    };
    std::vector<std::unique_ptr<CtxBtnSlot>> ctx_slots;

    void scan_catalog(bool force_rescan = false);
    const core::ModuleCatalogEntry* find_entry(const std::string& path_utf8) const;
    std::string format_module_label(const std::string& path_utf8,
                                    const core::ModuleCatalogEntry* entry,
                                    const std::string& matched_sym) const;
    void rebuild_tree();
};

// ---- 模块目录模型、配置列表与系统交互辅助（定义于 ide_module_quick_bar_model.cpp） ----

std::string resolve_default_ecom_dir_utf8();
bool list_contains_module_path(const std::vector<std::string>& list, std::string_view path_utf8);
bool add_module_to_list_unique(std::vector<std::string>& list, const std::string& path_utf8);
bool toggle_module_in_list(std::vector<std::string>& list, const std::string& path_utf8);
size_t prune_missing_modules_in_settings(IdeApp& app);
int32_t find_referenced_module_index(const IdeApp& app, std::string_view ec_path_utf8);
bool copy_module_file_to_clipboard(IdeApp& app, const std::string& path_utf8);
void reveal_path_in_os_explorer(IdeApp& app, const std::string& path_utf8, bool select_file);

// ---- 快捷栏弹窗按钮样式、右键菜单与节点激活交互（定义于 ide_module_quick_bar_ui.cpp） ----

void style_flat_popup_button(alg_widget btn, bool light, bool align_left, bool accent = false);
void show_module_quick_context_menu(const std::shared_ptr<ModuleQuickDropdownState>& st,
                                    int32_t node_id,
                                    float wx,
                                    float wy);
int32_t activate_module_quick_node(const std::shared_ptr<ModuleQuickDropdownState>& st,
                                   int32_t id,
                                   bool from_double_click);

} // namespace easycore_ide::module_quick_bar_detail
