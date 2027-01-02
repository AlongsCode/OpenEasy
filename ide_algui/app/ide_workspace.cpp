#include "ide_workspace.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace easycore_ide {

//  1) 内置易语言工程展示样例（无参数启动时用于展示表格、流程线、折叠与标记）

extern const char* const kShowcaseAssemblyCode =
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
    "' 初始化状态栏与多文档标签（直接使用 UTF-8 文本）\n"
    "标题文本 ＝ #应用名称 ＋ \" · \" ＋ #构建日期\n"
    "校验结果 ＝ 计算校验值 (42, 窗口已初始化, 活动任务队列)\n"
    ".如果 (校验结果 ＞ 0 且 窗口已初始化 ＝ 假)\n"
    "    窗口已初始化 ＝ 真\n"
    "    .如果真 (取数组成员数 (活动任务队列) ＝ 0)\n"
    "        加入成员 (活动任务队列, \"加载核心支持库元数据\")  ' 核心支持库命令\n"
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

extern const char* const kEasyCoreSampleCode = kShowcaseAssemblyCode;

extern const char* const kShowcaseGlobalsCode =
    ".版本 2\n"
    "\n"
    ".全局变量 全局日志级别, 整数型, 公开, , 0=静默 1=信息 2=详细\n"
    ".全局变量 活动工程路径, 文本型, , , 当前打开的 .e 文件 UTF-8 路径\n"
    ".全局变量 已信任库哈希, 文本型, 公开, 0, VS 2026 风格支持库 SHA-256 信任表\n";

extern const char* const kShowcaseDataTypesCode =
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

extern const char* const kShowcaseDllCode =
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

extern const char* const kShowcaseConstantsCode =
    ".版本 2\n"
    "\n"
    ".常量 应用名称, \"易镜\", 公开, 主窗口标题前缀\n"
    ".常量 构建日期, [2026年12月4日], 公开, 发行日期常量\n"
    ".常量 默认超时毫秒, 3000, , 后台编译与设计宿主通信超时\n"
    ".常量 启用安全信任校验, 真, 公开, 打开未知 .e 或第三方支持库前强制确认\n";

extern const char* const kShowcaseResourcesCode =
    ".版本 2\n"
    "\n"
    ".图片资源 启动图标, <PNG 图标 1024 字节>, 公开, 窗口左上角主图标\n"
    ".图片资源 工具条图集, <PNG 图集 16x16 x 34>, , IDE 标准与对齐工具条图标\n"
    ".声音资源 编译完成提示音, <WAV 音频 8192 字节>, , 编译成功播放\n";

//  2) 代码编辑器统一主题 & 核心支持库高亮词表

void populate_krnln_syntax_words(alg_widget ce, const core::SdkMetadataIndex* sdk,
                                 edk::abi::OsFlag target_os) {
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

void apply_code_editor_theme(alg_widget ce, bool lt,
                             const core::IdeEditorSettings* settings) {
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

//  3) 实时源码提取、编辑单元格上下文检测与补全分类配色

std::string export_code_editor_source_utf8(alg_widget editor) {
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

edk::attrs::TargetMask decl_kind_to_attr_target(int32_t dk) noexcept {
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

int32_t decl_kind_attr_name_col(int32_t dk) noexcept {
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

void detect_live_editor_context(alg_widget editor,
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

CompletionKindVisual completion_kind_visual(core::CompletionKind kind, bool lt) {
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

//  4) 未信任支持库（SHA-256）确认对话框
//     decision: 2 = 信任并载入, 1 = 仅安全查看(不加载未信任库), 0 = 取消

std::unique_ptr<DialogSession> open_lib_trust_confirm_dialog(
    alg_engine engine, alg_window owner,
    const std::string& context_title,
    const std::vector<core::UntrustedLibCandidate>& items,
    bool allow_safe_view,
    std::function<void(int)> on_decision,
    bool show) {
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
