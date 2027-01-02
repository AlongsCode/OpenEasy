#include "ide_code_workspace_internal.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <wincodec.h>
#endif

namespace easycore_ide {

// ---- 代码编辑器背景图 / 动画 GIF / 外观配置与自动保存 --------------------------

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
            if (!a || !a->has_loaded_project || a->safe_view_only || is_debug_readonly(*a)) return;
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

} // namespace easycore_ide
