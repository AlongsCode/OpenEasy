#include "ide_app.hpp"
#include "eobjparse/sections/conditional_flow.hpp"

namespace easycore_ide {
namespace {

using namespace eobjparse::sections;

MacroTarget preview_target(const IdeApp& app) {
    const auto arch = effective_build_arch(app);
    const auto mode = app.build_toolbar_mode;
    const auto type = app.project_doc.raw.systemInfo.target;
    const bool module = type == CompileTarget::WindowsModule || type == CompileTarget::LinuxModule;
    const bool linux64 = type == CompileTarget::LinuxModule ||
                         (!module && arch == core::BuildArch::LinuxX64);
    // 与构建服务一致，Windows 的调试载体固定为 x86，Linux 运行使用静态构建。
    const bool android = core::is_android_arch(arch);
    const bool debug = mode == core::BuildMode::Debug && type != CompileTarget::LinuxModule;
    return {.linuxX64 = linux64,
            .windowsX64 = !module && !debug && arch == core::BuildArch::X64,
            .debug = debug,
            .staticLink = linux64 || android || (!module && mode == core::BuildMode::Static),
            .androidArm64 = arch == core::BuildArch::AndroidArm64,
            .androidArmv7a = arch == core::BuildArch::AndroidArmv7a,
            .androidX64 = arch == core::BuildArch::AndroidX64};
}

void apply_defined_macro_words(alg_widget ed, const CompileConditions& cc) {
    if (!ed) return;
    std::vector<std::string> storage;
    storage.reserve(24);
    if (cc.target) {
        for (const auto& macro : BuiltinCompileMacros()) {
            if (!cc.ShadowsBuiltin(macro) && macro.enabled(*cc.target)) {
                storage.emplace_back(macro.name);
            }
        }
    }
    if (const auto* active = cc.ActiveMacros()) {
        std::string_view list = *active;
        while (!list.empty()) {
            const size_t comma = list.find(',');
            std::string_view tok = (comma == std::string_view::npos) ? list : list.substr(0, comma);
            while (!tok.empty() && static_cast<unsigned char>(tok.front()) <= 0x20u) tok.remove_prefix(1);
            while (!tok.empty() && static_cast<unsigned char>(tok.back()) <= 0x20u) tok.remove_suffix(1);
            if (!tok.empty()) storage.emplace_back(tok);
            if (comma == std::string_view::npos) break;
            list.remove_prefix(comma + 1);
        }
    }
    std::vector<const char*> ptrs;
    ptrs.reserve(storage.size());
    for (const auto& s : storage) ptrs.push_back(s.c_str());
    algui_code_editor_set_words(ed, ALGUI_CODE_WORDS_MACROS, ptrs.data(), static_cast<int32_t>(ptrs.size()));
}

void apply_preview(const IdeApp& app, DocTabInfo& tab) {
    const auto ed = tab.editor;
    if (!ed || tab.kind != DocTabInfo::Kind::Code) return;
    const auto& cc = app.preview_conditions;
    apply_defined_macro_words(ed, cc);
    const auto& assemblies = app.project_doc.raw.program.assemblies;
    const bool inactive_window = !core::project_windows_enabled(app.project_doc.raw) && tab.asm_index >= 0 &&
        static_cast<size_t>(tab.asm_index) < assemblies.size() && assemblies[tab.asm_index].IsWindow();
    const int count = algui_code_editor_row_count(ed);
    tab.condition_row_count = count;
    auto& ranges = tab.inactive_ranges;
    ranges.clear();
    const auto cell = [ed](int row, int col) -> std::string_view {
        const char* value = algui_code_editor_cell_text(ed, row, col);
        return value ? value : "";
    };
    // .否则 和块尾不占编辑器行，直接使用代码页解析好的逻辑行范围，折叠时也有效。
    std::vector<DocTabInfo::InactiveRange> branches;
    std::vector<int> flow_ends(count, -1);
    int32_t first, otherwise, last;
    for (int32_t i = 0; algui_code_editor_flow_range(ed, i, &first, &otherwise, &last); ++i)
        if (first >= 0 && first < count) flow_ends[first] = last;
    for (int32_t i = 0; algui_code_editor_flow_range(ed, i, &first, &otherwise, &last); ++i) {
        const auto line = cell(first, 0);
        if (line.starts_with("条件判断")) {
            // 默认和结束行在设计视图中不可见。嵌套块有各自的范围，不能当成同级分支。
            ConditionalFlow flow;
            const auto saved = branches.size();
            int start = first;
            std::string reason;
            for (int row = first; row <= last; ++row) {
                const bool fallback = row == otherwise;
                const auto current = cell(row, 0);
                const bool nested = row != first && flow_ends[row] >= row;
                if (fallback || (!nested && current.starts_with("条件判断"))) {
                    if (!flow.active()) branches.push_back({start, row - 1, reason});
                    start = row;
                    reason = fallback ? "条件默认" : std::string(current);
                    std::string marker = "." + reason;
                    if (row == first && !current.starts_with("条件判断开始"))
                        marker.insert(std::string_view(".条件判断").size(), "开始");
                    if (!flow.consume(marker, cc).value_or(false)) {
                        branches.resize(saved);
                        start = last + 1;
                        break;
                    }
                }
                if (nested) row = flow_ends[row];
            }
            if (start <= last && !flow.active()) branches.push_back({start, last, reason});
            continue;
        }
        if (!line.starts_with("如果")) continue;
        const auto value = core::preview_compile_branch(line, cc);
        if (!value) continue;
        const int lo = *value ? otherwise : first + 1;
        const int hi = !*value && otherwise >= 0 ? otherwise - 1 : last;
        if (lo >= 0 && hi >= lo)
            branches.push_back({lo, hi, *value ? "否则 · " + std::string(line) : std::string(line)});
    }
    std::sort(branches.begin(), branches.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });
    size_t branch = 0;
    const auto mark = [&](int row, const std::string& declaration_reason) {
        while (branch < branches.size() && branches[branch].last < row) ++branch;
        const auto& reason = declaration_reason.empty() && branch < branches.size() &&
            branches[branch].first <= row ? branches[branch].reason : declaration_reason;
        const uint32_t old = algui_code_editor_row_flags(ed, row);
        const uint32_t flags = reason.empty() ? old & ~ALGUI_CODE_ROW_INACTIVE : old | ALGUI_CODE_ROW_INACTIVE;
        if (flags != old) algui_code_editor_set_row_flags(ed, row, flags);
        if (reason.empty()) return;
        if (!ranges.empty() && ranges.back().last == row - 1 && ranges.back().reason == reason)
            ranges.back().last = row;
        else
            ranges.push_back({row, row, reason});
    };

    const std::string implicit_condition = inactive_window ? "WINDOWS" : "";
    std::string assembly = implicit_condition, block = assembly;
    for (int row = 0; row < count;) {
        const auto kind = algui_code_editor_row_decl_kind(ed, row);
        const int col = decl_kind_attr_name_col(kind);
        if (col < 0 || kind == ALGUI_CODE_DECL_ATTRIBUTE) {
            mark(row++, block);
            continue;
        }
        const bool is_assembly = kind == ALGUI_CODE_DECL_ASSEMBLY || kind == ALGUI_CODE_DECL_CLASS;
        const bool is_block = kind == ALGUI_CODE_DECL_SUB || kind == ALGUI_CODE_DECL_DLL_CMD ||
                              kind == ALGUI_CODE_DECL_DATA_TYPE;
        if (is_assembly) assembly = implicit_condition;
        if (is_assembly || is_block || kind == ALGUI_CODE_DECL_ASSEMBLY_VAR || kind == ALGUI_CODE_DECL_GLOBAL)
            block = assembly;
        std::string reason = block;
        int end = row;
        // 第一项嵌在声明行，后续项在同一属性列的续行。先求交集再给整组着色。
        do {
            if (reason.empty() && IsEnableCondition(cell(end, col))) {
                const auto expr = cell(end, col + 1);
                if (auto result = cc.Evaluate(expr); result && !*result) reason = expr;
            }
            ++end;
        } while (end < count && algui_code_editor_row_decl_kind(ed, end) == ALGUI_CODE_DECL_ATTRIBUTE);
        if (reason.empty() && (is_assembly || is_block || kind == ALGUI_CODE_DECL_GLOBAL ||
            kind == ALGUI_CODE_DECL_LOCAL || kind == ALGUI_CODE_DECL_ASSEMBLY_VAR)) {
            const auto remark = cell(row, col + 2);
            if (!cc.IncludesRemark(remark)) reason = remark;
        }
        if (is_assembly) assembly = reason;
        if (is_assembly || is_block) block = reason;
        while (row < end) mark(row++, reason);
    }
}

} // namespace

void sync_defined_macro_words(const IdeApp& app, alg_widget target) {
    CompileConditions effective = app.preview_conditions;
    if (!effective.target) {
        effective.activeIndex = app.project_doc.raw.compileConditions.activeIndex;
        effective.macros = app.project_doc.raw.compileConditions.macros;
        effective.target = preview_target(app);
    }
    if (target) {
        apply_defined_macro_words(target, effective);
        return;
    }
    for (const auto& tab : app.doc_list) {
        if (tab.kind == DocTabInfo::Kind::Code && tab.editor) {
            apply_defined_macro_words(tab.editor, effective);
        }
    }
}

void sync_condition_preview(IdeApp& app) {
    auto& current = app.preview_conditions;
    const auto& cc = app.project_doc.raw.compileConditions;
    const auto target = preview_target(app);
    // MacroTarget is session-only. Use the same target for semantic lookup and row shading.
    app.project_doc.raw.compileConditions.target = target;
    const auto& raw = app.project_doc.raw;
    app.sdk_meta.set_ui_kind(core::project_windows_enabled(raw)
        ? core::project_ui_kind(raw.systemInfo.target) : edk::runtime::UiKind::None);
    if (current.target && current.target->linuxX64 == target.linuxX64 &&
        current.target->androidArm64 == target.androidArm64 && current.target->androidArmv7a == target.androidArmv7a &&
        current.target->androidX64 == target.androidX64 &&
        current.target->windowsX64 == target.windowsX64 && current.target->debug == target.debug &&
        current.target->staticLink == target.staticLink && cc.activeIndex == current.activeIndex &&
        cc.macros == current.macros) return;
    current.activeIndex = cc.activeIndex;
    current.macros = cc.macros;
    current.target = target;
    for (auto& tab : app.doc_list) apply_preview(app, tab);
}

void update_condition_rows(IdeApp& app, alg_widget ed, int32_t changed_row) {
    if (!ed) return;
    sync_condition_preview(app);
    for (auto& tab : app.doc_list) {
        if (tab.editor != ed) continue;
        // 普通语句的单元格编辑不会改变条件范围。
        if (changed_row >= 0 && tab.condition_row_count == algui_code_editor_row_count(ed) &&
            algui_code_editor_row_decl_kind(ed, changed_row) == ALGUI_CODE_DECL_NONE) {
            const char* text = algui_code_editor_cell_text(ed, changed_row, 0);
            if (!text || (!std::string_view(text).starts_with("如果") &&
                          !std::string_view(text).starts_with("条件判断"))) return;
        }
        apply_preview(app, tab);
        return;
    }
}

std::string_view inactive_condition(const IdeApp& app, alg_widget ed, int32_t row) {
    if (!(algui_code_editor_row_flags(ed, row) & ALGUI_CODE_ROW_INACTIVE)) return {};
    for (const auto& tab : app.doc_list) {
        if (tab.editor != ed) continue;
        for (const auto& range : tab.inactive_ranges)
            if (row >= range.first && row <= range.last) return range.reason;
        break;
    }
    return {};
}

} // namespace easycore_ide
