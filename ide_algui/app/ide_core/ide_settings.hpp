#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easycore_ide::core {

inline constexpr int kMinIdeCodeFontSize = 9;
inline constexpr int kMaxIdeCodeFontSize = 36;
inline constexpr int kMinIdeStatementLead = 0;
inline constexpr int kMaxIdeStatementLead = 32;

// 提示面板表格化显示：单元格角色数（正文/命令/参数/变量/返回值/注释/类型）与默认配色
inline constexpr int32_t kIdeHintRoleCount = 7;
inline std::array<std::string, kIdeHintRoleCount> default_ide_hint_table_colors() {
    // 角色顺序：正文 / 命令(名称·标签) / 参数 / 变量(系统需求·可空) / 返回值 / 备注 / 类型
    // 默认色对齐原版易语言提示表格语义：名称与备注绿、参数红、返回值洋红、类型与系统需求紫、正文浅灰
    return {std::string("#C9D1DC"), std::string("#6FD08C"), std::string("#E07878"),
            std::string("#C586FF"), std::string("#E07CC8"), std::string("#7BD08C"),
            std::string("#B58BF0")};
}
inline const char* default_ide_hint_table_line_color() noexcept { return "#525B68"; }
inline const char* default_ide_hint_table_font_family() noexcept { return "Microsoft YaHei"; }

inline const char* default_ide_code_font_family() noexcept {
#ifdef _WIN32
    return "SimSun";
#else
    return "Noto Sans Mono CJK SC";
#endif
}

inline int default_ide_code_font_size() noexcept {
#ifdef _WIN32
    return 12;
#else
    return 13;
#endif
}

// 代码编辑器配色（十六进制 "#RRGGBB" 或 "#RRGGBBAA"；空串表示沿用当前方案默认色）
struct IdeCodeColorScheme {
    std::string background;  // 编辑器背景
    std::string text;        // 常规文字与标点
    std::string keyword;     // 流程控制与关键字
    std::string type;        // 数据类型
    std::string function;    // 命令与子程序
    std::string variable;    // 局部变量
    std::string constant;    // #常量
    std::string string;      // 字符串字面量
    std::string number;      // 数字与日期时间
    std::string comment;     // 注释与备注
    std::string selection;   // 代码选区底色
    std::string active_row;  // 当前行高亮底色
    std::string global_variable, member, parameter, inactive, macro;
    std::string header, header_text, rule, gutter, line_number, active_border;
    std::string flow, bracket;
};

struct IdeCodeColorField {
    const char* key;
    const char* label;
    std::string IdeCodeColorScheme::*member;
};

inline constexpr IdeCodeColorField kIdeCodeColorFields[] = {
    {"background", "背景", &IdeCodeColorScheme::background},
    {"text", "正文", &IdeCodeColorScheme::text},
    {"comment", "注释备注", &IdeCodeColorScheme::comment},
    {"keyword", "关键字", &IdeCodeColorScheme::keyword},
    {"function", "命令调用", &IdeCodeColorScheme::function},
    {"type", "类型", &IdeCodeColorScheme::type},
    {"variable", "局部变量", &IdeCodeColorScheme::variable},
    {"globalVariable", "全局变量", &IdeCodeColorScheme::global_variable},
    {"member", "成员变量", &IdeCodeColorScheme::member},
    {"parameter", "参数", &IdeCodeColorScheme::parameter},
    {"constant", "常量", &IdeCodeColorScheme::constant},
    {"macro", "编译宏", &IdeCodeColorScheme::macro},
    {"inactive", "未启用", &IdeCodeColorScheme::inactive},
    {"string", "字符串", &IdeCodeColorScheme::string},
    {"number", "数字日期", &IdeCodeColorScheme::number},
    {"bracket", "括号", &IdeCodeColorScheme::bracket},
    {"header", "表头背景", &IdeCodeColorScheme::header},
    {"headerText", "表头文字", &IdeCodeColorScheme::header_text},
    {"rule", "表格线", &IdeCodeColorScheme::rule},
    {"selection", "选区", &IdeCodeColorScheme::selection},
    {"activeRow", "当前行", &IdeCodeColorScheme::active_row},
    {"activeBorder", "行边框", &IdeCodeColorScheme::active_border},
    {"gutter", "边栏背景", &IdeCodeColorScheme::gutter},
    {"lineNumber", "行号", &IdeCodeColorScheme::line_number},
    {"flow", "流程线", &IdeCodeColorScheme::flow},
};

struct IdeCodeBackdrop {
    std::string path;
    int opacity = 18; // 图片不透明度，0～100
    int mode = 0;     // 铺满裁切、完整显示、拉伸、居中
};

inline constexpr const char* kIdeCodeSchemeIds[] = {
    "classic_dark", "classic_light", "high_contrast", "ocean_blue", "vs2026_dark"
};
inline bool is_ide_code_scheme(std::string_view id) {
    for (const auto* key : kIdeCodeSchemeIds) if (id == key) return true;
    return false;
}

struct IdeCodeProfile {
    std::string name;
    std::string base;
    IdeCodeColorScheme colors;
    IdeCodeBackdrop backdrop;
};

struct IdeEditorSettings {
    std::string        font_family = default_ide_code_font_family();
    int                font_size = default_ide_code_font_size(); // 像素高度（Windows 默认 宋体 12px = 9pt@96DPI）
    int                font_weight = 400;
    bool               font_italic = false;
    int                statement_lead = 4;
    int                code_header_position = 0; // 0=文档标签栏在上方(默认)，1=在下方
    int                param_expand_style = 0;   // 0=传统经典简单展开(原版默认)，1=现代智能参数表格展开
    int                hover_tip_style = 0;      // 0=传统视觉悬停(精简框+带自定义属性自动切表, 700ms)，1=现代视觉卡片(VS圆角卡, 320ms)
    bool               auto_signature_help = false; // 输入/编辑参数时是否自动弹出签名提示浮层（传统=关闭，现代=开启）
    bool               dotted_branch_lines = true;
    bool               show_block_lines = true;
    bool               show_argument_lines = true;
    bool               show_argument_names = true;
    bool               show_line_numbers = true;
    bool               show_code_grid = false;
    bool               scroll_beyond_last_line = true;
    std::string        color_scheme; // 空值跟随明暗主题，默认使用 classic_dark 或 classic_light
    IdeCodeColorScheme custom_colors_dark;
    IdeCodeColorScheme custom_colors_light;
    IdeCodeBackdrop    backdrop_dark, backdrop_light;
    std::vector<IdeCodeProfile> profiles;

    const IdeCodeProfile* active_profile() const;
    const IdeCodeBackdrop& backdrop(bool light) const;

    // 视觉交互风格预设（不涉及左侧程序树图标）：0 = 传统视觉风格，1 = 现代视觉风格，2 = 自定义混搭
    int visual_interaction_preset() const noexcept {
        if (param_expand_style == 0 && hover_tip_style == 0 && !auto_signature_help) return 0;
        if (param_expand_style == 1 && hover_tip_style == 1 && auto_signature_help) return 1;
        return 2;
    }
    void apply_visual_interaction_preset(int preset) noexcept {
        if (preset == 1) {
            param_expand_style = 1;
            hover_tip_style = 1;
            auto_signature_help = true;
        } else if (preset == 0) {
            param_expand_style = 0;
            hover_tip_style = 0;
            auto_signature_help = false;
        }
    }
};

// 解析十六进制颜色串 ("#RRGGBB" / "#RRGGBBAA" / "RRGGBB")，成功返回 true
bool parse_ide_hex_color(std::string_view hex, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) noexcept;

// 将 RGB / RGBA 格式化为大写规范十六进制串（alpha==255 输出 "#RRGGBB"，否则 "#RRGGBBAA"）
std::string format_ide_hex_color(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255u);

// 返回指定内置配色方案的默认值
IdeCodeColorScheme preset_ide_code_colors(std::string_view scheme_id, bool light_theme);

// 结合当前亮/暗主题、选中方案与用户自定义覆盖，解析最终生效的代码配色
IdeCodeColorScheme resolve_effective_code_colors(const IdeEditorSettings& settings, bool light_theme);

// 解析与 MFC / easycl 共用的跨平台 UTF-8 settings.json 路径：
// 1. 环境变量 EASYCORE_CONFIG
// 2. 便携模式（EASYCORE_HOME 或可执行文件及上级目录存在 config/ 或 portable 标记）
// 3. 平台标准用户配置目录（%APPDATA%/easy-core/settings.json 或 $XDG_CONFIG_HOME/easy-core/settings.json）
std::string resolve_ide_settings_path();

// 读取 settings.json 中的 "editor" 配置（文件不存在或字段缺失时返回平台默认值）
IdeEditorSettings load_ide_editor_settings(const std::string& path_override_utf8 = {});

// 将 "editor" 写回 settings.json，保留文件中既有的 paths/compiler/designer/supportLibraries/ui 等字段
bool save_ide_editor_settings(const IdeEditorSettings& settings,
                              std::string* out_error = nullptr,
                              const std::string& path_override_utf8 = {});

// 旧核心名称仍列为保留名，不能通过扩展支持库入口载入。
inline constexpr const char* kCanonicalCoreLibStem = "ert";

// 规范化支持库短名（去目录、去 .fne/.fnl/.fnr/.so/.dll/.npk/.opk 扩展名；.so 额外剥离 lib 前缀；返回小写 ASCII）
std::string normalize_core_aware_lib_stem(std::string_view file_or_stem);
bool is_core_lib_stem(std::string_view file_or_stem) noexcept;
bool is_core_lib_guid(std::string_view guid) noexcept;

// IDE 元数据目录与编译器的 paths.libDir 独立。
struct IdeSupportLibSettings {
    std::string              lib_dir;         // supportLibraries.metadataDir，留空时自动探测
    std::string              core_lib;        // 可指定 ert.fne 的位置
    std::vector<std::string> default_enabled; // 默认启用的支持库短名列表（首项始终保证含核心库）
};

IdeSupportLibSettings load_ide_support_lib_settings(const std::string& path_override_utf8 = {});

bool save_ide_support_lib_settings(const IdeSupportLibSettings& settings,
                                   std::string* out_error = nullptr,
                                   const std::string& path_override_utf8 = {});

// 编译事件单条动作（编译前 / 编译后有序列表中的普通条目；既支持内置 @hash 命令，也支持任意外部命令行）
struct IdeBuildAction {
    std::string name;                   // 显示名称（可选；留空时界面直接展示命令文本）
    std::string command;                // 命令行文本（如 "@hash md5,sha256 \"$(TargetPath)\"" 或 "-md5.exe \"$(TargetPath)\""）
    bool        enabled = true;         // 是否启用
    bool        ignore_failure = false; // true（或命令以 '-' 开头）时失败仅打警告并继续后续动作

    bool operator==(const IdeBuildAction&) const = default;
};

// 返回系统默认预置的编译后动作列表（一条普通 MD5 + SHA-256 哈希校验动作，用户可任意修改、禁用、排序或删除）
std::vector<IdeBuildAction> default_ide_post_build_actions();

// 通用界面、保存、设计器与编译偏好（与 MFC IDE / easycl 共用 settings.json 中的 ui / compiler / designer / paths / editor 节）
struct IdeGeneralSettings {
    // ui
    bool        light_theme = false;                      // 界面明暗主题（false = VS 2026 暗色，true = VS 2026 亮色）
    bool        light_theme_explicit = false;             // settings.json 中是否显式保存过 ui.lightTheme
    bool        onboarding_done = false;                  // 首次启动视觉风格与主题引导是否已完成（ui.onboardingDone）
    bool        show_splash_screen = true;                // 启动时显示品牌缓动闪屏（ui.showSplashScreen）
    bool        show_start_window = true;                 // 无工程启动时显示独立开始与创建向导窗（ui.showStartWindow）
    std::vector<std::string> recent_templates;            // 最近使用的工程模板键列表（ui.recentTemplates，最多 8 条）
    bool        dsl_source_collapsed = false;             // .ui.ez 源码侧栏是否收起（跨启动记住）
    std::string toolbox_view_mode = "list";               // 窗口组件箱视图："list" / "icon" / "tile"
    std::string tree_icon_style = "classic";              // 程序树与页签图标风格："classic" (彩色经典默认) / "phosphor" (单色线框)
    double      right_dock_share = 0.235;                 // 右侧停靠组（窗口组件箱 / AI 助手）宽度占比
    std::string window_placement;                         // 主窗最大化状态、工作区原点、相对位置、普通尺寸与 DPI
    std::string dock_layout;                              // 完整停靠布局快照（停靠树、分组、选中页签、悬浮窗）
    // 提示面板显示方式与表格样式（ui.hintViewMode / ui.hintTable）
    int32_t     hint_view_mode = 0;                       // 0 = 文本显示（默认），1 = 表格显示
    std::string hint_table_line_style = "solid";          // solid / dashed / dotted / dashdot
    std::string hint_table_line_color = default_ide_hint_table_line_color();
    int32_t     hint_table_line_width = 1;                // 1..4 px
    std::string hint_table_font_family = default_ide_hint_table_font_family();
    int32_t     hint_table_font_size = 12;                // 8..32 px
    bool        hint_table_font_bold = false;             // 标签行加粗
    std::array<std::string, kIdeHintRoleCount> hint_table_colors = default_ide_hint_table_colors();
    // compiler
    uint32_t    entry_preference = 1;       // 1 = _启动窗口 (默认), 2 = _启动子程序（对齐 easycl --entry-preference <1|2>）
    std::string target_arch = "x86";        // 目标编译架构："x86" (Win32) | "x64" (Win64静态) | "linux-x64" (Linux glibc ELF)
    bool        save_backup = true;         // 存盘前保留同名 .bak 备份
    bool        save_author_info = true;    // 发布编译时写入作者信息
    bool        ask_write_deps = true;      // 非独立编译后询问写出相关库
    bool        save_before_build = true;   // 运行或编译前自动保存已命名脏工程
    bool        auto_clear_output_on_debug = true; // 调试/运行前自动清空输出面板
    std::string debug_output_file;          // 调试输出文件名（空为默认）
    bool        fast_array_access = false;  // 快速数组访问方式（true -> --no-bounds-check，false -> --bounds-check；对应 settings.json compiler.boundsCheck 取反）
    bool        dll_stack_check = true;     // DLL 堆栈检查（--dll-stack-check / --no-dll-stack-check）
    bool        check_byref = true;         // 严格参数参考传递检查（--check-byref / --no-check-byref）
    bool        check_dead_loop = true;     // 死循环代码检查（--check-dead-loop / --no-check-dead-loop）
    int32_t     noise_level = -1;           // 花指令插入级别 0..10（-1 = 未显式覆写，保存时保留 JSON 原值，生效默认 0）
    int32_t     manifest_mode = 0;          // 0 = 默认清单 (ComCtl 6.0), 1 = 不写入清单 (--no-manifest), 2 = 自定义清单 (--manifest)
    std::string custom_manifest_path;       // 自定义外部清单路径（manifest_mode == 2 时使用）
    std::vector<IdeBuildAction> pre_build_actions;                                     // 编译前有序动作列表
    std::vector<IdeBuildAction> post_build_actions = default_ide_post_build_actions(); // 编译后有序动作列表（默认预置 MD5+SHA-256 校验，可自由删改）
    bool                        run_build_actions_on_debug = false;                    // 调试运行 (F5) 时是否也执行编译事件（默认关闭）
    bool                        build_actions_explicit = false;                        // UI 或 JSON 显式配置过动作列表（允许持久化空数组 []）
    // paths
    std::string              default_output_dir;         // 默认编译输出目录（空为源码同目录）
    std::string              last_open_dir;              // 文件/目录打开对话框记忆的上次目录
    std::string              last_save_dir;              // 文件保存/另存为对话框记忆的上次目录
    std::vector<std::string> module_dirs;                // 模块搜索目录列表（同步至 paths.moduleDirs，供 easycl ResolveModuleDirs 读取）
    bool                     module_dirs_explicit = false; // UI 显式编辑过 module_dirs 时允许清空写回空数组
    // designer
    bool    show_design_grid = true;
    int32_t grid_width = 8;
    int32_t grid_height = 8;
    bool    snap_to_grid = true;
    bool    nonvisual_component_tray = true;             // 不可视功能组件放入底部独立托盘（类似 WinForms，可随时切回画布摆放）
    // editor（非字体/配色类编辑偏好）
    int32_t     auto_save_minutes = 5;
    int32_t     undo_memory_kb = 4096;
    int32_t     ime_mode = 0;                       // 0 = 首拼及全拼, 1 = 双拼, 2 = 英文（关闭拼音补全）
    bool        auto_close_pairs = true;
    bool        auto_complete = true;
    bool        auto_format = true;
    bool        decl_insert_with_defaults = false;  // Ctrl+L / 表内新建声明行是否自动填充默认名称与整数型（默认 false = 原版留空）
    bool        auto_infer_var_type = true;         // 未定义变量新建弹窗默认开启智能类型推导（默认 true）
    bool        smart_var_auto_create_silent = false; // 未定义变量不再弹窗确认，直接按推导结果自动创建（默认 false）
    bool        precompile_prompt_new_var = true;   // 语句行回车预编译时遇到未定义变量提示/自动新建（默认 true）
    bool        smart_var_prefix_routing = true;    // 未定义变量新建时按前缀自动归属全局/程序集/局部变量（默认 true）
    std::string smart_var_global_prefixes = "全_,g_";         // 自动归属全局变量的前缀列表（逗号分隔）
    std::string smart_var_asm_prefixes = "集_,程序集_,m_,c_"; // 自动归属程序集变量的前缀列表（逗号分隔）
    bool        smart_var_strip_prefix = false;     // 可选：按前缀归属创建变量后剥离变量名前缀（默认严格关闭 false）
    bool        auto_backup_enabled = true;         // 自动滚动历史备份（定时存盘与编译前保留时间戳快照）
    int32_t     auto_backup_keep_count = 10;        // 单个工程保留的历史备份最大份数（1..100）
    bool        auto_backup_on_build = true;        // 编译/运行前自动写入历史备份快照
    bool        auto_fill_param_placeholders = true;// 命令/子程序补全后自动填充参数占位并启用 Tab 槽位跳转
    bool        mouse_gestures_enabled = true;      // 启用代码区右键拖拽鼠标手势（阈值 >=36px，不影响普通右键菜单）
    // modules（顶栏快捷模块面板：新建自动加载、常用收藏、持久化加密密码、面板显示选项）
    std::vector<std::string>                     auto_load_modules;
    std::vector<std::string>                     favorite_modules;
    std::unordered_map<std::string, std::string> saved_module_passwords;
    bool                                         hide_ecom_modules = false;
    bool                                         sort_modules_by_name = false;
    bool                                         modules_settings_explicit = false;

    uint32_t effective_entry_preference() const noexcept {
        return entry_preference == 2u ? 2u : 1u;
    }
    uint32_t effective_noise_level() const noexcept {
        return (noise_level >= 0 && noise_level <= 10) ? static_cast<uint32_t>(noise_level) : 0u;
    }
};

// 将模块搜索目录列表与单行分号分隔文本互转（自动去空白与去重）
std::string join_ide_module_dirs(const std::vector<std::string>& dirs);
std::vector<std::string> split_ide_module_dirs(std::string_view raw);
// 规范化模块偏好键（去空白、统一斜杠、Windows 小写）
std::string normalize_ide_module_pref_key(std::string_view raw);

IdeGeneralSettings load_ide_general_settings(const std::string& path_override_utf8 = {});

bool save_ide_general_settings(const IdeGeneralSettings& settings,
                               std::string* out_error = nullptr,
                               const std::string& path_override_utf8 = {});

// 综合命令行 --light、ui.lightTheme 与旧版 editor.colorScheme 推导启动时的明暗主题
bool resolve_startup_light_theme(const IdeGeneralSettings& general,
                                 const IdeEditorSettings& editor,
                                 bool cli_start_light = false) noexcept;

// 最近打开的工程文件列表（存于 settings.json 中 ui.recentFiles，最新项在前，按平台去重）
std::vector<std::string> load_ide_recent_files(const std::string& path_override_utf8 = {});

bool save_ide_recent_files(const std::vector<std::string>& files,
                           std::string* out_error = nullptr,
                           const std::string& path_override_utf8 = {});

std::vector<std::string> record_ide_recent_file(const std::string& file_path_utf8,
                                                size_t max_entries = 10,
                                                const std::string& path_override_utf8 = {});

// 记录最近使用的工程模板键（如 "WinForm" / "AndroidNativeApp"，去重并置顶，最多保留 max_entries 项）
void record_ide_recent_template(IdeGeneralSettings& settings,
                                std::string_view template_key,
                                size_t max_entries = 8);

// 本地只读 SHA-256 支持库元数据缓存（避免冷启动扫描 lib/ 时执行任何未授权 .fne 代码）
struct IdeLibCacheEntry {
    std::string              sha256;
    std::string              file_name;
    std::string              name;
    std::string              guid;
    std::string              explain;
    int32_t                  major_ver = 0;
    int32_t                  minor_ver = 0;
    int32_t                  cmd_count = 0;
    int32_t                  type_count = 0;
    int32_t                  const_count = 0;
    int32_t                  win_unit_count = 0;
    uint32_t                 os_mask = 0;
    uint64_t                 ext_os_mask = 0;
    std::vector<std::string> categories;
    bool                     trusted = false; // 用户是否在支持库配置或工程信任对话框中显式授权过该 SHA-256
};

std::string resolve_ide_lib_cache_path(const std::string& settings_path_override_utf8 = {});

std::unordered_map<std::string, IdeLibCacheEntry> load_ide_lib_meta_cache(
    const std::string& cache_path_override_utf8 = {});

bool save_ide_lib_meta_cache(const std::unordered_map<std::string, IdeLibCacheEntry>& entries,
                             std::string* out_error = nullptr,
                             const std::string& cache_path_override_utf8 = {});

// ---- 外部 MCP (stdio CLI) 工具服务配置（兼容标准 {"mcpServers":{...}} 协议，作为内置 AI 的可扩展工具源） ----
struct IdeAiMcpServerConfig {
    std::string                        id;          // 唯一短名（字母/数字/下划线/短横），工具名为 mcp__<id>__<tool>
    std::string                        command;     // 可执行程序或命令名（如 npx / uvx / python / node / 绝对路径）
    std::vector<std::string>           args;        // 启动参数
    std::map<std::string, std::string> env;         // 附加环境变量（覆盖继承的当前进程环境）
    std::string                        cwd;         // 工作目录（留空则默认当前工程目录）
    bool                               enabled = true;
    int32_t                            timeout_ms = 30000; // 单次工具调用超时（5000..180000 ms）

    bool operator==(const IdeAiMcpServerConfig&) const = default;
};

// ---- 内置 AI Agent 通用协议配置（持久化到 settings.json 的 "ai" 节） ----------
struct IdeAiModelProfile {
    std::string id;                         // 稳定唯一标识（如 "default" 或 "profile_1"）
    std::string name;                       // 显示名称（如 "DeepSeek" / "Claude Sonnet"）
    std::string protocol = "openai_compat"; // "openai_compat" (/chat/completions), "anthropic" (/messages), 或 "openai_responses" (/responses)
    std::string base_url;                   // 例如 "https://api.deepseek.com/v1" 或 "http://192.168.1.x:11434/v1"
    std::string api_key;                    // 留空时运行期回退环境变量 EASYCORE_AI_API_KEY / OPENAI_API_KEY / ANTHROPIC_API_KEY
    std::string model;                      // 例如 "deepseek-chat" / "qwen-plus" / "claude-sonnet-4-5"
    int32_t     context_window = 128000;    // 上下文窗口上限（token），限制 4096..2000000
    int32_t     max_tokens = 8192;          // 单次最大输出 token，限制 16..65536
    std::string reasoning_effort = "auto";  // 思考强度："auto" | "off" | "low" | "medium" | "high" | "xhigh"
    bool        supports_vision = false;    // 是否支持多模态图片输入
    bool        allow_insecure_http = false;// 允许公网明文 http://（localhost 与局域网/私网地址已默认放行）

    bool operator==(const IdeAiModelProfile&) const = default;
};

struct IdeAiSettings {
    std::string protocol = "openai_compat"; // 与当前激活预设镜像同步，保持旧调用方 100% 兼容
    std::string base_url;                   // 例如 "https://api.deepseek.com/v1" 或 "http://192.168.1.x:11434/v1"
    std::string api_key;                    // 留空时运行期回退环境变量 EASYCORE_AI_API_KEY / OPENAI_API_KEY / ANTHROPIC_API_KEY
    std::string model;                      // 例如 "deepseek-chat" / "qwen-plus" / "claude-sonnet-4-5"
    std::string reasoning_effort = "auto";  // 与当前激活预设镜像同步："auto" | "off" | "low" | "medium" | "high" | "xhigh"
    int32_t     max_turns = 32;             // 限制 1..1000
    double      temperature = 0.2;          // 限制 0.0..2.0
    bool        auto_check = true;          // 写完代码/UI 后自动提示/执行编译校验
    bool        allow_insecure_http = false;// 与当前激活预设镜像同步

    std::vector<IdeAiModelProfile>    profiles;
    std::string                       active_profile_id;
    std::vector<IdeAiMcpServerConfig> mcp_servers;

    bool operator==(const IdeAiSettings&) const = default;
};

const IdeAiModelProfile* active_ai_profile(const IdeAiSettings& settings) noexcept;

bool switch_active_ai_profile(IdeAiSettings& settings, std::string_view id_or_name);

void sync_ai_settings_active_fields(IdeAiSettings& settings);

std::string normalize_ai_mcp_server_id(std::string_view raw);

bool parse_ai_mcp_servers_json(std::string_view json_utf8,
                               std::vector<IdeAiMcpServerConfig>& out_servers,
                               std::string* out_error = nullptr);

std::string format_ai_mcp_servers_json(const std::vector<IdeAiMcpServerConfig>& servers);

// 合并 settings.json 中的全局 MCP 配置与工程目录下可选的 .easylens/mcp.json / mcp.json（同名服务后者覆盖前者）
std::vector<IdeAiMcpServerConfig> load_effective_ai_mcp_servers(
    const IdeAiSettings& settings,
    std::string_view project_dir_utf8 = {});

IdeAiSettings load_ide_ai_settings(const std::string& path_override_utf8 = {});

bool save_ide_ai_settings(const IdeAiSettings& settings,
                          std::string* out_error = nullptr,
                          const std::string& path_override_utf8 = {});

std::string resolve_effective_ai_api_key(const IdeAiSettings& settings);

} // namespace easycore_ide::core
