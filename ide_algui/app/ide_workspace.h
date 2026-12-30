#pragma once

#include "dialog_host.h"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_completion.hpp"
#include "ide_core/ide_lib_trust.hpp"
#include "ide_core/ide_settings.hpp"
#include "eobjparse/sections/compile_conditions.hpp"

#include <algui/algui.hpp>
#include <algui/algui_extras.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace easycore_ide {

//  1) 内置复杂易语言工程展示样例（默认零参数启动即可体验完整表格/流程线/折叠/标记）

inline constexpr const char* kShowcaseAssemblyCode =
    ".版本 2\n"
    "\n"
    ".程序集 窗口程序集_启动窗口, , , 主窗体事件与核心业务逻辑（跨平台 UTF-8 源码）\n"
    ".程序集变量 窗口已初始化, 逻辑型, , , 防止重复加载配置\n"
    ".程序集变量 活动任务队列, 文本型, , 0, 待执行的后台任务清单\n"
    "\n"
    ".子程序 __启动窗口_创建完毕, , , 窗体创建完成后初始化界面与工程配置\n"
    ".局部变量 标题文本, 文本型, 静态, , 保留上次窗口标题\n"
    ".局部变量 校验结果, 整数型, , , 非零表示校验通过\n"
    ".局部变量 索引, 整数型\n"
    "\n"
    "' 初始化状态栏与多文档标签（UTF-8 直通，零转码开销）\n"
    "标题文本 ＝ #应用名称 ＋ \" · \" ＋ #构建日期\n"
    "校验结果 ＝ 计算校验值 (42, 窗口已初始化, 活动任务队列)\n"
    ".如果 (校验结果 ＞ 0 且 窗口已初始化 ＝ 假)\n"
    "    窗口已初始化 ＝ 真\n"
    "    .如果真 (取数组成员数 (活动任务队列) ＝ 0)\n"
    "        加入成员 (活动任务队列, \"加载核心支持库元数据\")  ' 实载核心支持库命令\n"
    "        加入成员 (活动任务队列, \"检查第三方 .fne 信任清单\")\n"
    "    .如果真结束\n"
    "    .计次循环首 (取数组成员数 (活动任务队列), 索引)\n"
    "        输出调试文本 (\"任务 #\" ＋ 到文本 (索引) ＋ \": \" ＋ 活动任务队列 [索引])\n"
    "    .计次循环尾 ()\n"
    ".否则\n"
    "    信息框 (\"校验失败，请检查工程配置！\", 0, 标题文本)  ' 异常分支\n"
    ".如果结束\n"
    "返回 ()\n"
    "\n"
    ".子程序 计算校验值, 整数型, 公开, 演示参数表（参考/可空/数组）与多路判断流程线\n"
    ".参数 输入数值, 整数型, , 参与计算的基准值\n"
    ".参数 状态标记, 逻辑型, 参考, 传址回写校验状态\n"
    ".参数 任务列表, 文本型, 参考 可空 数组, 可选任务数组\n"
    ".局部变量 权重, 整数型\n"
    "\n"
    ".判断开始 (输入数值 ≥ 100)\n"
    "    权重 ＝ 输入数值 × 2 ＋ 16  ' 高优先级档位\n"
    ".判断 (输入数值 ＞ 0)\n"
    "    权重 ＝ 输入数值 ＋ 8\n"
    ".默认\n"
    "    权重 ＝ 0\n"
    ".判断结束\n"
    "返回 (权重)\n";

inline constexpr const char* kEasyCoreSampleCode = kShowcaseAssemblyCode;

inline constexpr const char* kShowcaseGlobalsCode =
    ".版本 2\n"
    "\n"
    ".全局变量 全局日志级别, 整数型, 公开, , 0=静默 1=信息 2=详细\n"
    ".全局变量 活动工程路径, 文本型, , , 当前打开的 .e 文件 UTF-8 路径\n"
    ".全局变量 已信任库哈希, 文本型, 公开, 0, VS 2026 风格支持库 SHA-256 信任表\n";

inline constexpr const char* kShowcaseDataTypesCode =
    ".版本 2\n"
    "\n"
    ".数据类型 系统时间结构, 公开, 对应 Win32 SYSTEMTIME / POSIX struct tm\n"
    "    .成员 年, 短整数型, , , 完整四位年份\n"
    "    .成员 月, 短整数型, , , 1..12\n"
    "    .成员 星期, 短整数型, , , 0=周日\n"
    "    .成员 日, 短整数型, , , 1..31\n"
    "    .成员 时, 短整数型\n"
    "    .成员 分, 短整数型\n"
    "    .成员 秒, 短整数型\n"
    "    .成员 毫秒, 短整数型\n"
    "\n"
    ".数据类型 工程诊断项, , 编译与语法检查条目\n"
    "    .成员 错误码, 文本型\n"
    "    .成员 所在行, 整数型\n"
    "    .成员 说明文本, 文本型, 传址, , 指向 UTF-8 描述串\n";

inline constexpr const char* kShowcaseDllCode =
    ".版本 2\n"
    "\n"
    ".DLL命令 取系统本地时间, , 公开, 演示动态库命令声明表（支持 .dll / .so / .dylib）\n"
    ".DLL库 kernel32.dll\n"
    ".DLL入口 GetLocalTime\n"
    ".DLL参数 系统时间, 系统时间结构, 传址, , 输出当前系统时间\n"
    "\n"
    ".DLL命令 弹出系统提示音, 逻辑型, , 调用系统蜂鸣器\n"
    ".DLL库 user32.dll\n"
    ".DLL入口 MessageBeep\n"
    ".DLL参数 提示类型, 整数型, , , 0xFFFFFFFF 为标准提示音\n";

inline constexpr const char* kShowcaseConstantsCode =
    ".版本 2\n"
    "\n"
    ".常量 应用名称, \"易镜\", 公开, 主窗口标题前缀\n"
    ".常量 构建日期, [2026年12月4日], 公开, 发行日期常量\n"
    ".常量 默认超时毫秒, 3000, , 后台编译与设计宿主通信超时\n"
    ".常量 启用安全信任门禁, 真, 公开, 打开未知 .e 或第三方支持库前强制确认\n";

inline constexpr const char* kShowcaseResourcesCode =
    ".版本 2\n"
    "\n"
    ".图片资源 启动图标, <PNG 图标 1024 字节>, 公开, 窗口左上角主图标\n"
    ".图片资源 工具条图集, <PNG 图集 16x16 x 34>, , IDE 标准与对齐工具条图标\n"
    ".声音资源 编译完成提示音, <WAV 音频 8192 字节>, , 编译成功播放\n";

//  2) 代码编辑器统一主题 & 694 条核心支持库高亮词表

inline void populate_krnln_syntax_words(alg_widget ce, const core::SdkMetadataIndex* sdk = nullptr,
                                        edk::abi::OsFlag target_os = edk::abi::OsFlag::Windows) {
    if (!ce) return;
    static const char* const kKwWords[] = {
        "如果", "否则", "如果结束", "如果真", "如果真结束",
        "判断开始", "判断", "默认", "判断结束",
        "条件判断开始", "条件判断", "条件默认", "条件判断结束",
        "计次循环首", "计次循环尾", "判断循环首", "判断循环尾",
        "循环判断首", "循环判断尾", "变量循环首", "变量循环尾",
        "返回", "结束", "跳出循环", "到循环尾", "真", "假", "且", "或", "非"
    };
    auto is_krnln_op_word = [](std::string_view w) noexcept {
        return w == "相乘" || w == "相除" || w == "整除" || w == "求余数" ||
               w == "相加" || w == "相减" || w == "负" || w == "等于" ||
               w == "不等于" || w == "小于" || w == "大于" ||
               w == "小于或等于" || w == "大于或等于" || w == "近似等于" ||
               w == "并且" || w == "或者" || w == "赋值";
    };
    std::vector<const char*> func_words;
    std::unordered_set<std::string_view> seen;
    if (sdk) {
        func_words.reserve(sdk->commands().size());
        seen.reserve(sdk->commands().size());
        for (const auto& cmd : sdk->commands()) {
            if (cmd.name.empty()) continue;
            if (edk::abi::HasFlag(cmd.state, edk::abi::CommandState::Hidden | edk::abi::CommandState::Error)) continue;
            if (cmd.hidden && cmd.category != -1) continue;
            if (!core::is_command_supported_on_os(cmd, target_os, sdk->has_live_lib_info(cmd.library_slot))) continue;
            if (is_krnln_op_word(cmd.name)) continue;
            if (seen.insert(cmd.name).second) {
                func_words.push_back(cmd.name.c_str());
            }
        }
    }
    algui_code_editor_set_words(ce, 0, kKwWords, static_cast<int32_t>(sizeof(kKwWords) / sizeof(kKwWords[0])));
    algui_code_editor_set_words(ce, 1, func_words.data(), static_cast<int32_t>(func_words.size()));
}

inline void apply_code_editor_theme(alg_widget ce, bool lt,
                                    const core::IdeEditorSettings* settings = nullptr) {
    if (!ce) return;
    const core::IdeCodeColorScheme pal = settings
        ? core::resolve_effective_code_colors(*settings, lt)
        : core::preset_ide_code_colors({}, lt);
    auto parse_c = [](std::string_view hex, alg_color fb) noexcept -> alg_color {
        uint8_t r = 0, g = 0, b = 0, a = 255;
        if (core::parse_ide_hex_color(hex, r, g, b, a)) return {r, g, b, a};
        return fb;
    };

    const alg_color bg = parse_c(pal.background, lt ? alg_color{255, 255, 255, 255} : alg_color{30, 30, 30, 255});
    const bool dark_bg = (static_cast<int>(bg.r) * 299 + static_cast<int>(bg.g) * 587 + static_cast<int>(bg.b) * 114) < 128000;
    const alg_color act_row = parse_c(pal.active_row, lt ? alg_color{238, 243, 250, 255} : alg_color{40, 40, 42, 255});
    const auto* profile = settings ? settings->active_profile() : nullptr;
    const std::string_view base = profile ? std::string_view(profile->base) :
        settings ? std::string_view(settings->color_scheme) : std::string_view{};
    const bool classic = dark_bg && (base.empty() || base == "classic_dark" || base == "classic_light");
    alg_widget_set_style_number(ce, ALGUI_STYLE_CODE_COMPACT, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(ce, ALGUI_CODE_HEADER_COLOR, parse_c(pal.header, {}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_HEADER_TEXT_COLOR, parse_c(pal.header_text, {}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_RULE_COLOR, parse_c(pal.rule, {}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_GUTTER_COLOR, parse_c(pal.gutter, {}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_LINE_NUMBER_COLOR, parse_c(pal.line_number, {}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_GLOBAL_COLOR, parse_c(pal.global_variable, {}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_MEMBER_COLOR, parse_c(pal.member, {}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_PARAMETER_COLOR, parse_c(pal.parameter, {}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_INACTIVE_COLOR, parse_c(pal.inactive, {}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_MACRO_COLOR,
        parse_c(pal.macro, lt ? alg_color{136, 23, 152, 255} : alg_color{210, 140, 232, 255}));
    alg_widget_set_style_color_all(ce, ALG_STYLE_BACKGROUND, bg);
    alg_widget_set_style_color_all(ce, ALG_STYLE_TEXT_COLOR,
        parse_c(pal.text, lt ? alg_color{0, 0, 0, 255} : alg_color{228, 228, 228, 255}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_KEYWORD_COLOR,
        parse_c(pal.keyword, lt ? alg_color{0, 0, 255, 255} : alg_color{86, 156, 214, 255}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_TYPE_COLOR,
        parse_c(pal.type, lt ? alg_color{0, 0, 255, 255} : alg_color{78, 201, 176, 255}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_FUNCTION_COLOR,
        parse_c(pal.function, lt ? alg_color{128, 0, 0, 255} : alg_color{220, 220, 170, 255}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_VARIABLE_COLOR,
        parse_c(pal.variable, lt ? alg_color{0, 0, 0, 255} : alg_color{156, 220, 254, 255}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_CONSTANT_COLOR,
        parse_c(pal.constant, lt ? alg_color{0, 0, 128, 255} : alg_color{197, 134, 192, 255}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_STRING_COLOR,
        parse_c(pal.string, lt ? alg_color{0, 128, 128, 255} : alg_color{206, 145, 120, 255}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_NUMBER_COLOR,
        parse_c(pal.number, lt ? alg_color{128, 0, 0, 255} : alg_color{181, 206, 168, 255}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_COMMENT_COLOR,
        parse_c(pal.comment, lt ? alg_color{0, 128, 0, 255} : alg_color{106, 153, 85, 255}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_SELECTION_COLOR,
        parse_c(pal.selection, lt ? alg_color{173, 214, 255, 160} : alg_color{38, 79, 120, 185}));
    alg_widget_set_style_color_all(ce, ALGUI_CODE_ACTIVE_ROW_COLOR, act_row);
    alg_widget_set_style_color_all(ce, ALGUI_CODE_ACTIVE_ROW_BORDER_COLOR, parse_c(pal.active_border, act_row));

    // 保留内置方案按嵌套层级换色的行为。用户指定统一颜色时覆盖所有层级。
    auto set_palette = [ce, parse_c](int kind, const std::string& hex, std::array<alg_color, 3> colors) {
        const auto c = parse_c(hex, colors[0]);
        const auto& first = colors[0];
        const bool same = c.r == first.r && c.g == first.g && c.b == first.b && c.a == first.a;
        algui_code_editor_set_palette(ce, kind, same ? colors.data() : &c, same ? 3 : 1);
    };
    if (!dark_bg) {
        set_palette(0, pal.flow, {{{92,126,168,255}, {148,92,168,255}, {42,140,120,255}}});
        set_palette(1, pal.bracket, {{{141,58,168,255}, {32,119,113,255}, {177,77,34,255}}});
    } else if (classic) {
        set_palette(0, pal.flow, {{{91,137,181,255}, {105,151,193,255}, {120,164,206,255}}});
        set_palette(1, pal.bracket, {{{192,204,218,255}, {117,183,236,255}, {227,174,119,255}}});
    } else {
        set_palette(0, pal.flow, {{{116,148,196,255}, {168,130,214,255}, {92,178,158,255}}});
        set_palette(1, pal.bracket, {{{255,215,0,255}, {218,112,214,255}, {86,156,214,255}}});
    }
    alg_widget_invalidate(ce);
}

//  3) 实时源码提取、VS 2026 彩色徽章补全浮层（IntelliSense）与实时参数签名提示（Signature Help）

inline std::string export_code_editor_source_utf8(alg_widget editor) {
    if (!editor) return {};
    const size_t sz = algui_code_editor_export_source(editor, nullptr, 0);
    if (sz == 0) return {};
    std::string src(sz, '\0');
    const size_t got = algui_code_editor_export_source(editor, src.data(), sz);
    if (got == 0) return {};
    if (got < src.size()) src.resize(got);
    while (!src.empty() && src.back() == '\0') src.pop_back();
    return src;
}

struct LiveEditorContext {
    const eobjparse::sections::Handler* handler = nullptr;
    core::CompletionCellRole            role = core::CompletionCellRole::Statement;
    bool                                suppress_completion = false;
    std::string                         live_active_source;
    std::string                         live_active_sub;
    edk::attrs::TargetMask              attr_target = edk::attrs::TargetMask::All;
    std::string                         attr_name;
};

inline edk::attrs::TargetMask decl_kind_to_attr_target(int32_t dk) noexcept {
    using edk::attrs::TargetMask;
    switch (dk) {
        case ALGUI_CODE_DECL_ASSEMBLY:     return TargetMask::Assembly;
        case ALGUI_CODE_DECL_CLASS:        return TargetMask::Class;
        case ALGUI_CODE_DECL_ASSEMBLY_VAR: return TargetMask::AssemblyVar;
        case ALGUI_CODE_DECL_SUB:          return TargetMask::Handler;
        case ALGUI_CODE_DECL_PARAM:        return TargetMask::Param;
        case ALGUI_CODE_DECL_LOCAL:        return TargetMask::Local;
        case ALGUI_CODE_DECL_GLOBAL:       return TargetMask::Global;
        case ALGUI_CODE_DECL_DATA_TYPE:    return TargetMask::DataType;
        case ALGUI_CODE_DECL_MEMBER:       return TargetMask::Member;
        case ALGUI_CODE_DECL_DLL_CMD:      return TargetMask::DllCommand;
        case ALGUI_CODE_DECL_DLL_PARAM:    return TargetMask::DllParam;
        default:                           return TargetMask::All;
    }
}

inline int32_t decl_kind_attr_name_col(int32_t dk) noexcept {
    switch (dk) {
        case ALGUI_CODE_DECL_DATA_TYPE:    return 2;
        case ALGUI_CODE_DECL_ASSEMBLY:
        case ALGUI_CODE_DECL_CLASS:
        case ALGUI_CODE_DECL_SUB:
        case ALGUI_CODE_DECL_PARAM:
        case ALGUI_CODE_DECL_DLL_CMD:      return 3;
        case ALGUI_CODE_DECL_ASSEMBLY_VAR:
        case ALGUI_CODE_DECL_LOCAL:
        case ALGUI_CODE_DECL_GLOBAL:
        case ALGUI_CODE_DECL_MEMBER:
        case ALGUI_CODE_DECL_DLL_PARAM:    return 4;
        case ALGUI_CODE_DECL_ATTRIBUTE:    return 0;
        default:                           return -1;
    }
}

inline void detect_live_editor_context(alg_widget editor,
                                       int32_t row,
                                       int32_t col,
                                       const eobjparse::Project& proj,
                                       const eobjparse::sections::Assembly* cur_asm,
                                       LiveEditorContext& out) {
    out = {};
    if (!editor) return;
    out.live_active_source = export_code_editor_source_utf8(editor);
    if (row < 0) return;

    const int32_t dk = algui_code_editor_row_decl_kind(editor, row);
    if (dk == ALGUI_CODE_DECL_ATTRIBUTE) {
        int32_t host_dk = ALGUI_CODE_DECL_ATTRIBUTE;
        for (int32_t r = row - 1; r >= 0; --r) {
            const int32_t pdk = algui_code_editor_row_decl_kind(editor, r);
            if (pdk == ALGUI_CODE_DECL_ATTRIBUTE) continue;
            if (pdk != ALGUI_CODE_DECL_NONE) host_dk = pdk;
            break;
        }
        const int32_t attr_nc = decl_kind_attr_name_col(host_dk);
        if (attr_nc >= 0 && col == attr_nc) {
            out.role = core::CompletionCellRole::AttrName;
            out.attr_target = decl_kind_to_attr_target(host_dk);
        } else if (attr_nc >= 0 && col == attr_nc + 1) {
            out.role = core::CompletionCellRole::AttrValue;
            out.attr_target = decl_kind_to_attr_target(host_dk);
            if (const char* nm = algui_code_editor_cell_text(editor, row, attr_nc)) {
                out.attr_name = nm;
            }
        } else {
            out.suppress_completion = true;
        }
    } else if (dk != ALGUI_CODE_DECL_NONE) {
        const int32_t attr_nc = decl_kind_attr_name_col(dk);
        if (attr_nc >= 0 && col == attr_nc) {
            out.role = core::CompletionCellRole::AttrName;
            out.attr_target = decl_kind_to_attr_target(dk);
        } else if (attr_nc >= 0 && col == attr_nc + 1) {
            out.role = core::CompletionCellRole::AttrValue;
            out.attr_target = decl_kind_to_attr_target(dk);
            if (const char* nm = algui_code_editor_cell_text(editor, row, attr_nc)) {
                out.attr_name = nm;
            }
        } else if (col == 1) {
            switch (dk) {
                case ALGUI_CODE_DECL_PARAM:
                case ALGUI_CODE_DECL_LOCAL:
                case ALGUI_CODE_DECL_GLOBAL:
                case ALGUI_CODE_DECL_ASSEMBLY_VAR:
                case ALGUI_CODE_DECL_MEMBER:
                case ALGUI_CODE_DECL_DLL_PARAM:
                    out.role = core::CompletionCellRole::TypeDecl;
                    break;
                case ALGUI_CODE_DECL_SUB:
                case ALGUI_CODE_DECL_DLL_CMD:
                    out.role = core::CompletionCellRole::ReturnTypeDecl;
                    break;
                case ALGUI_CODE_DECL_CLASS:
                    out.role = core::CompletionCellRole::BaseClassDecl;
                    break;
                case ALGUI_CODE_DECL_ASSEMBLY:
                    if (cur_asm && cur_asm->IsClass()) {
                        out.role = core::CompletionCellRole::BaseClassDecl;
                    } else {
                        out.suppress_completion = true;
                    }
                    break;
                default:
                    out.suppress_completion = true;
                    break;
            }
        } else {
            // 声明行的名称/标志/数组/备注列不弹语句补全，避免打断新变量命名与数组维度输入
            out.suppress_completion = true;
        }
    }

    // 向上扫描最近的 .子程序 声明行，获取实时未保存的子程序名
    for (int32_t r = row; r >= 0; --r) {
        if (algui_code_editor_row_decl_kind(editor, r) == ALGUI_CODE_DECL_SUB) {
            const char* c0 = algui_code_editor_cell_text(editor, r, 0);
            if (c0 && c0[0]) {
                out.live_active_sub = c0;
                break;
            }
        }
    }
    if (!out.live_active_sub.empty()) {
        for (const auto& h : proj.program.handlers) {
            if ((!cur_asm || h.assembly == cur_asm->id) && h.name == out.live_active_sub) {
                out.handler = &h;
                break;
            }
        }
    }
}

struct CompletionKindVisual {
    const char* glyph;
    alg_color   badge_bg;
    alg_color   badge_bd;
    alg_color   badge_fg;
};

inline CompletionKindVisual completion_kind_visual(core::CompletionKind kind, bool lt) {
    switch (kind) {
        case core::CompletionKind::Command:
            return lt ? CompletionKindVisual{"f", {240, 232, 255, 255}, {154, 114, 224, 255}, {102, 54, 186, 255}}
                      : CompletionKindVisual{"f", {72, 52, 118, 255},   {166, 130, 242, 255}, {218, 194, 255, 255}};
        case core::CompletionKind::LocalVar:
            return lt ? CompletionKindVisual{"v", {224, 243, 255, 255}, {44, 136, 208, 255},  {10, 92, 166, 255}}
                      : CompletionKindVisual{"v", {28, 72, 108, 255},   {82, 182, 242, 255},  {158, 222, 255, 255}};
        case core::CompletionKind::Param:
            return lt ? CompletionKindVisual{"p", {228, 238, 255, 255}, {64, 118, 214, 255},  {28, 78, 178, 255}}
                      : CompletionKindVisual{"p", {36, 66, 114, 255},   {104, 162, 244, 255}, {178, 212, 255, 255}};
        case core::CompletionKind::AssemblyVar:
            return lt ? CompletionKindVisual{"a", {222, 246, 250, 255}, {34, 148, 168, 255},  {12, 110, 128, 255}}
                      : CompletionKindVisual{"a", {30, 80, 92, 255},    {76, 194, 214, 255},  {150, 232, 244, 255}};
        case core::CompletionKind::GlobalVar:
            return lt ? CompletionKindVisual{"g", {224, 248, 238, 255}, {36, 154, 114, 255},  {16, 116, 80, 255}}
                      : CompletionKindVisual{"g", {34, 84, 70, 255},    {84, 206, 164, 255},  {156, 242, 210, 255}};
        case core::CompletionKind::Constant:
            return lt ? CompletionKindVisual{"#", {248, 232, 252, 255}, {154, 58, 174, 255},  {136, 23, 152, 255}}
                      : CompletionKindVisual{"#", {78, 42, 84, 255},    {197, 134, 192, 255}, {236, 184, 232, 255}};
        case core::CompletionKind::Type:
            return lt ? CompletionKindVisual{"T", {222, 248, 242, 255}, {34, 154, 134, 255},  {14, 114, 98, 255}}
                      : CompletionKindVisual{"T", {28, 82, 74, 255},    {78, 202, 178, 255},  {136, 238, 216, 255}};
        case core::CompletionKind::Member:
            return lt ? CompletionKindVisual{"P", {228, 242, 255, 255}, {66, 138, 214, 255},  {22, 94, 172, 255}}
                      : CompletionKindVisual{"P", {38, 70, 108, 255},   {108, 180, 242, 255}, {178, 220, 255, 255}};
        case core::CompletionKind::Keyword:
        default:
            return lt ? CompletionKindVisual{"K", {232, 236, 255, 255}, {86, 104, 208, 255},  {52, 68, 172, 255}}
                      : CompletionKindVisual{"K", {52, 58, 114, 255},   {126, 146, 240, 255}, {182, 198, 255, 255}};
    }
}

inline constexpr uint32_t kOverlayShadowMagic = 0x4F565348u; // "OVSH"

inline void invalidate_overlay_shadow_on_parent(alg_widget w) {
    if (!w) return;
    alg_widget parent = alg_widget_parent(w);
    if (parent) {
        const alg_rect b = alg_widget_get_bounds(w);
        if (b.w > 0.0f && b.h > 0.0f) {
            const alg_rect exp{b.x - 18.0f, b.y - 12.0f, b.w + 36.0f, b.h + 32.0f};
            alg_widget_invalidate_rect(parent, &exp);
            return;
        }
    }
    alg_widget_invalidate(w);
}

struct OverlayShadowState {
    uint32_t   magic = 0;
    float      pad_x = 18.0f;
    float      pad_top = 10.0f;
    float      pad_bot = 20.0f;
    float      radius = 6.0f;
    bool       light_theme = false;
    alg_spring fade{};
};

inline int32_t ALG_CALL overlay_shadow_proc(alg_widget self, int32_t event,
                                            const alg_widget_event_info* info, void*) {
    void* raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* st = new (raw) OverlayShadowState();
        st->magic = kOverlayShadowMagic;
        alg_spring_init(&st->fade, 1.0f, 0.12f, 1.0f);
        return 1;
    }
    auto* st = static_cast<OverlayShadowState*>(raw);
    if (event == ALG_WE_DESTROY) {
        st->~OverlayShadowState();
        return 0;
    }
    if (st->magic != kOverlayShadowMagic) return 0;
    if (event == ALG_WE_TICK) {
        const float dt = (info && info->delta > 0.0f) ? std::clamp(info->delta, 1.0f, 50.0f) : 16.0f;
        const int32_t active = alg_spring_step(&st->fade, dt);
        invalidate_overlay_shadow_on_parent(self);
        return active;
    }
    if (event != ALG_WE_PAINT || !info || !info->canvas) return 0;

    const float alpha = std::clamp(st->fade.value, 0.0f, 1.0f);
    if (alpha <= 0.01f) return 1;
    const alg_rect b = alg_widget_get_bounds(self);
    const alg_rect card{
        b.x + st->pad_x,
        b.y + st->pad_top,
        std::max(1.0f, b.w - st->pad_x * 2.0f),
        std::max(1.0f, b.h - st->pad_top - st->pad_bot)
    };
    const uint8_t sh_a = static_cast<uint8_t>(std::lround(
        std::clamp((st->light_theme ? 42.0f : 112.0f) * alpha, 0.0f, 255.0f)));
    alg_canvas_draw_round_rect_shadow(info->canvas, &card, st->radius, 0.0f, 6.0f, 14.0f, 0.0f,
                                      alg_color{0, 0, 0, sh_a});
    return 1;
}

inline void ensure_overlay_shadow_class_registered(alg_engine engine) {
    if (!engine) return;
    alg_widget_class cls{};
    cls.struct_size = sizeof(cls);
    cls.class_name_utf8 = "easycore.overlay_shadow";
    cls.user_data_size = static_cast<uint32_t>(sizeof(OverlayShadowState));
    cls.flags = 0u; // 纯视觉阴影层：不拦截指针、不抢焦点
    cls.cursor = ALG_CURSOR_ARROW;
    cls.proc = &overlay_shadow_proc;
    (void)alg_widget_class_register(engine, &cls);
}

struct IntelliSenseOverlay {
    alg_widget shadow_bg = 0;
    alg_widget box = 0;
    alg_widget header_bar = 0;
    alg_widget header = 0;
    alg_widget list = 0;
    alg_widget footer_bar = 0;
    alg_widget footer = 0;
    alg_widget target_editor = 0;
    std::string full_draft;
    size_t      replace_start = 0;
    size_t      replace_end = 0;
    std::string context_label;
    std::string query_display_text;
    std::vector<core::CompletionCandidate> items;
    int32_t     selected_index = -1;
    bool        keyboard_engaged = false;
    bool        top_is_exact_expand = false;
    bool        auto_fill_params = true;
    bool        light_theme = false;
    bool        syncing_selection = false;
    bool        applying = false;
    std::function<void(alg_widget)> on_after_apply;
    std::function<std::string(alg_widget, std::string_view, const core::CompletionCandidate&, int32_t&)> build_call_parens;

    static int32_t ALG_CALL draw_candidate_cell(alg_widget widget, alg_canvas* canvas,
                                                int32_t id, int32_t column,
                                                const alg_rect* cell_rect, void* user) {
        auto* self = static_cast<IntelliSenseOverlay*>(user);
        if (!self || !canvas || !cell_rect || id < 0 ||
            static_cast<size_t>(id) >= self->items.size()) {
            return 0;
        }
        const auto& it = self->items[static_cast<size_t>(id)];
        const bool sel = (id == self->selected_index);
        const bool soft_top = (!self->keyboard_engaged && id == 0);
        const bool lt = self->light_theme;
        const CompletionKindVisual kv = completion_kind_visual(it.kind, lt);

        alg_canvas_push_clip_rect(canvas, cell_rect);

        if (!sel && soft_top) {
            const alg_color wash = lt ? alg_color{232, 238, 252, 115} : alg_color{62, 74, 108, 92};
            alg_canvas_fill_rect(canvas, cell_rect, wash);
            if (column == 0) {
                const alg_rect rail{
                    cell_rect->x,
                    cell_rect->y + 3.0f,
                    2.5f,
                    std::max(0.0f, cell_rect->h - 6.0f)
                };
                const alg_color rail_c = lt ? alg_color{99, 82, 220, 175} : alg_color{142, 132, 248, 185};
                alg_canvas_fill_round_rect(canvas, &rail, 1.25f, rail_c);
            }
        }

        if (column == 0) {
            // 16×16 彩色圆角分类徽章 + 符号名称
            const float bs = 16.0f;
            const alg_rect br{
                cell_rect->x + 6.0f,
                cell_rect->y + (cell_rect->h - bs) * 0.5f,
                bs, bs
            };
            alg_canvas_fill_round_rect(canvas, &br, 3.5f, kv.badge_bg);
            alg_canvas_stroke_round_rect(canvas, &br, 3.5f, kv.badge_bd, 1.0f);
            alg_canvas_draw_text_sized(canvas, widget, kv.glyph, &br, kv.badge_fg,
                                       ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.0f);

            const alg_rect tr{
                br.x + br.w + 7.0f,
                cell_rect->y,
                std::max(0.0f, cell_rect->w - (br.w + 17.0f)),
                cell_rect->h
            };
            const alg_color fg = sel
                ? (lt ? alg_color{18, 22, 42, 255} : alg_color{255, 255, 255, 255})
                : (soft_top
                    ? (lt ? alg_color{24, 28, 44, 255} : alg_color{244, 246, 252, 255})
                    : (lt ? alg_color{28, 30, 38, 255} : alg_color{236, 238, 244, 255}));
            if (sel) {
                alg_canvas_draw_text_weighted(canvas, widget, it.label.c_str(), &tr, fg,
                                              ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 600);
            } else if (soft_top) {
                alg_canvas_draw_text_weighted(canvas, widget, it.label.c_str(), &tr, fg,
                                              ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 500);
            } else {
                alg_canvas_draw_text(canvas, widget, it.label.c_str(), &tr, fg,
                                     ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
            }
        } else if (column == 1) {
            const alg_rect tr{
                cell_rect->x + 4.0f,
                cell_rect->y,
                std::max(0.0f, cell_rect->w - 8.0f),
                cell_rect->h
            };
            const alg_color fg = sel
                ? (lt ? alg_color{48, 56, 86, 255}  : alg_color{224, 232, 248, 255})
                : (lt ? alg_color{96, 100, 116, 255} : alg_color{172, 178, 192, 255});
            alg_canvas_draw_text(canvas, widget, it.detail.c_str(), &tr, fg,
                                 ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        } else if (column == 2) {
            if (!it.kind_tag.empty()) {
                const float ph = 17.0f;
                const float pw = std::min(cell_rect->w - 16.0f, 76.0f);
                const alg_rect pr{
                    cell_rect->x + std::max(2.0f, cell_rect->w - pw - 12.0f),
                    cell_rect->y + (cell_rect->h - ph) * 0.5f,
                    std::max(24.0f, pw),
                    ph
                };
                alg_color pbg = kv.badge_bg;
                pbg.a = lt ? 235 : 205;
                alg_color pbd = kv.badge_bd;
                pbd.a = lt ? 160 : 155;
                alg_canvas_fill_round_rect(canvas, &pr, 4.0f, pbg);
                alg_canvas_stroke_round_rect(canvas, &pr, 4.0f, pbd, 1.0f);
                alg_canvas_draw_text_sized(canvas, widget, it.kind_tag.c_str(), &pr, kv.badge_fg,
                                           ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.0f);
            }
        }

        alg_canvas_pop_clip(canvas);
        return 1;
    }

    void ensure_created(alg_window win) {
        if (box || !win) return;
        alg_widget root = alg_window_root(win);
        const alg_rect zero{0, 0, 0, 0};
        ensure_overlay_shadow_class_registered(alg_widget_engine(root));
        shadow_bg = alg_widget_create_ex(root, "easycore.overlay_shadow", &zero);
        if (shadow_bg) {
            alg_widget_set_visible(shadow_bg, 0);
            alg_widget_set_focusable(shadow_bg, 0);
        }
        box = alg_widget_create_ex(root, ALGUI_CLASS_COLUMN, &zero);
        alg_widget_set_visible(box, 0);
        alg_widget_set_focusable(box, 0);
        alg_widget_set_style_number(box, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(box, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
        algui::Column(box).padding(1.0f).gap(0.0f);

        header_bar = alg_widget_create_ex(box, ALGUI_CLASS_ROW, &zero);
        alg_widget_set_focusable(header_bar, 0);
        algui::Row(header_bar).padding(4.0f).gap(0.0f);
        algui::layout_item(header_bar).height(24.0f);
        header = alg_label_create(header_bar, &zero, "");
        algui::layout_item(header).flex_grow(1.0f).height(16.0f);
        alg_widget_set_font_size(header, 11.5f);
        alg_widget_set_style_number(header, ALG_STYLE_PADDING_X, 6.0f, ALG_STYLE_ANY_STATE);

        list = alg_widget_create_ex(box, ALGUI_CLASS_LIST_VIEW, &zero);
        alg_widget_set_focusable(list, 0);
        algui::layout_item(list).flex_grow(1.0f);
        alg_widget_set_font_size(list, 12.0f);
        const alg_list_column cols[3] = {
            {"命令 / 符号", 178.0f, 112.0f, ALG_ALIGN_LEFT, 0, ALG_LIST_CELL_TEXT},
            {"参数签名 / 说明", 272.0f, 140.0f, ALG_ALIGN_LEFT, 0, ALG_LIST_CELL_TEXT},
            {"来源", 94.0f, 64.0f, ALG_ALIGN_RIGHT, 0, ALG_LIST_CELL_TEXT},
        };
        algui::ListView(list)
            .column_defs(cols, 3)
            .row_height(25.0f)
            .header_height(0.0f)
            .on_select([](alg_widget, int32_t row, void* u) {
                auto* self = static_cast<IntelliSenseOverlay*>(u);
                if (!self || self->syncing_selection || row < 0 ||
                    static_cast<size_t>(row) >= self->items.size()) return;
                self->keyboard_engaged = true;
                self->selected_index = row;
                self->apply_completion(static_cast<size_t>(row));
            }, this);
        algui_list_view_on_draw_cell(list, &IntelliSenseOverlay::draw_candidate_cell, this);

        // VS 2026 风格底部 QuickInfo 完整签名栏（显示 〈返回类型〉 名称 (参数列表) [来源]）
        footer_bar = alg_widget_create_ex(box, ALGUI_CLASS_ROW, &zero);
        alg_widget_set_focusable(footer_bar, 0);
        algui::Row(footer_bar).padding(6.0f).gap(0.0f);
        algui::layout_item(footer_bar).height(34.0f);
        footer = alg_label_create(footer_bar, &zero, "");
        algui::layout_item(footer).flex_grow(1.0f).height(22.0f);
        alg_widget_set_font_size(footer, 11.5f);
        alg_widget_set_style_number(footer, ALG_STYLE_PADDING_X, 6.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_text_ellipsis(footer, 1);
    }

    void apply_theme(bool lt) {
        light_theme = lt;
        if (shadow_bg) {
            if (auto* sh = static_cast<OverlayShadowState*>(alg_widget_user_data(shadow_bg));
                sh && sh->magic == kOverlayShadowMagic) {
                sh->light_theme = lt;
            }
            alg_widget_invalidate(shadow_bg);
        }
        if (!box) return;
        alg_widget_set_style_color_all(box, ALG_STYLE_BACKGROUND,
            lt ? alg_color{250, 250, 254, 255} : alg_color{37, 37, 42, 255});
        alg_widget_set_style_color_all(box, ALG_STYLE_BORDER_COLOR,
            lt ? alg_color{176, 180, 200, 255} : alg_color{92, 96, 114, 255});
        if (header_bar) {
            alg_widget_set_style_color_all(header_bar, ALG_STYLE_BACKGROUND,
                lt ? alg_color{236, 236, 246, 255} : alg_color{46, 46, 54, 255});
        }
        alg_widget_set_style_color_all(header, ALG_STYLE_TEXT_COLOR,
            lt ? alg_color{78, 66, 158, 255} : alg_color{188, 180, 248, 255});
        alg_widget_set_style_color_all(list, ALG_STYLE_BACKGROUND,
            lt ? alg_color{255, 255, 255, 255} : alg_color{33, 34, 39, 255});
        alg_widget_set_style_color_all(list, ALGUI_STYLE_LIST_TEXT_COLOR,
            lt ? alg_color{30, 30, 36, 255} : alg_color{234, 234, 240, 255});
        alg_widget_set_style_color_all(list, ALGUI_STYLE_LIST_STRIPE,
            lt ? alg_color{249, 249, 253, 255} : alg_color{38, 39, 45, 255});
        alg_widget_set_style_color_all(list, ALGUI_STYLE_LIST_SELECT_COLOR,
            lt ? alg_color{218, 228, 252, 255} : alg_color{54, 78, 128, 255});
        if (footer_bar) {
            alg_widget_set_style_color_all(footer_bar, ALG_STYLE_BACKGROUND,
                lt ? alg_color{242, 244, 250, 255} : alg_color{42, 44, 52, 255});
        }
        if (footer) {
            alg_widget_set_style_color_all(footer, ALG_STYLE_TEXT_COLOR,
                lt ? alg_color{42, 48, 68, 255} : alg_color{214, 222, 238, 255});
        }
    }

    void update_header_text() {
        if (!header) return;
        std::string hdr = "IntelliSense · " + context_label;
        if (!query_display_text.empty()) hdr += " · “" + query_display_text + "”";
        hdr += " (" + std::to_string(items.size()) +
               (keyboard_engaged ? " 项 · ↑↓选择 · Enter/空格上屏 · Esc关闭)"
                                 : (top_is_exact_expand
                                        ? " 项 · 空格直接上屏 · Tab/↓进入蓝选 · Enter自动展开 · Esc关闭)"
                                        : " 项 · 空格上屏首项 · Tab/↓进入蓝选 · Enter正常提交 · Esc关闭)"));
        alg_widget_set_text(header, hdr.c_str());
    }

    void update_footer_for_selection() {
        if (!footer || items.empty()) return;
        if (!keyboard_engaged || selected_index < 0 ||
            static_cast<size_t>(selected_index) >= items.size()) {
            const auto& first = items[0];
            std::string hint = top_is_exact_expand
                ? ("精准匹配「" + first.label + "」（空格直接上屏 · Tab/↓进入蓝选 · Enter自动展开）")
                : ("首项候选「" + first.label + "」（空格直接上屏 · Tab/↓进入蓝选 · Enter按正常语句提交）");
            alg_widget_set_text(footer, hint.c_str());
            alg_widget_invalidate(footer);
            return;
        }
        const auto& it = items[static_cast<size_t>(selected_index)];
        std::string info;
        if (!it.return_type.empty()) {
            info += "〈";
            info += it.return_type;
            info += "〉 ";
        }
        info += it.label;
        if (!it.detail.empty()) {
            info += " ";
            info += it.detail;
        }
        if (!it.kind_tag.empty()) {
            info += "   [";
            info += it.kind_tag;
            info += "]";
        }
        alg_widget_set_text(footer, info.c_str());
        alg_widget_invalidate(footer);
    }

    void select_index(int32_t idx) {
        if (items.empty() || !list) return;
        const int32_t n = static_cast<int32_t>(items.size());
        keyboard_engaged = true;
        selected_index = std::clamp(idx, 0, n - 1);
        syncing_selection = true;
        algui_list_view_set_selected(list, selected_index);
        algui_list_view_scroll_to_row(list, selected_index);
        syncing_selection = false;
        update_header_text();
        update_footer_for_selection();
        alg_widget_invalidate(box);
    }

    void move_selection(int32_t delta, bool wrap) {
        if (items.empty()) return;
        const int32_t n = static_cast<int32_t>(items.size());
        if (!keyboard_engaged || selected_index < 0) {
            select_index(delta >= 0 ? 0 : (wrap ? (n - 1) : 0));
            return;
        }
        int32_t next = selected_index + delta;
        if (wrap) {
            next %= n;
            if (next < 0) next += n;
        } else {
            next = std::clamp(next, 0, n - 1);
        }
        select_index(next);
    }

    bool owns_widget(alg_widget w) const {
        if (!w || !box) return false;
        return w == box || w == list || w == header || w == header_bar || w == footer || w == footer_bar;
    }

    void hide() {
        if (shadow_bg) {
            invalidate_overlay_shadow_on_parent(shadow_bg);
            alg_widget_set_visible(shadow_bg, 0);
        }
        if (box) alg_widget_set_visible(box, 0);
        target_editor = 0;
        items.clear();
        query_display_text.clear();
        selected_index = -1;
        keyboard_engaged = false;
        top_is_exact_expand = false;
    }

    bool is_visible() const {
        return box != 0 && alg_widget_is_visible(box) != 0 && !items.empty();
    }

    alg_rect bounds() const {
        return box ? alg_widget_get_bounds(box) : alg_rect{0, 0, 0, 0};
    }

    bool accept_selected() {
        if (!is_visible() || !keyboard_engaged || selected_index < 0 ||
            static_cast<size_t>(selected_index) >= items.size()) {
            return false;
        }
        apply_completion(static_cast<size_t>(selected_index));
        return true;
    }

    void apply_completion(size_t idx) {
        if (!target_editor || idx >= items.size()) { hide(); return; }
        applying = true;
        const auto it = items[idx];
        alg_widget ed = target_editor;
        const size_t s0 = std::min(replace_start, full_draft.size());
        const size_t s1 = std::min(replace_end, full_draft.size());
        std::string next = full_draft.substr(0, s0) + it.insert_text;
        const std::string_view suffix = std::string_view(full_draft).substr(s1);
        int32_t target_caret = static_cast<int32_t>(next.size());
        if (it.is_callable && !core::has_call_parenthesis(suffix)) {
            const bool has_params = !it.detail.empty() && it.detail != "()" &&
                                    !it.detail.starts_with("() ") && it.detail != "无参数";
            std::string custom_parens;
            int32_t custom_caret_rel = -1;
            if (auto_fill_params && has_params && build_call_parens) {
                custom_parens = build_call_parens(ed, std::string_view(full_draft).substr(0, s0), it, custom_caret_rel);
            }
            if (!custom_parens.empty()) {
                const size_t base_pos = next.size();
                next += custom_parens;
                target_caret = (custom_caret_rel >= 0)
                    ? static_cast<int32_t>(base_pos) + custom_caret_rel
                    : static_cast<int32_t>(next.size());
            } else {
                int param_commas = 0;
                if (auto_fill_params && has_params) {
                    const size_t lp = it.detail.find('(');
                    const size_t rp = (lp != std::string::npos) ? it.detail.find(')', lp + 1) : std::string::npos;
                    if (lp != std::string::npos && rp != std::string::npos && rp > lp + 1) {
                        const std::string_view inside(it.detail.data() + lp + 1, rp - lp - 1);
                        int depth = 0;
                        for (char ch : inside) {
                            if (ch == '(' || ch == '[') ++depth;
                            else if (ch == ')' || ch == ']') { if (depth > 0) --depth; }
                            else if (depth == 0 && ch == ',') ++param_commas;
                        }
                        if (param_commas > 5) param_commas = 5;
                    }
                }
                next += " (";
                const int32_t first_slot_pos = static_cast<int32_t>(next.size());
                for (int c = 0; c < param_commas; ++c) next += ", ";
                next.push_back(')');
                // 有参数的命令把光标精准落到括号内首参数槽位 `命令 (|, )`；无参命令落到括号后 `命令 ()|`
                target_caret = has_params ? first_slot_pos : static_cast<int32_t>(next.size());
            }
        }
        next.append(suffix.data(), suffix.size());
        hide();
        algui_code_editor_set_active_text_ex(ed, next.c_str(), target_caret);
        applying = false;
        if (on_after_apply) on_after_apply(ed);
    }

    // 处理代码编辑器透传的按键（纯原版 MFC A3 手感）：
    //   - Space：立即上屏当前候选（未蓝选时上屏第 0 项，已蓝选时上屏 selected_index）并吞掉空格
    //   - Tab：未蓝选时切入蓝选第 0 项并吞掉 Tab（不关弹窗、不立即上屏）；已蓝选时保持蓝选并吞掉 Tab；Shift+Tab 关闭并放行
    //   - Enter：仅已蓝选时上屏；未蓝选时关闭提示并放行给正常回车提交/换行
    //   - ↑↓ / PageUp / PageDown：进入蓝选并移动候选（↑ 从顶回绕到底）
    //   - Esc：关闭提示并吞掉按键
    bool handle_key(int32_t key, int32_t shift, int32_t ctrl, int32_t alt) {
        if (!is_visible()) return false;
        if (ctrl || alt) return false;
        switch (key) {
            case ALG_KEY_DOWN:
                move_selection(1, true);
                return true;
            case ALG_KEY_UP:
                move_selection(-1, true);
                return true;
            case ALG_KEY_PAGE_DOWN:
                move_selection(6, false);
                return true;
            case ALG_KEY_PAGE_UP:
                move_selection(-6, false);
                return true;
            case ALG_KEY_SPACE: {
                if (shift || items.empty()) return false;
                const int32_t target = (keyboard_engaged && selected_index >= 0 &&
                                        static_cast<size_t>(selected_index) < items.size())
                    ? selected_index : 0;
                apply_completion(static_cast<size_t>(target));
                return true;
            }
            case ALG_KEY_TAB:
                if (shift) {
                    hide();
                    return false;
                }
                if (!keyboard_engaged || selected_index < 0) {
                    select_index(0);
                }
                return true;
            case ALG_KEY_ENTER:
                if (keyboard_engaged && selected_index >= 0) {
                    return accept_selected();
                }
                // 未高亮选中候选时，按 Enter 关闭提示并执行正常回车（与原版一致）
                hide();
                return false;
            case ALG_KEY_ESCAPE:
                hide();
                return true;
            case ALG_KEY_LEFT:
            case ALG_KEY_RIGHT:
            case ALG_KEY_HOME:
            case ALG_KEY_END:
                hide();
                return false;
            default:
                return false;
        }
    }

    void update_for_draft(alg_window win,
                          alg_widget editor,
                          const eobjparse::Project& proj,
                          const eobjparse::sections::Assembly* cur_asm,
                          const core::SdkMetadataIndex* sdk,
                          int32_t row,
                          int32_t col,
                          std::string_view draft,
                          bool lt,
                          bool force_anchor_fallback = false,
                          bool manual_trigger = false,
                          const std::vector<std::string_view>& extra_sources = {},
                          int32_t explicit_caret_byte = -1,
                          bool show_all_on_cell_entry = false) {
        if (applying) return;
        if (!win || !editor) { hide(); return; }
        if (draft.empty() && !manual_trigger && !show_all_on_cell_entry) {
            hide();
            return;
        }

        LiveEditorContext ctx;
        detect_live_editor_context(editor, row, col, proj, cur_asm, ctx);
        if (ctx.suppress_completion) { hide(); return; }
        if (draft.empty() && !manual_trigger) {
            hide();
            return;
        }

        const int32_t live_caret = (explicit_caret_byte >= 0)
            ? explicit_caret_byte : algui_code_editor_active_caret_byte(editor);
        const size_t caret_byte = (live_caret >= 0 && static_cast<size_t>(live_caret) <= draft.size())
            ? static_cast<size_t>(live_caret) : draft.size();
        // 复合条件依赖光标前后的文本确定替换范围，不能按普通枚举整格替换。
        const bool compound_condition = ctx.role == core::CompletionCellRole::AttrValue &&
            eobjparse::sections::IsEnableCondition(ctx.attr_name) &&
            (draft.contains("且") || draft.contains("或") || draft.contains('(') || draft.contains("（"));
        const bool entry_browse = show_all_on_cell_entry && ctx.role != core::CompletionCellRole::Statement &&
                                  !compound_condition;

        core::CompletionRequest req;
        req.project = &proj;
        req.assembly = cur_asm;
        req.handler = ctx.handler;
        req.sdk = sdk;
        req.line_utf8 = entry_browse ? std::string_view{} : draft;
        req.caret_byte = entry_browse ? 0u : caret_byte;
        req.role = ctx.role;
        req.max_items = 48;
        req.live_active_source = ctx.live_active_source;
        req.live_active_sub = ctx.live_active_sub;
        req.live_extra_sources = extra_sources;
        req.manual_trigger = manual_trigger || entry_browse;
        req.attr_target = ctx.attr_target;
        req.attr_name = ctx.attr_name;

        core::CompletionResult res = core::collect_ide_completions(req);
        if (res.items.empty()) { hide(); return; }

        const bool was_visible = is_visible();
        ensure_created(win);
        apply_theme(lt);
        target_editor = editor;
        full_draft = std::string(draft);
        replace_start = entry_browse ? 0u : res.replace_start;
        replace_end = entry_browse ? draft.size() : res.replace_end;
        context_label = res.context_label;
        query_display_text = res.query_display;
        items = std::move(res.items);
        keyboard_engaged = false;
        selected_index = -1;
        top_is_exact_expand = false;
        if (!entry_browse && !items.empty() && replace_start < replace_end && replace_end <= full_draft.size()) {
            const auto& top = items[0];
            if (core::is_exact_symbol_match(top.match_kind)) {
                const std::string_view raw_tok =
                    std::string_view(full_draft).substr(replace_start, replace_end - replace_start);
                std::string_view qcore = raw_tok;
                if (ctx.role == core::CompletionCellRole::AttrName && !qcore.empty()) {
                    if (qcore.front() == '@') qcore.remove_prefix(1);
                    else if (qcore.starts_with("\xEF\xBC\xA0")) qcore.remove_prefix(3);
                } else if (!qcore.empty() && (qcore.front() == '#' || qcore.front() == '&')) {
                    qcore.remove_prefix(1);
                }
                bool exp_py = false;
                if (!qcore.empty() && (qcore.front() == ';' || qcore.front() == ':')) {
                    exp_py = true;
                    qcore.remove_prefix(1);
                }
                if (!qcore.empty() &&
                    (top.match_kind == core::SymbolMatchKind::Exact || exp_py || qcore.size() >= 2u)) {
                    const std::string_view suf = std::string_view(full_draft).substr(replace_end);
                    const bool has_paren = core::has_call_parenthesis(suf);
                    std::string_view ins_trim = top.insert_text;
                    while (!ins_trim.empty() && ins_trim.back() == ' ') ins_trim.remove_suffix(1);
                    if (ins_trim != raw_tok || (top.is_callable && !has_paren)) {
                        top_is_exact_expand = true;
                    }
                }
            }
        }

        algui::ListView lv(list);
        lv.clear_rows();
        for (const auto& it : items) {
            const char* row_cells[3] = {it.label.c_str(), it.detail.c_str(), it.kind_tag.c_str()};
            lv.add_row(row_cells, 3);
        }
        update_header_text();

        alg_rect caret{};
        if (!algui_code_editor_caret_rect(editor, &caret)) {
            if (!force_anchor_fallback) { hide(); return; }
            const alg_rect eb = alg_widget_get_bounds(editor);
            caret = {eb.x + 120.0f, eb.y + 136.0f, 1.0f, 18.0f};
        }
        const alg_size ws = alg_window_client_size(win);
        const float pw = std::min(560.0f, std::max(360.0f, ws.w - 24.0f));
        const float list_h = std::min(228.0f, static_cast<float>(items.size()) * 25.0f + 4.0f);
        const float ph = 24.0f + list_h + 34.0f + 2.0f;
        float px = std::clamp(caret.x, 8.0f, std::max(8.0f, ws.w - pw - 10.0f));
        float py = caret.y + caret.h + 4.0f;
        if (py + ph > ws.h - 28.0f) py = std::max(36.0f, caret.y - ph - 4.0f);

        const alg_rect br{px, py, pw, ph};
        if (shadow_bg) {
            if (was_visible) invalidate_overlay_shadow_on_parent(shadow_bg);
            const alg_rect sr{px - 18.0f, py - 10.0f, pw + 36.0f, ph + 30.0f};
            alg_widget_set_bounds(shadow_bg, &sr);
            if (!was_visible) {
                if (auto* sh = static_cast<OverlayShadowState*>(alg_widget_user_data(shadow_bg));
                    sh && sh->magic == kOverlayShadowMagic) {
                    alg_spring_snap(&sh->fade, 0.78f);
                    alg_spring_set_target(&sh->fade, 1.0f);
                    alg_widget_request_frame(shadow_bg, 16.0f);
                }
            }
            alg_widget_set_visible(shadow_bg, 1);
            alg_widget_invalidate(shadow_bg);
        }
        alg_widget_set_bounds(box, &br);
        algui_layout_apply(box);
        syncing_selection = true;
        algui_list_view_set_selected(list, -1);
        algui_list_view_scroll_to_row(list, 0);
        syncing_selection = false;
        update_footer_for_selection();
        alg_widget_set_visible(box, 1);
        alg_widget_invalidate(box);
    }
};

//  3b) VS 2026 风格实时参数签名提示浮层（Signature Help Overlay）
//      默认显示在当前语句行下方，不遮挡上方代码；当下方有补全浮窗时优先停靠在其右侧，零重叠

inline std::vector<std::string> wrap_hover_text_lines(alg_window win, alg_widget widget,
                                                      std::string_view text,
                                                      float max_w, size_t max_lines);

inline std::string format_signature_help_desc(const core::SignatureHelpResult& sig, bool& out_warn) {
    out_warn = false;
    const int32_t nparams = static_cast<int32_t>(sig.params.size());
    const int32_t eff_active = (sig.variadic && nparams > 0)
        ? std::min(sig.active_param, nparams - 1) : sig.active_param;
    std::string desc;
    if (nparams == 0) {
        desc = "无参数调用";
    } else if (eff_active >= 0 && eff_active < nparams) {
        const auto& ap = sig.params[static_cast<size_t>(eff_active)];
        desc = "参数 " + std::to_string(sig.active_param + 1) + "/" + std::to_string(nparams) +
               " · " + ap.name;
        if (!ap.type_name.empty()) desc += " (" + ap.type_name + ")";
        if (!ap.flags.empty()) desc += " [" + ap.flags + "]";
        if (!ap.remark.empty()) desc += " — " + ap.remark;
    } else {
        desc = "当前为第 " + std::to_string(sig.active_param + 1) +
               " 个实参（声明共 " + std::to_string(nparams) + " 个参数）";
        out_warn = true;
    }
    if (!sig.english.empty()) {
        desc += "   · " + sig.english;
    }
    if (!sig.kind_tag.empty()) {
        desc += "   [" + sig.kind_tag + "]";
    }
    return desc;
}

inline constexpr uint32_t kSignatureTipMagic = 0x53494754u; // "SIGT"

struct SignatureTipState {
    uint32_t                  magic = 0;
    core::SignatureHelpResult sig;
    std::vector<std::string>  sig_lines;
    std::vector<std::string>  desc_lines;
    float                     line_h1 = 22.0f;
    float                     line_h2 = 18.0f;
    bool                      desc_warn = false;
    bool                      light_theme = false;
    alg_spring                fade{};
    alg_spring                pill_x{};
    alg_spring                pill_w{};
    bool                      pill_initialized = false;
    std::string               last_callee;
    int32_t                   last_active_param = -1;
    float                     target_pill_x = 0.0f;
    float                     target_pill_w = 0.0f;
};

inline int32_t ALG_CALL signature_tip_proc(alg_widget self, int32_t event,
                                           const alg_widget_event_info* info, void*) {
    void* raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* st = new (raw) SignatureTipState();
        st->magic = kSignatureTipMagic;
        alg_spring_init(&st->fade, 1.0f, 0.12f, 1.0f);
        alg_spring_init(&st->pill_x, 0.0f, 0.16f, 0.96f);
        alg_spring_init(&st->pill_w, 0.0f, 0.16f, 0.96f);
        return 1;
    }
    auto* st = static_cast<SignatureTipState*>(raw);
    if (event == ALG_WE_DESTROY) {
        st->~SignatureTipState();
        return 0;
    }
    if (st->magic != kSignatureTipMagic) return 0;
    if (event == ALG_WE_TICK) {
        const float dt = (info && info->delta > 0.0f) ? std::clamp(info->delta, 1.0f, 50.0f) : 16.0f;
        const int32_t a1 = alg_spring_step(&st->fade, dt);
        const int32_t a2 = alg_spring_step(&st->pill_x, dt);
        const int32_t a3 = alg_spring_step(&st->pill_w, dt);
        invalidate_overlay_shadow_on_parent(self);
        return (a1 || a2 || a3) ? 1 : 0;
    }
    if (event != ALG_WE_PAINT || !info || !info->canvas || !st->sig.active) return 0;

    alg_canvas* cv = info->canvas;
    const alg_rect b = alg_widget_get_bounds(self);
    const bool lt = st->light_theme;
    const auto& sig = st->sig;
    const float alpha = std::clamp(st->fade.value, 0.0f, 1.0f);
    const bool use_fade_layer = (alpha < 0.995f);

    // 沿用主题皮肤；经典易语言式提示框（直角细边框、单行签名 + 可选解释行）。
    const alg_color bg      = lt ? alg_color{252, 252, 255, 255} : alg_color{39, 40, 48, 255};
    const alg_color border  = lt ? alg_color{140, 144, 160, 255} : alg_color{108, 114, 136, 255};
    const alg_color ink     = lt ? alg_color{24, 26, 36, 255}    : alg_color{240, 242, 248, 255};
    const alg_color muted   = lt ? alg_color{96, 102, 120, 255}  : alg_color{172, 178, 194, 255};
    const alg_color type_fg = lt ? alg_color{44, 72, 176, 255}   : alg_color{122, 162, 246, 255};

    if (use_fade_layer) { alg_canvas_push_opacity(cv, alpha, &b); }

    alg_canvas_fill_round_rect(cv, &b, 0.0f, bg);
    alg_canvas_stroke_round_rect(cv, &b, 0.0f, border, 1.0f);

    const float pad_x = 8.0f, pad_y = 5.0f;
    const alg_rect inner{b.x + pad_x, b.y + pad_y, std::max(0.0f, b.w - pad_x * 2.0f),
                         std::max(0.0f, b.h - pad_y * 2.0f)};
    alg_canvas_push_clip_rect(cv, &inner);

    // 第 1 行：经典签名；超宽时按屏幕宽度软换行（纯文本），否则按类型/函数/参数分色绘制。
    const float h1 = std::max(16.0f, st->line_h1);
    const int32_t nparams = static_cast<int32_t>(sig.params.size());
    if (st->sig_lines.size() > 1) {
        float sy = inner.y;
        for (const auto& sl : st->sig_lines) {
            const alg_rect rr{inner.x, sy, inner.w, h1};
            alg_canvas_draw_text(cv, self, sl.c_str(), &rr, ink, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
            sy += h1;
        }
    } else {
        float x = inner.x;
        const float y1 = inner.y;
        const float max_x = inner.x + inner.w;
        auto draw_seg = [&](const std::string& txt, alg_color fg, int32_t weight) {
            if (txt.empty() || x >= max_x) return;
            const alg_size ms = alg_canvas_measure_text(cv, self, txt.c_str(), 0.0f);
            const float w = std::max(2.0f, ms.w + (weight >= 600 ? 1.5f : 0.5f));
            const alg_rect r{x, y1, std::min(w + 2.0f, max_x - x), h1};
            if (weight >= 600) {
                alg_canvas_draw_text_weighted(cv, self, txt.c_str(), &r, fg, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, weight);
            } else {
                alg_canvas_draw_text(cv, self, txt.c_str(), &r, fg, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
            }
            x += w;
        };
        if (!sig.return_type.empty()) {
            draw_seg("（" + sig.return_type + "） ", type_fg, 400);
        }
        draw_seg(sig.callee_name, ink, 700);
        draw_seg(" （", type_fg, 400);
        for (int32_t i = 0; i < nparams; ++i) {
            if (i > 0) draw_seg("，", muted, 400);
            const auto& p = sig.params[static_cast<size_t>(i)];
            const bool opt = p.optional || p.flags.find("可空") != std::string::npos;
            if (opt) draw_seg("[", muted, 400);
            std::string mods;
            {
                std::string_view fv(p.flags);
                size_t pos = 0;
                while (pos < fv.size()) {
                    while (pos < fv.size() && fv[pos] == ' ') ++pos;
                    const size_t e = fv.find(' ', pos);
                    const std::string_view tok = fv.substr(pos, e == std::string_view::npos ? fv.size() - pos : e - pos);
                    if (!tok.empty() && tok != "可空") {
                        if (!mods.empty()) mods += " ";
                        mods.append(tok);
                    }
                    if (e == std::string_view::npos) break;
                    pos = e + 1;
                }
            }
            std::string lead = mods;
            if (!p.type_name.empty()) {
                if (!lead.empty()) lead += " ";
                lead += p.type_name;
            }
            if (!lead.empty()) draw_seg(lead + " ", type_fg, 400);
            draw_seg(p.name.empty() ? ("参数" + std::to_string(i + 1)) : p.name, ink, 400);
            if (opt) draw_seg("]", muted, 400);
        }
        if (sig.variadic) draw_seg("，...", muted, 400);
        draw_seg("）", type_fg, 400);
        std::string lib = sig.library_name;
        if (!sig.category_name.empty()) {
            if (!lib.empty()) lib += "->";
            lib += sig.category_name;
        }
        if (lib.empty() && !sig.kind_tag.empty()) lib = sig.kind_tag;
        if (!lib.empty()) {
            draw_seg(" - ", muted, 400);
            draw_seg(lib, muted, 400);
        }
    }

    // 第 2 行起：命令属性、各参数属性（每个参数一行）、解释；全部跟随编辑器字体并按可用宽度换行。
    if (!st->desc_lines.empty()) {
        const float h2 = std::max(14.0f, st->line_h2);
        const size_t sig_n = st->sig_lines.size() > 1 ? st->sig_lines.size() : 1u;
        float dy = inner.y + static_cast<float>(sig_n) * h1 + 2.0f;
        for (const auto& dl : st->desc_lines) {
            const alg_rect r2{inner.x, dy, inner.w, h2};
            alg_canvas_draw_text(cv, self, dl.c_str(), &r2, ink, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
            dy += h2;
        }
    }

    alg_canvas_pop_clip(cv);
    if (use_fade_layer) alg_canvas_pop_layer(cv);
    return 1;
}

inline bool signature_tip_is_optional(const core::SignatureParam& p) {
    return p.optional || p.flags.find("可空") != std::string::npos;
}

inline std::string signature_tip_param_plain(const core::SignatureParam& p) {
    const bool opt = signature_tip_is_optional(p);
    std::string body;
    std::string mods;
    std::string_view fv(p.flags);
    size_t pos = 0;
    while (pos < fv.size()) {
        while (pos < fv.size() && fv[pos] == ' ') ++pos;
        const size_t e = fv.find(' ', pos);
        const std::string_view tok = fv.substr(pos, e == std::string_view::npos ? fv.size() - pos : e - pos);
        if (!tok.empty() && tok != "可空") {
            if (!mods.empty()) mods += " ";
            mods.append(tok);
        }
        if (e == std::string_view::npos) break;
        pos = e + 1;
    }
    if (!mods.empty()) body += mods + " ";
    if (!p.type_name.empty()) body += p.type_name + " ";
    body += p.name.empty() ? "参数" : p.name;
    return opt ? ("[" + body + "]") : body;
}

inline std::string signature_tip_full_line(const core::SignatureHelpResult& sig) {
    std::string line;
    if (!sig.return_type.empty()) line += "（" + sig.return_type + "） ";
    line += sig.callee_name + " （";
    for (size_t i = 0; i < sig.params.size(); ++i) {
        if (i > 0) line += "，";
        line += signature_tip_param_plain(sig.params[i]);
    }
    if (sig.variadic) line += "，...";
    line += "）";
    std::string lib = sig.library_name;
    if (!sig.category_name.empty()) {
        if (!lib.empty()) lib += "->";
        lib += sig.category_name;
    }
    if (lib.empty() && !sig.kind_tag.empty()) lib = sig.kind_tag;
    if (!lib.empty()) line += " - " + lib;
    return line;
}

inline std::string signature_tip_attrs_plain(const std::vector<std::pair<std::string, std::string>>& attrs) {
    std::string out;
    for (const auto& kv : attrs) {
        if (kv.first.empty() && kv.second.empty()) continue;
        if (!out.empty()) out += "；";
        out += kv.first;
        if (!kv.second.empty()) out += " = " + kv.second;
    }
    return out;
}

inline std::string signature_tip_explain_full(const core::SignatureHelpResult& sig) {
    if (sig.explain.empty()) return {};
    return "解释： " + sig.explain;
}


struct SignatureHelpOverlay {
    alg_widget                widget = 0;
    alg_widget                target_editor = 0;
    core::SignatureHelpResult state;
    bool                      light_theme = false;

    void ensure_created(alg_window win) {
        if (widget || !win) return;
        alg_widget root = alg_window_root(win);
        const alg_rect zero{0, 0, 0, 0};
        widget = alg_widget_create_ex(root, "easycore.sig_tip", &zero);
        alg_widget_set_visible(widget, 0);
        alg_widget_set_focusable(widget, 0);
        alg_widget_set_font_size(widget, 12.0f);
    }

    void sync_font(const std::string& family, float size_pt) {
        if (!widget) return;
        if (!family.empty()) alg_widget_set_font_family(widget, family.c_str());
        alg_widget_set_font_size(widget, std::clamp(size_pt, 11.0f, 20.0f));
        alg_widget_invalidate(widget);
    }

    void apply_theme(bool lt) {
        light_theme = lt;
        if (!widget) return;
        if (auto* st = static_cast<SignatureTipState*>(alg_widget_user_data(widget))) {
            st->light_theme = lt;
        }
        alg_widget_invalidate(widget);
    }

    void hide() {
        if (widget) {
            invalidate_overlay_shadow_on_parent(widget);
            alg_widget_set_visible(widget, 0);
        }
        target_editor = 0;
        state = {};
    }

    bool is_visible() const {
        return widget != 0 && alg_widget_is_visible(widget) != 0 && state.active;
    }

    alg_rect bounds() const {
        return widget ? alg_widget_get_bounds(widget) : alg_rect{};
    }

    const core::SignatureHelpResult& current() const { return state; }

    void update_for_draft(alg_window win,
                          alg_widget editor,
                          const eobjparse::Project& proj,
                          const eobjparse::sections::Assembly* cur_asm,
                          const core::SdkMetadataIndex* sdk,
                          int32_t row,
                          int32_t col,
                          std::string_view draft,
                          bool lt,
                          bool force_anchor_fallback = false,
                          const std::vector<std::string_view>& extra_sources = {},
                          int32_t explicit_caret_byte = -1,
                          const IntelliSenseOverlay* is_overlay = nullptr,
                          const alg_rect* anchor_override = nullptr) {
        if (!win || !editor || draft.empty()) { hide(); return; }

        LiveEditorContext ctx;
        detect_live_editor_context(editor, row, col, proj, cur_asm, ctx);
        if (ctx.suppress_completion || ctx.role != core::CompletionCellRole::Statement) {
            hide();
            return;
        }

        const int32_t live_caret = (explicit_caret_byte >= 0)
            ? explicit_caret_byte : algui_code_editor_active_caret_byte(editor);
        const size_t caret_byte = (live_caret >= 0 && static_cast<size_t>(live_caret) <= draft.size())
            ? static_cast<size_t>(live_caret) : draft.size();

        core::CompletionRequest req;
        req.project = &proj;
        req.assembly = cur_asm;
        req.handler = ctx.handler;
        req.sdk = sdk;
        req.line_utf8 = draft;
        req.caret_byte = caret_byte;
        req.role = core::CompletionCellRole::Statement;
        req.live_active_source = ctx.live_active_source;
        req.live_active_sub = ctx.live_active_sub;
        req.live_extra_sources = extra_sources;

        core::SignatureHelpResult res = core::resolve_signature_help(req);
        if (!res.active) { hide(); return; }

        const bool was_visible = is_visible();
        ensure_created(win);
        light_theme = lt;
        target_editor = editor;
        state = res;
        if (auto* st = static_cast<SignatureTipState*>(alg_widget_user_data(widget))) {
            st->sig = state;
            st->light_theme = lt;
            if (!was_visible) {
                alg_spring_snap(&st->fade, 0.78f);
                alg_spring_set_target(&st->fade, 1.0f);
                st->pill_initialized = false;
                alg_widget_request_frame(widget, 16.0f);
            }
        }

        alg_rect caret{};
        if (anchor_override) {
            caret = *anchor_override;
        } else if (!algui_code_editor_caret_rect(editor, &caret)) {
            if (!force_anchor_fallback) { hide(); return; }
            const alg_rect eb = alg_widget_get_bounds(editor);
            caret = {eb.x + 120.0f, eb.y + 136.0f, 1.0f, 18.0f};
        }

        // 经典式提示：签名 + 命令属性 + 各参数属性 + 解释；按窗口宽度换行，字体跟随编辑器。
        const std::string sig_line = signature_tip_full_line(state);
        const float text_h = alg_window_measure_text(win, widget, "国Ag", 0.0f).h;
        const float line_h1 = std::max(18.0f, text_h + 4.0f);
        const float line_h2 = std::max(16.0f, text_h + 2.0f);
        std::vector<std::string> extra_src;
        if (!state.attrs.empty()) {
            const std::string a = signature_tip_attrs_plain(state.attrs);
            if (!a.empty()) extra_src.push_back("命令属性： " + a);
        }
        for (size_t i = 0; i < state.params.size(); ++i) {
            const auto& p = state.params[i];
            if (p.attrs.empty()) continue;
            const std::string a = signature_tip_attrs_plain(p.attrs);
            if (a.empty()) continue;
            const std::string pn = p.name.empty() ? ("参数" + std::to_string(i + 1)) : p.name;
            extra_src.push_back("参数 " + pn + " 属性： " + a);
        }
        const std::string explain_full = signature_tip_explain_full(state);
        if (!explain_full.empty()) extra_src.push_back(explain_full);
        const alg_size ws = alg_window_client_size(win);
        const float top_limit = 36.0f;
        const float bot_limit = std::max(top_limit + 60.0f, ws.h - 28.0f);
        const float max_w = std::max(240.0f, ws.w - 16.0f);
        float max_line_w = alg_window_measure_text(win, widget, sig_line.c_str(), 0.0f).w;
        for (const auto& l : extra_src) {
            max_line_w = std::max(max_line_w, alg_window_measure_text(win, widget, l.c_str(), 0.0f).w);
        }
        float pw = std::clamp(max_line_w + 16.0f, 180.0f, max_w);
        std::vector<std::string> wrapped_sig;
        std::vector<std::string> wrapped_desc;
        auto layout_for_width = [&](float w, std::vector<std::string>& out_lines) -> float {
            const float inner_w = std::max(80.0f, w - 16.0f);
            wrapped_sig = wrap_hover_text_lines(win, widget, sig_line, inner_w, 8);
            if (wrapped_sig.empty()) wrapped_sig.push_back(sig_line);
            out_lines.clear();
            for (const auto& l : extra_src) {
                auto ls = wrap_hover_text_lines(win, widget, l, inner_w, 40);
                if (ls.empty()) ls.push_back(l);
                for (auto& x : ls) out_lines.push_back(std::move(x));
            }
            return 10.0f + static_cast<float>(wrapped_sig.size()) * line_h1 +
                   (out_lines.empty() ? 0.0f : (2.0f + static_cast<float>(out_lines.size()) * line_h2));
        };
        float ph = layout_for_width(pw, wrapped_desc);

        // 对齐 VS / VS Code：
        // 1) 无补全浮窗时优先放在当前行正下方，绝不遮挡上方已写代码；仅底部空间不足时翻转到上方。
        // 2) 下方存在补全浮窗时，优先停靠在补全浮窗右侧（必要时温和收窄并换行）或左侧，其次才翻到上方。
        float px = std::clamp(caret.x - 16.0f, 8.0f, std::max(8.0f, ws.w - pw - 10.0f));
        float py = caret.y + caret.h + 4.0f;
        const bool has_is = (is_overlay && is_overlay->is_visible());
        if (has_is) {
            const alg_rect ib = is_overlay->bounds();
            const bool is_below_caret = (ib.y >= caret.y + caret.h - 4.0f);
            const float right_x = ib.x + ib.w + 6.0f;
            const float avail_right = ws.w - 8.0f - right_x;
            const float avail_left = ib.x - 14.0f;
            if (is_below_caret) {
                if (avail_right >= 300.0f) {
                    const float side_w = std::min(pw, avail_right);
                    if (side_w < pw) {
                        pw = side_w;
                        ph = layout_for_width(pw, wrapped_desc);
                    }
                    px = right_x;
                    py = std::clamp(ib.y, top_limit, std::max(top_limit, bot_limit - ph));
                } else if (avail_left >= 300.0f) {
                    const float side_w = std::min(pw, avail_left);
                    if (side_w < pw) {
                        pw = side_w;
                        ph = layout_for_width(pw, wrapped_desc);
                    }
                    px = std::max(8.0f, ib.x - pw - 6.0f);
                    py = std::clamp(ib.y, top_limit, std::max(top_limit, bot_limit - ph));
                } else if (caret.y - ph - 6.0f >= top_limit) {
                    py = caret.y - ph - 6.0f;
                } else {
                    py = std::min(bot_limit - ph, ib.y + ib.h + 4.0f);
                }
            } else {
                // 补全浮窗因贴底已翻到光标上方：优先把签名放光标下方；若下方也不足则放补全右侧/左侧
                if (py + ph > bot_limit) {
                    if (avail_right >= 300.0f) {
                        const float side_w = std::min(pw, avail_right);
                        if (side_w < pw) {
                            pw = side_w;
                            ph = layout_for_width(pw, wrapped_desc);
                        }
                        px = right_x;
                        py = std::clamp(ib.y + ib.h - ph, top_limit, std::max(top_limit, bot_limit - ph));
                    } else if (avail_left >= 300.0f) {
                        const float side_w = std::min(pw, avail_left);
                        if (side_w < pw) {
                            pw = side_w;
                            ph = layout_for_width(pw, wrapped_desc);
                        }
                        px = std::max(8.0f, ib.x - pw - 6.0f);
                        py = std::clamp(ib.y + ib.h - ph, top_limit, std::max(top_limit, bot_limit - ph));
                    } else if (ib.y - ph - 4.0f >= top_limit) {
                        py = ib.y - ph - 4.0f;
                    }
                }
            }
        } else if (py + ph > bot_limit && caret.y - ph - 6.0f >= top_limit) {
            py = caret.y - ph - 6.0f;
        }
        px = std::clamp(px, 8.0f, std::max(8.0f, ws.w - pw - 8.0f));
        py = std::clamp(py, top_limit, std::max(top_limit, bot_limit - ph));

        if (auto* st = static_cast<SignatureTipState*>(alg_widget_user_data(widget))) {
            st->sig_lines = std::move(wrapped_sig);
            st->desc_lines = std::move(wrapped_desc);
            st->line_h1 = line_h1;
            st->line_h2 = line_h2;
            st->desc_warn = false;
        }

        if (was_visible) invalidate_overlay_shadow_on_parent(widget);
        const alg_rect br{px, py, pw, ph};
        alg_widget_set_bounds(widget, &br);
        alg_widget_set_visible(widget, 1);
        invalidate_overlay_shadow_on_parent(widget);
    }
};

//  3b) VS 2026 风格代码页鼠标悬停提示卡片（QuickInfo / 声明表表头与单元格说明）

inline constexpr uint32_t kHoverTipMagic = 0x48565254u; // "HVRT"

struct HoverTipState {
    uint32_t                 magic = 0;
    core::HoverTipResult     tip;
    std::vector<std::string> diag_lines;
    std::vector<std::string> sig_lines;
    std::vector<std::string> desc_lines;
    bool                     light_theme = false;
    alg_spring               fade{};
};

inline size_t hover_utf8_step(std::string_view s, size_t i) noexcept {
    if (i >= s.size()) return s.size();
    const unsigned char c = static_cast<unsigned char>(s[i]);
    size_t step = 1;
    if ((c & 0x80u) == 0u) step = 1;
    else if ((c & 0xE0u) == 0xC0u) step = 2;
    else if ((c & 0xF0u) == 0xE0u) step = 3;
    else if ((c & 0xF8u) == 0xF0u) step = 4;
    return std::min(s.size(), i + step);
}

inline std::vector<std::string> wrap_hover_text_lines(alg_window win, alg_widget widget,
                                                      std::string_view text,
                                                      float max_w, size_t max_lines) {
    std::vector<std::string> out;
    if (!win || !widget || text.empty() || max_w <= 24.0f || max_lines == 0) return out;

    size_t p = 0;
    while (p < text.size() && out.size() < max_lines) {
        const size_t nl = text.find('\n', p);
        std::string_view para = (nl == std::string_view::npos)
            ? text.substr(p) : text.substr(p, nl - p);
        p = (nl == std::string_view::npos) ? text.size() : nl + 1;
        while (!para.empty() && (para.back() == '\r')) para.remove_suffix(1);
        if (para.empty()) continue;

        size_t pos = 0;
        while (pos < para.size() && out.size() < max_lines) {
            size_t best_end = pos;
            size_t soft_break = std::string_view::npos;
            size_t cur = pos;
            while (cur < para.size()) {
                const size_t nx = hover_utf8_step(para, cur);
                const std::string candidate(para.substr(pos, nx - pos));
                const float w = alg_window_measure_text(win, widget, candidate.c_str(), 0.0f).w;
                if (w > max_w && best_end > pos) {
                    break;
                }
                best_end = nx;
                const std::string_view ch = para.substr(cur, nx - cur);
                if (ch == " " || ch == "," || ch == "，" || ch == "、" || ch == "；" || ch == "·") {
                    soft_break = nx;
                }
                cur = nx;
                if (w > max_w) break;
            }
            if (best_end < para.size() && soft_break != std::string_view::npos &&
                soft_break > pos + (best_end - pos) / 2) {
                best_end = soft_break;
            }
            std::string line(para.substr(pos, best_end - pos));
            while (!line.empty() && line.back() == ' ') line.pop_back();
            pos = best_end;
            while (pos < para.size() && para[pos] == ' ') ++pos;

            if (out.size() + 1 == max_lines && (pos < para.size() || p < text.size())) {
                line += "…";
            }
            if (!line.empty()) out.push_back(std::move(line));
        }
    }
    return out;
}

inline int32_t ALG_CALL hover_tip_proc(alg_widget self, int32_t event,
                                       const alg_widget_event_info* info, void*) {
    void* raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* st = new (raw) HoverTipState();
        st->magic = kHoverTipMagic;
        alg_spring_init(&st->fade, 1.0f, 0.12f, 1.0f);
        return 1;
    }
    auto* st = static_cast<HoverTipState*>(raw);
    if (event == ALG_WE_DESTROY) {
        st->~HoverTipState();
        return 0;
    }
    if (st->magic != kHoverTipMagic) return 0;
    if (event == ALG_WE_TICK) {
        const float dt = (info && info->delta > 0.0f) ? std::clamp(info->delta, 1.0f, 50.0f) : 16.0f;
        const int32_t active = alg_spring_step(&st->fade, dt);
        invalidate_overlay_shadow_on_parent(self);
        return active;
    }
    if (event != ALG_WE_PAINT || !info || !info->canvas || !st->tip.active) return 0;

    alg_canvas* cv = info->canvas;
    const alg_rect b = alg_widget_get_bounds(self);
    const bool lt = st->light_theme;
    const auto& tip = st->tip;
    const float alpha = std::clamp(st->fade.value, 0.0f, 1.0f);
    const float lift_y = std::clamp((1.0f - alpha) / 0.22f * 2.5f, 0.0f, 3.0f);
    const bool use_fade_layer = (alpha < 0.995f);

    CompletionKindVisual kv = completion_kind_visual(tip.kind, lt);
    if (tip.is_header_guide) {
        kv = lt ? CompletionKindVisual{"i", {228, 240, 255, 255}, {58, 128, 214, 255}, {24, 86, 168, 255}}
                : CompletionKindVisual{"i", {36, 66, 108, 255},   {102, 168, 242, 255}, {178, 218, 255, 255}};
    } else if (tip.diag_severity == 0 && tip.title.empty()) {
        kv = lt ? CompletionKindVisual{"×", {255, 232, 232, 255}, {214, 48, 49, 255}, {176, 24, 24, 255}}
                : CompletionKindVisual{"×", {88, 30, 34, 255},    {235, 87, 87, 255}, {255, 168, 168, 255}};
    } else if (tip.diag_severity == 1 && tip.title.empty()) {
        kv = lt ? CompletionKindVisual{"!", {255, 246, 218, 255}, {214, 144, 0, 255}, {148, 86, 0, 255}}
                : CompletionKindVisual{"!", {84, 62, 20, 255},    {240, 178, 42, 255}, {255, 222, 130, 255}};
    }

    const alg_color bg      = lt ? alg_color{252, 252, 255, 255} : alg_color{39, 40, 48, 255};
    const alg_color border  = lt ? alg_color{168, 174, 198, 255} : alg_color{96, 102, 124, 255};
    const alg_color divider = lt ? alg_color{222, 226, 238, 255} : alg_color{62, 65, 76, 255};
    const alg_color ink     = lt ? alg_color{22, 24, 34, 255}    : alg_color{242, 244, 250, 255};
    const alg_color muted   = lt ? alg_color{96, 102, 122, 255}  : alg_color{164, 170, 188, 255};
    const alg_color ret_fg  = lt ? alg_color{20, 124, 138, 255}  : alg_color{78, 206, 180, 255};
    const alg_color sig_fg  = lt ? alg_color{46, 66, 118, 255}   : alg_color{176, 206, 248, 255};
    const alg_color desc_fg = lt ? alg_color{46, 50, 66, 255}    : alg_color{216, 220, 230, 255};

    // 柔和悬浮投影 + 轻量化首次出现淡入上浮
    const alg_rect sh_box{b.x, b.y + lift_y, b.w, b.h};
    const uint8_t sh_a = static_cast<uint8_t>(std::lround(
        std::clamp((lt ? 44.0f : 114.0f) * alpha, 0.0f, 255.0f)));
    if (sh_a > 2u) {
        alg_canvas_draw_round_rect_shadow(cv, &sh_box, 6.0f, 0.0f, 5.0f, 12.0f, 0.0f,
                                          alg_color{0, 0, 0, sh_a});
    }
    if (lift_y > 0.01f) alg_canvas_push_translation(cv, 0.0f, lift_y);
    if (use_fade_layer) alg_canvas_push_opacity(cv, alpha, &b);

    // 卡片底色、描边与左侧按符号类型（或诊断严重度）着色的 3px 引导条
    alg_canvas_fill_round_rect(cv, &b, 6.0f, bg);
    alg_canvas_stroke_round_rect(cv, &b, 6.0f, border, 1.0f);
    const alg_color accent_bar = (tip.diag_severity == 0)
        ? (lt ? alg_color{214, 48, 49, 255} : alg_color{235, 87, 87, 255})
        : (tip.diag_severity == 1)
            ? (lt ? alg_color{214, 144, 0, 255} : alg_color{240, 178, 42, 255})
            : kv.badge_bd;
    const alg_rect bar{b.x + 4.0f, b.y + 6.0f, 3.0f, std::max(8.0f, b.h - 12.0f)};
    alg_canvas_fill_round_rect(cv, &bar, 1.5f, accent_bar);

    const alg_rect inner{b.x + 13.0f, b.y + 6.0f, std::max(0.0f, b.w - 24.0f), std::max(0.0f, b.h - 12.0f)};
    alg_canvas_push_clip_rect(cv, &inner);

    float y = b.y + 8.0f;

    // 置顶编译诊断横幅（错误红 / 警告琥珀黄）
    if (!st->diag_lines.empty()) {
        const bool is_err = (tip.diag_severity == 0);
        const alg_color dbg = is_err
            ? (lt ? alg_color{255, 240, 240, 255} : alg_color{74, 30, 34, 255})
            : (lt ? alg_color{255, 248, 226, 255} : alg_color{72, 54, 22, 255});
        const alg_color dbd = is_err
            ? (lt ? alg_color{236, 156, 156, 255} : alg_color{180, 68, 72, 255})
            : (lt ? alg_color{232, 184, 72, 255}  : alg_color{190, 138, 36, 255});
        const alg_color dfg = is_err
            ? (lt ? alg_color{176, 24, 24, 255}   : alg_color{255, 168, 168, 255})
            : (lt ? alg_color{142, 82, 0, 255}    : alg_color{255, 220, 128, 255});
        const float box_h = 8.0f + static_cast<float>(st->diag_lines.size()) * 17.5f;
        const alg_rect dbox{inner.x, y, inner.w, box_h};
        alg_canvas_fill_round_rect(cv, &dbox, 4.0f, dbg);
        alg_canvas_stroke_round_rect(cv, &dbox, 4.0f, dbd, 1.0f);
        float dy = y + 4.0f;
        for (const auto& dl : st->diag_lines) {
            const alg_rect dr{inner.x + 7.0f, dy, std::max(10.0f, inner.w - 14.0f), 17.5f};
            alg_canvas_draw_text_sized(cv, self, dl.c_str(), &dr, dfg,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);
            dy += 17.5f;
        }
        y += box_h;
        if (!tip.title.empty()) y += 7.0f;
    }

    if (tip.title.empty()) {
        alg_canvas_pop_clip(cv);
        if (use_fade_layer) alg_canvas_pop_layer(cv);
        if (lift_y > 0.01f) alg_canvas_pop_translation(cv);
        return 1;
    }

    const float hdr_h = 20.0f;

    // 左侧 16×16 分类徽章
    const alg_rect badge{inner.x, y + 2.0f, 16.0f, 16.0f};
    alg_canvas_fill_round_rect(cv, &badge, 3.5f, kv.badge_bg);
    alg_canvas_stroke_round_rect(cv, &badge, 3.5f, kv.badge_bd, 1.0f);
    alg_canvas_draw_text_sized(cv, self, kv.glyph, &badge, kv.badge_fg,
                               ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.0f);

    // 右上角来源胶囊标签
    float right_limit = inner.x + inner.w;
    if (!tip.kind_tag.empty()) {
        const alg_size tm = alg_canvas_measure_text(cv, self, tip.kind_tag.c_str(), 0.0f);
        const float pw = std::clamp(tm.w * 0.88f + 14.0f, 44.0f, 112.0f);
        const alg_rect pill{inner.x + inner.w - pw, y + 1.5f, pw, 17.0f};
        alg_color pbg = kv.badge_bg;
        pbg.a = lt ? 235 : 210;
        alg_color pbd = kv.badge_bd;
        pbd.a = lt ? 160 : 155;
        alg_canvas_fill_round_rect(cv, &pill, 4.0f, pbg);
        alg_canvas_stroke_round_rect(cv, &pill, 4.0f, pbd, 1.0f);
        alg_canvas_draw_text_sized(cv, self, tip.kind_tag.c_str(), &pill, kv.badge_fg,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.0f);
        right_limit = pill.x - 8.0f;
    }

    // 标题行：命令/子程序用 `〈返回类型〉 名称`，变量/成员/常量用 `名称 : 类型`
    float tx = badge.x + badge.w + 7.0f;
    auto draw_hdr_seg = [&](const std::string& txt, alg_color fg, int32_t weight) {
        if (txt.empty() || tx >= right_limit) return;
        const alg_size ms = alg_canvas_measure_text(cv, self, txt.c_str(), 0.0f);
        const float w = std::max(2.0f, ms.w + (weight >= 600 ? 2.0f : 0.5f));
        const alg_rect r{tx, y, std::min(w + 2.0f, right_limit - tx), hdr_h};
        if (weight >= 600) {
            alg_canvas_draw_text_weighted(cv, self, txt.c_str(), &r, fg,
                                          ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, weight);
        } else {
            alg_canvas_draw_text(cv, self, txt.c_str(), &r, fg,
                                 ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        }
        tx += w;
    };

    const bool callable_hdr = !tip.signature.empty() && tip.signature.front() == '(';
    if (callable_hdr) {
        if (!tip.return_type.empty()) draw_hdr_seg("〈" + tip.return_type + "〉 ", ret_fg, 400);
        draw_hdr_seg(tip.title, ink, 700);
    } else {
        draw_hdr_seg(tip.title, ink, 700);
        if (!tip.return_type.empty()) {
            draw_hdr_seg(" : ", muted, 400);
            draw_hdr_seg(tip.return_type, ret_fg, 600);
        }
    }
    y += hdr_h;

    // 参数签名 / 常量值行（多行自动换行）
    if (!st->sig_lines.empty()) {
        y += 3.0f;
        for (const auto& sl : st->sig_lines) {
            const alg_rect sr{inner.x, y, inner.w, 17.5f};
            alg_canvas_draw_text_sized(cv, self, sl.c_str(), &sr, sig_fg,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);
            y += 17.5f;
        }
    }

    // 元信息行（英文名 / 支持库分类 / 修饰符 / DLL 路径）
    if (!tip.meta_line.empty()) {
        y += 2.5f;
        const alg_rect mr{inner.x, y, inner.w, 16.5f};
        alg_canvas_draw_text_sized(cv, self, tip.meta_line.c_str(), &mr, muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
        y += 16.5f;
    }

    // 分隔线 + 详细说明 / 备注 / 成员摘要
    if (!st->desc_lines.empty()) {
        y += 5.0f;
        const alg_rect sep{inner.x, std::floor(y), inner.w, 1.0f};
        alg_canvas_fill_rect(cv, &sep, divider);
        y += 5.0f;
        for (const auto& dl : st->desc_lines) {
            const alg_rect dr{inner.x, y, inner.w, 17.5f};
            alg_canvas_draw_text_sized(cv, self, dl.c_str(), &dr, desc_fg,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);
            y += 17.5f;
        }
    }

    alg_canvas_pop_clip(cv);
    if (use_fade_layer) alg_canvas_pop_layer(cv);
    if (lift_y > 0.01f) alg_canvas_pop_translation(cv);
    return 1;
}

struct HoverTipOverlay {
    alg_widget           widget = 0;
    alg_widget           target_editor = 0;
    core::HoverTipResult state;
    bool                 light_theme = false;

    void ensure_created(alg_window win) {
        if (widget || !win) return;
        alg_widget root = alg_window_root(win);
        const alg_rect zero{0, 0, 0, 0};
        widget = alg_widget_create_ex(root, "easycore.hover_tip", &zero);
        alg_widget_set_visible(widget, 0);
        alg_widget_set_focusable(widget, 0);
        alg_widget_set_font_family(widget, ALGUI_EC_BODY_FONT_UTF8);
        alg_widget_set_font_size(widget, 12.0f);
    }

    void sync_font(float size_pt) {
        if (!widget) return;
        alg_widget_set_font_family(widget, ALGUI_EC_BODY_FONT_UTF8);
        alg_widget_set_font_size(widget, std::clamp(size_pt, 11.5f, 15.0f));
        alg_widget_invalidate(widget);
    }

    void apply_theme(bool lt) {
        light_theme = lt;
        if (!widget) return;
        if (auto* st = static_cast<HoverTipState*>(alg_widget_user_data(widget))) {
            st->light_theme = lt;
        }
        alg_widget_invalidate(widget);
    }

    void hide() {
        if (widget) {
            invalidate_overlay_shadow_on_parent(widget);
            alg_widget_set_visible(widget, 0);
        }
        target_editor = 0;
        state = {};
    }

    bool is_visible() const {
        return widget != 0 && alg_widget_is_visible(widget) != 0 && state.active;
    }

    const core::HoverTipResult& current() const { return state; }

    void show_at(alg_window win,
                 alg_widget editor,
                 const core::HoverTipResult& tip,
                 const alg_rect& anchor_rect,
                 bool lt) {
        if (!win || !editor || !tip.active) {
            hide();
            return;
        }
        const bool was_visible = is_visible();
        ensure_created(win);
        light_theme = lt;
        target_editor = editor;
        state = tip;

        const alg_size ws = alg_window_client_size(win);
        const float max_card_w = std::max(320.0f, std::min(680.0f, ws.w - 24.0f));

        // 依据诊断横幅/标题/签名/元信息/说明动态收紧卡片宽度，既紧凑又零裁切
        float desired_inner = 0.0f;
        if (!tip.diag_banner.empty()) {
            size_t lp = 0;
            while (lp < tip.diag_banner.size()) {
                const size_t nl = tip.diag_banner.find('\n', lp);
                const std::string seg(nl == std::string::npos
                    ? tip.diag_banner.substr(lp) : tip.diag_banner.substr(lp, nl - lp));
                desired_inner = std::max(desired_inner,
                    alg_window_measure_text(win, widget, seg.c_str(), 0.0f).w + 22.0f);
                if (nl == std::string::npos) break;
                lp = nl + 1;
            }
        }
        if (!tip.title.empty()) {
            std::string hdr_probe = tip.title;
            if (!tip.return_type.empty()) hdr_probe += " 〈" + tip.return_type + "〉";
            const float hdr_w = alg_window_measure_text(win, widget, hdr_probe.c_str(), 0.0f).w + 36.0f +
                                (tip.kind_tag.empty() ? 0.0f : (alg_window_measure_text(win, widget, tip.kind_tag.c_str(), 0.0f).w + 26.0f));
            desired_inner = std::max(desired_inner, hdr_w);
        }
        if (!tip.signature.empty()) {
            desired_inner = std::max(desired_inner,
                alg_window_measure_text(win, widget, tip.signature.c_str(), 0.0f).w + 10.0f);
        }
        if (!tip.meta_line.empty()) {
            desired_inner = std::max(desired_inner,
                alg_window_measure_text(win, widget, tip.meta_line.c_str(), 0.0f).w + 10.0f);
        }
        if (!tip.description.empty()) {
            size_t lp = 0;
            while (lp < tip.description.size()) {
                const size_t nl = tip.description.find('\n', lp);
                const std::string seg(nl == std::string::npos
                    ? tip.description.substr(lp) : tip.description.substr(lp, nl - lp));
                desired_inner = std::max(desired_inner,
                    alg_window_measure_text(win, widget, seg.c_str(), 0.0f).w + 10.0f);
                if (nl == std::string::npos) break;
                lp = nl + 1;
            }
        }
        const float pw = std::clamp(std::ceil(desired_inner + 28.0f), 250.0f, max_card_w);
        const float inner_w = std::max(120.0f, pw - 26.0f);

        const float avail_h = std::max(160.0f, ws.h - 110.0f);
        const size_t max_desc_lines = static_cast<size_t>(std::clamp(std::floor(avail_h / 17.5f), 10.0f, 34.0f));
        auto diag_lines = tip.diag_banner.empty()
            ? std::vector<std::string>{}
            : wrap_hover_text_lines(win, widget, tip.diag_banner, std::max(100.0f, inner_w - 14.0f), 12);
        auto sig_lines = wrap_hover_text_lines(win, widget, tip.signature, inner_w, 6);
        auto desc_lines = wrap_hover_text_lines(win, widget, tip.description, inner_w, max_desc_lines);

        float ph = 16.0f; // 顶距 + 底距
        if (!diag_lines.empty()) {
            ph += 8.0f + static_cast<float>(diag_lines.size()) * 17.5f;
            if (!tip.title.empty()) ph += 7.0f;
        }
        if (!tip.title.empty()) {
            ph += 20.0f;
            if (!sig_lines.empty()) ph += 3.0f + static_cast<float>(sig_lines.size()) * 17.5f;
            if (!tip.meta_line.empty()) ph += 2.5f + 16.5f;
            if (!desc_lines.empty()) ph += 10.0f + static_cast<float>(desc_lines.size()) * 17.5f;
        }
        ph = std::ceil(std::max(38.0f, ph));

        if (auto* st = static_cast<HoverTipState*>(alg_widget_user_data(widget))) {
            st->tip = state;
            st->diag_lines = std::move(diag_lines);
            st->sig_lines = std::move(sig_lines);
            st->desc_lines = std::move(desc_lines);
            st->light_theme = lt;
            if (!was_visible) {
                alg_spring_snap(&st->fade, 0.78f);
                alg_spring_set_target(&st->fade, 1.0f);
                alg_widget_request_frame(widget, 16.0f);
            }
        }

        // 默认锚定在悬停字符/表头正下方（与 VS 2026 / MFC 悬停提示一致），贴底时自动翻至上方
        float px = std::clamp(anchor_rect.x - 6.0f, 8.0f, std::max(8.0f, ws.w - pw - 10.0f));
        float py = anchor_rect.y + anchor_rect.h + 6.0f;
        if (py + ph > ws.h - 28.0f) {
            const float above = anchor_rect.y - ph - 6.0f;
            if (above >= 32.0f) {
                py = above;
            } else {
                py = std::max(32.0f, ws.h - ph - 28.0f);
            }
        }

        if (was_visible) invalidate_overlay_shadow_on_parent(widget);
        const alg_rect br{std::floor(px), std::floor(py), pw, ph};
        alg_widget_set_bounds(widget, &br);
        alg_widget_set_visible(widget, 1);
        invalidate_overlay_shadow_on_parent(widget);
    }
};

//  4) VS 2026 风格未信任支持库（SHA-256）确认对话框
//     decision: 2 = 信任并载入, 1 = 仅安全查看(不加载未信任库), 0 = 取消

inline std::unique_ptr<DialogSession> open_lib_trust_confirm_dialog(
    alg_engine engine, alg_window owner,
    const std::string& context_title,
    const std::vector<core::UntrustedLibCandidate>& items,
    bool allow_safe_view,
    std::function<void(int)> on_decision,
    bool show = true) {
    const bool lt = active_light_theme();
    const std::string title = context_title.empty()
        ? "安全信任确认 — 未认证支持库 (SHA-256)"
        : context_title;
    auto sess = create_modal_dialog_shell(engine, owner, title.c_str(), 640, 396, false);
    if (!sess) return nullptr;

    struct TrustCtx {
        DialogSession* sess = nullptr;
        std::function<void(int)> cb;
        bool decided = false;
    };
    auto* ctx = new TrustCtx{sess.get(), std::move(on_decision), false};
    sess->cleanup = [ctx] {
        if (!ctx->decided && ctx->cb) ctx->cb(0);
        delete ctx;
    };

    const bool has_modified = std::any_of(items.begin(), items.end(), [](const core::UntrustedLibCandidate& c) {
        return c.status == core::LibTrustStatus::UntrustedModified;
    });
    const alg_color bg      = lt ? alg_color{244, 244, 248, 255} : alg_color{34, 34, 36, 255};
    const alg_color card_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
    const alg_color border  = lt ? alg_color{208, 208, 218, 255} : alg_color{64, 64, 68, 255};
    const alg_color ink     = lt ? alg_color{28, 28, 34, 255}    : alg_color{236, 236, 238, 255};
    const alg_color muted   = lt ? alg_color{92, 92, 106, 255}   : alg_color{168, 168, 178, 255};
    const alg_color warn_bg = has_modified
        ? (lt ? alg_color{254, 238, 238, 255} : alg_color{68, 32, 36, 255})
        : (lt ? alg_color{255, 246, 224, 255} : alg_color{62, 52, 28, 255});
    const alg_color warn_bd = has_modified
        ? (lt ? alg_color{220, 72, 78, 255} : alg_color{214, 92, 98, 255})
        : (lt ? alg_color{218, 166, 48, 255} : alg_color{198, 148, 42, 255});
    const alg_color warn_fg = has_modified
        ? (lt ? alg_color{168, 24, 32, 255} : alg_color{255, 162, 166, 255})
        : (lt ? alg_color{128, 82, 0, 255}  : alg_color{248, 212, 126, 255});
    const alg_color accent  = lt ? alg_color{86, 73, 176, 255}   : alg_color{124, 110, 236, 255};

    alg_widget root = alg_window_root(sess->win);
    alg_widget_set_style_color_all(root, ALG_STYLE_BACKGROUND, bg);

    auto col = algui::column(algui::Ui(root)).fill_parent(true).padding(16.0f).gap(10.0f);

    auto banner = algui::column(algui::Ui(col.handle())).padding(10.0f).gap(4.0f);
    algui::layout_item(banner.handle()).height(86.0f);
    alg_widget_set_style_color_all(banner.handle(), ALG_STYLE_BACKGROUND, warn_bg);
    alg_widget_set_style_color_all(banner.handle(), ALG_STYLE_BORDER_COLOR, warn_bd);
    alg_widget_set_style_number(banner.handle(), ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(banner.handle(), ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);

    const alg_rect zr{0, 0, 0, 0};
    auto make_label = [&](alg_widget parent, const char* text, float fsize, alg_color fg,
                          float h, int weight = 400) -> alg_widget {
        alg_widget w = alg_label_create(parent, &zr, text);
        alg_widget_set_font_size(w, fsize);
        alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, fg);
        if (weight != 400) alg_widget_set_style_number(w, ALG_STYLE_FONT_WEIGHT, static_cast<float>(weight), ALG_STYLE_ANY_STATE);
        algui::layout_item(w).height(h);
        return w;
    };

    const std::string title_line = has_modified
        ? ("高风险提醒：检测到 " + std::to_string(items.size()) + " 个支持库与官方发行哈希不一致或未认证")
        : ("安全确认：检测到 " + std::to_string(items.size()) + " 个未在官方/本地信任清单中的支持库");
    make_label(banner.handle(), title_line.c_str(), 13.0f, warn_fg, 20.0f, 600);
    make_label(banner.handle(),
        "支持库 (.fne/.fnl) 包含原生可执行代码；仅确认来源可靠时再允许在独立沙盒中载入并还原源码。",
        11.5f, ink, 18.0f);
    make_label(banner.handle(),
        "点击「信任并载入」会将下列文件的 SHA-256 写入本地信任清单，后续同哈希文件不再重复提示。",
        11.5f, ink, 18.0f);

    alg_widget lv_w = alg_widget_create_ex(col.handle(), ALGUI_CLASS_LIST_VIEW, &zr);
    algui::layout_item(lv_w).flex_grow(1.0f).min_height(150.0f);
    alg_widget_set_font_size(lv_w, 12.0f);
    alg_widget_set_style_color_all(lv_w, ALG_STYLE_BACKGROUND, card_bg);
    alg_widget_set_style_color_all(lv_w, ALG_STYLE_BORDER_COLOR, border);
    alg_widget_set_style_number(lv_w, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(lv_w, ALGUI_STYLE_LIST_HEADER_COLOR,
        lt ? alg_color{236, 236, 242, 255} : alg_color{46, 46, 50, 255});
    alg_widget_set_style_color_all(lv_w, ALGUI_STYLE_LIST_HEADER_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(lv_w, ALGUI_STYLE_LIST_TEXT_COLOR, ink);
    const alg_list_column cols[4] = {
        {"支持库文件", 128.0f, 88.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"来源", 94.0f, 76.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"校验结果", 148.0f, 110.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"SHA-256 / 路径", 0.0f, 160.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
    };
    algui::ListView lv(lv_w);
    lv.column_defs(cols, 4).row_height(24.0f).header_height(24.0f);
    for (const auto& item : items) {
        const std::string disp = (!item.display_name.empty() && item.display_name != item.file_name)
            ? (item.display_name + " (" + item.file_name + ")") : item.file_name;
        const char* src_txt = item.from_project_dir ? "工程目录自带" : "本地支持库目录";
        const char* st_txt = (item.status == core::LibTrustStatus::UntrustedModified)
            ? "与官方哈希不一致" : "未知第三方支持库";
        const std::string sha_short = item.sha256.size() >= 16
            ? (item.sha256.substr(0, 16) + "…") : item.sha256;
        const std::string info = sha_short + (item.path_utf8.empty() ? std::string{} : ("  " + item.path_utf8));
        const char* r[4] = {disp.c_str(), src_txt, st_txt, info.c_str()};
        lv.add_row(r, 4);
    }

    make_label(col.handle(),
        "提示：使用官方安装包或「支持库包管理」安装的官方支持库会自动通过哈希校验，无需确认。",
        11.0f, muted, 16.0f);

    auto actions = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(actions.handle()).height(30.0f);
    struct ActionPair { TrustCtx* c; int decision; };
    const int btn_count = allow_safe_view ? 3 : 2;
    auto* pairs = new ActionPair[3]{{ctx, 2}, {ctx, 1}, {ctx, 0}};
    auto prev_cleanup = std::move(sess->cleanup);
    sess->cleanup = [prev = std::move(prev_cleanup), pairs]() mutable {
        if (prev) prev();
        delete[] pairs;
    };
    struct BtnSpec { const char* text; bool primary; int pair_idx; };
    const BtnSpec kBtns3[3] = {
        {"信任并载入", true, 0},
        {"仅安全查看（不加载）", false, 1},
        {"取消", false, 2},
    };
    const BtnSpec kBtns2[2] = {
        {"信任并载入", true, 0},
        {"取消", false, 2},
    };
    const BtnSpec* specs = allow_safe_view ? kBtns3 : kBtns2;
    for (int bi = 0; bi < btn_count; ++bi) {
        const auto& kb = specs[bi];
        alg_widget bw = alg_button_create(actions.handle(), &zr, kb.text);
        algui::layout_item(bw).flex_grow(1.0f).height(28.0f);
        alg_widget_set_font_size(bw, 12.0f);
        alg_widget_set_style_number(bw, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(bw, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        if (kb.primary) {
            alg_widget_set_style_color_all(bw, ALG_STYLE_BACKGROUND, accent);
            alg_widget_set_style_color_all(bw, ALG_STYLE_BORDER_COLOR, accent);
            alg_widget_set_style_color_all(bw, ALG_STYLE_TEXT_COLOR, {255, 255, 255, 255});
        } else {
            alg_widget_set_style_color_all(bw, ALG_STYLE_BACKGROUND, card_bg);
            alg_widget_set_style_color_all(bw, ALG_STYLE_BORDER_COLOR, border);
            alg_widget_set_style_color_all(bw, ALG_STYLE_TEXT_COLOR, ink);
        }
        alg_widget_on_click(bw, [](alg_widget, void* u) {
            auto* ap = static_cast<ActionPair*>(u);
            if (!ap || !ap->c || ap->c->decided) return;
            ap->c->decided = true;
            if (ap->c->cb) ap->c->cb(ap->decision);
            if (ap->c->sess) ap->c->sess->request_close();
        }, &pairs[kb.pair_idx]);
    }

    algui_layout_apply(root);
    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

} // namespace easycore_ide
