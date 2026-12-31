#include "ide_app.hpp"
#include "ide_core/ide_project_store.hpp"
#include "ide_core/ide_debug_session.hpp"
#include "ide_core/ide_build_service.hpp"
#include "ide_core/ide_symbol_rename.hpp"
#include "ide_core/ide_table_commit.hpp"
#include "ide_core/ide_text_utils.hpp"
#include "ide_core/ide_window_types.hpp"
#include "platform/ec_platform_cpp.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <unordered_map>
#include <unordered_set>

#ifdef _WIN32
#include <windows.h>
#include <wincodec.h>
#endif

namespace easycore_ide {

uint32_t resolve_resource_id_at_row(IdeApp& app, alg_widget ed, int32_t row);
void reload_open_constants_tab(IdeApp& app);
void reload_open_resources_tab(IdeApp& app);

// ---- 多文档代码编辑器工作区 + 编辑器配置 / 实时校验 / 跨页粘贴 / 定位栏 -----------------

namespace {

bool is_gif_path_ci(const std::string& p) {
    if (p.size() < 4) return false;
    std::string ext = p.substr(p.size() - 4);
    for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return ext == ".gif";
}

#ifdef _WIN32
template <class T>
struct LocalComPtr {
    T* p = nullptr;
    ~LocalComPtr() { if (p) p->Release(); }
    T** put() { if (p) { p->Release(); p = nullptr; } return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

uint32_t read_wic_meta_uint(IWICMetadataQueryReader* qr, const wchar_t* name, uint32_t fallback) {
    if (!qr) return fallback;
    PROPVARIANT pv;
    PropVariantInit(&pv);
    uint32_t out = fallback;
    if (SUCCEEDED(qr->GetMetadataByName(name, &pv))) {
        if (pv.vt == VT_UI1) out = pv.bVal;
        else if (pv.vt == VT_UI2) out = pv.uiVal;
        else if (pv.vt == VT_UI4) out = pv.ulVal;
    }
    PropVariantClear(&pv);
    return out;
}

#ifdef _WIN32
struct BackdropComInitGuard {
    bool uninit = false;
    BackdropComInitGuard() noexcept {
        const HRESULT hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        uninit = SUCCEEDED(hr);
    }
    ~BackdropComInitGuard() {
        if (uninit) ::CoUninitialize();
    }
};
#endif

bool decode_animated_gif_frames(alg_engine engine, const std::string& path_utf8,
                                std::vector<IdeApp::BackdropGifFrame>& out_frames) {
    out_frames.clear();
    if (!engine || !is_gif_path_ci(path_utf8)) return false;

    BackdropComInitGuard com_guard;
    const std::wstring wpath = core::utf8_to_fs_path(path_utf8).wstring();
    LocalComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(factory.put()))) || !factory) {
        return false;
    }
    LocalComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(
            wpath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, decoder.put())) || !decoder) {
        return false;
    }
    UINT frame_count = 0;
    if (FAILED(decoder->GetFrameCount(&frame_count)) || frame_count <= 1u) {
        return false;
    }

    uint32_t canvas_w = 0, canvas_h = 0;
    {
        LocalComPtr<IWICMetadataQueryReader> dqr;
        if (SUCCEEDED(decoder->GetMetadataQueryReader(dqr.put())) && dqr) {
            canvas_w = read_wic_meta_uint(dqr.p, L"/logscrdesc/Width", 0);
            canvas_h = read_wic_meta_uint(dqr.p, L"/logscrdesc/Height", 0);
        }
    }
    if (canvas_w == 0 || canvas_h == 0) {
        LocalComPtr<IWICBitmapFrameDecode> f0;
        if (SUCCEEDED(decoder->GetFrame(0, f0.put())) && f0) {
            UINT w0 = 0, h0 = 0;
            if (SUCCEEDED(f0->GetSize(&w0, &h0))) {
                canvas_w = w0;
                canvas_h = h0;
            }
        }
    }
    if (canvas_w == 0 || canvas_h == 0 || canvas_w > 4096u || canvas_h > 4096u) return false;

    const UINT max_frames = std::min<UINT>(frame_count, 120u);
    const size_t canvas_bytes = static_cast<size_t>(canvas_w) * static_cast<size_t>(canvas_h) * 4u;
    std::vector<uint8_t> canvas(canvas_bytes, 0u);
    std::vector<uint8_t> prev_canvas;
    std::vector<uint8_t> frame_buf;

    for (UINT i = 0; i < max_frames; ++i) {
        LocalComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(i, frame.put())) || !frame) break;
        UINT fw = 0, fh = 0;
        if (FAILED(frame->GetSize(&fw, &fh)) || fw == 0 || fh == 0) continue;

        uint32_t fx = 0, fy = 0, delay_cs = 10, disposal = 0;
        {
            LocalComPtr<IWICMetadataQueryReader> fqr;
            if (SUCCEEDED(frame->GetMetadataQueryReader(fqr.put())) && fqr) {
                fx = read_wic_meta_uint(fqr.p, L"/imgdesc/Left", 0);
                fy = read_wic_meta_uint(fqr.p, L"/imgdesc/Top", 0);
                delay_cs = read_wic_meta_uint(fqr.p, L"/grctlext/Delay", 10);
                disposal = read_wic_meta_uint(fqr.p, L"/grctlext/Disposal", 0);
            }
        }
        const uint32_t delay_ms = std::clamp(delay_cs == 0 ? 100u : delay_cs * 10u, 30u, 2000u);

        LocalComPtr<IWICFormatConverter> conv;
        if (FAILED(factory->CreateFormatConverter(conv.put())) || !conv) continue;
        if (FAILED(conv->Initialize(frame.p, GUID_WICPixelFormat32bppPBGRA,
                                    WICBitmapDitherTypeNone, nullptr, 0.0,
                                    WICBitmapPaletteTypeMedianCut))) {
            continue;
        }
        const UINT stride = fw * 4u;
        frame_buf.resize(static_cast<size_t>(stride) * fh);
        if (FAILED(conv->CopyPixels(nullptr, stride, static_cast<UINT>(frame_buf.size()), frame_buf.data()))) {
            continue;
        }

        if (disposal == 3u) prev_canvas = canvas;

        // 预乘 BGRA 逐像素合成到 GIF 逻辑画布
        for (UINT row = 0; row < fh; ++row) {
            const uint32_t dy = fy + row;
            if (dy >= canvas_h) break;
            const uint8_t* src_row = frame_buf.data() + static_cast<size_t>(row) * stride;
            uint8_t* dst_row = canvas.data() + static_cast<size_t>(dy) * canvas_w * 4u;
            for (UINT col = 0; col < fw; ++col) {
                const uint32_t dx = fx + col;
                if (dx >= canvas_w) break;
                const uint8_t* sp = src_row + col * 4u;
                uint8_t* dp = dst_row + dx * 4u;
                const uint32_t sa = sp[3];
                if (sa == 255u) {
                    std::memcpy(dp, sp, 4u);
                } else if (sa > 0u) {
                    const uint32_t inv = 255u - sa;
                    dp[0] = static_cast<uint8_t>(std::min<uint32_t>(255u, sp[0] + (dp[0] * inv + 127u) / 255u));
                    dp[1] = static_cast<uint8_t>(std::min<uint32_t>(255u, sp[1] + (dp[1] * inv + 127u) / 255u));
                    dp[2] = static_cast<uint8_t>(std::min<uint32_t>(255u, sp[2] + (dp[2] * inv + 127u) / 255u));
                    dp[3] = static_cast<uint8_t>(std::min<uint32_t>(255u, sa + (dp[3] * inv + 127u) / 255u));
                }
            }
        }

        alg_image img = alg_image_create_bgra(
            engine, static_cast<int32_t>(canvas_w), static_cast<int32_t>(canvas_h),
            canvas.data(), static_cast<int32_t>(canvas_w * 4u));
        if (img) {
            out_frames.push_back({img, delay_ms});
        }

        if (disposal == 2u) {
            for (UINT row = 0; row < fh; ++row) {
                const uint32_t dy = fy + row;
                if (dy >= canvas_h) break;
                const uint32_t x0 = std::min(fx, canvas_w);
                const uint32_t x1 = std::min(fx + fw, canvas_w);
                if (x1 > x0) {
                    std::memset(canvas.data() + (static_cast<size_t>(dy) * canvas_w + x0) * 4u,
                                0, static_cast<size_t>(x1 - x0) * 4u);
                }
            }
        } else if (disposal == 3u && prev_canvas.size() == canvas.size()) {
            canvas = prev_canvas;
        }
    }

    if (out_frames.size() <= 1u) {
        for (auto& f : out_frames) {
            if (f.image) alg_image_destroy(f.image);
        }
        out_frames.clear();
        return false;
    }
    return true;
}
#endif

void schedule_gif_backdrop_tick(IdeApp& app);

void ALG_CALL gif_backdrop_timer_cb(alg_engine, alg_timer, void* user) {
    auto* app = static_cast<IdeApp*>(user);
    if (!app) return;
    app->code_backdrop_timer = 0;
    if (app->code_backdrop_frames.size() <= 1u) return;

    app->code_backdrop_frame_idx = (app->code_backdrop_frame_idx + 1u) % app->code_backdrop_frames.size();
    app->code_backdrop = app->code_backdrop_frames[app->code_backdrop_frame_idx].image;

    for (const auto& doc : app->doc_list) {
        if (doc.editor) {
            alg_widget_set_style_image(doc.editor, ALG_STYLE_BACKGROUND_IMAGE, app->code_backdrop, ALG_STYLE_ANY_STATE);
        }
    }
    if (app->code_editor) {
        alg_widget_set_style_image(app->code_editor, ALG_STYLE_BACKGROUND_IMAGE, app->code_backdrop, ALG_STYLE_ANY_STATE);
    }
    if (alg_widget ce = app->active_code_editor()) {
        alg_widget_invalidate(ce);
    }
    schedule_gif_backdrop_tick(*app);
}

void schedule_gif_backdrop_tick(IdeApp& app) {
    if (!app.engine || app.code_backdrop_frames.size() <= 1u) return;
    if (app.code_backdrop_timer) {
        alg_timer_cancel(app.engine, app.code_backdrop_timer);
        app.code_backdrop_timer = 0;
    }
    const size_t idx = app.code_backdrop_frame_idx % app.code_backdrop_frames.size();
    const uint32_t delay = std::clamp(app.code_backdrop_frames[idx].delay_ms, 30u, 2000u);
    app.code_backdrop_timer = alg_timer_start(app.engine, delay, 0, &gif_backdrop_timer_cb, &app);
}

} // namespace

void destroy_code_backdrop_resources(IdeApp& app) {
    if (app.code_backdrop_timer && app.engine) {
        alg_timer_cancel(app.engine, app.code_backdrop_timer);
        app.code_backdrop_timer = 0;
    }
    if (!app.code_backdrop_frames.empty()) {
        for (auto& f : app.code_backdrop_frames) {
            if (f.image) alg_image_destroy(f.image);
        }
        app.code_backdrop_frames.clear();
        app.code_backdrop_frame_idx = 0;
        app.code_backdrop = 0;
    } else if (app.code_backdrop) {
        alg_image_destroy(app.code_backdrop);
        app.code_backdrop = 0;
    }
}

static void set_editor_backdrop(alg_widget ce, const core::IdeCodeBackdrop& bg, alg_image image) {
    alg_widget_set_style_image(ce, ALG_STYLE_BACKGROUND_IMAGE, image, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, ALGUI_CODE_IMAGE_MODE, static_cast<float>(bg.mode), ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, ALGUI_CODE_IMAGE_OPACITY, static_cast<float>(bg.opacity), ALG_STYLE_ANY_STATE);
}

void CodeAppearancePreview::update(IdeApp& app, const core::IdeEditorSettings& draft, bool light, bool colors) {
    if (!page_) return;
    const auto& bg = draft.backdrop(light);
    // 同一路径的图片由引擎复用。保留已应用的句柄，取消时无需重新读盘。
    if (preview_path_ != bg.path) {
        if (preview_image_ && preview_image_ != app.code_backdrop) alg_image_destroy(preview_image_);
        preview_path_ = bg.path;
        preview_image_ = bg.path.empty() || bg.path == app.code_backdrop_path
            ? 0 : alg_image_load(app.engine, bg.path.c_str());
    }
    const auto image = bg.path == app.code_backdrop_path ? app.code_backdrop : preview_image_;
    if (colors) apply_code_editor_theme(page_, light, &draft);
    set_editor_backdrop(page_, bg, image);
}

void CodeAppearancePreview::close(IdeApp& app) {
    if (page_) apply_code_editor_appearance(app, page_);
    if (preview_image_ && preview_image_ != app.code_backdrop) alg_image_destroy(preview_image_);
    preview_image_ = 0;
    page_ = 0;
}

void apply_code_editor_appearance(IdeApp& app, alg_widget ce) {
    apply_code_editor_theme(ce, app.light_theme, &app.editor_settings);
    const auto& bg = app.editor_settings.backdrop(app.light_theme);
    bool backdrop_reloaded = false;
    if (bg.path != app.code_backdrop_path) {
        // 先清空全部已打开代码页的背景图引用，避免释放旧帧后留下悬空 alg_image 句柄
        for (const auto& doc : app.doc_list) {
            if (doc.editor) {
                alg_widget_set_style_image(doc.editor, ALG_STYLE_BACKGROUND_IMAGE, 0, ALG_STYLE_ANY_STATE);
            }
        }
        if (app.code_editor) {
            alg_widget_set_style_image(app.code_editor, ALG_STYLE_BACKGROUND_IMAGE, 0, ALG_STYLE_ANY_STATE);
        }
        destroy_code_backdrop_resources(app);
        app.code_backdrop_path = bg.path;
        backdrop_reloaded = true;
        if (!bg.path.empty()) {
#ifdef _WIN32
            if (decode_animated_gif_frames(app.engine, bg.path, app.code_backdrop_frames)) {
                app.code_backdrop_frame_idx = 0;
                app.code_backdrop = app.code_backdrop_frames.front().image;
                schedule_gif_backdrop_tick(app);
            } else
#endif
            {
                app.code_backdrop = alg_image_load(app.engine, bg.path.c_str());
            }
            if (!app.code_backdrop)
                log_out(app, ALG_CONSOLE_WARN, "无法打开代码背景图片，已使用背景色：" + bg.path);
        }
    }
    if (backdrop_reloaded) {
        for (const auto& doc : app.doc_list) {
            if (doc.editor) set_editor_backdrop(doc.editor, bg, app.code_backdrop);
        }
        if (app.code_editor) set_editor_backdrop(app.code_editor, bg, app.code_backdrop);
    }
    set_editor_backdrop(ce, bg, app.code_backdrop);
}

void apply_code_editor_settings_to_widget(IdeApp& app, alg_widget ce) {
    if (!ce) return;
    const auto& es = app.editor_settings;
    const auto& gs = app.general_settings;
    const std::string& fam = es.font_family.empty()
                                 ? std::string(core::default_ide_code_font_family())
                                 : es.font_family;
    const float sz = static_cast<float>(std::clamp(es.font_size,
                                                   core::kMinIdeCodeFontSize,
                                                   core::kMaxIdeCodeFontSize));
    alg_widget_set_font_family(ce, fam.c_str());
    alg_widget_set_font_size(ce, sz);
    alg_widget_set_style_number(ce, ALGUI_STYLE_CODE_SHOW_LINE_NUMBERS,
                                es.show_line_numbers ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, ALGUI_STYLE_CODE_SHOW_GRID,
                                es.show_code_grid ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, "code-scroll-beyond-last-line",
                                es.scroll_beyond_last_line ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, "code-statement-lead",
                                static_cast<float>(std::clamp(es.statement_lead,
                                                              core::kMinIdeStatementLead,
                                                              core::kMaxIdeStatementLead)),
                                ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, "code-dotted-branch-lines",
                                es.dotted_branch_lines ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, "code-show-block-lines",
                                es.show_block_lines ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, "code-show-argument-lines",
                                es.show_argument_lines ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, "code-show-argument-names",
                                es.show_argument_names ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, ALGUI_CODE_PARAM_EXPAND_STYLE,
                                static_cast<float>(std::clamp(es.param_expand_style, 0, 1)),
                                ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, ALGUI_CODE_HOVER_DWELL_MS,
                                es.hover_tip_style == 1 ? 320.0f : 700.0f,
                                ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, "code-undo-memory-kb",
                                static_cast<float>(std::clamp(gs.undo_memory_kb, 0, 65536)),
                                ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, "code-auto-close-pairs",
                                gs.auto_close_pairs ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ce, "code-auto-format",
                                gs.auto_format ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    algui_code_editor_set_decl_insert_defaults(
        ce, gs.decl_insert_with_defaults ? 1 : 0);
    apply_code_editor_appearance(app, ce);
}

void sync_auto_save_timer(IdeApp& app) {
    if (!app.engine) return;
    const int32_t mins = std::clamp(app.general_settings.auto_save_minutes, 0, 120);
    if (app.auto_save_timer != 0 && app.auto_save_timer_minutes == mins) return;
    if (app.auto_save_timer != 0) {
        alg_timer_cancel(app.engine, app.auto_save_timer);
        app.auto_save_timer = 0;
        app.auto_save_timer_minutes = 0;
    }
    if (mins <= 0) return;
    const uint32_t interval_ms = static_cast<uint32_t>(mins) * 60000u;
    app.auto_save_timer = alg_timer_start(
        app.engine, interval_ms, interval_ms,
        [](alg_engine, alg_timer, void* user) {
            auto* a = static_cast<IdeApp*>(user);
            if (!a || !a->has_loaded_project || a->safe_view_only || a->debug_readonly) return;
            if (a->project_doc.path_utf8.empty() || !is_ide_project_dirty(*a)) return;
            // 若用户正在内联单元格输入或补全列表打开，跳过本轮定时存盘，避免打断当前键入
            if (a->intellisense.is_visible()) return;
            if (alg_widget ed = a->active_code_editor()) {
                const char* live = algui_code_editor_active_text(ed);
                if (live != nullptr) return;
            }
            if (save_current_project(*a, /*save_as=*/false, a->project_doc.path_utf8)) {
                maybe_create_rolling_backup(*a, "autosave");
                log_out(*a, ALG_CONSOLE_INFO,
                        "[自动保存] 已静默保存当前工程：" + a->project_doc.path_utf8);
            }
        },
        &app);
    if (app.auto_save_timer != 0) {
        app.auto_save_timer_minutes = mins;
    }
}

// 文档标签栏（“_启动窗口:1 / 启动窗口程序集”那排头标签）在代码编辑器上方或下方。
void apply_doc_tab_placement(IdeApp& app) {
    if (app.doc_tabs) {
        alg_widget_set_style_number(app.doc_tabs, ALGUI_STYLE_TAB_PLACEMENT,
            app.editor_settings.code_header_position == 1 ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_invalidate(app.doc_tabs);
    }
    if (alg_widget root = alg_window_root(app.window)) algui_layout_apply(root);
}

void apply_code_editor_settings(IdeApp& app) {
    // 允许应用设置时重试曾经缺失的文件，每次只加载一次。
    if (!app.code_backdrop) app.code_backdrop_path.clear();
    for (const auto& doc : app.doc_list) {
        if (doc.editor) apply_code_editor_settings_to_widget(app, doc.editor);
    }
    if (app.code_editor) apply_code_editor_settings_to_widget(app, app.code_editor);
    app.hover_tip.hide();
    hint_table_overlay_hide(app);
    if (!app.editor_settings.auto_signature_help) app.sig_help.hide();
    apply_doc_tab_placement(app);
    const std::string& fam = app.editor_settings.font_family.empty()
                                 ? std::string(core::default_ide_code_font_family())
                                 : app.editor_settings.font_family;
    const float sz = static_cast<float>(std::clamp(app.editor_settings.font_size, 11, 20));
    if (app.intellisense.list) {
        alg_widget_set_font_family(app.intellisense.list, fam.c_str());
        alg_widget_set_font_size(app.intellisense.list, sz);
        alg_widget_invalidate(app.intellisense.list);
    }
    app.sig_help.sync_font(fam, sz);
    app.hover_tip.sync_font(sz);
}

bool is_assembly_code_tab(const IdeApp& app, alg_widget ce) noexcept {
    const DocTabInfo* d = find_doc_tab_for_editor(app, ce);
    return d && d->kind == DocTabInfo::Kind::Code &&
           (d->key == "code:main" || d->key.starts_with("code:asm:"));
}

// 新页从当前全局变量表取名，尚未打开表时使用工程记录。更新词表无需重新解析其他代码页。
void sync_global_word_list(IdeApp& app, alg_widget target) {
    alg_widget table = 0;
    for (const auto& doc : app.doc_list)
        if (doc.key == "code:globals") table = doc.editor;
    std::vector<const char*> words;
    if (table) {
        const int rows = algui_code_editor_row_count(table);
        for (int row = 0; row < rows; ++row)
            if (algui_code_editor_row_decl_kind(table, row) == ALGUI_CODE_DECL_GLOBAL)
                words.push_back(algui_code_editor_cell_text(table, row, 0));
    } else {
        for (const auto& g : app.project_doc.raw.program.globals) words.push_back(g.name.c_str());
    }
    auto apply = [&](alg_widget ed) {
        algui_code_editor_set_words(ed, ALGUI_CODE_WORDS_GLOBALS, words.data(), static_cast<int32_t>(words.size()));
    };
    if (target) apply(target);
    else for (const auto& doc : app.doc_list) if (doc.editor && doc.editor != table) apply(doc.editor);
}

namespace {

alg_widget s_pending_smart_var_ed = 0;
int32_t    s_pending_smart_var_row = -1;
alg_widget s_pending_enter_ed = 0;
int32_t    s_pending_enter_prev_rows = -1;
bool       s_restoring_default_param = false;

std::string editor_tab_title(const IdeApp& app, alg_widget ed) {
    if (const DocTabInfo* tab = find_doc_tab_for_editor(app, ed)) return tab->title;
    return {};
}

bool is_live_stmt_diag_code(const std::string& c) noexcept {
    return c == "E1001" || c == "E1002" || c == "E1003" || c == "E1004" ||
           c == "W1005" || c == "W2001";
}

template <typename Pred>
bool clear_editor_row_live_diags(IdeApp& app, alg_widget ed, int32_t row,
                                 uint32_t& out_cur_flags, Pred&& match_diag) {
    const size_t before = app.build_diagnostics.size();
    std::erase_if(app.build_diagnostics, std::forward<Pred>(match_diag));
    const bool removed_stale = (app.build_diagnostics.size() != before);
    constexpr uint32_t kDiagMask = ALGUI_CODE_ROW_ERROR | ALGUI_CODE_ROW_WARNING;
    out_cur_flags = algui_code_editor_row_flags(ed, row);
    if (out_cur_flags & kDiagMask) {
        algui_code_editor_set_row_flags(ed, row, out_cur_flags & ~kDiagMask);
    }
    return removed_stale;
}

std::string record_editor_row_live_diag(IdeApp& app, alg_widget ed, int32_t row,
                                        uint32_t orig_flags, const std::string& tab_title,
                                        bool is_error, const std::string& code,
                                        const std::string& message,
                                        const char* err_prefix, const char* warn_prefix,
                                        bool allow_rebuild_list) {
    constexpr uint32_t kDiagMask = ALGUI_CODE_ROW_ERROR | ALGUI_CODE_ROW_WARNING;
    const uint32_t add_fl = is_error ? ALGUI_CODE_ROW_ERROR : ALGUI_CODE_ROW_WARNING;
    algui_code_editor_set_row_flags(ed, row, (orig_flags & ~kDiagMask) | add_fl);
    const std::string proj_name = app.project_doc.raw.userInfo.programName.empty()
        ? "当前工程" : app.project_doc.raw.userInfo.programName;
    core::BuildDiagnostic bd;
    bd.kind = is_error ? 0 : 1;
    bd.code = code;
    bd.message = message;
    bd.project = proj_name;
    bd.file = tab_title;
    bd.line = row + 1;
    app.build_diagnostics.push_back(std::move(bd));
    if (allow_rebuild_list) rebuild_error_list(app);
    return std::string(is_error ? err_prefix : warn_prefix) + message;
}

// 校验当前编辑行上的扩展属性单元格（属性名/属性值），实时在行首/波浪线与错误列表呈现红错或黄警
std::string validate_editor_attr_row(IdeApp& app, alg_widget ed, int32_t row, int32_t col) {
    if (!ed || row < 0 || row >= algui_code_editor_row_count(ed)) return {};
    const int32_t dk = algui_code_editor_row_decl_kind(ed, row);
    if (dk == ALGUI_CODE_DECL_NONE) return {};

    int32_t host_dk = dk;
    if (dk == ALGUI_CODE_DECL_ATTRIBUTE) {
        for (int32_t r = row - 1; r >= 0; --r) {
            const int32_t pdk = algui_code_editor_row_decl_kind(ed, r);
            if (pdk == ALGUI_CODE_DECL_ATTRIBUTE) continue;
            if (pdk != ALGUI_CODE_DECL_NONE) host_dk = pdk;
            break;
        }
    }
    const int32_t attr_nc = decl_kind_attr_name_col(host_dk);
    if (attr_nc < 0 || (col != attr_nc && col != attr_nc + 1)) return {};

    const char* raw_n = algui_code_editor_cell_text(ed, row, attr_nc);
    const char* raw_v = algui_code_editor_cell_text(ed, row, attr_nc + 1);
    const std::string_view aname = core::trim_ascii_sv(raw_n ? std::string_view(raw_n) : std::string_view{});
    const std::string_view aval  = core::trim_ascii_sv(raw_v ? std::string_view(raw_v) : std::string_view{});

    const std::string tab_title = editor_tab_title(app, ed);
    const int32_t line_1 = row + 1;
    auto is_attr_diag_code = [](const std::string& c) {
        return c == "E1011" || c == "E1018" || c == "E1019" || c == "E1020" || c == "W1019";
    };
    uint32_t cur_fl = 0;
    const bool removed_stale = clear_editor_row_live_diags(
        app, ed, row, cur_fl, [&](const core::BuildDiagnostic& bd) {
            return bd.file == tab_title && bd.line == line_1 && is_attr_diag_code(bd.code);
        });

    if (aname.empty() && aval.empty()) {
        if (removed_stale) rebuild_error_list(app);
        return {};
    }

    const auto outcome = core::validate_extended_attribute(
        app.sdk_meta, aname, aval, decl_kind_to_attr_target(host_dk));
    if (!outcome.ok || outcome.warning) {
        return record_editor_row_live_diag(
            app, ed, row, cur_fl, tab_title, !outcome.ok, outcome.code, outcome.message,
            "扩展属性错误: ", "扩展属性警告: ", true);
    }
    if (removed_stale) rebuild_error_list(app);
    return {};
}

// 展开参数子表中若用户把带 HAS_DEFAULT_VALUE 的参数清空（如 信息框 的参数二「按钮」），自动回填默认值
void restore_emptied_sdk_default_params(IdeApp& app, alg_widget ed, int32_t row) {
    if (!ed || row < 0 || s_restoring_default_param) return;
    if (algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_NONE) return;
    if (!algui_code_editor_is_param_expanded(ed, row)) return;
    const int32_t pcnt = algui_code_editor_param_count(ed, row);
    if (pcnt <= 0) return;

    const char* raw_stmt = algui_code_editor_cell_text(ed, row, 0);
    if (!raw_stmt || !raw_stmt[0]) return;
    const std::string_view stmt(raw_stmt);
    // 找出顶层调用的 callee（按 UTF-8 标识符边界逆向提取，避免单字节 find_last_of 误截中文）
    const size_t lp = std::min(stmt.find('('), stmt.find("（"));
    if (lp == std::string_view::npos) return;
    size_t callee_end = lp;
    while (callee_end > 0 && static_cast<unsigned char>(stmt[callee_end - 1]) <= 0x20u) --callee_end;
    if (callee_end == 0) return;
    size_t callee_beg = callee_end;
    while (callee_beg > 0) {
        const unsigned char c = static_cast<unsigned char>(stmt[callee_beg - 1]);
        if (c >= 0x80u) {
            if (callee_beg >= 3) {
                const std::string_view tri = stmt.substr(callee_beg - 3, 3);
                if (tri == "＝" || tri == "＋" || tri == "－" || tri == "≠" || tri == "≥" ||
                    tri == "≤" || tri == "，" || tri == "（" || tri == "）" || tri == "“" || tri == "”") {
                    break;
                }
            }
            if (callee_beg >= 2) {
                const std::string_view bi = stmt.substr(callee_beg - 2, 2);
                if (bi == "×" || bi == "÷") break;
            }
            --callee_beg;
            continue;
        }
        if (std::isalnum(c) || c == '_' || c == '.' || c == ':') {
            --callee_beg;
            continue;
        }
        break;
    }
    const std::string_view callee = stmt.substr(callee_beg, callee_end - callee_beg);
    if (callee.empty()) return;

    LiveCompletionScope scope;
    prepare_live_completion_scope(app, ed, row, 0, scope,
                                  false, false, false, /*force_statement_role=*/true);

    const auto sig = core::resolve_call_signature(scope.req, callee);
    if (!sig.active || !sig.is_sdk || sig.params.empty()) return;

    const int32_t limit = std::min<int32_t>(pcnt, static_cast<int32_t>(sig.params.size()));
    for (int32_t i = 0; i < limit; ++i) {
        if (sig.params[static_cast<size_t>(i)].default_literal.empty()) continue;
        algui_code_param_meta meta{};
        meta.struct_size = sizeof(meta);
        char vbuf[256]{};
        if (algui_code_editor_get_param_item(ed, row, i, &meta, vbuf, static_cast<int32_t>(sizeof(vbuf))) != 0) {
            if (core::trim_ascii_sv(vbuf).empty()) {
                s_restoring_default_param = true;
                (void)algui_code_editor_set_param_value(ed, row, i,
                    sig.params[static_cast<size_t>(i)].default_literal.c_str());
                s_restoring_default_param = false;
            }
        }
    }
}

void revalidate_errored_statement_rows(IdeApp& app, alg_widget ed) {
    if (!ed || !is_assembly_code_tab(app, ed)) return;
    const int32_t rc = algui_code_editor_row_count(ed);
    const uint32_t diag_mask = ALGUI_CODE_ROW_ERROR | ALGUI_CODE_ROW_WARNING;
    bool touched = false;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_NONE) continue;
        if ((algui_code_editor_row_flags(ed, r) & diag_mask) == 0u) continue;
        (void)validate_editor_statement_row(app, ed, r, /*allow_rebuild_list=*/false);
        touched = true;
    }
    if (touched) rebuild_error_list(app);
}

std::string sp_join(const std::vector<std::string>& lines) {
    size_t b = 0, e = lines.size();
    while (b < e && core::trim_ascii_sv(lines[b]).empty()) ++b;
    while (e > b && core::trim_ascii_sv(lines[e - 1]).empty()) --e;
    std::string out;
    for (size_t i = b; i < e; ++i) {
        if (i > b) out += '\n';
        out += lines[i];
    }
    return out;
}

void append_source_block(std::string& cur, std::string_view block_utf8) {
    if (!cur.empty() && cur.back() != '\n') cur += '\n';
    cur += '\n';
    cur.append(block_utf8.data(), block_utf8.size());
    cur += '\n';
}

bool append_block_to_editor_undoable(IdeApp& app, alg_widget target_ed, std::string_view block_utf8) {
    std::string cur = export_code_editor_source_utf8(target_ed);
    append_source_block(cur, block_utf8);
    int32_t err_ln = 0;
    if (!algui_code_editor_replace_source_undoable(target_ed, cur.c_str(), &err_ln)) {
        return false;
    }
    mark_code_editor_unsaved(app, target_ed);
    return true;
}

} // namespace

// 实时轻量校验单行语句：不弹模态框阻断输入，改为行波浪线标红/标黄 + 悬停诊断 + 错误列表同步
std::string validate_editor_statement_row(IdeApp& app, alg_widget ed, int32_t row, bool allow_rebuild_list) {
    if (!ed || row < 0 || row >= algui_code_editor_row_count(ed)) return {};
    if (!is_assembly_code_tab(app, ed)) return {};
    if (algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_NONE) return {};

    const std::string tab_title = editor_tab_title(app, ed);
    const int32_t line_1 = row + 1;
    uint32_t cur_fl = 0;
    const bool removed_stale = clear_editor_row_live_diags(
        app, ed, row, cur_fl, [&](const core::BuildDiagnostic& bd) {
            return bd.target_kind == core::BuildDiagTargetKind::None && bd.handler_id == 0 &&
                   bd.file == tab_title && bd.line == line_1 && is_live_stmt_diag_code(bd.code);
        });

    if (cur_fl & ALGUI_CODE_ROW_INACTIVE) {
        if (removed_stale && allow_rebuild_list) rebuild_error_list(app);
        return {};
    }

    const char* raw_stmt = algui_code_editor_cell_text(ed, row, 0);
    const std::string_view stmt = raw_stmt ? std::string_view(raw_stmt) : std::string_view{};
    if (core::trim_ascii_sv(stmt).empty()) {
        if (removed_stale && allow_rebuild_list) rebuild_error_list(app);
        return {};
    }

    const eobjparse::sections::Assembly* ed_asm = resolve_editor_assembly(app, ed);
    const std::string live_src = export_code_editor_source_utf8(ed);
    const std::string sub_name = find_enclosing_sub_name(ed, row);
    std::vector<std::string> extra_storage;
    std::vector<std::string_view> extra_views;
    collect_live_extra_sources(app, ed, extra_storage, extra_views);

    // 当前行是否位于 .尝试 块内：单行实时校验没有块栈，需按缩进向上找所属块头，
    // 否则 .尝试 内调用 @可错误 子程序会误报 E1001。
    bool inside_try = false;
    {
        auto leading_indent = [](std::string_view sv) {
            int n = 0;
            for (char c : sv) {
                if (c == ' ') n += 1;
                else if (c == '\t') n += 4;
                else break;
            }
            return n;
        };
        auto dir_is = [](std::string_view sv, std::string_view name) {
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
            if (!sv.empty() && sv.front() == '.') sv.remove_prefix(1);
            return sv.starts_with(name);
        };
        int cur_indent = leading_indent(stmt);
        for (int32_t r = row - 1; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) break;
            const char* t = algui_code_editor_cell_text(ed, r, 0);
            if (!t) continue;
            std::string_view sv(t);
            const int ind = leading_indent(sv);
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) sv.remove_suffix(1);
            if (sv.empty() || sv.front() == '\'' || sv.starts_with("//")) continue;
            if (ind >= cur_indent) continue;
            if (dir_is(sv, "尝试结束") || dir_is(sv, "尝试")) {
                inside_try = dir_is(sv, "尝试") && !dir_is(sv, "尝试结束");
                break;
            }
            if (dir_is(sv, "出错")) { inside_try = false; break; }
            if (dir_is(sv, "如果结束") || dir_is(sv, "如果真结束") || dir_is(sv, "判断结束") ||
                dir_is(sv, "并发结束") || dir_is(sv, "条件判断结束")) {
                inside_try = false;
                break;
            }
            cur_indent = ind;
        }
    }
    const auto outcome = core::validate_live_statement(
        app.project_doc.raw, ed_asm, app.sdk_meta,
        live_src, sub_name, stmt, extra_views, false, inside_try, false);
    if (!outcome.ok || outcome.is_warning) {
        return record_editor_row_live_diag(
            app, ed, row, cur_fl, tab_title, !outcome.ok, outcome.code, outcome.message,
            "语句错误: ", "语句提示: ", allow_rebuild_list);
    }
    if (removed_stale && allow_rebuild_list) rebuild_error_list(app);
    return {};
}

std::string revalidate_code_tab(IdeApp& app, const DocTabInfo& tab) {
    if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) return {};
    if (!is_assembly_code_tab(app, tab.editor)) return {};
    const int32_t rows = algui_code_editor_row_count(tab.editor);
    std::string last;
    // 语句级实时检查统一由后台单遍 commit_assembly_source + easycl check 异步完成，
    // 绝不在 UI 线程逐行 O(N^2) 重导全文与重建符号表；此处仅做轻量的扩展属性行校验。
    for (int32_t r = 0; r < rows; ++r) {
        const int32_t dk = algui_code_editor_row_decl_kind(tab.editor, r);
        if (dk == ALGUI_CODE_DECL_NONE) continue;
        int32_t host_dk = dk;
        if (dk == ALGUI_CODE_DECL_ATTRIBUTE) {
            for (int32_t k = r - 1; k >= 0; --k) {
                const int32_t pdk = algui_code_editor_row_decl_kind(tab.editor, k);
                if (pdk == ALGUI_CODE_DECL_ATTRIBUTE) continue;
                if (pdk != ALGUI_CODE_DECL_NONE) host_dk = pdk;
                break;
            }
        }
        const int32_t attr_nc = decl_kind_attr_name_col(host_dk);
        if (attr_nc >= 0) {
            const std::string d = validate_editor_attr_row(app, tab.editor, r, attr_nc);
            if (!d.empty()) last = d;
        }
    }
    (void)refresh_code_tab_compile_diagnostics(app, tab);
    return last;
}

struct IdeApp::LiveCheckWorker {
    struct Job {
        uint64_t                gen = 0;
        alg_widget              editor = 0;
        uint32_t                asm_id = 0;
        int32_t                 asm_index = -1;
        std::string             title;
        std::string             proj_name;
        std::string             project_path;
        std::string             easycl;
        std::string             toolchain;
        bool                    check_dead_loop = true;
        std::string             src;
        core::SdkMetadataIndex  sdk;
        core::IdeProjectDoc     tdoc;
    };

    IdeApp*                                  app = nullptr;
    alg_engine                               engine = 0;
    std::atomic<bool>                        alive{true};
    alg_timer                                debounce_timer = 0; // UI 线程独占
    std::unordered_map<alg_widget, uint64_t> pending_debounce;   // UI 线程独占

    std::mutex                               mtx;
    std::condition_variable                  cv;
    bool                                     stop = false;
    std::unordered_map<alg_widget, uint64_t> latest_gen;
    std::unordered_map<alg_widget, Job>      queued;
    std::vector<alg_widget>                  order;
    std::thread                              thread;
};

namespace {

void collect_commit_diagnostics_for_tab(IdeApp& app, const DocTabInfo& tab,
                                        const std::string& src,
                                        const core::CodeCommitResult& commit_res,
                                        std::vector<core::BuildDiagnostic>& out) {
    const std::string proj_name = app.project_doc.raw.userInfo.programName.empty()
        ? "当前工程" : app.project_doc.raw.userInfo.programName;
    const auto visible_lines = statement_editor_lines(tab.editor, src);
    std::unordered_set<std::string> seen;
    for (const auto& d : commit_res.diagnostics) {
        core::BuildDiagnostic bd;
        bd.kind = d.kind;
        bd.code = d.code.empty() ? (d.kind == 1 ? "W2001" : "E2001") : d.code;
        if (bd.kind == 1 && bd.code == "D1011") continue;
        bd.message = d.sub_name.empty() ? d.message : ("[" + d.sub_name + "] " + d.message);
        bd.project = proj_name;
        bd.file = tab.title;
        const size_t line = static_cast<size_t>(d.line);
        bd.line = line < visible_lines.size() && visible_lines[line] ? visible_lines[line] : d.line;
        const std::string key = std::to_string(bd.kind) + "|" + bd.code + "|" + bd.message + "|" +
                                std::to_string(bd.line);
        if (!seen.insert(key).second) continue;
        out.push_back(std::move(bd));
    }
}

void apply_tab_compile_diagnostics(IdeApp& app, const DocTabInfo& tab,
                                   std::vector<core::BuildDiagnostic> merged) {
    if (tab.asm_index < 0 ||
        static_cast<size_t>(tab.asm_index) >= app.project_doc.raw.program.assemblies.size()) {
        return;
    }
    const std::string& title = tab.title;
    const uint32_t asm_id = app.project_doc.raw.program.assemblies[static_cast<size_t>(tab.asm_index)].id;
    std::erase_if(app.build_diagnostics, [&](const core::BuildDiagnostic& bd) {
        if (bd.target_kind == core::BuildDiagTargetKind::None && bd.handler_id == 0 &&
            bd.file == title &&
            (bd.code == "E1001" || bd.code == "E1002" || bd.code == "E1003" ||
             bd.code == "E1004" || bd.code == "W1005")) {
            return false;
        }
        if (bd.file == title || bd.file.rfind(title + " › ", 0) == 0 || bd.file.rfind(title + " [", 0) == 0) {
            return true;
        }
        if (bd.handler_id != 0) {
            if (const auto* h = app.project_doc.raw.program.FindHandler(bd.handler_id)) {
                if (h->assembly == asm_id) return true;
            }
        }
        return false;
    });
    // 同一行同类型的旧诊断（如内置实时校验或全量编译诊断）被新结果替换，避免重复报错
    std::erase_if(app.build_diagnostics, [&](const core::BuildDiagnostic& bd) {
        for (const auto& d : merged) {
            if (bd.kind == d.kind && bd.line == d.line &&
                (bd.file == d.file ||
                 (diag_file_matches_doc_title(bd.file, title) && diag_file_matches_doc_title(d.file, title)))) {
                return true;
            }
        }
        return false;
    });
    auto is_saved_stmt_diag = [](const std::string& m) {
        return m.find("的待编译语句") != std::string::npos ||
               (m.find("子程序“") != std::string::npos && m.find("（语句：") != std::string::npos);
    };
    std::vector<core::BuildDiagnostic> kept;
    kept.reserve(merged.size());
    for (auto& d : merged) {
        if (is_saved_stmt_diag(d.message)) {
            bool has_real = false;
            for (const auto& o : merged) {
                if (&o != &d && o.kind == 0 && o.line == d.line &&
                    !is_saved_stmt_diag(o.message)) {
                    has_real = true;
                    break;
                }
            }
            if (has_real) continue;
        }
        kept.push_back(std::move(d));
    }
    for (auto& d : kept) app.build_diagnostics.push_back(std::move(d));
    rebuild_error_list(app);
    apply_build_diagnostics_to_editor(app, tab);
}

void parse_and_merge_easycl_lines(IdeApp& app, const DocTabInfo& tab,
                                  const core::IdeProjectDoc& tdoc,
                                  const std::string& project_path,
                                  const std::vector<std::string>& raw_lines,
                                  std::vector<core::BuildDiagnostic>& merged) {
    const std::string& title = tab.title;
    std::unordered_set<std::string> seen;
    for (const auto& existing : merged) {
        const std::string key = std::to_string(existing.kind) + "|" + existing.code + "|" +
                                existing.message + "|" + std::to_string(existing.line);
        seen.insert(key);
    }
    auto push_diag = [&](core::BuildDiagnostic bd) {
        if (bd.kind == 1 && bd.code == "D1011") return;
        const std::string key = std::to_string(bd.kind) + "|" + bd.code + "|" + bd.message + "|" +
                                std::to_string(bd.line);
        if (!seen.insert(key).second) return;
        merged.push_back(std::move(bd));
    };

    const std::string exp_src_cached = export_code_editor_source_utf8(tab.editor);
    const auto emap_cached = statement_editor_lines(tab.editor, exp_src_cached);
    uint32_t tab_asm_id = 0;
    std::string tab_asm_name;
    if (tab.asm_index >= 0 &&
        static_cast<size_t>(tab.asm_index) < tdoc.raw.program.assemblies.size()) {
        const auto& a = tdoc.raw.program.assemblies[static_cast<size_t>(tab.asm_index)];
        tab_asm_id = a.id;
        tab_asm_name = a.name;
    }

    for (const std::string& line : raw_lines) {
        core::BuildDiagnostic d;
        std::string clean;
        if (!core::parse_easycl_diagnostic_line(line, tdoc, d, clean)) continue;

        // 实时检查对整工程快照执行 easycl check，必须严格过滤掉不属于当前程序集页签的诊断，
        // 避免打开多个程序集页签时，页签 B 把页签 A 的未重映射诊断（子程序内语句号）泄漏并重复写入错误列表。
        using TK = core::BuildDiagTargetKind;
        if (d.target_kind == TK::GlobalVariable ||
            d.target_kind == TK::DataType ||
            d.target_kind == TK::DataTypeMember ||
            d.target_kind == TK::DllParameter) {
            continue;
        }
        if (d.target_kind == TK::AssemblyVariable && d.owner_id != 0 &&
            tab_asm_id != 0 && d.owner_id != tab_asm_id) {
            continue;
        }
        if (d.handler_id != 0) {
            if (const auto* h = tdoc.raw.program.FindHandler(d.handler_id)) {
                if (tab_asm_id != 0 && h->assembly != tab_asm_id) continue;
            } else if (tab_asm_id != 0) {
                continue;
            }
            int32_t row = -1;
            if (d.target_kind == core::BuildDiagTargetKind::Statement) {
                // 快照 .e 里待编译语句恢复后会改变后续字节偏移，但语句序号不变，优先按序号定位。
                int32_t ordinal = 0;
                if (parse_diag_statement_ordinal(d.message, ordinal)) {
                    if (const auto* h0 = tdoc.raw.program.FindHandler(d.handler_id)) {
                        row = resolve_statement_ordinal_editor_row(app, tab, *h0, ordinal, true, nullptr);
                    }
                }
            }
            if (row < 0 && d.target_kind == core::BuildDiagTargetKind::Statement) {
                if (const auto* h = tdoc.raw.program.FindHandler(d.handler_id)) {
                    const auto srows = core::collect_handler_statement_rows(*h, tdoc.raw.Charset());
                    int32_t sidx = -1;
                    for (size_t i = 0; i < srows.size(); ++i) {
                        if (srows[i].offset == d.stmt_offset) { sidx = static_cast<int32_t>(i); break; }
                        if (srows[i].offset <= d.stmt_offset) sidx = static_cast<int32_t>(i);
                    }
                    if (sidx >= 0) {
                        const int32_t rc_ed = algui_code_editor_row_count(tab.editor);
                        int32_t sub_row = -1;
                        for (int32_t r = 0; r < rc_ed; ++r) {
                            if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_SUB) continue;
                            const char* nm = algui_code_editor_cell_text(tab.editor, r, 0);
                            if (!nm) continue;
                            std::string_view nv(nm);
                            if (nv == h->name || (nv.size() > h->name.size() && nv.rfind(h->name, 0) == 0 &&
                                (nv[h->name.size()] == ',' || nv.compare(h->name.size(), 3, "，") == 0))) {
                                sub_row = r;
                                break;
                            }
                        }
                        if (sub_row >= 0) {
                            int32_t cnt = 0;
                            for (int32_t r = sub_row + 1; r < rc_ed; ++r) {
                                if (algui_code_editor_row_decl_kind(tab.editor, r) == ALGUI_CODE_DECL_SUB) break;
                                if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_NONE) continue;
                                const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                                if (!t) continue;
                                std::string_view tv(t);
                                while (!tv.empty() && (tv.front() == ' ' || tv.front() == '\t')) tv.remove_prefix(1);
                                if (tv.empty()) continue;
                                if (cnt == sidx) { row = r; break; }
                                ++cnt;
                            }
                        }
                    }
                }
            }
            if (row < 0) row = resolve_diagnostic_editor_row(app, tab, d);
            if (row >= 0 && row < algui_code_editor_row_count(tab.editor)) {
                d.target_kind = core::BuildDiagTargetKind::None;
                d.handler_id = 0;
                d.stmt_offset = 0;
                d.line = row + 1;
                d.file = title;
                sync_diag_message_editor_line(d.message, d.line);
                push_diag(std::move(d));
                continue;
            }
        }
        if (d.message.find("的待编译语句（") != std::string::npos ||
            (d.message.find("子程序“") != std::string::npos && d.message.find("（语句：") != std::string::npos)) {
            auto map_stmt = [&](int32_t sl) -> int32_t {
                if (sl > 0 && static_cast<size_t>(sl) < emap_cached.size() &&
                    emap_cached[static_cast<size_t>(sl)] > 0) {
                    return emap_cached[static_cast<size_t>(sl)] - 1;
                }
                return -1;
            };
            int32_t row = -1;
            const size_t lp0 = d.message.find("（");
            const size_t rp0 = lp0 == std::string::npos ? std::string::npos : d.message.find("）", lp0);
            if (lp0 != std::string::npos && rp0 != std::string::npos && rp0 > lp0) {
                const std::string where = d.message.substr(lp0 + 3, rp0 - lp0 - 3);
                const size_t c2 = where.rfind(':');
                const size_t c1 = c2 == std::string::npos ? std::string::npos : where.rfind(':', c2 - 1);
                if (c2 != std::string::npos && c1 != std::string::npos) {
                    const std::string line_s = where.substr(c1 + 1, c2 - c1 - 1);
                    bool ok = !line_s.empty();
                    for (char ch : line_s) if (ch < '0' || ch > '9') ok = false;
                    if (ok) row = map_stmt(std::atoi(line_s.c_str()));
                }
            }
            if (row < 0) {
                std::string sub_n, stmt_n;
                const size_t sp = d.message.find("子程序“");
                const size_t sq = sp == std::string::npos ? std::string::npos : d.message.find("”", sp + 12);
                if (sq != std::string::npos) sub_n = d.message.substr(sp + 12, sq - sp - 12);
                const size_t tp = d.message.find("（语句：");
                const size_t tq = tp == std::string::npos ? std::string::npos : d.message.rfind("）");
                if (tq != std::string::npos && tq > tp + 12) stmt_n = d.message.substr(tp + 12, tq - tp - 12);
                auto trimv = [](std::string_view v) {
                    while (!v.empty() && (v.front() == ' ' || v.front() == '\t' || v.front() == '\r')) v.remove_prefix(1);
                    while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r')) v.remove_suffix(1);
                    return v;
                };
                if (!sub_n.empty()) {
                    const int32_t rc_ed = algui_code_editor_row_count(tab.editor);
                    int32_t sub_row = -1, sub_end = rc_ed;
                    for (int32_t r = 0; r < rc_ed; ++r) {
                        if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_SUB) continue;
                        if (sub_row >= 0) { sub_end = r; break; }
                        const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                        if (!t) continue;
                        std::string_view sv = trimv(t);
                        if (sv.substr(0, sub_n.size()) == sub_n) {
                            if (sv.size() == sub_n.size() || sv[sub_n.size()] == ',' || sv[sub_n.size()] == ' ' ||
                                (sv.size() > sub_n.size() + 2 && sv.compare(sub_n.size(), 3, "，") == 0)) {
                                sub_row = r;
                            }
                        }
                    }
                    const std::string_view want = trimv(stmt_n);
                    if (sub_row >= 0 && !want.empty()) {
                        for (int32_t pass = 0; pass < 2 && row < 0; ++pass) {
                            for (int32_t r = sub_row + 1; r < sub_end; ++r) {
                                if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_NONE) continue;
                                const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                                if (!t) continue;
                                std::string_view tv2 = trimv(t);
                                const bool exact = tv2 == want;
                                const bool prefix = want.size() >= 12 && tv2.size() >= 12 &&
                                                    tv2.substr(0, 12) == want.substr(0, 12);
                                if ((pass == 0 && exact) || (pass == 1 && !exact && prefix)) {
                                    row = r;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            if (row >= 0) {
                d.target_kind = core::BuildDiagTargetKind::None;
                d.handler_id = 0;
                d.stmt_offset = 0;
                d.line = row + 1;
                d.file = title;
                sync_diag_message_editor_line(d.message, d.line);
                push_diag(std::move(d));
                continue;
            }
            // 未能定位到本页签的子程序且该子程序归属其他程序集时直接跳过
            if (tab_asm_id != 0) {
                const size_t sp = d.message.find("子程序“");
                const size_t sq = sp == std::string::npos ? std::string::npos : d.message.find("”", sp + 12);
                if (sq != std::string::npos) {
                    const std::string sub_check = d.message.substr(sp + 12, sq - sp - 12);
                    bool in_this = false, in_other = false;
                    for (const auto& h : tdoc.raw.program.handlers) {
                        if (h.name != sub_check) continue;
                        if (h.assembly == tab_asm_id) in_this = true;
                        else in_other = true;
                    }
                    if (!in_this && in_other) continue;
                }
            }
        }
        // check 的错误行没有结构化标签：从「程序集 "X" › 子程序 "Y" path:line:col」恢复定位
        if (d.handler_id == 0 && d.line <= 0) {
            auto quoted_after = [](const std::string& text, const char* key, std::string& out) -> bool {
                const size_t k = text.find(key);
                if (k == std::string::npos) return false;
                size_t p = k + std::char_traits<char>::length(key);
                while (p < text.size() && (text[p] == ' ' || text[p] == '\t')) ++p;
                if (p >= text.size()) return false;
                if (text[p] == '"') {
                    ++p;
                } else if (text.compare(p, 3, "\xE2\x80\x9C") == 0 ||
                           text.compare(p, 3, "\xE2\x80\x9D") == 0) {
                    p += 3;
                }
                size_t best = std::string::npos;
                auto consider = [&](const char* s) {
                    const size_t q = text.find(s, p);
                    if (q != std::string::npos && (best == std::string::npos || q < best)) best = q;
                };
                consider("\xE2\x80\x9D");
                consider("\xE2\x80\x9C");
                consider("\"");
                consider("：");
                consider(":");
                consider(" ");
                if (best == std::string::npos || best <= p) return false;
                out = text.substr(p, best - p);
                return !out.empty();
            };
            std::string asm_n, sub_n;
            if (quoted_after(d.message, "程序集", asm_n) &&
                quoted_after(d.message, "子程序", sub_n)) {
                if (!asm_n.empty() && asm_n != title &&
                    (tab_asm_name.empty() || asm_n != tab_asm_name)) {
                    continue;
                }
                int32_t mapped_row = -1;
                const size_t where_end = d.message.find("：");
                const std::string where = where_end == std::string::npos
                    ? d.message : d.message.substr(0, where_end);
                size_t c2 = where.rfind(':');
                size_t c1 = c2 == std::string::npos ? std::string::npos : where.rfind(':', c2 - 1);
                if (c2 != std::string::npos && c1 != std::string::npos) {
                    const std::string col_s = where.substr(c2 + 1);
                    const std::string line_s = where.substr(c1 + 1, c2 - c1 - 1);
                    bool digits_ok = !line_s.empty() && !col_s.empty();
                    for (char ch : line_s) if (ch < '0' || ch > '9') digits_ok = false;
                    for (char ch : col_s) if (ch < '0' || ch > '9') digits_ok = false;
                    if (digits_ok) {
                        const int32_t src_line = std::atoi(line_s.c_str());
                        if (src_line > 0 && static_cast<size_t>(src_line) < emap_cached.size() &&
                            emap_cached[static_cast<size_t>(src_line)] > 0) {
                            mapped_row = emap_cached[static_cast<size_t>(src_line)] - 1;
                        }
                        if (mapped_row < 0) {
                            std::string rel = where.substr(0, c1);
                            const size_t sp = rel.rfind(sub_n);
                            if (sp != std::string::npos) {
                                size_t q = sp + sub_n.size();
                                if (q < rel.size() && rel[q] == '"') {
                                    ++q;
                                } else if (q + 3 <= rel.size() &&
                                           (rel.compare(q, 3, "\xE2\x80\x9D") == 0 ||
                                            rel.compare(q, 3, "\xE2\x80\x9C") == 0)) {
                                    q += 3;
                                }
                                while (q < rel.size() && (rel[q] == ' ' || rel[q] == '\t')) ++q;
                                rel = rel.substr(q);
                            }
                            std::error_code fec;
                            const auto proj_dir = std::filesystem::path(
                                core::utf8_to_fs_path(project_path)).parent_path();
                            std::vector<std::filesystem::path> cands;
                            if (!rel.empty()) {
                                const auto rp = core::utf8_to_fs_path(rel);
                                if (rp.is_absolute()) cands.push_back(rp);
                                cands.push_back(proj_dir / rp);
                                cands.push_back(proj_dir / rp.filename());
                            }
                            std::string want;
                            for (const auto& fp : cands) {
                                if (!std::filesystem::is_regular_file(fp, fec)) continue;
                                std::ifstream in(fp, std::ios::binary);
                                if (!in) continue;
                                std::string ln;
                                for (int32_t k = 1; k <= src_line && std::getline(in, ln); ++k) {
                                    if (k == src_line) {
                                        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
                                        want = ln;
                                        break;
                                    }
                                }
                                if (!want.empty()) break;
                            }
                            auto norm_view = [](std::string_view v) {
                                std::string o;
                                o.reserve(v.size());
                                for (size_t i = 0; i < v.size(); ++i) {
                                    const unsigned char c = static_cast<unsigned char>(v[i]);
                                    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
                                    if (c == 0xE3 && i + 2 < v.size() &&
                                        static_cast<unsigned char>(v[i + 1]) == 0x80 &&
                                        static_cast<unsigned char>(v[i + 2]) == 0x80) {
                                        i += 2;
                                        continue;
                                    }
                                    if (c == 0xEF && i + 2 < v.size()) {
                                        const unsigned char c1b = static_cast<unsigned char>(v[i + 1]);
                                        const unsigned char c2b = static_cast<unsigned char>(v[i + 2]);
                                        if ((c1b == 0xBC || c1b == 0xBD) && c2b >= 0x80 && c2b <= 0xBF) {
                                            const unsigned cp = ((c & 0x0Fu) << 12) | ((c1b & 0x3Fu) << 6) | (c2b & 0x3Fu);
                                            if (cp >= 0xFF01 && cp <= 0xFF5E) {
                                                o.push_back(static_cast<char>(cp - 0xFEE0));
                                                i += 2;
                                                continue;
                                            }
                                        }
                                    }
                                    o.push_back(static_cast<char>(c));
                                }
                                return o;
                            };
                            const std::string want_norm = norm_view(want);
                            const std::string_view want_sv = want_norm;
                            if (!want_sv.empty()) {
                                std::string_view es = exp_src_cached;
                                int32_t li = 0;
                                while (!es.empty()) {
                                    const size_t e = es.find('\n');
                                    std::string_view lv = es.substr(0, e);
                                    es.remove_prefix(e == std::string_view::npos ? es.size() : e + 1);
                                    if (!lv.empty() && lv.back() == '\r') lv.remove_suffix(1);
                                    ++li;
                                    if (norm_view(lv) == want_sv &&
                                        static_cast<size_t>(li) < emap_cached.size() &&
                                        emap_cached[static_cast<size_t>(li)] > 0) {
                                        mapped_row = emap_cached[static_cast<size_t>(li)] - 1;
                                        break;
                                    }
                                }
                                const int32_t rc_ed = algui_code_editor_row_count(tab.editor);
                                int32_t sub_row = -1;
                                for (int32_t r = 0; r < rc_ed; ++r) {
                                    if (algui_code_editor_row_decl_kind(tab.editor, r) == ALGUI_CODE_DECL_SUB) {
                                        const char* nm = algui_code_editor_cell_text(tab.editor, r, 0);
                                        if (nm) {
                                            std::string_view nv(nm);
                                            if (nv == sub_n || (nv.size() > sub_n.size() && nv.rfind(sub_n, 0) == 0 &&
                                                (nv[sub_n.size()] == ',' || nv.compare(sub_n.size(), 3, "，") == 0))) {
                                                sub_row = r;
                                                break;
                                            }
                                        }
                                    }
                                }
                                auto scan_row = [&](int32_t r) -> bool {
                                    if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_NONE) return false;
                                    const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                                    if (!t) return false;
                                    if (norm_view(t) == want_sv) { mapped_row = r; return true; }
                                    return false;
                                };
                                if (mapped_row < 0 && sub_row >= 0) {
                                    for (int32_t r = sub_row + 1; r < rc_ed; ++r) {
                                        if (algui_code_editor_row_decl_kind(tab.editor, r) == ALGUI_CODE_DECL_SUB) break;
                                        if (scan_row(r)) break;
                                    }
                                }
                                if (mapped_row < 0) {
                                    for (int32_t r = 0; r < rc_ed; ++r) if (scan_row(r)) break;
                                }
                                if (mapped_row < 0 && sub_row >= 0) {
                                    int32_t target_ord = -1;
                                    for (const auto& fp : cands) {
                                        if (!std::filesystem::is_regular_file(fp, fec)) continue;
                                        std::ifstream in(fp, std::ios::binary);
                                        if (!in) continue;
                                        std::string ln;
                                        bool in_sub = false;
                                        int32_t k = 0;
                                        int32_t cnt = 0;
                                        while (std::getline(in, ln)) {
                                            ++k;
                                            if (!ln.empty() && ln.back() == '\r') ln.pop_back();
                                            std::string_view sv(ln);
                                            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
                                            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) sv.remove_suffix(1);
                                            if (sv.rfind(".子程序", 0) == 0) {
                                                in_sub = sv.find(sub_n) != std::string_view::npos;
                                                continue;
                                            }
                                            if (in_sub) {
                                                if (!sv.empty() && sv.front() != '.' && sv.front() != '\'' && sv.front() != '/') ++cnt;
                                                if (k == src_line) { target_ord = cnt; break; }
                                            }
                                        }
                                        if (target_ord > 0) break;
                                    }
                                    if (target_ord > 0) {
                                        int32_t cnt = 0;
                                        for (int32_t r = sub_row + 1; r < rc_ed; ++r) {
                                            if (algui_code_editor_row_decl_kind(tab.editor, r) == ALGUI_CODE_DECL_SUB) break;
                                            if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_NONE) continue;
                                            const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                                            if (!t) continue;
                                            std::string_view tv(t);
                                            while (!tv.empty() && (tv.front() == ' ' || tv.front() == '\t')) tv.remove_prefix(1);
                                            if (tv.empty()) continue;
                                            if (++cnt == target_ord) { mapped_row = r; break; }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                if (mapped_row >= 0) {
                    d.handler_id = 0;
                    d.target_kind = core::BuildDiagTargetKind::None;
                    d.file = title;
                    d.line = mapped_row + 1;
                    sync_diag_message_editor_line(d.message, d.line);
                } else {
                    int n_stmt = 0;
                    const size_t sp = d.message.find("第 ");
                    if (sp != std::string::npos) {
                        n_stmt = std::atoi(d.message.c_str() + sp + std::strlen("第 "));
                    }
                    if (n_stmt <= 0) n_stmt = 1;
                    for (const auto& h : tdoc.raw.program.handlers) {
                        if (h.name != sub_n) continue;
                        if (const auto* a = tdoc.raw.program.FindAssembly(h.assembly)) {
                            if (!asm_n.empty() && a->name != asm_n) continue;
                        }
                        const int32_t ord_row = resolve_statement_ordinal_editor_row(
                            app, tab, h, n_stmt, false, nullptr);
                        if (ord_row >= 0) { mapped_row = ord_row; break; }
                        auto disp = eobjparse::program::DecodeHandlerCode(h.code, tdoc.raw.Charset());
                        const auto stmts = std::move(disp.statements);
                        uint32_t off = 0;
                        if (!stmts.empty()) {
                            const size_t idx = static_cast<size_t>(
                                std::min<int32_t>(n_stmt - 1, static_cast<int32_t>(stmts.size()) - 1));
                            off = stmts[idx].offset;
                        }
                        const auto srows = core::collect_handler_statement_rows(h, tdoc.raw.Charset());
                        int32_t sidx = -1;
                        for (size_t i = 0; i < srows.size(); ++i) {
                            if (srows[i].offset == off) { sidx = static_cast<int32_t>(i); break; }
                            if (srows[i].offset <= off) sidx = static_cast<int32_t>(i);
                        }
                        if (sidx < 0) sidx = 0;
                        const int32_t rc_ed2 = algui_code_editor_row_count(tab.editor);
                        int32_t sub_row2 = -1;
                        for (int32_t r = 0; r < rc_ed2; ++r) {
                            if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_SUB) continue;
                            const char* nm = algui_code_editor_cell_text(tab.editor, r, 0);
                            if (!nm) continue;
                            std::string_view nv(nm);
                            if (nv == sub_n || (nv.size() > sub_n.size() && nv.rfind(sub_n, 0) == 0 &&
                                (nv[sub_n.size()] == ',' || nv.compare(sub_n.size(), 3, "，") == 0))) {
                                sub_row2 = r;
                                break;
                            }
                        }
                        if (sub_row2 >= 0) {
                            int32_t cnt = 0;
                            for (int32_t r = sub_row2 + 1; r < rc_ed2; ++r) {
                                if (algui_code_editor_row_decl_kind(tab.editor, r) == ALGUI_CODE_DECL_SUB) break;
                                if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_NONE) continue;
                                const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                                if (!t) continue;
                                std::string_view tv(t);
                                while (!tv.empty() && (tv.front() == ' ' || tv.front() == '\t')) tv.remove_prefix(1);
                                if (tv.empty()) continue;
                                if (cnt == sidx) { mapped_row = r; break; }
                                ++cnt;
                            }
                        }
                        break;
                    }
                    if (mapped_row >= 0) {
                        d.handler_id = 0;
                        d.target_kind = core::BuildDiagTargetKind::None;
                        d.file = title;
                        d.line = mapped_row + 1;
                        sync_diag_message_editor_line(d.message, d.line);
                    }
                }
            }
        }
        // 最终防线：未归属当前页签（如 file 指向其他程序集或声明表）的整工程诊断不得泄漏入本页
        if (!d.file.empty() &&
            !diag_file_matches_doc_title(d.file, title) &&
            (tab_asm_name.empty() || !diag_file_matches_doc_title(d.file, tab_asm_name))) {
            continue;
        }
        push_diag(std::move(d));
    }
}

} // namespace

void apply_live_easycl_lines_to_tab(IdeApp& app, const DocTabInfo& tab,
                                    const core::IdeProjectDoc& tdoc,
                                    const std::string& project_path,
                                    const std::vector<std::string>& raw_lines) {
    std::vector<core::BuildDiagnostic> merged;
    parse_and_merge_easycl_lines(app, tab, tdoc, project_path, raw_lines, merged);
    apply_tab_compile_diagnostics(app, tab, std::move(merged));
}

namespace {

struct LiveCheckUiPayload {
    std::weak_ptr<IdeApp::LiveCheckWorker> worker;
    uint64_t                               gen = 0;
    alg_widget                             editor = 0;
    uint32_t                               asm_id = 0;
    std::string                            project_path;
    std::string                            src;
    core::CodeCommitResult                 commit_res;
    core::IdeProjectDoc                    tdoc;
    std::vector<std::string>               raw_lines;
};

void ALG_CALL apply_live_check_result_on_ui(void* u) {
    auto* payload = static_cast<LiveCheckUiPayload*>(u);
    if (!payload) return;
    auto w = payload->worker.lock();
    if (!w || !w->alive.load(std::memory_order_acquire) || !w->app) return;
    IdeApp& app = *w->app;
    if (!app.project_doc.loaded || app.safe_view_only || app.debug_readonly) return;
    {
        std::lock_guard<std::mutex> lk(w->mtx);
        auto it = w->latest_gen.find(payload->editor);
        if (it == w->latest_gen.end() || it->second != payload->gen) return;
    }
    const DocTabInfo* tab = find_doc_tab_for_editor(app, payload->editor);
    if (!tab || tab->kind != DocTabInfo::Kind::Code || !tab->editor) return;
    if (tab->asm_index < 0 ||
        static_cast<size_t>(tab->asm_index) >= app.project_doc.raw.program.assemblies.size()) {
        return;
    }
    if (app.project_doc.raw.program.assemblies[static_cast<size_t>(tab->asm_index)].id != payload->asm_id) {
        return;
    }
    std::vector<core::BuildDiagnostic> merged;
    collect_commit_diagnostics_for_tab(app, *tab, payload->src, payload->commit_res, merged);
    parse_and_merge_easycl_lines(app, *tab, payload->tdoc, payload->project_path, payload->raw_lines, merged);
    apply_tab_compile_diagnostics(app, *tab, std::move(merged));
}

void ALG_CALL release_live_check_payload(void* u) {
    delete static_cast<LiveCheckUiPayload*>(u);
}

std::shared_ptr<IdeApp::LiveCheckWorker> ensure_live_check_worker(IdeApp& app) {
    if (app.live_check_worker) return app.live_check_worker;
    auto w = std::make_shared<IdeApp::LiveCheckWorker>();
    w->app = &app;
    w->engine = app.engine;
    std::weak_ptr<IdeApp::LiveCheckWorker> weak_w = w;
    w->thread = std::thread([raw = w.get(), weak_w]() {
        static std::atomic<uint64_t> s_live_seq{0};
        for (;;) {
            IdeApp::LiveCheckWorker::Job job;
            {
                std::unique_lock<std::mutex> lk(raw->mtx);
                raw->cv.wait(lk, [&] { return raw->stop || !raw->order.empty(); });
                if (raw->stop) break;
                const alg_widget ed = raw->order.front();
                raw->order.erase(raw->order.begin());
                auto it = raw->queued.find(ed);
                if (it == raw->queued.end()) continue;
                job = std::move(it->second);
                raw->queued.erase(it);
                auto git = raw->latest_gen.find(ed);
                if (git != raw->latest_gen.end() && job.gen < git->second) continue;
            }

            core::CodeCommitResult commit_res;
            if (job.asm_index >= 0 &&
                static_cast<size_t>(job.asm_index) < job.tdoc.raw.program.assemblies.size()) {
                (void)core::commit_assembly_source(job.tdoc.raw, static_cast<size_t>(job.asm_index),
                                                   job.src, job.sdk, commit_res,
                                                   core::StatementPolicy::PreservePending);
            }

            {
                std::lock_guard<std::mutex> lk(raw->mtx);
                if (raw->stop) break;
                auto git = raw->latest_gen.find(job.editor);
                if (git != raw->latest_gen.end() && job.gen < git->second) continue;
            }

            std::vector<std::string> raw_lines;
            if (!job.easycl.empty()) {
                std::error_code ec;
                const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path(ec) / "easylens_live_check";
                if (!ec) std::filesystem::create_directories(tmp_dir, ec);
                if (!ec) {
                    const uint64_t seq = ++s_live_seq;
                    const auto stamp = static_cast<uint64_t>(
                        std::chrono::steady_clock::now().time_since_epoch().count());
                    const std::filesystem::path snap_path =
                        tmp_dir / ("live_" + std::to_string(seq) + "_" + std::to_string(stamp & 0xFFFFu) + ".e");
                    const std::string snap_utf8 = core::fs_path_to_utf8(snap_path);
                    bool written = false;
                    {
                        const auto bytes = eobjparse::WriteProjectBytes(job.tdoc.raw);
                        std::ofstream ofs(snap_path, std::ios::binary | std::ios::trunc);
                        if (ofs) {
                            ofs.write(reinterpret_cast<const char*>(bytes.data()),
                                      static_cast<std::streamsize>(bytes.size()));
                            written = static_cast<bool>(ofs);
                        }
                    }
                    if (written) {
                        std::vector<std::string> args = {"check", snap_utf8};
                        if (!job.project_path.empty()) {
                            args.push_back("--source-origin");
                            args.push_back(job.project_path);
                        }
                        if (!job.toolchain.empty()) {
                            args.push_back("--toolchain");
                            args.push_back(job.toolchain);
                        }
                        args.push_back(job.check_dead_loop ? "--check-dead-loop" : "--no-check-dead-loop");
                        int32_t exit_code = -1;
                        (void)ec::platform::run_process_capture(
                            job.easycl, args, "",
                            [&](const std::string& line) { raw_lines.push_back(line); },
                            exit_code);
                    }
                    std::filesystem::remove(snap_path, ec);
                }
            }

            {
                std::lock_guard<std::mutex> lk(raw->mtx);
                if (raw->stop) break;
                auto git = raw->latest_gen.find(job.editor);
                if (git != raw->latest_gen.end() && job.gen < git->second) continue;
            }
            if (!raw->alive.load(std::memory_order_acquire) || !raw->engine) continue;

            auto* payload = new LiveCheckUiPayload();
            payload->worker = weak_w;
            payload->gen = job.gen;
            payload->editor = job.editor;
            payload->asm_id = job.asm_id;
            payload->project_path = std::move(job.project_path);
            payload->src = std::move(job.src);
            payload->commit_res = std::move(commit_res);
            payload->tdoc = std::move(job.tdoc);
            payload->raw_lines = std::move(raw_lines);
            if (!alg_engine_post_ex(raw->engine, &apply_live_check_result_on_ui, payload,
                                    &release_live_check_payload)) {
                delete payload;
            }
        }
    });
    app.live_check_worker = w;
    return w;
}

void ALG_CALL live_check_debounce_timer_cb(alg_engine, alg_timer, void* user) {
    auto* app = static_cast<IdeApp*>(user);
    if (!app || !app->live_check_worker) return;
    auto w = app->live_check_worker;
    w->debounce_timer = 0;
    if (!w->alive.load(std::memory_order_acquire)) return;
    if (!app->project_doc.loaded || app->safe_view_only || app->debug_readonly) {
        w->pending_debounce.clear();
        return;
    }

    auto pending = std::move(w->pending_debounce);
    w->pending_debounce.clear();
    if (pending.empty()) return;

    const std::string easycl = core::resolve_easycl_path();
    const std::string toolchain = easycl.empty() ? std::string{} : core::resolve_toolchain_root(easycl);
    const std::string proj_name = app->project_doc.raw.userInfo.programName.empty()
        ? "当前工程" : app->project_doc.raw.userInfo.programName;

    bool queued_any = false;
    for (const auto& [ed, gen] : pending) {
        const DocTabInfo* tab = find_doc_tab_for_editor(*app, ed);
        if (!tab || tab->kind != DocTabInfo::Kind::Code || !tab->editor) continue;
        if (!is_assembly_code_tab(*app, tab->editor)) continue;
        if (tab->asm_index < 0 ||
            static_cast<size_t>(tab->asm_index) >= app->project_doc.raw.program.assemblies.size()) {
            continue;
        }
        IdeApp::LiveCheckWorker::Job job;
        job.gen = gen;
        job.editor = ed;
        job.asm_id = app->project_doc.raw.program.assemblies[static_cast<size_t>(tab->asm_index)].id;
        job.asm_index = tab->asm_index;
        job.title = tab->title;
        job.proj_name = proj_name;
        job.project_path = app->project_doc.path_utf8;
        job.easycl = easycl;
        job.toolchain = toolchain;
        job.check_dead_loop = app->general_settings.check_dead_loop;
        job.src = export_code_editor_source_utf8(tab->editor);
        job.sdk = app->sdk_meta;
        job.tdoc = app->project_doc;

        {
            std::lock_guard<std::mutex> lk(w->mtx);
            if (w->stop) return;
            auto git = w->latest_gen.find(ed);
            if (git != w->latest_gen.end() && gen < git->second) continue;
            const bool existed = (w->queued.find(ed) != w->queued.end());
            w->queued[ed] = std::move(job);
            if (!existed) w->order.push_back(ed);
            queued_any = true;
        }
    }
    if (queued_any) w->cv.notify_one();
}

} // namespace

void stop_async_live_check(IdeApp& app) {
    auto w = std::move(app.live_check_worker);
    if (!w) return;
    w->alive.store(false, std::memory_order_release);
    if (w->debounce_timer && app.engine) {
        alg_timer_cancel(app.engine, w->debounce_timer);
        w->debounce_timer = 0;
    }
    w->pending_debounce.clear();
    {
        std::lock_guard<std::mutex> lk(w->mtx);
        w->stop = true;
        w->queued.clear();
        w->order.clear();
    }
    w->cv.notify_all();
    if (w->thread.joinable()) w->thread.join();
}

bool refresh_code_tab_compile_diagnostics(IdeApp& app, const DocTabInfo& tab) {
    if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) return false;
    if (!app.project_doc.loaded || app.safe_view_only || app.debug_readonly) return false;
    if (tab.asm_index < 0 ||
        static_cast<size_t>(tab.asm_index) >= app.project_doc.raw.program.assemblies.size()) return false;
    if (!is_assembly_code_tab(app, tab.editor)) return false;

    // 交互态一律交由 180ms 防抖单后台线程执行 commit_assembly_source + easycl check，
    // UI 线程零深拷贝、零同步编译阻塞；无头自检模式保留轻量同步检查。
    if (!app.suppress_mru_persist && app.engine) {
        auto w = ensure_live_check_worker(app);
        uint64_t gen = 0;
        {
            std::lock_guard<std::mutex> lk(w->mtx);
            gen = ++w->latest_gen[tab.editor];
        }
        w->pending_debounce[tab.editor] = gen;
        if (w->debounce_timer) {
            alg_timer_cancel(app.engine, w->debounce_timer);
            w->debounce_timer = 0;
        }
        w->debounce_timer = alg_timer_start(app.engine, 180, 0, &live_check_debounce_timer_cb, &app);
        return true;
    }

    const std::string src = export_code_editor_source_utf8(tab.editor);
    eobjparse::Project temp = app.project_doc.raw;
    core::CodeCommitResult commit_res;
    (void)core::commit_assembly_source(temp, static_cast<size_t>(tab.asm_index), src, app.sdk_meta,
                                       commit_res, core::StatementPolicy::PreservePending);
    std::vector<core::BuildDiagnostic> commit_diags;
    collect_commit_diagnostics_for_tab(app, tab, src, commit_res, commit_diags);
    apply_tab_compile_diagnostics(app, tab, std::move(commit_diags));
    return true;
}

void revalidate_all_code_tabs(IdeApp& app) {
    bool any = false;
    for (const auto& tab : app.doc_list) {
        if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
        if (!is_assembly_code_tab(app, tab.editor)) continue;
        (void)revalidate_code_tab(app, tab);
        any = true;
    }
    if (any) rebuild_error_list(app);
}

namespace {

struct PendingSymbolRename {
    alg_widget  editor = 0;
    int32_t     row = -1;
    int32_t     col = -1;
    int32_t     decl_kind = ALGUI_CODE_DECL_NONE;
    std::string old_name;
    std::string enclosing_sub;
};

PendingSymbolRename s_pending_symbol_rename;
bool                s_symbol_rename_busy = false;

bool map_decl_kind_to_rename_kind(int32_t dk, core::SymbolRenameKind& out) noexcept {
    switch (dk) {
        case ALGUI_CODE_DECL_SUB:          out = core::SymbolRenameKind::Subroutine;  return true;
        case ALGUI_CODE_DECL_PARAM:        out = core::SymbolRenameKind::Param;       return true;
        case ALGUI_CODE_DECL_LOCAL:        out = core::SymbolRenameKind::LocalVar;    return true;
        case ALGUI_CODE_DECL_ASSEMBLY_VAR: out = core::SymbolRenameKind::AssemblyVar; return true;
        case ALGUI_CODE_DECL_GLOBAL:       out = core::SymbolRenameKind::GlobalVar;   return true;
        case ALGUI_CODE_DECL_DLL_CMD:      out = core::SymbolRenameKind::DllCommand;  return true;
        case ALGUI_CODE_DECL_CONSTANT:
        case ALGUI_CODE_DECL_RESOURCE:     out = core::SymbolRenameKind::Constant;    return true;
        case ALGUI_CODE_DECL_DATA_TYPE:
        case ALGUI_CODE_DECL_CLASS:        out = core::SymbolRenameKind::DataType;    return true;
        default:                           return false;
    }
}

bool rename_collides_in_editor_scope(alg_widget ed, int32_t edited_row, int32_t decl_kind,
                                     std::string_view new_name) {
    const int32_t rc = algui_code_editor_row_count(ed);
    if (decl_kind == ALGUI_CODE_DECL_PARAM || decl_kind == ALGUI_CODE_DECL_LOCAL) {
        int32_t sub_start = edited_row;
        while (sub_start > 0 && algui_code_editor_row_decl_kind(ed, sub_start) != ALGUI_CODE_DECL_SUB) {
            --sub_start;
        }
        int32_t sub_end = edited_row + 1;
        while (sub_end < rc && algui_code_editor_row_decl_kind(ed, sub_end) != ALGUI_CODE_DECL_SUB) {
            ++sub_end;
        }
        for (int32_t r = sub_start + 1; r < sub_end; ++r) {
            if (r == edited_row) continue;
            const int32_t rk = algui_code_editor_row_decl_kind(ed, r);
            if (rk != ALGUI_CODE_DECL_PARAM && rk != ALGUI_CODE_DECL_LOCAL) continue;
            const char* t = algui_code_editor_cell_text(ed, r, 0);
            if (t && core::rename_ident_equals(core::trim_ascii_sv(t), new_name)) return true;
        }
        return false;
    }
    if (decl_kind == ALGUI_CODE_DECL_CLASS) return false;
    for (int32_t r = 0; r < rc; ++r) {
        if (r == edited_row) continue;
        const int32_t rk = algui_code_editor_row_decl_kind(ed, r);
        const bool same_group = (rk == decl_kind) ||
            ((decl_kind == ALGUI_CODE_DECL_CONSTANT || decl_kind == ALGUI_CODE_DECL_RESOURCE) &&
             (rk == ALGUI_CODE_DECL_CONSTANT || rk == ALGUI_CODE_DECL_RESOURCE));
        if (!same_group) continue;
        const char* t = algui_code_editor_cell_text(ed, r, 0);
        if (t && core::rename_ident_equals(core::trim_ascii_sv(t), new_name)) return true;
    }
    return false;
}

bool replace_editor_source_preserving_marks(alg_widget target_ed, const std::string& next_src) {
    const int32_t old_rc = algui_code_editor_row_count(target_ed);
    std::vector<uint32_t> saved_flags(static_cast<size_t>(std::max(0, old_rc)), 0u);
    for (int32_t r = 0; r < old_rc; ++r) {
        saved_flags[static_cast<size_t>(r)] = algui_code_editor_row_flags(target_ed, r);
    }
    int32_t err_ln = 0;
    if (!algui_code_editor_replace_source_undoable(target_ed, next_src.c_str(), &err_ln)) {
        return false;
    }
    const int32_t new_rc = algui_code_editor_row_count(target_ed);
    const int32_t n = std::min(old_rc, new_rc);
    for (int32_t r = 0; r < n; ++r) {
        if (saved_flags[static_cast<size_t>(r)] != 0u) {
            algui_code_editor_set_row_flags(target_ed, r, saved_flags[static_cast<size_t>(r)]);
        }
    }
    return true;
}

// 声明名称变更后，按易语言作用域与局部遮蔽规则自动同步所有打开页签及工程未打开程序集中的符号引用。
// 将声明表代码页（数据类型/全局变量/DLL命令/常量/资源）当前源码立即提交到内存工程模型。
bool live_commit_decl_table_to_raw(IdeApp& app, const std::string& key, alg_widget ed,
                                   bool mark_dirty) {
    if (!ed || !app.has_loaded_project) return false;
    if (key != "code:datatypes" && key != "code:globals" && key != "code:dll" &&
        key != "code:constants" && key != "code:resources") {
        return false;
    }
    const std::string src = export_code_editor_utf8(ed);
    core::CodeCommitResult cr;
    bool committed = false;
    if (key == "code:datatypes") {
        committed = core::commit_datatypes_source(app.project_doc.raw, src, app.sdk_meta, cr);
    } else if (key == "code:globals") {
        committed = core::commit_globals_source(app.project_doc.raw, src, app.sdk_meta, cr);
    } else if (key == "code:dll") {
        committed = core::commit_dll_commands_source(app.project_doc.raw, src, app.sdk_meta, cr);
    } else if (key == "code:constants") {
        committed = core::commit_constants_source(
            app.project_doc.raw, edk::ids::ResourceKind::Constant, src, cr, &app.sdk_meta);
    } else if (key == "code:resources") {
        committed = core::commit_resources_source(app.project_doc.raw, src, cr);
    }
    if (committed && cr.ok) {
        if (mark_dirty) app.project_doc.dirty = true;
        return true;
    }
    return false;
}

std::string synchronize_renamed_assembly(IdeApp& app, alg_widget owner_ed,
                                        const PendingSymbolRename& pending,
                                        const std::string& new_name) {
    if (pending.old_name.empty() || new_name.empty() || pending.old_name == new_name) return {};
    if (!core::is_valid_rename_identifier(pending.old_name) ||
        !core::is_valid_rename_identifier(new_name)) {
        return {};
    }
    const DocTabInfo* owner_tab = find_doc_tab_for_editor(app, owner_ed);
    if (!owner_tab || owner_tab->asm_index < 0) return {};
    const size_t ai = static_cast<size_t>(owner_tab->asm_index);
    if (ai >= app.project_doc.raw.program.assemblies.size()) return {};
    auto& asms = app.project_doc.raw.program.assemblies;
    if (!core::rename_ident_equals(asms[ai].name, pending.old_name)) return {};
    for (size_t i = 0; i < asms.size(); ++i) {
        if (i == ai) continue;
        if (core::rename_ident_equals(asms[i].name, new_name)) return {};
    }
    asms[ai].name = new_name;
    app.project_doc.dirty = true;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].editor == owner_ed) {
            app.doc_list[i].title = new_name;
            sync_doc_tab_dirty_ui(app, i);
            break;
        }
    }
    refresh_locate_toolbar(app);
    populate_program_tree(app);
    return "已重命名程序集「" + pending.old_name + "」→「" + new_name + "」";
}

std::string synchronize_renamed_symbol(IdeApp& app, alg_widget owner_ed,
                                       const PendingSymbolRename& pending,
                                       const std::string& new_name) {
    core::SymbolRenameKind rkind = core::SymbolRenameKind::Subroutine;
    if (!map_decl_kind_to_rename_kind(pending.decl_kind, rkind)) return {};
    if (pending.old_name.empty() || new_name.empty() || pending.old_name == new_name) return {};
    if (!core::is_valid_rename_identifier(pending.old_name) ||
        !core::is_valid_rename_identifier(new_name)) {
        return {};
    }
    if (rename_collides_in_editor_scope(owner_ed, pending.row, pending.decl_kind, new_name)) {
        return {};
    }

    const DocTabInfo* owner_tab = find_doc_tab_for_editor(app, owner_ed);
    uint32_t owner_asm_id = 0u;
    std::string owner_asm_name;
    bool owner_is_class = false;
    if (owner_tab && owner_tab->asm_index >= 0 &&
        static_cast<size_t>(owner_tab->asm_index) < app.project_doc.raw.program.assemblies.size()) {
        const auto& a = app.project_doc.raw.program.assemblies[static_cast<size_t>(owner_tab->asm_index)];
        owner_asm_id = a.id;
        owner_asm_name = a.name;
        owner_is_class = a.IsClass();
    } else if (algui_code_editor_row_count(owner_ed) > 0) {
        const int32_t k0 = algui_code_editor_row_decl_kind(owner_ed, 0);
        if (k0 == ALGUI_CODE_DECL_CLASS || k0 == ALGUI_CODE_DECL_ASSEMBLY) {
            owner_is_class = (k0 == ALGUI_CODE_DECL_CLASS);
            if (const char* t = algui_code_editor_cell_text(owner_ed, 0, 0)) {
                owner_asm_name = std::string(core::trim_ascii_sv(t));
            }
        }
    }

    core::SymbolRenameRequest req;
    req.kind = rkind;
    req.old_name = pending.old_name;
    req.new_name = new_name;
    req.owner_assembly = owner_asm_name;
    req.owner_is_class = owner_is_class;
    req.enclosing_sub = pending.enclosing_sub;

    const bool cross_assembly =
        (rkind == core::SymbolRenameKind::Subroutine && !owner_is_class) ||
        rkind == core::SymbolRenameKind::GlobalVar ||
        rkind == core::SymbolRenameKind::DllCommand ||
        rkind == core::SymbolRenameKind::Constant ||
        rkind == core::SymbolRenameKind::DataType;

    struct BusyGuard {
        bool& flag;
        explicit BusyGuard(bool& f) : flag(f) { flag = true; }
        ~BusyGuard() { flag = false; }
    } guard(s_symbol_rename_busy);

    int32_t total_refs = 0;
    int32_t touched_docs = 0;
    bool raw_decl_renamed = false;

    // 1. 同步更新内存工程模型中的声明名称（保留原 ID，所有已编译未打开程序集的字节码引用立即生效）。
    if (app.project_doc.loaded) {
        if (rkind == core::SymbolRenameKind::Subroutine && owner_asm_id != 0u) {
            for (auto& h : app.project_doc.raw.program.handlers) {
                if (h.assembly == owner_asm_id && core::rename_ident_equals(h.name, req.old_name)) {
                    h.name = new_name;
                    raw_decl_renamed = true;
                    break;
                }
            }
        } else if (rkind == core::SymbolRenameKind::GlobalVar) {
            for (auto& g : app.project_doc.raw.program.globals) {
                if (core::rename_ident_equals(g.name, req.old_name)) {
                    g.name = new_name;
                    raw_decl_renamed = true;
                    break;
                }
            }
        } else if (rkind == core::SymbolRenameKind::DllCommand) {
            for (auto& d : app.project_doc.raw.program.dllCommands) {
                if (core::rename_ident_equals(d.name, req.old_name)) {
                    d.name = new_name;
                    raw_decl_renamed = true;
                    break;
                }
            }
        } else if (rkind == core::SymbolRenameKind::Constant) {
            for (auto& c : app.project_doc.raw.resource.constants) {
                if (core::rename_ident_equals(c.name, req.old_name)) {
                    c.name = new_name;
                    raw_decl_renamed = true;
                    break;
                }
            }
        } else if (rkind == core::SymbolRenameKind::DataType) {
            if (pending.decl_kind == ALGUI_CODE_DECL_DATA_TYPE) {
                for (auto& dt : app.project_doc.raw.program.dataTypes) {
                    if (core::rename_ident_equals(dt.name, req.old_name)) {
                        dt.name = new_name;
                        raw_decl_renamed = true;
                        break;
                    }
                }
            } else if (pending.decl_kind == ALGUI_CODE_DECL_CLASS && owner_asm_id != 0u) {
                for (auto& a : app.project_doc.raw.program.assemblies) {
                    if (a.id == owner_asm_id && core::rename_ident_equals(a.name, req.old_name)) {
                        a.name = new_name;
                        raw_decl_renamed = true;
                        break;
                    }
                }
            }
        }
        if (raw_decl_renamed) {
            app.project_doc.dirty = true;
        }
    }

    // 2. 更新所有已打开的代码页（当前页 + 其他打开页签）
    std::unordered_set<size_t> open_asm_indices;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        auto& d = app.doc_list[i];
        if (d.kind != DocTabInfo::Kind::Code || !d.editor) continue;
        if (d.asm_index >= 0) {
            open_asm_indices.insert(static_cast<size_t>(d.asm_index));
        }
        const bool is_owner = (d.editor == owner_ed);
        if (!is_owner && !cross_assembly) continue;

        if (d.asm_index >= 0) {
            const std::string src = export_code_editor_utf8(d.editor);
            const auto r = core::rename_symbol_in_assembly_source(src, req, is_owner);
            if (r.changed && r.replacements > 0 &&
                replace_editor_source_preserving_marks(d.editor, r.source_utf8)) {
                mark_code_editor_unsaved(app, d.editor);
                total_refs += r.replacements;
                ++touched_docs;
            }
        } else if (rkind == core::SymbolRenameKind::DataType &&
                   (d.key == "code:globals" || d.key == "code:datatypes" || d.key == "code:dll")) {
            const std::string src = export_code_editor_utf8(d.editor);
            const auto r = core::rename_type_in_decl_table_source(src, req.old_name, req.new_name);
            if (r.changed && r.replacements > 0 &&
                replace_editor_source_preserving_marks(d.editor, r.source_utf8)) {
                mark_code_editor_unsaved(app, d.editor);
                if (!is_owner) {
                    (void)live_commit_decl_table_to_raw(app, d.key, d.editor, true);
                }
                total_refs += r.replacements;
                ++touched_docs;
            }
        }
    }

    // 3. 对尚未打开的惰性 e26 程序集或含待预编译语句(0x6A)的程序集，按词法同步替换后写回
    if (cross_assembly && app.project_doc.loaded) {
        const auto& asms = app.project_doc.raw.program.assemblies;
        for (size_t ai = 0; ai < asms.size(); ++ai) {
            if (open_asm_indices.count(ai) > 0u) continue;
            const uint32_t asm_id = asms[ai].id;
            const bool deferred = core::is_deferred_ez_assembly(app.project_doc.path_utf8, asm_id);
            bool has_pending = deferred;
            if (!has_pending) {
                for (const auto& h : app.project_doc.raw.program.handlers) {
                    if (h.assembly == asm_id && core::count_pending_statements(h) > 0u) {
                        has_pending = true;
                        break;
                    }
                }
            }
            if (!has_pending) continue;

            const std::string asm_src = ec::core::format_assembly_source(app.project_doc.raw, ai, &app.sdk_meta);
            const auto r = core::rename_symbol_in_assembly_source(asm_src, req, /*is_owner_assembly=*/false);
            if (r.changed && r.replacements > 0) {
                core::CodeCommitResult cres;
                const bool committed = core::commit_assembly_source(
                    app.project_doc.raw, ai, r.source_utf8, app.sdk_meta, cres,
                    core::StatementPolicy::PreservePending);
                if (committed && cres.ok && deferred) {
                    core::clear_deferred_ez_assembly(app.project_doc.path_utf8, asm_id);
                }
                app.project_doc.dirty = true;
                total_refs += r.replacements;
                ++touched_docs;
            }
        }
    }

    // 4. 刷新导航栏、程序树与全局高亮词表
    if (pending.decl_kind == ALGUI_CODE_DECL_CLASS && owner_tab) {
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].editor == owner_ed) {
                app.doc_list[i].title = new_name;
                sync_doc_tab_dirty_ui(app, i);
                break;
            }
        }
    }
    if (pending.decl_kind == ALGUI_CODE_DECL_SUB || pending.decl_kind == ALGUI_CODE_DECL_CLASS) {
        refresh_locate_toolbar(app);
    }
    if (raw_decl_renamed) {
        populate_program_tree(app);
        sync_global_word_list(app);
    }

    if (total_refs > 0) {
        std::string msg = "已同步重命名符号「" + pending.old_name + "」→「" + new_name +
                          "」（更新 " + std::to_string(total_refs) + " 处引用";
        if (touched_docs > 1) {
            msg += "，涉及 " + std::to_string(touched_docs) + " 个代码页";
        }
        msg += "）";
        log_out(app, ALG_CONSOLE_INFO, msg);
        return msg;
    }
    return {};
}

} // namespace

std::string synchronize_renamed_form_unit(IdeApp& app, size_t form_idx, uint32_t unit_id,
                                          const std::string& old_name, const std::string& new_name) {
    if (!app.project_doc.loaded || app.safe_view_only || app.debug_readonly) return {};
    if (old_name.empty() || new_name.empty() || old_name == new_name) return {};
    if (!core::is_valid_rename_identifier(old_name) || !core::is_valid_rename_identifier(new_name)) return {};

    auto& raw = app.project_doc.raw;
    if (form_idx >= raw.resource.forms.size()) return {};
    auto& form = raw.resource.forms[form_idx];
    const std::string form_name = form.name;

    // 同步内存工程中的组件名称（即使设计器尚未 flush 也能保证与已保存项一致）
    for (auto& u : form.units) {
        if ((unit_id != 0u && u.id == unit_id) || (unit_id == 0u && core::rename_ident_equals(u.name, old_name))) {
            u.name = new_name;
            break;
        }
    }

    const size_t win_asm_idx = core::assembly_index_for_form(raw, form);
    const uint32_t win_asm_id =
        (win_asm_idx < raw.program.assemblies.size()) ? raw.program.assemblies[win_asm_idx].id : 0u;
    const std::string win_asm_name =
        (win_asm_idx < raw.program.assemblies.size()) ? raw.program.assemblies[win_asm_idx].name : std::string{};

    struct BusyGuard {
        bool& flag;
        explicit BusyGuard(bool& f) : flag(f) { flag = true; }
        ~BusyGuard() { flag = false; }
    } guard(s_symbol_rename_busy);

    int32_t total_handlers = 0;
    int32_t total_refs = 0;
    int32_t touched_docs = 0;
    std::vector<std::pair<std::string, std::string>> renamed_handlers;
    auto record_handler_rename = [&](const std::string& oh, const std::string& nh) {
        for (const auto& [a, b] : renamed_handlers) {
            if (core::rename_ident_equals(a, oh)) return;
        }
        renamed_handlers.emplace_back(oh, nh);
    };

    // 1. 先同步已打开的所属窗口代码页（含尚未提交到 raw 的新生成事件子程序）
    std::unordered_set<size_t> open_asm_indices;
    bool owner_tab_open = false;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        auto& d = app.doc_list[i];
        if (d.kind != DocTabInfo::Kind::Code || !d.editor || d.asm_index < 0) continue;
        const auto ai = static_cast<size_t>(d.asm_index);
        open_asm_indices.insert(ai);
        if (ai != win_asm_idx) continue;
        owner_tab_open = true;

        const std::string src = export_code_editor_utf8(d.editor);
        const auto r = core::rename_form_unit_in_assembly_source(src, form_name, old_name, new_name, true);
        if (r.changed && replace_editor_source_preserving_marks(d.editor, r.source_utf8)) {
            mark_code_editor_unsaved(app, d.editor);
            total_handlers += r.event_handlers_renamed;
            total_refs += r.ref_replacements;
            ++touched_docs;
            for (const auto& [oh, nh] : r.renamed_handlers) record_handler_rename(oh, nh);
        }
    }

    // 2. 同步内存工程模型 raw.program.handlers 中的事件子程序名（覆盖未打开窗口代码页及已提交模型）
    if (win_asm_id != 0u) {
        const std::string old_prefix = "_" + old_name + "_";
        const std::string new_prefix = "_" + new_name + "_";
        auto raw_sub_exists = [&](std::string_view cand, uint32_t self_id) {
            for (const auto& other : raw.program.handlers) {
                if (other.assembly == win_asm_id && other.id != self_id &&
                    core::rename_ident_equals(other.name, cand)) {
                    return true;
                }
            }
            return false;
        };
        for (auto& h : raw.program.handlers) {
            if (h.assembly != win_asm_id) continue;
            if (h.name.size() > old_prefix.size() &&
                core::rename_ident_equals(std::string_view(h.name).substr(0, old_prefix.size()), old_prefix)) {
                const std::string target = new_prefix + h.name.substr(old_prefix.size());
                if (!raw_sub_exists(target, h.id)) {
                    const std::string old_h = h.name;
                    h.name = target;
                    record_handler_rename(old_h, target);
                    if (!owner_tab_open) ++total_handlers;
                }
            }
        }
    }

    // 3. 同步其余已打开的代码页中的跨窗体引用（窗口名.旧组件名）及对已改名事件子程序的调用
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        auto& d = app.doc_list[i];
        if (d.kind != DocTabInfo::Kind::Code || !d.editor || d.asm_index < 0) continue;
        if (static_cast<size_t>(d.asm_index) == win_asm_idx) continue;

        std::string cur = export_code_editor_utf8(d.editor);
        bool doc_changed = false;
        int32_t doc_refs = 0;
        const auto r = core::rename_form_unit_in_assembly_source(cur, form_name, old_name, new_name, false);
        if (r.changed) {
            cur = r.source_utf8;
            doc_changed = true;
            doc_refs += r.ref_replacements;
        }
        for (const auto& [oh, nh] : renamed_handlers) {
            core::SymbolRenameRequest sreq;
            sreq.kind = core::SymbolRenameKind::Subroutine;
            sreq.old_name = oh;
            sreq.new_name = nh;
            sreq.owner_assembly = win_asm_name;
            const auto sr = core::rename_symbol_in_assembly_source(cur, sreq, false);
            if (sr.changed && sr.replacements > 0) {
                cur = sr.source_utf8;
                doc_changed = true;
                doc_refs += sr.replacements;
            }
        }
        if (doc_changed && replace_editor_source_preserving_marks(d.editor, cur)) {
            mark_code_editor_unsaved(app, d.editor);
            total_refs += doc_refs;
            ++touched_docs;
        }
    }

    // 4. 同步未打开的惰性 e26 程序集或含待预编译语句(0x6A)的程序集
    const auto& asms = raw.program.assemblies;
    for (size_t ai = 0; ai < asms.size(); ++ai) {
        if (open_asm_indices.count(ai) > 0u) continue;
        const uint32_t asm_id = asms[ai].id;
        const bool deferred = core::is_deferred_ez_assembly(app.project_doc.path_utf8, asm_id);
        bool has_pending = deferred;
        if (!has_pending) {
            for (const auto& h : raw.program.handlers) {
                if (h.assembly == asm_id && core::count_pending_statements(h) > 0u) {
                    has_pending = true;
                    break;
                }
            }
        }
        if (!has_pending) continue;

        const bool is_owner = (ai == win_asm_idx);
        std::string cur = ec::core::format_assembly_source(raw, ai, &app.sdk_meta);
        bool asm_changed = false;
        int32_t asm_refs = 0;
        const auto r = core::rename_form_unit_in_assembly_source(cur, form_name, old_name, new_name, is_owner);
        if (r.changed) {
            cur = r.source_utf8;
            asm_changed = true;
            asm_refs += r.ref_replacements;
            if (is_owner) {
                for (const auto& [oh, nh] : r.renamed_handlers) record_handler_rename(oh, nh);
                if (total_handlers == 0) total_handlers += r.event_handlers_renamed;
            }
        }
        for (const auto& [oh, nh] : renamed_handlers) {
            core::SymbolRenameRequest sreq;
            sreq.kind = core::SymbolRenameKind::Subroutine;
            sreq.old_name = oh;
            sreq.new_name = nh;
            sreq.owner_assembly = win_asm_name;
            const auto sr = core::rename_symbol_in_assembly_source(cur, sreq, is_owner);
            if (sr.changed && sr.replacements > 0) {
                cur = sr.source_utf8;
                asm_changed = true;
                asm_refs += sr.replacements;
            }
        }
        if (asm_changed) {
            core::CodeCommitResult cres;
            const bool committed = core::commit_assembly_source(
                raw, ai, cur, app.sdk_meta, cres, core::StatementPolicy::PreservePending);
            if (committed && cres.ok && deferred) {
                core::clear_deferred_ez_assembly(app.project_doc.path_utf8, asm_id);
            }
            total_refs += asm_refs;
            ++touched_docs;
        }
    }

    app.project_doc.dirty = true;
    refresh_prop_event_combo(app);
    refresh_locate_toolbar(app);
    populate_program_tree(app);
    sync_global_word_list(app);

    if (total_handlers > 0 || total_refs > 0) {
        std::string msg = "已同步重命名组件「" + old_name + "」→「" + new_name + "」（";
        if (total_handlers > 0) {
            msg += "事件子程序 " + std::to_string(total_handlers) + " 个";
            if (total_refs > 0) msg += "，";
        }
        if (total_refs > 0) {
            msg += "引用 " + std::to_string(total_refs) + " 处";
        }
        if (touched_docs > 1) {
            msg += "，涉及 " + std::to_string(touched_docs) + " 个代码页";
        }
        msg += "）";
        log_out(app, ALG_CONSOLE_INFO, msg);
        return msg;
    }
    return {};
}

void configure_code_editor(IdeApp& app, alg_widget ce) {
    if (!ce) return;
    algui_code_editor_set_readonly(ce, app.debug_readonly || app.safe_view_only);
    algui::CodeEditor(ce)
        .show_grid(app.editor_settings.show_code_grid)
        .show_line_numbers(app.editor_settings.show_line_numbers)
        .show_folds(true)
        .show_gutter_marks(true);
    populate_krnln_syntax_words(ce, &app.sdk_meta, active_project_target_os(app));
    sync_global_word_list(app, ce);
    sync_defined_macro_words(app, ce);
    apply_code_editor_settings_to_widget(app, ce);

    app.intellisense.on_after_apply = [&app](alg_widget ed) {
        int32_t r = -1, c = -1;
        if (!algui_code_editor_active_cell(ed, &r, &c) || r < 0 || c < 0) return;
        const char* cur = read_editor_live_cell_text(app, ed, r, c);
        const int32_t cb = algui_code_editor_active_caret_byte(ed);
        refresh_editor_overlays(app, ed, r, c, cur ? cur : "", cb, false, /*update_intellisense=*/false);
    };

    app.intellisense.build_call_parens = [&app](alg_widget ed,
                                                std::string_view prefix,
                                                const core::CompletionCandidate& cand,
                                                int32_t& out_caret_rel) -> std::string {
        int32_t r = -1, c = -1;
        if (!ed || !algui_code_editor_active_cell(ed, &r, &c) || r < 0 || c != 0) return {};
        LiveCompletionScope scope;
        if (!prepare_live_completion_scope(app, ed, r, c, scope,
                                           false, false, /*require_statement_role=*/true)) {
            return {};
        }

        std::string_view p = prefix;
        while (!p.empty() && (p.back() == ' ' || p.back() == '\t')) p.remove_suffix(1);
        std::string callee;
        if (!p.empty() && (p.back() == '.' || p.ends_with("．"))) {
            // 成员调用 `recv.` + `方法`
            size_t start = p.size();
            while (start > 0) {
                const unsigned char ch = static_cast<unsigned char>(p[start - 1]);
                if (ch == ' ' || ch == '\t' || ch == '(' || ch == ',' || ch == '=' ||
                    ch == '+' || ch == '-' || ch == '*' || ch == '/') break;
                --start;
            }
            callee.assign(p.substr(start));
        }
        callee += cand.insert_text;

        std::string out = format_sdk_default_call_parens(scope.req, callee);
        if (!out.empty()) out_caret_rel = 2; // 光标落于首个参数槽位 `信息框 (|, 0, , )`
        return out;
    };

    algui_code_editor_on_draft(ce, [](alg_widget ed, int32_t row, int32_t col, const char* txt, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        sync_toolbar_state(a);
        a.last_caret_row = row;
        a.last_caret_col = col;
        const int32_t cb = algui_code_editor_active_caret_byte(ed);
        refresh_editor_overlays(a, ed, row, col, txt ? txt : "", cb, false, /*update_intellisense=*/true);
        a.skip_next_caret_overlay = true;
    }, &app);

    algui_code_editor_on_caret_change(ce, [](alg_widget ed, int32_t row, int32_t col,
                                             int32_t caret_byte, const char* txt, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        sync_toolbar_state(a);
        algui_code_active_param_info ap{};
        ap.struct_size = sizeof(ap);
        const bool in_param = (algui_code_editor_active_param_info(ed, &ap) != 0 && ap.row == row && ap.param_index >= 0);
        const int32_t cur_param_idx = in_param ? ap.param_index : -1;
        const bool cur_param_label = in_param && ap.label_hit != 0;
        const std::string_view cur_param_callee = in_param ? std::string_view(ap.callee_utf8) : std::string_view{};
        const bool entered_new_cell = (row != a.last_caret_row || col != a.last_caret_col ||
                                       cur_param_idx != a.last_caret_param_idx ||
                                       cur_param_label != a.last_caret_param_label ||
                                       cur_param_callee != a.last_caret_param_callee);
        a.last_caret_row = row;
        a.last_caret_col = col;
        a.last_caret_param_idx = cur_param_idx;
        a.last_caret_param_label = cur_param_label;
        a.last_caret_param_callee.assign(cur_param_callee.data(), cur_param_callee.size());

        const bool skip_dup = !entered_new_cell && a.skip_next_caret_overlay;
        a.skip_next_caret_overlay = false;
        if (skip_dup) {
            sync_statusbar_context_only(a);
            return;
        }

        // 点进类型/返回值/基类格但不打字时不主动弹补全（输入字符如 "平"/"pt" 才自动弹，空着想看按 Ctrl+Space）；
        // 点进布尔/枚举扩展属性的“属性值”格时自动弹出选项下拉（如 真/假），对齐火山属性表体验
        bool auto_attr_val = false;
        if (entered_new_cell) {
            a.intellisense.hide();
            // 语句行不可能是扩展属性值格，跳过整页导出与上下文检测
            if (algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_NONE) {
                LiveEditorContext cctx;
                detect_live_editor_context(ed, row, col, a.project_doc.raw, a.active_assembly(), cctx);
                if (cctx.role == core::CompletionCellRole::AttrValue && !cctx.attr_name.empty()) {
                    auto_attr_val = true;
                }
            }
        }
        refresh_editor_overlays(a, ed, row, col, txt ? txt : "", caret_byte,
                                auto_attr_val, auto_attr_val, false, auto_attr_val);
        // 提示页处于激活状态时：点击/切到函数或符号格自动在提示页刷新文档，无需按 F1
        if (ide_hint_pane_active(a)) {
            (void)show_context_help_at_cell(a, ed, row, col, caret_byte, /*activate_tab=*/false);
        }
        sync_statusbar_context_only(a);
    }, &app);

    algui_code_editor_on_key_code_preview(ce, [](alg_widget ed, int32_t key, int32_t key_code,
                                                 int32_t shift, int32_t ctrl, int32_t alt, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        // 拦截纯 Alt (ALG_KEY_MENU / VK_MENU)，避免旧版预编 libalgui.so 中 edit_box 将 Alt 误判为右键菜单键
        if (key == ALG_KEY_MENU) return 1;
        // 跨页智能粘贴（对齐原版 e.exe）：任意页签粘贴含 .全局变量 / .数据类型 / .DLL命令 / .常量 时自动归类写入对应声明表
        if (((!shift && ctrl && !alt && (key_code == 'V' || key_code == 'v')) ||
             (shift && !ctrl && !alt && key_code == 0x2D)) &&
            !a.debug_readonly && !a.safe_view_only) {
            if (try_smart_paste_in_editor(a, ed)) return 1;
        }
        // 空声明页（DLL / 自定义数据类型 / 全局变量 / 常量 / 资源）在第一行空行直接按 Enter -> 立即新建一条对应声明
        if (key == ALG_KEY_ENTER && !shift && !ctrl && !alt && !a.debug_readonly && !a.safe_view_only) {
            if (const DocTabInfo* tab = find_doc_tab_for_editor(a, ed);
                tab && tab->kind == DocTabInfo::Kind::Code &&
                (tab->key == "code:dll" || tab->key == "code:datatypes" ||
                 tab->key == "code:globals" || tab->key == "code:constants" ||
                 tab->key == "code:resources")) {
                int32_t ar = -1, ac = -1;
                if (algui_code_editor_row_count(ed) == 1 &&
                    algui_code_editor_active_cell(ed, &ar, &ac) && ar == 0 &&
                    algui_code_editor_row_decl_kind(ed, 0) == ALGUI_CODE_DECL_NONE) {
                    const char* cur_txt = read_editor_live_cell_text(a, ed, 0, 0);
                    if (core::trim_ascii_sv(cur_txt ? cur_txt : "").empty()) {
                        if (tab->key == "code:dll") insert_dll_cmd(a);
                        else if (tab->key == "code:datatypes") insert_datatype_cmd(a);
                        else if (tab->key == "code:globals") insert_global_var_cmd(a);
                        else if (tab->key == "code:constants") insert_constant_cmd(a);
                        else if (tab->key == "code:resources") insert_binary_resource_cmd(a, edk::ids::ResourceKind::Picture);
                        return 1;
                    }
                }
            }
        }
        // 资源表：选中某行按 Enter -> 在该行下方插入新资源（Ctrl+N 仍在末尾追加）
        if (key == ALG_KEY_ENTER && !shift && !ctrl && !alt && !a.debug_readonly && !a.safe_view_only) {
            if (const DocTabInfo* tab2 = find_doc_tab_for_editor(a, ed);
                tab2 && tab2->kind == DocTabInfo::Kind::Code && tab2->key == "code:resources") {
                int32_t ar = -1, ac = -1;
                if (algui_code_editor_active_cell(ed, &ar, &ac) && ar >= 0 &&
                    algui_code_editor_row_decl_kind(ed, ar) == ALGUI_CODE_DECL_RESOURCE) {
                    insert_binary_resource_cmd(a, edk::ids::ResourceKind::Picture, ar);
                    return 1;
                }
            }
        }
        if (key == ALG_KEY_SPACE && ctrl && !shift && !alt) {
            int32_t r = -1, c = -1;
            if (algui_code_editor_active_cell(ed, &r, &c) && r >= 0 && c >= 0) {
                const char* cur = read_editor_live_cell_text(a, ed, r, c);
                const int32_t cb = algui_code_editor_active_caret_byte(ed);
                refresh_editor_overlays(a, ed, r, c, cur ? cur : "", cb,
                                        /*manual_trigger=*/true, /*update_intellisense=*/true);
                return 1;
            }
        }
        const bool was_engaged =
            a.intellisense.is_visible() && a.intellisense.target_editor == ed && a.intellisense.keyboard_engaged;
        if (a.intellisense.is_visible() && a.intellisense.target_editor == ed) {
            a.intellisense.auto_fill_params = a.general_settings.auto_fill_param_placeholders;
            if (a.intellisense.handle_key(key, shift, ctrl, alt)) return 1;
        }
        // 函数调用内按 Tab / Shift+Tab 在参数槽位间快速跳转（补全弹窗未打开时生效）
        if (key == ALG_KEY_TAB && !ctrl && !alt) {
            if (try_jump_param_slot_in_editor(a, ed, shift != 0)) return 1;
        }
        // 对齐原版 e.exe：未按 ↓ 手动选中候选时，仅对「精准匹配」（如 xxk / xinxikuang / 信息框）
        // 在按空格/回车时自动展开为 `信息框 ()`；前缀匹配（xx / xinxi / 信息）保持原输入，须按 ↓ 选中。
        s_pending_smart_var_ed = 0;
        s_pending_smart_var_row = -1;
        s_pending_enter_ed = 0;
        s_pending_enter_prev_rows = -1;
        if (!was_engaged && !shift && !ctrl && !alt) {
            if (key == ALG_KEY_SPACE) {
                if (try_auto_expand_exact_in_editor(a, ed, ExactExpandTrigger::Space)) return 1;
            } else if (key == ALG_KEY_ENTER) {
                s_pending_enter_ed = ed;
                s_pending_enter_prev_rows = algui_code_editor_row_count(ed);
                (void)try_auto_expand_exact_in_editor(a, ed, ExactExpandTrigger::Enter);
                (void)try_normalize_statement_calls_in_editor(a, ed);
                if (a.general_settings.precompile_prompt_new_var && !a.suppress_mru_persist &&
                    !a.debug_readonly && !a.safe_view_only &&
                    !is_smart_var_busy() &&
                    is_assembly_code_tab(a, ed)) {
                    int32_t ar = -1, ac = -1;
                    if (algui_code_editor_active_cell(ed, &ar, &ac) && ar >= 0 && ac == 0 &&
                        algui_code_editor_row_decl_kind(ed, ar) == ALGUI_CODE_DECL_NONE) {
                        s_pending_smart_var_ed = ed;
                        s_pending_smart_var_row = ar;
                    }
                }
            }
        }
        if (key == ALG_KEY_ESCAPE && !shift && !ctrl && !alt && a.sig_help.is_visible()) {
            a.sig_help.hide();
            return 1;
        }
        if (key == ALG_KEY_ESCAPE && !shift && !ctrl && !alt && (a.hover_tip.is_visible() || hint_table_overlay_visible(a))) {
            hint_table_overlay_hide(a); a.hover_tip.hide();
            return 1;
        }
        return 0;
    }, &app);

    algui_code_editor_on_hover(ce, [](alg_widget ed, const algui_code_hover_info* info, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!info || !info->active) {
            hint_table_overlay_hide(a); a.hover_tip.hide();
            return;
        }
        (void)show_code_editor_hover_tip(a, ed, *info);
    }, &app);

    algui_code_editor_on_cell_activate(ce, [](alg_widget ed, int32_t row, int32_t col,
                                              int32_t trigger, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        // 提示页激活时单击函数/符号格即自动显示提示（无需 F1）
        if (trigger == 0 && ide_hint_pane_active(a) &&
            algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_NONE) {
            (void)show_context_help_at_cell(a, ed, row, col, -1, /*activate_tab=*/false);
        }
        if (!ed || row < 0 || col != 1) return 0;
        const int32_t dk = algui_code_editor_row_decl_kind(ed, row);
        if (dk != ALGUI_CODE_DECL_CONSTANT && dk != ALGUI_CODE_DECL_RESOURCE) return 0;
        const char* raw = algui_code_editor_cell_text(ed, row, 1);
        const std::string_view sv = raw ? core::trim_ascii_sv(raw) : std::string_view{};
        if (dk == ALGUI_CODE_DECL_CONSTANT) {
            if (core::is_constant_length_placeholder(sv)) {
                if (trigger == 1 || trigger == 2) {
                    (void)open_long_text_constant_dialog(a, ed, row, true);
                }
                return 1;
            }
            // 对齐原版易语言：普通常量值格双击弹出多行文本/导入文本编辑器；单击仍允许快速单行内联编辑
            if (trigger == 1) {
                (void)open_enhanced_constant_editor_dialog(a, ed, row, true);
                return 1;
            }
            return 0;
        }
        // ALGUI_CODE_DECL_RESOURCE：内容格禁止纯文本内联编辑，双击或 Enter 打开统一资源属性框进行预览/替换/导出
        if (trigger == 1 || trigger == 2) {
            if (!a.debug_readonly && !a.safe_view_only) {
                const uint32_t res_id = resolve_resource_id_at_row(a, ed, row);
                (void)open_image_res_prop_dialog(a, true, nullptr, res_id);
            }
        }
        return 1;
    }, &app);

    algui_code_editor_on_before_commit(ce, [](alg_widget ed, int32_t row, int32_t col,
                                              const char* txt, int32_t caret_byte,
                                              char* out_buf, int32_t out_cap, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        // 记录声明名称列提交前的旧名称，供 on_change 自动同步所有引用
        if (!s_symbol_rename_busy && col == 0 && row >= 0 && row < algui_code_editor_row_count(ed)) {
            const int32_t dk = algui_code_editor_row_decl_kind(ed, row);
            core::SymbolRenameKind dummy{};
            if (map_decl_kind_to_rename_kind(dk, dummy) || dk == ALGUI_CODE_DECL_ASSEMBLY) {
                const char* old_c = algui_code_editor_cell_text(ed, row, 0);
                const std::string old_s = old_c ? std::string(core::trim_ascii_sv(old_c)) : std::string{};
                if (!old_s.empty()) {
                    s_pending_symbol_rename.editor = ed;
                    s_pending_symbol_rename.row = row;
                    s_pending_symbol_rename.col = col;
                    s_pending_symbol_rename.decl_kind = dk;
                    s_pending_symbol_rename.old_name = old_s;
                    s_pending_symbol_rename.enclosing_sub =
                        (dk == ALGUI_CODE_DECL_PARAM || dk == ALGUI_CODE_DECL_LOCAL)
                            ? find_enclosing_sub_name(ed, row)
                            : std::string{};
                } else {
                    s_pending_symbol_rename = {};
                }
            } else {
                s_pending_symbol_rename = {};
            }
        }
        if (!txt || !txt[0] || !out_buf || out_cap <= 1) return 0;
        if (a.intellisense.applying) return 0;
        if (a.intellisense.is_visible() && a.intellisense.target_editor == ed && a.intellisense.keyboard_engaged) {
            return 0;
        }
        std::string cur_text(txt);
        bool changed = false;

        // 1) 光标前为标识符/拼音字符时先尝试精准词展开（如 xxk -> 信息框 (, 0, , ) 或嵌套调用中 xxk (a, b) -> 信息框 (a, b)）
        const std::string_view sv(cur_text);
        const size_t pos = (caret_byte >= 0 && static_cast<size_t>(caret_byte) <= sv.size())
            ? static_cast<size_t>(caret_byte) : sv.size();
        if (pos > 0) {
            const unsigned char prev_ch = static_cast<unsigned char>(sv[pos - 1]);
            const bool is_ident_like = prev_ch >= 0x80u ||
                (prev_ch >= 'a' && prev_ch <= 'z') || (prev_ch >= 'A' && prev_ch <= 'Z') ||
                (prev_ch >= '0' && prev_ch <= '9') || prev_ch == '_';
            if (is_ident_like) {
                std::string expanded;
                int32_t next_caret = -1;
                bool consume_space = false;
                bool open_sig_help = false;
                if (compute_exact_auto_expand_for_editor(a, ed, row, col, cur_text, caret_byte,
                                                         ExactExpandTrigger::BlurCommit,
                                                         expanded, next_caret, consume_space, open_sig_help)) {
                    cur_text = std::move(expanded);
                    changed = true;
                }
            }
        }

        // 2) 对语句行统一执行 SDK 调用参数槽与默认值规整（覆盖 `信息框()`、`信息框 ("你好", , )` 等带括号场景）
        if (col == 0 && algui_code_editor_row_decl_kind(ed, row) == ALGUI_CODE_DECL_NONE) {
            std::string normalized;
            if (normalize_statement_draft_for_editor(a, ed, row, col, cur_text, normalized, true)) {
                cur_text = std::move(normalized);
                changed = true;
            }
        }

        if (!changed || cur_text.size() + 1u > static_cast<size_t>(out_cap)) return 0;
        std::memcpy(out_buf, cur_text.data(), cur_text.size() + 1u);
        a.intellisense.hide();
        return 1;
    }, &app);

    algui_code_editor_on_edit_end(ce, [](alg_widget ed, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (s_pending_symbol_rename.editor == ed) s_pending_symbol_rename = {};
        a.sig_help.hide();
        hint_table_overlay_hide(a); a.hover_tip.hide();
        a.last_caret_row = -1;
        a.last_caret_col = -1;
        if (!a.intellisense.is_visible()) return;
        alg_widget fw = a.window ? alg_window_focused_widget(a.window) : 0;
        if (!a.intellisense.owns_widget(fw)) a.intellisense.hide();
    }, &app);

    algui_code_editor_on_change(ce, [](alg_widget ed, int32_t row, int32_t col, const char* committed_text, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (s_symbol_rename_busy) return;
        const PendingSymbolRename pending_rename = std::move(s_pending_symbol_rename);
        s_pending_symbol_rename = {};

        a.intellisense.hide();
        a.sig_help.hide();
        hint_table_overlay_hide(a); a.hover_tip.hide();

        // 若本次回车新增了语句行，顺移下方既有实时诊断的 1 基行号
        if (s_pending_enter_ed == ed && s_pending_enter_prev_rows >= 0) {
            const int32_t cur_rc = algui_code_editor_row_count(ed);
            const int32_t delta = cur_rc - s_pending_enter_prev_rows;
            s_pending_enter_ed = 0;
            s_pending_enter_prev_rows = -1;
            if (delta != 0 && !a.build_diagnostics.empty()) {
                const std::string tab_title = editor_tab_title(a, ed);
                for (auto& bd : a.build_diagnostics) {
                    if (bd.target_kind == core::BuildDiagTargetKind::None && bd.handler_id == 0 &&
                        bd.file == tab_title && is_live_stmt_diag_code(bd.code) && bd.line > row + 1) {
                        bd.line += delta;
                    }
                }
            }
        }

        update_condition_rows(a, ed, row);
        mark_code_editor_unsaved(a, ed);

        std::string rename_msg;
        if (pending_rename.editor == ed && pending_rename.row == row && pending_rename.col == col &&
            !a.debug_readonly && !a.safe_view_only) {
            const char* cur_c = (row >= 0 && row < algui_code_editor_row_count(ed))
                ? algui_code_editor_cell_text(ed, row, 0) : nullptr;
            const std::string new_name = cur_c ? std::string(core::trim_ascii_sv(cur_c))
                : (committed_text ? std::string(core::trim_ascii_sv(committed_text)) : std::string{});
            if (pending_rename.decl_kind == ALGUI_CODE_DECL_ASSEMBLY) {
                rename_msg = synchronize_renamed_assembly(a, ed, pending_rename, new_name);
            } else {
                rename_msg = synchronize_renamed_symbol(a, ed, pending_rename, new_name);
            }
        }

        // 声明表页（数据类型/全局变量/DLL命令/常量/资源）每次单元格提交立即写回内存 raw 并刷新程序树；
        // 保存/调试/编译前就能看到最新声明、计数与引用，不必等写盘。
        if (a.has_loaded_project && !a.debug_readonly && !a.safe_view_only) {
            if (const DocTabInfo* rtab = find_doc_tab_for_editor(a, ed);
                rtab && rtab->kind == DocTabInfo::Kind::Code) {
                const std::string key = rtab->key;
                if (live_commit_decl_table_to_raw(a, key, ed, true)) {
                    populate_program_tree(a);
                    if (key == "code:resources") refresh_resource_duplicate_marks(a);
                    if (key == "code:globals") sync_global_word_list(a);
                }
            }
        }

        if (col == 0 && !s_restoring_default_param) {
            restore_emptied_sdk_default_params(a, ed, row);
        }

        const bool enter_triggered = (s_pending_smart_var_ed == ed);
        const int32_t enter_row = s_pending_smart_var_row;
        s_pending_smart_var_ed = 0;
        s_pending_smart_var_row = -1;

        const int32_t dk = (row >= 0 && row < algui_code_editor_row_count(ed))
            ? algui_code_editor_row_decl_kind(ed, row) : ALGUI_CODE_DECL_NONE;
        const int32_t target_r = (row >= 0 && dk == ALGUI_CODE_DECL_NONE) ? row : enter_row;

        size_t smart_handled = 0u;
        if (enter_triggered && !is_smart_var_busy() &&
            !a.suppress_mru_persist && a.general_settings.precompile_prompt_new_var &&
            col == 0) {
            const char* actual_txt = (target_r >= 0 && target_r < algui_code_editor_row_count(ed))
                ? algui_code_editor_cell_text(ed, target_r, 0) : nullptr;
            const char* stmt = (actual_txt && actual_txt[0]) ? actual_txt : committed_text;
            if (target_r >= 0 && stmt && stmt[0]) {
                smart_handled = handle_statement_undefined_vars(a, ed, target_r, stmt, /*interactive=*/true);
            }
        }

        char buf[96];
        std::snprintf(buf, sizeof(buf), "已修改代码单元  (行 %d, 列 %d) · 保存或编译时自动写回 .e", row + 1, col + 1);
        std::string row_diag = validate_editor_attr_row(a, ed, row, col);
        if (!is_smart_var_busy()) {
            if (smart_handled > 0u) {
                // 静默智能变量模式已同步插入声明行并校验移位后的语句行，刷新既有错误行即可，避免用旧 target_r 误判
                revalidate_errored_statement_rows(a, ed);
            } else if (col == 0 && dk == ALGUI_CODE_DECL_NONE && target_r >= 0) {
                row_diag = validate_editor_statement_row(a, ed, target_r, true);
            } else if (dk == ALGUI_CODE_DECL_LOCAL || dk == ALGUI_CODE_DECL_PARAM ||
                       dk == ALGUI_CODE_DECL_ASSEMBLY_VAR || dk == ALGUI_CODE_DECL_SUB) {
                revalidate_errored_statement_rows(a, ed);
                if (dk == ALGUI_CODE_DECL_SUB && a.has_loaded_project) {
                    populate_program_tree(a);
                }
            }
        }
        if (!is_smart_var_busy() && is_assembly_code_tab(a, ed)) {
            if (const DocTabInfo* dt = find_doc_tab_for_editor(a, ed)) {
                (void)refresh_code_tab_compile_diagnostics(a, *dt);
            }
        }
        sync_status_and_title(a, !row_diag.empty() ? row_diag.c_str()
                                 : (!rename_msg.empty() ? rename_msg.c_str() : buf));
    }, &app);

    algui_code_editor_on_gutter_click(ce, [](alg_widget ed, int32_t row, int32_t zone, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        a.intellisense.hide();
        a.sig_help.hide();
        hint_table_overlay_hide(a); a.hover_tip.hide();
        if (zone == ALGUI_CODE_GUTTER_MARKS) {
            const uint32_t cur = algui_code_editor_row_flags(ed, row);
            const bool already_set = (cur & ALGUI_CODE_ROW_BREAKPOINT) != 0;
            if (!already_set) {
                const bool is_stmt = algui_code_editor_row_decl_kind(ed, row) == ALGUI_CODE_DECL_NONE;
                const char* cell0 = algui_code_editor_cell_text(ed, row, 0);
                std::string_view sv = cell0 ? std::string_view(cell0) : std::string_view{};
                while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
                if (!is_stmt || sv.empty() || sv.front() == '\'') {
                    sync_status_and_title(a, "只能在可执行语句行设置断点");
                    return 1;
                }
            }
            const uint32_t next = cur ^ ALGUI_CODE_ROW_BREAKPOINT;
            algui_code_editor_set_row_flags(ed, row, next);
            const bool set = (next & ALGUI_CODE_ROW_BREAKPOINT) != 0;
            sync_live_breakpoint_for_row(a, ed, row, set);
            log_out(a, ALG_CONSOLE_INFO,
                    std::string(set ? "已设置断点: 第 " : "已移除断点: 第 ") +
                    std::to_string(row + 1) + " 行");
            return 1;
        }
        if (zone == ALGUI_CODE_GUTTER_LINE_NUM) {
            const int32_t nsel = algui_code_editor_selected_row_count(ed);
            char buf[96];
            std::snprintf(buf, sizeof(buf), "已选中 %d 行  (第 %d 行)", nsel > 0 ? nsel : 1, row + 1);
            sync_status_and_title(a, buf);
            return 1;
        }
        return 0;
    }, &app);

    algui_code_editor_set_param_provider(ce, [](alg_widget ed, int32_t row,
                                                 const char* stmt_utf8, const char* callee_utf8,
                                                 int32_t open_paren_byte,
                                                 algui_code_param_meta* out_params, int32_t capacity,
                                                 int32_t* out_variadic, void* u) -> int32_t {
        if (out_variadic) *out_variadic = 0;
        auto* a = static_cast<IdeApp*>(u);
        if (!a || !ed) return -1;

        LiveCompletionScope scope;
        prepare_live_completion_scope(*a, ed, row, 0, scope,
                                      false, false, false, /*force_statement_role=*/true);

        core::SignatureHelpResult sig;
        if (callee_utf8 && callee_utf8[0]) {
            sig = core::resolve_call_signature(scope.req, callee_utf8);
        }
        if (!sig.active && stmt_utf8 && stmt_utf8[0] && open_paren_byte >= 0) {
            const std::string_view sv(stmt_utf8);
            const size_t ob = static_cast<size_t>(open_paren_byte);
            if (ob < sv.size()) {
                const size_t step = sv.substr(ob).starts_with("（") ? 3u : 1u;
                scope.req.line_utf8 = sv;
                scope.req.caret_byte = std::min(sv.size(), ob + step);
                sig = core::resolve_signature_help(scope.req);
            }
        }
        if (!sig.active) return -1;

        if (out_variadic) *out_variadic = sig.variadic ? 1 : 0;
        const int32_t total = static_cast<int32_t>(sig.params.size());
        auto copy_utf8 = [](char* dst, size_t cap, const std::string& src) {
            if (!dst || cap == 0) return;
            if (src.size() < cap) {
                if (!src.empty()) std::memcpy(dst, src.data(), src.size());
                dst[src.size()] = '\0';
                return;
            }
            // 超出固定 192B ABI 缓冲时按 UTF-8 字符边界追加 "…"，完整说明悬停/按 F1 查看
            const char* ell = "…";
            constexpr size_t ell_len = 3u;
            size_t n = (cap > ell_len + 1u) ? (cap - ell_len - 1u) : (cap - 1u);
            while (n > 0 && n < src.size() && (static_cast<unsigned char>(src[n]) & 0xC0u) == 0x80u) {
                --n;
            }
            if (n > 0) std::memcpy(dst, src.data(), n);
            if (cap > ell_len + 1u) {
                std::memcpy(dst + n, ell, ell_len);
                dst[n + ell_len] = '\0';
            } else {
                dst[n] = '\0';
            }
        };
        auto sanitize_remark = [](std::string_view raw) -> std::string {
            std::string s;
            s.reserve(raw.size());
            bool prev_sp = true;
            for (char ch : raw) {
                if (ch == '\r' || ch == '\n' || ch == '\t' || ch == ' ') {
                    if (!prev_sp) { s.push_back(' '); prev_sp = true; }
                } else {
                    s.push_back(ch);
                    prev_sp = false;
                }
            }
            while (!s.empty() && s.back() == ' ') s.pop_back();
            return s;
        };
        if (out_params && capacity > 0) {
            const int32_t count = std::min(total, capacity);
            for (int32_t i = 0; i < count; ++i) {
                const auto& sp = sig.params[static_cast<size_t>(i)];
                auto& dst = out_params[i];
                dst = {};
                dst.struct_size = sizeof(algui_code_param_meta);
                copy_utf8(dst.name_utf8, sizeof(dst.name_utf8), sp.name);
                copy_utf8(dst.type_utf8, sizeof(dst.type_utf8), sp.type_name);
                copy_utf8(dst.flags_utf8, sizeof(dst.flags_utf8), sp.flags);
                copy_utf8(dst.remark_utf8, sizeof(dst.remark_utf8), sanitize_remark(sp.remark));
                dst.optional = sp.optional ? 1 : 0;
                int32_t an = 0;
                for (const auto& pr : sp.attrs) {
                    if (an >= ALGUI_CODE_PARAM_ATTR_MAX) break;
                    if (pr.first.empty() && pr.second.empty()) continue;
                    copy_utf8(dst.attrs[an].name_utf8, sizeof(dst.attrs[an].name_utf8), pr.first);
                    copy_utf8(dst.attrs[an].value_utf8, sizeof(dst.attrs[an].value_utf8), sanitize_remark(pr.second));
                    ++an;
                }
                dst.attr_count = an;
            }
        }
        return total;
    }, &app);

    algui_code_editor_on_context_menu(ce, [](alg_widget ed, const algui_code_context_info* info, void* u) -> int32_t {
        if (!info) return 0;
        return show_code_editor_context_menu(*static_cast<IdeApp*>(u), ed, *info);
    }, &app);

    algui_code_editor_on_ctrl_probe(ce, [](alg_widget ed, int32_t row, int32_t col,
                                           int32_t byte_offset, void* u) -> int32_t {
        return probe_definition_at_row(*static_cast<IdeApp*>(u), ed, row, col, byte_offset) ? 1 : 0;
    }, &app);

    algui_code_editor_on_ctrl_click(ce, [](alg_widget ed, int32_t row, int32_t col,
                                           int32_t byte_offset, void* u) -> int32_t {
        return jump_to_definition_at_row(*static_cast<IdeApp*>(u), ed, row, col, byte_offset, true) ? 1 : 0;
    }, &app);
}

alg_widget open_or_focus_code_tab(IdeApp& app, const std::string& key, const std::string& title,
                                   CompIcon icon, const std::string& source_utf8, int32_t asm_index) {
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].key == key) {
            reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
            return app.doc_list[i].editor;
        }
    }
    algui::Tab tab(app.doc_tabs);
    alg_widget page = tab.add_page(title.c_str(), app.icon(icon), 0u);
    algui::Column(page).gap(0.0f);
    DocTabInfo info{};
    info.kind = DocTabInfo::Kind::Code;
    info.key = key;
    info.title = title;
    info.page = page;
    info.asm_index = asm_index;
    mount_doc_nav_bar(app, page, info);
    auto ce = algui::code_editor(algui::Ui(page), kZeroRect);
    algui::layout_item(ce.handle()).flex_grow(1.0f);
    configure_code_editor(app, ce.handle());
    int32_t err_line = 0;
    if (!algui_code_editor_load_source(ce.handle(), source_utf8.c_str(), &err_line)) {
        log_out(app, ALG_CONSOLE_WARN,
                "代码页解析提示 (" + title + "): 第 " + std::to_string(err_line) + " 行");
    }
    info.editor = ce.handle();
    app.doc_list.push_back(std::move(info));
    if (key == "code:globals") sync_global_word_list(app);
    update_condition_rows(app, ce.handle());
    apply_build_diagnostics_to_editor(app, app.doc_list.back());
    sync_docs_empty_view(app);
    select_doc_tab(app, static_cast<int32_t>(app.doc_list.size() - 1));
    persist_ide_workspace_state(app);
    if (is_assembly_code_tab(app, ce.handle())) {
        (void)revalidate_code_tab(app, app.doc_list.back());
        rebuild_error_list(app);
    }
    return ce.handle();
}

void open_or_focus_form_tab(IdeApp& app, size_t form_idx) {
    if (is_project_windowless(app)) {
        sync_status_and_title(app, app.empty_workspace ? "当前未打开工程，请先新建或打开 .e 工程"
            : win32_design_inactive(app) ? "请切换到 Windows 目标后查看窗口设计"
                                        : "当前工程不包含窗口");
        return;
    }
    const std::string key = "form:" + std::to_string(form_idx);
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].key == key) {
            if (form_idx == 0 && app.has_loaded_project && !app.project_doc.raw.resource.forms.empty()) {
                const auto& f0 = app.project_doc.raw.resource.forms.front();
                const std::string fn0 = f0.name.empty() ? (using_mobile_native(app) ? "主页面" : "_启动窗口") : f0.name;
                app.doc_list[i].title = fn0 + (using_mobile_native(app) ? ":设计" : ":1");
                app.doc_list[i].form_index = 0;
                app.doc_list[i].form_id = f0.id ? f0.id : 0x52010001u;
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(i), app.doc_list[i].title.c_str());
            }
            reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
            return;
        }
    }
    const auto& forms = app.project_doc.raw.resource.forms;
    if (!app.has_loaded_project || form_idx >= forms.size()) return;
    const auto& name = forms[form_idx].name;
    const std::string title = (name.empty() ? (using_mobile_native(app) ? "页面" : "窗口") + std::to_string(form_idx) : name)
                              + (using_mobile_native(app) ? ":设计" : ":1");
    const auto id = forms[form_idx].id;
    const uint32_t fid = id ? id : (0x52010001u + static_cast<uint32_t>(form_idx));

    algui::Tab tab(app.doc_tabs);
    alg_widget page = tab.add_page(title.c_str(), app.icon(CompIcon::FormFile), 0u);
    algui::Column(page).gap(0.0f);
    DocTabInfo info{};
    info.kind = DocTabInfo::Kind::Form;
    info.key = key;
    info.title = title;
    info.page = page;
    info.form_index = static_cast<int32_t>(form_idx);
    info.form_id = fid;
    auto form_row = algui::row(algui::Ui(page)).gap(0.0f);
    algui::layout_item(form_row.handle()).flex_grow(1.0f);
    auto form_left = algui::column(algui::Ui(form_row.handle())).gap(0.0f);
    algui::layout_item(form_left.handle()).flex_grow(1.0f);
    mount_doc_nav_bar(app, form_left.handle(), info);
    alg_widget canvas = alg_widget_create_ex(form_left.handle(), "easycore.designer", &kZeroRect);
    alg_widget_set_clip_children(canvas, 1);
    if (auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(canvas))) st->app = &app;
    algui::layout_item(canvas).flex_grow(1.0f);
    mount_win32_dsl_panel(app, page, form_row.handle());
    info.canvas = canvas;
    app.doc_list.push_back(std::move(info));
    sync_docs_empty_view(app);
    select_doc_tab(app, static_cast<int32_t>(app.doc_list.size() - 1));
    persist_ide_workspace_state(app);
}

int32_t sync_code_main_tab_from_project(IdeApp& app) {
    int32_t idx = -1;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].editor == app.code_editor || app.doc_list[i].key == "code:main") {
            idx = static_cast<int32_t>(i);
            break;
        }
    }
    if (idx < 0 || !app.has_loaded_project) return idx;
    auto& tab = app.doc_list[static_cast<size_t>(idx)];
    const auto& raw = app.project_doc.raw;
    tab.key = "code:main";
    if (raw.program.assemblies.empty()) {
        tab.title.clear();
        tab.asm_index = -1;
        tab.dirty = false;
        tab.unsaved = false;
        if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, idx, "");
        if (tab.editor) {
            int32_t err_ln = 0;
            algui_code_editor_load_source(tab.editor, "", &err_ln);
        }
        set_doc_tab_hidden(app, idx, true);
    } else {
        const auto& a0 = raw.program.assemblies.front();
        tab.title = a0.name.empty() ? "程序集1" : a0.name;
        tab.asm_index = 0;
        tab.dirty = false;
        if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, idx, tab.title.c_str());
        if (tab.editor) {
            int32_t err_ln = 0;
            const std::string src = ec::core::format_assembly_source(raw, 0, &app.sdk_meta);
            algui_code_editor_load_source(tab.editor, src.c_str(), &err_ln);
            update_condition_rows(app, tab.editor);
            apply_build_diagnostics_to_editor(app, tab);
        }
    }
    return idx;
}

bool try_smart_paste_in_editor(IdeApp& app, alg_widget ce) {
    if (!ce || app.debug_readonly || app.safe_view_only || !app.window) return false;
    const int32_t need = alg_clipboard_get_text(app.window, nullptr, 0);
    if (need <= 0) return false;
    std::string clip(static_cast<size_t>(need) + 1u, '\0');
    const int32_t got = alg_clipboard_get_text(app.window, clip.data(), static_cast<int32_t>(clip.size()));
    if (got <= 0) return false;
    clip.resize(static_cast<size_t>(got));

    // 快速判断：若剪贴板中不含任何跨页顶层声明关键字，直接交回编辑器本地粘贴
    const bool has_table_kw =
        clip.find(".全局变量") != std::string::npos ||
        clip.find(".数据类型") != std::string::npos ||
        clip.find(".DLL命令") != std::string::npos ||
        clip.find(".常量") != std::string::npos;
    if (!has_table_kw) return false;

    int32_t cur_tab_idx = -1;
    std::string cur_key;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].kind == DocTabInfo::Kind::Code && app.doc_list[i].editor == ce) {
            cur_tab_idx = static_cast<int32_t>(i);
            cur_key = app.doc_list[i].key;
            break;
        }
    }
    if (cur_tab_idx < 0) return false;

    const auto norm = core::normalize_easy_clipboard_lines(clip, /*strip_doc_headers=*/true);
    enum class Sec { None, Global, DataType, Dll, Constant, Assembly };
    Sec sec = Sec::None;
    std::vector<std::string> g_lines, dt_lines, dll_lines, c_lines, asm_lines;
    int n_g = 0, n_dt = 0, n_dll = 0, n_c = 0;

    for (const auto& ln : norm) {
        const auto t = core::trim_ascii_sv(ln);
        if (core::starts_with_decl_prefix(t, ".全局变量")) {
            sec = Sec::Global; ++n_g; g_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".数据类型")) {
            if (!dt_lines.empty() && !core::trim_ascii_sv(dt_lines.back()).empty()) dt_lines.emplace_back();
            sec = Sec::DataType; ++n_dt; dt_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".成员")) {
            sec = Sec::DataType; dt_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".DLL命令")) {
            if (!dll_lines.empty() && !core::trim_ascii_sv(dll_lines.back()).empty()) dll_lines.emplace_back();
            sec = Sec::Dll; ++n_dll; dll_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".DLL库") ||
                   core::starts_with_decl_prefix(t, ".DLL入口") ||
                   core::starts_with_decl_prefix(t, ".DLL参数")) {
            sec = Sec::Dll; dll_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".常量")) {
            sec = Sec::Constant; ++n_c; c_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".程序集") ||
                   core::starts_with_decl_prefix(t, ".程序集变量") ||
                   core::starts_with_decl_prefix(t, ".子程序") ||
                   core::starts_with_decl_prefix(t, ".参数") ||
                   core::starts_with_decl_prefix(t, ".局部变量")) {
            sec = Sec::Assembly; asm_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".属性")) {
            switch (sec) {
                case Sec::Global:   g_lines.push_back(ln); break;
                case Sec::DataType: dt_lines.push_back(ln); break;
                case Sec::Dll:      dll_lines.push_back(ln); break;
                case Sec::Constant: c_lines.push_back(ln); break;
                default:            asm_lines.push_back(ln); break;
            }
        } else if (t.empty()) {
            if (sec == Sec::DataType) dt_lines.push_back(ln);
            else if (sec == Sec::Dll) dll_lines.push_back(ln);
            else if (sec == Sec::Assembly) asm_lines.push_back(ln);
        } else {
            sec = Sec::Assembly;
            asm_lines.push_back(ln);
        }
    }

    const std::string g_src = sp_join(g_lines);
    const std::string dt_src = sp_join(dt_lines);
    const std::string dll_src = sp_join(dll_lines);
    const std::string c_src = sp_join(c_lines);
    const std::string asm_src = sp_join(asm_lines);

    const bool foreign_g   = !g_src.empty()   && cur_key != "code:globals";
    const bool foreign_dt  = !dt_src.empty()  && cur_key != "code:datatypes";
    const bool foreign_dll = !dll_src.empty() && cur_key != "code:dll";
    const bool foreign_c   = !c_src.empty()   && cur_key != "code:constants";
    if (!foreign_g && !foreign_dt && !foreign_dll && !foreign_c) {
        return false; // 全属于当前页签，交由编辑器原生粘贴（已内置原版 DLL 规范化与光标处插入）
    }

    auto merge_into_table = [&](const char* target_key, const std::string& block_utf8) -> bool {
        if (block_utf8.empty()) return false;
        int32_t open_idx = -1;
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].kind == DocTabInfo::Kind::Code &&
                app.doc_list[i].key == target_key && app.doc_list[i].editor) {
                open_idx = static_cast<int32_t>(i);
                break;
            }
        }
        if (open_idx >= 0) {
            alg_widget target_ed = app.doc_list[static_cast<size_t>(open_idx)].editor;
            if (!append_block_to_editor_undoable(app, target_ed, block_utf8)) {
                return false;
            }
            if (app.has_loaded_project) {
                (void)sync_code_tab_to_doc(app, static_cast<size_t>(open_idx), CodeSync::Save);
            }
            return true;
        }
        if (app.has_loaded_project) {
            std::string cur;
            if (std::strcmp(target_key, "code:globals") == 0) {
                cur = ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta);
            } else if (std::strcmp(target_key, "code:datatypes") == 0) {
                cur = ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta);
            } else if (std::strcmp(target_key, "code:dll") == 0) {
                cur = ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta);
            } else if (std::strcmp(target_key, "code:constants") == 0) {
                cur = ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant);
            }
            append_source_block(cur, block_utf8);
            core::CodeCommitResult cr;
            bool ok = false;
            if (std::strcmp(target_key, "code:globals") == 0) {
                ok = core::commit_globals_source(app.project_doc.raw, cur, app.sdk_meta, cr);
            } else if (std::strcmp(target_key, "code:datatypes") == 0) {
                ok = core::commit_datatypes_source(app.project_doc.raw, cur, app.sdk_meta, cr);
            } else if (std::strcmp(target_key, "code:dll") == 0) {
                ok = core::commit_dll_commands_source(app.project_doc.raw, cur, app.sdk_meta, cr);
            } else if (std::strcmp(target_key, "code:constants") == 0) {
                ok = core::commit_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant, cur, cr, &app.sdk_meta);
            }
            if (ok && cr.ok) {
                app.project_doc.dirty = true;
                return true;
            }
            return false;
        }
        // 演示模式（无工程文件）：后台创建对应声明页并保持当前页签不变
        const int32_t prev_tab = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : cur_tab_idx;
        open_doc_by_key(app, target_key);
        bool ok = false;
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].key == target_key && app.doc_list[i].editor) {
                ok = append_block_to_editor_undoable(app, app.doc_list[i].editor, block_utf8);
                break;
            }
        }
        if (prev_tab >= 0) select_doc_tab(app, prev_tab);
        return ok;
    };

    std::vector<std::string> summary;
    if (foreign_g && merge_into_table("code:globals", g_src)) {
        summary.push_back(std::to_string(std::max(1, n_g)) + " 个全局变量");
    }
    if (foreign_dt && merge_into_table("code:datatypes", dt_src)) {
        summary.push_back(std::to_string(std::max(1, n_dt)) + " 个自定义数据类型");
    }
    if (foreign_dll && merge_into_table("code:dll", dll_src)) {
        summary.push_back(std::to_string(std::max(1, n_dll)) + " 条动态库命令");
    }
    if (foreign_c && merge_into_table("code:constants", c_src)) {
        summary.push_back(std::to_string(std::max(1, n_c)) + " 个常量");
    }

    // 处理同时属于当前页签的剩余代码片段
    const std::string* same_src = nullptr;
    if (cur_key == "code:globals") same_src = &g_src;
    else if (cur_key == "code:datatypes") same_src = &dt_src;
    else if (cur_key == "code:dll") same_src = &dll_src;
    else if (cur_key == "code:constants") same_src = &c_src;
    else same_src = &asm_src;

    if (same_src && !same_src->empty()) {
        std::string local_blk = *same_src;
        // 合并到已有程序集页时，剔除冗余的 .程序集 头行，保留其中的程序集变量与子程序
        if (same_src == &asm_src) {
            std::string cur_ed = export_code_editor_source_utf8(ce);
            if (cur_ed.find(".程序集 ") != std::string::npos || cur_ed.find(".程序集\t") != std::string::npos) {
                std::vector<std::string> filtered;
                for (auto& ln : core::split_lines_crlf(local_blk, /*strip_bom=*/false)) {
                    if (!core::starts_with_decl_prefix(core::trim_ascii_sv(ln), ".程序集")) {
                        filtered.push_back(std::move(ln));
                    }
                }
                local_blk = sp_join(filtered);
            }
        }
        if (!local_blk.empty()) {
            (void)append_block_to_editor_undoable(app, ce, local_blk);
        }
    }

    if (summary.empty()) return false;
    populate_program_tree(app);
    refresh_locate_toolbar(app);
    sync_global_word_list(app);
    std::string msg = "已自动粘贴导入至对应声明表：";
    for (size_t i = 0; i < summary.size(); ++i) {
        if (i > 0) msg += "、";
        msg += summary[i];
    }
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    return true;
}

void open_doc_by_key(IdeApp& app, const std::string& key, int32_t asm_index) {
    if (app.empty_workspace) {
        sync_status_and_title(app, "当前未打开工程，请先新建或打开 .e 工程");
        return;
    }
    if (key == "form:0") {
        open_or_focus_form_tab(app, 0);
        return;
    }
    if (key == "code:main") {
        if (app.has_loaded_project && app.project_doc.raw.program.assemblies.empty()) {
            sync_status_and_title(app, "当前工程尚未创建程序集（双击窗口/组件或通过「插入」菜单添加）");
            return;
        }
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].key == key) {
                if (app.has_loaded_project && app.doc_list[i].asm_index < 0) {
                    (void)sync_code_main_tab_from_project(app);
                }
                reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
                return;
            }
        }
        reveal_and_select_doc_tab(app, 1);
        return;
    }
    if (key.starts_with("form:")) {
        const size_t fi = static_cast<size_t>(std::max(0, std::atoi(key.c_str() + 5)));
        open_or_focus_form_tab(app, fi);
        return;
    }
    if (key == "code:globals") {
        const std::string src = app.has_loaded_project
            ? ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta) : std::string(kShowcaseGlobalsCode);
        open_or_focus_code_tab(app, key, "全局变量表", CompIcon::ConstTable, src);
        return;
    }
    if (key == "code:datatypes") {
        const std::string src = app.has_loaded_project
            ? ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta) : std::string(kShowcaseDataTypesCode);
        open_or_focus_code_tab(app, key, "自定义数据类型", CompIcon::ConstTable, src);
        return;
    }
    if (key == "code:dll") {
        const std::string src = app.has_loaded_project
            ? ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta) : std::string(kShowcaseDllCode);
        open_or_focus_code_tab(app, key, "动态库命令表", CompIcon::CodeFile, src);
        return;
    }
    if (key == "code:constants") {
        const std::string src = app.has_loaded_project
            ? ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant)
            : std::string(kShowcaseConstantsCode);
        open_or_focus_code_tab(app, key, "常量表", CompIcon::ConstTable, src);
        return;
    }
    if (key == "code:resources") {
        std::string src = app.has_loaded_project
            ? ec::core::format_resources_source(app.project_doc.raw)
            : std::string(kShowcaseResourcesCode);
        open_or_focus_code_tab(app, key, "图片与声音资源", CompIcon::PictureBox, src);
        refresh_resource_duplicate_marks(app);
        return;
    }
    if (key.starts_with("code:asm:")) {
        int idx = asm_index >= 0 ? asm_index : std::atoi(key.c_str() + 9);
        const auto& asms = app.project_doc.raw.program.assemblies;
        if (app.has_loaded_project && idx >= 0 && static_cast<size_t>(idx) < asms.size()) {
            const auto& a = asms[static_cast<size_t>(idx)];
            const std::string title = a.name.empty() ? ("程序集" + std::to_string(idx + 1)) : a.name;
            open_or_focus_code_tab(app, key, title, CompIcon::CodeFile,
                                   ec::core::format_assembly_source(app.project_doc.raw, static_cast<size_t>(idx), &app.sdk_meta), idx);
        }
    }
}

uint32_t resolve_resource_id_at_row(IdeApp& app, alg_widget ed, int32_t row) {
    if (!ed || row < 0 || !app.has_loaded_project) return 0u;
    if (algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_RESOURCE) return 0u;
    for (auto& tab : app.doc_list) {
        if (tab.kind == DocTabInfo::Kind::Code && tab.key == "code:resources" &&
            tab.editor == ed && tab.dirty) {
            const std::string src = export_code_editor_utf8(ed);
            core::CodeCommitResult cr;
            if (core::commit_resources_source(app.project_doc.raw, src, cr) && cr.ok) {
                tab.dirty = false;
                tab.unsaved = true;
                app.project_doc.dirty = true;
                populate_program_tree(app);
            }
            break;
        }
    }
    const char* cname_raw = algui_code_editor_cell_text(ed, row, 0);
    const std::string_view name = cname_raw ? core::trim_ascii_sv(cname_raw) : std::string_view{};
    if (!name.empty()) {
        for (const auto& c : app.project_doc.raw.resource.constants) {
            if (c.hidden) continue;
            if (c.kind != edk::ids::ResourceKind::Picture &&
                c.kind != edk::ids::ResourceKind::Sound) {
                continue;
            }
            if (c.name == name) return c.id;
        }
    }
    size_t ordinal = 0u;
    for (int32_t r = 0; r < row; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_RESOURCE) {
            ++ordinal;
        }
    }
    size_t seen = 0u;
    for (const auto& c : app.project_doc.raw.resource.constants) {
        if (c.hidden) continue;
        if (c.kind != edk::ids::ResourceKind::Picture &&
            c.kind != edk::ids::ResourceKind::Sound) {
            continue;
        }
        if (seen == ordinal) return c.id;
        ++seen;
    }
    return 0u;
}

bool focus_resource_row_by_id(IdeApp& app, uint32_t res_id) {
    if (!app.has_loaded_project || res_id == 0u) return false;
    std::string rname;
    for (const auto& c : app.project_doc.raw.resource.constants) {
        if (c.id == res_id && !c.hidden &&
            (c.kind == edk::ids::ResourceKind::Picture || c.kind == edk::ids::ResourceKind::Sound)) {
            rname = c.name;
            break;
        }
    }
    if (rname.empty()) return false;
    open_doc_by_key(app, "code:resources");
    alg_widget ed = app.active_code_editor();
    if (!ed) return false;
    const int32_t rc = algui_code_editor_row_count(ed);
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_RESOURCE) continue;
        const char* c0 = algui_code_editor_cell_text(ed, r, 0);
        const std::string_view nm = c0 ? core::trim_ascii_sv(c0) : std::string_view{};
        if (nm == rname) {
            algui_code_editor_select_row(ed, r);
            algui_code_editor_scroll_to_row(ed, r);
            return true;
        }
    }
    return false;
}

void refresh_resource_duplicate_marks(IdeApp& app) {
    if (!app.has_loaded_project) return;
    constexpr const char* kDupDiagCode = "W7001";
    std::erase_if(app.build_diagnostics, [&](const core::BuildDiagnostic& bd) {
        return bd.code == kDupDiagCode;
    });

    std::unordered_map<std::string, std::vector<std::string>> names_by_hash;
    std::unordered_map<std::string, std::string> hash_by_name;
    for (const auto& c : app.project_doc.raw.resource.constants) {
        if (c.hidden) continue;
        if (c.kind != edk::ids::ResourceKind::Picture && c.kind != edk::ids::ResourceKind::Sound) continue;
        const auto sp = core::binary_resource_payload_span(c);
        if (sp.size() == 0) continue;
        const std::string h = ec::platform::md5_hex(
            std::string_view(reinterpret_cast<const char*>(sp.data()), sp.size()));
        names_by_hash[h].push_back(c.name);
        hash_by_name[c.name] = h;
    }
    std::unordered_map<std::string, bool> dup_by_name;
    for (const auto& kv : names_by_hash) {
        if (kv.second.size() < 2) continue;
        for (const auto& n : kv.second) dup_by_name[n] = true;
    }
    const std::string proj_name = app.project_doc.raw.userInfo.programName.empty()
                                      ? std::string("当前工程")
                                      : app.project_doc.raw.userInfo.programName;
    for (auto& d : app.doc_list) {
        if (d.kind != DocTabInfo::Kind::Code || d.key != "code:resources" || !d.editor) continue;
        const int32_t rc = algui_code_editor_row_count(d.editor);
        for (int32_t r = 0; r < rc; ++r) {
            if (algui_code_editor_row_decl_kind(d.editor, r) != ALGUI_CODE_DECL_RESOURCE) continue;
            const char* c0 = algui_code_editor_cell_text(d.editor, r, 0);
            const std::string nm = c0 ? std::string(core::trim_ascii_sv(c0)) : std::string{};
            auto hit = hash_by_name.find(nm);
            if (hit == hash_by_name.end()) continue;
            if (dup_by_name[nm] != true) continue;
            const auto& group = names_by_hash[hit->second];
            std::string others;
            for (const auto& n : group) {
                if (n == nm) continue;
                if (!others.empty()) others += "、";
                others += "「" + n + "」";
            }
            core::BuildDiagnostic bd;
            bd.kind = 1;
            bd.code = kDupDiagCode;
            bd.message = "资源内容重复：与 " + others + " 内容相同（MD5 " + hit->second.substr(0, 8) + "）";
            bd.project = proj_name;
            bd.file = d.title;
            bd.line = r + 1;
            app.build_diagnostics.push_back(std::move(bd));
        }
        apply_build_diagnostics_to_editor(app, d);
    }
    rebuild_error_list(app);
}

void reload_open_constants_tab(IdeApp& app) {
    const std::string fresh = ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant);
    for (auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.key == "code:constants" && d.editor != 0) {
            int32_t prev_row = -1, prev_col = -1;
            (void)algui_code_editor_active_cell(d.editor, &prev_row, &prev_col);
            algui::CodeEditor(d.editor).load_source(fresh.c_str());
            if (prev_row >= 0 && prev_row < algui_code_editor_row_count(d.editor)) {
                algui_code_editor_focus_cell(d.editor, prev_row, prev_col >= 0 ? prev_col : 1, 0);
                algui_code_editor_scroll_to_row(d.editor, prev_row);
            }
            d.dirty = false;
            d.unsaved = true;
        }
    }
}

void reload_open_resources_tab(IdeApp& app) {
    const std::string fresh = ec::core::format_resources_source(app.project_doc.raw);
    for (auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.key == "code:resources" && d.editor != 0) {
            int32_t prev_row = -1, prev_col = -1;
            (void)algui_code_editor_active_cell(d.editor, &prev_row, &prev_col);
            algui::CodeEditor(d.editor).load_source(fresh.c_str());
            if (prev_row >= 0 && prev_row < algui_code_editor_row_count(d.editor)) {
                algui_code_editor_focus_cell(d.editor, prev_row, prev_col >= 0 ? prev_col : 1, 0);
                algui_code_editor_scroll_to_row(d.editor, prev_row);
            }
            d.dirty = false;
            d.unsaved = true;
        }
    }
    refresh_resource_duplicate_marks(app);
}

alg_item_model make_string_vec_model(std::vector<std::string>* vec) {
    alg_item_model m{};
    m.struct_size = sizeof(m);
    m.user = vec;
    m.row_count = [](void* u) -> int32_t {
        auto* v = static_cast<std::vector<std::string>*>(u);
        return v ? static_cast<int32_t>(v->size()) : 0;
    };
    m.cell_text = [](void* u, int32_t id, int32_t /*col*/, char* buf, int32_t cap) -> int32_t {
        auto* v = static_cast<std::vector<std::string>*>(u);
        if (!v || id < 0 || static_cast<size_t>(id) >= v->size()) return 0;
        const std::string& s = (*v)[static_cast<size_t>(id)];
        const int32_t n = static_cast<int32_t>(s.size());
        if (buf && cap > 0) {
            const int32_t cp = std::min(n, cap - 1);
            if (cp > 0) std::memcpy(buf, s.data(), static_cast<size_t>(cp));
            buf[cp] = '\0';
        }
        return n;
    };
    return m;
}

void refresh_locate_toolbar(IdeApp& app) {
    bind_active_locate_bar(app);
    if (!app.locate_obj_cb || !app.locate_sub_cb) return;
    app.locate_syncing = true;

    if (app.empty_workspace) {
        app.locate_obj_labels = {"(未打开工程)"};
        app.locate_obj_keys = {""};
        app.locate_obj_asm_idx = {-1};
        const alg_item_model obj_model = make_string_vec_model(&app.locate_obj_labels);
        algui_combo_box_set_model(app.locate_obj_cb, &obj_model);
        algui_combo_box_set_selected(app.locate_obj_cb, 0);

        app.locate_sub_is_events = false;
        app.locate_sub_events.clear();
        app.locate_sub_labels = {"(无活动文档)"};
        app.locate_sub_rows = {-1};
        alg_widget_set_style_number(app.locate_sub_cb, "combo-event-badges", 0.0f, ALG_STYLE_ANY_STATE);
        const alg_item_model sub_model = make_string_vec_model(&app.locate_sub_labels);
        algui_combo_box_set_model(app.locate_sub_cb, &sub_model);
        algui_combo_box_set_selected(app.locate_sub_cb, 0);
        app.locate_syncing = false;
        return;
    }

    // 1) 对象 / 模块列表
    app.locate_obj_labels.clear();
    app.locate_obj_keys.clear();
    app.locate_obj_asm_idx.clear();
    auto push_obj = [&](std::string label, std::string key, int32_t asm_i = -1) {
        app.locate_obj_labels.push_back(std::move(label));
        app.locate_obj_keys.push_back(std::move(key));
        app.locate_obj_asm_idx.push_back(asm_i);
    };
    if (app.has_loaded_project && !is_project_windowless(app)) {
        for (size_t fi = 0; fi < app.project_doc.raw.resource.forms.size(); ++fi) {
            const auto& fm = app.project_doc.raw.resource.forms[fi];
            const std::string fn = fm.name.empty() ? ("窗口" + std::to_string(fi + 1)) : fm.name;
            push_obj(fn + " (设计窗)", "form:" + std::to_string(fi));
        }
    } else if (!app.has_loaded_project) {
        push_obj(app.form_title + " (设计窗)", "form:0");
    }
    if (app.has_loaded_project) {
        const auto& asms = app.project_doc.raw.program.assemblies;
        for (size_t i = 0; i < asms.size(); ++i) {
            const auto& a = asms[i];
            const std::string nm = a.name.empty() ? ("程序集" + std::to_string(i + 1)) : a.name;
            push_obj(nm, i == 0 ? "code:main" : ("code:asm:" + std::to_string(i)), static_cast<int32_t>(i));
        }
    } else {
        push_obj("窗口程序集_启动窗口", "code:main", 0);
    }
    push_obj("全局变量表", "code:globals");
    push_obj("自定义数据类型", "code:datatypes");
    push_obj("动态库命令表", "code:dll");
    push_obj("常量表", "code:constants");
    push_obj("图片与声音资源", "code:resources");

    const alg_item_model obj_model = make_string_vec_model(&app.locate_obj_labels);
    algui_combo_box_set_model(app.locate_obj_cb, &obj_model);
    const int32_t tab_idx = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : 0;
    int32_t sel_obj = 0;
    if (tab_idx >= 0 && static_cast<size_t>(tab_idx) < app.doc_list.size()) {
        const std::string& cur_key = app.doc_list[static_cast<size_t>(tab_idx)].key;
        for (size_t i = 0; i < app.locate_obj_keys.size(); ++i) {
            if (app.locate_obj_keys[i] == cur_key) { sel_obj = static_cast<int32_t>(i); break; }
        }
    }
    algui_combo_box_set_selected(app.locate_obj_cb, sel_obj);

    // 2) 子程序 / 声明快速定位列表（设计窗模式：实时联动当前选中组件的全部事件与已存在高亮）
    app.locate_sub_labels.clear();
    app.locate_sub_rows.clear();
    app.locate_sub_events.clear();
    if (count_visible_doc_tabs(app) == 0) {
        app.locate_sub_is_events = false;
        alg_widget_set_style_number(app.locate_sub_cb, "combo-event-badges", 0.0f, ALG_STYLE_ANY_STATE);
        app.locate_sub_labels.push_back("(无已打开文档)");
        app.locate_sub_rows.push_back(-1);
        const alg_item_model sub_model = make_string_vec_model(&app.locate_sub_labels);
        algui_combo_box_set_model(app.locate_sub_cb, &sub_model);
        algui_combo_box_set_selected(app.locate_sub_cb, 0);
        app.locate_syncing = false;
        return;
    }
    const bool is_code_tab = tab_idx >= 0 && static_cast<size_t>(tab_idx) < app.doc_list.size() &&
                             app.doc_list[static_cast<size_t>(tab_idx)].kind == DocTabInfo::Kind::Code;
    alg_widget ce = is_code_tab ? app.doc_list[static_cast<size_t>(tab_idx)].editor : 0;
    int32_t default_sub_sel = 0;
    if (ce) {
        app.locate_sub_is_events = false;
        alg_widget_set_style_number(app.locate_sub_cb, "combo-event-badges", 0.0f, ALG_STYLE_ANY_STATE);
        const std::string src = export_code_editor_source_utf8(ce);
        const int32_t total_rows = algui_code_editor_row_count(ce);
        int32_t cursor_row = 0;
        auto find_row = [&](const std::string& name) -> int32_t {
            for (int32_t r = cursor_row; r < total_rows; ++r) {
                const char* c0 = algui_code_editor_cell_text(ce, r, 0);
                if (c0 && name == c0) { cursor_row = r + 1; return r; }
            }
            for (int32_t r = 0; r < total_rows; ++r) {
                const char* c0 = algui_code_editor_cell_text(ce, r, 0);
                if (c0 && name == c0) return r;
            }
            return -1;
        };
        static const struct { const char* pfx; const char* tag; } kDecls[] = {
            {".子程序 ",   "子程序"},
            {".DLL命令 ",  "动态库"},
            {".数据类型 ", "类型"},
            {".程序集 ",   "程序集"},
            {".类 ",       "类"},
        };
        bool picked_sub = false;
        for (const auto& raw_ln : core::split_lines_crlf(src, /*strip_bom=*/false)) {
            const std::string_view ln = core::trim_ascii_sv(raw_ln);
            for (const auto& d : kDecls) {
                const std::string_view p(d.pfx);
                if (ln.size() > p.size() && ln.substr(0, p.size()) == p) {
                    const std::string_view rest = ln.substr(p.size());
                    const size_t comma = rest.find(',');
                    const std::string_view nm = core::trim_ascii_sv(
                        (comma == std::string_view::npos) ? rest : rest.substr(0, comma));
                    if (!nm.empty()) {
                        std::string name(nm);
                        const int32_t r = find_row(name);
                        if (r >= 0) {
                            if (!picked_sub && std::strcmp(d.tag, "子程序") == 0) {
                                default_sub_sel = static_cast<int32_t>(app.locate_sub_labels.size());
                                picked_sub = true;
                            }
                            app.locate_sub_labels.push_back(name + " (" + d.tag + ")");
                            app.locate_sub_rows.push_back(r);
                        }
                    }
                    break;
                }
            }
        }
        if (app.locate_sub_labels.empty()) {
            app.locate_sub_labels.push_back("(当前页顶部)");
            app.locate_sub_rows.push_back(0);
        } else {
            int32_t active_r = -1, active_c = 0;
            algui_code_editor_active_cell(ce, &active_r, &active_c);
            if (active_r >= 0) {
                int32_t best_sel = -1;
                for (size_t i = 0; i < app.locate_sub_rows.size(); ++i) {
                    if (app.locate_sub_rows[i] <= active_r) best_sel = static_cast<int32_t>(i);
                }
                if (best_sel >= 0) default_sub_sel = best_sel;
            }
        }
    } else {
        app.locate_sub_is_events = true;
        alg_widget_set_style_number(app.locate_sub_cb, "combo-event-badges", 1.0f, ALG_STYLE_ANY_STATE);
        std::string unit_name = app.form_title.empty() ? std::string("_启动窗口") : app.form_title;
        uint32_t unit_type = core::window_root_type(&app.sdk_meta);
        const auto& units = designer_units(app);
        if (app.prop_grid_multi_mode) {
            app.locate_sub_labels.push_back("多选状态（请单选组件编辑事件）");
            app.locate_sub_rows.push_back(-1);
        } else {
            if (!units.empty() && (using_universal(app) || app.fne_host.core_loaded())) {
                const size_t uidx = (app.selected_live_unit < units.size()) ? app.selected_live_unit : 0u;
                app.locate_sub_unit_idx = uidx;
                unit_name = units[uidx].name;
                unit_type = units[uidx].data_type;
            } else {
                app.locate_sub_unit_idx = 0;
            }
            app.locate_sub_events = (using_universal(app) || (!units.empty() && app.fne_host.core_loaded()))
                ? active_designer(app).unit_events(app, app.locate_sub_unit_idx)
                : core::collect_unit_events(app.sdk_meta, unit_type, unit_name, active_form_assembly_source_utf8(app));
            size_t handled_count = 0;
            for (const auto& ev : app.locate_sub_events) {
                if (!ev.is_separator && ev.handled) ++handled_count;
            }
            if (handled_count > 0) {
                app.locate_sub_labels.push_back(
                    unit_name + " · 事件 (已存在 " + std::to_string(handled_count) + ")");
            } else {
                app.locate_sub_labels.push_back(unit_name + " · 选择加入事件...");
            }
            app.locate_sub_rows.push_back(-1);
            for (const auto& ev : app.locate_sub_events) {
                if (ev.is_separator) {
                    app.locate_sub_labels.push_back(ev.name);
                } else {
                    const auto hname = core::event_handler_name(unit_name, ev.name);
                    app.locate_sub_labels.push_back((ev.handled ? "√ " : "   ") + hname);
                }
                app.locate_sub_rows.push_back(-1);
            }
        }
        default_sub_sel = 0;
    }
    const alg_item_model sub_model = make_string_vec_model(&app.locate_sub_labels);
    algui_combo_box_set_model(app.locate_sub_cb, &sub_model);
    algui_combo_box_set_selected(app.locate_sub_cb, default_sub_sel);
    app.locate_syncing = false;
}

} // namespace easycore_ide
