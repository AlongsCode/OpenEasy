#pragma once

// EasyLibView 单文档视图（支持库 / .ec 易模块 / 独立 .dll/.so）。

#include "binary_deps_parser.hpp"
#include "ec_module_core.hpp"
#include "libview_core.hpp"
#include "libview_ui_theme.hpp"

#include <algui/algui.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace libview::ui {

enum class DocMode : uint8_t {
    None = 0,
    SupportLib = 1,
    EcModule = 2,
    BinaryFile = 3,
};

enum class TreeNodeKind : uint8_t {
    // SupportLib (.fne / .fnl / lib.meta.json)
    LibInfo = 0,
    LibCmdGroup,        // All commands summary
    LibCmdCategory,     // Command category branch (item_index = category index)
    LibCmdItem,         // Single command leaf (item_index = cmd index)
    LibTypeGroup,       // All types/controls summary
    LibTypeItem,        // Single type/control (item_index = type index)
    LibConstGroup,      // All constants summary
    LibConstItem,       // Single constant leaf (item_index = const index)
    LibDepsGroup,       // Declared depend_files, static libs & binary PE/ELF imports overview
    LibBinaryBranch,    // One native binary (.fne/.so/.dll) (item_index = binary_deps idx)
    LibBinaryImportLib, // One imported DLL/SO inside a binary (item_index = bin idx, sub_index = imp idx)
    LibBinaryExports,   // Exported symbols table of a binary (item_index = bin idx)
    LibExtJson,         // Extensions, schemas & raw EDK v2 JSON

    // EcModule (.ec)
    EcInfo,             // Module overview, encoding, author
    EcDepsOverview,     // Unified dependencies: required support libs + grouped DLL/SO + nested modules
    EcClassGroup,       // All classes summary
    EcSubGroup,         // All standalone subroutines summary
    EcAssemblyBranch,   // Assembly branch (item_index = ec_assemblies idx)
    EcSubItem,          // Single subroutine or class method (item_index = sub idx)
    EcDatatypeGroup,    // All custom structs / forms summary
    EcTypeItem,         // Single class / datatype / form (item_index = type idx)
    EcConstGroup,       // All constants summary
    EcGlobalGroup,      // All globals summary
    EcDllGroup,         // All imported DLL commands summary (grouped by DLL below!)
    EcDllLibBranch,     // One external DLL/SO imported by .ec (item_index = ec_dll_groups idx)
    EcResourceGroup,    // All picture/sound resources summary
    EcConstItem,        // Single const / global / dll command / resource (item_index = consts_and_dlls idx)
    EcSectionsJson,     // Archive hex sections + JSON summary

    // Standalone BinaryFile (.dll / .so)
    BinOverview,        // PE/ELF metadata + imported libraries overview
    BinImportLib,       // One imported DLL/SO (item_index = bin_file.imports idx)
    BinExports,         // Exported symbols table
};

struct TreeNode {
    std::string  key;
    std::string  parent_key;
    TreeNodeKind kind = TreeNodeKind::LibInfo;
    std::string  label;
    std::string  badge;
    int32_t      depth = 0;      // 0, 1, 2
    int32_t      item_index = -1;
    int32_t      sub_index = -1; // Used for LibBinaryImportLib (import lib index)
    bool         expandable = false;
    bool         expanded = false;
    uint8_t      accent_tag = 0; // 0=accent, 1=emerald, 2=cyan, 3=amber, 4=violet, 5=rose
};

struct EcAssemblyGroup {
    std::string          name;
    std::vector<int32_t> sub_indices;
};

struct EcDllGroupEntry {
    std::string          dll_name;
    std::vector<int32_t> item_indices; // indices into ec_mod.consts_and_dlls
    bool                 is_unix_so = false;
};

struct HitButton {
    alg_rect    rect{};
    int32_t     id = 0;
    std::string payload;
};

enum HitId : int32_t {
    HIT_NONE = 0,
    // Header & window controls
    HIT_BTN_OPEN = 200,
    HIT_BTN_DRAWER = 201,
    HIT_BTN_ASSOC = 202,
    HIT_BTN_EXPORT = 203,
    HIT_WIN_MIN = 210,
    HIT_WIN_MAX = 211,
    HIT_WIN_CLOSE = 212,

    // Tree toolbar controls
    HIT_TREE_EXPAND_ALL = 230,
    HIT_TREE_COLLAPSE_ALL = 231,
    HIT_TREE_PUBLIC_TOGGLE = 232,

    // Local library slide-over drawer
    HIT_DRAWER_CLOSE = 240,
    HIT_DRAWER_FILTER_BASE = 241, // 241..243

    // Navigation & drill-down
    HIT_NAV_BACK = 260,
    HIT_SELECT_TREE_KEY = 261,    // payload = target tree node key
    HIT_COPY_TEXT = 262,          // payload = "toast\nactual_text"

    // Overview / Hero actions
    HIT_HERO_COPY_GUID = 300,
    HIT_HERO_PROBE_64 = 301,
    HIT_HERO_PROBE_32 = 302,
    HIT_METRIC_CARD_BASE = 310,   // 310..313 -> jump to major tree group
    HIT_PKG_FNE_PROBE = 330,      // payload = .fne full path
    HIT_EC_OPEN_LIB = 331,        // payload = installed package dir

    // Type subtabs (SupportLib & EcModule)
    HIT_TYPE_SUBTAB_BASE = 530,   // 530..533 (props / elems / events / methods)
    HIT_EC_TYPE_SUBTAB_BASE = 540,// 540..541 (members / methods)

    // JSON export actions
    HIT_JSON_COPY = 580,
    HIT_JSON_SAVE = 581,
};

struct LibViewApp {
    alg_engine engine = 0;
    alg_window window = 0;
    alg_widget canvas_w = 0;
    alg_widget theme_switch = 0;
    alg_widget tree_search = 0;
    alg_widget drawer_search = 0;

    // Installed local libraries (ONLY shown in optional slide-over drawer)
    std::filesystem::path     exe_dir;
    std::filesystem::path     libs_root;
    std::vector<SidebarEntry> installed;
    std::vector<int32_t>      filtered_drawer;
    int32_t                   drawer_filter_mode = 0; // 0=全部, 1=跨平台, 2=含扩展
    std::string               drawer_query;
    bool                      drawer_open = false;

    // Active single document
    DocMode        doc_mode = DocMode::None;
    LoadedLibrary  lib;
    bool           has_lib = false;
    LoadedEcModule ec_mod;
    bool           has_ec = false;
    BinaryDepsInfo bin_file;
    bool           has_bin = false;
    std::string    last_error;
    bool           fne_associated = false;

    // Document index caches
    std::vector<std::string>          cmd_categories;
    std::vector<std::vector<int32_t>> cmd_cat_items;
    std::vector<EcAssemblyGroup>      ec_assemblies;
    std::vector<EcDllGroupEntry>      ec_dll_groups;

    // Single-document left structure tree
    std::string                     tree_query;
    bool                            ec_public_only = true;
    std::unordered_set<std::string> expanded_keys;
    std::vector<TreeNode>           tree_nodes;
    int32_t                         tree_match_leaves = 0;
    std::string                     selected_key;
    std::vector<std::string>        nav_history;

    // Detail sub-view state
    int32_t type_subtab = 0;    // SupportLib type: 0=属性, 1=成员, 2=事件, 3=方法
    int32_t ec_type_subtab = 0; // EcModule type:   0=成员, 1=方法

    // AlGUI Micro-Interaction Springs & Clocks (VSync demand-driven 60/120Hz, 0% idle CPU)
    float      time_s = 0.0f;
    bool       anim_running = false;
    alg_spring night_t{};
    alg_spring view_enter{};
    std::array<alg_spring, 5> card_enter{};
    std::array<float, 5>      card_delay_ms{};
    alg_spring ring_anim{};
    alg_spring tree_scroll{};
    float      tree_max_scroll = 0.0f;
    alg_spring tree_sel_y{};
    bool       tree_sel_initialized = false;
    alg_spring tree_hover_y{};
    alg_spring tree_hover_alpha{};
    bool       tree_hover_initialized = false;
    alg_spring tree_expand_anim{};
    alg_spring detail_scroll{};
    float      detail_max_scroll = 0.0f;
    alg_spring drawer_anim{};
    alg_spring drawer_scroll{};
    float      drawer_max_scroll = 0.0f;
    std::unordered_map<std::string, alg_spring> chevron_springs;

    // Subtle precision 3D tilt & interactive lift springs
    alg_spring                hero_rx{};
    alg_spring                hero_ry{};
    alg_spring                hero_hover{};
    float                     hero_mx = 0.5f;
    float                     hero_my = 0.5f;
    alg_rect                  hero_rect{};
    std::array<alg_spring, 4> metric_hover{};
    alg_spring                assoc_glow{};
    alg_spring                drop_flash{};

    // Hover & pointer state
    float   pointer_x = -1000.0f;
    float   pointer_y = -1000.0f;
    int32_t hover_hit_id = HIT_NONE;
    int32_t hover_hit_slot = -1;
    int32_t hover_tree_row = -1;
    int32_t hover_drawer_row = -1;
    int32_t hover_metric_card = -1;
    bool    edits_styled_dark = true;

    // Cached layout rects & hit buttons rebuilt each frame
    alg_rect               header_rect{};
    alg_rect               tree_pane_rect{};
    alg_rect               tree_list_rect{};
    alg_rect               detail_pane_rect{};
    alg_rect               drawer_panel_rect{};
    alg_rect               drawer_list_rect{};
    std::vector<HitButton> hit_buttons;

    [[nodiscard]] bool has_document() const noexcept {
        return (doc_mode == DocMode::SupportLib && has_lib) ||
               (doc_mode == DocMode::EcModule && has_ec) ||
               (doc_mode == DocMode::BinaryFile && has_bin);
    }

    [[nodiscard]] const TreeNode* find_selected_node() const noexcept;
    [[nodiscard]] int32_t find_tree_row_by_key(std::string_view key) const noexcept;

    // Core UI methods
    void init_springs(bool light_mode);
    void wake_animation();
    void trigger_view_entrance();
    [[nodiscard]] float card_enter_offset(int slot) const noexcept;
    void refresh_installed_catalog();
    void rebuild_drawer_filter();
    void build_document_indices();
    void rebuild_tree();
    void select_tree_key(const std::string& key, bool push_history = true, bool ensure_visible = false);
    void toggle_tree_expand(const std::string& key);
    void expand_or_collapse_all(bool expand);
    void set_drawer_open(bool open);
    void select_initial_tab_compat(int32_t tab_idx);
    bool open_target(const std::filesystem::path& path, bool force_sandbox, bool show_toast_msg = true);
    void layout_chrome(const alg_rect& bounds);
    void sync_edit_box_styles(bool dark);
    void show_toast(const std::string& text, int32_t kind = 0);
    void copy_to_clipboard(const std::string& text, const std::string& toast_msg);
    void scroll_tree_row_into_view(int32_t row);

    // Paint dispatch (libview_ui_draw.cpp)
    void paint(alg_canvas* cv, const alg_rect& bounds);
    void paint_header(alg_canvas* cv, const alg_rect& bounds, const Palette& p);
    void paint_welcome_empty(alg_canvas* cv, const alg_rect& bounds, const Palette& p);
    void paint_tree_pane(alg_canvas* cv, const Palette& p);
    void paint_drawer_overlay(alg_canvas* cv, const alg_rect& bounds, const Palette& p);

    // SupportLib & Binary PE/ELF detail views (libview_ui_draw.cpp)
    void paint_lib_detail(alg_canvas* cv, const TreeNode& node, const Palette& p);
    void paint_lib_overview(alg_canvas* cv, const Palette& p);
    void paint_lib_cmd_list(alg_canvas* cv, int32_t cat_idx, const Palette& p);
    void paint_lib_cmd_detail(alg_canvas* cv, int32_t cmd_idx, const Palette& p);
    void paint_lib_type_list(alg_canvas* cv, const Palette& p);
    void paint_lib_type_detail(alg_canvas* cv, int32_t type_idx, const Palette& p);
    void paint_lib_const_list(alg_canvas* cv, const Palette& p);
    void paint_lib_const_detail(alg_canvas* cv, int32_t const_idx, const Palette& p);
    void paint_lib_deps_overview(alg_canvas* cv, const Palette& p);
    void paint_binary_overview(alg_canvas* cv, const BinaryDepsInfo& bin, const std::string& key_prefix, const Palette& p);
    void paint_binary_import_funcs(alg_canvas* cv, const BinaryDepsInfo& bin, int32_t imp_idx, const Palette& p);
    void paint_binary_exports(alg_canvas* cv, const BinaryDepsInfo& bin, const Palette& p);
    void paint_lib_extensions(alg_canvas* cv, const Palette& p);

    // EcModule detail views (libview_ui_ec_draw.cpp)
    void paint_ec_detail(alg_canvas* cv, const TreeNode& node, const Palette& p);
    void paint_ec_overview(alg_canvas* cv, const Palette& p);
    void paint_ec_deps_overview(alg_canvas* cv, const Palette& p);
    void paint_ec_sub_list(alg_canvas* cv, int32_t asm_idx, const Palette& p);
    void paint_ec_sub_detail(alg_canvas* cv, int32_t sub_idx, const Palette& p);
    void paint_ec_type_list(alg_canvas* cv, bool classes_only, const Palette& p);
    void paint_ec_type_detail(alg_canvas* cv, int32_t type_idx, const Palette& p);
    void paint_ec_const_list(alg_canvas* cv, EcConstantItem::Kind filter_kind, const char* title, const Palette& p);
    void paint_ec_dll_lib_funcs(alg_canvas* cv, int32_t dll_group_idx, const Palette& p);
    void paint_ec_const_detail(alg_canvas* cv, int32_t const_idx, const Palette& p);
    void paint_ec_sections(alg_canvas* cv, const Palette& p);

    void handle_hit_click(const HitButton& hb);
    void handle_key_down(uint32_t vk);
};

// Code-generation helpers
std::string format_lib_cmd_call(const easy_libmeta::LibraryMeta& lib,
                                const easy_libmeta::CommandMeta& cmd,
                                bool with_arg_hints);
std::string format_lib_cmd_decl(const easy_libmeta::LibraryMeta& lib,
                                const easy_libmeta::CommandMeta& cmd);
std::string format_ec_sub_call(const EcSubroutine& sub, bool with_arg_hints);
std::string format_ec_sub_decl(const EcSubroutine& sub);
std::string format_ec_dll_decl(const EcConstantItem& it);

struct GuiLaunchOptions {
    std::filesystem::path initial_path;
    bool                  force_probe = false;
    bool                  light_mode = false;
    int32_t               initial_tab = 0;
    std::string           shot_path;
};

int run_gui_app(const GuiLaunchOptions& opts);

} // namespace libview::ui
