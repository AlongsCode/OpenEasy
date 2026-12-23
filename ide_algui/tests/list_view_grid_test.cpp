#include <algui/algui.h>
#include <algui/algui_extras.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check(const char* name, bool ok) {
    std::printf("%-52s %s\n", name, ok ? "PASS" : "FAIL");
    if (!ok) ++g_failures;
}

struct OrderRecord {
    std::string code, customer, product, region;
    double price;
    int32_t qty;
    std::string status, note;
};

struct VirtualGridModel {
    std::vector<OrderRecord> rows;
    int32_t batch_paste_calls = 0, last_batch_cut = 0, last_batch_null_slots = 0, per_cell_edit_calls = 0;
};

int32_t ALG_CALL vm_row_count(void* user) {
    return static_cast<int32_t>(static_cast<VirtualGridModel*>(user)->rows.size());
}

int32_t ALG_CALL vm_cell_text(void* user, int32_t row, int32_t col, char* buf, int32_t cap) {
    const auto* m = static_cast<VirtualGridModel*>(user);
    if (row < 0 || row >= static_cast<int32_t>(m->rows.size())) return 0;
    const auto& r = m->rows[static_cast<size_t>(row)];
    std::string tmp;
    const std::string* s = nullptr;
    switch (col) {
        case 0: s = &r.code; break;
        case 1: s = &r.customer; break;
        case 2: s = &r.product; break;
        case 3: s = &r.region; break;
        case 4: { char nb[64]; std::snprintf(nb, sizeof(nb), "%.2f", r.price); tmp = nb; s = &tmp; break; }
        case 5: { char nb[32]; std::snprintf(nb, sizeof(nb), "%d", r.qty); tmp = nb; s = &tmp; break; }
        case 6: s = &r.status; break;
        case 7: s = &r.note; break;
        default: return 0;
    }
    const int32_t n = static_cast<int32_t>(s->size());
    if (buf && cap > n) std::memcpy(buf, s->data(), static_cast<size_t>(n) + 1u);
    return n;
}

int32_t ALG_CALL vm_compare(void* user, int32_t a, int32_t b, int32_t col) {
    const auto* m = static_cast<VirtualGridModel*>(user);
    if (col == 4) return m->rows[a].price < m->rows[b].price ? -1 : (m->rows[a].price > m->rows[b].price ? 1 : 0);
    if (col == 5) return m->rows[a].qty < m->rows[b].qty ? -1 : (m->rows[a].qty > m->rows[b].qty ? 1 : 0);
    char ba[256]{}, bb[256]{};
    vm_cell_text(user, a, col, ba, sizeof(ba));
    vm_cell_text(user, b, col, bb, sizeof(bb));
    return std::strcmp(ba, bb);
}

void vm_apply_cell(OrderRecord& r, int32_t col, const char* text) {
    const std::string val = text ? text : "";
    switch (col) {
        case 1: r.customer = val; break;
        case 2: r.product = val; break;
        case 3: r.region = val; break;
        case 4: r.price = std::strtod(val.c_str(), nullptr); break;
        case 5: r.qty = static_cast<int32_t>(std::strtol(val.c_str(), nullptr, 10)); break;
        case 6: r.status = val; break;
        case 7: r.note = val; break;
        default: break;
    }
}

int32_t ALG_CALL vm_on_cells_paste(alg_widget lv, int32_t start_display, int32_t start_col,
                                   int32_t rows, int32_t cols, const char* const* cells_utf8,
                                   int32_t is_cut_clear, void* user) {
    auto* m = static_cast<VirtualGridModel*>(user);
    ++m->batch_paste_calls;
    m->last_batch_cut = is_cut_clear;
    m->last_batch_null_slots = 0;
    for (int32_t dr = 0; dr < rows; ++dr) {
        const int32_t mid = algui_list_view_model_row(lv, start_display + dr);
        if (mid < 0 || mid >= static_cast<int32_t>(m->rows.size())) continue;
        for (int32_t dc = 0; dc < cols; ++dc) {
            const char* cell = cells_utf8[dr * cols + dc];
            if (!cell) { ++m->last_batch_null_slots; continue; }
            vm_apply_cell(m->rows[static_cast<size_t>(mid)], start_col + dc, cell);
        }
    }
    algui_list_view_notify(lv, 0, static_cast<int32_t>(m->rows.size()));
    return 1;
}

void ALG_CALL vm_on_cell_edit(alg_widget lv, int32_t display, int32_t col, const char* text, void* user) {
    auto* m = static_cast<VirtualGridModel*>(user);
    ++m->per_cell_edit_calls;
    const int32_t mid = algui_list_view_model_row(lv, display);
    if (mid >= 0 && mid < static_cast<int32_t>(m->rows.size())) {
        vm_apply_cell(m->rows[static_cast<size_t>(mid)], col, text);
        algui_list_view_notify(lv, mid, 1);
    }
}

void run_unit_tests(alg_engine engine) {
    alg_window_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.width = 760;
    desc.height = 460;
    alg_window win = alg_window_create(engine, &desc);
    alg_widget root = alg_window_root(win);

    const alg_rect lv_rc{20, 20, 720, 400};
    alg_widget lv = alg_widget_create_ex(root, ALGUI_CLASS_LIST_VIEW, &lv_rc);
    alg_widget_set_font_family(lv, "Microsoft YaHei UI");
    alg_widget_set_font_size(lv, 12.0f);
    alg_widget_set_style_number(lv, ALGUI_STYLE_LIST_ROW_HEIGHT, 30.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(lv, ALGUI_STYLE_LIST_HEADER_HEIGHT, 32.0f, ALG_STYLE_ANY_STATE);

    VirtualGridModel vm{};
    vm.rows = {
        {"SO-001", "华东智造", "视觉套件", "上海", 12800.0, 12, "已审批", "首批产线验收完成，需附带高帧率镜头校准报告与现场技术培训清单"},
        {"SO-002", "星辰精密", "控制卡",   "苏州", 4650.0,  35, "待复核", "支持 EtherCAT 1kHz 同步周期"},
        {"SO-003", "凌云自动", "驱动机",   "深圳", 8920.0,  18, "已审批", "已对接 MES 接口"},
        {"SO-004", "海川新能", "检测仪",   "宁德", 24500.0,  6, "生产中", "8 通道并行采集模块"},
        {"SO-005", "天工装备", "机械臂",   "杭州", 36800.0,  4, "待复核", "6 自由度 10kg 负载"},
        {"SO-006", "北辰半导", "复检台",   "无锡", 58200.0,  2, "已审批", "百级洁净室防静电包装，交付时附带光学校准证书与三方验收说明文档"},
        {"SO-007", "中科光电", "传感头",   "合肥", 15400.0,  9, "草稿",   "亚微米级分辨率"},
        {"SO-008", "鼎盛轨交", "计算盒",   "成都", 7350.0,  28, "已审批", "宽温测试"},
    };
    const alg_list_column cols[8] = {
        {"编号", 120, 80, ALG_ALIGN_LEFT,   ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE | ALG_LIST_COL_READONLY, ALG_LIST_CELL_TEXT},
        {"客户", 130, 80, ALG_ALIGN_LEFT,   ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"产品", 150, 80, ALG_ALIGN_LEFT,   ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"地区",  80, 60, ALG_ALIGN_CENTER, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"单价", 100, 70, ALG_ALIGN_RIGHT,  ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"数量",  75, 50, ALG_ALIGN_RIGHT,  ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"状态",  90, 70, ALG_ALIGN_CENTER, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"备注", 180, 90, ALG_ALIGN_LEFT,   ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
    };
    algui_list_view_set_column_defs(lv, cols, 8);
    alg_item_model model{};
    model.struct_size = sizeof(model);
    model.user = &vm;
    model.row_count = &vm_row_count;
    model.cell_text = &vm_cell_text;
    model.compare = &vm_compare;
    algui_list_view_set_model(lv, &model);
    algui_list_view_on_cells_paste(lv, &vm_on_cells_paste, &vm);
    algui_list_view_on_cell_edit(lv, &vm_on_cell_edit, &vm);

    // 虚拟排序不改底层数组 + 矩形选区（Shift/Ctrl/拖选/Shift+方向键）
    algui_list_view_set_cell_mode(lv, 1);
    algui_list_view_set_sort(lv, 4, 0);
    alg_rect r11{}, r33{}, r51{};
    algui_list_view_cell_rect(lv, 1, 1, &r11);
    algui_list_view_cell_rect(lv, 3, 3, &r33);
    algui_list_view_cell_rect(lv, 5, 1, &r51);
    alg_window_inject_mouse_ex(win, 1, r11.x + 12, r11.y + 12, 0, 0, 0);
    alg_window_inject_mouse_ex(win, 2, r11.x + 12, r11.y + 12, 0, 0, 0);
    alg_window_inject_mouse_ex(win, 1, r33.x + 12, r33.y + 12, 1, 0, 0);
    alg_window_inject_mouse_ex(win, 2, r33.x + 12, r33.y + 12, 1, 0, 0);
    algui_cell_range rg{};
    algui_list_view_cell_range_at(lv, 0, &rg);
    alg_window_inject_mouse_ex(win, 1, r51.x + 12, r51.y + 12, 0, 1, 0);
    alg_window_inject_mouse_ex(win, 2, r51.x + 12, r51.y + 12, 0, 1, 0);
    const bool sel_ok = vm.rows[0].code == "SO-001" && algui_list_view_model_row(lv, 0) == 5 &&
                        rg.row_begin == 1 && rg.col_begin == 1 && rg.row_end == 3 && rg.col_end == 3 &&
                        algui_list_view_cell_range_count(lv) == 2;
    alg_widget_set_focus(lv);
    algui_list_view_select_cell(lv, 1, 2);
    alg_window_inject_key(win, ALG_KEY_RIGHT, 1);
    alg_window_inject_key(win, ALG_KEY_DOWN, 1);
    algui_list_view_cell_range_at(lv, 0, &rg);
    check("虚拟排序与 Shift/Ctrl/方向键矩形选区",
          sel_ok && rg.row_begin == 1 && rg.col_begin == 2 && rg.row_end == 2 && rg.col_end == 3);

    // Tab 选区循环与编辑态跳过只读列
    algui_list_view_select_cell_range(lv, 1, 2, 2, 3, 0);
    alg_window_inject_key(win, ALG_KEY_TAB, 0);
    int32_t sd = -1, sc = -1;
    algui_list_view_selected_cell(lv, &sd, &sc);
    const bool wrap_ok = sd == 1 && sc == 2;
    algui_list_view_set_tab_enter_edit(lv, 1);
    algui_list_view_select_cell(lv, 0, 1);
    algui_list_view_edit_cell(lv, 0, 1);
    if (alg_widget ed = algui_list_view_editing_widget(lv)) alg_widget_set_text(ed, "北辰-VIP");
    alg_window_inject_key(win, ALG_KEY_TAB, 0);
    alg_window_inject_key(win, ALG_KEY_ESCAPE, 0);
    algui_list_view_scroll_to_column(lv, 7);
    algui_list_view_select_cell(lv, 0, 7);
    algui_list_view_edit_cell(lv, 0, 7);
    alg_window_inject_key(win, ALG_KEY_TAB, 0);
    algui_list_view_selected_cell(lv, &sd, &sc);
    alg_window_inject_key(win, ALG_KEY_ESCAPE, 0);
    check("Tab 选区循环与连续编辑跳过只读列",
          wrap_ok && vm.rows[5].customer == "北辰-VIP" && sd == 1 && sc == 1 && algui_list_view_edit_active(lv) == 0);

    // TSV 导出、原子粘贴（引号/Tab 转义 + 只读列保护）、1x1 广播填充、Ctrl+C/V/X
    algui_list_view_select_cell_range(lv, 0, 1, 1, 2, 0);
    char tsv[256]{};
    const int32_t tlen = algui_list_view_export_tsv(lv, tsv, sizeof(tsv));
    vm.batch_paste_calls = vm.per_cell_edit_calls = 0;
    algui_list_view_select_cell(lv, 2, 0);
    const int32_t m2 = algui_list_view_model_row(lv, 2);
    const std::string code2 = vm.rows[m2].code;
    const int32_t pasted = algui_list_view_paste_tsv(lv, "HACK\t\"客户\t带\"\"引号\"\"\"\t贴片机\r\n");
    const bool atomic_ok = pasted == 2 && vm.batch_paste_calls == 1 &&
                           vm.per_cell_edit_calls == 0 && vm.last_batch_null_slots == 1;
    algui_list_view_select_cell_range(lv, 3, 6, 5, 6, 0);
    const int32_t filled = algui_list_view_paste_tsv(lv, "已复核");
    alg_widget_set_focus(lv);
    algui_list_view_select_cell_range(lv, 6, 0, 6, 1, 0);
    const int32_t m6 = algui_list_view_model_row(lv, 6);
    const std::string code6 = vm.rows[m6].code;
    alg_window_inject_key_code(win, ALG_KEY_NONE, 'X', 0, 1, 0);
    check("TSV 导出/原子粘贴/广播填充与 Ctrl+X 只读保护",
          std::string_view(tsv, tlen > 0 ? tlen : 0).starts_with("北辰-VIP\t复检台\n") &&
          atomic_ok && vm.rows[m2].code == code2 &&
          vm.rows[m2].customer == "客户\t带\"引号\"" && filled == 3 &&
          vm.rows[algui_list_view_model_row(lv, 5)].status == "已复核" &&
          vm.last_batch_cut == 1 && vm.rows[m6].code == code6 && vm.rows[m6].customer.empty());

    // 冻结左 2 列几何与命中 + cell_tip 溢出浮层
    algui_list_view_set_frozen_columns(lv, 2);
    algui_list_view_set_scroll_x(lv, 0.0f);
    alg_rect f1_0{}, s4_0{}, f1_1{}, s4_1{}, s2_r{};
    algui_list_view_cell_rect(lv, 0, 1, &f1_0);
    algui_list_view_cell_rect(lv, 0, 4, &s4_0);
    algui_list_view_set_scroll_x(lv, 200.0f);
    const float sx = algui_list_view_scroll_x(lv);
    algui_list_view_cell_rect(lv, 0, 1, &f1_1);
    algui_list_view_cell_rect(lv, 0, 4, &s4_1);
    int32_t hd = -1, hc = -1;
    const alg_rect body = alg_widget_get_bounds(lv);
    algui_list_view_cell_at(lv, (f1_1.x - body.x) + 20, (f1_1.y - body.y) + 12, &hd, &hc);
    const bool hit_f = hd == 0 && hc == 1;
    algui_list_view_scroll_to_column(lv, 2);
    algui_list_view_cell_rect(lv, 0, 2, &s2_r);
    alg_widget tip = algui_cell_tip_create(root);
    alg_widget_set_font_family(tip, "Microsoft YaHei UI");
    alg_widget_set_font_size(tip, 11.5f);
    algui_list_view_set_cell_tip(lv, tip);
    algui_list_view_scroll_to_column(lv, 7);
    alg_rect note_rc{}, short_rc{};
    algui_list_view_cell_rect(lv, 0, 7, &note_rc);
    alg_window_inject_mouse(win, 0, note_rc.x + 24, note_rc.y + 12);
    const bool tip_on = algui_cell_tip_is_visible(tip) == 1;
    algui_list_view_cell_rect(lv, 0, 0, &short_rc);
    alg_window_inject_mouse(win, 0, short_rc.x + 24, short_rc.y + 12);
    check("冻结列几何/命中与截断单元格 cell_tip 浮层",
          sx > 100.0f && std::fabs(f1_1.x - f1_0.x) < 0.5f &&
          std::fabs((s4_0.x - s4_1.x) - sx) < 0.5f && hit_f &&
          std::fabs(s2_r.x - (f1_1.x + f1_1.w)) < 1.5f &&
          tip_on && algui_cell_tip_is_visible(tip) == 0);

    // 自动填充序列与跨重排撤销/重做
    algui_list_view_set_frozen_columns(lv, 0);
    algui_list_view_set_scroll_x(lv, 0.0f);
    algui_list_view_set_sort(lv, -1, 1);
    algui_list_view_set_fill_handle(lv, 1);
    algui_list_view_clear_undo(lv);
    algui_list_view_select_cell(lv, 0, 5); algui_list_view_paste_tsv(lv, "10\n20\n");
    algui_list_view_select_cell(lv, 0, 1); algui_list_view_paste_tsv(lv, "VIP-001\nVIP-002\n");
    algui_list_view_select_cell_range(lv, 0, 5, 1, 5, 0);
    const int32_t af_n = algui_list_view_auto_fill(lv, 0, 5, 4, 5);
    algui_list_view_select_cell_range(lv, 0, 1, 1, 1, 0);
    const int32_t af_p = algui_list_view_auto_fill(lv, 0, 1, 3, 1);
    alg_widget_set_focus(lv);
    algui_list_view_set_sort(lv, 4, 0);
    alg_window_inject_key_code(win, ALG_KEY_NONE, 'Z', 0, 1, 0);
    const bool u1 = vm.rows[2].customer != "VIP-003";
    alg_window_inject_key_code(win, ALG_KEY_NONE, 'Z', 0, 1, 0);
    const bool u2 = vm.rows[2].qty != 30;
    alg_window_inject_key_code(win, ALG_KEY_NONE, 'Y', 0, 1, 0);
    alg_window_inject_key_code(win, ALG_KEY_NONE, 'Z', 1, 1, 0);
    check("自动填充等差/补零序列与跨重排 Ctrl+Z/Y 撤销重做",
          af_n == 3 && af_p == 2 && u1 && u2 &&
          vm.rows[4].qty == 50 && vm.rows[3].customer == "VIP-004");

    alg_window_destroy(win);
}

} // namespace

int main() {
    alg_engine_desc ed{};
    ed.struct_size = sizeof(ed);
    ed.default_font_utf8 = "Microsoft YaHei UI";
    ed.default_font_size = 13.0f;
    alg_engine engine = alg_engine_create(&ed);
    if (!engine) return 1;
    algui_extras_register(engine);
    run_unit_tests(engine);
    alg_engine_destroy(engine);
    std::printf("LIST_VIEW_GRID_RESULT=%s (failures=%d)\n", g_failures == 0 ? "PASS" : "FAIL", g_failures);
    return g_failures == 0 ? 0 : 1;
}
