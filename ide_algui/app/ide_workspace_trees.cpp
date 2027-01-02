#include "ide_app.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <set>
#include <unordered_map>

namespace easycore_ide {

void show_ide_hint(IdeApp& app, const std::string& hint_utf8,
                   bool activate_tab, bool update_status) {
    if (hint_utf8.empty()) return;
    std::string normalized;
    if (hint_utf8.find('\r') != std::string::npos) {
        normalized.reserve(hint_utf8.size());
        for (size_t i = 0; i < hint_utf8.size(); ++i) {
            if (hint_utf8[i] == '\r') {
                if (i + 1 < hint_utf8.size() && hint_utf8[i + 1] == '\n') continue;
                normalized.push_back('\n');
            } else {
                normalized.push_back(hint_utf8[i]);
            }
        }
    }
    const std::string& clean_hint = normalized.empty() ? hint_utf8 : normalized;
    app.hint_raw_text = clean_hint;
    app.hint_doc = core::HintTableDoc{}; // 纯文本提示走默认解析回退；结构化文档由 show_ide_hint_doc 附带
    if (app.hint_memo) {
        alg_widget_set_text(app.hint_memo, clean_hint.c_str());
    }
    if (app.hint_table_view) hint_table_set_source(app, clean_hint);
    if (activate_tab && app.dock && app.slot_hint) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_hint, true).select(app.slot_hint);
    }
    if (!update_status) return;
    // 同步提取首行摘要至底部状态栏
    std::string first_line;
    for (const auto& line : core::split_lines_crlf(clean_hint, /*strip_bom=*/false)) {
        const std::string_view sv = core::trim_ascii_sv(line);
        if (!sv.empty()) {
            first_line = std::string(sv);
            break;
        }
    }
    if (!first_line.empty()) {
        sync_status_and_title(app, first_line.c_str());
    }
}

bool ide_hint_pane_active(const IdeApp& app) {
    if (!app.dock || !app.slot_hint) return false;
    return algui::DockPane(app.dock).selected(app.slot_hint) == app.slot_hint;
}


static std::string render_hint_doc_plain_text(const core::HintTableDoc& doc) {
    std::string out;
    for (size_t si = 0; si < doc.segs.size(); ++si) {
        if (si > 0 && !out.empty()) out += "\n";
        for (const auto& r : doc.segs[si].rows) {
            if (r.kind == 4) continue;
            std::string line;
            for (const auto& c : r.cells) {
                if (c.text.empty()) continue;
                if (!line.empty()) line += "  ";
                line += c.text;
            }
            if (!line.empty()) {
                if (!out.empty()) out += "\n";
                out += line;
            }
        }
    }
    return out;
}

void show_ide_hint_doc(IdeApp& app, const std::string& hint_utf8, core::HintTableDoc doc,
                       bool activate_tab, bool update_status) {
    std::string effective = hint_utf8;
    if (!doc.empty()) {
        const bool looks_bare =
            effective.find('\n') == std::string::npos &&
            effective.find("：") == std::string::npos &&
            effective.find(':') == std::string::npos &&
            effective.find('(') == std::string::npos;
        if (looks_bare) {
            std::string rendered = render_hint_doc_plain_text(doc);
            if (!rendered.empty()) effective = std::move(rendered);
        }
    }
    show_ide_hint(app, effective, activate_tab, update_status);
    if (!doc.empty()) {
        app.hint_doc = doc;
        hint_table_set_doc(app, effective, app.hint_doc);
    }
}


void show_unit_type_hint(IdeApp& app, uint32_t data_type, std::string_view fallback_name) {
    const core::SdkTypeMeta* tm = (data_type != 0u) ? app.sdk_meta.find_type_by_id(data_type) : nullptr;
    if (!tm && !fallback_name.empty()) {
        tm = app.sdk_meta.find_type_by_name(fallback_name);
    }
    if (tm) {
        show_ide_hint_doc(app, core::format_lib_datatype_hint(*tm, app.sdk_meta),
                          core::build_lib_datatype_table(*tm, app.sdk_meta),
                          /*activate_tab=*/false, /*update_status=*/false);
        return;
    }
    if (const auto* ui = app.fne_host.find_unit_type_info(data_type)) {
        std::string hint = "    数据类型名称：" + ui->name;
        if (!ui->english_name.empty()) hint += "    英文名称：" + ui->english_name;
        hint += "\n    ";
        if (ui->is_container) hint += "本数据类型为容器窗口组件型。\n";
        else if (ui->is_function_provider) hint += "本数据类型为功能窗口组件型（运行时无可视化界面）。\n";
        else hint += "本数据类型为窗口组件型。\n";
        if (!ui->explain.empty()) hint += "    " + ui->explain + "\n";
        show_ide_hint(app, hint, /*activate_tab=*/false, /*update_status=*/false);
    }
}


bool locate_data_type_in_lib_tree(IdeApp& app, uint32_t data_type, std::string_view fallback_name) {
    if (!app.lib_tree) return false;

    const core::SdkTypeMeta* tm = (data_type != 0u) ? app.sdk_meta.find_type_by_id(data_type) : nullptr;
    if (!tm && !fallback_name.empty()) {
        tm = app.sdk_meta.find_type_by_name(fallback_name);
    }
    const uint32_t resolved_dt = tm ? tm->type_id : data_type;
    const std::string resolved_name = tm ? tm->name : std::string(fallback_name);

    // 若支持库搜索框当前处于过滤状态，先清空筛选并恢复完整支持库树
    if (app.lib_search) {
        const char* cur_q = alg_widget_get_text(app.lib_search);
        if (cur_q && cur_q[0] != '\0') {
            alg_widget_set_text(app.lib_search, "");
            populate_library_tree(app);
        }
    }
    if (app.lib_model.nodes.empty()) {
        populate_library_tree(app);
    }

    int32_t matched = -1;
    // 1) 优先按支持库元数据精确 type_id 匹配（hint_kind == 4 为数据类型节点）
    if (resolved_dt != 0u) {
        for (size_t i = 0; i < app.lib_model.nodes.size(); ++i) {
            const auto& nd = app.lib_model.nodes[i];
            if (nd.hint_kind == 4 && nd.hint_id == resolved_dt) {
                matched = static_cast<int32_t>(i);
                break;
            }
        }
    }
    // 2) 回退按数据类型名称精确匹配
    if (matched < 0 && !resolved_name.empty()) {
        for (size_t i = 0; i < app.lib_model.nodes.size(); ++i) {
            const auto& nd = app.lib_model.nodes[i];
            if (nd.hint_kind == 4 && nd.label == resolved_name) {
                matched = static_cast<int32_t>(i);
                break;
            }
        }
    }

    // 同步刷新底部「提示」文档表格
    if (tm) {
        app.dock_status_visible = true;
        show_ide_hint_doc(app, core::format_lib_datatype_hint(*tm, app.sdk_meta),
                          core::build_lib_datatype_table(*tm, app.sdk_meta),
                          /*activate_tab=*/true, /*update_status=*/false);
    } else if (resolved_dt != 0u || !resolved_name.empty()) {
        show_unit_type_hint(app, resolved_dt, resolved_name);
    }

    if (matched < 0) {
        if (!resolved_name.empty()) {
            sync_status_and_title(app, ("未在当前已载入支持库树中找到数据类型: " + resolved_name).c_str());
        }
        return false;
    }

    // 切换并显示左侧「支持库」停靠页
    if (app.dock && app.slot_lib) {
        app.dock_work_visible = true;
        algui::DockPane(app.dock).set_pane_visible(app.slot_lib, true).select(app.slot_lib);
        sync_view_menu_checks(app);
    }

    // 自顶向下展开全部祖先节点（支持库根 -> 数据类型），并展开该数据类型节点自身以便直接浏览方法/属性/事件
    std::vector<int32_t> ancestors;
    for (int32_t p = app.lib_model.nodes[static_cast<size_t>(matched)].parent;
         p >= 0 && static_cast<size_t>(p) < app.lib_model.nodes.size();
         p = app.lib_model.nodes[static_cast<size_t>(p)].parent) {
        ancestors.push_back(p);
    }
    algui_tree_begin_update(app.lib_tree);
    for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it) {
        algui_tree_expand(app.lib_tree, *it, 1);
    }
    algui_tree_expand(app.lib_tree, matched, 1);
    algui_tree_end_update(app.lib_tree);

    algui_tree_set_selected(app.lib_tree, matched);
    algui_tree_ensure_visible(app.lib_tree, matched);
    // 将定位到的数据类型节点尽量置顶显示，便于直接查看下属方法与属性列表
    alg_rect node_rc{};
    if (algui_tree_node_rect(app.lib_tree, matched, &node_rc) != 0) {
        const alg_rect tree_b = alg_widget_get_bounds(app.lib_tree);
        const float delta = node_rc.y - (tree_b.y + 4.0f);
        if (delta > 4.0f) {
            algui_tree_set_scroll(app.lib_tree, std::max(0.0f, algui_tree_scroll(app.lib_tree) + delta));
        }
    }
    alg_widget_set_focus(app.lib_tree);
    sync_status_and_title(app, ("已在支持库树定位数据类型: " + app.lib_model.nodes[static_cast<size_t>(matched)].label).c_str());
    return true;
}


std::string format_lib_cmd_tree_detail(const core::SdkCommandMeta& cmd,
                                       const core::SdkMetadataIndex& sdk,
                                       const std::string& lib_disp,
                                       const std::string& cat_disp) {
    const std::string clean_cat = core::strip_lib_category_prefix(cat_disp);
    std::string out = "[" + lib_disp;
    if (!clean_cat.empty()) out += " -> " + clean_cat;
    out += "] " + cmd.name;
    if (!cmd.english.empty()) out += " (" + cmd.english + ")";
    out += " (";
    for (size_t i = 0; i < cmd.args.size(); ++i) {
        if (i > 0) out += ", ";
        const auto& a = cmd.args[i];
        const bool opt = edk::abi::HasFlag(a.state, edk::abi::ArgState::DefaultValueEmpty) ||
                         edk::abi::HasFlag(a.state, edk::abi::ArgState::HasDefaultValue);
        if (opt) out.push_back('[');
        out += !a.name.empty() ? a.name : ("参数" + std::to_string(i + 1));
        const std::string tn = sdk.resolve_type_name(a.type);
        if (!tn.empty()) out += ": " + tn;
        if (opt) out.push_back(']');
    }
    if (edk::abi::HasFlag(cmd.state, edk::abi::CommandState::AllowAppendNewArg)) {
        if (!cmd.args.empty()) out += ", ";
        out += "...";
    }
    out += ")";
    const std::string ret = sdk.resolve_type_name(cmd.return_type);
    if (!ret.empty()) out += " -> " + ret;
    if (!cmd.explain.empty()) out += "  |  " + cmd.explain;
    return out;
}


void populate_library_tree(IdeApp& app) {
    app.lib_model.nodes.clear();
    const std::string raw_q = app.lib_search ? alg_widget_get_text(app.lib_search) : "";
    const std::string q_const = (!raw_q.empty() && raw_q.front() == '#') ? raw_q.substr(1) : raw_q;
    std::vector<int32_t> expand_roots;

    auto contains_icase_sv = [](std::string_view hay, std::string_view needle) -> bool {
        if (needle.empty()) return true;
        if (hay.size() < needle.size()) return false;
        auto low = [](unsigned char c) -> unsigned char {
            return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c - 'A' + 'a') : c;
        };
        const size_t limit = hay.size() - needle.size();
        const unsigned char first = low(static_cast<unsigned char>(needle[0]));
        for (size_t i = 0; i <= limit; ++i) {
            if (low(static_cast<unsigned char>(hay[i])) != first) continue;
            bool ok = true;
            for (size_t j = 1; j < needle.size(); ++j) {
                if (low(static_cast<unsigned char>(hay[i + j])) !=
                    low(static_cast<unsigned char>(needle[j]))) {
                    ok = false;
                    break;
                }
            }
            if (ok) return true;
        }
        return false;
    };

    auto match_entry = [&](const std::string& q, std::string_view name,
                           std::string_view eng, std::string_view exp) -> bool {
        if (q.empty()) return true;
        if (contains_icase_sv(name, q) ||
            contains_icase_sv(eng, q) ||
            contains_icase_sv(exp, q)) {
            return true;
        }
        return static_cast<bool>(core::match_symbol_utf8(name, eng, q));
    };

    const auto active_libs = app.fne_host.active_libraries();
    std::set<std::string> active_stems;
    std::unordered_map<uint16_t, std::string> active_paths;
    std::vector<uint16_t> slots;
    if (!active_libs.empty()) {
        slots.reserve(active_libs.size());
        for (const auto& [slot, summary] : active_libs) {
            slots.push_back(slot);
            active_stems.insert(lib_stem_lower(summary.file_name));
            if (!summary.path_utf8.empty()) active_paths[slot] = summary.path_utf8;
        }
    } else {
        // 未加载核心库时不构造支持库树
        std::string tip =
            "    当前环境未加载 ERT 运行时。\n"
            "    支持库面板严格按真实加载的支持库内容展示，绝不伪造离线类型与命令。\n";
        if (!app.fne_init_error.empty()) {
            tip += "    原因：" + app.fne_init_error + "\n";
        }
        tip += "    请在「工具 → 支持库配置」中指定支持库目录，或将核心支持库放入运行目录 lib/ 下后重启。";
        app.lib_model.add(-1, "未加载核心支持库（请配置支持库目录）", CompIcon::Folder,
                          -1, "", -1, tip.c_str());
    }

    // 预按支持库槽位分组一次（O(C+T+K) 替代 O(L*(C+T+K))）
    std::unordered_map<uint16_t, std::vector<const core::SdkCommandMeta*>> cmds_by_slot;
    std::unordered_map<uint16_t, std::vector<const core::SdkTypeMeta*>> types_by_slot;
    std::unordered_map<uint16_t, std::vector<const core::SdkConstMeta*>> consts_by_slot;
    if (!slots.empty()) {
        for (const auto& cmd : app.sdk_meta.commands()) {
            cmds_by_slot[cmd.library_slot].push_back(&cmd);
        }
        for (const auto& t : app.sdk_meta.types()) {
            types_by_slot[t.library_slot].push_back(&t);
        }
        for (const auto& c : app.sdk_meta.constants()) {
            consts_by_slot[c.library_slot].push_back(&c);
        }
        if (raw_q.empty()) {
            app.lib_model.nodes.reserve(
                app.sdk_meta.commands().size() +
                app.sdk_meta.types().size() * 4u +
                app.sdk_meta.constants().size() + 64u);
        }
    }
    static const std::unordered_map<std::string_view, CompIcon> kCompIconByName = [] {
        std::unordered_map<std::string_view, CompIcon> m;
        m.reserve(std::size(kComponents) * 2u);
        for (const auto& c : kComponents) {
            if (c.name && *c.name) m.emplace(c.name, c.icon);
        }
        return m;
    }();

    const edk::abi::OsFlag target_os = active_project_target_os(app);

    for (uint16_t slot : slots) {
        const core::SdkLibraryInfo* li_ptr = app.sdk_meta.find_library_info(slot);
        core::SdkLibraryInfo fallback_li;
        if (!li_ptr) {
            fallback_li.slot = slot;
            fallback_li.name = (slot == 0u) ? "系统核心支持库" : ("支持库槽" + std::to_string(slot));
            li_ptr = &fallback_li;
        }
        const auto& li = *li_ptr;
        const bool available = li_ptr == &fallback_li || core::library_supports_os(li, edk::platform::from_legacy_os(target_os));
        auto add = [&](int32_t parent, const char* label, CompIcon icon,
                       const std::string& detail, const char* insert = "", bool usable = true) {
            const bool dim = !usable || (parent >= 0 && app.lib_model.nodes[parent].dim);
            const auto id = app.lib_model.add(parent, label, icon, -1, "", -1, detail.c_str(), insert);
            auto& node = app.lib_model.nodes[id];
            node.dim = dim;
            if (dim) {
                node.detail_text = std::string("当前目标不可用（") + core::target_os_display_name(target_os) +
                                   "）\n" + node.detail_text;
            }
            return id;
        };
        const bool is_ert_core = (slot == 0u &&
            (li.name.empty() || li.name == "Easy Runtime" || core::is_core_lib_guid(li.guid)));
        const std::string lib_disp = is_ert_core ? std::string("系统核心支持库")
                                                 : (li.name.empty() ? li.file_stem : li.name);
        const bool legacy_sys = (li.req_sys_major < 3 || (li.req_sys_major == 3 && li.req_sys_minor < 6));

        // 1) 全局命令按类别分组（与原版 e.exe / MFC 一致：仅 category 1..N 归入分类，-1 对象成员归入对应数据类型）
        std::vector<std::vector<const core::SdkCommandMeta*>> by_cat(li.categories.size());
        int32_t total_cmds = 0;
        size_t matched_cmds = 0;
        if (auto it = cmds_by_slot.find(slot); it != cmds_by_slot.end()) {
            for (const auto* cmd_p : it->second) {
                const auto& cmd = *cmd_p;
                ++total_cmds;
                if (cmd.hidden || cmd.category <= 0 || static_cast<size_t>(cmd.category) > li.categories.size()) {
                    continue;
                }
                if (!match_entry(raw_q, cmd.name, cmd.english, cmd.explain)) continue;
                by_cat[static_cast<size_t>(cmd.category - 1)].push_back(&cmd);
                ++matched_cmds;
            }
        }

        // 2) 数据类型（排除 Hidden/Error，并按原版顺序装配子节点：方法 -> 属性 -> 成员/枚举值 -> 事件）
        struct TypeBranch {
            const core::SdkTypeMeta*                type = nullptr;
            std::vector<const core::SdkCommandMeta*> methods;
            std::vector<const core::SdkPropertyMeta*> props;
            std::vector<const core::SdkPropertyMeta*> elements;
            std::vector<const core::SdkEventMeta*>   events;
        };
        std::vector<TypeBranch> matched_types;
        int32_t total_types = 0;
        if (auto it = types_by_slot.find(slot); it != types_by_slot.end()) {
            matched_types.reserve(it->second.size());
            for (const auto* t_p : it->second) {
                const auto& t = *t_p;
                ++total_types;
                if (t.hidden || t.name.empty()) continue;

                const bool type_self_match = match_entry(raw_q, t.name, t.english, t.explain);
                TypeBranch tb;
                tb.type = &t;

                // (a) 成员命令（对象方法）
                for (uint32_t mid : t.method_cmd_ids) {
                    const auto* mc = app.sdk_meta.find_command_by_id(slot, mid);
                    if (!mc || mc->name.empty()) continue;
                    const auto st = static_cast<edk::abi::CommandState>(mc->state);
                    if (edk::abi::HasFlag(st, edk::abi::CommandState::Hidden | edk::abi::CommandState::Error)) {
                        continue;
                    }
                    if (type_self_match || match_entry(raw_q, mc->name, mc->english, mc->explain)) {
                        tb.methods.push_back(mc);
                    }
                }
                // (b) 成员属性（窗口组件跳过前 8 个固定通用属性 左边..鼠标指针，与原版 PopulateWorkTree:1540 一致）
                for (const auto& p : t.properties) {
                    if (p.is_element || p.name.empty()) continue;
                    if (t.is_window_unit && p.member_id <= 8u) continue;
                    if (type_self_match || match_entry(raw_q, p.name, p.english, p.explain)) {
                        tb.props.push_back(&p);
                    }
                }
                // (c) 子数据成员 / 枚举常量值
                for (const auto& el : t.properties) {
                    if (!el.is_element || el.name.empty()) continue;
                    if (type_self_match || match_entry(raw_q, el.name, el.english, el.explain)) {
                        tb.elements.push_back(&el);
                    }
                }
                // (d) 组件事件
                for (const auto& ev : t.events) {
                    if (ev.name.empty()) continue;
                    if (type_self_match || match_entry(raw_q, ev.name, "", ev.explain)) {
                        tb.events.push_back(&ev);
                    }
                }

                if (type_self_match || !tb.methods.empty() || !tb.props.empty() ||
                    !tb.elements.empty() || !tb.events.empty()) {
                    matched_types.push_back(std::move(tb));
                }
            }
        }

        // 3) 库常量
        std::vector<const core::SdkConstMeta*> matched_consts;
        int32_t total_consts = 0;
        if (auto it = consts_by_slot.find(slot); it != consts_by_slot.end()) {
            matched_consts.reserve(it->second.size());
            for (const auto* c_p : it->second) {
                const auto& c = *c_p;
                ++total_consts;
                if (c.name.empty()) continue;
                if (!match_entry(q_const, c.name, c.english, c.explain)) continue;
                matched_consts.push_back(&c);
            }
        }

        if (!raw_q.empty() && matched_cmds == 0 && matched_types.empty() && matched_consts.empty() &&
            !match_entry(raw_q, lib_disp, li.file_stem, li.explain)) {
            continue;
        }

        const std::string root_hint = core::format_lib_root_hint(li, total_types, total_cmds, total_consts);
        const int32_t l_root = add(-1, lib_disp.c_str(), CompIcon::LibRoot,
            root_hint, lib_disp.c_str(), available);
        {
            auto& nd = app.lib_model.nodes[static_cast<size_t>(l_root)];
            nd.hint_kind = 1;
            nd.hint_slot = static_cast<int32_t>(slot);
        }
        if (auto pit = active_paths.find(slot); pit != active_paths.end()) {
            app.lib_model.nodes[static_cast<size_t>(l_root)].lib_path = pit->second;
        }
        expand_roots.push_back(l_root);

        auto pick_cat_icon = [](const std::string& cat_lbl) -> CompIcon {
            auto has = [&](const char* k) { return cat_lbl.find(k) != std::string::npos; };
            if (has("流程") || has("线程"))                                    return CompIcon::LibCatFlow;
            if (has("算术") || has("数学") || has("运算") && !has("位运算"))    return CompIcon::LibCmdCat;
            if (has("逻辑") || has("比较") || has("测试"))                     return CompIcon::LibCatLogic;
            if (has("位运算"))                                                 return CompIcon::LibCatBit;
            if (has("变量"))                                                   return CompIcon::LibCatVar;
            if (has("数组"))                                                   return CompIcon::LibCatArray;
            if (has("环境") || has("配置") || has("设置"))                     return CompIcon::LibCatEnv;
            if (has("拼音") || has("文字"))                                    return CompIcon::LibCatPinyin;
            if (has("文本") || has("编码") || has("内码") || has("通配") || has("文档")) return CompIcon::LibCatText;
            if (has("字节集") || has("加密") || has("校验") || has("压缩") || has("缓存")) return CompIcon::LibCatBytes;
            if (has("转换") || has("坐标"))                                    return CompIcon::LibCatConvert;
            if (has("时间") || has("日期") || has("农历"))                     return CompIcon::LibCatTime;
            if (has("磁盘") || has("驱动"))                                    return CompIcon::LibCatDisk;
            if (has("文件") || has("快捷方式"))                                return CompIcon::LibCatFile;
            if (has("系统") || has("设备") || has("热键") || has("拖放"))      return CompIcon::LibCatSystem;
            if (has("媒体") || has("音频") || has("视频") || has("图像") || has("图片") || has("纹理")) return CompIcon::LibCatMedia;
            if (has("调试") || has("出错"))                                    return CompIcon::LibCatDebug;
            if (has("数据库") || has("MySql") || has("SQL"))                   return CompIcon::LibDbCat;
            if (has("网络") || has("HTTP") || has("FTP") || has("邮件") || has("拨号") || has("远程") || has("管道")) return CompIcon::LibCatNet;
            if (has("窗口") || has("界面") || has("显示") || has("图表"))      return CompIcon::ProgForm;
            return CompIcon::LibCatOther;
        };
        for (size_t ci = 0; ci < by_cat.size(); ++ci) {
            if (by_cat[ci].empty()) continue;
            const std::string cat_name = core::strip_lib_category_prefix(li.categories[ci]);
            const std::string cat_lbl = cat_name.empty() ? "全局命令" : cat_name;
            const CompIcon cat_ico = pick_cat_icon(cat_lbl);
            const int32_t n_cat = add(l_root, cat_lbl.c_str(), cat_ico,
                core::kLibCategoryGroupHint);
            for (const auto* cmd : by_cat[ci]) {
                const std::string hint = core::format_lib_command_hint(*cmd, app.sdk_meta);
                const std::string ins = cmd->name + " ()";
                const int32_t n_cmd = add(n_cat, cmd->name.c_str(), CompIcon::LibCmd,
                    hint, ins.c_str(), app.sdk_meta.command_available(*cmd, target_os));
                auto& nd = app.lib_model.nodes[static_cast<size_t>(n_cmd)];
                nd.hint_kind = 2;
                nd.hint_slot = static_cast<int32_t>(cmd->library_slot);
                nd.hint_id = cmd->command_id;
            }
        }

        if (!matched_types.empty()) {
            const int32_t n_types = add(l_root, "数据类型", CompIcon::LibTypeGroup,
                core::kLibDataTypeGroupHint);
            for (const auto& tb : matched_types) {
                const auto& tm = *tb.type;
                const std::string thint = core::format_lib_datatype_hint(tm, app.sdk_meta);
                CompIcon ticon = CompIcon::LibTypeItem;
                if (tm.is_window_unit) {
                    if (tm.name == "窗口" || tm.name == "页面") {
                        ticon = CompIcon::ProgForm;
                    } else if (auto it = kCompIconByName.find(tm.name); it != kCompIconByName.end()) {
                        ticon = it->second;
                    } else {
                        ticon = guess_extra_unit_icon(tm.name);
                    }
                } else if (tm.is_enum) {
                    ticon = CompIcon::LibConstGroup;
                }
                const int32_t n_type = add(n_types, tm.name.c_str(), ticon,
                    thint, tm.name.c_str(), app.sdk_meta.type_available(tm, target_os));
                {
                    auto& nd = app.lib_model.nodes[static_cast<size_t>(n_type)];
                    nd.hint_kind = 4;
                    nd.hint_slot = static_cast<int32_t>(tm.library_slot);
                    nd.hint_id = tm.type_id;
                }
                // 原版顺序：1. 方法 -> 2. 属性 -> 3. 成员/枚举常量值 -> 4. 事件
                for (const auto* mc : tb.methods) {
                    const std::string mhint = core::format_lib_command_hint(*mc, app.sdk_meta, tm.name);
                    const std::string ins = mc->name + " ()";
                    const int32_t n_m = add(n_type, mc->name.c_str(), CompIcon::LibMethod,
                        mhint, ins.c_str(), app.sdk_meta.command_available(*mc, target_os));
                    auto& nd = app.lib_model.nodes[static_cast<size_t>(n_m)];
                    nd.hint_kind = 3;
                    nd.hint_slot = static_cast<int32_t>(mc->library_slot);
                    nd.hint_id = mc->command_id;
                    nd.hint_owner = tm.name;
                }
                for (const auto* p : tb.props) {
                    const std::string phint = core::format_lib_property_hint(tm, *p, app.sdk_meta);
                    const int32_t n_p = add(n_type, p->name.c_str(), CompIcon::LibProp,
                        phint, p->name.c_str(), core::is_property_supported_on_os(*p, target_os, legacy_sys));
                    auto& nd = app.lib_model.nodes[static_cast<size_t>(n_p)];
                    nd.hint_kind = 5;
                    nd.hint_slot = static_cast<int32_t>(tm.library_slot);
                    nd.hint_id = tm.type_id;
                    nd.hint_name = p->name;
                }
                for (const auto* el : tb.elements) {
                    const std::string ehint = core::format_lib_property_hint(tm, *el, app.sdk_meta);
                    const int32_t n_e = add(n_type, el->name.c_str(), CompIcon::LibField,
                        ehint, el->name.c_str());
                    auto& nd = app.lib_model.nodes[static_cast<size_t>(n_e)];
                    nd.hint_kind = 6;
                    nd.hint_slot = static_cast<int32_t>(tm.library_slot);
                    nd.hint_id = tm.type_id;
                    nd.hint_name = el->name;
                }
                for (const auto* ev : tb.events) {
                    const std::string evhint = core::format_lib_event_hint(tm, *ev, app.sdk_meta);
                    const int32_t n_ev = add(n_type, ev->name.c_str(), CompIcon::LibEvent,
                        evhint, ev->name.c_str(), core::is_event_supported_on_os(*ev, target_os, legacy_sys));
                    auto& nd = app.lib_model.nodes[static_cast<size_t>(n_ev)];
                    nd.hint_kind = 7;
                    nd.hint_slot = static_cast<int32_t>(tm.library_slot);
                    nd.hint_id = tm.type_id;
                    nd.hint_name = ev->name;
                }
            }
        }

        if (!matched_consts.empty()) {
            const int32_t n_consts = add(l_root, "常量", CompIcon::LibConstGroup,
                core::kLibConstantGroupHint);
            for (const auto* lc : matched_consts) {
                const std::string lbl = "#" + lc->name;
                const std::string chint = core::format_lib_constant_hint(*lc);
                const int32_t n_c = add(n_consts, lbl.c_str(), CompIcon::LibConstItem,
                    chint, lbl.c_str());
                auto& nd = app.lib_model.nodes[static_cast<size_t>(n_c)];
                nd.hint_kind = 8;
                nd.hint_slot = static_cast<int32_t>(lc->library_slot);
                nd.hint_name = lc->name;
            }
        }
    }

    // 若当前打开的 .e 工程引用了尚未载入或未信任的第三方支持库，末尾给出明确提醒节点
    if (raw_q.empty() && app.has_loaded_project && app.project_doc.raw.program.libraries.size() > 1) {
        int32_t r_unloaded = -1;
        for (size_t i = 1; i < app.project_doc.raw.program.libraries.size(); ++i) {
            const auto& lib = app.project_doc.raw.program.libraries[i];
            const std::string stem = lib_stem_lower(lib.file);
            if (target_os != edk::abi::OsFlag::Windows &&
                edk::runtime::same_id(lib.guid, edk::abi::kWin32LibraryGuid)) continue;
            if (active_stems.count(stem) > 0) continue;
            if (r_unloaded < 0) {
                r_unloaded = app.lib_model.add(
                    -1, "工程引用（未载入/安全禁用）", CompIcon::Folder, -1, "", -1,
                    "    以下支持库被当前工程引用，但因处于安全只读模式、未信任或本机缺失而未载入。\n"
                    "    可在「工具 → 支持库配置」中勾选启用，或信任工程后重新打开。");
            }
            const std::string nm = (lib.name.empty() ? lib.file : lib.name) + " (" +
                                   std::to_string(lib.major) + "." + std::to_string(lib.minor) + ")";
            const std::string hint = "    工程引用支持库：" + nm + "\n    文件标识：" + lib.file +
                                     (lib.guid.empty() ? "" : ("\n    GUID：" + lib.guid)) +
                                     "\n    状态：尚未在 32 位沙盒载入（请在「工具 → 支持库配置」中勾选启用）。";
            const int32_t ul_id = app.lib_model.add(r_unloaded, nm.c_str(), CompIcon::LibRoot, -1, "", -1, hint.c_str());
            const size_t sidx = app.fne_host.find_scanned_index(lib.file, lib.guid);
            const auto& scanned = app.fne_host.scanned_libraries_mut();
            if (sidx < scanned.size() && !scanned[sidx].path_utf8.empty()) {
                app.lib_model.nodes[static_cast<size_t>(ul_id)].lib_path = scanned[sidx].path_utf8;
            }
        }
    }

    if (app.lib_tree) {
        const bool expand_all = !raw_q.empty();
        algui_tree_begin_update(app.lib_tree);
        bind_tree_model(app.lib_tree, app.lib_model, app, expand_all);
        if (!expand_all) {
            const size_t max_auto_expand = (expand_roots.size() <= 3u) ? expand_roots.size() : 1u;
            for (size_t i = 0; i < max_auto_expand; ++i) {
                algui_tree_expand(app.lib_tree, expand_roots[i], 1);
            }
        }
        algui_tree_end_update(app.lib_tree);
    }
}

} // namespace easycore_ide
