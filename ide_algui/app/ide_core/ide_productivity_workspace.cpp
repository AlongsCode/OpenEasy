#include "ide_core/ide_productivity.hpp"
#include "ide_core/ide_productivity_internal.hpp"

#include "ide_core/ide_settings.hpp"
#include "ide_core/ide_project_store.hpp"

#include <yyjson.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace easycore_ide::core {

namespace fs = std::filesystem;
using namespace productivity_detail;

namespace {

std::string format_now_stamp_file(std::string& out_pretty) {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_val{};
#ifdef _WIN32
    localtime_s(&tm_val, &tt);
#else
    localtime_r(&tt, &tm_val);
#endif
    char fbuf[32]{};
    char pbuf[32]{};
    std::snprintf(fbuf, sizeof(fbuf), "%04d%02d%02d_%02d%02d%02d",
                  tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                  tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
    std::snprintf(pbuf, sizeof(pbuf), "%04d-%02d-%02d %02d:%02d:%02d",
                  tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                  tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
    out_pretty = pbuf;
    return fbuf;
}

std::string project_backup_stem(const std::string& project_path_utf8) {
    if (project_path_utf8.empty()) return "未命名工程";
    const fs::path p = utf8_to_fs_path(project_path_utf8);
    const std::string stem = fs_path_to_utf8(p.stem());
    return stem.empty() ? "工程" : stem;
}

} // namespace

//  4) 自动滚动历史备份

std::string resolve_project_backup_dir(const std::string& project_path_utf8,
                                       const std::string& settings_path_override_utf8) {
    if (!project_path_utf8.empty()) {
        const fs::path p = utf8_to_fs_path(project_path_utf8);
        if (p.has_parent_path()) {
            return fs_path_to_utf8(p.parent_path() / ".openeasy_backup");
        }
    }
    const std::string cfg = settings_path_override_utf8.empty()
                                ? resolve_ide_settings_path()
                                : settings_path_override_utf8;
    const fs::path cfg_dir = utf8_to_fs_path(cfg).parent_path();
    return fs_path_to_utf8(cfg_dir / "backups");
}

bool create_rolling_project_backup(const IdeProjectDoc& doc,
                                   int32_t keep_count,
                                   std::string_view reason_tag,
                                   std::string& out_backup_path_utf8,
                                   std::string* out_error,
                                   const std::string& settings_path_override_utf8) {
    out_backup_path_utf8.clear();
    if (out_error) out_error->clear();
    if (doc.raw.wasEncrypted && doc.source_password.empty()) {
        if (out_error) *out_error = "加密工程缺少密码，已跳过备份";
        return false;
    }
    const auto& project_path_utf8 = doc.path_utf8;
    const int32_t keep = std::clamp(keep_count, 1, 100);
    const std::string dir_u8 = resolve_project_backup_dir(project_path_utf8, settings_path_override_utf8);
    const fs::path dir = utf8_to_fs_path(dir_u8);
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
        if (out_error) *out_error = "无法创建历史备份目录：" + dir_u8;
        return false;
    }

    const std::string stem = project_backup_stem(project_path_utf8);
    std::string tag = reason_tag.empty() ? std::string("manual") : sanitize_resource_ident(reason_tag, {});
    std::string pretty_ts;
    const std::string stamp = format_now_stamp_file(pretty_ts);

    fs::path dst;
    for (int seq = 0; seq < 100; ++seq) {
        std::string fname = stem + "_" + stamp + "_" + tag;
        if (seq > 0) fname += "_" + std::to_string(seq);
        fname += ".e";
        dst = dir / utf8_to_fs_path(fname);
        if (!fs::exists(dst, ec)) break;
        dst.clear();
    }
    if (dst.empty() || ec) {
        if (out_error) *out_error = "无法分配历史备份文件名";
        return false;
    }
    // 在副本上复用正式保存的加密、回读校验和原子写入，保留编辑中的路径和脏标记。
    auto snapshot = doc;
    std::string error;
    SaveProjectOptions options;
    options.create_backup = false;
    if (!save_project_to_file(snapshot, fs_path_to_utf8(dst), error, options)) {
        if (out_error) *out_error = std::move(error);
        return false;
    }
    out_backup_path_utf8 = fs_path_to_utf8(dst);

    // 滚动裁剪同工程最旧快照
    auto all = list_project_backups(project_path_utf8, settings_path_override_utf8);
    int32_t remaining = keep - 1;
    for (const auto& item : all) {
        if (item.path_utf8 == out_backup_path_utf8) continue;
        if (remaining-- <= 0) fs::remove(utf8_to_fs_path(item.path_utf8), ec);
    }
    return true;
}

std::vector<BackupSnapshotInfo> list_project_backups(
    const std::string& project_path_utf8,
    const std::string& settings_path_override_utf8) {
    std::vector<BackupSnapshotInfo> out;
    const std::string dir_u8 = resolve_project_backup_dir(project_path_utf8, settings_path_override_utf8);
    const fs::path dir = utf8_to_fs_path(dir_u8);
    std::error_code ec;
    if (!fs::is_directory(dir, ec) || ec) return out;

    const std::string prefix = project_backup_stem(project_path_utf8) + "_";
    for (const auto& ent : fs::directory_iterator(dir, ec)) {
        if (!ent.is_regular_file(ec) || ec) continue;
        const std::string fname = fs_path_to_utf8(ent.path().filename());
        if (!fname.starts_with(prefix) || !to_lower_ascii(fname).ends_with(".e")) continue;

        BackupSnapshotInfo info;
        info.path_utf8 = fs_path_to_utf8(ent.path());
        info.file_name = fname;
        info.size_bytes = ent.file_size(ec);
        if (ec) info.size_bytes = 0;

        // 解析 <stem>_YYYYMMDD_HHMMSS_<reason>[_<seq>].e
        const std::string tail = fname.substr(prefix.size(), fname.size() - prefix.size() - 2);
        // 旧快照共享目录。必须完整匹配本工程的时间戳和来源，不能只按前缀裁剪。
        const auto digits = [](std::string_view s) {
            return !s.empty() && s.find_first_not_of("0123456789") == std::string_view::npos;
        };
        if (tail.size() <= 16 || tail[8] != '_' || tail[15] != '_' ||
            !digits(tail.substr(0, 8)) || !digits(tail.substr(9, 6))) continue;
        const std::string rest = tail.substr(16);
        const size_t us = rest.find('_');
        if (us != std::string::npos && !digits(rest.substr(us + 1))) continue;
        info.reason = rest.substr(0, us);
        if (info.reason != "manual" && info.reason != "prebuild" && info.reason != "autosave") continue;
        info.timestamp_label =
            tail.substr(0, 4) + "-" + tail.substr(4, 2) + "-" + tail.substr(6, 2) + " " +
            tail.substr(9, 2) + ":" + tail.substr(11, 2) + ":" + tail.substr(13, 2);
        out.push_back(std::move(info));
    }
    std::sort(out.begin(), out.end(), [](const BackupSnapshotInfo& a, const BackupSnapshotInfo& b) {
        return a.file_name > b.file_name; // 最新在前
    });
    return out;
}

//  5) 组件模板收藏箱

std::string resolve_widget_presets_path(const std::string& settings_path_override_utf8) {
    const std::string cfg = settings_path_override_utf8.empty()
                                ? resolve_ide_settings_path()
                                : settings_path_override_utf8;
    const fs::path p = utf8_to_fs_path(cfg);
    return fs_path_to_utf8(p.parent_path() / "widget_presets.json");
}

std::vector<WidgetPresetItem> default_widget_presets() {
    return {
        {
            "preset_primary_btn",
            "主题主按钮",
            "常用按钮",
            "button",
            128,
            38,
            R"json({"type":"button","text":"确认提交","class":"primary","rect":[24,24,128,38],"style":{"background-color":"#2563EB","color":"#FFFFFF","border-radius":8}})json",
            ""
        },
        {
            "preset_lunar_box",
            "农历日期选择框",
            "日期与农历",
            "lunar_date_box",
            280,
            34,
            R"json({"type":"lunar_date_box","date":"2026-12-15","rect":[24,24,280,34],"style":{"background-color":"#FFFFFF","border-color":"#CBD5E1","border-radius":6}})json",
            ""
        },
        {
            "preset_glass_card",
            "圆角信息卡片",
            "容器布局",
            "container",
            260,
            140,
            R"json({"type":"container","rect":[24,24,260,140],"style":{"background-color":"#FFFFFF","border-color":"#E2E8F0","border-width":1,"border-radius":12}})json",
            ""
        },
        {
            "preset_motion_canvas",
            "Skia 深色动效画布",
            "高级绘制",
            "paint_box",
            360,
            220,
            R"json({"type":"paint_box","text":"Skia 自绘画布","rect":[24,24,360,220],"style":{"background-color":"#0F172A","border-color":"#334155","border-width":1,"border-radius":14}})json",
            ""
        },
    };
}

std::vector<WidgetPresetItem> load_widget_presets(const std::string& path_override_utf8) {
    const std::string path_u8 = path_override_utf8.empty()
                                    ? resolve_widget_presets_path()
                                    : path_override_utf8;
    const fs::path target = utf8_to_fs_path(path_u8);
    std::error_code ec;
    if (!fs::is_regular_file(target, ec) || ec) {
        return default_widget_presets();
    }
    std::ifstream ifs(target, std::ios::binary);
    if (!ifs) return default_widget_presets();
    std::ostringstream ss;
    ss << ifs.rdbuf();
    const std::string text = ss.str();

    yyjson_doc* doc = yyjson_read(text.data(), text.size(), YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS);
    if (!doc) return default_widget_presets();
    std::vector<WidgetPresetItem> out;
    yyjson_val* root = yyjson_doc_get_root(doc);
    yyjson_val* arr = yyjson_is_arr(root) ? root : yyjson_obj_get(root, "presets");
    if (yyjson_is_arr(arr)) {
        size_t idx = 0, max_n = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(arr, idx, max_n, item) {
            if (!yyjson_is_obj(item)) continue;
            auto get_s = [&](const char* k) -> std::string {
                yyjson_val* v = yyjson_obj_get(item, k);
                return yyjson_is_str(v) ? std::string(yyjson_get_str(v), yyjson_get_len(v)) : std::string{};
            };
            WidgetPresetItem p;
            p.id = get_s("id");
            p.name = get_s("name");
            p.category = get_s("category");
            p.widget_type = get_s("widgetType");
            p.json_snippet = get_s("jsonSnippet");
            p.style_css = get_s("styleCss");
            if (yyjson_val* w = yyjson_obj_get(item, "width"); yyjson_is_int(w)) p.width = static_cast<int32_t>(yyjson_get_sint(w));
            if (yyjson_val* h = yyjson_obj_get(item, "height"); yyjson_is_int(h)) p.height = static_cast<int32_t>(yyjson_get_sint(h));
            if (p.category.empty()) p.category = "常用模板";
            if (p.width < 16) p.width = 120;
            if (p.height < 16) p.height = 36;
            if (!p.name.empty() && !p.json_snippet.empty()) {
                if (p.id.empty()) p.id = "preset_" + std::to_string(out.size() + 1);
                out.push_back(std::move(p));
            }
        }
    }
    yyjson_doc_free(doc);
    return out;
}

bool save_widget_presets(const std::vector<WidgetPresetItem>& items,
                         std::string* out_error,
                         const std::string& path_override_utf8) {
    const std::string path_u8 = path_override_utf8.empty()
                                    ? resolve_widget_presets_path()
                                    : path_override_utf8;
    const fs::path target = utf8_to_fs_path(path_u8);
    std::error_code ec;
    if (target.has_parent_path()) fs::create_directories(target.parent_path(), ec);

    yyjson_mut_doc* mdoc = yyjson_mut_doc_new(nullptr);
    if (!mdoc) {
        if (out_error) *out_error = "初始化模板 JSON 文档失败";
        return false;
    }
    yyjson_mut_val* root = yyjson_mut_obj(mdoc);
    yyjson_mut_doc_set_root(mdoc, root);
    yyjson_mut_obj_add_int(mdoc, root, "version", 1);
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc, root, "presets");
    for (const auto& p : items) {
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(mdoc, arr);
        yyjson_mut_obj_add_strncpy(mdoc, o, "id", p.id.data(), p.id.size());
        yyjson_mut_obj_add_strncpy(mdoc, o, "name", p.name.data(), p.name.size());
        yyjson_mut_obj_add_strncpy(mdoc, o, "category", p.category.data(), p.category.size());
        yyjson_mut_obj_add_strncpy(mdoc, o, "widgetType", p.widget_type.data(), p.widget_type.size());
        yyjson_mut_obj_add_int(mdoc, o, "width", p.width);
        yyjson_mut_obj_add_int(mdoc, o, "height", p.height);
        yyjson_mut_obj_add_strncpy(mdoc, o, "jsonSnippet", p.json_snippet.data(), p.json_snippet.size());
        yyjson_mut_obj_add_strncpy(mdoc, o, "styleCss", p.style_css.data(), p.style_css.size());
    }
    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc, YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
    yyjson_mut_doc_free(mdoc);
    if (!raw) {
        if (out_error) *out_error = "序列化 widget_presets.json 失败";
        return false;
    }
    std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
    const bool ok = ofs && ofs.write(raw, static_cast<std::streamsize>(len));
    std::free(raw);
    if (!ok && out_error) *out_error = "写入模板收藏文件失败：" + path_u8;
    return ok;
}

//  6) 常量多行 / JSON 增强格式化与校验

bool format_json_text(std::string_view input_utf8,
                      bool minify,
                      std::string& out_formatted_utf8,
                      std::string& out_error_utf8) {
    out_formatted_utf8.clear();
    out_error_utf8.clear();
    yyjson_read_err err{};
    yyjson_doc* doc = yyjson_read_opts(
        const_cast<char*>(input_utf8.data()), input_utf8.size(),
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS,
        nullptr, &err);
    if (!doc) {
        out_error_utf8 = std::string("JSON 语法错误（字节偏移 ") + std::to_string(err.pos) + "）：" +
                         (err.msg ? err.msg : "无法解析");
        return false;
    }
    const yyjson_write_flag flags = minify ? YYJSON_WRITE_NOFLAG : YYJSON_WRITE_PRETTY_TWO_SPACES;
    size_t len = 0;
    char* raw = yyjson_write_opts(doc, flags, nullptr, &len, nullptr);
    yyjson_doc_free(doc);
    if (!raw) {
        out_error_utf8 = "JSON 序列化失败";
        return false;
    }
    out_formatted_utf8.assign(raw, len);
    std::free(raw);
    return true;
}

//  7) 函数参数占位自动填充 & Tab 槽位跳转

std::string build_param_placeholder_suffix(const std::vector<std::string>& param_names,
                                           int32_t& out_first_sel_start,
                                           int32_t& out_first_sel_end) {
    out_first_sel_start = 0;
    out_first_sel_end = 0;
    if (param_names.empty()) {
        out_first_sel_start = 2;
        out_first_sel_end = 2;
        return " ()";
    }
    std::string out = " (";
    for (size_t i = 0; i < param_names.size(); ++i) {
        if (i > 0) out += ", ";
        const int32_t s = static_cast<int32_t>(out.size());
        const std::string label = param_names[i].empty() ? ("参数" + std::to_string(i + 1)) : param_names[i];
        out += label;
        const int32_t e = static_cast<int32_t>(out.size());
        if (i == 0) {
            out_first_sel_start = s;
            out_first_sel_end = e;
        }
    }
    out.push_back(')');
    return out;
}

bool find_next_param_slot(std::string_view line_utf8,
                          int32_t caret_byte,
                          bool backwards,
                          int32_t& out_sel_start,
                          int32_t& out_sel_end) {
    const int32_t n = static_cast<int32_t>(line_utf8.size());
    const int32_t caret = std::clamp(caret_byte, 0, n);

    // 扫描整行括号对，找出包含 caret 的最内层 (...) 或 （...）
    struct ParenPair {
        int32_t open_end = -1;
        int32_t close_start = -1;
    };
    std::vector<int32_t> stack;
    std::vector<ParenPair> pairs;
    bool in_ascii_q = false;
    int cn_q_depth = 0;
    for (int32_t i = 0; i < n; ) {
        if (!in_ascii_q && i + 2 < n &&
            static_cast<unsigned char>(line_utf8[i]) == 0xE2 &&
            static_cast<unsigned char>(line_utf8[i + 1]) == 0x80 &&
            static_cast<unsigned char>(line_utf8[i + 2]) == 0x9C) { // “
            ++cn_q_depth;
            i += 3;
            continue;
        }
        if (!in_ascii_q && cn_q_depth > 0 && i + 2 < n &&
            static_cast<unsigned char>(line_utf8[i]) == 0xE2 &&
            static_cast<unsigned char>(line_utf8[i + 1]) == 0x80 &&
            static_cast<unsigned char>(line_utf8[i + 2]) == 0x9D) { // ”
            --cn_q_depth;
            i += 3;
            continue;
        }
        if (cn_q_depth == 0 && line_utf8[i] == '"') {
            in_ascii_q = !in_ascii_q;
            ++i;
            continue;
        }
        if (in_ascii_q || cn_q_depth > 0) {
            ++i;
            continue;
        }
        if (line_utf8[i] == '(') {
            stack.push_back(i + 1);
            ++i;
        } else if (i + 2 < n &&
                   static_cast<unsigned char>(line_utf8[i]) == 0xEF &&
                   static_cast<unsigned char>(line_utf8[i + 1]) == 0xBC &&
                   static_cast<unsigned char>(line_utf8[i + 2]) == 0x88) { // （
            stack.push_back(i + 3);
            i += 3;
        } else if (line_utf8[i] == ')') {
            if (!stack.empty()) {
                pairs.push_back({stack.back(), i});
                stack.pop_back();
            }
            ++i;
        } else if (i + 2 < n &&
                   static_cast<unsigned char>(line_utf8[i]) == 0xEF &&
                   static_cast<unsigned char>(line_utf8[i + 1]) == 0xBC &&
                   static_cast<unsigned char>(line_utf8[i + 2]) == 0x89) { // ）
            if (!stack.empty()) {
                pairs.push_back({stack.back(), i});
                stack.pop_back();
            }
            i += 3;
        } else {
            ++i;
        }
    }

    int32_t best_open = -1;
    int32_t best_close = -1;
    int32_t best_span = n + 1;
    for (const auto& p : pairs) {
        if (caret >= p.open_end && caret <= p.close_start) {
            const int32_t span = p.close_start - p.open_end;
            if (span < best_span) {
                best_span = span;
                best_open = p.open_end;
                best_close = p.close_start;
            }
        }
    }
    if (best_open < 0 || best_close < best_open) return false;

    // 按顶层逗号拆分 [best_open, best_close) 内的各个参数槽位
    std::vector<std::pair<int32_t, int32_t>> raw_slots;
    int32_t slot_start = best_open;
    int depth = 0;
    in_ascii_q = false;
    cn_q_depth = 0;
    for (int32_t i = best_open; i < best_close; ) {
        if (!in_ascii_q && i + 2 < best_close &&
            static_cast<unsigned char>(line_utf8[i]) == 0xE2 &&
            static_cast<unsigned char>(line_utf8[i + 1]) == 0x80 &&
            static_cast<unsigned char>(line_utf8[i + 2]) == 0x9C) {
            ++cn_q_depth;
            i += 3;
            continue;
        }
        if (!in_ascii_q && cn_q_depth > 0 && i + 2 < best_close &&
            static_cast<unsigned char>(line_utf8[i]) == 0xE2 &&
            static_cast<unsigned char>(line_utf8[i + 1]) == 0x80 &&
            static_cast<unsigned char>(line_utf8[i + 2]) == 0x9D) {
            --cn_q_depth;
            i += 3;
            continue;
        }
        if (cn_q_depth == 0 && line_utf8[i] == '"') {
            in_ascii_q = !in_ascii_q;
            ++i;
            continue;
        }
        if (!in_ascii_q && cn_q_depth == 0) {
            if (line_utf8[i] == '(' || line_utf8[i] == '[') {
                ++depth;
                ++i;
                continue;
            }
            if (line_utf8[i] == ')' || line_utf8[i] == ']') {
                if (depth > 0) --depth;
                ++i;
                continue;
            }
            if (depth == 0 && line_utf8[i] == ',') {
                raw_slots.emplace_back(slot_start, i);
                slot_start = i + 1;
                ++i;
                continue;
            }
            if (depth == 0 && i + 2 < best_close &&
                static_cast<unsigned char>(line_utf8[i]) == 0xEF &&
                static_cast<unsigned char>(line_utf8[i + 1]) == 0xBC &&
                static_cast<unsigned char>(line_utf8[i + 2]) == 0x8C) { // ，
                raw_slots.emplace_back(slot_start, i);
                slot_start = i + 3;
                i += 3;
                continue;
            }
        }
        ++i;
    }
    raw_slots.emplace_back(slot_start, best_close);
    if (raw_slots.empty()) return false;

    // 去除每个槽位前后空格
    std::vector<std::pair<int32_t, int32_t>> slots;
    slots.reserve(raw_slots.size());
    for (auto [s, e] : raw_slots) {
        while (s < e && (line_utf8[s] == ' ' || line_utf8[s] == '\t')) ++s;
        while (e > s && (line_utf8[e - 1] == ' ' || line_utf8[e - 1] == '\t')) --e;
        slots.emplace_back(s, e);
    }

    int32_t cur_idx = -1;
    for (size_t i = 0; i < raw_slots.size(); ++i) {
        if (caret >= raw_slots[i].first && caret <= raw_slots[i].second) {
            cur_idx = static_cast<int32_t>(i);
            break;
        }
    }
    if (cur_idx < 0) return false;

    const int32_t next_idx = backwards ? (cur_idx - 1) : (cur_idx + 1);
    if (next_idx < 0) {
        out_sel_start = slots.back().first;
        out_sel_end = slots.back().second;
        return true;
    }
    if (next_idx >= static_cast<int32_t>(slots.size())) {
        // 最后一个参数按 Tab：跳出右括号后面继续输入
        int32_t after_close = best_close + 1;
        if (best_close + 2 < n && static_cast<unsigned char>(line_utf8[best_close]) == 0xEF) {
            after_close = best_close + 3;
        }
        out_sel_start = std::min(after_close, n);
        out_sel_end = out_sel_start;
        return true;
    }
    out_sel_start = slots[static_cast<size_t>(next_idx)].first;
    out_sel_end = slots[static_cast<size_t>(next_idx)].second;
    return true;
}

//  8) 鼠标手势识别器

void MouseGestureRecognizer::begin(float x, float y) noexcept {
    points_.clear();
    points_.emplace_back(x, y);
    last_seg_x_ = x;
    last_seg_y_ = y;
    total_dist_ = 0.0f;
    dirs_.clear();
}

void MouseGestureRecognizer::add_point(float x, float y) {
    if (points_.empty()) {
        begin(x, y);
        return;
    }
    const float prev_x = points_.back().first;
    const float prev_y = points_.back().second;
    const float step_dx = x - prev_x;
    const float step_dy = y - prev_y;
    const float step_len = std::hypot(step_dx, step_dy);
    if (step_len < 2.0f) return;
    total_dist_ += step_len;
    points_.emplace_back(x, y);

    const float seg_dx = x - last_seg_x_;
    const float seg_dy = y - last_seg_y_;
    const float seg_len = std::hypot(seg_dx, seg_dy);
    if (seg_len < 24.0f) return;

    char dir = 0;
    if (std::fabs(seg_dx) >= std::fabs(seg_dy)) {
        dir = (seg_dx < 0.0f) ? 'L' : 'R';
    } else {
        dir = (seg_dy < 0.0f) ? 'U' : 'D';
    }
    if (dirs_.empty() || dirs_.back() != dir) {
        if (dirs_.size() < 4u) dirs_.push_back(dir);
    }
    last_seg_x_ = x;
    last_seg_y_ = y;
}

MouseGestureResult MouseGestureRecognizer::evaluate() const {
    MouseGestureResult res{};
    if (!exceeded_threshold() || dirs_.empty()) return res;
    res.pattern = dirs_;
    if (dirs_ == "L") {
        res.action = MouseGestureAction::NavigateBack;
        res.display_name = "← 后退导航";
    } else if (dirs_ == "R") {
        res.action = MouseGestureAction::NavigateForward;
        res.display_name = "→ 前进导航";
    } else if (dirs_ == "U") {
        res.action = MouseGestureAction::ToggleDesignCode;
        res.display_name = "↑ 切换设计/代码页";
    } else if (dirs_ == "D") {
        res.action = MouseGestureAction::RunDebug;
        res.display_name = "↓ 调试运行 (F5)";
    } else if (dirs_ == "DR") {
        res.action = MouseGestureAction::CloseActiveTab;
        res.display_name = "↓→ 关闭当前标签页";
    } else if (dirs_ == "UL") {
        res.action = MouseGestureAction::PrevTab;
        res.display_name = "↑← 上一个标签页";
    } else if (dirs_ == "UR") {
        res.action = MouseGestureAction::NextTab;
        res.display_name = "↑→ 下一个标签页";
    }
    return res;
}

void MouseGestureRecognizer::reset() noexcept {
    points_.clear();
    last_seg_x_ = 0.0f;
    last_seg_y_ = 0.0f;
    total_dist_ = 0.0f;
    dirs_.clear();
}

} // namespace easycore_ide::core
