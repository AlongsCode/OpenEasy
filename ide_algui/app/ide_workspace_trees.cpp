#include "ide_app.hpp"
#include <eobjparse/universal_controls.hpp>
#include "ide_core/ide_lib_discovery.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_text_utils.hpp"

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


void show_ide_hint_doc(IdeApp& app, const std::string& hint_utf8, core::HintTableDoc doc,
                       bool activate_tab, bool update_status) {
    show_ide_hint(app, hint_utf8, activate_tab, update_status);
    if (!doc.empty()) {
        app.hint_doc = doc;
        hint_table_set_doc(app, hint_utf8, app.hint_doc);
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

    auto match_entry = [](const std::string& q, std::string_view name,
                          std::string_view eng, std::string_view exp) -> bool {
        if (q.empty()) return true;
        if (CheckedListModel::contains_icase(std::string(name), q) ||
            CheckedListModel::contains_icase(std::string(eng), q) ||
            CheckedListModel::contains_icase(std::string(exp), q)) {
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
        for (const auto& cmd : app.sdk_meta.commands()) {
            if (cmd.library_slot != slot) continue;
            ++total_cmds;
            if (cmd.hidden || cmd.category <= 0 || static_cast<size_t>(cmd.category) > li.categories.size()) {
                continue;
            }
            if (!match_entry(raw_q, cmd.name, cmd.english, cmd.explain)) continue;
            by_cat[static_cast<size_t>(cmd.category - 1)].push_back(&cmd);
            ++matched_cmds;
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
        for (const auto& t : app.sdk_meta.types()) {
            if (t.library_slot != slot) continue;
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

        // 3) 库常量
        std::vector<const core::SdkConstMeta*> matched_consts;
        int32_t total_consts = 0;
        for (const auto& c : app.sdk_meta.constants()) {
            if (c.library_slot != slot) continue;
            ++total_consts;
            if (c.name.empty()) continue;
            if (!match_entry(q_const, c.name, c.english, c.explain)) continue;
            matched_consts.push_back(&c);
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
                    } else {
                        ticon = guess_extra_unit_icon(tm.name);
                        for (const auto& c : kComponents) {
                            if (tm.name == c.name) { ticon = c.icon; break; }
                        }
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
        bind_tree_model(app.lib_tree, app.lib_model, app, expand_all);
        if (!expand_all) {
            const size_t max_auto_expand = (expand_roots.size() <= 3u) ? expand_roots.size() : 1u;
            for (size_t i = 0; i < max_auto_expand; ++i) {
                algui_tree_expand(app.lib_tree, expand_roots[i], 1);
            }
        }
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
        const std::string resolved = core::resolve_module_reference_path(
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
    entry.runtime_kind = sum.runtime_kind;
    app.ec_status_cache[resolved_path] = entry;
    return entry;
}

void populate_program_tree(IdeApp& app) {
    refresh_module_symbols(app);
    app.prog_model.nodes.clear();
    auto rebind_prog_tree = [&]() {
        if (!app.prog_tree) return;
        app.prog_tree_binding = true;
        bind_tree_model(app.prog_tree, app.prog_model, app);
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
        const auto pic_res = core::list_binary_resources(raw, edk::ids::ResourceKind::Picture);
        const auto snd_res = core::list_binary_resources(raw, edk::ids::ResourceKind::Sound);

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
            const std::string lbl = "图片资源: " + (pic.name.empty() ? "未命名图片" : pic.name) +
                                    " (" + std::to_string(pic.data.size()) + "B)";
            const std::string rk = "res:pic:" + std::to_string(pic.id);
            app.prog_model.add(parent_id, lbl.c_str(), CompIcon::ProgResPic, -1, rk.c_str(),
                               -1, "", "", TreeNodeKind::PicResource, -1, pic.id);
        };
        auto add_snd_node = [&](int32_t parent_id, size_t si) {
            const auto& snd = snd_res[si];
            const std::string lbl = "声音资源: " + (snd.name.empty() ? "未命名声音" : snd.name) +
                                    " (" + std::to_string(snd.data.size()) + "B)";
            const std::string rk = "res:snd:" + std::to_string(snd.id);
            app.prog_model.add(parent_id, lbl.c_str(), CompIcon::ProgResSnd, -1, rk.c_str(),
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
        app.prog_model.add(r_data,
            ("自定义数据类型 (" + std::to_string(visible_dt_count) + ")").c_str(),
            CompIcon::ProgDataType, -1, "code:datatypes");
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

        // TODO: 外部文件记录表（eobjparse auxInfo3.relatedExternalFiles 已能读写，树上还没挂节点，原版有添加/删除/打开外部文件）
        const auto& mods = raw.moduleRecords.modules;
        const std::string mod_hdr = "模块引用表 (" + std::to_string(mods.size()) + ")";
        // TODO: 双击模块直接在主工程里打开源码，改完回存 .ec（打开/保存 .ec 都有了，就差串起来）
        const int32_t r_mod = app.prog_model.add(r_data, mod_hdr.c_str(), CompIcon::ProgModGroup, -1, "dialog:module_manager");
        for (size_t mi = 0; mi < mods.size(); ++mi) {
            const auto& m = mods[mi];
            const std::string resolved = core::resolve_module_reference_path(
                m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
            std::string ml = m.name.empty() ? ("模块" + std::to_string(mi + 1)) : m.name;
            if (resolved.empty()) {
                ml += " [缺失]";
            } else {
                const std::string pw = core::lookup_module_password(app.project_doc, m.path, m.name);
                const auto st = probe_ec_module_status_cached(app, resolved, pw);
                if (st.loaded && st.runtime_kind == core::EcRuntimeKind::Legacy &&
                    !st.was_encrypted && !st.protected_module) {
                    ml += " [旧版模块]";
                } else if (st.runtime_kind == core::EcRuntimeKind::Legacy &&
                           (st.was_encrypted || st.protected_module || st.needs_password || st.wrong_password)) {
                    ml += " [加密旧版]";
                } else if (st.needs_password || st.wrong_password) {
                    ml += " [已加密]";
                }
            }
            const int32_t mod_node_id = app.prog_model.add(
                r_mod, ml.c_str(), CompIcon::ProgModItem, -1, "dialog:module_manager",
                -1, "", "", TreeNodeKind::ModuleRef, -1, 0, static_cast<int32_t>(mi));
            if (!resolved.empty()) {
                app.prog_model.nodes[static_cast<size_t>(mod_node_id)].lib_path = resolved;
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

} // namespace easycore_ide
