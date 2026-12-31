// ============================================================================
// AlGUI 桌面高级扩展：通用跨平台对话框、系统托盘、农历换算、弹出菜单与真多窗口
//
// 新增 2 个原生 EDK RAII 封装对象（固定索引 4..5，紧随画布/路径/弹簧/图像）：
//   - 类型 4: 弹出菜单 (PopupMenu)  —— 多级右键/上下文菜单对象（支持快捷键、勾选、禁用与同步/异步弹出）
//   - 类型 5: 子窗口   (SubWindow)  —— 跨平台多窗口与模态弹窗对象（支持 JSON+CSS、事件绑定、模态等待与截图）
//
// 新增全局命令（槽位 107..120）：
//   - 公历转农历 / 打开文件框 / 保存文件框 / 选择目录框 / 选择字体框 / 弹出消息框
//   - 置托盘图标 / 移除托盘图标 / 绑定托盘事件 / 取系统深浅模式
//   - 置状态条面板文本 / 取状态条面板文本 / 取列表框行勾选 / 置列表框行勾选
// ============================================================================

#include <algui/algui_desktop.h>
#include <algui/algui_dialogs.h>
#include <algui/algui_fields.h>
#include <algui/algui_list_view.h>
#include <algui/algui_navigation.h>
#include <algui/algui_popup.h>

#ifdef _WIN32
#include <windows.h>
#include <wincodec.h>
#endif

#include <functional>

namespace {

constexpr abi::data_type_t kTypePopupMenu = abi::local_type(4);
constexpr abi::data_type_t kTypeSubWindow = abi::local_type(5);

// ----------------------------------------------------------------------------
// 跨线程安全执行 + 模态阻塞桥接（UI 线程走 alg_engine_run_modal，异步线程用 CV 等待）
// ----------------------------------------------------------------------------

struct TrayCallbacks {
    std::mutex mu;
    Handler on_click = nullptr;
    Handler on_double_click = nullptr;
    Handler on_context = nullptr;
    int32_t last_x = 0;
    int32_t last_y = 0;
    bool hooked = false;
};

TrayCallbacks& tray_state() {
    static TrayCallbacks st;
    return st;
}

void ALG_CALL on_main_desktop_event(alg_window, int32_t event, int32_t x, int32_t y, void*) {
    Handler fn = nullptr;
    {
        auto& st = tray_state();
        std::lock_guard<std::mutex> lock(st.mu);
        st.last_x = x;
        st.last_y = y;
        if (event == ALG_DESKTOP_TRAY_CLICK) fn = st.on_click;
        else if (event == ALG_DESKTOP_TRAY_DOUBLE_CLICK) fn = st.on_double_click;
        else if (event == ALG_DESKTOP_TRAY_CONTEXT) fn = st.on_context;
    }
    if (fn) fn();
}

void reset_desktop_ext_runtime() {
    auto& st = tray_state();
    std::lock_guard<std::mutex> lock(st.mu);
    st.on_click = nullptr;
    st.on_double_click = nullptr;
    st.on_context = nullptr;
    st.hooked = false;
}

bool is_ui_thread_active() noexcept {
    return current != nullptr;
}

// 在 UI 线程中执行打开回调并等待完成标志（UI 线程走嵌套模态泵，非 UI 线程封送到 UI 线程并用 CV 等待）
template <typename OpenFn>
bool run_modal_dialog_bridge(const std::shared_ptr<CanvasRuntime>& rt, OpenFn&& open_on_ui) {
    if (!rt || !rt->alive.load(std::memory_order_acquire)) return false;

    struct ModalWait {
        std::mutex mu;
        std::condition_variable cv;
        std::atomic<bool> done{false};
        bool opened = false;
    };
    auto wait = std::make_shared<ModalWait>();
    auto finish = [wait]() {
        {
            std::lock_guard<std::mutex> lock(wait->mu);
            wait->done.store(true, std::memory_order_release);
        }
        wait->cv.notify_all();
    };

    if (is_ui_thread_active()) {
        alg_engine eng = current->engine;
        alg_window owner = current->window;
        if (!eng || !owner) return false;
        if (!open_on_ui(eng, owner, finish)) return false;
        auto pred = [](void* u) -> int32_t {
            auto* w = static_cast<ModalWait*>(u);
            return (w && !w->done.load(std::memory_order_acquire)) ? 1 : 0;
        };
        (void)alg_engine_run_modal(eng, pred, wait.get());
        return wait->done.load(std::memory_order_acquire);
    }

    // 非 UI 线程（例如 @异步 协程工作线程）：投递到 UI 线程打开，然后无阻塞挂起等待结果
    using OpenFnCopy = std::decay_t<OpenFn>;
    struct PostOpen {
        std::shared_ptr<CanvasRuntime> rt;
        std::shared_ptr<ModalWait> wait;
        OpenFnCopy fn;
        std::function<void()> finish;
    };
    auto* job = new PostOpen{rt, wait, std::forward<OpenFn>(open_on_ui), finish};
    auto exec = [](void* raw) {
        auto* j = static_cast<PostOpen*>(raw);
        if (!j || !j->rt || !j->rt->alive.load(std::memory_order_acquire) || !j->rt->engine || !j->rt->window) {
            if (j && j->finish) j->finish();
            return;
        }
        if (!j->fn(j->rt->engine, j->rt->window, j->finish)) {
            j->finish();
        }
    };
    auto rel = [](void* raw) { delete static_cast<PostOpen*>(raw); };

    alg_engine eng = 0;
    {
        std::lock_guard<std::mutex> lock(rt->mtx);
        eng = rt->engine;
    }
    if (!eng || !alg_engine_post_ex(eng, exec, job, rel)) {
        delete job;
        return false;
    }
    std::unique_lock<std::mutex> lock(wait->mu);
    wait->cv.wait(lock, [&]() {
        return wait->done.load(std::memory_order_acquire) || !rt->alive.load(std::memory_order_acquire);
    });
    return wait->done.load(std::memory_order_acquire);
}

// 解析窗体 JSON 中的标题 / 宽高 / 背景色
struct ParsedWindowMeta {
    std::string title = "子窗口";
    int32_t width = 420;
    int32_t height = 300;
    alg_color bg{247, 249, 252, 255};
};

ParsedWindowMeta parse_window_meta_json(const char* layout_json) {
    ParsedWindowMeta meta;
    if (!layout_json || !*layout_json) return meta;
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> parsed(
        yyjson_read(layout_json, std::strlen(layout_json), 0), yyjson_doc_free);
    auto* root = parsed ? yyjson_doc_get_root(parsed.get()) : nullptr;
    auto* node = yyjson_obj_get(root, "window");
    if (!node) return meta;
    if (const char* t = yyjson_get_str(yyjson_obj_get(node, "title")); t && *t) meta.title = t;
    const auto w = yyjson_get_sint(yyjson_obj_get(node, "width"));
    const auto h = yyjson_get_sint(yyjson_obj_get(node, "height"));
    if (w > 0) meta.width = static_cast<int32_t>(std::clamp<int64_t>(w, 80, 8192));
    if (h > 0) meta.height = static_cast<int32_t>(std::clamp<int64_t>(h, 60, 8192));
    if (auto* st = yyjson_obj_get(node, "style")) {
        if (const char* bg_s = yyjson_get_str(yyjson_obj_get(st, "background-color")); bg_s && *bg_s) {
            alg_color c{};
            if (algui_color_parse(bg_s, &c)) meta.bg = c;
        }
    }
    return meta;
}

// 生成 32x32 预乘 BGRA 现代圆角品牌默认托盘图标（零外部文件依赖）
std::vector<uint8_t> make_default_tray_icon_bgra32() {
    constexpr int W = 32, H = 32;
    std::vector<uint8_t> px(static_cast<size_t>(W * H * 4), 0);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const float fx = static_cast<float>(x) + 0.5f;
            const float fy = static_cast<float>(y) + 0.5f;
            const float dx = std::max(0.0f, std::fabs(fx - 16.0f) - 9.0f);
            const float dy = std::max(0.0f, std::fabs(fy - 16.0f) - 9.0f);
            const float dist = std::sqrt(dx * dx + dy * dy) - 6.0f;
            if (dist > 0.7f) continue;
            const float cov = std::clamp(0.7f - dist, 0.0f, 1.0f);
            const float t = (fx + fy) / 64.0f;
            float r = 37.0f + (124.0f - 37.0f) * t;
            float g = 99.0f + (58.0f - 99.0f) * t;
            float b = 235.0f + (237.0f - 235.0f) * t;
            // 中心亮白几何环
            const float rc = std::sqrt((fx - 16.0f) * (fx - 16.0f) + (fy - 16.0f) * (fy - 16.0f));
            if (rc >= 4.2f && rc <= 7.8f) {
                r = 248.0f; g = 250.0f; b = 255.0f;
            }
            const uint8_t a = static_cast<uint8_t>(std::lround(cov * 255.0f));
            const size_t idx = static_cast<size_t>((y * W + x) * 4);
            px[idx + 0] = static_cast<uint8_t>(std::lround(b * cov));
            px[idx + 1] = static_cast<uint8_t>(std::lround(g * cov));
            px[idx + 2] = static_cast<uint8_t>(std::lround(r * cov));
            px[idx + 3] = a;
        }
    }
    return px;
}

// 从外部图片文件（PNG/ICO/BMP/JPG/GIF）解码并缩放为 32x32 预乘 BGRA；失败返回空数组并回退默认图标
std::vector<uint8_t> load_tray_icon_file_bgra32(const std::string& path_utf8) {
#ifdef _WIN32
    if (path_utf8.empty()) return {};
    const int wlen = MultiByteToWideChar(CP_UTF8, 0, path_utf8.c_str(), -1, nullptr, 0);
    if (wlen <= 1) return {};
    std::wstring wpath(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path_utf8.c_str(), -1, wpath.data(), wlen);

    const HRESULT hr_co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool did_co = SUCCEEDED(hr_co);
    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICBitmapScaler* scaler = nullptr;
    IWICFormatConverter* conv = nullptr;
    std::vector<uint8_t> out;

    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&factory))) && factory &&
        SUCCEEDED(factory->CreateDecoderFromFilename(wpath.c_str(), nullptr, GENERIC_READ,
                                                     WICDecodeMetadataCacheOnLoad, &decoder)) && decoder &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && frame &&
        SUCCEEDED(factory->CreateBitmapScaler(&scaler)) && scaler &&
        SUCCEEDED(scaler->Initialize(frame, 32, 32, WICBitmapInterpolationModeFant)) &&
        SUCCEEDED(factory->CreateFormatConverter(&conv)) && conv &&
        SUCCEEDED(conv->Initialize(scaler, GUID_WICPixelFormat32bppPBGRA,
                                   WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        out.resize(32u * 32u * 4u, 0);
        if (FAILED(conv->CopyPixels(nullptr, 32u * 4u, static_cast<UINT>(out.size()), out.data()))) {
            out.clear();
        }
    }
    if (conv) conv->Release();
    if (scaler) scaler->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (factory) factory->Release();
    if (did_co) CoUninitialize();
    return out;
#else
    (void)path_utf8;
    return {};
#endif
}

// ============================================================================
// 全局命令实现（槽位 107..120）
// ============================================================================

// 107: 公历转农历(年, 月, 日, [格式]) -> 文本型
void cmd_solar_to_lunar(Value* out, int count, Value* args) {
    if (!out) return;
    const int32_t y = arg_int(args, count, 0, 2026);
    const int32_t m = arg_int(args, count, 1, 1);
    const int32_t d = arg_int(args, count, 2, 1);
    const int32_t fmt = arg_int(args, count, 3, 0);
    alg_lunar_date ld{};
    if (!algui_date_to_lunar(y, m, d, &ld)) {
        out->m_pText = edk::host::clone_text("");
        return;
    }
    std::string res;
    switch (fmt) {
    case 1: {
        const char* sp = std::strchr(ld.full_label_utf8, ' ');
        res = sp ? std::string(sp + 1) : std::string(ld.day_label_utf8);
        break;
    }
    case 2:
        res = ld.day_label_utf8;
        break;
    case 3:
        res = std::string(ld.ganzhi_utf8) + ld.zodiac_utf8 + "年";
        break;
    case 4: {
        char buf[640];
        std::snprintf(buf, sizeof(buf),
            "{\"lunarYear\":%d,\"lunarMonth\":%d,\"lunarDay\":%d,\"isLeap\":%s,"
            "\"weekday\":%d,\"monthDays\":%d,\"yearDays\":%d,"
            "\"solarTerm\":%d,\"solarTermName\":\"%s\",\"isFestival\":%s,\"festival\":\"%s\","
            "\"ganzhi\":\"%s\",\"zodiac\":\"%s\",\"monthLabel\":\"%s\",\"lunarDayText\":\"%s\","
            "\"dayLabel\":\"%s\",\"fullLabel\":\"%s\"}",
            ld.lunar_year, ld.lunar_month, ld.lunar_day, ld.is_leap ? "true" : "false",
            ld.weekday, ld.month_days, ld.year_days,
            ld.solar_term, ld.solar_term_utf8, ld.is_festival ? "true" : "false", ld.festival_utf8,
            ld.ganzhi_utf8, ld.zodiac_utf8, ld.month_label_utf8, ld.lunar_day_utf8,
            ld.day_label_utf8, ld.full_label_utf8);
        res = buf;
        break;
    }
    default:
        res = ld.full_label_utf8;
        break;
    }
    out->m_pText = edk::host::clone_text(res);
}

// 153: 农历转公历(农历年, 农历月, 农历日, [是否闰月]) -> 文本型 ("YYYY-MM-DD"，无效返回空)
void cmd_lunar_to_solar(Value* out, int count, Value* args) {
    if (!out) return;
    const int32_t ly = arg_int(args, count, 0, 2026);
    const int32_t lm = arg_int(args, count, 1, 1);
    const int32_t ld = arg_int(args, count, 2, 1);
    const int32_t is_leap = arg_bool(args, count, 3, false) ? 1 : 0;
    int32_t y = 0, m = 0, d = 0;
    if (!algui_lunar_to_date(ly, lm, ld, is_leap, &y, &m, &d)) {
        out->m_pText = edk::host::clone_text("");
        return;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", y, m, d);
    out->m_pText = edk::host::clone_text(buf);
}

// 154: 取农历闰月(农历年) -> 整数型 (1..12，无闰月返回 0)
void cmd_lunar_leap_month(Value* out, int count, Value* args) {
    if (!out) return;
    out->m_int = algui_lunar_leap_month(arg_int(args, count, 0, 2026));
}

// 155: 取农历月天数(农历年, 农历月, [是否闰月]) -> 整数型 (29 或 30，无效返回 0)
void cmd_lunar_month_days(Value* out, int count, Value* args) {
    if (!out) return;
    const int32_t ly = arg_int(args, count, 0, 2026);
    const int32_t lm = arg_int(args, count, 1, 1);
    const int32_t is_leap = arg_bool(args, count, 2, false) ? 1 : 0;
    out->m_int = algui_lunar_month_days(ly, lm, is_leap);
}

// 内部通用文件/保存/目录对话框实现（基于 algui.file_dialog + 独立模态窗口）
std::string run_file_dialog_common(int32_t mode, const char* title, const char* init_dir,
                                   const char* filters, const char* init_file, const char* def_ext) {
    auto rt = acquire_canvas_rt();
    if (!rt) return {};

    struct FileDlgResultBox {
        std::string path;
        alg_window win = 0;
        std::function<void()> finish;
        bool finished = false;
    };
    auto box = std::make_shared<FileDlgResultBox>();

    const std::string s_title = (title && *title)
        ? std::string(title)
        : (mode == ALGUI_FILE_DLG_SAVE ? "保存文件"
           : (mode == ALGUI_FILE_DLG_FOLDER ? "选择文件夹" : "打开文件"));
    const std::string s_dir = init_dir ? init_dir : "";
    const std::string s_filters = filters ? filters : "";
    const std::string s_file = init_file ? init_file : "";
    const std::string s_ext = def_ext ? def_ext : "";

    run_modal_dialog_bridge(rt, [&](alg_engine eng, alg_window owner, std::function<void()> finish) -> bool {
        box->finish = std::move(finish);
        uint32_t ofn_flags = ALG_OFN_HIDEREADONLY;
        if (mode == ALGUI_FILE_DLG_OPEN) ofn_flags |= ALG_OFN_FILEMUSTEXIST;
        else if (mode == ALGUI_FILE_DLG_SAVE) ofn_flags |= ALG_OFN_OVERWRITEPROMPT;
        else ofn_flags |= ALG_OFN_PATHMUSTEXIST;

        int32_t w = 680, h = 440;
        algui_file_dialog_measure(ofn_flags, &w, &h);
        w = std::clamp(w, 560, 820);
        h = std::clamp(h, 380, 560);

        alg_window_desc wd{};
        wd.struct_size = sizeof(wd);
        wd.title_utf8 = s_title.c_str();
        wd.width = w;
        wd.height = h;
        wd.flags = ALG_WINDOW_RESIZABLE | ALG_WINDOW_MODAL;
        wd.owner = owner;
        alg_window dwin = alg_window_create(eng, &wd);
        if (!dwin) return false;
        box->win = dwin;
        alg_window_set_background_color(dwin, alg_color{245, 247, 250, 255});

        alg_widget root = alg_window_root(dwin);
        alg_file_dialog_desc fdd{};
        fdd.struct_size = sizeof(fdd);
        fdd.mode = mode;
        fdd.flags = ofn_flags;
        fdd.title_utf8 = s_title.c_str();
        fdd.initial_dir_utf8 = s_dir.empty() ? nullptr : s_dir.c_str();
        fdd.initial_file_utf8 = s_file.empty() ? nullptr : s_file.c_str();
        fdd.filters_utf8 = s_filters.empty() ? nullptr : s_filters.c_str();
        fdd.filter_index = 0;
        fdd.default_ext_utf8 = s_ext.empty() ? nullptr : s_ext.c_str();
        fdd.view_mode = -1;

        auto* box_ptr = new std::shared_ptr<FileDlgResultBox>(box);
        alg_widget fd = algui_file_dialog_create(
            root, &fdd,
            [](alg_widget, const alg_file_dialog_result* res, void* u) {
                auto* holder = static_cast<std::shared_ptr<FileDlgResultBox>*>(u);
                if (!holder || !*holder) return;
                auto b = *holder;
                if (res && res->accepted && res->path_utf8[0] != '\0') {
                    b->path = res->path_utf8;
                }
                if (!b->finished) {
                    b->finished = true;
                    if (b->win) alg_window_request_close(b->win);
                    if (b->finish) b->finish();
                }
            },
            box_ptr);
        if (!fd) {
            delete box_ptr;
            alg_window_destroy(dwin);
            return false;
        }
        alg_widget_set_style_color_all(fd, ALG_STYLE_BACKGROUND, alg_color{245, 247, 250, 255});
        alg_widget_set_style_color_all(fd, ALG_STYLE_TEXT_COLOR, alg_color{24, 28, 36, 255});
        alg_widget_set_style_color_all(fd, ALG_STYLE_BORDER_COLOR, alg_color{208, 214, 224, 255});
        alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_SURFACE, alg_color{255, 255, 255, 255});
        alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_BUTTON_BG, alg_color{255, 255, 255, 255});
        alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_ACCENT, alg_color{37, 99, 235, 255});
        const alg_rect rb = alg_widget_get_bounds(root);
        alg_widget_set_bounds(fd, &rb);
        alg_window_on_resize(
            dwin,
            [](alg_window w, float, float, void* u) {
                if (alg_widget dlg = alg_widget_from_user(u)) {
                    const alg_rect r = alg_widget_get_bounds(alg_window_root(w));
                    alg_widget_set_bounds(dlg, &r);
                }
            },
            alg_widget_to_user(fd));
        alg_window_on_close(
            dwin,
            [](alg_window, void* u) {
                auto* holder = static_cast<std::shared_ptr<FileDlgResultBox>*>(u);
                if (holder) {
                    auto b = *holder;
                    delete holder;
                    if (b && !b->finished) {
                        b->finished = true;
                        if (b->finish) b->finish();
                    }
                }
            },
            box_ptr);
        alg_window_show(dwin);
        return true;
    });
    return box->path;
}

// 108: 打开文件框([标题], [初始目录], [过滤器], [默认文件名]) -> 文本型
void cmd_open_file_dialog(Value* out, int count, Value* args) {
    if (!out) return;
    const std::string p = run_file_dialog_common(
        ALGUI_FILE_DLG_OPEN,
        arg_cstr(args, count, 0),
        arg_cstr(args, count, 1),
        arg_cstr(args, count, 2),
        arg_cstr(args, count, 3),
        nullptr);
    out->m_pText = edk::host::clone_text(p);
}

// 109: 保存文件框([标题], [初始目录], [过滤器], [默认文件名], [默认后缀]) -> 文本型
void cmd_save_file_dialog(Value* out, int count, Value* args) {
    if (!out) return;
    const std::string p = run_file_dialog_common(
        ALGUI_FILE_DLG_SAVE,
        arg_cstr(args, count, 0),
        arg_cstr(args, count, 1),
        arg_cstr(args, count, 2),
        arg_cstr(args, count, 3),
        arg_cstr(args, count, 4));
    out->m_pText = edk::host::clone_text(p);
}

// 110: 选择目录框([标题], [初始目录]) -> 文本型
void cmd_select_folder_dialog(Value* out, int count, Value* args) {
    if (!out) return;
    const std::string p = run_file_dialog_common(
        ALGUI_FILE_DLG_FOLDER,
        arg_cstr(args, count, 0),
        arg_cstr(args, count, 1),
        nullptr, nullptr, nullptr);
    out->m_pText = edk::host::clone_text(p);
}

// 111: 选择字体框([初始字体], [初始字号], [粗体], [斜体]) -> 文本型 ("字体名|字号|粗体|斜体|#RRGGBB")
void cmd_select_font_dialog(Value* out, int count, Value* args) {
    if (!out) return;
    auto rt = acquire_canvas_rt();
    if (!rt) { out->m_pText = edk::host::clone_text(""); return; }

    const char* init_fam = arg_cstr(args, count, 0);
    const int32_t init_pt = arg_int(args, count, 1, 12);
    const bool init_bold = arg_bool(args, count, 2, false);
    const bool init_italic = arg_bool(args, count, 3, false);

    struct FontBox {
        std::string result;
        alg_window win = 0;
        alg_widget popup = 0;
        std::function<void()> finish;
        bool finished = false;
    };
    auto box = std::make_shared<FontBox>();

    run_modal_dialog_bridge(rt, [&](alg_engine eng, alg_window owner, std::function<void()> finish) -> bool {
        box->finish = std::move(finish);
        int32_t fw = 480, fh = 380;
        algui_font_dialog_measure(&fw, &fh);
        fw = std::max(fw, 440);
        fh = std::max(fh, 340);

        alg_window_desc wd{};
        wd.struct_size = sizeof(wd);
        wd.title_utf8 = "选择字体";
        wd.width = fw;
        wd.height = fh;
        wd.flags = ALG_WINDOW_FIXED_SIZE | ALG_WINDOW_MODAL;
        wd.owner = owner;
        alg_window dwin = alg_window_create(eng, &wd);
        if (!dwin) return false;
        box->win = dwin;
        alg_window_set_background_color(dwin, alg_color{245, 247, 250, 255});

        alg_widget root = alg_window_root(dwin);
        const alg_rect rb = alg_widget_get_bounds(root);
        alg_popup_desc pd{};
        pd.struct_size = sizeof(pd);
        pd.owner = root;
        pd.x = rb.x; pd.y = rb.y;
        pd.w = rb.w;
        pd.h = rb.h;
        pd.close_on_outside = 0;
        alg_widget panel = algui_popup_open(&pd);
        if (!panel) {
            alg_window_destroy(dwin);
            return false;
        }
        alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_PAD, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, alg_color{0, 0, 0, 0});
        box->popup = panel;

        alg_font_desc fd{};
        fd.struct_size = sizeof(fd);
        if (init_fam && *init_fam) {
            const size_t n = std::min(sizeof(fd.family_utf8) - 1, std::strlen(init_fam));
            std::memcpy(fd.family_utf8, init_fam, n);
        }
        fd.point_size10 = std::clamp(init_pt, 6, 144) * 10;
        fd.weight = init_bold ? 700 : 400;
        fd.italic = init_italic ? 1 : 0;
        fd.color = alg_color{24, 28, 36, 255};
        fd.flags = ALG_FONT_EFFECTS | ALG_FONT_CHINESE_SIZE;

        auto* holder = new std::shared_ptr<FontBox>(box);
        alg_widget dlg = algui_font_dialog_create(
            panel, &fd,
            [](alg_widget, int32_t ev, const alg_font_desc* res, void* u) {
                auto* h = static_cast<std::shared_ptr<FontBox>*>(u);
                if (!h || !*h) return;
                auto b = *h;
                if (ev == ALGUI_FONT_DIALOG_OK && res) {
                    char buf[256];
                    std::snprintf(buf, sizeof(buf), "%s|%d|%d|%d|#%02X%02X%02X",
                                  res->family_utf8,
                                  std::max(1, res->point_size10 / 10),
                                  res->weight >= 600 ? 1 : 0,
                                  res->italic ? 1 : 0,
                                  unsigned(res->color.r), unsigned(res->color.g), unsigned(res->color.b));
                    b->result = buf;
                }
                if (ev != ALGUI_FONT_DIALOG_APPLY && !b->finished) {
                    b->finished = true;
                    if (b->popup) { algui_popup_close(b->popup); b->popup = 0; }
                    if (b->win) alg_window_request_close(b->win);
                    if (b->finish) b->finish();
                }
            },
            holder);
        if (!dlg) {
            delete holder;
            algui_popup_close(panel);
            alg_window_destroy(dwin);
            return false;
        }
        alg_widget_set_bounds(dlg, &rb);
        alg_window_on_close(
            dwin,
            [](alg_window, void* u) {
                auto* h = static_cast<std::shared_ptr<FontBox>*>(u);
                if (h) {
                    auto b = *h;
                    delete h;
                    if (b && !b->finished) {
                        b->finished = true;
                        if (b->popup) { algui_popup_close(b->popup); b->popup = 0; }
                        if (b->finish) b->finish();
                    }
                }
            },
            holder);
        alg_window_show(dwin);
        return true;
    });
    out->m_pText = edk::host::clone_text(box->result);
}

// 112: 弹出消息框(主标题, [正文内容], [窗口标题], [按钮组合], [展开详情], [勾选提示]) -> 整数型
void cmd_message_dialog(Value* out, int count, Value* args) {
    int32_t clicked = 0;
    auto rt = acquire_canvas_rt();
    const char* instruction = arg_cstr(args, count, 0);
    const char* content = arg_cstr(args, count, 1);
    const char* title = arg_cstr(args, count, 2);
    const int32_t btn_preset = arg_int(args, count, 3, 1);
    const char* expanded = arg_cstr(args, count, 4);
    const char* verify = arg_cstr(args, count, 5);

    int32_t common_btns = ALG_MDLG_BUTTON_OK;
    int32_t cancel_id = ALG_MDLG_BUTTON_OK;
    switch (btn_preset) {
    case 0:
    case 1: common_btns = ALG_MDLG_BUTTON_OK; cancel_id = ALG_MDLG_BUTTON_OK; break;
    case 2: common_btns = ALG_MDLG_BUTTON_OK | ALG_MDLG_BUTTON_CANCEL; cancel_id = ALG_MDLG_BUTTON_CANCEL; break;
    case 3: common_btns = ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO; cancel_id = ALG_MDLG_BUTTON_NO; break;
    case 4: common_btns = ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO | ALG_MDLG_BUTTON_CANCEL; cancel_id = ALG_MDLG_BUTTON_CANCEL; break;
    case 5: common_btns = ALG_MDLG_BUTTON_RETRY | ALG_MDLG_BUTTON_CANCEL; cancel_id = ALG_MDLG_BUTTON_CANCEL; break;
    default:
        common_btns = btn_preset;
        cancel_id = (btn_preset & ALG_MDLG_BUTTON_CANCEL) ? ALG_MDLG_BUTTON_CANCEL : 0;
        break;
    }

    struct MsgBox {
        int32_t button_id = 0;
        alg_window win = 0;
        alg_widget popup = 0;
        std::function<void()> finish;
        bool finished = false;
    };
    auto box = std::make_shared<MsgBox>();

    const std::string s_inst = instruction ? instruction : "提示";
    const std::string s_body = content ? content : "";
    const std::string s_title = (title && *title) ? title : "提示";
    const std::string s_exp = expanded ? expanded : "";
    const std::string s_ver = verify ? verify : "";

    run_modal_dialog_bridge(rt, [&](alg_engine eng, alg_window owner, std::function<void()> finish) -> bool {
        box->finish = std::move(finish);
        const int32_t dw = 400;
        int32_t dh = (!s_exp.empty() || !s_ver.empty()) ? 216 : (!s_body.empty() ? 160 : 108);
        if (!s_body.empty()) {
            int32_t lines = 1;
            for (char ch : s_body) if (ch == '\n') ++lines;
            if (lines > 3) dh = std::clamp(dh + (lines - 3) * 20, dh, 460);
        }

        alg_window_desc wd{};
        wd.struct_size = sizeof(wd);
        wd.title_utf8 = s_title.c_str();
        wd.width = dw;
        wd.height = dh;
        wd.flags = ALG_WINDOW_FIXED_SIZE | ALG_WINDOW_MODAL;
        wd.owner = owner;
        alg_window dwin = alg_window_create(eng, &wd);
        if (!dwin) return false;
        box->win = dwin;
        alg_window_set_background_color(dwin, alg_color{255, 255, 255, 255});

        alg_widget root = alg_window_root(dwin);
        const alg_rect rb = alg_widget_get_bounds(root);
        alg_popup_desc pd{};
        pd.struct_size = sizeof(pd);
        pd.owner = root;
        pd.x = rb.x; pd.y = rb.y;
        pd.w = rb.w;
        pd.h = rb.h;
        pd.close_on_outside = 0;
        alg_widget panel = algui_popup_open(&pd);
        if (!panel) {
            alg_window_destroy(dwin);
            return false;
        }
        alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_PAD, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG, alg_color{255, 255, 255, 255});
        alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, alg_color{0, 0, 0, 0});
        box->popup = panel;

        alg_message_dialog_desc md{};
        md.struct_size = sizeof(md);
        md.title = nullptr;
        md.instruction = s_inst.c_str();
        md.content = s_body.empty() ? nullptr : s_body.c_str();
        md.common_buttons = common_btns;
        md.cancel_button_id = cancel_id;
        md.expanded_text = s_exp.empty() ? nullptr : s_exp.c_str();
        md.verification_text = s_ver.empty() ? nullptr : s_ver.c_str();

        alg_widget dlg = algui_message_dialog_create(panel, &md);
        if (!dlg) {
            algui_popup_close(panel);
            alg_window_destroy(dwin);
            return false;
        }
        alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MIN_W, rb.w, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MAX_W, rb.w, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MIN_H, rb.h, ALG_STYLE_ANY_STATE);
        alg_widget_set_bounds(dlg, &rb);
        alg_widget_set_focus(dlg);

        auto* holder = new std::shared_ptr<MsgBox>(box);
        algui_message_dialog_on_result(
            dlg,
            [](alg_widget, int32_t ev, int32_t value, void* u) {
                if (ev != ALG_MDLG_EVENT_BUTTON_CLICKED) return;
                auto* h = static_cast<std::shared_ptr<MsgBox>*>(u);
                if (!h || !*h) return;
                auto b = *h;
                b->button_id = value;
                if (!b->finished) {
                    b->finished = true;
                    b->popup = 0; // mdlg_finish 自动关闭顶层弹层
                    if (b->win) alg_window_request_close(b->win);
                    if (b->finish) b->finish();
                }
            },
            holder);
        alg_window_on_close(
            dwin,
            [](alg_window, void* u) {
                auto* h = static_cast<std::shared_ptr<MsgBox>*>(u);
                if (h) {
                    auto b = *h;
                    delete h;
                    if (b && !b->finished) {
                        b->finished = true;
                        if (b->popup) { algui_popup_close(b->popup); b->popup = 0; }
                        if (b->finish) b->finish();
                    }
                }
            },
            holder);
        alg_window_show(dwin);
        return true;
    });
    clicked = box->button_id;
    if (out) out->m_int = clicked;
}

// 113: 置托盘图标(提示文本, [图标文件路径]) -> 逻辑型
void cmd_set_tray_icon(Value* out, int count, Value* args) {
    bool ok = false;
    const char* tip = arg_cstr(args, count, 0);
    const char* icon_path = arg_cstr(args, count, 1);
    auto rt = acquire_canvas_rt();
    if (rt && rt->alive.load(std::memory_order_acquire)) {
        std::string tip_s = tip ? tip : "";
        std::string path_s = icon_path ? icon_path : "";
        run_on_ui_sync(rt, [&]() {
            if (!rt->window || !rt->engine) return;
            std::vector<uint8_t> bgra;
            int32_t iw = 32, ih = 32;
            if (!path_s.empty()) {
                bgra = load_tray_icon_file_bgra32(path_s);
            }
            if (bgra.size() != static_cast<size_t>(iw * ih * 4)) {
                bgra = make_default_tray_icon_bgra32();
            }
            ok = alg_window_set_tray_icon(rt->window, bgra.data(), iw, ih, tip_s.c_str()) != 0;
            if (ok) {
                auto& st = tray_state();
                std::lock_guard<std::mutex> lock(st.mu);
                if (!st.hooked) {
                    alg_window_on_desktop_event(rt->window, &on_main_desktop_event, nullptr);
                    st.hooked = true;
                }
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

// 114: 移除托盘图标()
void cmd_remove_tray_icon(Value*, int, Value*) {
    auto rt = acquire_canvas_rt();
    if (rt && rt->alive.load(std::memory_order_acquire)) {
        run_on_ui_sync(rt, [&]() {
            if (rt->window) alg_window_remove_tray_icon(rt->window);
        });
    }
}

// 115: 绑定托盘事件(事件类型, 事件子程序) -> 逻辑型 (1=单击, 2=双击, 3=右键)
void cmd_bind_tray_event(Value* out, int count, Value* args) {
    bool ok = false;
    const int32_t kind = arg_int(args, count, 0, 1);
    Handler fn = (count >= 2 && args && args[1].m_dwSubCodeAdr)
        ? reinterpret_cast<Handler>(args[1].m_dwSubCodeAdr)
        : nullptr;
    if (kind >= 1 && kind <= 3) {
        {
            auto& st = tray_state();
            std::lock_guard<std::mutex> lock(st.mu);
            if (kind == 1) st.on_click = fn;
            else if (kind == 2) st.on_double_click = fn;
            else if (kind == 3) st.on_context = fn;
        }
        auto rt = acquire_canvas_rt();
        if (rt && rt->alive.load(std::memory_order_acquire)) {
            run_on_ui_sync(rt, [&]() {
                if (!rt->window) return;
                auto& st = tray_state();
                std::lock_guard<std::mutex> lock(st.mu);
                if (!st.hooked) {
                    alg_window_on_desktop_event(rt->window, &on_main_desktop_event, nullptr);
                    st.hooked = true;
                }
            });
        }
        ok = true;
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

// 116: 取系统深浅模式() -> 整数型 (1=浅色, 2=深色, 0=未知)
void cmd_get_system_theme(Value* out, int, Value*) {
    int32_t theme = 0;
    auto rt = acquire_canvas_rt();
    if (rt && rt->alive.load(std::memory_order_acquire)) {
        run_on_ui_sync(rt, [&]() {
            if (rt->window) theme = alg_window_system_theme(rt->window);
        });
    }
    if (out) out->m_int = theme;
}

// 117: 置状态条面板文本(组件名称, 面板索引, 文本) -> 逻辑型
void cmd_set_statusbar_panel_text(Value* out, int count, Value* args) {
    bool ok = false;
    const char* name = arg_cstr(args, count, 0);
    const int32_t idx = arg_int(args, count, 1, 0);
    const char* text = arg_cstr(args, count, 2);
    auto rt = acquire_canvas_rt();
    if (name && *name && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string n_s(name);
        std::string t_s(text ? text : "");
        run_on_ui_sync(rt, [&]() {
            if (!rt->document) return;
            if (alg_widget w = alg_decl_find(rt->document, n_s.c_str())) {
                algui_status_bar_set_panel_text(w, idx, t_s.c_str());
                ok = true;
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

// 118: 取状态条面板文本(组件名称, 面板索引) -> 文本型
void cmd_get_statusbar_panel_text(Value* out, int count, Value* args) {
    if (!out) return;
    std::string res;
    const char* name = arg_cstr(args, count, 0);
    const int32_t idx = arg_int(args, count, 1, 0);
    auto rt = acquire_canvas_rt();
    if (name && *name && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string n_s(name);
        run_on_ui_sync(rt, [&]() {
            if (!rt->document) return;
            if (alg_widget w = alg_decl_find(rt->document, n_s.c_str())) {
                const char* t = algui_status_bar_panel_text(w, idx);
                if (t) res = t;
            }
        });
    }
    out->m_pText = edk::host::clone_text(res);
}

// 119: 取列表框行勾选(组件名称, 行索引) -> 逻辑型
void cmd_get_list_row_checked(Value* out, int count, Value* args) {
    bool checked = false;
    const char* name = arg_cstr(args, count, 0);
    const int32_t row = arg_int(args, count, 1, 0);
    auto rt = acquire_canvas_rt();
    if (name && *name && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string n_s(name);
        run_on_ui_sync(rt, [&]() {
            if (!rt->document) return;
            if (alg_widget w = alg_decl_find(rt->document, n_s.c_str())) {
                checked = algui_list_view_row_checked(w, row) != 0;
            }
        });
    }
    if (out) out->m_bool = checked ? 1 : 0;
}

// 120: 置列表框行勾选(组件名称, 行索引, 是否勾选) -> 逻辑型
void cmd_set_list_row_checked(Value* out, int count, Value* args) {
    bool ok = false;
    const char* name = arg_cstr(args, count, 0);
    const int32_t row = arg_int(args, count, 1, 0);
    const bool checked = arg_bool(args, count, 2, true);
    auto rt = acquire_canvas_rt();
    if (name && *name && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string n_s(name);
        run_on_ui_sync(rt, [&]() {
            if (!rt->document) return;
            if (alg_widget w = alg_decl_find(rt->document, n_s.c_str())) {
                algui_list_view_set_row_checked(w, row, checked ? 1 : 0);
                ok = true;
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

// ============================================================================
// 对象 4：弹出菜单（PopupMenu）实现（槽位 121..132）
// ============================================================================

struct PopupMenuItemSpec {
    int32_t parent_idx = -1;
    std::string text;
    std::string shortcut;
    int32_t command_id = 0;
    bool separator = false;
    bool disabled = false;
    bool checked = false;
};

struct PopupMenuState {
    std::mutex mu;
    std::vector<PopupMenuItemSpec> items;
    alg_widget active_menu = 0;
};

struct PopupMenuObj {
    std::shared_ptr<PopupMenuState> st = std::make_shared<PopupMenuState>();
};

PopupMenuObj* ensure_popup_menu_obj(Value* args, int count) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s) return nullptr;
    if (!s->ptr) s->ptr = reinterpret_cast<std::intptr_t>(new PopupMenuObj());
    return reinterpret_cast<PopupMenuObj*>(s->ptr);
}

void pmenu_ctor(Value*, int count, Value* args) {
    if (HandleSlot* s = extract_handle_slot(args, count, 0)) s->ptr = 0;
}

void pmenu_copy(Value*, int count, Value* args) {
    HandleSlot* dst = extract_handle_slot(args, count, 0);
    const HandleSlot* src = extract_const_handle_slot(args, count, 1);
    if (!dst || !src || dst == src) return;
    dst->ptr = src->ptr ? reinterpret_cast<std::intptr_t>(new PopupMenuObj(*reinterpret_cast<const PopupMenuObj*>(src->ptr))) : 0;
}

void pmenu_dtor(Value*, int count, Value* args) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s || !s->ptr) return;
    delete reinterpret_cast<PopupMenuObj*>(s->ptr);
    s->ptr = 0;
}

void pmenu_clear(Value*, int count, Value* args) {
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    if (!obj) return;
    std::lock_guard<std::mutex> lock(obj->st->mu);
    obj->st->items.clear();
}

void pmenu_add_item(Value* out, int count, Value* args) {
    int32_t idx = -1;
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (obj) {
        std::lock_guard<std::mutex> lock(obj->st->mu);
        PopupMenuItemSpec it;
        it.parent_idx = -1;
        it.text = arg_cstr(ua, uc, 0) ? arg_cstr(ua, uc, 0) : "";
        idx = static_cast<int32_t>(obj->st->items.size());
        it.command_id = arg_present(ua, uc, 1) ? arg_int(ua, uc, 1, idx + 1) : (idx + 1);
        it.shortcut = arg_cstr(ua, uc, 2) ? arg_cstr(ua, uc, 2) : "";
        it.disabled = arg_bool(ua, uc, 3, false);
        it.checked = arg_bool(ua, uc, 4, false);
        obj->st->items.push_back(std::move(it));
    }
    if (out) out->m_int = idx;
}

void pmenu_add_separator(Value* out, int count, Value* args) {
    int32_t idx = -1;
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (obj) {
        std::lock_guard<std::mutex> lock(obj->st->mu);
        PopupMenuItemSpec it;
        it.parent_idx = arg_int(ua, uc, 0, -1);
        it.separator = true;
        idx = static_cast<int32_t>(obj->st->items.size());
        obj->st->items.push_back(std::move(it));
    }
    if (out) out->m_int = idx;
}

void pmenu_add_sub_item(Value* out, int count, Value* args) {
    int32_t idx = -1;
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (obj) {
        std::lock_guard<std::mutex> lock(obj->st->mu);
        PopupMenuItemSpec it;
        it.parent_idx = arg_int(ua, uc, 0, -1);
        it.text = arg_cstr(ua, uc, 1) ? arg_cstr(ua, uc, 1) : "";
        idx = static_cast<int32_t>(obj->st->items.size());
        it.command_id = arg_present(ua, uc, 2) ? arg_int(ua, uc, 2, idx + 1) : (idx + 1);
        it.shortcut = arg_cstr(ua, uc, 3) ? arg_cstr(ua, uc, 3) : "";
        it.disabled = arg_bool(ua, uc, 4, false);
        it.checked = arg_bool(ua, uc, 5, false);
        obj->st->items.push_back(std::move(it));
    }
    if (out) out->m_int = idx;
}

void pmenu_set_checked(Value*, int count, Value* args) {
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const int32_t idx = arg_int(ua, uc, 0, -1);
    const bool on = arg_bool(ua, uc, 1, true);
    if (!obj) return;
    std::lock_guard<std::mutex> lock(obj->st->mu);
    if (idx >= 0 && static_cast<size_t>(idx) < obj->st->items.size()) {
        obj->st->items[static_cast<size_t>(idx)].checked = on;
    }
}

void pmenu_is_checked(Value* out, int count, Value* args) {
    bool on = false;
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const int32_t idx = arg_int(ua, uc, 0, -1);
    if (obj) {
        std::lock_guard<std::mutex> lock(obj->st->mu);
        if (idx >= 0 && static_cast<size_t>(idx) < obj->st->items.size()) {
            on = obj->st->items[static_cast<size_t>(idx)].checked;
        }
    }
    if (out) out->m_bool = on ? 1 : 0;
}

void pmenu_set_disabled(Value*, int count, Value* args) {
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const int32_t idx = arg_int(ua, uc, 0, -1);
    const bool dis = arg_bool(ua, uc, 1, true);
    if (!obj) return;
    std::lock_guard<std::mutex> lock(obj->st->mu);
    if (idx >= 0 && static_cast<size_t>(idx) < obj->st->items.size()) {
        obj->st->items[static_cast<size_t>(idx)].disabled = dis;
    }
}

void pmenu_popup(Value* out, int count, Value* args) {
    int32_t picked_cmd = -1;
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const float px = arg_float(ua, uc, 0, -1.0f);
    const float py = arg_float(ua, uc, 1, -1.0f);
    auto rt = acquire_canvas_rt();

    if (obj && rt && rt->alive.load(std::memory_order_acquire)) {
        std::vector<PopupMenuItemSpec> snapshot;
        {
            std::lock_guard<std::mutex> lock(obj->st->mu);
            snapshot = obj->st->items;
        }
        if (!snapshot.empty()) {
            struct MenuRunCtx {
                std::vector<int32_t> id_to_cmd;
                int32_t picked = -1;
                alg_widget menu = 0;
                alg_timer watch = 0;
                alg_engine eng = 0;
                std::shared_ptr<PopupMenuState> st;
                std::function<void()> finish;
                bool finished = false;
            };
            auto ctx = std::make_shared<MenuRunCtx>();
            ctx->st = obj->st;

            run_modal_dialog_bridge(rt, [&](alg_engine eng, alg_window owner, std::function<void()> finish) -> bool {
                ctx->eng = eng;
                ctx->finish = std::move(finish);
                alg_widget root = alg_window_root(owner);
                if (!root) return false;
                const alg_rect zero{0.0f, 0.0f, 0.0f, 0.0f};
                alg_widget menu = alg_widget_create_ex(root, ALGUI_CLASS_MENU, &zero);
                if (!menu) return false;
                ctx->menu = menu;
                {
                    std::lock_guard<std::mutex> lock(ctx->st->mu);
                    ctx->st->active_menu = menu;
                }

                // 统计哪些项有子项以加 ALGUI_MENU_ITEM_SUB 标记
                std::vector<bool> has_sub(snapshot.size(), false);
                for (const auto& sp : snapshot) {
                    if (sp.parent_idx >= 0 && static_cast<size_t>(sp.parent_idx) < snapshot.size()) {
                        has_sub[static_cast<size_t>(sp.parent_idx)] = true;
                    }
                }
                std::vector<int32_t> spec_to_alg(snapshot.size(), -1);
                for (size_t i = 0; i < snapshot.size(); ++i) {
                    const auto& sp = snapshot[i];
                    const int32_t parent_alg = (sp.parent_idx >= 0 && static_cast<size_t>(sp.parent_idx) < i)
                                                   ? spec_to_alg[static_cast<size_t>(sp.parent_idx)]
                                                   : -1;
                    int32_t aid = -1;
                    if (sp.separator) {
                        aid = algui_menu_add_separator(menu, parent_alg);
                    } else {
                        int32_t flags = 0;
                        if (sp.disabled) flags |= ALGUI_MENU_ITEM_DISABLED;
                        if (sp.checked) flags |= ALGUI_MENU_ITEM_CHECK;
                        if (has_sub[i]) flags |= ALGUI_MENU_ITEM_SUB;
                        aid = algui_menu_add_item(menu, parent_alg, sp.text.c_str(), flags);
                        if (aid >= 0 && !sp.shortcut.empty()) {
                            algui_menu_set_item_shortcut(menu, aid, sp.shortcut.c_str());
                        }
                    }
                    spec_to_alg[i] = aid;
                    if (aid >= 0) {
                        if (static_cast<size_t>(aid) >= ctx->id_to_cmd.size()) {
                            ctx->id_to_cmd.resize(static_cast<size_t>(aid) + 1, -1);
                        }
                        ctx->id_to_cmd[static_cast<size_t>(aid)] = sp.command_id;
                    }
                }

                auto* holder = new std::shared_ptr<MenuRunCtx>(ctx);
                auto complete_menu = [](std::shared_ptr<MenuRunCtx>* h) {
                    if (!h) return;
                    auto c = *h;
                    if (!c || c->finished) return;
                    c->finished = true;
                    if (c->watch && c->eng) { alg_timer_cancel(c->eng, c->watch); c->watch = 0; }
                    {
                        std::lock_guard<std::mutex> lock(c->st->mu);
                        if (c->st->active_menu == c->menu) c->st->active_menu = 0;
                    }
                    if (c->menu) {
                        algui_menu_close(c->menu);
                        alg_widget_destroy(c->menu);
                        c->menu = 0;
                    }
                    auto fn = std::move(c->finish);
                    delete h;
                    if (fn) fn();
                };
                (void)complete_menu;

                algui_menu_on_pick(
                    menu,
                    [](alg_widget, int32_t id, void* u) {
                        auto* h = static_cast<std::shared_ptr<MenuRunCtx>*>(u);
                        if (!h || !*h) return;
                        auto c = *h;
                        if (id >= 0 && static_cast<size_t>(id) < c->id_to_cmd.size()) {
                            c->picked = c->id_to_cmd[static_cast<size_t>(id)];
                        }
                    },
                    holder);

                const alg_size ws = alg_window_client_size(owner);
                const float x = (px >= 0.0f) ? px : ws.w * 0.5f;
                const float y = (py >= 0.0f) ? py : ws.h * 0.5f;
                if (!algui_menu_popup(menu, x, y)) {
                    delete holder;
                    alg_widget_destroy(menu);
                    return false;
                }

                // 轻定时轮询菜单关闭状态（点击外部、Esc 或选中项后 algui_menu_levels 归 0）
                ctx->watch = alg_timer_start(
                    eng, 16, 16,
                    [](alg_engine e, alg_timer t, void* u) {
                        auto* h = static_cast<std::shared_ptr<MenuRunCtx>*>(u);
                        if (!h || !*h) { alg_timer_cancel(e, t); return; }
                        auto c = *h;
                        if (!c->menu || algui_menu_levels(c->menu) <= 0) {
                            alg_timer_cancel(e, t);
                            c->watch = 0;
                            if (!c->finished) {
                                c->finished = true;
                                {
                                    std::lock_guard<std::mutex> lock(c->st->mu);
                                    if (c->st->active_menu == c->menu) c->st->active_menu = 0;
                                }
                                if (c->menu) { alg_widget_destroy(c->menu); c->menu = 0; }
                                auto fn = std::move(c->finish);
                                delete h;
                                if (fn) fn();
                            }
                        }
                    },
                    holder);
                return true;
            });
            picked_cmd = ctx->picked;
        }
    }
    if (out) out->m_int = picked_cmd;
}

void pmenu_close(Value*, int count, Value* args) {
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    auto rt = acquire_canvas_rt();
    if (!obj || !rt || !rt->alive.load(std::memory_order_acquire)) return;
    run_on_ui_sync(rt, [&]() {
        alg_widget m = 0;
        {
            std::lock_guard<std::mutex> lock(obj->st->mu);
            m = obj->st->active_menu;
        }
        if (m) algui_menu_close(m);
    });
}

// ============================================================================
// 对象 5：子窗口（SubWindow）实现（槽位 133..152）
// ============================================================================

struct SubWindowCore {
    std::mutex mu;
    std::condition_variable cv;
    std::shared_ptr<CanvasRuntime> rt;
    alg_window win = 0;
    alg_window owner = 0;
    alg_decl_doc* doc = nullptr;
    Events actions;
    WidgetSlots slots;
    EventAdapter confirm = nullptr;
    bool confirming = false;
    Handler on_close_handler = nullptr;
    std::atomic<bool> open{false};
    std::atomic<int32_t> exit_code{0};
    bool modal_flag = false;
};

struct SubWindowObj {
    std::shared_ptr<SubWindowCore> core = std::make_shared<SubWindowCore>();
};

void ALG_CALL subwin_dispatch_action(alg_widget, const char* action, const char*, void* data) {
    auto* c = static_cast<SubWindowCore*>(data);
    if (!c || !action) return;
    Handler fn = nullptr;
    {
        std::lock_guard<std::mutex> lock(c->mu);
        auto it = c->actions.find(action);
        if (it != c->actions.end()) fn = it->second;
    }
    if (fn) fn();
}

int32_t ALG_CALL subwin_confirm(alg_window window, void* data) {
    auto& core = *static_cast<SubWindowCore*>(data);
    if (!current) return 1;
    auto it = current->children.find(window);
    if (it == current->children.end()) return 1;
    auto keep_alive = it->second;
    EventScope scope(*current, window);
    if (!allow_page_close(*current, window)) return 0;
    if (!core.confirm) return 1;
    if (core.confirming) return 0;
    core.confirming = true;
    Value ret{};
    core.confirm(0, nullptr, &ret);
    core.confirming = false;
    return ret.m_dtDataType != abi::sdt_bool || ret.m_bool != 0;
}

// Programmatic destruction is already confirmed. Only user-initiated
// requests consult 可否被关闭. AlGUI defers native reclamation during delivery.
void destroy_window_instance(alg_window window, bool immediate) {
    if (!immediate) {
        alg_window_request_close(window);
        return;
    }
    alg_window_on_close_request(window, nullptr, nullptr);
    alg_window_inject_close(window);
}

void close_owned_windows(Session& session, alg_window owner) {
    std::vector<alg_window> owned;
    for (const auto& [window, child] : session.children)
        if (child->owner == owner) owned.push_back(window);
    for (auto window : owned)
        if (session.children.contains(window)) destroy_window_instance(window, true);
}

void ALG_CALL design_main_closed(alg_window window, void* user) {
    auto& session = *static_cast<Session*>(user);
    release_pages(session, window);
    session.main_closed = true;
    close_owned_windows(session, window);
}

void ALG_CALL subwin_on_close(alg_window window, void* data) {
    auto& session = *static_cast<Session*>(data);
    auto node = session.children.extract(window);
    if (node.empty()) return;
    auto c = std::move(node.mapped());
    release_pages(session, window);
    Handler close_cb = nullptr;
    {
        std::lock_guard<std::mutex> lock(c->mu);
        close_cb = c->on_close_handler;
        c->open.store(false, std::memory_order_release);
        c->slots.clear();
        c->confirm = nullptr;
        if (c->doc) { alg_decl_destroy(c->doc); c->doc = nullptr; }
        c->win = 0;
    }
    c->cv.notify_all();
    close_owned_windows(session, window);
    if (close_cb) close_cb();
}

// Engine teardown can bypass the native close event. Drain remaining
// documents while widget handles still belong to a live engine.
void release_children(Session& session) {
    for (auto& [_, core] : session.children) core->on_close_handler = nullptr;
    while (!session.children.empty()) {
        auto& [window, core] = *session.children.begin();
        alg_window_on_close(window, nullptr, nullptr);
        alg_window_on_close_request(window, nullptr, nullptr);
        subwin_on_close(window, &session);
    }
}

alg_widget session_widget(Session* session, const char* id) {
    if (!session || !id) return 0;
    const std::string_view key(id);
    const auto dot = key.find('.');
    if (dot != key.npos) {
        auto it = session->designs.find(std::string(key.substr(0, dot)));
        if (it != session->designs.end()) {
            if (it->second.page) return page_widget(*session, it->first, id + dot + 1);
            const auto& core = it->second.instance;
            return core && core->doc ? alg_decl_find(core->doc, id + dot + 1) : 0;
        }
    }
    if (!session->main_closed && session->document) {
        if (const alg_widget w = alg_decl_find(session->document, id)) return w;
    }
    auto it = session->designs.find(std::string(key));
    if (it != session->designs.end() && it->second.page) {
        return page_widget(*session, it->first, nullptr);
    }
    return 0;
}

SubWindowObj* ensure_subwin_obj(Value* args, int count) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s) return nullptr;
    if (!s->ptr) s->ptr = reinterpret_cast<std::intptr_t>(new SubWindowObj());
    return reinterpret_cast<SubWindowObj*>(s->ptr);
}

void subwin_ctor(Value*, int count, Value* args) {
    if (HandleSlot* s = extract_handle_slot(args, count, 0)) s->ptr = 0;
}

void subwin_copy(Value*, int count, Value* args) {
    HandleSlot* dst = extract_handle_slot(args, count, 0);
    const HandleSlot* src = extract_const_handle_slot(args, count, 1);
    if (!dst || !src || dst == src) return;
    dst->ptr = src->ptr ? reinterpret_cast<std::intptr_t>(new SubWindowObj(*reinterpret_cast<const SubWindowObj*>(src->ptr))) : 0;
}

void subwin_dtor(Value*, int count, Value* args) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s || !s->ptr) return;
    delete reinterpret_cast<SubWindowObj*>(s->ptr);
    s->ptr = 0;
}

bool create_child(const std::shared_ptr<SubWindowCore>& core, const std::shared_ptr<CanvasRuntime>& rt,
                  const std::string& s_layout, const std::string& s_css, bool modal, alg_window owner) {
    if (!rt || !rt->engine || !rt->session || core->win) return false;
    const ParsedWindowMeta pm = parse_window_meta_json(s_layout.c_str());
    alg_window_desc wd{};
    wd.struct_size = sizeof(wd);
    wd.title_utf8 = pm.title.c_str();
    wd.width = pm.width;
    wd.height = pm.height;
    wd.flags = ALG_WINDOW_RESIZABLE | (modal ? ALG_WINDOW_MODAL : 0u);
    wd.owner = owner;
    alg_window w = alg_window_create(rt->engine, &wd);
    if (!w) return false;
    alg_window_set_background_color(w, pm.bg);
    alg_decl_doc* doc = alg_decl_build(rt->engine, alg_window_root(w), s_layout.c_str());
    if (!doc || !alg_decl_ok(doc)) {
        if (doc) alg_decl_destroy(doc);
        alg_window_destroy(w);
        return false;
    }
    if (!s_css.empty() && alg_decl_reapply_css(doc, s_css.c_str()) < 0) {
        alg_decl_destroy(doc);
        alg_window_destroy(w);
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(core->mu);
        core->rt = rt;
        core->win = w;
        core->owner = owner;
        core->doc = doc;
        core->modal_flag = modal;
        core->exit_code.store(0, std::memory_order_release);
        core->open.store(true, std::memory_order_release);
    }
    alg_decl_bind_commands(doc, &subwin_dispatch_action, core.get());
    rt->session->children.emplace(w, core);
    alg_window_on_close(w, subwin_on_close, rt->session);
    return true;
}

void subwin_create(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* layout = arg_cstr(ua, uc, 0);
    const char* css = arg_cstr(ua, uc, 1);
    const bool modal = arg_bool(ua, uc, 2, false);
    const bool owned = arg_bool(ua, uc, 3, true);
    auto rt = acquire_canvas_rt();

    if (obj && layout && *layout && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string s_layout(layout);
        std::string s_css(css ? css : "");
        auto core = obj->core;
        run_on_ui_sync(rt, [&]() {
            if (core->win) alg_window_inject_close(core->win);
            ok = create_child(core, rt, s_layout, s_css, modal, (owned || modal) ? rt->window : 0);
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void register_design(Value* out, int count, Value* args) {
    const auto name = arg_cstr(args, count, 0);
    const auto layout = arg_cstr(args, count, 1);
    const auto css = arg_cstr(args, count, 2);
    bool ok = !current && name && *name && layout && *layout;
    if (ok) {
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> parsed(
            yyjson_read(layout, std::strlen(layout), 0), yyjson_doc_free);
        auto* node = parsed ? yyjson_obj_get(yyjson_doc_get_root(parsed.get()), "window") : nullptr;
        const auto dimension = [node](const char* key) {
            return float(std::clamp<int64_t>(yyjson_get_sint(yyjson_obj_get(node, key)), 0, 16384));
        };
        DesignedWindow design{layout, css ? css : "", {}, {},
            yyjson_is_true(yyjson_obj_get(node, "page")), {0, 0, dimension("width"), dimension("height")}, {}};
        ok = read_page_configs(node, design.page, design.hosts);
        if (ok) pending_designs[name] = std::move(design);
    }
    if (out) out->m_bool = ok;
}

bool load_design(Session& session, const std::string& name, DesignedWindow& design, alg_window owner, bool modal) {
    if (design.page) return false;
    if (design.instance && design.instance->win) {
        if (modal) return false;
        alg_window_show(design.instance->win);
        return true;
    }
    auto core = std::make_shared<SubWindowCore>();
    if (!create_child(core, session.canvas_rt, design.layout, design.css, modal, owner)) return false;
    design.instance = core;
    EventScope scope(session, core->win);
    Handler ready = nullptr;
    for (const auto& ev : design.events) {
        if (ev.widget_id.empty() && ev.event_key == "ready") {
            ready = ev.callback.handler;
        } else if (ev.widget_id.empty() && ev.event_key == "close-request") {
            core->confirm = ev.callback.adapter;
        }
    }
    alg_window_on_close_request(core->win, subwin_confirm, core.get());
    if (!bind_design_components(session, design, core->doc, core->slots) ||
        !install_pages(session, core->win, core->doc, name.c_str(), design.hosts)) {
        if (core->open) destroy_window_instance(core->win, true);
        return false;
    }
    if (!core->open) return true;
    alg_window_show(core->win);
    if (ready && core->open) ready();
    if (modal && core->open) {
        alg_engine_run_modal(session.engine, [](void* ptr) -> int32_t {
            return static_cast<SubWindowCore*>(ptr)->open.load() ? 1 : 0;
        }, core.get());
    }
    return true;
}

alg_window loaded_window(const Session& session, const std::string& name) {
    if (name == "主界面") return session.main_closed ? 0 : session.window;
    const auto it = session.designs.find(name);
    return it != session.designs.end() && it->second.instance ? it->second.instance->win : 0;
}

template<class Fn>
bool with_design_name(const Value* args, int count, Fn fn) {
    const auto* name = arg_cstr(args, count, 0);
    if (!name || !*name) return false;
    auto rt = acquire_canvas_rt();
    if (!rt || !rt->alive) return false;
    const std::string key(name);
    bool result = false;
    run_on_ui_sync(rt, [&] { result = fn(*rt->session, key); });
    return result;
}

void load_win(Value* out, int count, Value* args) {
    const char* parent = arg_cstr(args, count, 1);
    const std::string parent_name = parent ? parent : "";
    const bool modal = arg_bool(args, count, 2, true);
    const bool loaded = with_design_name(args, count, [&](Session& session, const std::string& name) {
        const auto it = session.designs.find(name);
        if (it == session.designs.end() || name == parent_name) return false;
        // A non-modal window without an explicit owner is independent.
        const auto owner = parent_name.empty() ? (modal ? loaded_window(session, "主界面") : 0)
                                               : loaded_window(session, parent_name);
        if (!parent_name.empty() && !owner) return false;
        return load_design(session, name, it->second, owner, modal);
    });
    if (out) out->m_bool = loaded;
}

void is_created(Value* out, int count, Value* args) {
    const bool exists = with_design_name(args, count, [](Session& session, const std::string& name) {
        auto it = session.designs.find(name);
        if (it != session.designs.end() && it->second.page) return page_widget(session, name, nullptr) != 0;
        if (name == "主界面" || session.designs.contains(name)) return loaded_window(session, name) != 0;
        return session_widget(&session, name.c_str()) != 0;
    });
    if (out) out->m_bool = exists;
}

void destroy_design(Value*, int count, Value* args) {
    const bool now = arg_bool(args, count, 1);
    with_design_name(args, count, [&](Session& session, const std::string& name) {
        const auto window = loaded_window(session, name);
        if (!window) return false;
        destroy_window_instance(window, now);
        return true;
    });
}

void subwin_show(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    if (obj && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_window w = 0;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                w = core->win;
            }
            if (w) { alg_window_show(w); ok = true; }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_show_modal(Value* out, int count, Value* args) {
    int32_t code = 0;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    if (obj && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        auto core = obj->core;
        auto rt = core->rt;
        if (is_ui_thread_active()) {
            alg_window w = 0;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                w = core->win;
            }
            if (w && current && current->engine) {
                alg_window_show(w);
                auto pred = [](void* u) -> int32_t {
                    auto* c = static_cast<SubWindowCore*>(u);
                    return (c && c->open.load(std::memory_order_acquire)) ? 1 : 0;
                };
                (void)alg_engine_run_modal(current->engine, pred, core.get());
                code = core->exit_code.load(std::memory_order_acquire);
            }
        } else {
            run_on_ui_sync(rt, [&]() {
                alg_window w = 0;
                {
                    std::lock_guard<std::mutex> lock(core->mu);
                    w = core->win;
                }
                if (w) alg_window_show(w);
            });
            std::unique_lock<std::mutex> lock(core->mu);
            core->cv.wait(lock, [&]() {
                return !core->open.load(std::memory_order_acquire) || !rt->alive.load(std::memory_order_acquire);
            });
            code = core->exit_code.load(std::memory_order_acquire);
        }
    }
    if (out) out->m_int = code;
}

void subwin_close(Value*, int count, Value* args) {
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const int32_t code = arg_int(ua, uc, 0, 0);
    if (!obj || !obj->core->rt || !obj->core->rt->alive.load(std::memory_order_acquire)) return;
    auto core = obj->core;
    core->exit_code.store(code, std::memory_order_release);
    run_on_ui_sync(core->rt, [&]() {
        alg_window w = 0;
        {
            std::lock_guard<std::mutex> lock(core->mu);
            w = core->win;
        }
        if (w) alg_window_inject_close(w);
    });
}

void subwin_is_open(Value* out, int count, Value* args) {
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    if (out) out->m_bool = (obj && obj->core->open.load(std::memory_order_acquire)) ? 1 : 0;
}

void subwin_set_title(Value*, int count, Value* args) {
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* title = arg_cstr(ua, uc, 0);
    if (!obj || !title || !obj->core->rt || !obj->core->rt->alive.load(std::memory_order_acquire)) return;
    std::string s(title);
    auto core = obj->core;
    run_on_ui_sync(core->rt, [&]() {
        alg_window w = 0;
        {
            std::lock_guard<std::mutex> lock(core->mu);
            w = core->win;
        }
        if (w) {
            if (alg_widget lbl = alg_window_title_part(w, ALG_TITLE_LABEL)) {
                alg_widget_set_text(lbl, s.c_str());
            }
        }
    });
}

void subwin_set_topmost(Value*, int count, Value* args) {
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const bool on = arg_bool(ua, uc, 0, true);
    if (!obj || !obj->core->rt || !obj->core->rt->alive.load(std::memory_order_acquire)) return;
    auto core = obj->core;
    run_on_ui_sync(core->rt, [&]() {
        alg_window w = 0;
        {
            std::lock_guard<std::mutex> lock(core->mu);
            w = core->win;
        }
        if (w) alg_window_set_topmost(w, on ? 1 : 0);
    });
}

void subwin_set_text(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    const char* txt = arg_cstr(ua, uc, 1);
    if (obj && id && *id && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id);
        std::string s_txt(txt ? txt : "");
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) {
                if (alg_widget w = alg_decl_find(d, s_id.c_str())) {
                    alg_widget_set_text(w, s_txt.c_str());
                    alg_widget_invalidate(w);
                    ok = true;
                }
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_get_text(Value* out, int count, Value* args) {
    if (!out) return;
    std::string res;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    if (obj && id && *id && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) {
                if (alg_widget w = alg_decl_find(d, s_id.c_str())) {
                    if (const char* t = alg_widget_get_text(w)) res = t;
                }
            }
        });
    }
    out->m_pText = edk::host::clone_text(res);
}

void subwin_set_prop(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    const char* key = arg_cstr(ua, uc, 1);
    if (obj && id && *id && key && *key && uc >= 3 && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id), s_key(key), s_val = value_to_prop_text(ua[2]);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) {
                if (alg_widget w = alg_decl_find(d, s_id.c_str())) {
                    ok = alg_widget_set_prop(w, s_key.c_str(), s_val.c_str()) != 0;
                }
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_get_prop(Value* out, int count, Value* args) {
    if (!out) return;
    std::string res;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    const char* key = arg_cstr(ua, uc, 1);
    if (obj && id && *id && key && *key && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id), s_key(key);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) {
                if (alg_widget w = alg_decl_find(d, s_id.c_str())) {
                    res = read_prop_string(w, s_key.c_str());
                }
            }
        });
    }
    out->m_pText = edk::host::clone_text(res);
}

void subwin_set_style(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    const char* key = arg_cstr(ua, uc, 1);
    if (obj && id && *id && key && *key && uc >= 3 && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id), s_key = std::string("style.") + key, s_val = value_to_prop_text(ua[2]);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) {
                if (alg_widget w = alg_decl_find(d, s_id.c_str())) {
                    ok = alg_widget_set_prop(w, s_key.c_str(), s_val.c_str()) != 0;
                }
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_apply_css(Value* out, int count, Value* args) {
    int32_t changed = -1;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* css = arg_cstr(ua, uc, 0);
    if (obj && css && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_css(css);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) changed = alg_decl_reapply_css(d, s_css.c_str());
        });
    }
    if (out) out->m_int = changed;
}

void subwin_bind_callback(Value* out, int count, Value* args, bool typed) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    const char* ev = arg_cstr(ua, uc, 1);
    Handler fn = (uc >= 3 && ua && ua[2].m_dwSubCodeAdr) ? reinterpret_cast<Handler>(ua[2].m_dwSubCodeAdr) : nullptr;
    if (obj && id && *id && ev && *ev && fn && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id), s_ev(ev);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (!d) return;
            alg_widget w = alg_decl_find(d, s_id.c_str());
            if (!w) return;
            EventSlot slot{};
            if (typed) slot.adapter = reinterpret_cast<EventAdapter>(fn);
            else slot.handler = fn;
            ok = bind_widget_slot(*core->rt->session, core->slots, w, s_ev, slot);
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_bind_event(Value* out, int count, Value* args) { subwin_bind_callback(out, count, args, false); }
void subwin_bind_typed(Value* out, int count, Value* args) { subwin_bind_callback(out, count, args, true); }

void subwin_bind_confirm(Value* out, int count, Value* args) {
    auto* obj = ensure_subwin_obj(args, count);
    bool ok = false;
    if (obj && obj->core->rt && count == 2 && args[1].m_dwSubCodeAdr) {
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&] {
            if (!core->win) return;
            core->confirm = reinterpret_cast<EventAdapter>(args[1].m_dwSubCodeAdr);
            alg_window_on_close_request(core->win, subwin_confirm, core.get());
            ok = true;
        });
    }
    if (out) out->m_bool = ok;
}

void subwin_bind_action(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* act = arg_cstr(ua, uc, 0);
    Handler fn = (uc >= 2 && ua && ua[1].m_dwSubCodeAdr) ? reinterpret_cast<Handler>(ua[1].m_dwSubCodeAdr) : nullptr;
    if (obj && act && *act && fn) {
        std::lock_guard<std::mutex> lock(obj->core->mu);
        obj->core->actions.insert_or_assign(act, fn);
        ok = true;
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_bind_close(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    Handler fn = (uc >= 1 && ua && ua[0].m_dwSubCodeAdr) ? reinterpret_cast<Handler>(ua[0].m_dwSubCodeAdr) : nullptr;
    if (obj) {
        std::lock_guard<std::mutex> lock(obj->core->mu);
        obj->core->on_close_handler = fn;
        ok = true;
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_screenshot(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* path = arg_cstr(ua, uc, 0);
    const int32_t w_px = arg_int(ua, uc, 1, 0);
    const int32_t h_px = arg_int(ua, uc, 2, 0);
    if (obj && path && *path && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_path(path);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_window w = 0;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                w = core->win;
            }
            if (w) ok = alg_window_render_to_png(w, s_path.c_str(), w_px, h_px) != 0;
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

// ============================================================================
// EDK 元数据与参数定义
// ============================================================================

#ifndef __E_STATIC_LIB
constexpr auto kOptArg = kOpt;
constexpr auto& kHandleElement = kOpaqueHandleField;

constexpr abi::arg_info lunar_args[]{
    arg("公历年", abi::sdt_int, "公历年份（1900..2100）"),
    arg("公历月", abi::sdt_int, "公历月份（1..12）"),
    arg("公历日", abi::sdt_int, "公历日期（1..31）"),
    arg("输出格式", abi::sdt_int, "0=完整农历（默认）, 1=月日, 2=日历副标(含节日节气), 3=干支生肖, 4=JSON", kOptArg),
};

constexpr abi::arg_info lunar_to_solar_args[]{
    arg("农历年", abi::sdt_int, "农历年份（1900..2100）"),
    arg("农历月", abi::sdt_int, "农历月份（1..12）"),
    arg("农历日", abi::sdt_int, "农历日期（1..30）"),
    arg("是否闰月", abi::sdt_bool, "是否按该年对应闰月换算，默认假", kOptArg),
};

constexpr abi::arg_info lunar_year_arg[]{
    arg("农历年", abi::sdt_int, "农历年份（1900..2100）"),
};

constexpr abi::arg_info lunar_month_days_args[]{
    arg("农历年", abi::sdt_int, "农历年份（1900..2100）"),
    arg("农历月", abi::sdt_int, "农历月份（1..12）"),
    arg("是否闰月", abi::sdt_bool, "是否查询闰月天数，默认假", kOptArg),
};

constexpr abi::arg_info open_file_args[]{
    arg("对话框标题", abi::sdt_text, "可省略，默认“打开文件”", kOptArg),
    arg("初始目录", abi::sdt_text, "可省略，默认当前目录", kOptArg),
    arg("过滤器", abi::sdt_text, "以 | 分隔，如“文本文件|*.txt|所有文件|*.*”", kOptArg),
    arg("默认文件名", abi::sdt_text, "可省略", kOptArg),
};

constexpr abi::arg_info save_file_args[]{
    arg("对话框标题", abi::sdt_text, "可省略，默认“保存文件”", kOptArg),
    arg("初始目录", abi::sdt_text, "可省略，默认当前目录", kOptArg),
    arg("过滤器", abi::sdt_text, "以 | 分隔，如“JSON 文件|*.json|所有文件|*.*”", kOptArg),
    arg("默认文件名", abi::sdt_text, "可省略", kOptArg),
    arg("默认扩展名", abi::sdt_text, "不含前导点，如 json", kOptArg),
};

constexpr abi::arg_info select_folder_args[]{
    arg("对话框标题", abi::sdt_text, "可省略，默认“选择文件夹”", kOptArg),
    arg("初始目录", abi::sdt_text, "可省略，默认当前目录", kOptArg),
};

constexpr abi::arg_info select_font_args[]{
    arg("初始字体", abi::sdt_text, "可省略，使用系统默认字体", kOptArg),
    arg("初始字号", abi::sdt_int, "字号（点），默认 12", kOptArg),
    arg("粗体", abi::sdt_bool, "默认假", kOptArg),
    arg("斜体", abi::sdt_bool, "默认假", kOptArg),
};

constexpr abi::arg_info message_dlg_args[]{
    arg("主标题", abi::sdt_text, "醒目的主提示语句"),
    arg("正文内容", abi::sdt_text, "详细说明文本，可省略", kOptArg),
    arg("窗口标题", abi::sdt_text, "对话框窗口标题，可省略", kOptArg),
    arg("按钮组合", abi::sdt_int, "1=确定, 2=确定+取消, 3=是+否, 4=是+否+取消, 5=重试+取消", kOptArg),
    arg("展开详情", abi::sdt_text, "可折叠的附加详细信息，可省略", kOptArg),
    arg("勾选提示", abi::sdt_text, "底部复选框文字，可省略", kOptArg),
};

constexpr abi::arg_info tray_set_args[]{
    arg("提示文本", abi::sdt_text, "鼠标悬停托盘图标时的提示文字"),
    arg("图标路径", abi::sdt_text, "可选 PNG/SVG 路径，留空使用内置现代默认图标", kOptArg),
};

constexpr abi::arg_info tray_bind_args[]{
    arg("事件类型", abi::sdt_int, "1=左键单击, 2=左键双击, 3=右键点击"),
    arg("事件子程序", abi::sdt_sub_ptr, "无参数处理子程序"),
};

constexpr abi::arg_info sb_set_panel_args[]{
    arg("组件名称", abi::sdt_text, "状态条组件名称"),
    arg("面板索引", abi::sdt_int, "0 起面板下标"),
    arg("文本", abi::sdt_text, "要设置的新文本"),
};

constexpr abi::arg_info sb_get_panel_args[]{
    arg("组件名称", abi::sdt_text, "状态条组件名称"),
    arg("面板索引", abi::sdt_int, "0 起面板下标"),
};

constexpr abi::arg_info lv_get_chk_args[]{
    arg("组件名称", abi::sdt_text, "列表框组件名称"),
    arg("行索引", abi::sdt_int, "0 起行号"),
};

constexpr abi::arg_info lv_set_chk_args[]{
    arg("组件名称", abi::sdt_text, "列表框组件名称"),
    arg("行索引", abi::sdt_int, "0 起行号"),
    arg("是否勾选", abi::sdt_bool, "真=勾选，假=取消勾选"),
};

constexpr abi::arg_info copy_pmenu_args[]{arg("源菜单", kTypePopupMenu, "被复制的弹出菜单对象")};
constexpr abi::arg_info pmenu_add_args[]{
    arg("标题", abi::sdt_text, "菜单项文字"),
    arg("命令号", abi::sdt_int, "选中时返回的命令编号（省略自动递增）", kOptArg),
    arg("快捷键提示", abi::sdt_text, "右侧快捷键文字（如 Ctrl+S）", kOptArg),
    arg("禁用", abi::sdt_bool, "真=灰显不可选", kOptArg),
    arg("勾选", abi::sdt_bool, "真=左侧显示对勾", kOptArg),
};
constexpr abi::arg_info pmenu_sep_args[]{
    arg("父项索引", abi::sdt_int, "省略或 -1 表示顶层菜单", kOptArg),
};
constexpr abi::arg_info pmenu_sub_args[]{
    arg("父项索引", abi::sdt_int, "由 添加项 返回的父菜单项索引"),
    arg("标题", abi::sdt_text, "子菜单项文字"),
    arg("命令号", abi::sdt_int, "选中时返回的命令编号", kOptArg),
    arg("快捷键提示", abi::sdt_text, "右侧快捷键文字", kOptArg),
    arg("禁用", abi::sdt_bool, "真=灰显不可选", kOptArg),
    arg("勾选", abi::sdt_bool, "真=左侧显示对勾", kOptArg),
};
constexpr abi::arg_info pmenu_idx_bool_args[]{
    arg("项索引", abi::sdt_int, "由 添加项/添加子项 返回的索引"),
    arg("状态", abi::sdt_bool, "真或假"),
};
constexpr abi::arg_info pmenu_idx_args[]{
    arg("项索引", abi::sdt_int, "由 添加项/添加子项 返回的索引"),
};
constexpr abi::arg_info pmenu_popup_args[]{
    arg("X", abi::sdt_double, "弹出横坐标（省略默认窗口居中）", kOptArg),
    arg("Y", abi::sdt_double, "弹出纵坐标（省略默认窗口居中）", kOptArg),
};

constexpr abi::arg_info copy_subwin_args[]{arg("源窗口", kTypeSubWindow, "被复制的子窗口对象")};
constexpr abi::arg_info subwin_create_args[]{
    arg("布局JSON", abi::sdt_text, "子窗口布局 JSON 文本（如 #设置窗口布局）"),
    arg("样式CSS", abi::sdt_text, "可选样式表 CSS 文本", kOptArg),
    arg("是否模态", abi::sdt_bool, "真=弹出时锁定父窗口（模态弹窗），默认假", kOptArg),
    arg("归属主窗口", abi::sdt_bool, "真=作为主窗口附属窗口始终位于其上方，默认真", kOptArg),
};
constexpr abi::arg_info subwin_close_args[]{
    arg("结果码", abi::sdt_int, "供 模态显示 返回的结果整数（默认 0）", kOptArg),
};
constexpr abi::arg_info subwin_title_args[]{arg("标题", abi::sdt_text, "新的窗口标题")};
constexpr abi::arg_info subwin_bool_args[]{arg("是否置顶", abi::sdt_bool, "真=置顶，假=取消置顶")};
constexpr abi::arg_info subwin_confirm_args[]{arg("可否被关闭", abi::sdt_sub_ptr, "无参数、返回逻辑型的子程序")};
constexpr abi::arg_info subwin_close_bind_args[]{arg("关闭子程序", abi::sdt_sub_ptr, "窗口关闭后触发的无参数子程序")};

constexpr int32_t kPopupMenuMethodIndices[]{121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132};
constexpr int32_t kSubWindowMethodIndices[]{
    133, 134, 135, 136, 137, 138, 139, 140, 141, 142,
    143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 161, 162
};

void append_desktop_ext_object_types(std::vector<abi::lib_data_type_info>& out) {
    const auto obj_state = static_cast<abi::DataTypeState>(abi::dt_os(platforms));

    // 类型 4：弹出菜单 (PopupMenu)
    abi::lib_data_type_info dt_menu{};
    dt_menu.m_szName = "弹出菜单";
    dt_menu.m_szEgName = "PopupMenu";
    dt_menu.m_szExplain = "跨平台多级右键/上下文弹出菜单对象（支持快捷键、勾选、禁用、子菜单与同步/异步点选）";
    dt_menu.m_dwState = obj_state;
    dt_menu.m_nCmdCount = static_cast<int32_t>(sizeof(kPopupMenuMethodIndices) / sizeof(kPopupMenuMethodIndices[0]));
    dt_menu.m_pnCmdsIndex = const_cast<int32_t*>(kPopupMenuMethodIndices);
    dt_menu.m_nElementCount = 1;
    dt_menu.m_pElementBegin = const_cast<abi::lib_data_type_element*>(kHandleElement);
    out.push_back(dt_menu);

    // 类型 5：子窗口 (SubWindow)
    abi::lib_data_type_info dt_sub{};
    dt_sub.m_szName = "子窗口";
    dt_sub.m_szEgName = "SubWindow";
    dt_sub.m_szExplain = "跨平台次级窗口与模态弹窗对象（支持 JSON+CSS 声明式界面、组件属性读写、事件绑定与模态等待）";
    dt_sub.m_dwState = obj_state;
    dt_sub.m_nCmdCount = static_cast<int32_t>(sizeof(kSubWindowMethodIndices) / sizeof(kSubWindowMethodIndices[0]));
    dt_sub.m_pnCmdsIndex = const_cast<int32_t*>(kSubWindowMethodIndices);
    dt_sub.m_nElementCount = 1;
    dt_sub.m_pElementBegin = const_cast<abi::lib_data_type_element*>(kHandleElement);
    out.push_back(dt_sub);
}
#endif

} // namespace

// ============================================================================
// 全局命令注册（槽位 107..120）
// ============================================================================

EDK_DEFINE_NAMED_RAW_CMD(Algui, 107, algui_solar_to_lunar, cmd_solar_to_lunar,
    command("公历转农历", "SolarToLunar", "将 1900-2100 年公历日期转换为精确农历、干支生肖、二十四节气与传统节日。", abi::sdt_text, 4, lunar_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 108, algui_open_file_dialog, cmd_open_file_dialog,
    command("打开文件框", "OpenFileDialog", "弹出跨平台打开文件选择对话框，返回选中文件完整路径（取消返回空文本）。", abi::sdt_text, 4, open_file_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 109, algui_save_file_dialog, cmd_save_file_dialog,
    command("保存文件框", "SaveFileDialog", "弹出跨平台保存文件对话框，返回保存目标路径（取消返回空文本）。", abi::sdt_text, 5, save_file_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 110, algui_select_folder_dialog, cmd_select_folder_dialog,
    command("选择目录框", "SelectFolderDialog", "弹出跨平台文件夹选择对话框，返回选中目录路径（取消返回空文本）。", abi::sdt_text, 2, select_folder_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 111, algui_select_font_dialog, cmd_select_font_dialog,
    command("选择字体框", "SelectFontDialog", "弹出跨平台字体选择对话框，确认返回“字体名|字号|粗体|斜体|#RRGGBB”（取消返回空文本）。", abi::sdt_text, 4, select_font_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 112, algui_message_dialog, cmd_message_dialog,
    command("弹出消息框", "MessageDialog", "弹出跨平台增强任务消息框（支持主标题、正文、展开详情与勾选框），返回点击按钮 ID。", abi::sdt_int, 6, message_dlg_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 113, algui_set_tray_icon, cmd_set_tray_icon,
    command("置托盘图标", "SetTrayIcon", "为主窗口设置系统托盘图标与悬停提示（图标路径留空使用内置图标）。", abi::sdt_bool, 2, tray_set_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 114, algui_remove_tray_icon, cmd_remove_tray_icon,
    command("移除托盘图标", "RemoveTrayIcon", "移除主窗口当前注册的系统托盘图标。", abi::sdt_null, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 115, algui_bind_tray_event, cmd_bind_tray_event,
    command("绑定托盘事件", "BindTrayEvent", "绑定系统托盘单击(1)、双击(2)或右键(3)事件子程序。", abi::sdt_bool, 2, tray_bind_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 116, algui_get_system_theme, cmd_get_system_theme,
    command("取系统深浅模式", "GetSystemTheme", "查询当前操作系统深浅色主题偏好（1=浅色，2=深色，0=未知）。", abi::sdt_int, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 117, algui_set_sb_panel_text, cmd_set_statusbar_panel_text,
    command("置状态条面板文本", "SetStatusBarPanelText", "按 0 起下标更新状态条指定面板的显示文本。", abi::sdt_bool, 3, sb_set_panel_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 118, algui_get_sb_panel_text, cmd_get_statusbar_panel_text,
    command("取状态条面板文本", "GetStatusBarPanelText", "按 0 起下标读取状态条指定面板的当前文本。", abi::sdt_text, 2, sb_get_panel_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 119, algui_get_list_row_checked, cmd_get_list_row_checked,
    command("取列表框行勾选", "GetListRowChecked", "读取开启复选框的列表框中指定行的勾选状态。", abi::sdt_bool, 2, lv_get_chk_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 120, algui_set_list_row_checked, cmd_set_list_row_checked,
    command("置列表框行勾选", "SetListRowChecked", "设置开启复选框的列表框中指定行的勾选状态。", abi::sdt_bool, 3, lv_set_chk_args))

// ============================================================================
// 对象 4：弹出菜单（PopupMenu）成员命令注册（槽位 121..132）
// ============================================================================

EDK_DEFINE_NAMED_RAW_CMD(Algui, 121, algui_pmenu_ctor, pmenu_ctor,
    member_cmd("构造", "PopupMenu_ctor", "构造弹出菜单对象。", abi::sdt_null, 0, nullptr, kObjCtor))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 122, algui_pmenu_copy, pmenu_copy,
    member_cmd("复制", "PopupMenu_copy", "复制弹出菜单对象。", abi::sdt_null, 1, copy_pmenu_args, kObjCopy))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 123, algui_pmenu_dtor, pmenu_dtor,
    member_cmd("析构", "PopupMenu_dtor", "销毁弹出菜单对象。", abi::sdt_null, 0, nullptr, kObjFree))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 124, algui_pmenu_clear, pmenu_clear,
    member_cmd("清空", "Clear", "清空菜单中的全部条目。", abi::sdt_null, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 125, algui_pmenu_add_item, pmenu_add_item,
    member_cmd("添加项", "AddItem", "添加顶层菜单项，返回项索引。", abi::sdt_int, 5, pmenu_add_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 126, algui_pmenu_add_sep, pmenu_add_separator,
    member_cmd("添加分隔线", "AddSeparator", "添加菜单分隔条，返回项索引。", abi::sdt_int, 1, pmenu_sep_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 127, algui_pmenu_add_sub, pmenu_add_sub_item,
    member_cmd("添加子项", "AddSubItem", "在指定父菜单项下添加子菜单项，返回项索引。", abi::sdt_int, 6, pmenu_sub_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 128, algui_pmenu_set_chk, pmenu_set_checked,
    member_cmd("置项勾选", "SetItemChecked", "设置指定菜单项的勾选状态。", abi::sdt_null, 2, pmenu_idx_bool_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 129, algui_pmenu_is_chk, pmenu_is_checked,
    member_cmd("取项勾选", "IsItemChecked", "查询指定菜单项是否已勾选。", abi::sdt_bool, 1, pmenu_idx_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 130, algui_pmenu_set_dis, pmenu_set_disabled,
    member_cmd("置项禁用", "SetItemDisabled", "设置指定菜单项是否禁用。", abi::sdt_null, 2, pmenu_idx_bool_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 131, algui_pmenu_popup, pmenu_popup,
    member_cmd("弹出", "Popup", "在窗口指定坐标弹出菜单并等待选择，返回所选命令号（取消返回 -1）。", abi::sdt_int, 2, pmenu_popup_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 132, algui_pmenu_close, pmenu_close,
    member_cmd("关闭", "Close", "主动关闭当前已弹出的菜单。", abi::sdt_null, 0, nullptr))

// ============================================================================
// 对象 5：子窗口（SubWindow）成员命令注册（槽位 133..152）
// ============================================================================

EDK_DEFINE_NAMED_RAW_CMD(Algui, 133, algui_subwin_ctor, subwin_ctor,
    member_cmd("构造", "SubWindow_ctor", "构造子窗口对象。", abi::sdt_null, 0, nullptr, kObjCtor))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 134, algui_subwin_copy, subwin_copy,
    member_cmd("复制", "SubWindow_copy", "共享句柄复制子窗口对象。", abi::sdt_null, 1, copy_subwin_args, kObjCopy))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 135, algui_subwin_dtor, subwin_dtor,
    member_cmd("析构", "SubWindow_dtor", "销毁子窗口对象引用。", abi::sdt_null, 0, nullptr, kObjFree))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 136, algui_subwin_create, subwin_create,
    member_cmd("创建", "Create", "按布局 JSON 与可选 CSS 创建跨平台次级窗口（支持模态与父窗口归属）。", abi::sdt_bool, 4, subwin_create_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 137, algui_subwin_show, subwin_show,
    member_cmd("显示", "Show", "以非模态方式显示子窗口并立即返回。", abi::sdt_bool, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 138, algui_subwin_show_modal, subwin_show_modal,
    member_cmd("模态显示", "ShowModal", "显示子窗口并等待其关闭，返回关闭时传入的结果码。", abi::sdt_int, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 139, algui_subwin_close, subwin_close,
    member_cmd("关闭", "Close", "关闭子窗口并记录可选结果码。", abi::sdt_null, 1, subwin_close_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 140, algui_subwin_is_open, subwin_is_open,
    member_cmd("是否打开", "IsOpen", "查询子窗口当前是否仍处于存活打开状态。", abi::sdt_bool, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 141, algui_subwin_set_title, subwin_set_title,
    member_cmd("置标题", "SetTitle", "修改子窗口标题栏文字。", abi::sdt_null, 1, subwin_title_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 142, algui_subwin_set_topmost, subwin_set_topmost,
    member_cmd("置置顶", "SetTopmost", "设置子窗口是否置顶显示。", abi::sdt_null, 1, subwin_bool_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 143, algui_subwin_set_text, subwin_set_text,
    member_cmd("置文本", "SetText", "按组件名称修改子窗口内指定组件的文本。", abi::sdt_bool, 2, text_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 144, algui_subwin_get_text, subwin_get_text,
    member_cmd("取文本", "GetText", "按组件名称读取子窗口内指定组件的文本。", abi::sdt_text, 1, text_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 145, algui_subwin_set_prop, subwin_set_prop,
    member_cmd("置属性", "SetProp", "按属性名修改子窗口内指定组件的任意反射属性。", abi::sdt_bool, 3, set_prop_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 146, algui_subwin_get_prop, subwin_get_prop,
    member_cmd("取属性", "GetProp", "按属性名读取子窗口内指定组件的任意反射属性。", abi::sdt_text, 2, get_prop_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 147, algui_subwin_set_style, subwin_set_style,
    member_cmd("置样式", "SetStyle", "实时修改子窗口内指定组件的 CSS 样式属性。", abi::sdt_bool, 3, set_style_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 148, algui_subwin_apply_css, subwin_apply_css,
    member_cmd("重设样式表", "ApplyCss", "对子窗口在线热更新 CSS 样式表。", abi::sdt_int, 1, apply_css_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 149, algui_subwin_bind_event, subwin_bind_event,
    member_cmd("绑定组件事件", "BindEvent", "绑定子窗口内指定组件的反射事件处理子程序。", abi::sdt_bool, 3, bind_event_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 150, algui_subwin_bind_action, subwin_bind_action,
    member_cmd("绑定动作事件", "BindAction", "绑定子窗口内 JSON command 动作名的处理子程序。", abi::sdt_bool, 2, binding))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 151, algui_subwin_bind_close, subwin_bind_close,
    member_cmd("绑定关闭事件", "BindClose", "绑定子窗口关闭时触发的无参数子程序。", abi::sdt_bool, 1, subwin_close_bind_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 152, algui_subwin_screenshot, subwin_screenshot,
    member_cmd("截图", "Screenshot", "将子窗口当前画面离屏渲染并保存为 PNG 图片。", abi::sdt_bool, 3, screenshot_args))

// 补充农历反推与历法辅助全局命令（槽位 153..155）
EDK_DEFINE_NAMED_RAW_CMD(Algui, 153, algui_lunar_to_solar, cmd_lunar_to_solar,
    command("农历转公历", "LunarToSolar", "将 1900-2100 年间农历日期反向换算为公历日期文本（YYYY-MM-DD），无此日期返回空文本。", abi::sdt_text, 4, lunar_to_solar_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 154, algui_lunar_leap_month_cmd, cmd_lunar_leap_month,
    command("取农历闰月", "GetLunarLeapMonth", "返回指定农历年的闰月月份（1..12），无闰月或越界返回 0。", abi::sdt_int, 1, lunar_year_arg))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 155, algui_lunar_month_days_cmd, cmd_lunar_month_days,
    command("取农历月天数", "GetLunarMonthDays", "返回指定农历年月的天数（29 或 30），无效或无对应闰月返回 0。", abi::sdt_int, 3, lunar_month_days_args))
