#include "ide_app.hpp"
#include <eobjparse/universal_controls.hpp>
#include "ide_core/ide_ez_project_io.hpp"
#include "ide_core/ide_lib_discovery.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_user_hint_table.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <set>
#include <unordered_set>

namespace easycore_ide {

void show_ide_hint(IdeApp& app, const std::string& hint_utf8,
                   bool activate_tab, bool update_status) {
    if (hint_utf8.empty()) return;
    app.hint_raw_text = hint_utf8;
    app.hint_doc = core::HintTableDoc{}; // 纯文本提示走解析兜底；结构化文档由 show_ide_hint_doc 附带
    if (app.hint_memo) {
        alg_widget_set_text(app.hint_memo, hint_utf8.c_str());
    }
    if (app.hint_table_view) hint_table_set_source(app, hint_utf8);
    if (activate_tab && app.dock && app.slot_hint) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_hint, true).select(app.slot_hint);
    }
    if (!update_status) return;
    // 同步提取首行摘要至底部状态栏
    std::string first_line;
    for (const auto& line : core::split_lines_crlf(hint_utf8, /*strip_bom=*/false)) {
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
    // 将定位到的数据类型节点尽量置顶显示，使其下属方法/属性列表一目了然（对齐原版易语言）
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

        // 1) 全局命令按类别分组（严格对齐原版 e.exe / MFC：仅 category 1..N 上分类，-1 对象成员归入对应数据类型）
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
                // (b) 成员属性（窗口组件跳过前 8 个固定通用属性 左边..鼠标指针，对齐原版 PopulateWorkTree:1540）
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


// The project records contain module names and paths, not merged handler IDs.
// Reuse the read-only module inspector off the UI thread, never on a keystroke.
static void refresh_module_symbols(IdeApp& app) {
    const auto& doc = app.project_doc;
    const auto& refs = doc.raw.moduleRecords.modules;
    if (app.safe_view_only || !app.has_loaded_project || refs.empty()) {
        app.sdk_meta.set_module_index({}, {});
        return;
    }
    struct Input { std::string name, path, password; };
    std::vector<Input> inputs;
    std::string key = doc.path_utf8;
    for (const auto& ref : refs) {
        if (ref.path.empty()) continue;
        const std::string resolved = core::resolve_module_reference_path_cached(
            ref.path, doc.path_utf8, app.general_settings.module_dirs);
        if (resolved.empty()) continue;
        const auto password = core::lookup_module_password(doc, ref.path, ref.name);
        inputs.push_back({ref.name, resolved, password});
        key += "\n" + ref.name + "\n" + ref.path + "\n" + resolved + "\n"
             + std::to_string(ref.lastWriteTimeHigh)
             + ":" + std::to_string(ref.lastWriteTimeLow) + ":" + std::to_string(ref.fileSizeLow)
             + (password.empty() ? "-" : "+");
    }
    if (app.sdk_meta.has_module_index(key)) return;
    if (inputs.empty()) {
        app.sdk_meta.set_module_index(std::move(key), {});
        return;
    }
    app.sdk_meta.set_module_index(std::move(key), std::async(std::launch::async, [inputs = std::move(inputs)] {
        core::SdkMetadataIndex::ModuleIndex commands;
        for (const auto& input : inputs) {
            core::EcModuleSummary summary;
            std::string error;
            if (!core::inspect_ec_module_file(input.path, input.password, summary, error)) continue;
            const auto& owner = input.name.empty() ? summary.name : input.name;
            for (auto& sub : summary.public_subs)
                commands.push_back({owner, std::move(sub.name), std::move(sub.signature), std::move(sub.remark)});
            for (auto& dll : summary.public_dlls)
                commands.push_back({owner, std::move(dll.name), std::move(dll.signature), std::move(dll.remark)});
        }
        return commands;
    }).share());
}

IdeApp::EcStatusCacheEntry probe_ec_module_status_cached(IdeApp& app,
                                                         const std::string& resolved_path,
                                                         const std::string& password) {
    IdeApp::EcStatusCacheEntry entry{};
    if (resolved_path.empty()) return entry;
    std::error_code ec;
    const auto fp = core::utf8_to_fs_path(resolved_path);
    const uint64_t fsz = std::filesystem::file_size(fp, ec);
    if (ec) return entry;
    const auto ftime = std::filesystem::last_write_time(fp, ec);
    const int64_t mtime_ns = ec ? 0 : static_cast<int64_t>(ftime.time_since_epoch().count());
    const bool has_pw = !password.empty();
    if (auto it = app.ec_status_cache.find(resolved_path); it != app.ec_status_cache.end()) {
        if (it->second.file_size == fsz && it->second.mtime_ns == mtime_ns &&
            it->second.has_password == has_pw) {
            return it->second;
        }
    }
    core::EcModuleSummary sum;
    std::string err;
    (void)core::inspect_ec_module_file(resolved_path, password, sum, err);
    entry.file_size = fsz;
    entry.mtime_ns = mtime_ns;
    entry.has_password = has_pw;
    entry.loaded = sum.loaded;
    entry.was_encrypted = sum.was_encrypted;
    entry.needs_password = sum.needs_password;
    entry.wrong_password = sum.wrong_password;
    entry.protected_module = sum.protected_module;
    entry.has_pending_statements = sum.has_pending_statements;
    entry.runtime_kind = sum.runtime_kind;
    app.ec_status_cache[resolved_path] = entry;
    return entry;
}

std::string prog_tree_node_state_key(const TreeNode& node) {
    if (node.node_kind == TreeNodeKind::Folder && node.folder_index != 0u) {
        return "folder:" + std::to_string(node.folder_index);
    }
    if (!node.doc_key.empty()) return "doc:" + node.doc_key;
    return "label:" + node.label;
}

void populate_program_tree(IdeApp& app) {
    refresh_module_symbols(app);
    app.prog_model.nodes.clear();
    auto rebind_prog_tree = [&]() {
        if (!app.prog_tree) return;
        app.prog_tree_binding = true;
        bind_tree_model(app.prog_tree, app.prog_model, app, /*expand_all=*/false);
        for (size_t i = 0; i < app.prog_model.nodes.size(); ++i) {
            const auto& node = app.prog_model.nodes[i];
            if (!node.kids.empty() && app.prog_tree_expanded.count(prog_tree_node_state_key(node)) != 0u) {
                algui_tree_expand(app.prog_tree, static_cast<int32_t>(i), 1);
            }
        }
        app.prog_tree_binding = false;
    };
    if (app.empty_workspace) {
        app.prog_model.add(-1, "(未打开工程)", CompIcon::Folder);
        rebind_prog_tree();
        return;
    }
    const int32_t r_data = app.prog_model.add(-1, "程序数据", CompIcon::ProgRoot);
    if (!app.has_loaded_project) {
#ifdef _WIN32
        app.prog_model.add(r_data, "窗口程序集_启动窗口", CompIcon::ProgAsm, 1, "code:main");
        const int32_t r_win = app.prog_model.add(r_data, "窗口", CompIcon::ProgFormGroup);
        app.prog_model.add(r_win, "_启动窗口", CompIcon::ProgForm, 0, "form:0");
#else
        app.prog_model.add(r_data, "程序集1", CompIcon::ProgAsm, 1, "code:main");
#endif
        app.prog_model.add(r_data, "全局变量表", CompIcon::ProgGlobal, -1, "code:globals");
        app.prog_model.add(r_data, "自定义数据类型", CompIcon::ProgDataType, -1, "code:datatypes");
        app.prog_model.add(r_data, "动态库命令表", CompIcon::ProgDll, -1, "code:dll");
        app.prog_model.add(r_data, "常量表", CompIcon::ProgConst, -1, "code:constants");
        app.prog_model.add(r_data, "图片与声音资源", CompIcon::ProgResGroup, -1, "code:resources");
        app.prog_model.add(r_data, "模块引用表 (0)", CompIcon::ProgModGroup, -1, "dialog:module_manager");
    } else {
        const auto& raw = app.project_doc.raw;
        struct BinaryResHeader {
            uint32_t    id = 0;
            std::string name;
            size_t      byte_size = 0;
        };
        std::vector<BinaryResHeader> pic_res;
        std::vector<BinaryResHeader> snd_res;
        for (const auto& c : raw.resource.constants) {
            if (c.hidden) continue;
            if (c.kind == edk::ids::ResourceKind::Picture) {
                pic_res.push_back({c.id, c.name, core::binary_resource_payload_span(c).size()});
            } else if (c.kind == edk::ids::ResourceKind::Sound) {
                snd_res.push_back({c.id, c.name, core::binary_resource_payload_span(c).size()});
            }
        }

        // Match the MFC program tree: hide imported-module declaration stubs
        // covered by raw.moduleRecords (ID range or consecutive assembly-table
        // range), __HIDDEN_TEMP_MOD__, and hidden class shells (classFlags & 2),
        // while keeping all non-module user classes visible regardless of baseClass.
        const auto asm_visible = core::compute_program_tree_assembly_visibility(raw);
        auto assembly_visible_in_tree = [&](size_t i) {
            return i < asm_visible.size() && asm_visible[i] != 0u;
        };
        auto add_asm_node = [&](int32_t parent_id, size_t i) {
            const auto& a = raw.program.assemblies[i];
            if (!assembly_visible_in_tree(i)) return;
            std::string label = a.name.empty() ? ("程序集" + std::to_string(i + 1)) : a.name;
            if (a.IsClass()) label += " (类)";
            const std::string key = (i == 0) ? "code:main" : ("code:asm:" + std::to_string(i));
            app.prog_model.add(parent_id, label.c_str(),
                               a.IsClass() ? CompIcon::ProgClass : CompIcon::ProgAsm,
                               i == 0 ? 1 : -1, key.c_str(), static_cast<int32_t>(i),
                               "", "", TreeNodeKind::Assembly);
        };
        auto add_form_node = [&](int32_t parent_id, size_t fi) {
            const auto& f = raw.resource.forms[fi];
            const std::string fl = (f.name.empty() ? "_启动窗口" : f.name) +
                                   " (" + std::to_string(f.units.size()) + " 组件)";
            const std::string fk = "form:" + std::to_string(fi);
            app.prog_model.add(parent_id, fl.c_str(), CompIcon::ProgForm, fi == 0 ? 0 : -1, fk.c_str(),
                               -1, "", "", TreeNodeKind::Form, static_cast<int32_t>(fi));
        };
        auto add_pic_node = [&](int32_t parent_id, size_t pi) {
            const auto& pic = pic_res[pi];
            // 树节点名称与资源列表保持一致：只显示资源名，不加类型前缀和大小
            const std::string lbl = pic.name.empty() ? "未命名资源" : pic.name;
            const std::string rk = "res:pic:" + std::to_string(pic.id);
            app.prog_model.add(parent_id, lbl.c_str(), CompIcon::ProgResPic, -1, rk.c_str(),
                               -1, "", "", TreeNodeKind::PicResource, -1, pic.id);
        };
        auto add_snd_node = [&](int32_t parent_id, size_t si) {
            const auto& snd = snd_res[si];
            const std::string lbl = snd.name.empty() ? "未命名资源" : snd.name;
            const std::string rk = "res:snd:" + std::to_string(snd.id);
            app.prog_model.add(parent_id, lbl.c_str(), CompIcon::ProgResPic, -1, rk.c_str(),
                               -1, "", "", TreeNodeKind::SoundResource, -1, snd.id);
        };

        std::unordered_set<uint32_t> grouped_asm_ids;
        std::unordered_set<uint32_t> grouped_form_ids;
        std::unordered_set<uint32_t> grouped_res_ids;

        // 自定义文件夹过滤器（段 0x0E007319 EditFilter —— 兼容原版 e.exe / MFC 层级目录与展开态）
        if (!raw.editFilter.groups.empty()) {
            std::unordered_map<uint32_t, size_t> asm_by_id;
            for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
                if (raw.program.assemblies[i].id != 0u) asm_by_id[raw.program.assemblies[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> form_by_id;
            for (size_t i = 0; i < raw.resource.forms.size(); ++i) {
                if (raw.resource.forms[i].id != 0u) form_by_id[raw.resource.forms[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> pic_by_id;
            for (size_t i = 0; i < pic_res.size(); ++i) {
                if (pic_res[i].id != 0u) pic_by_id[pic_res[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> snd_by_id;
            for (size_t i = 0; i < snd_res.size(); ++i) {
                if (snd_res[i].id != 0u) snd_by_id[snd_res[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> global_by_id;
            for (size_t i = 0; i < raw.program.globals.size(); ++i) {
                if (raw.program.globals[i].id != 0u) global_by_id[raw.program.globals[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> dt_by_id;
            for (size_t i = 0; i < raw.program.dataTypes.size(); ++i) {
                if (raw.program.dataTypes[i].id != 0u) dt_by_id[raw.program.dataTypes[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> dll_by_id;
            for (size_t i = 0; i < raw.program.dllCommands.size(); ++i) {
                if (raw.program.dllCommands[i].id != 0u) dll_by_id[raw.program.dllCommands[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> const_by_id;
            for (size_t i = 0; i < raw.resource.constants.size(); ++i) {
                const auto& c = raw.resource.constants[i];
                if (c.id != 0u && edk::ids::ResourceKindOf(c.id) == edk::ids::ResourceKind::Constant) {
                    const_by_id[c.id] = i;
                }
            }

            std::unordered_set<uint32_t> valid_folder_ids;
            for (const auto& g : raw.editFilter.groups) {
                if (g.index != 0u) valid_folder_ids.insert(g.index);
            }
            auto norm_parent = [&](const eobjparse::sections::FolderGroup& g) -> uint32_t {
                if (g.parentIndex == 0u || g.parentIndex == g.index ||
                    !valid_folder_ids.contains(g.parentIndex)) {
                    return 0u;
                }
                return g.parentIndex;
            };

            std::unordered_set<uint32_t> visited_folders;
            const bool windowless = is_project_windowless(app);
            std::function<void(int32_t, uint32_t)> add_folder_level =
                [&](int32_t parent_tree_id, uint32_t parent_folder_idx) {
                    for (const auto& g : raw.editFilter.groups) {
                        if (g.index == 0u || norm_parent(g) != parent_folder_idx) continue;
                        if (!visited_folders.insert(g.index).second) continue;
                        const std::string flabel =
                            g.name.empty() ? ("文件夹" + std::to_string(g.index)) : g.name;
                        const int32_t fnode = app.prog_model.add(
                            parent_tree_id, flabel.c_str(), CompIcon::Folder, -1, "", -1, "", "",
                            TreeNodeKind::Folder, -1, 0, -1, g.index, g.IsExpanded());

                        // 1) 子文件夹优先，保持与原版 e.exe / MFC 一致的层级次序
                        add_folder_level(fnode, g.index);

                        // 2) 程序集 / 类模块
                        for (uint32_t mid : g.memberIds) {
                            auto it = asm_by_id.find(mid);
                            if (it != asm_by_id.end() && grouped_asm_ids.insert(mid).second) {
                                add_asm_node(fnode, it->second);
                            }
                        }
                        // 3) 窗口 / 页面
                        if (!windowless) {
                            for (uint32_t mid : g.memberIds) {
                                auto it = form_by_id.find(mid);
                                if (it != form_by_id.end() && grouped_form_ids.insert(mid).second) {
                                    add_form_node(fnode, it->second);
                                }
                            }
                        }
                        // 4) 图片与声音资源
                        for (uint32_t mid : g.memberIds) {
                            auto pit = pic_by_id.find(mid);
                            if (pit != pic_by_id.end() && grouped_res_ids.insert(mid).second) {
                                add_pic_node(fnode, pit->second);
                                continue;
                            }
                            auto sit = snd_by_id.find(mid);
                            if (sit != snd_by_id.end() && grouped_res_ids.insert(mid).second) {
                                add_snd_node(fnode, sit->second);
                            }
                        }
                        // 5) 原版 .e 可能归类的全局变量 / 自定义数据类型 / DLL 命令 / 常量条目
                        int32_t fg = -1, fdt = -1, fdll = -1, fcst = -1;
                        for (uint32_t mid : g.memberIds) {
                            if (auto git = global_by_id.find(mid); git != global_by_id.end()) {
                                const auto& v = raw.program.globals[git->second];
                                if (!(v.flags & 0x0200u) && !v.name.empty()) {
                                    if (fg < 0) fg = app.prog_model.add(fnode, "全局变量表", CompIcon::ProgGlobal, -1, "code:globals");
                                    app.prog_model.add(fg, v.name.c_str(), CompIcon::ProgGlobal, -1, "code:globals");
                                }
                            } else if (auto dit = dt_by_id.find(mid); dit != dt_by_id.end()) {
                                const auto& v = raw.program.dataTypes[dit->second];
                                if (!(v.flags & 0x02u) && !v.name.empty()) {
                                    if (fdt < 0) fdt = app.prog_model.add(fnode, "自定义数据类型", CompIcon::ProgDataType, -1, "code:datatypes");
                                    app.prog_model.add(fdt, v.name.c_str(), CompIcon::ProgDataType, -1, "code:datatypes");
                                }
                            } else if (auto dlit = dll_by_id.find(mid); dlit != dll_by_id.end()) {
                                const auto& v = raw.program.dllCommands[dlit->second];
                                if (!(v.flags & 0x04u) && !v.name.empty()) {
                                    if (fdll < 0) fdll = app.prog_model.add(fnode, "动态库命令表", CompIcon::ProgDll, -1, "code:dll");
                                    app.prog_model.add(fdll, v.name.c_str(), CompIcon::ProgDll, -1, "code:dll");
                                }
                            } else if (auto cit = const_by_id.find(mid); cit != const_by_id.end()) {
                                const auto& v = raw.resource.constants[cit->second];
                                if (!v.hidden && !v.name.empty()) {
                                    if (fcst < 0) fcst = app.prog_model.add(fnode, "常量表", CompIcon::ProgConst, -1, "code:constants");
                                    app.prog_model.add(fcst, v.name.c_str(), CompIcon::ProgConst, -1, "code:constants");
                                }
                            }
                        }
                    }
                };
            add_folder_level(r_data, 0u);
        }

        std::vector<size_t> ungrouped_asms;
        ungrouped_asms.reserve(raw.program.assemblies.size());
        for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
            if (!grouped_asm_ids.contains(raw.program.assemblies[i].id) &&
                assembly_visible_in_tree(i)) {
                ungrouped_asms.push_back(i);
            }
        }
        if (raw.editFilter.groups.empty() || !ungrouped_asms.empty()) {
            const int32_t r_asm = app.prog_model.add(r_data, "程序集与类模块", CompIcon::ProgAsmGroup);
            for (size_t i : ungrouped_asms) {
                add_asm_node(r_asm, i);
            }
        }
        if (!is_project_windowless(app) && !raw.resource.forms.empty()) {
            std::vector<size_t> ungrouped_forms;
            ungrouped_forms.reserve(raw.resource.forms.size());
            for (size_t fi = 0; fi < raw.resource.forms.size(); ++fi) {
                if (!grouped_form_ids.contains(raw.resource.forms[fi].id)) {
                    ungrouped_forms.push_back(fi);
                }
            }
            if (raw.editFilter.groups.empty() || !ungrouped_forms.empty()) {
                const int32_t r_win = app.prog_model.add(r_data, "窗口", CompIcon::ProgFormGroup);
                const int32_t r_pages = using_universal(app) ?
                    app.prog_model.add(r_data, "页面", CompIcon::ProgFormGroup) : -1;
                for (size_t fi : ungrouped_forms) {
                    const auto& f = raw.resource.forms[fi];
                    const auto group = r_pages >= 0 && eobjparse::universal::is_page(f) ? r_pages : r_win;
                    add_form_node(group, fi);
                }
            }
        }
        size_t visible_global_count = 0;
        for (const auto& g : raw.program.globals) {
            if (!(g.flags & 0x0200u)) ++visible_global_count;
        }
        app.prog_model.add(r_data,
            ("全局变量表 (" + std::to_string(visible_global_count) + ")").c_str(),
            CompIcon::ProgGlobal, -1, "code:globals");
        size_t visible_dt_count = 0;
        for (const auto& dt : raw.program.dataTypes) {
            if (!(dt.flags & 0x02u)) ++visible_dt_count;
        }
        const int32_t r_dt = app.prog_model.add(r_data,
            ("自定义数据类型 (" + std::to_string(visible_dt_count) + ")").c_str(),
            CompIcon::ProgDataType, -1, "code:datatypes");
        for (size_t di = 0; di < raw.program.dataTypes.size(); ++di) {
            const auto& dt = raw.program.dataTypes[di];
            if (dt.flags & 0x02u) continue; // 隐藏数据类型与「自定义数据类型 (N)」计数口径一致
            const int32_t dt_node = app.prog_model.add(
                r_dt, dt.name.c_str(), CompIcon::ProgDataType, -1, "code:datatypes");
            app.prog_model.nodes[static_cast<size_t>(dt_node)].node_kind = TreeNodeKind::DataType;
            app.prog_model.nodes[static_cast<size_t>(dt_node)].data_type_index = static_cast<int32_t>(di);
        }
        size_t visible_dll_count = 0;
        for (const auto& d : raw.program.dllCommands) {
            if (!(d.flags & 0x04u)) ++visible_dll_count;
        }
        app.prog_model.add(r_data,
            ("动态库命令表 (" + std::to_string(visible_dll_count) + ")").c_str(),
            CompIcon::ProgDll, -1, "code:dll");
        size_t pure_const_count = 0;
        for (const auto& c : raw.resource.constants) {
            if (!c.hidden && edk::ids::ResourceKindOf(c.id) == edk::ids::ResourceKind::Constant) ++pure_const_count;
        }
        app.prog_model.add(r_data,
            ("常量表 (" + std::to_string(pure_const_count) + ")").c_str(),
            CompIcon::ProgConst, -1, "code:constants");

        const std::string res_hdr = "图片与声音资源 (" + std::to_string(pic_res.size() + snd_res.size()) + ")";
        const int32_t r_res = app.prog_model.add(r_data, res_hdr.c_str(), CompIcon::ProgResGroup, -1, "code:resources");
        for (size_t pi = 0; pi < pic_res.size(); ++pi) {
            if (!grouped_res_ids.contains(pic_res[pi].id)) add_pic_node(r_res, pi);
        }
        for (size_t si = 0; si < snd_res.size(); ++si) {
            if (!grouped_res_ids.contains(snd_res[si].id)) add_snd_node(r_res, si);
        }

        const auto& mods = raw.moduleRecords.modules;
        const std::string mod_hdr = "模块引用表 (" + std::to_string(mods.size()) + ")";
        const int32_t r_mod = app.prog_model.add(r_data, mod_hdr.c_str(), CompIcon::ProgModGroup, -1, "dialog:module_manager");

        // 预建按高字节分桶的排序区间表，一次线性扫描把全部模块声明桩归入对应模块（O((A+H+D+G+L+C) log R)）
        struct ModIdRangeEntry {
            uint32_t base = 0;
            uint32_t end = 0;
            uint32_t prefix_max_end = 0;
            size_t   mod_idx = 0;
        };
        struct ModSymbolBucket {
            std::vector<const eobjparse::sections::Assembly*> classes;
            std::unordered_set<uint32_t> class_ids;
            std::vector<const eobjparse::sections::Handler*> subs;
            std::unordered_map<uint32_t, std::vector<const eobjparse::sections::Handler*>> cls_methods;
            std::vector<const eobjparse::sections::DataType*> dts;
            std::vector<const eobjparse::sections::Variable*> globals;
            std::vector<const eobjparse::sections::DllCommand*> dlls;
            std::vector<const eobjparse::sections::ResourceConstant*> consts;
        };
        std::vector<ModSymbolBucket> mod_buckets(mods.size());
        std::unordered_map<uint32_t, std::vector<ModIdRangeEntry>> mod_ranges_by_hi;
        for (size_t mi = 0; mi < mods.size(); ++mi) {
            for (const auto& r : mods[mi].ranges) {
                if (r.count == 0u) continue;
                const uint32_t hi = r.id & 0xFF000000u;
                const uint32_t base = r.id & 0x00FFFFFFu;
                const uint32_t end = (r.count > 0x01000000u - base) ? 0x01000000u : (base + r.count);
                mod_ranges_by_hi[hi].push_back({base, end, 0u, mi});
            }
        }
        for (auto& [hi, vec] : mod_ranges_by_hi) {
            std::sort(vec.begin(), vec.end(), [](const ModIdRangeEntry& a, const ModIdRangeEntry& b) {
                return a.base < b.base || (a.base == b.base && a.mod_idx < b.mod_idx);
            });
            uint32_t cur_max = 0u;
            for (auto& e : vec) {
                if (e.end > cur_max) cur_max = e.end;
                e.prefix_max_end = cur_max;
            }
        }
        auto for_each_owner_mod = [&](uint32_t id, auto&& on_mod) {
            if (id == 0u || mod_ranges_by_hi.empty()) return;
            const auto it = mod_ranges_by_hi.find(id & 0xFF000000u);
            if (it == mod_ranges_by_hi.end()) return;
            const uint32_t lo = id & 0x00FFFFFFu;
            const auto& vec = it->second;
            auto hi_it = std::upper_bound(vec.begin(), vec.end(), lo,
                [](uint32_t v, const ModIdRangeEntry& e) { return v < e.base; });
            size_t pos = static_cast<size_t>(hi_it - vec.begin());
            while (pos > 0) {
                --pos;
                if (vec[pos].prefix_max_end <= lo) break;
                if (lo < vec[pos].end) {
                    on_mod(vec[pos].mod_idx);
                }
            }
        };
        if (!mod_ranges_by_hi.empty()) {
            for (const auto& a : raw.program.assemblies) {
                if (!a.IsClass()) continue;
                for_each_owner_mod(a.id, [&](size_t mi) {
                    auto& b = mod_buckets[mi];
                    if (b.class_ids.insert(a.id).second) b.classes.push_back(&a);
                });
            }
            for (const auto& h : raw.program.handlers) {
                if (h.name.empty()) continue;
                for_each_owner_mod(h.id, [&](size_t mi) {
                    auto& b = mod_buckets[mi];
                    if (b.class_ids.contains(h.assembly)) {
                        if (h.name != "_初始化" && h.name != "_销毁") {
                            auto& mv = b.cls_methods[h.assembly];
                            if (mv.empty() || mv.back() != &h) mv.push_back(&h);
                        }
                    } else {
                        if (b.subs.empty() || b.subs.back() != &h) b.subs.push_back(&h);
                    }
                });
            }
            for (const auto& dt : raw.program.dataTypes) {
                if (dt.name.empty()) continue;
                for_each_owner_mod(dt.id, [&](size_t mi) {
                    auto& v = mod_buckets[mi].dts;
                    if (v.empty() || v.back() != &dt) v.push_back(&dt);
                });
            }
            for (const auto& g : raw.program.globals) {
                if (g.name.empty()) continue;
                for_each_owner_mod(g.id, [&](size_t mi) {
                    auto& v = mod_buckets[mi].globals;
                    if (v.empty() || v.back() != &g) v.push_back(&g);
                });
            }
            for (const auto& d : raw.program.dllCommands) {
                if (d.name.empty()) continue;
                for_each_owner_mod(d.id, [&](size_t mi) {
                    auto& v = mod_buckets[mi].dlls;
                    if (v.empty() || v.back() != &d) v.push_back(&d);
                });
            }
            for (const auto& c : raw.resource.constants) {
                if (c.name.empty()) continue;
                for_each_owner_mod(c.id, [&](size_t mi) {
                    auto& v = mod_buckets[mi].consts;
                    if (v.empty() || v.back() != &c) v.push_back(&c);
                });
            }
        }

        for (size_t mi = 0; mi < mods.size(); ++mi) {
            const auto& m = mods[mi];
            const std::string resolved = core::resolve_module_reference_path_cached(
                m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
            const std::string base_name = m.name.empty() ? ("模块" + std::to_string(mi + 1)) : m.name;
            std::string ml = base_name;
            std::string status_tag = "已加载";
            if (resolved.empty()) {
                ml += " [缺失]";
                status_tag = "模块文件缺失";
            } else {
                const std::string pw = core::lookup_module_password(app.project_doc, m.path, m.name);
                const auto st = probe_ec_module_status_cached(app, resolved, pw);
                if (st.loaded && st.runtime_kind == core::EcRuntimeKind::Legacy &&
                    !st.was_encrypted && !st.protected_module) {
                    ml += " [旧版模块]";
                    status_tag = "旧版 krnln 模块";
                } else if (st.runtime_kind == core::EcRuntimeKind::Legacy &&
                           (st.was_encrypted || st.protected_module || st.needs_password || st.wrong_password)) {
                    ml += " [加密旧版]";
                    status_tag = "加密旧版模块";
                } else if (st.needs_password || st.wrong_password) {
                    ml += " [已加密]";
                    status_tag = "加密模块（需密码）";
                } else if (st.loaded && st.runtime_kind == core::EcRuntimeKind::Ert) {
                    status_tag = "现代 ERT 模块";
                }
            }

            const auto& bucket = mod_buckets[mi];
            const auto& mod_classes = bucket.classes;
            const auto& mod_subs = bucket.subs;
            const auto& mod_cls_methods = bucket.cls_methods;
            const auto& mod_dts = bucket.dts;
            const auto& mod_globals = bucket.globals;
            const auto& mod_dlls = bucket.dlls;
            const auto& mod_consts = bucket.consts;

            std::string mod_detail = "易模块：" + base_name + "  [" + status_tag + "]\n";
            mod_detail += "路径：" + (!resolved.empty() ? resolved : m.path) + "\n";
            mod_detail += "公开接口：子程序 " + std::to_string(mod_subs.size()) +
                          " / 类模块 " + std::to_string(mod_classes.size()) +
                          " / 数据类型 " + std::to_string(mod_dts.size()) +
                          " / 全局变量 " + std::to_string(mod_globals.size()) +
                          " / DLL命令 " + std::to_string(mod_dlls.size()) +
                          " / 常量 " + std::to_string(mod_consts.size());

            const int32_t mod_node_id = app.prog_model.add(
                r_mod, ml.c_str(), CompIcon::ProgModItem, -1, "",
                -1, mod_detail.c_str(), "", TreeNodeKind::ModuleRef, -1, 0,
                static_cast<int32_t>(mi), 0u, /*init_expanded=*/false);
            {
                auto& mnd = app.prog_model.nodes[static_cast<size_t>(mod_node_id)];
                if (!resolved.empty()) mnd.lib_path = resolved;
                mnd.hint_kind = 10;
                mnd.hint_name = status_tag;
                mnd.hint_owner = base_name;
            }

            auto add_mod_folder = [&](const std::string& label) -> int32_t {
                return app.prog_model.add(
                    mod_node_id, label.c_str(), CompIcon::Folder, -1, "",
                    -1, "", "", TreeNodeKind::ModuleSymbol, -1, 0,
                    static_cast<int32_t>(mi), 0u, /*init_expanded=*/false);
            };

            // 模块公开符号叶子节点的 detail_text 保持空串，选中时按需通过 build_prog_module_node_doc 惰性生成
            if (!mod_subs.empty()) {
                const int32_t g_sub = add_mod_folder("公开子程序 (" + std::to_string(mod_subs.size()) + ")");
                for (const auto* h : mod_subs) {
                    const std::string ins = h->name + " ()";
                    const int32_t nid = app.prog_model.add(
                        g_sub, h->name.c_str(), CompIcon::LibCmd, -1, "",
                        -1, "", ins.c_str(), TreeNodeKind::ModuleSymbol, -1, 0,
                        static_cast<int32_t>(mi), 0u, /*init_expanded=*/false);
                    auto& nd = app.prog_model.nodes[static_cast<size_t>(nid)];
                    nd.hint_kind = 11;
                    nd.hint_id = h->id;
                    nd.hint_owner = base_name;
                }
            }
            if (!mod_classes.empty()) {
                const int32_t g_cls = add_mod_folder("类模块 (" + std::to_string(mod_classes.size()) + ")");
                for (const auto* cls : mod_classes) {
                    const auto mit = mod_cls_methods.find(cls->id);
                    const int32_t cid = app.prog_model.add(
                        g_cls, cls->name.c_str(), CompIcon::ProgClass, -1, "",
                        -1, "", cls->name.c_str(), TreeNodeKind::ModuleSymbol, -1, 0,
                        static_cast<int32_t>(mi), 0u, /*init_expanded=*/false);
                    {
                        auto& nd = app.prog_model.nodes[static_cast<size_t>(cid)];
                        nd.hint_kind = 12;
                        nd.hint_id = cls->id;
                        nd.hint_owner = base_name;
                    }
                    if (mit != mod_cls_methods.end()) {
                        for (const auto* mh : mit->second) {
                            const std::string mins = mh->name + " ()";
                            const int32_t mid = app.prog_model.add(
                                cid, mh->name.c_str(), CompIcon::LibMethod, -1, "",
                                -1, "", mins.c_str(), TreeNodeKind::ModuleSymbol, -1, 0,
                                static_cast<int32_t>(mi), 0u, /*init_expanded=*/false);
                            auto& nd = app.prog_model.nodes[static_cast<size_t>(mid)];
                            nd.hint_kind = 11;
                            nd.hint_id = mh->id;
                            nd.hint_name = cls->name;
                            nd.hint_owner = base_name;
                        }
                    }
                }
            }
            if (!mod_dts.empty()) {
                const int32_t g_dt = add_mod_folder("自定义数据类型 (" + std::to_string(mod_dts.size()) + ")");
                for (const auto* dt : mod_dts) {
                    const int32_t did = app.prog_model.add(
                        g_dt, dt->name.c_str(), CompIcon::ProgDataType, -1, "",
                        -1, "", dt->name.c_str(), TreeNodeKind::ModuleSymbol, -1, 0,
                        static_cast<int32_t>(mi), 0u, /*init_expanded=*/false);
                    {
                        auto& nd = app.prog_model.nodes[static_cast<size_t>(did)];
                        nd.hint_kind = 13;
                        nd.hint_id = dt->id;
                        nd.hint_owner = base_name;
                    }
                    for (const auto& mem : dt->memberList) {
                        if (mem.name.empty()) continue;
                        const int32_t mid = app.prog_model.add(
                            did, mem.name.c_str(), CompIcon::LibProp, -1, "",
                            -1, "", mem.name.c_str(), TreeNodeKind::ModuleSymbol, -1, 0,
                            static_cast<int32_t>(mi), 0u, /*init_expanded=*/false);
                        auto& nd = app.prog_model.nodes[static_cast<size_t>(mid)];
                        nd.hint_kind = 14;
                        nd.hint_id = dt->id;
                        nd.hint_name = mem.name;
                        nd.hint_owner = base_name;
                    }
                }
            }
            if (!mod_globals.empty()) {
                const int32_t g_glb = add_mod_folder("全局变量 (" + std::to_string(mod_globals.size()) + ")");
                for (const auto* g : mod_globals) {
                    const int32_t gid = app.prog_model.add(
                        g_glb, g->name.c_str(), CompIcon::ProgGlobal, -1, "",
                        -1, "", g->name.c_str(), TreeNodeKind::ModuleSymbol, -1, 0,
                        static_cast<int32_t>(mi), 0u, /*init_expanded=*/false);
                    auto& nd = app.prog_model.nodes[static_cast<size_t>(gid)];
                    nd.hint_kind = 15;
                    nd.hint_id = g->id;
                    nd.hint_owner = base_name;
                }
            }
            if (!mod_dlls.empty()) {
                const int32_t g_dll = add_mod_folder("动态库命令 (" + std::to_string(mod_dlls.size()) + ")");
                for (const auto* d : mod_dlls) {
                    const std::string dins = d->name + " ()";
                    const int32_t did = app.prog_model.add(
                        g_dll, d->name.c_str(), CompIcon::ProgDll, -1, "",
                        -1, "", dins.c_str(), TreeNodeKind::ModuleSymbol, -1, 0,
                        static_cast<int32_t>(mi), 0u, /*init_expanded=*/false);
                    auto& nd = app.prog_model.nodes[static_cast<size_t>(did)];
                    nd.hint_kind = 16;
                    nd.hint_id = d->id;
                    nd.hint_owner = base_name;
                }
            }
            if (!mod_consts.empty()) {
                const int32_t g_cst = add_mod_folder("公开常量 (" + std::to_string(mod_consts.size()) + ")");
                for (const auto* c : mod_consts) {
                    const std::string cins = "#" + c->name;
                    const int32_t cid = app.prog_model.add(
                        g_cst, c->name.c_str(), CompIcon::ProgConst, -1, "",
                        -1, "", cins.c_str(), TreeNodeKind::ModuleSymbol, -1, 0,
                        static_cast<int32_t>(mi), 0u, /*init_expanded=*/false);
                    auto& nd = app.prog_model.nodes[static_cast<size_t>(cid)];
                    nd.hint_kind = 17;
                    nd.hint_id = c->id;
                    nd.hint_owner = base_name;
                }
            }
        }
    }
    rebind_prog_tree();
}


core::CoreLibraryMeta current_core_meta(const IdeApp& app) {
    core::CoreLibraryMeta m;
    if (app.fne_host.core_loaded()) {
        const auto& c = app.fne_host.core();
        if (!c.guid.empty()) m.guid = c.guid;
        if (!c.name.empty()) m.name = c.name;
        if (c.major_ver > 0) m.major_ver = static_cast<uint32_t>(c.major_ver);
        if (c.minor_ver >= 0) m.minor_ver = static_cast<uint32_t>(c.minor_ver);
        if (c.cmd_count > 0) m.cmd_count = static_cast<uint32_t>(c.cmd_count);
        if (c.type_count > 0) m.type_count = static_cast<uint32_t>(c.type_count);
        if (c.const_count > 0) m.const_count = static_cast<uint32_t>(c.const_count);
    }
    return m;
}


void refresh_prop_target_combo(IdeApp& app, size_t select_idx) {
    if (!app.prop_target || !app.fne_host.core_loaded()) return;
    app.prop_target_syncing = true;
    app.prop_target_labels.clear();
    const auto& units = designer_units(app);

    size_t valid_multi = 0;
    if (app.selected_live_units.size() >= 2u) {
        for (size_t idx : app.selected_live_units) {
            if (idx > 0 && idx < units.size()) ++valid_multi;
        }
    }
    app.prop_target_has_multi_header = (valid_multi >= 2u);
    app.prop_target_labels.reserve(units.size() + (app.prop_target_has_multi_header ? 1u : 0u));
    if (app.prop_target_has_multi_header) {
        app.prop_target_labels.push_back("已选 " + std::to_string(valid_multi) + " 个组件 (公共属性)");
    }
    for (const auto& u : units) {
        app.prop_target_labels.push_back(u.name + " (" + u.type_name + ")");
    }
    const alg_item_model m = make_string_vec_model(&app.prop_target_labels);
    algui_combo_box_set_model(app.prop_target, &m);
    if (!units.empty()) {
        const size_t clamped = std::min(select_idx, units.size() - 1);
        const int32_t combo_sel = app.prop_target_has_multi_header ? 0 : static_cast<int32_t>(clamped);
        algui_combo_box_set_selected(app.prop_target, combo_sel);
        app.prop_target_syncing = false;
        populate_fne_property_grid(app, clamped);
    } else {
        app.prop_target_syncing = false;
    }
}

bool build_lib_node_doc(const IdeApp& app, const TreeNode& nd, core::HintTableDoc* out) {
    if (!out || nd.hint_kind <= 0) return false;
    const auto& sdk = app.sdk_meta;
    const uint16_t slot = static_cast<uint16_t>(nd.hint_slot);
    try {
        switch (nd.hint_kind) {
        case 1: { // 支持库根
            const auto* li = sdk.find_library_info(slot);
            if (!li) return false;
            int32_t types = 0, cmds = 0, consts = 0;
            for (const auto& t : sdk.types()) if (t.library_slot == slot) ++types;
            for (const auto& c : sdk.commands()) if (c.library_slot == slot) ++cmds;
            for (const auto& c : sdk.constants()) if (c.library_slot == slot) ++consts;
            *out = core::build_lib_root_table(*li, types, cmds, consts);
            return !out->empty();
        }
        case 2: { // 命令
            const auto* c = sdk.find_command_by_id(slot, nd.hint_id);
            if (!c) return false;
            *out = core::build_lib_command_table(*c, sdk);
            return !out->empty();
        }
        case 3: { // 方法
            const auto* c = sdk.find_command_by_id(slot, nd.hint_id);
            if (!c) return false;
            *out = core::build_lib_command_table(*c, sdk, nd.hint_owner);
            return !out->empty();
        }
        case 4: { // 数据类型
            const auto* t = sdk.find_type_by_id(nd.hint_id);
            if (!t) return false;
            *out = core::build_lib_datatype_table(*t, sdk);
            return !out->empty();
        }
        case 5:
        case 6: { // 属性 / 子成员
            const auto* t = sdk.find_type_by_id(nd.hint_id);
            if (!t) return false;
            const bool want_elem = (nd.hint_kind == 6);
            for (const auto& p : t->properties) {
                if (p.name != nd.hint_name || p.is_element != want_elem) continue;
                *out = core::build_lib_property_table(*t, p, sdk);
                return !out->empty();
            }
            return false;
        }
        case 7: { // 事件
            const auto* t = sdk.find_type_by_id(nd.hint_id);
            if (!t) return false;
            for (const auto& ev : t->events) {
                if (ev.name != nd.hint_name) continue;
                *out = core::build_lib_event_table(*t, ev, sdk);
                return !out->empty();
            }
            return false;
        }
        case 8: { // 常量
            const auto* k = sdk.find_const(nd.hint_name);
            if (!k) return false;
            *out = core::build_lib_constant_table(*k);
            return !out->empty();
        }
        default:
            return false;
        }
    } catch (...) {
        return false;
    }
}

bool build_prog_module_node_doc(const IdeApp& app, const TreeNode& nd, core::HintTableDoc* out) {
    if (!out || nd.hint_kind < 10 || !app.has_loaded_project) return false;
    const auto& raw = app.project_doc.raw;
    const auto& sdk = app.sdk_meta;
    auto type_str = [&](uint32_t dt) -> std::string {
        if (dt == 0u) return {};
        std::string t = ec::core::type_name(raw, dt);
        if (!t.empty() && !t.starts_with("类型_")) return t;
        t = sdk.resolve_type_name(dt);
        if (!t.empty()) return t;
        return ec::core::type_name(raw, dt);
    };
    auto collect_attrs = [&](uint32_t target_id, uint32_t owner_id) {
        std::vector<std::pair<std::string, std::string>> pairs;
        for (const auto* ea : raw.extendedAttributes.FindForTarget(target_id, owner_id)) {
            pairs.emplace_back(ea->name, ea->value);
        }
        return pairs;
    };
    const std::string mod_name = !nd.hint_owner.empty() ? nd.hint_owner : "易模块";
    try {
        switch (nd.hint_kind) {
        case 10: { // 易模块根概要
            if (nd.mod_index < 0 || static_cast<size_t>(nd.mod_index) >= raw.moduleRecords.modules.size()) return false;
            const auto& m = raw.moduleRecords.modules[static_cast<size_t>(nd.mod_index)];
            const std::string resolved = core::resolve_module_reference_path_cached(
                m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
            auto in_ranges = [&](uint32_t id) {
                const uint32_t hi = id & 0xFF000000u, lo = id & 0x00FFFFFFu;
                for (const auto& r : m.ranges) {
                    if ((r.id & 0xFF000000u) == hi && lo >= (r.id & 0x00FFFFFFu) && lo < (r.id & 0x00FFFFFFu) + r.count)
                        return true;
                }
                return false;
            };
            size_t n_sub = 0, n_cls = 0, n_dt = 0, n_glb = 0, n_dll = 0, n_cst = 0;
            std::unordered_set<uint32_t> cls_ids;
            for (const auto& a : raw.program.assemblies) if (a.IsClass() && in_ranges(a.id)) { ++n_cls; cls_ids.insert(a.id); }
            for (const auto& h : raw.program.handlers) if (in_ranges(h.id) && !cls_ids.contains(h.assembly)) ++n_sub;
            for (const auto& dt : raw.program.dataTypes) if (in_ranges(dt.id)) ++n_dt;
            for (const auto& g : raw.program.globals) if (in_ranges(g.id)) ++n_glb;
            for (const auto& d : raw.program.dllCommands) if (in_ranges(d.id)) ++n_dll;
            for (const auto& c : raw.resource.constants) if (in_ranges(c.id)) ++n_cst;
            core::HintTableDoc doc;
            doc.fixed_cols = 1;
            core::HintSeg sg;
            sg.weights = {0.24f, 0.76f};
            sg.col_roles = {core::kHintRoleCmd, core::kHintRoleText};
            sg.rows.push_back(core::ht::head({core::ht::cell("项目"), core::ht::cell("内容")}));
            auto add_kv = [&](const char* k, const std::string& v, int32_t role = core::kHintRoleText) {
                if (!v.empty()) sg.rows.push_back(core::ht::row({core::ht::cell(k), core::ht::cell(v, 1, role)}));
            };
            add_kv("模块名称", mod_name, core::kHintRoleCmd);
            add_kv("状态", nd.hint_name.empty() ? "已加载" : nd.hint_name, core::kHintRoleVar);
            add_kv("文件路径", !resolved.empty() ? resolved : m.path);
            add_kv("公开接口",
                   "子程序 " + std::to_string(n_sub) + "  ·  类模块 " + std::to_string(n_cls) +
                   "  ·  数据类型 " + std::to_string(n_dt) + "  ·  全局变量 " + std::to_string(n_glb) +
                   "  ·  DLL命令 " + std::to_string(n_dll) + "  ·  常量 " + std::to_string(n_cst),
                   core::kHintRoleNote);
            doc.segs.push_back(std::move(sg));
            *out = std::move(doc);
            return true;
        }
        case 11: { // 公开子程序 / 类公开方法
            const eobjparse::sections::Handler* hp = nullptr;
            for (const auto& h : raw.program.handlers) {
                if (h.id == nd.hint_id) { hp = &h; break; }
            }
            if (!hp) return false;
            core::SignatureHelpResult sig;
            sig.active = true;
            sig.callee_name = nd.hint_name.empty() ? hp->name : (nd.hint_name + "." + hp->name);
            sig.return_type = type_str(hp->resultType);
            sig.explain = hp->remark;
            sig.attrs = collect_attrs(hp->id, 0u);
            for (const auto& a : hp->argumentVariables) {
                core::SignatureParam sp;
                sp.name = a.name;
                sp.type_name = type_str(a.type);
                sp.optional = (a.flags & 0x0004u) != 0u;
                std::string fl;
                if (a.flags & 0x0002u) fl += "参考";
                if (a.flags & 0x0004u) { if (!fl.empty()) fl += " "; fl += "可空"; }
                if ((a.flags & 0x0008u) || !a.arrayBounds.empty()) { if (!fl.empty()) fl += " "; fl += "数组"; }
                sp.flags = std::move(fl);
                sp.remark = a.remark;
                sp.attrs = collect_attrs(a.id, hp->id);
                sig.params.push_back(std::move(sp));
            }
            const std::string owner = nd.hint_name.empty()
                ? ("所属易模块: " + mod_name)
                : ("所属类: " + nd.hint_name + "  ·  所属易模块: " + mod_name);
            *out = core::build_sig_hint_table(sig, owner, hp->remark, /*is_public=*/true);
            return !out->empty();
        }
        case 12: { // 模块公开类
            const eobjparse::sections::Assembly* cls = raw.program.FindAssembly(nd.hint_id);
            if (!cls) return false;
            std::vector<const eobjparse::sections::Handler*> methods;
            for (const auto& h : raw.program.handlers) {
                if (h.assembly == cls->id && h.name != "_初始化" && h.name != "_销毁") methods.push_back(&h);
            }
            core::HintTableDoc doc;
            doc.fixed_cols = 3;
            const std::vector<float> w = {0.22f, 0.10f, 0.16f, 0.52f};
            {
                core::HintSeg sg;
                sg.weights = w;
                sg.col_roles = {core::kHintRoleCmd, core::kHintRoleVar, core::kHintRoleText, core::kHintRoleNote};
                sg.rows.push_back(core::ht::head({core::ht::cell("类名"), core::ht::cell("公开"),
                                                  core::ht::cell("所属易模块"), core::ht::cell("备注")}));
                sg.rows.push_back(core::ht::row({core::ht::cell(cls->name), core::ht::cell("√"),
                                                 core::ht::cell(mod_name),
                                                 core::ht::cell(cls->remark.empty() ? "—" : cls->remark)}));
                doc.segs.push_back(std::move(sg));
            }
            {
                core::HintSeg sg;
                sg.weights = w;
                sg.col_roles = {core::kHintRoleParam, core::kHintRoleRet, core::kHintRoleText, core::kHintRoleNote};
                sg.rows.push_back(core::ht::head({core::ht::cell("公开方法"), core::ht::cell("返回值"),
                                                  core::ht::cell("参数数"), core::ht::cell("备注")}));
                if (methods.empty()) {
                    sg.rows.push_back(core::ht::row({core::ht::cell("该类暂无公开方法。", 4, core::kHintRoleText)}));
                } else {
                    for (const auto* mh : methods) {
                        const std::string rt = type_str(mh->resultType);
                        sg.rows.push_back(core::ht::row({
                            core::ht::cell(mh->name),
                            core::ht::cell(rt.empty() ? "无" : rt),
                            core::ht::cell(std::to_string(mh->argumentVariables.size())),
                            core::ht::cell(mh->remark.empty() ? "—" : mh->remark)}));
                    }
                }
                doc.segs.push_back(std::move(sg));
            }
            *out = std::move(doc);
            return true;
        }
        case 13: { // 模块公开数据类型
            const eobjparse::sections::DataType* dtp = nullptr;
            for (const auto& dt : raw.program.dataTypes) {
                if (dt.id == nd.hint_id) { dtp = &dt; break; }
            }
            if (!dtp) return false;
            core::UserTypeInfo uti;
            uti.name = dtp->name;
            uti.remark = dtp->remark;
            uti.tag = "模块数据类型 · " + mod_name;
            uti.is_public = true;
            for (const auto& m : dtp->memberList) {
                core::UserTypeMember um;
                um.name = m.name;
                um.type_text = type_str(m.type);
                um.remark = m.remark;
                um.is_array = (m.flags & 0x0008u) != 0u || !m.arrayBounds.empty();
                uti.members.push_back(std::move(um));
            }
            *out = core::build_user_datatype_table(uti);
            return !out->empty();
        }
        case 14: { // 模块数据类型成员
            const eobjparse::sections::DataType* dtp = nullptr;
            for (const auto& dt : raw.program.dataTypes) {
                if (dt.id == nd.hint_id) { dtp = &dt; break; }
            }
            if (!dtp) return false;
            for (const auto& m : dtp->memberList) {
                if (m.name != nd.hint_name) continue;
                core::UserVarInfo vi;
                vi.name = m.name;
                vi.type_text = type_str(m.type);
                vi.remark = m.remark;
                vi.attrs = collect_attrs(m.id, dtp->id);
                vi.tag = "模块数据类型成员";
                vi.owner_label = dtp->name + "  ·  所属易模块: " + mod_name;
                vi.is_array = (m.flags & 0x0008u) != 0u || !m.arrayBounds.empty();
                vi.is_byref = (m.flags & 0x0001u) != 0u;
                *out = core::build_user_var_table(vi);
                return !out->empty();
            }
            return false;
        }
        case 15: { // 模块公开全局变量
            for (const auto& g : raw.program.globals) {
                if (g.id != nd.hint_id) continue;
                core::UserVarInfo vi;
                vi.name = g.name;
                vi.type_text = type_str(g.type);
                vi.remark = g.remark;
                vi.attrs = collect_attrs(g.id, 0u);
                vi.tag = "模块全局变量";
                vi.owner_label = "所属易模块: " + mod_name;
                vi.is_public = true;
                vi.is_array = (g.flags & 0x0008u) != 0u || !g.arrayBounds.empty();
                *out = core::build_user_var_table(vi);
                return !out->empty();
            }
            return false;
        }
        case 16: { // 模块公开 DLL 命令
            for (const auto& d : raw.program.dllCommands) {
                if (d.id != nd.hint_id) continue;
                core::SignatureHelpResult sig;
                sig.active = true;
                sig.callee_name = d.name;
                sig.return_type = type_str(d.returnType);
                sig.explain = d.remark;
                sig.attrs = collect_attrs(d.id, 0u);
                for (const auto& p : d.parameterList) {
                    core::SignatureParam sp;
                    sp.name = p.name;
                    sp.type_name = type_str(p.type);
                    std::string fl;
                    if (p.flags & 0x0001u) fl += "传址";
                    if (p.flags & 0x0002u) { if (!fl.empty()) fl += " "; fl += "参考"; }
                    if ((p.flags & 0x0008u) || !p.arrayBounds.empty()) { if (!fl.empty()) fl += " "; fl += "数组"; }
                    sp.flags = std::move(fl);
                    sp.remark = p.remark;
                    sp.attrs = collect_attrs(p.id, d.id);
                    sig.params.push_back(std::move(sp));
                }
                std::string owner = "所属易模块: " + mod_name;
                if (!d.library.empty()) owner += "  ·  库文件: " + d.library;
                if (!d.api.empty()) owner += "  ·  入口: " + d.api;
                *out = core::build_sig_hint_table(sig, owner, d.remark, /*is_public=*/true);
                return !out->empty();
            }
            return false;
        }
        case 17: { // 模块公开常量
            for (const auto& c : raw.resource.constants) {
                if (c.id != nd.hint_id) continue;
                core::UserConstInfo ci;
                ci.name = c.name;
                ci.value = ec::core::format_constant_display(c);
                ci.remark = c.remark;
                ci.tag = "模块公开常量 · " + mod_name;
                ci.is_public = true;
                ci.is_long_text = (c.kind == edk::ids::ResourceKind::Constant) &&
                    ((c.type & eobjparse::sections::kConstantLongTextFlag) != 0u);
                if (ci.is_long_text) {
                    size_t len_bytes = 0;
                    if (core::is_constant_length_placeholder(ci.value, &len_bytes)) {
                        ci.length_text = std::to_string(len_bytes) + " 字节";
                    }
                }
                if (c.kind == edk::ids::ResourceKind::Picture) ci.type_name = "图片资源";
                else if (c.kind == edk::ids::ResourceKind::Sound) ci.type_name = "声音资源";
                else if (ci.is_long_text) ci.type_name = "文本型";
                *out = core::build_user_constant_table(ci);
                return !out->empty();
            }
            return false;
        }
        default:
            return false;
        }
    } catch (...) {
        return false;
    }
}

} // namespace easycore_ide
