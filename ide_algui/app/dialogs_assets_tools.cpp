#include "dialogs_assets_internal.hpp"
#include "dialogs_ide.h"
#include "platform/ec_platform_cpp.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace easycore_ide {

// 支持库安装、加载等待提示、打印状态/进度/预览及对话框索引画廊（DLG 546 / 146 / 543 / 30722 / 30771 / 30723）

std::string format_install_fs_error_utf8(const std::error_code& ec);
void clear_file_readonly_if_needed(const std::filesystem::path& path);
std::filesystem::path resolve_install_lib_target_path(
    const std::filesystem::path& lib_dir,
    const std::filesystem::path& src_p,
    std::string_view ext_lower,
    bool& out_is_package_layout);
std::filesystem::path find_stale_flat_lib_file(
    const std::filesystem::path& lib_dir,
    std::string_view file_name_utf8);
bool prepare_library_for_install_overwrite(
    IdeApp& app,
    const std::string& target_path_utf8,
    std::string_view file_or_stem,
    bool wait_for_probes,
    uint16_t& out_unloaded_slot,
    std::string& out_error);
bool reload_library_slot_after_install(
    IdeApp& app,
    std::string_view file_or_stem,
    uint16_t slot,
    std::string& out_error);

/// DLG 546：正在安装支持库（真实校验/复制 .fne/.fnr 到 lib 目录 + 32位独立沙盒探测 + 刷新回调）
std::unique_ptr<DialogSession> open_install_lib_dialog(
    IdeApp& app, bool show, bool* out_zero_diag,
    alg_window custom_owner, std::function<void()> on_installed) {
    struct State {
        IdeApp*               app = nullptr;
        std::function<void()> on_installed;
    };
    auto* st = new State{&app, std::move(on_installed)};
    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "install_lib", "安装支持库", 560, 404, true,
        [st](DialogSession& sess) {
            if (auto logw = sess.find("il_log")) {
                const std::string dir = st->app ? st->app->fne_host.lib_dir_utf8() : "";
                std::string intro =
                    "当前支持库目录：" + (dir.empty() ? std::string("（未检测到，请先在「支持库配置」中指定目录）") : dir) +
                    "\n请选择要安装的支持库文件（*.fne / *.fnr / *.npk / *.opk），点击「开始安装(&I)」执行校验、复制与 32 位独立沙盒探测。";
                alg_widget_set_text(logw, intro.c_str());
                alg_widget_invalidate(logw);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "browse_fne") == 0) {
                alg_widget ed = sess.find("il_path");
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "选择易语言支持库文件",
                    "易语言支持库 (*.fne;*.fnr;*.npk;*.opk)|*.fne;*.fnr;*.npk;*.opk|所有文件|*.*",
                    [ed](const std::string& p) {
                        if (ed) {
                            alg_widget_set_text(ed, p.c_str());
                            alg_widget_invalidate(ed);
                        }
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "install") == 0 && st->app) {
                alg_widget bar  = sess.find("il_prog");
                alg_widget logw = sess.find("il_log");
                const std::string src_utf8 = sess.find("il_path") ? alg_widget_get_text(sess.find("il_path")) : "";
                auto emit = [&](float prog, const std::string& msg) {
                    if (bar) {
                        algui_progress_bar_set_progress(bar, prog);
                        alg_widget_invalidate(bar);
                    }
                    if (logw) {
                        alg_widget_set_text(logw, msg.c_str());
                        alg_widget_invalidate(logw);
                    }
                };
                if (src_utf8.empty()) {
                    emit(0.0f, "[错误] 请先选择待安装的 .fne / .fnr / .npk / .opk 支持库文件。");
                    return;
                }
                std::error_code ec;
                const std::filesystem::path src_p = core::utf8_to_fs_path(src_utf8);
                if (!std::filesystem::is_regular_file(src_p, ec) || ec) {
                    emit(0.0f, "[错误] 目标文件不存在或无法读取：\n  " + src_utf8);
                    return;
                }
                std::string ext = core::fs_path_to_utf8(src_p.extension());
                for (char& ch : ext) {
                    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
                }
                if (ext != ".fne" && ext != ".fnr" && ext != ".npk" && ext != ".opk") {
                    emit(0.0f, "[错误] 不支持的文件扩展名（仅支持 .fne / .fnr / .npk / .opk）：\n  " + src_utf8);
                    return;
                }
#ifdef _WIN32
                if ((ext == ".fne" || ext == ".fnr") && !EdkFneHost::is_win32_fne(src_utf8)) {
                    emit(0.0f, "[错误] Windows IDE 的元数据目录需要 x86 支持库。请安装该库的 Win32 版本。");
                    return;
                }
#endif
                const std::string lib_dir_utf8 = st->app->fne_host.lib_dir_utf8();
                if (lib_dir_utf8.empty()) {
                    emit(0.0f, "[错误] 当前未配置本地支持库目录，请先在「支持库配置」中点击「浏览...」指定 lib 目录。");
                    return;
                }
                const std::filesystem::path dst_dir = core::utf8_to_fs_path(lib_dir_utf8);
                if (!std::filesystem::is_directory(dst_dir, ec) || ec) {
                    emit(0.0f, "[错误] 支持库目标目录不可用：\n  " + lib_dir_utf8);
                    return;
                }

                std::string log_buf;
                log_buf += "源文件：" + src_utf8 + "\n";
                const std::string sha = ec::platform::sha256_file_hex(src_utf8);
                if (!sha.empty()) log_buf += "SHA-256：" + sha + "\n";
                emit(0.25f, log_buf + "正在复制到支持库目录...");

                bool is_pkg_layout = false;
                const std::filesystem::path dst_p = resolve_install_lib_target_path(dst_dir, src_p, ext, is_pkg_layout);
                const std::string dst_utf8 = core::fs_path_to_utf8(dst_p);
                const std::string fname_utf8 = core::fs_path_to_utf8(dst_p.filename());

                std::error_code eq_ec;
                const bool dst_exists = std::filesystem::exists(dst_p, eq_ec) && !eq_ec;
                eq_ec.clear();
                const bool same_file = dst_exists && std::filesystem::equivalent(src_p, dst_p, eq_ec) && !eq_ec;
                const bool same_sha = !same_file && dst_exists && !sha.empty() &&
                                      ec::platform::sha256_file_hex(dst_utf8) == sha;

                uint16_t unloaded_slot = 0xFFFFu;
                auto restore_if_unloaded = [&]() {
                    if (unloaded_slot != 0xFFFFu) {
                        rescan_support_library_directory(*st->app, lib_dir_utf8);
                        std::string rec_err;
                        (void)reload_library_slot_after_install(*st->app, fname_utf8, unloaded_slot, rec_err);
                        populate_library_tree(*st->app);
                        unloaded_slot = 0xFFFFu;
                    }
                };

                if (same_file) {
                    log_buf += "[OK] 文件已位于当前支持库目录中，跳过重复复制。\n";
                } else if (same_sha) {
                    log_buf += "[OK] 目标目录中已存在相同版本的支持库文件（SHA-256 一致），跳过重复复制。\n";
                } else {
                    uint16_t slot = 0xFFFFu;
                    std::string prep_err;
                    if (!prepare_library_for_install_overwrite(
                            *st->app, dst_utf8, fname_utf8, /*wait_for_probes=*/dst_exists, slot, prep_err)) {
                        emit(0.0f, log_buf + "[错误] " + prep_err);
                        log_out(*st->app, ALG_CONSOLE_ERROR, "支持库安装失败 (" + fname_utf8 + "): " + prep_err);
                        return;
                    }
                    if (slot != 0xFFFFu) {
                        unloaded_slot = slot;
                        log_buf += "[信息] 已临时卸载正在使用的支持库槽位 " + std::to_string(slot) + "，准备更新文件...\n";
                    }
                    if (dst_p.has_parent_path()) {
                        ec.clear();
                        std::filesystem::create_directories(dst_p.parent_path(), ec);
                        if (ec) {
                            const std::string err_u8 = format_install_fs_error_utf8(ec);
                            restore_if_unloaded();
                            emit(0.0f, log_buf + "[错误] 创建目标目录失败：" + err_u8);
                            log_out(*st->app, ALG_CONSOLE_ERROR, "支持库安装失败（创建目录）: " + err_u8);
                            return;
                        }
                    }
                    if (dst_exists) clear_file_readonly_if_needed(dst_p);
                    ec.clear();
                    std::filesystem::copy_file(src_p, dst_p, std::filesystem::copy_options::overwrite_existing, ec);
                    if (ec) {
                        const std::string err_u8 = format_install_fs_error_utf8(ec);
                        restore_if_unloaded();
                        emit(0.0f, log_buf + "[错误] 复制失败：" + err_u8);
                        log_out(*st->app, ALG_CONSOLE_ERROR, "支持库复制失败 (" + fname_utf8 + "): " + err_u8);
                        return;
                    }
                    log_buf += "[OK] 已复制到：" + dst_utf8 + "\n";
                }

                // 若采用标准包目录布局，清理根目录下会遮蔽规范路径的旧版扁平重复文件
                if (is_pkg_layout) {
                    const std::filesystem::path flat_dup = find_stale_flat_lib_file(dst_dir, fname_utf8);
                    if (!flat_dup.empty()) {
                        std::error_code dup_ec;
                        const bool dup_is_dst = std::filesystem::equivalent(flat_dup, dst_p, dup_ec) && !dup_ec;
                        if (!dup_is_dst) {
                            dup_ec.clear();
                            const bool dup_is_src = std::filesystem::equivalent(flat_dup, src_p, dup_ec) && !dup_ec;
                            const std::string flat_utf8 = core::fs_path_to_utf8(flat_dup);
                            uint16_t dup_slot = 0xFFFFu;
                            std::string dup_prep_err;
                            if (prepare_library_for_install_overwrite(
                                    *st->app, flat_utf8, fname_utf8, /*wait_for_probes=*/true, dup_slot, dup_prep_err)) {
                                if (unloaded_slot == 0xFFFFu && dup_slot != 0xFFFFu) unloaded_slot = dup_slot;
                                clear_file_readonly_if_needed(flat_dup);
                                dup_ec.clear();
                                if (std::filesystem::remove(flat_dup, dup_ec) && !dup_ec) {
                                    log_buf += "[OK] 已清理旧版扁平重复文件：" + flat_utf8 + "\n";
                                    if (dup_is_src) {
                                        if (alg_widget ed = sess.find("il_path")) {
                                            alg_widget_set_text(ed, dst_utf8.c_str());
                                            alg_widget_invalidate(ed);
                                        }
                                    }
                                } else if (dup_ec) {
                                    log_buf += "[警告] 未能清理旧版扁平重复文件（" + flat_utf8 + "）：" +
                                               format_install_fs_error_utf8(dup_ec) + "\n";
                                }
                            }
                        }
                    }
                }

                // 若安装 .fne 且同目录存在配套 .fnr 运行版，自动一并复制到同目标目录
                if (ext == ".fne") {
                    std::filesystem::path src_fnr = src_p;
                    src_fnr.replace_extension(".fnr");
                    std::error_code fec;
                    if (std::filesystem::is_regular_file(src_fnr, fec) && !fec
#ifdef _WIN32
                        && EdkFneHost::is_win32_fne(core::fs_path_to_utf8(src_fnr))
#endif
                    ) {
                        const std::filesystem::path dst_fnr = dst_p.parent_path() / src_fnr.filename();
                        const std::string src_fnr_utf8 = core::fs_path_to_utf8(src_fnr);
                        const std::string dst_fnr_utf8 = core::fs_path_to_utf8(dst_fnr);
                        const bool dst_fnr_exists = std::filesystem::exists(dst_fnr, fec) && !fec;
                        fec.clear();
                        const bool same_fnr = dst_fnr_exists &&
                                              std::filesystem::equivalent(src_fnr, dst_fnr, fec) && !fec;
                        bool same_fnr_sha = false;
                        if (!same_fnr && dst_fnr_exists) {
                            const std::string s_sha = ec::platform::sha256_file_hex(src_fnr_utf8);
                            same_fnr_sha = !s_sha.empty() && ec::platform::sha256_file_hex(dst_fnr_utf8) == s_sha;
                        }
                        if (!same_fnr && !same_fnr_sha) {
                            if (dst_fnr_exists) clear_file_readonly_if_needed(dst_fnr);
                            fec.clear();
                            std::filesystem::copy_file(src_fnr, dst_fnr,
                                                       std::filesystem::copy_options::overwrite_existing, fec);
                            if (!fec) {
                                log_buf += "[OK] 已同步复制配套运行库：" + dst_fnr_utf8 + "\n";
                            } else {
                                log_buf += "[警告] 配套运行库复制失败：" + format_install_fs_error_utf8(fec) + "\n";
                            }
                        }
                        if (is_pkg_layout) {
                            const std::filesystem::path flat_fnr =
                                find_stale_flat_lib_file(dst_dir, core::fs_path_to_utf8(src_fnr.filename()));
                            if (!flat_fnr.empty()) {
                                std::error_code rem_ec;
                                const bool eq_dst = std::filesystem::equivalent(flat_fnr, dst_fnr, rem_ec) && !rem_ec;
                                rem_ec.clear();
                                const bool eq_src = std::filesystem::equivalent(flat_fnr, src_fnr, rem_ec) && !rem_ec;
                                if (!eq_dst && !eq_src) {
                                    clear_file_readonly_if_needed(flat_fnr);
                                    rem_ec.clear();
                                    (void)std::filesystem::remove(flat_fnr, rem_ec);
                                }
                            }
                        }
                    }
                }
                emit(0.60f, log_buf + "正在刷新目录并在 32 位独立沙盒探测支持库元数据...");

                rescan_support_library_directory(*st->app, lib_dir_utf8);

                if (ext == ".fne" || ext == ".fnl") {
                    const std::string installed_sha = ec::platform::sha256_file_hex(dst_utf8);
                    if (!installed_sha.empty()) {
                        const auto pre_trust = core::evaluate_library_trust(
                            fname_utf8, installed_sha, st->app->official_lib_manifest, st->app->lib_meta_cache);
                        if (pre_trust == core::LibTrustStatus::UntrustedModified) {
                            log_buf += "[提示] 该文件哈希与官方发行清单不一致，已按本地显式安装写入用户信任清单。\n";
                        }
                        if (core::grant_library_sha256_trust(st->app->lib_meta_cache, installed_sha, fname_utf8)) {
                            (void)core::save_ide_lib_meta_cache(st->app->lib_meta_cache);
                        }
                    }
                    const size_t sidx = st->app->fne_host.find_scanned_index(fname_utf8);
                    if (sidx != static_cast<size_t>(-1)) {
                        std::string perr;
                        if (probe_scanned_library_and_cache(*st->app, sidx, perr, /*persist_cache=*/true)) {
                            const auto& s = st->app->fne_host.scanned_libraries()[sidx];
                            const int32_t uc = std::max<int32_t>(s.win_unit_count, static_cast<int32_t>(s.win_units.size()));
                            log_buf += "[OK] 沙盒探测成功：" + (s.name.empty() ? s.file_name : s.name) +
                                       " v" + std::to_string(s.major_ver) + "." + std::to_string(s.minor_ver) + "\n";
                            if (!s.guid.empty()) log_buf += "     数字签名 (GUID)：" + s.guid + "\n";
                            log_buf += "     提供：" + std::to_string(s.cmd_count) + " 条命令 · " +
                                       std::to_string(s.type_count) + " 种数据类型 · " +
                                       std::to_string(s.const_count) + " 个常量 · " +
                                       std::to_string(uc) + " 个窗口组件\n";
                        } else {
                            log_buf += "[警告] 已复制文件，但 32 位沙盒探测未通过：" + perr + "\n";
                        }
                    }
                } else if (ext == ".npk" || ext == ".opk") {
                    log_buf += "[OK] 已登记 COM 包装支持库（以 ★ 标记显示于支持库配置列表）。\n";
                } else {
                    log_buf += "[OK] 已安装运行版支持库文件（独立编译/运行时自动携带）。\n";
                }

                bool hot_reloaded = false;
                if (unloaded_slot != 0xFFFFu) {
                    std::string reload_err;
                    if (reload_library_slot_after_install(*st->app, fname_utf8, unloaded_slot, reload_err)) {
                        hot_reloaded = true;
                        log_buf += "[OK] 已热重载支持库到槽位 " + std::to_string(unloaded_slot) + "。\n";
                    } else {
                        log_buf += "[警告] 支持库已安装，但热重载槽位 " + std::to_string(unloaded_slot) +
                                   " 失败：" + reload_err + "\n";
                    }
                }

                populate_library_tree(*st->app);
                if (st->on_installed) st->on_installed();
                log_buf += hot_reloaded
                    ? "\n安装完成！支持库已更新并热重载生效。"
                    : "\n安装完成！请在「工具 → 支持库配置」中勾选启用。";
                emit(1.0f, log_buf);
                log_out(*st->app, ALG_CONSOLE_INFO, "支持库安装完成: " + fname_utf8);
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 146 / 543：正在安装帮助/加载等待提示（环形进度指示）
std::unique_ptr<DialogSession> open_loading_tip_dialog(IdeApp& app, bool show,
                                                              bool* out_zero_diag) {
    return open_json_dialog(
        app.engine, app.window, "loading_tip", "请稍候", 424, 152, false,
        [](DialogSession& sess) {
            if (auto ring = sess.find("lt_ring")) {
                algui_circle_progress_set_range(ring, 100.0f);
                algui_circle_progress_set(ring, 68.0f);
            }
        },
        [](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) sess.request_close();
        },
        show, out_zero_diag);
}

/// DLG 30722：打印状态
std::unique_ptr<DialogSession> open_print_status_dialog(IdeApp& app, bool show,
                                                               bool* out_zero_diag) {
    return open_json_dialog(
        app.engine, app.window, "print_status", "打印状态", 384, 174, false,
        [](DialogSession& sess) {
            if (auto ring = sess.find("ps_ring")) {
                algui_circle_progress_set_range(ring, 100.0f);
                algui_circle_progress_set(ring, 40.0f);
            }
        },
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                log_out(app, ALG_CONSOLE_INFO, "已取消当前打印作业");
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 30771：正在进行打印（线性进度条 + 中止打印）
std::unique_ptr<DialogSession> open_print_progress_dialog(IdeApp& app, bool show,
                                                                 bool* out_zero_diag,
                                                                 alg_window custom_owner) {
    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "print_progress", "正在进行打印，请稍候",
        436, 172, false, nullptr,
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                log_out(app, ALG_CONSOLE_INFO, "已中止源码打印任务");
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 30723：打印预览（翻页 + 缩放 + 纸张排版预览 + 嵌套打印进度）
std::unique_ptr<DialogSession> open_print_preview_bar_dialog(IdeApp& app, bool show,
                                                                    bool* out_zero_diag) {
    static constexpr const char* kPages[3] = {
        ".版本 2\n.支持库 algui\n\n"
        ".程序集 窗口程序集_启动窗口\n\n"
        ".子程序 __启动窗口_创建完毕\n"
        "    .局部变量 标题文本, 文本型\n"
        "    标题文本 ＝ “易镜”\n"
        "    信息框 (标题文本, 0, , )\n",
        ".子程序 _按钮_构建_被单击\n"
        "    .局部变量 耗时毫秒, 整数型\n"
        "    耗时毫秒 ＝ 取启动时间 ()\n"
        "    调试输出 (“开始静态编译 Release 目标...”)\n"
        "    状态条1.置文本 (0, “构建完成：0 错误 0 警告”)\n",
        ".子程序 刷新主题令牌, 逻辑型, 公开\n"
        "    .参数 主题名, 文本型\n"
        "    .如果真 (主题名 ＝ “VS2026_Dark”)\n"
        "        返回 (真)\n"
        "    .如果真结束\n"
        "    返回 (假)\n",
    };
    struct State {
        IdeApp* app = nullptr;
        int32_t page = 0;
        int32_t zoom = 100;
        alg_widget meta =  0;
        alg_widget hdr =  0;
        alg_widget sheet =  0;
    };
    auto* st = new State{&app};
    auto refresh = [](State* s) {
        if (!s) return;
        if (s->meta) {
            const std::string m = "第 " + std::to_string(s->page + 1) + "/3 页 · " + std::to_string(s->zoom) + "%";
            alg_widget_set_text(s->meta, m.c_str());
        }
        if (s->hdr) {
            const std::string h = "易镜 源码打印预览  —  _启动窗口.e  (第 " +
                                  std::to_string(s->page + 1) + " 页 / 共 3 页)";
            alg_widget_set_text(s->hdr, h.c_str());
        }
        if (s->sheet) {
            alg_widget_set_text(s->sheet, kPages[s->page]);
            const float pt = std::clamp(12.0f * static_cast<float>(s->zoom) / 100.0f, 9.0f, 20.0f);
            alg_widget_set_font_size(s->sheet, pt);
            alg_widget_invalidate(s->sheet);
        }
    };
    return open_json_dialog(
        app.engine, app.window, "print_preview_bar", "打印预览", 724, 480, true,
        [st, refresh](DialogSession& sess) {
            st->meta = sess.find("pp_meta");
            st->hdr = sess.find("pp_header");
            st->sheet = sess.find("pp_sheet");
            refresh(st);
            sess.cleanup = [st] { delete st; };
        },
        [st, refresh](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "prev_page") == 0) {
                st->page = std::max(0, st->page - 1);
                refresh(st);
            } else if (std::strcmp(cmd, "next_page") == 0) {
                st->page = std::min(2, st->page + 1);
                refresh(st);
            } else if (std::strcmp(cmd, "zoom_in") == 0) {
                st->zoom = std::min(160, st->zoom + 15);
                refresh(st);
            } else if (std::strcmp(cmd, "zoom_out") == 0) {
                st->zoom = std::max(75, st->zoom - 15);
                refresh(st);
            } else if (std::strcmp(cmd, "print_now") == 0) {
                open_print_progress_dialog(*st->app, true, nullptr, sess.win);
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// 全部对话框索引（一键筛选与启动全部 46 个 e.exe 对话框）
std::unique_ptr<DialogSession> open_dialog_gallery_dialog(IdeApp& app, bool show,
                                                                 bool* out_zero_diag) {
    struct Entry {
        const char* key;
        const char* dlg_id;
        const char* cat;
        const char* title;
        const char* impl;
    };
    static constexpr Entry kCatalog[] = {
        {"file_open",          "标准",  "标准对话框", "打开易语言程序",        "AlGUI FileDialog"},
        {"file_save",          "标准",  "标准对话框", "另存为",                "AlGUI FileDialog"},
        {"find",               "284",   "标准对话框", "寻找",                  "AlGUI FindReplace"},
        {"find_replace",       "578",   "标准对话框", "寻找替换",              "AlGUI FindReplace"},
        {"font",               "标准",  "标准对话框", "字体选择",              "AlGUI FontDialog"},
        {"about",              "标准",  "标准对话框", "关于 易镜",    "AlGUI MessageDialog"},
        {"deps_ask",           "615",   "标准对话框", "写出依赖文件询问",      "AlGUI MessageDialog"},
        {"menu_editor",        "272",   "工程与配置", "菜单编辑器",            "JSON + CSS"},
        {"sys_config",         "282",   "工程与配置", "系统配置（7 页签）",    "JSON + CSS"},
        {"program_config",     "281",   "工程与配置", "程序配置（3 页签）",    "JSON + CSS"},
        {"compile_cond",       "635",   "工程与配置", "编译条件设置",          "JSON + CSS"},
        {"phrase_editor",      "286",   "工程与配置", "名称词组编辑",          "JSON + CSS"},
        {"lib_config",         "321",   "工程与配置", "支持库配置",            "JSON + CSS"},
        {"global_search",      "30773", "搜索与导航", "整体搜寻",              "JSON + CSS"},
        {"bookmark_jump",      "607",   "搜索与导航", "书签跳转",              "JSON + CSS"},
        {"lib_module_search",  "633",   "搜索与导航", "模块与支持库内容查找",  "JSON + CSS"},
        {"missing_var",        "242",   "调试与编译", "编译错误：找不到变量",  "JSON + CSS"},
        {"new_variable",       "242*",  "调试与编译", "新建变量（智能推导）",  "JSON + CSS"},
        {"missing_const",      "30774", "调试与编译", "编译错误：找不到常量",  "JSON + CSS"},
        {"eval_expr",          "584",   "调试与编译", "查看表达式/变量",       "JSON + CSS"},
        {"cond_breakpoint",    "588",   "调试与编译", "条件断点设置",          "JSON + CSS"},
        {"runtime_error_loc",  "627",   "调试与编译", "跳到运行时错误位置",    "JSON + CSS"},
        {"standalone_deps",    "301",   "打包与签名", "独立编译依赖文件选择",  "JSON + CSS"},
        {"batch_compile",      "621",   "打包与签名", "批量编译",              "JSON + CSS"},
        {"code_sign",          "628",   "打包与签名", "数字签名与验证",        "JSON + CSS"},
        {"module_manager",     "294",   "易模块",     "易模块管理",            "JSON + CSS"},
        {"module_info",        "602",   "易模块",     "易模块详细信息",        "JSON + CSS"},
        {"module_tree_info",   "603",   "易模块",     "模块公开符号树",        "JSON + CSS"},
        {"missing_module",     "604",   "易模块",     "缺失模块重定位",        "JSON + CSS"},
        {"image_res_prop",     "253",   "资源管理",   "图片或图片组资源属性",  "JSON + CSS"},
        {"sound_res_prop",     "254",   "资源管理",   "声音资源属性",          "JSON + CSS"},
        {"image_group",        "322",   "资源管理",   "图片组设置",            "JSON + CSS"},
        {"image_slice",        "561",   "资源管理",   "图片切片参数",          "JSON + CSS"},
        {"image_browser",      "598",   "资源管理",   "图片浏览选择",          "JSON + CSS"},
        {"image_prop",         "605",   "资源管理",   "图片属性",              "JSON + CSS"},
        {"new_folder",         "624",   "组织与输入", "新建文件夹",            "JSON + CSS"},
        {"folder_organize",    "625",   "组织与输入", "文件夹整理",            "JSON + CSS"},
        {"long_text",          "592",   "组织与输入", "长文本输入",            "JSON + CSS"},
        {"password_input",     "600",   "组织与输入", "密码输入",              "JSON + CSS"},
        {"list_select",        "248",   "组织与输入", "通用列表选择",          "JSON + CSS"},
        {"install_lib",        "546",   "安装与打印", "安装支持库",            "JSON + CSS"},
        {"loading_tip",        "146/543","安装与打印","帮助安装与等待提示",    "JSON + CSS"},
        {"print_status",       "30722", "安装与打印", "打印状态",              "JSON + CSS"},
        {"print_preview_bar",  "30723", "安装与打印", "打印预览",              "JSON + CSS"},
        {"print_progress",     "30771", "安装与打印", "正在进行打印",          "JSON + CSS"},
    };
    struct State {
        IdeApp* app = nullptr;
        std::vector<int32_t> visible;
        alg_widget filter =  0;
        alg_widget list =  0;
        alg_widget count =  0;
    };
    auto* st = new State{&app};
    auto rebuild = [](State* s) {
        if (!s || !s->list) return;
        const std::string q = s->filter ? alg_widget_get_text(s->filter) : "";
        s->visible.clear();
        algui::ListView lv(s->list);
        lv.clear_rows();
        for (int32_t i = 0; i < static_cast<int32_t>(std::size(kCatalog)); ++i) {
            const auto& e = kCatalog[i];
            if (!q.empty()) {
                const bool m = (std::strstr(e.title, q.c_str()) != nullptr ||
                                std::strstr(e.cat, q.c_str()) != nullptr ||
                                std::strstr(e.dlg_id, q.c_str()) != nullptr ||
                                std::strstr(e.key, q.c_str()) != nullptr);
                if (!m) continue;
            }
            s->visible.push_back(i);
            const char* c[4] = {e.dlg_id, e.cat, e.title, e.impl};
            lv.add_row(c, 4);
        }
        if (!s->visible.empty()) algui_list_view_set_selected(s->list, 0);
        if (s->count) {
            const std::string cnt = "共 " + std::to_string(s->visible.size()) + " 项";
            alg_widget_set_text(s->count, cnt.c_str());
        }
    };
    return open_json_dialog(
        app.engine, app.window, "dialog_gallery", "全部 IDE 对话框索引（共 47 个）", 688, 486, true,
        [st, rebuild](DialogSession& sess) {
            st->filter = sess.find("dg_filter");
            st->list = sess.find("dg_list");
            st->count = sess.find("dg_count");
            if (st->list) {
                alg_list_column cols[4]{
                    {"DLG ID", 72.0f, 58.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"分类", 104.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"对话框名称", 232.0f, 140.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"驱动方式", 0.0f, 110.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 4);
                rebuild(st);
            }
            if (st->filter) {
                algui_edit_box_on_change(
                    st->filter,
                    [](alg_widget, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || !s->list) return;
                        const std::string q = s->filter ? alg_widget_get_text(s->filter) : "";
                        s->visible.clear();
                        algui::ListView lv(s->list);
                        lv.clear_rows();
                        for (int32_t i = 0; i < static_cast<int32_t>(std::size(kCatalog)); ++i) {
                            const auto& e = kCatalog[i];
                            if (!q.empty() &&
                                !std::strstr(e.title, q.c_str()) &&
                                !std::strstr(e.cat, q.c_str()) &&
                                !std::strstr(e.dlg_id, q.c_str()) &&
                                !std::strstr(e.key, q.c_str())) continue;
                            s->visible.push_back(i);
                            const char* c[4] = {e.dlg_id, e.cat, e.title, e.impl};
                            lv.add_row(c, 4);
                        }
                        if (!s->visible.empty()) algui_list_view_set_selected(s->list, 0);
                        if (s->count) {
                            const std::string cnt = "共 " + std::to_string(s->visible.size()) + " 项";
                            alg_widget_set_text(s->count, cnt.c_str());
                        }
                    },
                    st);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "open_sel") == 0 || std::strcmp(cmd, "ok") == 0) {
                const int32_t r = st->list ? algui_list_view_selected(st->list) : -1;
                if (r >= 0 && r < static_cast<int32_t>(st->visible.size())) {
                    const char* key = kCatalog[st->visible[static_cast<size_t>(r)]].key;
                    IdeApp* a = st->app;
                    sess.request_close();
                    open_dialog_by_name(*a, key, true, nullptr);
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
