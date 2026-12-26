#include <algui/algui.h>
#include <algui/algui_dock.h>
#include <algui/algui_extras.h>

alg_point algui_dock_client_to_screen(alg_window, alg_point);
alg_point algui_dock_screen_to_client(alg_window, alg_point);

#include <cstdio>
#include <cstring>
#include <string>

namespace {

unsigned checks = 0, failures = 0;

bool check(bool ok, const char* label) {
    std::printf("[dock] %s %s\n", ok ? "PASS" : "FAIL", label);
    ++checks;
    if (!ok) ++failures;
    return ok;
}

bool same(alg_rect a, alg_rect b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

void mouse(alg_window window, int action, alg_rect rect) {
    alg_window_inject_mouse(window, action, rect.x + rect.w / 2, rect.y + rect.h / 2);
}

struct Workspace {
    alg_window window;
    alg_widget host;

    alg_rect pane(alg_widget body) const {
        alg_rect r{};
        check(algui_dock_pane_rect(host, body, &r) != 0, "locate pane");
        return r;
    }

    alg_rect tab(alg_widget body) const {
        alg_rect r{};
        check(algui_dock_tab_rect(host, body, &r) != 0, "locate tab");
        return r;
    }

    // Start from the real tab strip; hover a group to reveal its directions,
    // then hover the chosen guide. The test never directly changes the tree.
    bool preview(alg_widget source, alg_widget destination, int side, bool outer,
                 alg_rect& indicator, alg_rect& expected) const {
        mouse(window, 1, tab(source));
        mouse(window, 0, pane(destination));
        if (!check(algui_dock_indicator_rect(host, side, outer, &indicator) != 0, "show requested guide"))
            return false;
        mouse(window, 0, indicator);
        return check(algui_dock_preview_rect(host, &expected) != 0, "guide yields a preview");
    }
};

void test_toolbar_docking(alg_window window, const alg_rect& bounds) {
    Workspace work{window, algui_dock_create(alg_window_root(window), &bounds)};
    auto content = algui_dock_add(work.host, "Document", 0, ALGUI_DOCK_CENTER);
    auto tools = algui_dock_add(work.host, "Standard toolbar", 0, ALGUI_DOCK_TOP);
    auto bar = alg_widget_create_ex(tools, ALGUI_CLASS_TOOLBAR, &bounds);
    algui_toolbar_add_item(bar, 0, "Open", 1);
    alg_widget_set_style_number(tools, ALGUI_STYLE_DOCK_TOOLBAR_HEIGHT, 29, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(tools, ALGUI_STYLE_DOCK_TOOLBAR_WIDTH, 574, ALG_STYLE_ANY_STATE);
    auto strip = work.pane(tools);
    auto grip = work.tab(tools);
    auto body = alg_widget_get_bounds(bar);
    check(content && strip.h == 29 && grip.w == 19 && body.x == grip.x + grip.w &&
          body.h == 29, "compact strip reserves a single row and a draggable leading grip");
#ifdef ALGUI_TEST_FLOATING_DOCK
    mouse(window, 1, grip);
    alg_window_inject_mouse(window, 0, bounds.x + bounds.w + 35, 140);
    alg_window_inject_mouse(window, 2, bounds.x + bounds.w + 35, 140);
    auto satellite = alg_widget_window(bar);
    if (!check(satellite && satellite != window, "grip detaches live toolbar before release")) return;
    const auto client = alg_window_client_size(satellite);
    check(client.w == 576 && client.h == 51, "floating toolbar has a content-sized frame");
    alg_window_inject_double_click(satellite, 22, 10);
    check(alg_widget_window(bar) == window && same(strip, work.pane(tools)),
          "double-click restores toolbar to its original row");
    mouse(window, 1, work.tab(tools));
    mouse(window, 0, work.pane(content));
    alg_rect guide{}, expected{};
    check(!algui_dock_indicator_rect(work.host, ALGUI_DOCK_CENTER, 0, &guide) &&
          !algui_dock_indicator_rect(work.host, ALGUI_DOCK_BOTTOM, 1, &guide) &&
          !algui_dock_preview_rect(work.host, &expected), "toolbar rejects document groups and bottom docking");
    alg_window_inject_mouse(window, 0, bounds.x + bounds.w/2, bounds.y + 14);
    if (!check(algui_dock_preview_rect(work.host, &expected), "toolbar previews only at the top strip")) return;
    alg_window_inject_mouse(window, 2, bounds.x + bounds.w/2, bounds.y + 14);
    check(alg_widget_window(bar) == window && expected.h == 29 &&
          expected.x == work.tab(tools).x && expected.w == 574,
          "top toolbar preview matches its compact landing rectangle");
    auto second = algui_dock_add(work.host, "Second toolbar", 0, ALGUI_DOCK_TOP);
    auto second_bar = alg_widget_create_ex(second, ALGUI_CLASS_TOOLBAR, &bounds);
    for (int i = 0; i < 16; ++i) {
        algui_toolbar_add_item(bar, 0, "Standard command", i + 10);
        algui_toolbar_add_item(second_bar, 0, "Layout command", i + 100);
    }
    alg_widget_set_style_number(second, ALGUI_STYLE_DOCK_TOOLBAR_HEIGHT, 29, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(second, ALGUI_STYLE_DOCK_TOOLBAR_WIDTH, 450, ALG_STYLE_ANY_STATE);
    check(algui_dock_select(work.host, second), "arrange second toolbar");
    mouse(window, 1, work.tab(second));
    alg_window_inject_mouse(window, 0, bounds.x + bounds.w + 35, 150);
    const auto row = work.pane(tools);
    alg_window_inject_mouse(window, 0, row.x + row.w - 30, row.y + 14);
    check(!algui_dock_indicator_rect(work.host, ALGUI_DOCK_TOP, 1, &guide) &&
          algui_dock_preview_rect(work.host, &expected),
          "toolbars show a landing rectangle without dock arrows");
    alg_window_inject_mouse(window, 2, row.x + row.w - 30, row.y + 14);
    auto second_grip = work.tab(second);
    check(second_grip.y == work.tab(tools).y && second_grip.x > work.tab(tools).x &&
          expected.x == second_grip.x && expected.y == second_grip.y && expected.w < 450 &&
          expected.w == second_grip.w + alg_widget_get_bounds(second_bar).w,
          "second toolbar lands alongside the first at the previewed position");
    check(algui_toolbar_hidden_count(bar) > 0 && algui_toolbar_hidden_count(second_bar) > 0,
          "both toolbars retain independent overflow on a crowded row");
    mouse(window, 1, second_grip);
    alg_window_inject_mouse(window, 0, row.x + row.w + 35, 150);
    alg_window_inject_mouse(window, 0, row.x + 50, bounds.y + 1);
    alg_window_inject_mouse(window, 2, row.x + 50, bounds.y + 1);
    check(alg_widget_window(second) == window && work.tab(second).y < work.tab(tools).y,
          "dropping at the row boundary creates a separate toolbar row");
#endif
    alg_widget_destroy(work.host);
}

void test_saved_placement(alg_window window, const alg_rect& bounds) {
    Workspace work{window, algui_dock_create(alg_window_root(window), &bounds)};
    auto center = algui_dock_add(work.host, "Center", 0, ALGUI_DOCK_CENTER);
    auto outer = algui_dock_add(work.host, "Outer", center, ALGUI_DOCK_LEFT);
    auto inner = algui_dock_add(work.host, "Inner", center, ALGUI_DOCK_RIGHT);
    auto lower = algui_dock_add(work.host, "Lower", center, ALGUI_DOCK_BOTTOM);
    if (!check(center && outer && inner && lower, "create nested split around a compound sibling")) return;
    const auto center_before = work.pane(center), lower_before = work.pane(lower);
    const auto inner_before = work.pane(inner);
    check(algui_dock_set_pane_visible(work.host, inner, 0) &&
          algui_dock_set_pane_visible(work.host, inner, 1) &&
          same(work.pane(center), center_before) && same(work.pane(lower), lower_before) &&
          same(work.pane(inner), inner_before), "restore pane beside entire nested sibling subtree");

    auto middle = algui_dock_add(work.host, "Middle", center, ALGUI_DOCK_CENTER);
    auto last = algui_dock_add(work.host, "Last", center, ALGUI_DOCK_CENTER);
    auto middle_edit = alg_widget_create_ex(middle, ALGUI_CLASS_EDIT_BOX, &center_before);
    auto last_edit = alg_widget_create_ex(last, ALGUI_CLASS_EDIT_BOX, &center_before);
    if (!check(middle_edit && last_edit && algui_dock_select(work.host, middle), "activate middle editor")) return;
    alg_widget_set_focus(middle_edit);
    check(algui_dock_set_pane_visible(work.host, middle, 0) &&
          algui_dock_selected(work.host, center) == last && alg_window_focused_widget(window) == last_edit,
          "closing middle tab keeps selection and keyboard focus on following sibling");
    alg_widget_destroy(middle_edit);
    auto replacement = alg_widget_create_ex(middle, ALGUI_CLASS_EDIT_BOX, &center_before);
    check(replacement && algui_dock_set_pane_visible(work.host, middle, 1) &&
          alg_window_focused_widget(window) == replacement,
          "reopen falls back to a live editor when its saved focus was destroyed");
    alg_widget_destroy(work.host);
}

void run(alg_engine engine) {
    if (!check(algui_extras_register(engine) > 0, "register extras")) return;
    alg_window_desc desc{sizeof(desc), "AlGUI dock regression", 860, 560, ALG_WINDOW_FRAMELESS};
    auto window = alg_window_create(engine, &desc);
    if (!check(window != 0, "create window")) return;
    const alg_rect bounds{5, 5, 850, 500};
    Workspace work{window, algui_dock_create(alg_window_root(window), &bounds)};
    if (!check(work.host != 0, "create offset dock host")) return;

    auto main = algui_dock_add(work.host, "Main", 0, ALGUI_DOCK_CENTER);
    auto left = algui_dock_add(work.host, "Left", main, ALGUI_DOCK_LEFT);
    auto bottom = algui_dock_add(work.host, "Bottom", 0, ALGUI_DOCK_BOTTOM);
    if (!check(main && left && bottom, "create three stable content slots")) return;
    const auto left_rect = alg_widget_get_bounds(left), bottom_rect = alg_widget_get_bounds(bottom);
    auto left_edit = alg_widget_create_ex(left, ALGUI_CLASS_EDIT_BOX, &left_rect);
    auto group = alg_container_create(bottom, &bottom_rect);
    const alg_rect top_row{bottom_rect.x + 5, bottom_rect.y + 5, 120, 25};
    const alg_rect next_row{top_row.x, top_row.y + 30, top_row.w, top_row.h};
    auto first = alg_widget_create_ex(group, ALGUI_CLASS_EDIT_BOX, &top_row);
    auto second = alg_widget_create_ex(group, ALGUI_CLASS_EDIT_BOX, &next_row);
    if (!check(group && first && second && left_edit, "populate panes with real editors")) return;

    alg_widget_set_focus(second);
    alg_rect indicator{}, expected{};
    if (!work.preview(bottom, left, ALGUI_DOCK_CENTER, false, indicator, expected)) return;
    mouse(window, 2, indicator);
    check(same(expected, work.pane(left)) && same(expected, work.pane(bottom)),
          "merged tabs occupy exactly the preview rectangle after source removal");
    check(algui_dock_selected(work.host, left) == bottom &&
          alg_window_focused_widget(window) == second, "merge restores the specific nested editor");
    alg_window_inject_text(window, "merged");
    check(std::strcmp(alg_widget_get_text(second), "merged") == 0 &&
          std::strcmp(alg_widget_get_text(first), "") == 0, "typing reaches the restored nested editor");
    const auto new_group = alg_widget_get_bounds(group), new_second = alg_widget_get_bounds(second);
    check(new_second.x - new_group.x == next_row.x - bottom_rect.x &&
          new_second.y - new_group.y == next_row.y - bottom_rect.y,
          "fixed-coordinate children follow their content slot");

    mouse(window, 1, work.tab(left));
    mouse(window, 2, work.tab(left));
    alg_window_inject_text(window, "left");
    check(alg_window_focused_widget(window) == left_edit &&
          std::strcmp(alg_widget_get_text(left_edit), "left") == 0 &&
          std::strcmp(alg_widget_get_text(second), "merged") == 0, "tab switch routes input to visible editor");

    if (!work.preview(bottom, main, ALGUI_DOCK_RIGHT, true, indicator, expected)) return;
    mouse(window, 2, indicator);
    check(same(expected, work.pane(bottom)) && expected.x + expected.w == bounds.x + bounds.w &&
          expected.y == bounds.y && expected.h == bounds.h, "outer guide docks against whole host");
    if (!work.preview(left, bottom, ALGUI_DOCK_BOTTOM, false, indicator, expected)) return;
    mouse(window, 2, indicator);
    const auto right_group = work.pane(bottom);
    check(same(expected, work.pane(left)) && expected.x == right_group.x &&
          expected.w == right_group.w && expected.w < bounds.w && expected.y > right_group.y,
          "inner guide splits only its target and matches the preview");

    const auto before = work.pane(main);
    alg_widget_set_focus(left_edit);
    if (!work.preview(main, left, ALGUI_DOCK_CENTER, false, indicator, expected)) return;
    alg_window_inject_key(window, ALG_KEY_ESCAPE, 0);
    check(!algui_dock_preview_rect(work.host, &expected), "Escape dismisses the preview");
    mouse(window, 2, indicator);
    check(same(before, work.pane(main)) && algui_dock_selected(work.host, left) == left &&
          alg_window_focused_widget(window) == left_edit, "release after Escape preserves layout and focus");

    alg_rect divider{};
    if (!check(algui_dock_splitter_rect(work.host, left, &divider) != 0, "locate nested divider")) return;
    const auto left_before = work.pane(left);
    mouse(window, 1, divider);
    divider.y -= 24;
    mouse(window, 0, divider);
    mouse(window, 2, divider);
    const auto left_after = work.pane(left);
    check(left_after.h == left_before.h + 24 && left_after.y == left_before.y - 24 &&
          same(before, work.pane(main)), "divider changes only the two neighboring panes");

#ifdef ALGUI_TEST_FLOATING_DOCK
    for (bool outer : {false, true}) {
        alg_widget_set_focus(second);
        const alg_rect tab = work.tab(bottom);
        mouse(window, 1, tab);
        const float outside = alg_window_client_size(window).w + 36;
        alg_window_inject_mouse(window, 0, outside, 100);
        auto floated = alg_widget_window(bottom);
        if (!check(floated && floated != window && alg_widget_window(second) == floated,
                   "pointer move creates a native float before the button is released")) return;
        const auto float_origin = algui_dock_client_to_screen(floated, {});
        alg_window_inject_mouse(window, 0, outside + 24, 114);
        const auto moved_origin = algui_dock_client_to_screen(floated, {});
        check(moved_origin.x == float_origin.x + 24 && moved_origin.y == float_origin.y + 14,
              "the visible float follows the same captured pointer");
        if (!outer) {
            mouse(window, 0, work.pane(main));
            if (!check(algui_dock_indicator_rect(work.host, ALGUI_DOCK_CENTER, 0, &indicator),
                       "the held button can take the new float back to the center guide")) return;
            mouse(window, 0, indicator);
            if (!check(algui_dock_preview_rect(work.host, &expected), "preview on the original drag")) return;
            mouse(window, 2, indicator);
            check(same(work.pane(bottom), expected) && alg_window_focused_widget(window) == second,
                  "first release redocks at the preview and restores focus");
            continue;
        }
        alg_window_inject_mouse(window, 2, outside + 24, 114);
        check(alg_window_focused_widget(floated) == second, "floating restores the exact nested editor");
        const std::string original = alg_widget_get_text(second);
        alg_window_inject_text(floated, " floated");
        const std::string edited = alg_widget_get_text(second);
        check(edited.size() == original.size() + 8, "typing edits the same document in the floating window");
        auto satellite = alg_widget_parent(bottom);
        alg_rect float_tab{};
        if (!check(algui_dock_tab_rect(satellite, bottom, &float_tab), "find floating tab")) return;
        const auto target = [&](alg_rect r) {
            return algui_dock_screen_to_client(floated,
                algui_dock_client_to_screen(window, {r.x + r.w / 2, r.y + r.h / 2}));
        };
        mouse(floated, 1, float_tab);
        const auto inside = target(work.pane(main));
        alg_window_inject_mouse(floated, 0, inside.x, inside.y);
        const int side = outer ? ALGUI_DOCK_BOTTOM : ALGUI_DOCK_CENTER;
        if (!check(algui_dock_indicator_rect(work.host, side, outer, &indicator),
                   "floating drag exposes a main window guide")) return;
        const auto drop = target(indicator);
        alg_window_inject_mouse(floated, 0, drop.x, drop.y);
        if (!check(algui_dock_preview_rect(work.host, &expected), "floating drag previews the resulting layout")) return;
        alg_window_inject_mouse(floated, 2, drop.x, drop.y);
        check(alg_widget_window(second) == window && same(expected, work.pane(bottom)),
              "redocking agrees with the preview and keeps the original widget");
        check(alg_window_focused_widget(window) == second && edited == alg_widget_get_text(second),
              "redocking restores the nested focus and preserves the edited text");
    }
    const auto previous_rect = work.pane(bottom);
    mouse(window, 1, work.tab(bottom));
    const float outside = alg_window_client_size(window).w + 36;
    alg_window_inject_mouse(window, 0, outside, 100);
    alg_window_inject_mouse(window, 2, outside, 100);
    auto floating = alg_widget_window(bottom);
    if (!check(floating && floating != window, "float again to test caption double-click")) return;
    alg_rect caption{};
    if (!check(algui_dock_tab_rect(alg_widget_parent(bottom), bottom, &caption), "find the caption")) return;
    alg_window_inject_double_click(floating, caption.x + 20, caption.y + 10);
    check(alg_widget_window(second) == window, "caption double-click returns the original pane");
    check(same(work.pane(bottom), previous_rect), "caption double-click restores the previous slot");
    check(alg_window_focused_widget(window) == second, "caption double-click restores editor focus");

    const std::string saved_text = alg_widget_get_text(second);
    mouse(window, 1, work.tab(bottom));
    alg_window_inject_mouse(window, 0, outside, 100);
    alg_window_inject_mouse(window, 2, outside, 100);
    floating = alg_widget_window(bottom);
    if (!check(floating && floating != window, "float a populated pane to test close")) return;
    check(algui_dock_set_pane_visible(work.host, bottom, 0),
          "hide floating pane through the home host");
    check(!algui_dock_pane_rect(work.host, bottom, &caption),
          "closing a floating pane removes its tab from the visible layout");
    check(algui_dock_set_pane_visible(work.host, bottom, 1) &&
          alg_widget_window(second) == window && saved_text == alg_widget_get_text(second),
          "View reopens the original content and preserves edited text");
    check(alg_window_focused_widget(window) == second &&
          same(previous_rect, work.pane(bottom)), "reopened float restores the slot and editor focus");

    auto right = algui_dock_add(work.host, "Right", main, ALGUI_DOCK_RIGHT);
    if (!check(right != 0, "create the fourth dock pane")) return;
    for (auto pane : {left, main, right, bottom}) {
        const auto original = work.pane(pane);
        const float x = original.x > bounds.x + 10 ? bounds.x + 8 : bounds.x + bounds.w - 8;
        const float y = bounds.y + 60;
        mouse(window, 1, work.tab(pane));
        alg_window_inject_mouse(window, 0, x, y);
        auto floating = alg_widget_window(pane);
        if (!check(floating && floating != window, "each pane can float over the main client area")) return;
        const auto before = algui_dock_client_to_screen(floating, {});
        const float dx = x < bounds.x + bounds.w / 2 ? 12.f : -12.f;
        alg_window_inject_mouse(window, 0, x + dx, y + 12);
        const auto after = algui_dock_client_to_screen(floating, {});
        check(after.x == before.x + dx && after.y == before.y + 12,
              "floating window keeps following the pointer inside the main window");
        alg_window_inject_mouse(window, 2, x + dx, y + 12);
        if (!check(alg_widget_window(pane) == floating, "release without a guide keeps the overlapping float")) return;
        alg_rect tab{};
        if (!check(algui_dock_tab_rect(alg_widget_parent(pane), pane, &tab), "locate floating caption")) return;
        alg_window_inject_double_click(floating, tab.x + 20, tab.y + 10);
        check(alg_widget_window(pane) == window, "double-click docks the pane again");
    }
#endif
    auto other = algui_dock_add(work.host, "Other", main, ALGUI_DOCK_CENTER);
    if (!check(other && algui_dock_select(work.host, other), "activate second tab in a group")) return;
    const auto shared = work.pane(main);
    check(algui_dock_set_pane_visible(work.host, other, 0) &&
          algui_dock_selected(work.host, main) == main && same(shared, work.pane(main)),
          "closing active tab selects its neighbor and preserves group geometry");
    check(algui_dock_set_pane_visible(work.host, other, 1) &&
          algui_dock_selected(work.host, main) == other && same(shared, work.pane(other)),
          "reopening a tab restores its original group");

    alg_rect hidden{};
    auto solo_host = algui_dock_create(alg_window_root(window), &bounds);
    auto solo = algui_dock_add(solo_host, "Only", 0, ALGUI_DOCK_CENTER);
    check(solo && algui_dock_set_pane_visible(solo_host, solo, 0) &&
          !algui_dock_pane_rect(solo_host, solo, &hidden) &&
          algui_dock_set_pane_visible(solo_host, solo, 1) &&
          algui_dock_pane_rect(solo_host, solo, &hidden),
          "last panel can be hidden and reopened in an empty workspace");
    test_saved_placement(window, bounds);
    test_toolbar_docking(window, bounds);
    Workspace sidebar{window, solo_host};
    auto property = algui_dock_add(solo_host, "Property", solo, ALGUI_DOCK_RIGHT);
    const auto property_body = alg_widget_get_bounds(property);
    auto value = alg_widget_create_ex(property, ALGUI_CLASS_EDIT_BOX, &property_body);
    if (!check(value != 0, "create editable property pane")) return;
    auto click = [&](float x, float y) {
        alg_window_inject_mouse(window, 1, x, y);
        alg_window_inject_mouse(window, 2, x, y);
    };
    auto tick = [&] {
        for (int i = 0; i < 20; ++i) alg_window_inject_tick(window, 50);
    };
    const auto pinned = sidebar.pane(property);
    alg_window_inject_mouse(window, 1, pinned.x + pinned.w - 11, pinned.y + 13);
    alg_window_inject_mouse(window, 0, pinned.x + 15, pinned.y + 13);
    alg_window_inject_mouse(window, 2, pinned.x + 15, pinned.y + 13);
    check(algui_dock_pane_rect(solo_host, property, &hidden), "dragging off caption close cancels it");
    click(pinned.x + pinned.w - 33, pinned.y + 13);
    check(!algui_dock_pane_rect(solo_host, property, &hidden), "pin collapses property pane to edge");
    const float badge_x = bounds.x + bounds.w - 13, badge_y = bounds.y + 18;
    alg_window_inject_mouse(window, 0, badge_x, badge_y);
    alg_window_inject_mouse(window, 0, bounds.x + 40, bounds.y + 80);
    tick();
    check(!algui_dock_pane_rect(solo_host, property, &hidden), "passing over badge does not open it");
    alg_window_inject_mouse(window, 0, badge_x, badge_y);
    tick();
    alg_rect flyout{};
    if (!check(algui_dock_pane_rect(solo_host, property, &flyout), "hover opens the property flyout")) return;
    check(alg_window_focused_widget(window) != value, "hover leaves keyboard focus with the workspace");
    alg_window_inject_mouse(window, 0, bounds.x + 40, bounds.y + 80);
    tick();
    check(!algui_dock_pane_rect(solo_host, property, &hidden), "leaving an unfocused flyout collapses it");
    alg_window_inject_mouse(window, 0, badge_x, badge_y);
    tick();
    if (!check(algui_dock_pane_rect(solo_host, property, &flyout), "same badge opens the flyout again")) return;
    click(flyout.x + 20, flyout.y + 42);
    alg_window_inject_text(window, "editing");
    alg_window_inject_mouse(window, 0, bounds.x + 40, bounds.y + 80);
    tick();
    check(algui_dock_pane_rect(solo_host, property, &flyout) &&
          alg_window_focused_widget(window) == value && std::strcmp(alg_widget_get_text(value), "editing") == 0,
          "property editor keeps focus and flyout stays open after pointer leaves");
    click(flyout.x + flyout.w - 33, flyout.y + 13);
    check(same(pinned, sidebar.pane(property)), "pinning flyout restores original dock geometry");
    click(pinned.x + pinned.w - 11, pinned.y + 13);
    check(!algui_dock_pane_rect(solo_host, property, &hidden) &&
          algui_dock_set_pane_visible(solo_host, property, 1) &&
          std::strcmp(alg_widget_get_text(value), "editing") == 0,
          "caption close and View reopen retain the same edited value");
    auto project = algui_dock_add(solo_host, "Project", solo, ALGUI_DOCK_LEFT);
    auto left_tab = sidebar.pane(project);
    click(left_tab.x + left_tab.w - 33, left_tab.y + 13);
    auto right_tab = sidebar.pane(property);
    click(right_tab.x + right_tab.w - 33, right_tab.y + 13);
    click(badge_x, badge_y);
    alg_window_inject_mouse(window, 0, bounds.x + 13, badge_y);
    tick();
    check(alg_window_focused_widget(window) == value &&
          algui_dock_pane_rect(solo_host, property, &flyout) &&
          !algui_dock_pane_rect(solo_host, project, &hidden),
          "hovering another edge keeps the active editor open");
    click(bounds.x + 13, badge_y);
    check(algui_dock_pane_rect(solo_host, project, &flyout) &&
          !algui_dock_pane_rect(solo_host, property, &hidden),
          "explicit click switches to the other edge pane");

    // Multi-tab group VS-style auto-hide & reverse-order restore never merges into a toolbar leaf.
    {
        auto grp_host = algui_dock_create(alg_window_root(window), &bounds);
        auto main_doc = algui_dock_add(grp_host, "Main", 0, ALGUI_DOCK_CENTER);
        auto tb = algui_dock_add(grp_host, "Toolbar", main_doc, ALGUI_DOCK_TOP);
        alg_widget_set_style_number(tb, ALGUI_STYLE_DOCK_TOOLBAR_HEIGHT, 26.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(tb, ALGUI_STYLE_DOCK_TOOLBAR_WIDTH, 240.0f, ALG_STYLE_ANY_STATE);
        auto right_a = algui_dock_add(grp_host, "Toolbox", main_doc, ALGUI_DOCK_RIGHT);
        auto right_b = algui_dock_add(grp_host, "Assistant", right_a, ALGUI_DOCK_CENTER);
        Workspace gw{window, grp_host};
        const auto ra0 = gw.pane(right_a);
        const auto tb0 = gw.pane(tb);
        // Pin collapses whole tab group together to right edge.
        click(ra0.x + ra0.w - 33, ra0.y + 13);
        check(!algui_dock_pane_rect(grp_host, right_a, &hidden) &&
              !algui_dock_pane_rect(grp_host, right_b, &hidden),
              "group pin collapses all tabs in the group together");
        // Clicking right edge opens flyout; pinning restores whole group back to right (not toolbar).
        click(bounds.x + bounds.w - 12, ra0.y + 16);
        alg_rect gfly{};
        const bool gfly_ok = algui_dock_pane_rect(grp_host, right_a, &gfly) ||
                             algui_dock_pane_rect(grp_host, right_b, &gfly);
        check(gfly_ok, "clicking auto-hide edge badge opens group tab flyout");
        if (gfly_ok) click(gfly.x + gfly.w - 33, gfly.y + 13);
        const auto ra1 = gw.pane(right_a);
        const auto rb1 = gw.pane(right_b);
        const auto tb1 = gw.pane(tb);
        check(same(ra0, ra1) && same(ra1, rb1) && tb1.h <= tb0.h + 2.0f,
              "pinning flyout restores whole tab group on right without polluting toolbar");
        // Reverse-order hide & show: hide A, hide B, reopen A first -> right side, reopen B -> re-tabs with A.
        check(algui_dock_set_pane_visible(grp_host, right_a, 0) &&
              algui_dock_set_pane_visible(grp_host, right_b, 0) &&
              algui_dock_set_pane_visible(grp_host, right_a, 1),
              "reverse-order hide/reopen first tab succeeds");
        const auto ra2 = gw.pane(right_a);
        const auto tb2 = gw.pane(tb);
        check(same(ra0, ra2) && tb2.h <= tb0.h + 2.0f,
              "reverse-order reopen restores first tab to right side instead of top toolbar");
        check(algui_dock_set_pane_visible(grp_host, right_b, 1) && same(ra2, gw.pane(right_b)),
              "reopening second tab re-merges into the same tab group");
    }
}
} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    alg_engine_desc desc{};
    desc.struct_size = sizeof(desc);
    auto engine = alg_engine_create(&desc);
    if (check(engine != 0, "create engine")) {
        run(engine);
        alg_engine_destroy(engine);
    }
    std::printf("[dock] %u/%u passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
