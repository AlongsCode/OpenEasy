#pragma once

#include "ide_app.hpp"

#include <string_view>

namespace easycore_ide {

int run_self_test(IdeApp& app);
int verify_e_directory(alg_widget editor, const char* dir_utf8);
int run_ide_e2e_verify(IdeApp& app, bool test_clipboard);
int run_nonwin_projects_verify(IdeApp& app, const char* shot_dir_utf8);

namespace selftest_detail {

struct IdeSelfTestContext {
    IdeApp& app;
    bool ok = true;
    bool has_windows_designer = false;
    std::string saved_src;

    void req(bool cond, const char* what) {
        if (!cond) {
            std::printf("[easycore_ide] FAIL: %s\n", what);
            ok = false;
        }
    }

    void operator()(bool cond, const char* what) { req(cond, what); }
};

struct IdeVerifyContext {
    const char* prefix;
    bool ok = true;

    void req(bool cond, const char* what) {
        std::printf("%s %s: %s\n", prefix, cond ? "PASS" : "FAIL", what);
        if (!cond) ok = false;
    }

    void operator()(bool cond, const char* what) { req(cond, what); }
};

inline int32_t find_editor_stmt_row(alg_widget ed, std::string_view needle,
                                    size_t* out_pos = nullptr) {
    const int32_t n = algui_code_editor_row_count(ed);
    for (int32_t r = 0; r < n; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_NONE) continue;
        const char* txt = algui_code_editor_cell_text(ed, r, 0);
        if (!txt) continue;
        const size_t pos = std::string_view(txt).find(needle);
        if (pos != std::string_view::npos) {
            if (out_pos) *out_pos = pos;
            return r;
        }
    }
    return -1;
}

inline int32_t find_editor_row(alg_widget ed, std::string_view needle) {
    const int32_t n = algui_code_editor_row_count(ed);
    for (int32_t r = 0; r < n; ++r) {
        const char* txt = algui_code_editor_cell_text(ed, r, 0);
        if (txt && std::string_view(txt).find(needle) != std::string_view::npos) return r;
    }
    return -1;
}

inline bool find_editor_cell_rect(alg_widget ed, int32_t row, int32_t col,
                                  alg_rect& out_r, float step_x = 6.0f) {
    const alg_rect eb = alg_widget_get_bounds(ed);
    for (float py = eb.y + 8.0f; py < eb.y + eb.h - 8.0f; py += 5.0f) {
        for (float px = eb.x + 56.0f; px < eb.x + eb.w - 12.0f; px += step_x) {
            algui_code_hover_info hi{};
            if (algui_code_editor_hit_test(ed, px, py, &hi) &&
                !hi.on_heading && hi.row == row && hi.column == col) {
                out_r = hi.anchor_rect;
                return true;
            }
        }
    }
    return false;
}

inline bool intellisense_has_label(const IdeApp& app, std::string_view lbl) {
    for (const auto& it : app.intellisense.items) {
        if (it.label == lbl) return true;
    }
    return false;
}

void run_selftest_workspace_panels(IdeSelfTestContext& ctx);
void run_selftest_editor_ux(IdeSelfTestContext& ctx);
void run_selftest_editor_flow_and_waves(IdeSelfTestContext& ctx);
void run_selftest_designer_and_project(IdeSelfTestContext& ctx);

} // namespace selftest_detail
} // namespace easycore_ide
