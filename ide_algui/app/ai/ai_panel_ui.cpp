#include "ai/ai_panel_ui_internal.hpp"
#include "dialog_host.h"

#include <algui/algui_dock.h>
#include <algui/algui_extras.hpp>

#include <algorithm>
#include <cmath>
#include <new>
#include <string>
#include <thread>
#include <utility>

namespace easycore_ide::ai {

namespace {

constexpr uint32_t kAiRootMagic = 0x45434152u; // 'ECAR'

struct AiRootWidgetState {
    uint32_t   magic = 0;
    IdeAiHost* host = nullptr;
};

void set_widget_bounds_if_changed(alg_widget w, const alg_rect& r) {
    if (!w) return;
    const alg_rect cur = alg_widget_get_bounds(w);
    if (std::fabs(cur.x - r.x) <= 0.25f && std::fabs(cur.y - r.y) <= 0.25f &&
        std::fabs(cur.w - r.w) <= 0.25f && std::fabs(cur.h - r.h) <= 0.25f) {
        return;
    }
    alg_widget_set_bounds(w, &r);
}

int32_t ALG_CALL ai_panel_root_proc(alg_widget self, int32_t event,
                                    const alg_widget_event_info* info, void*) {
    auto* wst = static_cast<AiRootWidgetState*>(alg_widget_user_data(self));
    if (!wst) return 0;
    if (event == ALG_WE_INIT) {
        new (wst) AiRootWidgetState{};
        wst->magic = kAiRootMagic;
        alg_widget_set_clip_children(self, 1);
        return 1;
    }
    if (event == ALG_WE_DESTROY) {
        wst->~AiRootWidgetState();
        return 1;
    }
    if (wst->magic != kAiRootMagic || !wst->host) return 0;
    IdeAiHost& host = *wst->host;
    AiSubsystem* st = host.ai_subsystem();
    if (!st) return 0;

    if (event == ALG_WE_RESIZE) {
        layout_panel_ui(host);
        return 1;
    }
    if (event == ALG_WE_PAINT && info && info->canvas) {
        const bool lt = host.is_light_theme();
        if (!st->has_styled || st->styled_light != lt) {
            refresh_panel_theme(host);
        }
        layout_panel_ui(host);

        auto* cv = info->canvas;
        const alg_rect b = alg_widget_get_bounds(self);
        const alg_color panel_bg  = lt ? alg_color{245, 245, 248, 255} : alg_color{34, 34, 36, 255};
        const alg_color header_bg = lt ? alg_color{239, 239, 244, 255} : alg_color{38, 38, 41, 255};
        const alg_color sep_col   = lt ? alg_color{210, 210, 220, 255} : alg_color{56, 56, 62, 255};

        const float comp_h = detail::compute_ai_composer_height(*st);
        const float comp_y = std::max(b.y + kAiHeaderH + 1.0f, b.y + b.h - comp_h);

        alg_canvas_fill_rect(cv, &b, panel_bg);
        const alg_rect hdr_r{b.x, b.y, b.w, std::min(kAiHeaderH, b.h)};
        alg_canvas_fill_rect(cv, &hdr_r, header_bg);
        const alg_rect hsep_r{b.x, b.y + kAiHeaderH, b.w, 1.0f};
        alg_canvas_fill_rect(cv, &hsep_r, sep_col);
        const alg_rect csep_r{b.x, comp_y - 1.0f, b.w, 1.0f};
        alg_canvas_fill_rect(cv, &csep_r, sep_col);
        const alg_rect comp_r{b.x, comp_y, b.w, std::max(0.0f, b.y + b.h - comp_y)};
        alg_canvas_fill_rect(cv, &comp_r, header_bg);
        return 1;
    }
    return 0;
}

void ensure_ai_panel_classes_registered(alg_engine engine) {
    static alg_engine registered_engine = 0;
    if (!engine || registered_engine == engine) return;

    const bool ok_feed = register_chat_feed_class(engine);

    alg_widget_class root_cls{};
    root_cls.struct_size = sizeof(root_cls);
    root_cls.class_name_utf8 = "easycore.ai_panel_root";
    root_cls.user_data_size = static_cast<uint32_t>(sizeof(AiRootWidgetState));
    root_cls.flags = 0u;
    root_cls.cursor = ALG_CURSOR_ARROW;
    root_cls.proc = &ai_panel_root_proc;
    const bool ok_root = alg_widget_class_register(engine, &root_cls) != 0;

    if (ok_feed && ok_root) {
        registered_engine = engine;
    }
}

void trigger_send_or_stop(IdeAiHost& host) {
    AiSubsystem* st = host.ai_subsystem();
    if (!st) return;
    if (st->running) {
        stop_turn(host);
        return;
    }
    const char* raw = st->input_edit ? alg_widget_get_text(st->input_edit) : "";
    const std::string prompt = trim_copy(raw ? raw : "");
    if (prompt.empty() && st->pending_images.empty()) {
        host.show_toast("请先输入需求或附带图片后再发送。", 1);
        return;
    }
    if (start_turn(host, prompt)) {
        if (st->input_edit) alg_widget_set_text(st->input_edit, "");
    }
}

} // namespace

void layout_panel_ui(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || !st_ptr->root) return;
    auto& st = *st_ptr;

    alg_rect b = alg_widget_get_bounds(st.root);
    if (st.slot) {
        const alg_rect pb = alg_widget_get_bounds(st.slot);
        if (pb.w > 0.5f && pb.h > 0.5f) {
            set_widget_bounds_if_changed(st.root, pb);
            b = pb;
        }
    }
    if (b.w <= 1.0f || b.h <= 1.0f) return;

    constexpr float kPadX = 8.0f;
    constexpr float kBtnGap = 6.0f;
    const float comp_h = detail::compute_ai_composer_height(st);

    const float x0 = b.x;
    const float y0 = b.y;
    const float w = b.w;
    const float h = b.h;
    const float inner_x = x0 + kPadX;
    const float inner_w = std::max(0.0f, w - kPadX * 2.0f);

    // 1) 顶栏：模型切换下拉框 + 4 个均分按钮
    set_widget_bounds_if_changed(st.model_combo, {inner_x, y0 + 6.0f, inner_w, 24.0f});
    const float avail_btns = std::max(0.0f, inner_w - kBtnGap * 3.0f);
    const float bw1 = std::floor(avail_btns / 4.0f);
    const float bw2 = std::floor(avail_btns / 4.0f);
    const float bw3 = std::floor(avail_btns / 4.0f);
    const float bw4 = std::max(0.0f, avail_btns - bw1 - bw2 - bw3);
    const float btn_y = y0 + 34.0f;
    float bx = inner_x;
    set_widget_bounds_if_changed(st.btn_settings, {bx, btn_y, bw1, 24.0f});
    bx += bw1 + kBtnGap;
    set_widget_bounds_if_changed(st.btn_history, {bx, btn_y, bw2, 24.0f});
    bx += bw2 + kBtnGap;
    set_widget_bounds_if_changed(st.btn_undo, {bx, btn_y, bw3, 24.0f});
    bx += bw3 + kBtnGap;
    set_widget_bounds_if_changed(st.btn_new, {bx, btn_y, bw4, 24.0f});

    // 2) 底栏：遥测/上下文条 + 可选附图条 + 多行输入框 + [+ 图片]/提示/继续/发送
    const float comp_y = std::max(y0 + kAiHeaderH + 1.0f, y0 + h - comp_h);
    const float compact_w = std::min(44.0f, std::max(36.0f, inner_w * 0.22f));
    const float tele_w = std::max(0.0f, inner_w - compact_w - 6.0f);
    set_widget_bounds_if_changed(st.telemetry_lbl, {inner_x, comp_y + 4.0f, tele_w, 20.0f});
    set_widget_bounds_if_changed(st.btn_compact, {inner_x + inner_w - compact_w, comp_y + 4.0f, compact_w, 20.0f});

    float cur_y = comp_y + 28.0f;
    const bool has_imgs = !st.pending_images.empty();
    if (st.img_chip_lbl) alg_widget_set_visible(st.img_chip_lbl, has_imgs ? 1 : 0);
    if (st.btn_clear_img) alg_widget_set_visible(st.btn_clear_img, has_imgs ? 1 : 0);
    if (has_imgs) {
        const float clr_w = 44.0f;
        const float chip_w = std::max(0.0f, inner_w - clr_w - 6.0f);
        set_widget_bounds_if_changed(st.img_chip_lbl, {inner_x, cur_y, chip_w, 20.0f});
        set_widget_bounds_if_changed(st.btn_clear_img, {inner_x + inner_w - clr_w, cur_y, clr_w, 20.0f});
        cur_y += 26.0f;
    }

    set_widget_bounds_if_changed(st.input_edit, {inner_x, cur_y, inner_w, 66.0f});
    const float act_y = cur_y + 72.0f;

    float send_w = std::min(68.0f, std::max(50.0f, std::floor(inner_w * 0.30f)));
    send_w = std::min(send_w, inner_w);
    const float send_x = inner_x + inner_w - send_w;

    const float img_btn_w = inner_w >= 140.0f ? 56.0f : 44.0f;
    if (st.btn_add_img) {
        set_widget_bounds_if_changed(st.btn_add_img, {inner_x, act_y, img_btn_w, 26.0f});
    }
    const float left_after_img = inner_x + img_btn_w + 6.0f;

    const bool show_cont = !st.running && st.hit_max_turns && st.btn_continue != 0;
    float cont_w = 0.0f;
    if (st.btn_continue) {
        alg_widget_set_visible(st.btn_continue, show_cont ? 1 : 0);
        if (show_cont) {
            cont_w = std::min(58.0f, std::max(44.0f, send_x - left_after_img - 6.0f));
            set_widget_bounds_if_changed(st.btn_continue, {send_x - cont_w - 6.0f, act_y, cont_w, 26.0f});
        }
    }
    const float right_edge = show_cont ? (send_x - cont_w - 12.0f) : (send_x - 6.0f);
    const float hint_w = std::max(0.0f, right_edge - left_after_img);
    if (st.hint_lbl) {
        const bool show_status = (st.running || st.hit_max_turns) && hint_w >= 46.0f;
        alg_widget_set_visible(st.hint_lbl, show_status ? 1 : 0);
        set_widget_bounds_if_changed(st.hint_lbl, {left_after_img, act_y, hint_w, 26.0f});
    }
    set_widget_bounds_if_changed(st.btn_send, {send_x, act_y, send_w, 26.0f});

    // 3) 中央可滚动对话流区（占用全部剩余垂直空间）
    const float feed_y = y0 + kAiHeaderH + 1.0f;
    const float feed_h = std::max(0.0f, (comp_y - 1.0f) - feed_y);
    set_widget_bounds_if_changed(st.feed_view, {x0, feed_y, w, feed_h});
}

void refresh_panel_header(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || !st_ptr->mounted) return;
    auto& st = *st_ptr;
    const bool lt = host.is_light_theme();

    core::sync_ai_settings_active_fields(st.settings);

    const bool has_model = !trim_copy(st.settings.model).empty();
    const bool has_url = !trim_copy(st.settings.base_url).empty();

    if (st.model_combo) {
        st.profile_combo_labels.clear();
        st.profile_combo_ids.clear();
        int32_t active_idx = 0;

        for (size_t i = 0; i < st.settings.profiles.size(); ++i) {
            const auto& p = st.settings.profiles[i];
            const bool p_ok = !trim_copy(p.base_url).empty() && !trim_copy(p.model).empty();
            std::string item = p_ok ? "● " : "○ ";
            const std::string p_name = trim_copy(p.name);
            const std::string p_model = trim_copy(p.model);
            if (!p_name.empty() && !p_model.empty() && p_name != p_model) {
                item += p_name + " · " + p_model;
            } else if (!p_model.empty()) {
                item += p_model;
            } else if (!p_name.empty()) {
                item += p_name + "（未配置）";
            } else {
                item += "未配置 API（点击「设置」）";
            }
            if (p.supports_vision) item += " [图]";
            st.profile_combo_labels.push_back(std::move(item));
            st.profile_combo_ids.push_back(p.id);
            if (p.id == st.settings.active_profile_id) {
                active_idx = static_cast<int32_t>(i);
            }
        }
        if (st.profile_combo_labels.empty()) {
            st.profile_combo_labels.push_back("○ 未配置 API（点击「设置」）");
            st.profile_combo_ids.push_back({});
        }

        st.model_combo_syncing = true;
        const alg_item_model m = make_string_vec_model(&st.profile_combo_labels);
        algui_combo_box_set_model(st.model_combo, &m);
        algui_combo_box_set_selected(st.model_combo, active_idx);
        st.model_combo_syncing = false;

        detail::style_ai_model_combo(st.model_combo, lt, has_model && has_url);
        alg_widget_set_enabled(st.model_combo, st.running ? 0 : 1);

        if (const auto* ap = core::active_ai_profile(st.settings)) {
            std::string tip = "当前模型预设：" + (ap->name.empty() ? ap->id : ap->name) +
                              "\n模型：" + (ap->model.empty() ? std::string("未设置") : ap->model) +
                              "\n协议：" + ap->protocol +
                              " · 上下文上限：" + format_compact_tokens(ap->context_window) +
                              (ap->supports_vision ? " · 支持视觉" : " · 仅文本");
            if (!ap->reasoning_effort.empty() && ap->reasoning_effort != "auto") {
                tip += " · 思考强度：" + ap->reasoning_effort;
            }
            tip += "\n下拉可直接切换模型且保留对话历史。";
            algui_tooltip_attach(st.model_combo, tip.c_str());
        }
    }

    const bool can_undo = !st.running && st.session.can_undo_last_turn();
    if (st.btn_undo) alg_widget_set_enabled(st.btn_undo, can_undo ? 1 : 0);
    if (st.btn_history) alg_widget_set_enabled(st.btn_history, st.running ? 0 : 1);
    if (st.btn_new) alg_widget_set_enabled(st.btn_new, st.running ? 0 : 1);
    if (st.btn_settings) alg_widget_set_enabled(st.btn_settings, st.running ? 0 : 1);
    if (st.btn_add_img) alg_widget_set_enabled(st.btn_add_img, st.running ? 0 : 1);
    if (st.btn_clear_img) alg_widget_set_enabled(st.btn_clear_img, st.running ? 0 : 1);

    if (st.btn_continue) {
        detail::style_ai_compact_btn(st.btn_continue, lt, true, false);
        alg_widget_set_visible(st.btn_continue, (!st.running && st.hit_max_turns) ? 1 : 0);
    }
    if (st.btn_send) {
        alg_widget_set_text(st.btn_send, st.running ? "停止" : "发送");
        detail::style_ai_compact_btn(st.btn_send, lt, !st.running && !st.hit_max_turns, st.running);
        algui_tooltip_attach(st.btn_send,
                             st.running ? "停止当前生成（Ctrl+Enter）"
                                        : "发送消息（Ctrl+Enter）\n输入框支持 Ctrl+V 直接粘贴截图");
    }
    if (st.hint_lbl) {
        alg_widget_set_text(st.hint_lbl,
                            st.running ? (st.compacting ? "压缩历史中…" : "AI 运行中")
                                       : (st.hit_max_turns ? "任务已暂停，可点继续" : ""));
    }
    refresh_telemetry_ui(host);
    refresh_pending_images_ui(host);
}

void refresh_panel_theme(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || !st_ptr->mounted) return;
    auto& st = *st_ptr;
    const bool lt = host.is_light_theme();
    st.has_styled = true;
    st.styled_light = lt;

    const alg_color muted_fg = lt ? alg_color{128, 128, 142, 255} : alg_color{138, 138, 148, 255};
    const alg_color chip_fg  = lt ? alg_color{86, 73, 176, 255}   : alg_color{168, 156, 245, 255};
    if (st.hint_lbl) alg_widget_set_style_color_all(st.hint_lbl, ALG_STYLE_TEXT_COLOR, muted_fg);
    if (st.img_chip_lbl) alg_widget_set_style_color_all(st.img_chip_lbl, ALG_STYLE_TEXT_COLOR, chip_fg);

    detail::style_ai_compact_btn(st.btn_settings, lt, false, false);
    detail::style_ai_compact_btn(st.btn_history, lt, false, false);
    detail::style_ai_compact_btn(st.btn_undo, lt, false, false);
    detail::style_ai_compact_btn(st.btn_new, lt, false, false);
    detail::style_ai_compact_btn(st.btn_compact, lt, false, false);
    detail::style_ai_compact_btn(st.btn_clear_img, lt, false, false);
    detail::style_ai_compact_btn(st.btn_add_img, lt, false, false);
    detail::style_ai_input_edit(st.input_edit, lt);
    refresh_panel_header(host);
    layout_panel_ui(host);
    if (st.root) alg_widget_invalidate(st.root);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
}

void mount_panel_ui(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || !st_ptr->slot || !host.engine()) return;
    ensure_ai_panel_classes_registered(host.engine());

    auto& st = *st_ptr;
    st.channel->ui_thread_id = std::this_thread::get_id();
    st.settings = core::load_ide_ai_settings();
    st.settings_loaded = true;
    st.mounted = true;
    reload_workspace_knowledge(host, st);

    IdeAiHost* host_ptr = &host;

    // 根自布局容器，按 slot 客户区排布避免窄宽裁切
    st.root = alg_widget_create_ex(st.slot, "easycore.ai_panel_root", &kZeroRect);
    if (st.root) {
        if (auto* rst = static_cast<AiRootWidgetState*>(alg_widget_user_data(st.root))) {
            rst->host = host_ptr;
        }
    }

    // 1) 顶栏控件：模型预设切换下拉框 + 4 个均分按钮
    st.model_combo = alg_widget_create_ex(st.root, ALGUI_CLASS_COMBO_BOX, &kZeroRect);
    if (st.model_combo) {
        alg_widget_set_font_size(st.model_combo, 11.5f);
        alg_widget_set_font_weight(st.model_combo, 600);
        alg_widget_set_focusable(st.model_combo, 0);
        algui_combo_box_on_change(st.model_combo, [](alg_widget, int32_t id, void* u) {
            auto* h = static_cast<IdeAiHost*>(u);
            if (!h) return;
            auto* s = h->ai_subsystem();
            if (!s || s->model_combo_syncing || s->running) return;
            if (id < 0 || static_cast<size_t>(id) >= s->profile_combo_ids.size()) return;
            const std::string target_id = s->profile_combo_ids[static_cast<size_t>(id)];
            if (target_id.empty()) return;
            if (core::switch_active_ai_profile(s->settings, target_id)) {
                std::string save_err;
                (void)core::save_ide_ai_settings(s->settings, &save_err);
                if (!s->session.history().empty()) {
                    s->estimated_context_tokens = s->session.estimate_context_tokens(h->project_doc(), s->settings);
                }
                refresh_panel_header(*h);
                const auto* ap = core::active_ai_profile(s->settings);
                const std::string disp = ap
                    ? (!ap->model.empty() ? ap->model : ap->name)
                    : target_id;
                h->show_toast("已切换 AI 模型：" + disp, 0);
            }
        }, host_ptr);
    }

    st.btn_settings = alg_button_create(st.root, &kZeroRect, "设置");
    alg_widget_set_font_size(st.btn_settings, 11.5f);
    alg_widget_set_focusable(st.btn_settings, 0);
    algui_tooltip_attach(st.btn_settings, "管理多个 AI 模型预设、接口协议、密钥与视觉能力");
    alg_widget_on_click(st.btn_settings, [](alg_widget, void* u) {
        (void)open_settings_dialog_ui(*static_cast<IdeAiHost*>(u), true);
    }, host_ptr);

    st.btn_history = alg_button_create(st.root, &kZeroRect, "历史");
    alg_widget_set_font_size(st.btn_history, 11.5f);
    alg_widget_set_focusable(st.btn_history, 0);
    algui_tooltip_attach(st.btn_history, "查看并切换历史对话记录");
    alg_widget_on_click(st.btn_history, [](alg_widget, void* u) {
        show_history_popup(*static_cast<IdeAiHost*>(u));
    }, host_ptr);

    st.btn_undo = alg_button_create(st.root, &kZeroRect, "撤销");
    alg_widget_set_font_size(st.btn_undo, 11.5f);
    alg_widget_set_focusable(st.btn_undo, 0);
    algui_tooltip_attach(st.btn_undo, "回滚 AI 上一轮对工程的全部修改");
    alg_widget_on_click(st.btn_undo, [](alg_widget, void* u) {
        (void)undo_last_turn(*static_cast<IdeAiHost*>(u));
    }, host_ptr);

    st.btn_new = alg_button_create(st.root, &kZeroRect, "新对话");
    alg_widget_set_font_size(st.btn_new, 11.5f);
    alg_widget_set_focusable(st.btn_new, 0);
    algui_tooltip_attach(st.btn_new, "开启新会话（旧记录保留在历史中）");
    alg_widget_on_click(st.btn_new, [](alg_widget, void* u) {
        reset_conversation(*static_cast<IdeAiHost*>(u));
    }, host_ptr);

    // 2) 中央可滚动对话与工具流区域
    st.feed_view = alg_widget_create_ex(st.root, "easycore.ai_chat_feed", &kZeroRect);
    if (st.feed_view) {
        attach_chat_feed_host(st.feed_view, host_ptr);
        alg_widget_set_font_size(st.feed_view, 12.0f);
    }

    // 3) 底栏：Token/速率/上下文遥测条 + 安全压缩按钮 + 附图条 + 多行输入 + [+ 图片]/发送
    st.telemetry_lbl = alg_label_create(st.root, &kZeroRect, "上下文 0/128k (0%)");
    alg_widget_set_font_size(st.telemetry_lbl, 10.5f);
    alg_widget_set_text_align(st.telemetry_lbl, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

    st.btn_compact = alg_button_create(st.root, &kZeroRect, "压缩");
    alg_widget_set_font_size(st.btn_compact, 10.5f);
    alg_widget_set_focusable(st.btn_compact, 0);
    algui_tooltip_attach(st.btn_compact, "安全压缩较早对话轮次释放上下文（保留最近工具调用对完整）");
    alg_widget_on_click(st.btn_compact, [](alg_widget, void* u) {
        (void)compact_history(*static_cast<IdeAiHost*>(u));
    }, host_ptr);

    st.img_chip_lbl = alg_label_create(st.root, &kZeroRect, "");
    alg_widget_set_font_size(st.img_chip_lbl, 11.0f);
    alg_widget_set_text_align(st.img_chip_lbl, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    alg_widget_set_visible(st.img_chip_lbl, 0);

    st.btn_clear_img = alg_button_create(st.root, &kZeroRect, "清图");
    alg_widget_set_font_size(st.btn_clear_img, 10.5f);
    alg_widget_set_focusable(st.btn_clear_img, 0);
    alg_widget_set_visible(st.btn_clear_img, 0);
    algui_tooltip_attach(st.btn_clear_img, "清除当前待发送的图片附件");
    alg_widget_on_click(st.btn_clear_img, [](alg_widget, void* u) {
        auto* h = static_cast<IdeAiHost*>(u);
        if (!h) return;
        auto* s = h->ai_subsystem();
        if (!s || s->running) return;
        s->pending_images.clear();
        refresh_pending_images_ui(*h);
    }, host_ptr);

    st.input_edit = alg_widget_create_ex(st.root, ALGUI_CLASS_EDIT_BOX, &kZeroRect);
    alg_widget_set_font_size(st.input_edit, 12.0f);
    algui_edit_box_set_multiline(st.input_edit, 1);
    alg_widget_set_style_number(st.input_edit, ALGUI_STYLE_WORD_WRAP, 1.0f, ALG_STYLE_ANY_STATE);
    algui_edit_box_set_placeholder(st.input_edit, "描述需求，Ctrl+Enter 发送，Ctrl+V 粘贴截图...");
    alg_widget_on_key(st.input_edit, [](alg_widget, int32_t key, int32_t shift, int32_t ctrl,
                                        int32_t alt, void* u) -> int32_t {
        auto* h = static_cast<IdeAiHost*>(u);
        if (!h) return 0;
        if (key == ALG_KEY_ENTER && ctrl && !alt) {
            trigger_send_or_stop(*h);
            return 1;
        }
        if (detail::try_handle_clipboard_paste_shortcut(*h, key, shift, ctrl, alt)) {
            return 1;
        }
        return 0;
    }, host_ptr);

    st.btn_add_img = alg_button_create(st.root, &kZeroRect, "+ 图片");
    alg_widget_set_font_size(st.btn_add_img, 11.0f);
    alg_widget_set_focusable(st.btn_add_img, 0);
    algui_tooltip_attach(st.btn_add_img, "选择本地图片（PNG/JPG/WebP/BMP），也支持在输入框直接 Ctrl+V 粘贴截图");
    alg_widget_on_click(st.btn_add_img, [](alg_widget, void* u) {
        detail::open_ai_image_picker(*static_cast<IdeAiHost*>(u));
    }, host_ptr);

    st.hint_lbl = alg_label_create(st.root, &kZeroRect, "");
    alg_widget_set_font_size(st.hint_lbl, 11.0f);
    alg_widget_set_text_align(st.hint_lbl, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    alg_widget_set_visible(st.hint_lbl, 0);

    st.btn_continue = alg_button_create(st.root, &kZeroRect, "继续");
    alg_widget_set_font_size(st.btn_continue, 12.0f);
    alg_widget_set_font_weight(st.btn_continue, 600);
    alg_widget_set_focusable(st.btn_continue, 0);
    alg_widget_set_visible(st.btn_continue, 0);
    algui_tooltip_attach(st.btn_continue, "沿当前上下文继续执行下一批轮次");
    alg_widget_on_click(st.btn_continue, [](alg_widget, void* u) {
        (void)start_turn(*static_cast<IdeAiHost*>(u), "请继续完成刚才未完成的任务。");
    }, host_ptr);

    st.btn_send = alg_button_create(st.root, &kZeroRect, "发送");
    alg_widget_set_font_size(st.btn_send, 12.0f);
    alg_widget_set_font_weight(st.btn_send, 600);
    alg_widget_set_focusable(st.btn_send, 0);
    algui_tooltip_attach(st.btn_send, "发送消息（Ctrl+Enter）\n输入框支持 Ctrl+V 直接粘贴截图");
    alg_widget_on_click(st.btn_send, [](alg_widget, void* u) {
        trigger_send_or_stop(*static_cast<IdeAiHost*>(u));
    }, host_ptr);

    refresh_panel_theme(host);
    restore_latest_project_session(host);
}

void show_panel_ui(IdeAiHost& host, bool focus_input) {
    AiSubsystem* st = host.ai_subsystem();
    if (!host.dock() || !st || !st->slot) return;
    algui::DockPane(host.dock()).set_pane_visible(st->slot, true).select(st->slot);
    layout_panel_ui(host);
    refresh_panel_theme(host);
    if (focus_input && st->input_edit) {
        algui_edit_box_focus(st->input_edit);
    }
}

bool toggle_panel_ui(IdeAiHost& host) {
    AiSubsystem* st = host.ai_subsystem();
    if (!host.dock() || !st || !st->slot) return false;
    alg_rect rc{};
    const bool shown = algui_dock_pane_rect(host.dock(), st->slot, &rc) != 0;
    if (shown) {
        algui::DockPane(host.dock()).set_pane_visible(st->slot, false);
    } else {
        show_panel_ui(host, true);
    }
    return true;
}

} // namespace easycore_ide::ai
