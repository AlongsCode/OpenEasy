#include <algui/algui.h>
#include <algui/algui_extras.h>

#include <cmath>
#include <cstdio>

namespace {

int g_failures = 0;

void check(const char* name, bool ok) {
    std::printf("%-52s %s\n", name, ok ? "PASS" : "FAIL");
    if (!ok) ++g_failures;
}

struct EventProbe {
    int group_changes = 0, last_gid = 0, last_exp = -1;
    int item_selects = 0, last_sg = 0, last_si = 0;
    int item_clicks = 0, last_cg = 0, last_ci = 0;
};

void click_local(alg_window win, alg_widget w, float lx, float ly) {
    const alg_rect b = alg_widget_get_bounds(w);
    alg_window_inject_mouse(win, 0, b.x + lx, b.y + ly);
    alg_window_inject_mouse(win, 1, b.x + lx, b.y + ly);
    alg_window_inject_mouse(win, 2, b.x + lx, b.y + ly);
}

void run_roll_menu_tests(alg_engine engine) {
    alg_window_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.width = 900;
    desc.height = 600;
    alg_window win = alg_window_create(engine, &desc);
    if (!win) { check("创建测试窗口", false); return; }
    alg_widget root = alg_window_root(win);

    const alg_rect m1_rc{20, 20, 260, 260};
    alg_widget menu = algui_roll_menu_create(root, &m1_rc);
    alg_widget_set_style_number(menu, ALGUI_STYLE_ROLL_HEADER_H, 36.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(menu, ALGUI_STYLE_ROLL_ITEM_H, 32.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(menu, ALGUI_STYLE_ROLL_ANIM_MS, 200.0f, ALG_STYLE_ANY_STATE);

    EventProbe p{};
    algui_roll_menu_on_group_change(menu, [](alg_widget, int32_t g, int32_t e, void* u) {
        auto* q = static_cast<EventProbe*>(u); ++q->group_changes; q->last_gid = g; q->last_exp = e;
    }, &p);
    algui_roll_menu_on_item_select(menu, [](alg_widget, int32_t g, int32_t i, void* u) {
        auto* q = static_cast<EventProbe*>(u); ++q->item_selects; q->last_sg = g; q->last_si = i;
    }, &p);
    algui_roll_menu_on_item_click(menu, [](alg_widget, int32_t g, int32_t i, void* u) {
        auto* q = static_cast<EventProbe*>(u); ++q->item_clicks; q->last_cg = g; q->last_ci = i;
    }, &p);

    const int32_t g1 = algui_roll_menu_add_group(menu, "工作台", 1);
    const int32_t g2 = algui_roll_menu_add_group(menu, "业务管理", 1);
    const int32_t g3 = algui_roll_menu_add_group(menu, "系统设置", 0);
    (void)algui_roll_menu_add_item(menu, g1, "首页");
    const int32_t i12 = algui_roll_menu_add_item(menu, g1, "待办");
    (void)algui_roll_menu_add_item(menu, g1, "通知");
    int32_t g2_items[10]{};
    for (int k = 0; k < 10; ++k) g2_items[k] = algui_roll_menu_add_item(menu, g2, "模块");
    (void)algui_roll_menu_add_item(menu, g3, "权限");

    // 稳定 ID 与程序选中仅触发 select 不触发 click
    algui_roll_menu_select_item(menu, g2, g2_items[3]);
    algui_roll_menu_select_item(menu, g2, g2_items[3]);
    const int32_t g0 = algui_roll_menu_insert_group(menu, 0, "置顶", 0);
    const int32_t ib = algui_roll_menu_insert_item(menu, g2, 0, "前置");
    const bool id_after_ins = algui_roll_menu_selected_group(menu) == g2 &&
                              algui_roll_menu_selected_item(menu) == g2_items[3] &&
                              algui_roll_menu_item_index_of(menu, g2, g2_items[3]) == 4;
    algui_roll_menu_remove_group(menu, g0);
    algui_roll_menu_remove_item(menu, g2, ib);
    check("稳定 ID 抗插删且程序选中仅触发 select 一次",
          id_after_ins && p.item_selects == 1 && p.item_clicks == 0 &&
          algui_roll_menu_selected_item(menu) == g2_items[3] &&
          algui_roll_menu_item_index_of(menu, g2, g2_items[3]) == 3);

    // 首次点击触发 select+click 且不收起分组；重复点击仅触发 click
    alg_rect i12_rc{};
    algui_roll_menu_item_rect(menu, i12, &i12_rc);
    const int grp0 = p.group_changes;
    click_local(win, menu, i12_rc.x + 40.0f, i12_rc.y + i12_rc.h * 0.5f);
    click_local(win, menu, i12_rc.x + 40.0f, i12_rc.y + i12_rc.h * 0.5f);
    check("点击项分离 select/click 且不收起所属分组",
          p.item_selects == 2 && p.item_clicks == 2 && p.group_changes == grp0 &&
          algui_roll_menu_is_group_expanded(menu, g1) == 1);

    // 展开/收起动画中滚动范围实时跟随，收起后自动归零
    const float full_max = algui_roll_menu_max_scroll(menu);
    algui_roll_menu_set_scroll(menu, full_max);
    algui_roll_menu_set_group_expanded(menu, g2, 0);
    alg_window_inject_tick(win, 100.0f);
    const float mid_h = algui_roll_menu_content_height(menu);
    const bool mid_ok = mid_h > 205.0f && mid_h < 523.0f &&
                        algui_roll_menu_scroll(menu) <= algui_roll_menu_max_scroll(menu) + 0.01f;
    alg_window_inject_tick(win, 150.0f);
    const bool end_ok = std::fabs(algui_roll_menu_content_height(menu) - 204.0f) < 0.5f &&
                        algui_roll_menu_max_scroll(menu) == 0.0f && algui_roll_menu_scroll(menu) == 0.0f;
    algui_roll_menu_set_group_expanded(menu, g2, 1);
    alg_window_inject_tick(win, 250.0f);
    check("收起/展开动画动态更新滚动范围并自动校正滚动",
          mid_ok && end_ok && std::fabs(algui_roll_menu_content_height(menu) - 524.0f) < 0.5f);

    // 键盘导航滚入视口 + 回车激活 + 删除选中项/分组清空选中
    alg_widget_set_focus(menu);
    algui_roll_menu_set_scroll(menu, 0.0f);
    alg_window_inject_key(win, ALG_KEY_HOME, 0);
    for (int step = 0; step < 14; ++step) alg_window_inject_key(win, ALG_KEY_DOWN, 0);
    alg_rect last_rc{};
    algui_roll_menu_item_rect(menu, g2_items[9], &last_rc);
    const int sb = p.item_selects, cb = p.item_clicks;
    alg_window_inject_key(win, ALG_KEY_ENTER, 0);
    alg_window_inject_key(win, ALG_KEY_ENTER, 0);
    const bool kbd_ok = algui_roll_menu_scroll(menu) > 100.0f &&
                        last_rc.y >= -0.5f && last_rc.y + last_rc.h <= m1_rc.h + 0.5f &&
                        p.item_selects == sb + 1 && p.item_clicks == cb + 2;
    algui_roll_menu_remove_item(menu, g2, g2_items[9]);
    const bool clr_item = algui_roll_menu_selected_item(menu) == 0;
    algui_roll_menu_select_item(menu, g2, g2_items[0]);
    algui_roll_menu_remove_group(menu, g2);
    check("键盘导航滚入视口、回车触发与删除清空选中",
          kbd_ok && clr_item && algui_roll_menu_selected_item(menu) == 0);

    // 单开 + Outlook 填满剩余空间模式
    const alg_rect ol_rc{320, 20, 260, 420};
    alg_widget ol = algui_roll_menu_create(root, &ol_rc);
    alg_widget_set_style_number(ol, ALGUI_STYLE_ROLL_HEADER_H, 36.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ol, ALGUI_STYLE_ROLL_ITEM_H, 32.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ol, ALGUI_STYLE_ROLL_ANIM_MS, 200.0f, ALG_STYLE_ANY_STATE);
    algui_roll_menu_set_single_expand(ol, 1);
    algui_roll_menu_set_layout_mode(ol, ALGUI_ROLL_LAYOUT_OUTLOOK);
    int32_t og[5]{};
    for (int i = 0; i < 5; ++i) {
        og[i] = algui_roll_menu_add_group(ol, "分组", i == 0 ? 1 : 0);
        for (int j = 0; j < 12; ++j) algui_roll_menu_add_item(ol, og[i], "子项");
    }
    alg_rect og0_body{}, og4_hdr{}, og2_hdr{}, og4_mid{}, og2_body{};
    algui_roll_menu_group_body_rect(ol, og[0], &og0_body);
    algui_roll_menu_group_header_rect(ol, og[4], &og4_hdr);
    const alg_rect ol_b = alg_widget_get_bounds(ol);
    alg_window_inject_wheel(win, ol_b.x + 80.0f, ol_b.y + 100.0f, -2.0f);
    const bool wheel_ok = algui_roll_menu_scroll(ol) > 10.0f;
    algui_roll_menu_group_header_rect(ol, og[2], &og2_hdr);
    click_local(win, ol, og2_hdr.x + 40.0f, og2_hdr.y + og2_hdr.h * 0.5f);
    alg_window_inject_tick(win, 100.0f);
    algui_roll_menu_group_header_rect(ol, og[4], &og4_mid);
    alg_window_inject_tick(win, 150.0f);
    algui_roll_menu_group_body_rect(ol, og[2], &og2_body);
    check("Outlook 单开填满剩余空间、内滚与尾组头贴底",
          std::fabs(og0_body.h - 240.0f) < 0.5f && std::fabs((og4_hdr.y + og4_hdr.h) - 420.0f) < 0.5f &&
          wheel_ok && algui_roll_menu_is_group_expanded(ol, og[0]) == 0 &&
          algui_roll_menu_is_group_expanded(ol, og[2]) == 1 &&
          std::fabs((og4_mid.y + og4_mid.h) - 420.0f) < 1.0f &&
          std::fabs(og2_body.h - 240.0f) < 0.5f);

    alg_window_destroy(win);
}

} // namespace

int main() {
    alg_engine_desc ed{};
    ed.struct_size = sizeof(ed);
    alg_engine engine = alg_engine_create(&ed);
    if (!engine) return 1;
    check("注册 AlGUI 扩展控件集", algui_extras_register(engine) == ALGUI_EXTRAS_CLASS_COUNT);
    run_roll_menu_tests(engine);
    alg_engine_destroy(engine);
    std::printf("ROLL_MENU_RESULT=%s (failures=%d)\n", g_failures == 0 ? "PASS" : "FAIL", g_failures);
    return g_failures == 0 ? 0 : 1;
}
