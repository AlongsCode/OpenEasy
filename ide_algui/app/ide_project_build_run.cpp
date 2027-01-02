#include "debug/debug_subsystem.hpp"
#include "ide_project_io_internal.hpp"
#include "dialogs_ide.h"
#include "ide_mobile_designer.hpp"
#include "ide_universal_designer.hpp"
#include "ide_core/ide_module_catalog.hpp"
#include "ide_core/ide_table_commit.hpp"
#include <easy_lang/ui_dsl.hpp>
#include <charconv>
#include <regex>
#include <set>
#include <sstream>
#include <yyjson.h>

namespace easycore_ide {

static constexpr const char* android_permissions[] = {
    "INTERNET", "ACCESS_NETWORK_STATE", "CAMERA",
    "RECORD_AUDIO", "ACCESS_COARSE_LOCATION", "ACCESS_FINE_LOCATION",
    "READ_MEDIA_IMAGES", "POST_NOTIFICATIONS", "BLUETOOTH_SCAN",
    "BLUETOOTH_CONNECT", "VIBRATE", "WAKE_LOCK"
};

static bool android_passwords_match(const IdeApp& app) {
    const auto& session = app.android_signing;
    if (session.input.empty() || session.project != app.project_doc.path_utf8 || session.settings_hash.empty())
        return false;
    auto file = core::utf8_to_fs_path(session.project);
    file.replace_extension(".android.json");
    return ec::platform::sha256_file_hex(core::fs_path_to_utf8(file)) == session.settings_hash;
}

static bool android_valid_permission(const std::string& value) {
    static const std::regex name(R"([a-zA-Z_][a-zA-Z0-9_]*(\.[a-zA-Z_][a-zA-Z0-9_]*)+)");
    return std::regex_match(value, name);
}

static bool android_can_edit(yyjson_mut_val* root) {
    if (auto* list = yyjson_mut_obj_get(root, "permissions")) {
        if (!yyjson_mut_is_arr(list)) return false;
        size_t i, count;
        yyjson_mut_val* item;
        yyjson_mut_arr_foreach(list, i, count, item) {
            if (!yyjson_mut_is_str(item) || !android_valid_permission(yyjson_mut_get_str(item))) return false;
        }
    }
    if (auto* signing = yyjson_mut_obj_get(root, "signing")) {
        const auto* mode = yyjson_mut_get_str(yyjson_mut_obj_get(signing, "mode"));
        if (!mode || (std::strcmp(mode, "debug") && std::strcmp(mode, "release"))) return false;
        size_t i, count;
        yyjson_mut_val *key, *value;
        yyjson_mut_obj_foreach(signing, i, count, key, value) {
            const std::string_view k = yyjson_mut_get_str(key);
            if (!yyjson_mut_is_str(value) || (k != "keystore" && k != "alias" && k != "mode")) return false;
        }
    }
    return true;
}

static void android_load_options(IdeApp& app, DialogSession& sess, yyjson_mut_val* root) {
    if (auto* sdk = yyjson_mut_obj_get(root, "compileSdk"); yyjson_mut_is_int(sdk))
        alg_widget_set_text(sess.find("compileSdk"), std::to_string(yyjson_mut_get_int(sdk)).c_str());
    std::string extra;
    if (auto* list = yyjson_mut_obj_get(root, "permissions")) {
        size_t i, count;
        yyjson_mut_val* item;
        yyjson_mut_arr_foreach(list, i, count, item) {
            const std::string name = yyjson_mut_get_str(item);
            bool known = false;
            for (auto id : android_permissions) {
                if (name != std::string("android.permission.") + id) continue;
                algui_check_box_set_checked(sess.find(id), 1);
                known = true;
                break;
            }
            if (!known) {
                if (!extra.empty()) extra += ' ';
                extra += name;
            }
        }
    }
    alg_widget_set_text(sess.find("extraPermissions"), extra.c_str());
    if (auto* signing = yyjson_mut_obj_get(root, "signing")) {
        algui_check_box_set_checked(sess.find("release"),
            std::strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(signing, "mode")), "release") == 0);
        if (auto* path = yyjson_mut_get_str(yyjson_mut_obj_get(signing, "keystore")))
            alg_widget_set_text(sess.find("keystore"), path);
        if (auto* alias = yyjson_mut_get_str(yyjson_mut_obj_get(signing, "alias")))
            alg_widget_set_text(sess.find("keyAlias"), alias);
        if (android_passwords_match(app)) {
            const auto& input = app.android_signing.input;
            const auto pos = input.find('\n');
            if (pos != std::string::npos) {
                alg_widget_set_text(sess.find("storePassword"), input.substr(0, pos).c_str());
                alg_widget_set_text(sess.find("keyPassword"), input.substr(pos + 1).c_str());
            } else {
                alg_widget_set_text(sess.find("storePassword"), input.c_str());
                alg_widget_set_text(sess.find("keyPassword"), "");
            }
        }
    }
}

static std::string android_field(DialogSession& sess, const char* id) {
    const auto* value = alg_widget_get_text(sess.find(id));
    return value ? value : "";
}

static bool android_has_newline(std::string_view value) noexcept {
    return value.find_first_of("\r\n") != std::string_view::npos;
}

static bool android_valid_alias(std::string_view alias) noexcept {
    const auto first = alias.find_first_not_of(" \t");
    return first != std::string_view::npos && !android_has_newline(alias) && alias[first] != '-';
}

static void android_choose_key(IdeApp& app, DialogSession& sess, bool create) {
    const auto hint = sess.find("hint");
    const auto alias = android_field(sess, "keyAlias");
    const auto store = android_field(sess, "storePassword");
    const auto key_password = android_field(sess, "keyPassword");
    const auto input = store + "\n" + key_password;
    if (create) {
        if (!android_valid_alias(alias)) {
            alg_widget_set_text(hint, "请输入有效的密钥别名（不能换行、为空或以 '-' 开头）。");
            return;
        }
        if (store.empty() || android_has_newline(store) || android_has_newline(key_password) || input.size() > 4096) {
            alg_widget_set_text(hint, "请先输入单行密钥库密码和私钥密码，密码总长度不能超过 4095 字节。");
            return;
        }
    }
    open_ide_file_dialog(app, create ? ALGUI_FILE_DLG_SAVE : ALGUI_FILE_DLG_OPEN,
        create ? "新建发布密钥库" : "选择发布密钥库", "Android 密钥库|*.p12;*.jks;*.pfx|所有文件|*.*",
        [edit = sess.find("keystore"), release = sess.find("release"), hint, create, alias, input](const std::string& path) {
            if (create) {
                auto tool = core::android_packager_path(core::resolve_toolchain_root());
                int32_t code = -1;
                std::string message;
                if (tool.empty() || !ec::platform::run_process_capture(tool,
                        {"--generate-keystore", path, "--key-alias", alias, "--signing-stdin"}, "",
                        [&message](const std::string& line) { if (!line.empty()) message = line; },
                        code, {}, input) || code != 0) {
                    alg_widget_set_text(hint, message.empty() ? "无法生成密钥库，请检查 Android 打包工具和 JDK。" : message.c_str());
                    return;
                }
            }
            alg_widget_set_text(edit, path.c_str());
            algui_check_box_set_checked(release, 1);
            alg_widget_set_text(hint, create ? "已生成密钥库，请妥善备份文件和密码。" : "请填写此密钥的别名和密码。");
        }, true, sess.win, {}, "p12");
}

std::unique_ptr<DialogSession> open_android_settings(IdeApp& app, bool show, bool* out_zero_diag, alg_window owner) {
    namespace fs = std::filesystem;
    if (show && (is_debug_readonly(app) || app.safe_view_only || !using_universal(app))) return {};
    if (show && app.project_doc.path_utf8.empty()) {
        save_current_project(app, false, {}, [&app](bool saved) {
            if (saved) defer_ui_task(app, [&app] { open_android_settings(app); });
        });
        return {};
    }
    auto file = core::utf8_to_fs_path(app.project_doc.path_utf8);
    file.replace_extension(".android.json");
    std::error_code ec;
    const bool exists = !app.project_doc.path_utf8.empty() && fs::exists(file, ec);
    std::shared_ptr<yyjson_mut_doc> settings;
    if (exists) {
        std::ifstream in(file, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), {});
        if (text.starts_with("\xef\xbb\xbf")) text.erase(0, 3);
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
            yyjson_read(text.data(), text.size(), 0), yyjson_doc_free);
        if (doc && yyjson_is_obj(yyjson_doc_get_root(doc.get())))
            settings.reset(yyjson_doc_mut_copy(doc.get(), nullptr), yyjson_mut_doc_free);
    } else if (!ec) {
        settings.reset(yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
        yyjson_mut_doc_set_root(settings.get(), yyjson_mut_obj(settings.get()));
    }
    if (!settings) {
        log_out(app, ALG_CONSOLE_ERROR, "无法读取 Android 打包设置，请检查 JSON 文件：" + core::fs_path_to_utf8(file));
        show_ide_toast(app, "无法读取 Android 打包设置，原文件已保留", 3);
        return {};
    }
    static constexpr const char* backends[] = {"auto", "light", "gradle"};
    auto* root = yyjson_mut_doc_get_root(settings.get());
    if (!android_can_edit(root)) {
        log_out(app, ALG_CONSOLE_ERROR, "请检查 Android 配置文件中的 permissions 和 signing，签名密码不能写在工程中。");
        show_ide_toast(app, "权限或签名配置无效，原文件已保留", 3);
        return {};
    }
    return open_json_dialog(app.engine, owner ? owner : app.window, "android_settings", "Android 打包设置", 620, 430, false,
        [&app, root, file](DialogSession& sess) {
            android_load_options(app, sess, root);
            auto get = [root](const char* key, const char* fallback = "") {
                const auto* value = yyjson_mut_get_str(yyjson_mut_obj_get(root, key));
                return value ? value : fallback;
            };
            const std::string_view backend = get("backend", "auto");
            algui_combo_box_set_selected(sess.find("backend"), backend == "gradle" ? 2 : backend == "light" ? 1 : 0);
            for (auto key : {"label", "appId", "icon", "versionName"})
                alg_widget_set_text(sess.find(key), get(key, std::strcmp(key, "versionName") == 0 ? "1.0" : ""));
            auto* code = yyjson_mut_obj_get(root, "versionCode");
            alg_widget_set_text(sess.find("versionCode"), code ? std::to_string(yyjson_mut_get_int(code)).c_str() : "1");
            if (auto* port = yyjson_mut_obj_get(root, "debugPort"))
                alg_widget_set_text(sess.find("debugPort"), std::to_string(yyjson_mut_get_int(port)).c_str());
            const auto hint = "配置文件  " + core::fs_path_to_utf8(file.filename());
            alg_widget_set_text(sess.find("hint"), hint.c_str());
        },
        [&app, file, settings, root](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0) return sess.request_close();
            if (std::strcmp(cmd, "browse_key") == 0 || std::strcmp(cmd, "create_key") == 0)
                return android_choose_key(app, sess, std::strcmp(cmd, "create_key") == 0);
            if (std::strcmp(cmd, "browse") == 0) {
                open_ide_file_dialog(app, ALGUI_FILE_DLG_OPEN, "选择 Android 启动图标",
                    "启动图标|*.png;*.webp;*.jpg;*.jpeg;*.xml",
                    [file, edit = sess.find("icon")](const std::string& chosen) {
                        const auto relative = core::utf8_to_fs_path(chosen).lexically_relative(file.parent_path());
                        alg_widget_set_text(edit, relative.empty() ? chosen.c_str() : core::fs_path_to_utf8(relative).c_str());
                    }, true, sess.win);
                return;
            }
            if (std::strcmp(cmd, "ok") != 0 || sess.closing) return;
            const auto hint = sess.find("hint");
            auto integer = [&sess](const char* key, int max_value, int& result, bool optional = false) {
                const std::string text = alg_widget_get_text(sess.find(key));
                if (text.empty()) return optional;
                const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
                return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() &&
                       result > 0 && result <= max_value;
            };
            int version = 0;
            if (!integer("versionCode", 2100000000, version)) {
                alg_widget_set_text(hint, "版本号应为 1 到 2100000000 之间的整数。");
                return;
            }
            int port = 0;
            if (!integer("debugPort", 65535, port, true)) {
                alg_widget_set_text(hint, "JDWP 端口应为 1 到 65535 之间的整数，留空不启用。");
                return;
            }
            int sdk = 0;
            if (!integer("compileSdk", 2147483647, sdk, true) || (sdk && sdk < 28)) {
                alg_widget_set_text(hint, "请填写 28 或更高的编译 SDK 级别，留空自动选择。");
                return;
            }
            const auto id = android_field(sess, "appId");
            static const std::regex app_id(R"([a-zA-Z][a-zA-Z0-9_]*(\.[a-zA-Z][a-zA-Z0-9_]*)+)");
            if (!id.empty() && !std::regex_match(id, app_id)) {
                alg_widget_set_text(hint, "包名至少含两段，每段以字母开头，例如 com.example.app。");
                return;
            }
            std::set<std::string> permissions;
            for (auto key : android_permissions)
                if (algui_check_box_is_checked(sess.find(key))) permissions.insert(std::string("android.permission.") + key);
            auto extra = android_field(sess, "extraPermissions");
            std::replace(extra.begin(), extra.end(), ',', ' ');
            std::istringstream names(extra);
            for (std::string name; names >> name;) {
                if (!android_valid_permission(name)) {
                    alg_widget_set_text(hint, "其他权限请填写完整名称，例如 android.permission.NFC。");
                    return;
                }
                permissions.insert(name);
            }
            const bool release = algui_check_box_is_checked(sess.find("release")) != 0;
            const auto path = android_field(sess, "keystore");
            const auto alias = android_field(sess, "keyAlias");
            const auto store = android_field(sess, "storePassword");
            const auto key_password = android_field(sess, "keyPassword");
            std::error_code ec;
            if (release && (path.empty() || !fs::is_regular_file(file.parent_path() / core::utf8_to_fs_path(path), ec))) {
                alg_widget_set_text(hint, "请先选择或新建发布密钥库。");
                return;
            }
            if ((release && !android_valid_alias(alias)) || (!alias.empty() && android_has_newline(alias))) {
                alg_widget_set_text(hint, "请输入有效的密钥别名（不能换行、为空或以 '-' 开头）。");
                return;
            }
            if (android_has_newline(store) || android_has_newline(key_password) ||
                (release && ((store.empty() && !key_password.empty()) || store.size() + key_password.size() > 4095))) {
                alg_widget_set_text(hint, "请检查密钥库密码和私钥密码（不能包含换行，总长度不能超过 4095 字节）。");
                return;
            }
            const std::string icon = alg_widget_get_text(sess.find("icon"));
            if (!icon.empty() && !fs::is_regular_file(file.parent_path() / core::utf8_to_fs_path(icon), ec)) {
                alg_widget_set_text(hint, "找不到图标文件，请重新选择或清空图标路径。");
                return;
            }
            auto* doc = settings.get();
            for (auto key : {"label", "appId", "icon", "versionName"}) {
                yyjson_mut_obj_remove_key(root, key);
                const char* value = alg_widget_get_text(sess.find(key));
                if (value && *value) yyjson_mut_obj_add_strcpy(doc, root, key, value);
            }
            for (auto key : {"compileSdk", "permissions", "signing"}) yyjson_mut_obj_remove_key(root, key);
            if (sdk) yyjson_mut_obj_add_int(doc, root, "compileSdk", sdk);
            if (!permissions.empty()) {
                auto* list = yyjson_mut_obj_add_arr(doc, root, "permissions");
                for (const auto& name : permissions) yyjson_mut_arr_add_strcpy(doc, list, name.c_str());
            }
            if (release || !path.empty() || !alias.empty()) {
                auto* signing = yyjson_mut_obj_add_obj(doc, root, "signing");
                yyjson_mut_obj_add_str(doc, signing, "mode", release ? "release" : "debug");
                if (!path.empty()) yyjson_mut_obj_add_strcpy(doc, signing, "keystore", path.c_str());
                if (!alias.empty()) yyjson_mut_obj_add_strcpy(doc, signing, "alias", alias.c_str());
            }
            yyjson_mut_obj_remove_key(root, "versionCode");
            yyjson_mut_obj_add_int(doc, root, "versionCode", version);
            yyjson_mut_obj_remove_key(root, "debugPort");
            if (port) yyjson_mut_obj_add_int(doc, root, "debugPort", port);
            const int index = std::clamp<int>(algui_combo_box_selected(sess.find("backend")), 0, 2);
            yyjson_mut_obj_remove_key(root, "backend");
            yyjson_mut_obj_add_str(doc, root, "backend", backends[index]);
            std::unique_ptr<char, decltype(&std::free)> json(
                yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr), std::free);
            std::string error;
            if (!json || !core::write_project_sidecar(file, json.get(), error)) {
                alg_widget_set_text(hint, "保存失败，请检查目录权限和磁盘空间。");
                if (!error.empty()) log_out(app, ALG_CONSOLE_ERROR, error);
                return;
            }
            app.android_signing = {};
            if (release && !store.empty()) {
                app.android_signing = {app.project_doc.path_utf8, ec::platform::sha256_hex(json.get()),
                                       store + "\n" + key_password};
            }
            sync_status_and_title(app, "已保存 Android 打包设置");
            sess.request_close();
        }, show, out_zero_diag);
}

static void select_android_device(IdeApp& app, const core::BuildResult& result) {
    const auto id = app.project_doc.raw.program.programGuid;
    const auto arch = effective_build_arch(app);
    open_json_dialog(app.engine, app.window, "list_select", "选择 Android 调试设备", 510, 328, true,
        [&result](DialogSession& sess) {
            alg_widget_set_text(sess.find("ls_prompt"), result.summary.c_str());
            const auto list = sess.find("ls_list");
            alg_list_column cols[2]{
                {"设备序列号", 230.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"型号", 0.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            };
            algui_list_view_set_column_defs(list, cols, 2);
            algui::ListView view(list);
            for (const auto& device : result.android_devices) {
                const char* cells[] = {device.serial.c_str(), device.model.c_str()};
                view.add_row(cells, 2);
            }
            algui_list_view_set_selected(list, 0);
        },
        [&app, devices = result.android_devices, id, arch, target = ensure_debug_subsystem(app).target](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0) return sess.request_close();
            if (std::strcmp(cmd, "ok") != 0 || sess.closing) return;
            const auto row = algui_list_view_selected(sess.find("ls_list"));
            if (row < 0 || static_cast<size_t>(row) >= devices.size()) return;
            sess.request_close();
            defer_ui_task(app, [&app, id, arch, target, serial = devices[row].serial] {
                if (!app.project_doc.loaded || app.project_doc.raw.program.programGuid != id ||
                    effective_build_arch(app) != arch || is_debug_readonly(app)) return;
                ensure_debug_subsystem(app).target = target;
                (void)build_current_project(app, core::BuildMode::Debug, {}, -1, {}, serial);
            });
        });
}

void poll_android_build(IdeApp& app) {
    std::deque<std::string> lines;
    core::BuildResult res;
    const bool done = app.android_build.poll(lines, res);
    for (const auto& line : lines) {
        if (line.starts_with("[ADB] serial=") && !app.android_build.stopping() && !is_debug_session_paused(app))
            sync_status_and_title(app, "Android 源码调试中，按 Ctrl+F5 停止");
        project_io_detail::log_build_line(app, line);
    }
    if (!done) return;
    // 无设备、编译失败或应用退出时也要回收尚未连接的监听端。
    (void)stop_debug_session(app);
    set_debug_readonly(app, false);
    if (app.android_build.stopping()) {
        sync_status_and_title(app, "Android 任务已停止");
    } else if (!res.android_devices.empty()) {
        sync_status_and_title(app, "请选择 Android 设备");
        select_android_device(app, res);
    } else {
        project_io_detail::finish_project_build(app, res);
    }
}

struct IdeApp::DesktopBuildWorker {
    IdeApp*               app = nullptr;
    alg_engine            engine = 0;
    std::atomic<bool>     alive{true};
    std::atomic<bool>     running{false};
    std::atomic<uint64_t> active_gen{0};
    std::mutex            mtx;
    std::thread           worker;
};

namespace {

struct DesktopBuildLogPayload {
    std::weak_ptr<IdeApp::DesktopBuildWorker> worker;
    uint64_t                                  gen = 0;
    std::string                               line;
};

struct DesktopBuildMaterializedAsm {
    uint32_t                                    asm_id = 0;
    std::vector<eobjparse::sections::Handler>   handlers;
};

struct DesktopBuildDonePayload {
    std::weak_ptr<IdeApp::DesktopBuildWorker>       worker;
    uint64_t                                        gen = 0;
    std::array<eobjparse::u8, 16>                   project_guid{};
    std::string                                     project_path;
    bool                                            deferred_ok = true;
    std::vector<core::BuildDiagnostic>              deferred_diags;
    std::vector<std::string>                        deferred_log_lines;
    std::vector<DesktopBuildMaterializedAsm>        materialized_asms;
    core::BuildResult                               res;
    std::function<void(const core::BuildResult&)>   on_async_finished;
};

void ALG_CALL release_desktop_build_log_payload(void* user) {
    delete static_cast<DesktopBuildLogPayload*>(user);
}

void ALG_CALL apply_desktop_build_log_on_ui(void* user) {
    auto* p = static_cast<DesktopBuildLogPayload*>(user);
    if (!p) return;
    auto w = p->worker.lock();
    if (!w || !w->alive.load(std::memory_order_acquire) || !w->app) return;
    if (w->active_gen.load(std::memory_order_acquire) != p->gen) return;
    project_io_detail::log_build_line(*w->app, p->line);
}

void ALG_CALL release_desktop_build_done_payload(void* user) {
    delete static_cast<DesktopBuildDonePayload*>(user);
}

void ALG_CALL apply_desktop_build_done_on_ui(void* user) {
    auto* p = static_cast<DesktopBuildDonePayload*>(user);
    if (!p) return;
    auto w = p->worker.lock();
    if (!w || !w->alive.load(std::memory_order_acquire) || !w->app) return;
    if (w->active_gen.load(std::memory_order_acquire) != p->gen) return;

    {
        std::thread finished;
        {
            std::lock_guard<std::mutex> lk(w->mtx);
            finished = std::move(w->worker);
        }
        if (finished.joinable()) finished.join();
    }
    w->running.store(false, std::memory_order_release);

    IdeApp& app = *w->app;
    const bool same_project =
        app.project_doc.loaded &&
        app.project_doc.raw.program.programGuid == p->project_guid &&
        app.project_doc.path_utf8 == p->project_path;
    if (!same_project) {
        sync_toolbar_state(app);
        return;
    }

    // 回填已在后台完成实体化的惰性 Easy 程序集，避免后续编译重复编译。
    if (!p->materialized_asms.empty()) {
        std::unordered_set<uint32_t> dirty_asm_ids;
        for (const auto& d : app.doc_list) {
            if (d.kind == DocTabInfo::Kind::Code && d.dirty && d.asm_index >= 0 &&
                static_cast<size_t>(d.asm_index) < app.project_doc.raw.program.assemblies.size()) {
                dirty_asm_ids.insert(
                    app.project_doc.raw.program.assemblies[static_cast<size_t>(d.asm_index)].id);
            }
        }
        auto& handlers = app.project_doc.raw.program.handlers;
        for (auto& m : p->materialized_asms) {
            if (dirty_asm_ids.count(m.asm_id) > 0u) continue;
            if (!core::is_deferred_ez_assembly(app.project_doc.path_utf8, m.asm_id)) continue;
            std::vector<size_t> idxs;
            for (size_t hi = 0; hi < handlers.size(); ++hi) {
                if (handlers[hi].assembly == m.asm_id) idxs.push_back(hi);
            }
            if (idxs.size() != m.handlers.size()) continue;
            bool ids_match = true;
            for (size_t k = 0; k < idxs.size(); ++k) {
                if (handlers[idxs[k]].id != m.handlers[k].id) {
                    ids_match = false;
                    break;
                }
            }
            if (!ids_match) continue;
            for (size_t k = 0; k < idxs.size(); ++k) {
                handlers[idxs[k]] = std::move(m.handlers[k]);
            }
            core::clear_deferred_ez_assembly(app.project_doc.path_utf8, m.asm_id);
        }
    }

    if (!p->deferred_ok) {
        for (const auto& line : p->deferred_log_lines) {
            project_io_detail::log_build_line(app, line);
        }
        app.build_diagnostics = p->deferred_diags;
        refresh_resource_duplicate_marks(app);
        rebuild_error_list(app);
        if (app.dock && app.slot_errors) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_errors, true).select(app.slot_errors);
        }
        sync_status_and_title(app, "代码页编译检查失败，请查看错误列表");
        show_ide_toast(app, "编译失败，请查看错误列表", 3);
        sync_toolbar_state(app);
        if (p->on_async_finished) p->on_async_finished(p->res);
        return;
    }

    project_io_detail::finish_project_build(app, p->res);
    sync_toolbar_state(app);
    if (p->on_async_finished) p->on_async_finished(p->res);
}

} // namespace

bool is_desktop_build_active(const IdeApp& app) noexcept {
    return app.desktop_build_worker &&
           app.desktop_build_worker->running.load(std::memory_order_acquire);
}

void stop_async_desktop_build(IdeApp& app) {
    auto w = std::move(app.desktop_build_worker);
    if (!w) return;
    w->alive.store(false, std::memory_order_release);
    w->active_gen.fetch_add(1, std::memory_order_acq_rel);
    std::thread t;
    {
        std::lock_guard<std::mutex> lk(w->mtx);
        t = std::move(w->worker);
    }
    if (t.joinable()) t.join();
    w->running.store(false, std::memory_order_release);
}

core::BuildResult build_current_project(IdeApp& app, core::BuildMode mode,
                                        const std::string& explicit_output,
                                        int arch_override,
                                        std::function<void()> resume_after_repair,
                                        const std::string& android_device,
                                        std::function<void(const core::BuildResult&)> on_async_finished) {
    core::BuildResult fail;
    if (is_debug_readonly(app)) {
        fail.summary = "请先结束调试，再重新编译工程。";
        log_out(app, ALG_CONSOLE_WARN, fail.summary);
        return fail;
    }
    if (is_desktop_build_active(app)) {
        fail.summary = "正在编译工程，请等待当前编译完成。";
        log_out(app, ALG_CONSOLE_WARN, fail.summary);
        return fail;
    }
    if (!ensure_project_doc_ready(app)) {
        fail.summary = "无法初始化工程文档";
        log_out(app, ALG_CONSOLE_ERROR, fail.summary);
        return fail;
    }
#ifdef _WIN32
    // 若旧版 krnln 易模块正在后台自动升级，或工程中仍有未升级的旧版易模块（含重定位/手动编辑引入），
    // 自动等待或触发 easy_migrate 升级后再继续编译，避免直接撞上 easycl 的“旧项目依赖 krnln”报错。
    if (!app.suppress_mru_persist && app.engine != 0) {
        auto make_resume_build = [&app, mode, explicit_output, arch_override,
                                  resume_after_repair, android_device, on_async_finished](
                                     std::vector<size_t> expected_indices) {
            return [&app, mode, explicit_output, arch_override,
                    resume_after_repair = std::move(resume_after_repair),
                    android_device, on_async_finished = std::move(on_async_finished),
                    expected_indices = std::move(expected_indices)]() mutable {
                const auto& cur_mods = app.project_doc.raw.moduleRecords.modules;
                for (size_t mi : expected_indices) {
                    if (mi >= cur_mods.size()) continue;
                    const std::string res_p = core::resolve_module_reference_path_cached(
                        cur_mods[mi].path, app.project_doc.path_utf8, app.general_settings.module_dirs);
                    if (res_p.empty()) continue;
                    const std::string pw = core::lookup_module_password(
                        app.project_doc, cur_mods[mi].path, cur_mods[mi].name);
                    core::EcModuleSummary s;
                    std::string e;
                    if (core::inspect_ec_module_file(res_p, pw, s, e) && s.is_legacy_unencrypted()) {
                        return; // 升级未成功时中止，避免死循环
                    }
                }
                (void)build_current_project(app, mode, explicit_output, arch_override,
                                            std::move(resume_after_repair), android_device,
                                            std::move(on_async_finished));
            };
        };

        if (app.module_migration.valid()) {
            auto prev_done = std::move(app.module_migration_on_done);
            auto next_build = make_resume_build({});
            app.module_migration_on_done = [prev_done = std::move(prev_done),
                                            next_build = std::move(next_build)]() mutable {
                if (prev_done) prev_done();
                next_build();
            };
            core::BuildResult queued;
            queued.queued = true;
            queued.summary = "正在自动升级旧版易模块，完成后将自动继续编译…";
            log_out(app, ALG_CONSOLE_INFO, queued.summary);
            sync_status_and_title(app, queued.summary.c_str());
            return queued;
        }

        if (!app.project_doc.raw.moduleRecords.modules.empty()) {
            std::vector<size_t> legacy_indices;
            const auto& mods = app.project_doc.raw.moduleRecords.modules;
            for (size_t mi = 0; mi < mods.size(); ++mi) {
                const auto& m = mods[mi];
                const std::string resolved = core::resolve_module_reference_path_cached(
                    m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
                if (resolved.empty()) continue;
                const std::string pw = core::lookup_module_password(app.project_doc, m.path, m.name);
                const auto st = probe_ec_module_status_cached(app, resolved, pw);
                if ((st.loaded && st.runtime_kind == core::EcRuntimeKind::Legacy &&
                     !st.was_encrypted && !st.protected_module) ||
                    (st.loaded && st.runtime_kind == core::EcRuntimeKind::Ert && st.has_pending_statements)) {
                    legacy_indices.push_back(mi);
                }
            }
            if (!legacy_indices.empty()) {
                offer_legacy_ec_migration(app, legacy_indices, app.window, make_resume_build(legacy_indices));
                if (app.module_migration.valid()) {
                    core::BuildResult queued;
                    queued.queued = true;
                    queued.summary = "检测到未升级的旧版易模块，正在自动升级，完成后将自动继续编译…";
                    log_out(app, ALG_CONSOLE_INFO, queued.summary);
                    sync_status_and_title(app, queued.summary.c_str());
                    return queued;
                }
            }
        }
    }
#endif
    commit_active_input(app);
    if (using_mobile_native(app)) {
        (void)mobile_designer::flush_to_doc(app);
    }
    if (!sync_all_forms_to_doc(app)) {
        fail.summary = "同步设计窗体失败，已取消编译";
        log_out(app, ALG_CONSOLE_ERROR, fail.summary);
        return fail;
    }
    if (explicit_output.empty() && app.general_settings.save_before_build &&
        !app.safe_view_only && !app.project_doc.path_utf8.empty() && is_ide_project_dirty(app)) {
        if (!save_current_project(app, false, app.project_doc.path_utf8)) {
            fail.summary = "编译前自动保存失败，已取消编译";
            log_out(app, ALG_CONSOLE_ERROR, fail.summary);
            return fail;
        }
    }
    // 移动原生工程编译直接读取磁盘 *.eproj 目录：即便 F7 / “编译导出”带显式输出路径
    // 或关闭了编译前自动保存，也必须先把内存中已修改的 .ui.ez 写入磁盘再启动 openeasy-mobilec。
    if (using_mobile_native(app) && !app.safe_view_only && !app.project_doc.path_utf8.empty() &&
        !app.project_doc.mobile_page_uis.empty()) {
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::path eproj_path = core::utf8_to_fs_path(app.project_doc.path_utf8);
        if (fs::is_directory(eproj_path, ec) && !ec) {
            eproj_path = core::resolve_ez_manifest_path(eproj_path);
        }
        ec.clear();
        if (!eproj_path.empty() && fs::is_regular_file(eproj_path, ec) && !ec &&
            easy_lang::is_eproj_path(eproj_path)) {
            const fs::path project_root = eproj_path.has_parent_path() ? eproj_path.parent_path() : fs::path(".");
            std::string source_dir = "src";
            easy_lang::EzManifest mf;
            if (easy_lang::load_ez_manifest_file(eproj_path, mf)) {
                const std::string eff = mf.effective_source_dir();
                if (!eff.empty() && easy_lang::is_safe_project_rel_path(eff)) {
                    source_dir = eff;
                }
            }
            const fs::path src_root = project_root / core::utf8_to_fs_path(source_dir);
            fs::create_directories(src_root, ec);
            for (const auto& [page_name, ui_src] : app.project_doc.mobile_page_uis) {
                if (page_name.empty() || ui_src.empty()) continue;
                if (page_name == "." || page_name == ".." ||
                    page_name.find_first_of("/\\:") != std::string::npos) {
                    continue;
                }
                const fs::path ui_path = src_root / core::utf8_to_fs_path(page_name + ".ui.ez");
                bool same = false;
                ec.clear();
                if (fs::is_regular_file(ui_path, ec) && !ec) {
                    const auto existing_sz = fs::file_size(ui_path, ec);
                    if (!ec && existing_sz == static_cast<std::uintmax_t>(ui_src.size())) {
                        std::ifstream ifs(ui_path, std::ios::binary);
                        if (ifs) {
                            std::string existing(ui_src.size(), '\0');
                            if (ifs.read(existing.data(), static_cast<std::streamsize>(existing.size())) &&
                                existing == ui_src) {
                                same = true;
                            }
                        }
                    }
                }
                if (same) continue;
                std::ofstream ofs(ui_path, std::ios::binary | std::ios::trunc);
                if (!ofs) {
                    fail.summary = "编译前写入移动原生页面文件失败: " + core::fs_path_to_utf8(ui_path);
                    log_out(app, ALG_CONSOLE_ERROR, fail.summary);
                    return fail;
                }
                ofs.write(ui_src.data(), static_cast<std::streamsize>(ui_src.size()));
                ofs.close();
                if (!ofs.good()) {
                    fail.summary = "编译前写入移动原生页面文件失败: " + core::fs_path_to_utf8(ui_path);
                    log_out(app, ALG_CONSOLE_ERROR, fail.summary);
                    return fail;
                }
            }
        }
    }

    const core::BuildArch eff_arch = arch_override >= 0 && arch_override <= 5
        ? static_cast<core::BuildArch>(arch_override) : effective_build_arch(app);
    const bool use_async_desktop =
        !app.suppress_mru_persist &&
        app.engine != 0 &&
        !core::is_android_arch(eff_arch) &&
        app.project_doc.source_statement_issues.empty();

    if (!sync_all_code_editors_to_doc(app, CodeSync::Build, /*defer_closed_ez=*/use_async_desktop)) {
        fail.summary = "代码页编译检查失败，请查看错误列表";
        fail.diagnostics = app.build_diagnostics;
        return fail;
    }
    if (explicit_output.empty()) {
        maybe_create_rolling_backup(app, "prebuild");
    }

    if (app.dock && app.slot_output) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_output, true).select(app.slot_output);
    }

    core::BuildRequest req;
    req.mode = mode;
    req.arch = eff_arch;
    req.android_device = android_device;
    if (core::is_android_arch(req.arch) && mode != core::BuildMode::Debug && android_passwords_match(app))
        req.android_signing_input = app.android_signing.input;
    req.output_path_utf8 = explicit_output;
    for (const auto& [slot, lib] : app.fne_host.active_libraries()) {
        if (!lib.loaded) continue;
        core::InstalledLibrarySnapshot snap;
        snap.slot = slot;
        snap.file_stem = lib_stem_lower(!lib.file_name.empty() ? lib.file_name : lib.path_utf8);
        snap.name = lib.name;
        snap.path_utf8 = lib.path_utf8;
        snap.major_ver = lib.major_ver;
        snap.minor_ver = lib.minor_ver;
        snap.cmd_count = lib.cmd_count;
        snap.type_count = lib.type_count;
        snap.const_count = lib.const_count;
        snap.loaded = true;
        req.installed_libraries.push_back(std::move(snap));
    }

    if (core::is_android_arch(req.arch) && mode != core::BuildMode::Package &&
        app.project_doc.source_statement_issues.empty()) {
        core::BuildResult queued;
        if (mode == core::BuildMode::Debug) {
            if (!start_android_source_debug(app, req, queued.summary)) {
                log_out(app, ALG_CONSOLE_ERROR, "启动 Android 源码调试失败：" + queued.summary);
                return queued;
            }
        }
        if (!app.android_build.start(app.project_doc, std::move(req), queued.summary)) {
            (void)stop_debug_session(app);
            log_out(app, ALG_CONSOLE_ERROR, queued.summary);
            return queued;
        }
        queued.queued = true;
        queued.summary = mode == core::BuildMode::Debug ? "正在连接 Android 设备…" : "正在构建 APK…";
        set_debug_readonly(app, true);
        sync_status_and_title(app, queued.summary.c_str());
        arm_debug_ticker(app);
        return queued;
    }

    if (use_async_desktop) {
        if (!app.desktop_build_worker) {
            auto w = std::make_shared<IdeApp::DesktopBuildWorker>();
            w->app = &app;
            w->engine = app.engine;
            app.desktop_build_worker = std::move(w);
        }
        auto w = app.desktop_build_worker;
        {
            std::thread prev;
            {
                std::lock_guard<std::mutex> lk(w->mtx);
                prev = std::move(w->worker);
            }
            if (prev.joinable()) prev.join();
        }

        std::vector<size_t> deferred_asm_indices;
        if (core::has_deferred_ez_assemblies(app.project_doc.path_utf8)) {
            for (size_t ai = 0; ai < app.project_doc.raw.program.assemblies.size(); ++ai) {
                const uint32_t asm_id = app.project_doc.raw.program.assemblies[ai].id;
                if (core::is_deferred_ez_assembly(app.project_doc.path_utf8, asm_id)) {
                    deferred_asm_indices.push_back(ai);
                }
            }
        }

        core::IdeProjectDoc doc_copy = app.project_doc;
        core::SdkMetadataIndex sdk_copy;
        if (!deferred_asm_indices.empty()) sdk_copy = app.sdk_meta;
        const auto project_guid = app.project_doc.raw.program.programGuid;
        const std::string project_path = app.project_doc.path_utf8;
        const std::string proj_name = app.project_doc.raw.userInfo.programName.empty()
            ? "当前工程" : app.project_doc.raw.userInfo.programName;
        const uint64_t gen = w->active_gen.fetch_add(1, std::memory_order_acq_rel) + 1;
        w->running.store(true, std::memory_order_release);

        std::weak_ptr<IdeApp::DesktopBuildWorker> weak_w = w;
        alg_engine engine = w->engine;
        {
            std::lock_guard<std::mutex> lk(w->mtx);
            w->worker = std::thread(
                [weak_w, engine, gen, doc_copy = std::move(doc_copy), sdk_copy = std::move(sdk_copy),
                 deferred_asm_indices = std::move(deferred_asm_indices),
                 req = std::move(req), project_guid, project_path, proj_name,
                 on_async_finished = std::move(on_async_finished)]() mutable {
                    auto* done = new DesktopBuildDonePayload();
                    done->worker = weak_w;
                    done->gen = gen;
                    done->project_guid = project_guid;
                    done->project_path = project_path;
                    done->on_async_finished = std::move(on_async_finished);

                    // 1. 后台实体化尚未展开的惰性 Easy 程序集，不阻塞 UI 线程。
                    for (size_t ai : deferred_asm_indices) {
                        auto locked = weak_w.lock();
                        if (!locked || !locked->alive.load(std::memory_order_acquire) ||
                            locked->active_gen.load(std::memory_order_acquire) != gen) {
                            delete done;
                            return;
                        }
                        if (ai >= doc_copy.raw.program.assemblies.size()) continue;
                        const uint32_t asm_id = doc_copy.raw.program.assemblies[ai].id;
                        const std::string asm_title = doc_copy.raw.program.assemblies[ai].name.empty()
                            ? ("程序集" + std::to_string(ai + 1))
                            : doc_copy.raw.program.assemblies[ai].name;
                        const std::string asm_src = ec::core::format_assembly_source(doc_copy.raw, ai, &sdk_copy);
                        core::CodeCommitResult cres;
                        const bool committed = core::commit_assembly_source(
                            doc_copy.raw, ai, asm_src, sdk_copy, cres,
                            core::StatementPolicy::RequireCompiled);
                        for (const auto& d : cres.diagnostics) {
                            core::BuildDiagnostic bd;
                            bd.kind = d.kind;
                            bd.code = d.code.empty() ? (d.kind == 1 ? "W2001" : "E2001") : d.code;
                            bd.message = d.sub_name.empty() ? d.message : ("[" + d.sub_name + "] " + d.message);
                            bd.project = proj_name;
                            bd.file = asm_title;
                            bd.line = d.line;
                            done->deferred_log_lines.push_back(
                                std::string(d.kind == 1 ? "[警告] 代码检查警告 (" : "[错误] 代码编译错误 (") +
                                asm_title + ":" + std::to_string(bd.line) + "): " + d.message);
                            done->deferred_diags.push_back(std::move(bd));
                        }
                        if (committed && cres.ok) {
                            DesktopBuildMaterializedAsm m;
                            m.asm_id = asm_id;
                            for (const auto& h : doc_copy.raw.program.handlers) {
                                if (h.assembly == asm_id) m.handlers.push_back(h);
                            }
                            done->materialized_asms.push_back(std::move(m));
                        } else {
                            done->deferred_ok = false;
                        }
                    }

                    // 2. 后台执行 easycl 编译并实时流式投递输出日志到 UI 线程。
                    if (done->deferred_ok) {
                        done->res = core::run_easycl_build(doc_copy, req,
                            [weak_w, engine, gen](const std::string& line) {
                                auto locked = weak_w.lock();
                                if (!locked || !locked->alive.load(std::memory_order_acquire) ||
                                    locked->active_gen.load(std::memory_order_acquire) != gen) {
                                    return;
                                }
                                auto* lp = new DesktopBuildLogPayload{weak_w, gen, line};
                                if (!alg_engine_post_ex(engine, &apply_desktop_build_log_on_ui, lp,
                                                        &release_desktop_build_log_payload)) {
                                    delete lp;
                                }
                            });
                    } else {
                        done->res.ok = false;
                        done->res.summary = "代码页编译检查失败，请查看错误列表";
                        done->res.diagnostics = done->deferred_diags;
                    }

                    auto locked = weak_w.lock();
                    if (!locked || !locked->alive.load(std::memory_order_acquire) ||
                        locked->active_gen.load(std::memory_order_acquire) != gen) {
                        delete done;
                        return;
                    }
                    if (!alg_engine_post_ex(engine, &apply_desktop_build_done_on_ui, done,
                                            &release_desktop_build_done_payload)) {
                        locked->running.store(false, std::memory_order_release);
                        delete done;
                    }
                });
        }

        core::BuildResult queued;
        queued.queued = true;
        queued.summary = "正在编译工程…";
        sync_status_and_title(app, queued.summary.c_str());
        sync_toolbar_state(app);
        return queued;
    }

    core::BuildResult res = core::run_easycl_build(app.project_doc, req,
        [&app](const std::string& line) { project_io_detail::log_build_line(app, line); });
    project_io_detail::finish_project_build(app, res);
    if (!app.project_doc.source_statement_issues.empty()) {
        if (!resume_after_repair) {
            resume_after_repair = [&app, mode, explicit_output, arch_override, android_device] {
                (void)build_current_project(app, mode, explicit_output, arch_override, {}, android_device);
            };
        }
        confirm_source_repair_for_build(app, std::move(resume_after_repair));
    }
    return res;
}

} // namespace easycore_ide
