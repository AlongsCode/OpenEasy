#include "libview_ui_paint_common.hpp"

#include <algui/algui_animation.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace libview::ui::detail {

std::string to_lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

bool contains_ci(std::string_view haystack, std::string_view needle_lower) {
    if (needle_lower.empty()) return true;
    if (haystack.empty()) return false;
    return to_lower_ascii(haystack).find(needle_lower) != std::string::npos;
}

} // namespace libview::ui::detail

namespace libview::ui {
using namespace detail;

const TreeNode* LibViewApp::find_selected_node() const noexcept {
    for (const auto& n : tree_nodes) {
        if (n.key == selected_key) return &n;
    }
    return tree_nodes.empty() ? nullptr : &tree_nodes.front();
}

int32_t LibViewApp::find_tree_row_by_key(std::string_view key) const noexcept {
    for (int32_t i = 0; i < static_cast<int32_t>(tree_nodes.size()); ++i) {
        if (tree_nodes[static_cast<size_t>(i)].key == key) return i;
    }
    return -1;
}

void LibViewApp::rebuild_tree() {
    tree_nodes.clear();
    tree_match_leaves = 0;
    const std::string q = to_lower_ascii(tree_query);
    const bool searching = !q.empty();

    auto is_exp = [&](const std::string& key) -> bool {
        return searching || expanded_keys.count(key) > 0;
    };

    auto sync_chevron = [&](const std::string& key, bool exp) {
        auto it = chevron_springs.find(key);
        if (it == chevron_springs.end()) {
            alg_spring sp{};
            alg_spring_init(&sp, exp ? 1.0f : 0.0f, 0.30f, 0.78f);
            chevron_springs.emplace(key, sp);
        } else {
            alg_spring_set_target(&it->second, exp ? 1.0f : 0.0f);
        }
    };

    if (doc_mode == DocMode::SupportLib && has_lib) {
        // 1. 支持库信息
        tree_nodes.push_back(TreeNode{
            "lib:info", "", TreeNodeKind::LibInfo, "支持库信息", "", 0, -1, -1, false, false, 0
        });

        // 2. 支持库命令 (grouped by category)
        std::vector<std::pair<int32_t, std::vector<int32_t>>> matched_cats;
        int32_t total_matched_cmds = 0;
        for (int32_t ci = 0; ci < static_cast<int32_t>(cmd_categories.size()); ++ci) {
            std::vector<int32_t> hits;
            const bool cat_hit = searching && contains_ci(cmd_categories[static_cast<size_t>(ci)], q);
            for (int32_t idx : cmd_cat_items[static_cast<size_t>(ci)]) {
                const auto& c = lib.meta.commands[static_cast<size_t>(idx)];
                if (!searching || cat_hit || contains_ci(c.name, q) ||
                    contains_ci(c.english, q) || contains_ci(c.symbol, q) ||
                    contains_ci(c.explain, q)) {
                    hits.push_back(idx);
                }
            }
            if (!hits.empty()) {
                total_matched_cmds += static_cast<int32_t>(hits.size());
                matched_cats.emplace_back(ci, std::move(hits));
            }
        }
        if (!searching || total_matched_cmds > 0) {
            const bool exp_root = is_exp("lib:cmds") && !matched_cats.empty();
            sync_chevron("lib:cmds", exp_root);
            tree_nodes.push_back(TreeNode{
                "lib:cmds", "", TreeNodeKind::LibCmdGroup, "支持库命令",
                std::to_string(total_matched_cmds), 0, -1, -1, !matched_cats.empty(), exp_root, 0
            });
            if (exp_root) {
                for (const auto& [ci, items] : matched_cats) {
                    const std::string ckey = "lib:cat:" + std::to_string(ci);
                    const bool exp_cat = is_exp(ckey);
                    sync_chevron(ckey, exp_cat);
                    tree_nodes.push_back(TreeNode{
                        ckey, "lib:cmds", TreeNodeKind::LibCmdCategory,
                        cmd_categories[static_cast<size_t>(ci)],
                        std::to_string(items.size()), 1, ci, -1, true, exp_cat, 2
                    });
                    if (exp_cat) {
                        for (int32_t idx : items) {
                            const auto& c = lib.meta.commands[static_cast<size_t>(idx)];
                            const std::string ret_s = decode_data_type_name(c.return_type, &lib.meta);
                            tree_nodes.push_back(TreeNode{
                                "lib:cmd:" + std::to_string(idx), ckey, TreeNodeKind::LibCmdItem,
                                c.name, ret_s == "无返回值" ? "" : ret_s,
                                2, idx, -1, false, false, 0
                            });
                            ++tree_match_leaves;
                        }
                    }
                }
            }
        }

        // 3. 数据类型与组件
        std::vector<int32_t> matched_types;
        for (int32_t i = 0; i < static_cast<int32_t>(lib.meta.types.size()); ++i) {
            const auto& t = lib.meta.types[static_cast<size_t>(i)];
            bool hit = !searching || contains_ci(t.name, q) || contains_ci(t.english, q) ||
                       contains_ci(t.explain, q);
            if (!hit && searching) {
                for (const auto& pr : t.properties) {
                    if (contains_ci(pr.name, q)) { hit = true; break; }
                }
            }
            if (!hit && searching) {
                for (const auto& ev : t.events) {
                    if (contains_ci(ev.name, q)) { hit = true; break; }
                }
            }
            if (hit) matched_types.push_back(i);
        }
        if (!searching || !matched_types.empty()) {
            const bool exp_t = is_exp("lib:types") && !matched_types.empty();
            sync_chevron("lib:types", exp_t);
            tree_nodes.push_back(TreeNode{
                "lib:types", "", TreeNodeKind::LibTypeGroup, "数据类型与组件",
                std::to_string(matched_types.size()), 0, -1, -1, !matched_types.empty(), exp_t, 4
            });
            if (exp_t) {
                for (int32_t ti : matched_types) {
                    const auto& t = lib.meta.types[static_cast<size_t>(ti)];
                    const std::string tkey = "lib:type:" + std::to_string(ti);
                    const bool has_methods = !t.method_cmd_ids.empty();
                    const bool exp_methods = has_methods && expanded_keys.count(tkey) > 0;
                    if (has_methods) sync_chevron(tkey, exp_methods);
                    const bool is_unit = (t.state & edk::abi::Raw(edk::abi::DataTypeState::WindowUnit)) != 0 ||
                                         (t.state & edk::abi::Raw(edk::abi::DataTypeState::UniversalUnit)) != 0;
                    const bool is_enum = (t.state & edk::abi::Raw(edk::abi::DataTypeState::Enum)) != 0;
                    const std::string badge = is_unit ? "组件" : (is_enum ? "枚举" : (has_methods ? std::to_string(t.method_cmd_ids.size()) : ""));
                    tree_nodes.push_back(TreeNode{
                        tkey, "lib:types", TreeNodeKind::LibTypeItem,
                        t.name, badge, 1, ti, -1, has_methods, exp_methods, 4
                    });
                    ++tree_match_leaves;
                    if (exp_methods) {
                        for (int32_t cid : t.method_cmd_ids) {
                            if (cid < 0 || static_cast<size_t>(cid) >= lib.meta.commands.size()) continue;
                            const auto& mc = lib.meta.commands[static_cast<size_t>(cid)];
                            tree_nodes.push_back(TreeNode{
                                "lib:cmd:" + std::to_string(cid), tkey, TreeNodeKind::LibCmdItem,
                                mc.name, "", 2, cid, -1, false, false, 2
                            });
                        }
                    }
                }
            }
        }

        // 4. 支持库常量
        std::vector<int32_t> matched_consts;
        for (int32_t i = 0; i < static_cast<int32_t>(lib.meta.constants.size()); ++i) {
            const auto& k = lib.meta.constants[static_cast<size_t>(i)];
            if (!searching || contains_ci(k.name, q) || contains_ci(k.english, q) ||
                contains_ci(k.explain, q) || contains_ci(k.text_value, q)) {
                matched_consts.push_back(i);
            }
        }
        if ((!searching && !lib.meta.constants.empty()) || !matched_consts.empty()) {
            const bool exp_c = is_exp("lib:consts") && !matched_consts.empty();
            sync_chevron("lib:consts", exp_c);
            tree_nodes.push_back(TreeNode{
                "lib:consts", "", TreeNodeKind::LibConstGroup, "支持库常量",
                std::to_string(matched_consts.size()), 0, -1, -1, !matched_consts.empty(), exp_c, 3
            });
            if (exp_c) {
                for (int32_t ci : matched_consts) {
                    const auto& k = lib.meta.constants[static_cast<size_t>(ci)];
                    tree_nodes.push_back(TreeNode{
                        "lib:const:" + std::to_string(ci), "lib:consts", TreeNodeKind::LibConstItem,
                        k.name, "", 1, ci, -1, false, false, 3
                    });
                    ++tree_match_leaves;
                }
            }
        }

        // 5. 依赖与导入表 (PE/ELF DLL & SO imports + exports + declared depend_files)
        std::vector<std::pair<int32_t, std::vector<int32_t>>> matched_bins;
        for (int32_t bi = 0; bi < static_cast<int32_t>(lib.binary_deps.size()); ++bi) {
            const auto& b = lib.binary_deps[static_cast<size_t>(bi)];
            const bool bin_hit = !searching || contains_ci(b.target_label, q) || contains_ci(b.filename, q);
            std::vector<int32_t> ihits;
            for (int32_t ii = 0; ii < static_cast<int32_t>(b.imports.size()); ++ii) {
                const auto& il = b.imports[static_cast<size_t>(ii)];
                bool hit = bin_hit || contains_ci(il.name, q);
                if (!hit && searching) {
                    for (const auto& fn : il.functions) {
                        if (contains_ci(fn.name, q)) { hit = true; break; }
                    }
                }
                if (hit) ihits.push_back(ii);
            }
            if (bin_hit || !ihits.empty()) {
                matched_bins.emplace_back(bi, std::move(ihits));
            }
        }
        const bool has_any_deps = !lib.binary_deps.empty() || !lib.meta.depend_files.empty() ||
                                  !lib.meta.static_link.dependent_libs.empty();
        if ((!searching && has_any_deps) || (searching && !matched_bins.empty())) {
            const bool exp_d = is_exp("lib:deps") && !matched_bins.empty();
            sync_chevron("lib:deps", exp_d);
            tree_nodes.push_back(TreeNode{
                "lib:deps", "", TreeNodeKind::LibDepsGroup, "依赖与导入表",
                !lib.binary_deps.empty() ? std::to_string(lib.binary_deps.size()) : "",
                0, -1, -1, !matched_bins.empty(), exp_d, 5
            });
            if (exp_d) {
                for (const auto& [bi, ihits] : matched_bins) {
                    const auto& b = lib.binary_deps[static_cast<size_t>(bi)];
                    const std::string bkey = "lib:bin:" + std::to_string(bi);
                    const bool exp_b = is_exp(bkey) && (!ihits.empty() || !b.exports.empty());
                    sync_chevron(bkey, exp_b);
                    tree_nodes.push_back(TreeNode{
                        bkey, "lib:deps", TreeNodeKind::LibBinaryBranch,
                        b.target_label, std::to_string(b.imports.size()),
                        1, bi, -1, (!ihits.empty() || !b.exports.empty()), exp_b, 2
                    });
                    if (exp_b) {
                        for (int32_t ii : ihits) {
                            const auto& il = b.imports[static_cast<size_t>(ii)];
                            tree_nodes.push_back(TreeNode{
                                "lib:binimp:" + std::to_string(bi) + ":" + std::to_string(ii),
                                bkey, TreeNodeKind::LibBinaryImportLib,
                                il.name, il.functions.empty() ? "SO" : std::to_string(il.functions.size()),
                                2, bi, ii, false, false, 5
                            });
                            ++tree_match_leaves;
                        }
                        if (!b.exports.empty() && !searching) {
                            tree_nodes.push_back(TreeNode{
                                "lib:binexp:" + std::to_string(bi), bkey, TreeNodeKind::LibBinaryExports,
                                "导出符号表", std::to_string(b.exports.size()),
                                2, bi, -1, false, false, 1
                            });
                        }
                    }
                }
            }
        }

        // 6. 扩展与元数据 JSON
        if (!searching) {
            const int32_t ext_n = static_cast<int32_t>(
                lib.meta.ide_contributes.insert_items.size() +
                lib.meta.ide_contributes.tools.size() +
                lib.meta.ide_contributes.custom_editors.size() +
                lib.meta.attr_schemas.size());
            tree_nodes.push_back(TreeNode{
                "lib:ext", "", TreeNodeKind::LibExtJson, "扩展与元数据 JSON",
                ext_n > 0 ? std::to_string(ext_n) : "", 0, -1, -1, false, false, 1
            });
        }
    } else if (doc_mode == DocMode::EcModule && has_ec) {
        // 1. 模块信息
        tree_nodes.push_back(TreeNode{
            "ec:info", "", TreeNodeKind::EcInfo, "模块信息", "", 0, -1, -1, false, false, 1
        });

        // 2. 依赖项总览 (支持库 + 外部 DLL/SO + 嵌套模块)
        if (!searching) {
            const int32_t dep_cnt = static_cast<int32_t>(ec_mod.required_libs.size() + ec_dll_groups.size());
            tree_nodes.push_back(TreeNode{
                "ec:deps", "", TreeNodeKind::EcDepsOverview, "依赖项总览",
                dep_cnt > 0 ? std::to_string(dep_cnt) : "", 0, -1, -1, false, false, 2
            });
        }

        // 3. 类模块
        std::vector<std::pair<int32_t, std::vector<int32_t>>> matched_classes;
        for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.types_and_classes.size()); ++i) {
            const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(i)];
            if (tc.kind != EcTypeOrClass::Kind::Class) continue;
            if (ec_public_only && !tc.is_public) continue;
            const bool class_hit = !searching || contains_ci(tc.name, q) || contains_ci(tc.remark, q);
            std::vector<int32_t> mhits;
            for (int32_t sid : tc.method_indices) {
                if (sid < 0 || static_cast<size_t>(sid) >= ec_mod.subroutines.size()) continue;
                const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
                if (ec_public_only && !sub.is_public) continue;
                if (!searching || class_hit || contains_ci(sub.name, q) || contains_ci(sub.remark, q)) {
                    mhits.push_back(sid);
                }
            }
            if (class_hit || !mhits.empty()) {
                matched_classes.emplace_back(i, std::move(mhits));
            }
        }
        if (!matched_classes.empty()) {
            const bool exp_cls = is_exp("ec:classes");
            sync_chevron("ec:classes", exp_cls);
            tree_nodes.push_back(TreeNode{
                "ec:classes", "", TreeNodeKind::EcClassGroup, "类模块",
                std::to_string(matched_classes.size()), 0, -1, -1, true, exp_cls, 4
            });
            if (exp_cls) {
                for (const auto& [ti, mhits] : matched_classes) {
                    const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
                    const std::string tkey = "ec:type:" + std::to_string(ti);
                    const bool has_m = !mhits.empty();
                    const bool exp_m = has_m && (searching ? (!contains_ci(tc.name, q) && !mhits.empty()) : expanded_keys.count(tkey) > 0);
                    if (has_m) sync_chevron(tkey, exp_m);
                    tree_nodes.push_back(TreeNode{
                        tkey, "ec:classes", TreeNodeKind::EcTypeItem,
                        tc.name, has_m ? std::to_string(mhits.size()) : "",
                        1, ti, -1, has_m, exp_m, 4
                    });
                    ++tree_match_leaves;
                    if (exp_m) {
                        for (int32_t sid : mhits) {
                            const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
                            tree_nodes.push_back(TreeNode{
                                "ec:sub:" + std::to_string(sid), tkey, TreeNodeKind::EcSubItem,
                                sub.name, sub.return_type == "无返回值" ? "" : sub.return_type,
                                2, sid, -1, false, false, 1
                            });
                            ++tree_match_leaves;
                        }
                    }
                }
            }
        }

        // 4. 公开子程序 (grouped by assembly_name)
        std::vector<std::pair<int32_t, std::vector<int32_t>>> matched_asms;
        int32_t total_subs = 0;
        for (int32_t ai = 0; ai < static_cast<int32_t>(ec_assemblies.size()); ++ai) {
            const auto& ag = ec_assemblies[static_cast<size_t>(ai)];
            const bool asm_hit = searching && contains_ci(ag.name, q);
            std::vector<int32_t> hits;
            for (int32_t sid : ag.sub_indices) {
                const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
                if (ec_public_only && !sub.is_public) continue;
                if (!searching || asm_hit || contains_ci(sub.name, q) ||
                    contains_ci(sub.remark, q) || contains_ci(sub.signature, q)) {
                    hits.push_back(sid);
                }
            }
            if (!hits.empty()) {
                total_subs += static_cast<int32_t>(hits.size());
                matched_asms.emplace_back(ai, std::move(hits));
            }
        }
        if (!searching || total_subs > 0) {
            const bool exp_s = is_exp("ec:subs") && !matched_asms.empty();
            sync_chevron("ec:subs", exp_s);
            tree_nodes.push_back(TreeNode{
                "ec:subs", "", TreeNodeKind::EcSubGroup,
                ec_public_only ? "公开子程序" : "全部子程序",
                std::to_string(total_subs), 0, -1, -1, !matched_asms.empty(), exp_s, 1
            });
            if (exp_s) {
                for (const auto& [ai, hits] : matched_asms) {
                    const std::string akey = "ec:asm:" + std::to_string(ai);
                    const bool exp_a = is_exp(akey);
                    sync_chevron(akey, exp_a);
                    tree_nodes.push_back(TreeNode{
                        akey, "ec:subs", TreeNodeKind::EcAssemblyBranch,
                        ec_assemblies[static_cast<size_t>(ai)].name,
                        std::to_string(hits.size()), 1, ai, -1, true, exp_a, 2
                    });
                    if (exp_a) {
                        for (int32_t sid : hits) {
                            const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
                            tree_nodes.push_back(TreeNode{
                                "ec:sub:" + std::to_string(sid), akey, TreeNodeKind::EcSubItem,
                                sub.name, sub.return_type == "无返回值" ? "" : sub.return_type,
                                2, sid, -1, false, false, 1
                            });
                            ++tree_match_leaves;
                        }
                    }
                }
            }
        }

        // 5. 自定义数据类型与窗口
        std::vector<int32_t> matched_dts;
        for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.types_and_classes.size()); ++i) {
            const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(i)];
            if (tc.kind == EcTypeOrClass::Kind::Class) continue;
            if (ec_public_only && tc.kind == EcTypeOrClass::Kind::DataType && !tc.is_public) continue;
            if (!searching || contains_ci(tc.name, q) || contains_ci(tc.remark, q)) {
                matched_dts.push_back(i);
            }
        }
        if (!matched_dts.empty()) {
            const bool exp_dt = is_exp("ec:datatypes");
            sync_chevron("ec:datatypes", exp_dt);
            tree_nodes.push_back(TreeNode{
                "ec:datatypes", "", TreeNodeKind::EcDatatypeGroup, "自定义数据类型",
                std::to_string(matched_dts.size()), 0, -1, -1, true, exp_dt, 2
            });
            if (exp_dt) {
                for (int32_t ti : matched_dts) {
                    const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
                    tree_nodes.push_back(TreeNode{
                        "ec:type:" + std::to_string(ti), "ec:datatypes", TreeNodeKind::EcTypeItem,
                        tc.name, tc.kind == EcTypeOrClass::Kind::Form ? "窗口" : std::to_string(tc.members.size()),
                        1, ti, -1, false, false, 2
                    });
                    ++tree_match_leaves;
                }
            }
        }

        // 6. 导入 DLL 与函数 (grouped by DLL library filename!)
        std::vector<std::pair<int32_t, std::vector<int32_t>>> matched_dlls;
        int32_t total_dll_fns = 0;
        for (int32_t gi = 0; gi < static_cast<int32_t>(ec_dll_groups.size()); ++gi) {
            const auto& dg = ec_dll_groups[static_cast<size_t>(gi)];
            const bool lib_hit = searching && contains_ci(dg.dll_name, q);
            std::vector<int32_t> hits;
            for (int32_t idx : dg.item_indices) {
                const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(idx)];
                if (ec_public_only && !it.is_public) continue;
                if (!searching || lib_hit || contains_ci(it.name, q) || contains_ci(it.dll_api, q) ||
                    contains_ci(it.remark, q)) {
                    hits.push_back(idx);
                }
            }
            if (!hits.empty()) {
                total_dll_fns += static_cast<int32_t>(hits.size());
                matched_dlls.emplace_back(gi, std::move(hits));
            }
        }
        if (!matched_dlls.empty()) {
            const bool exp_d = is_exp("ec:dlls");
            sync_chevron("ec:dlls", exp_d);
            tree_nodes.push_back(TreeNode{
                "ec:dlls", "", TreeNodeKind::EcDllGroup, "导入 DLL 与函数",
                std::to_string(total_dll_fns), 0, -1, -1, true, exp_d, 5
            });
            if (exp_d) {
                for (const auto& [gi, hits] : matched_dlls) {
                    const std::string dkey = "ec:dll:" + std::to_string(gi);
                    const bool exp_g = is_exp(dkey);
                    sync_chevron(dkey, exp_g);
                    tree_nodes.push_back(TreeNode{
                        dkey, "ec:dlls", TreeNodeKind::EcDllLibBranch,
                        ec_dll_groups[static_cast<size_t>(gi)].dll_name,
                        std::to_string(hits.size()), 1, gi, -1, true, exp_g, 5
                    });
                    if (exp_g) {
                        for (int32_t idx : hits) {
                            const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(idx)];
                            tree_nodes.push_back(TreeNode{
                                "ec:const:" + std::to_string(idx), dkey, TreeNodeKind::EcConstItem,
                                it.name, it.dll_api, 2, idx, -1, false, false, 5
                            });
                            ++tree_match_leaves;
                        }
                    }
                }
            }
        }

        // 7-9. 常量 / 全局变量 / 资源
        auto add_const_group = [&](const char* key, TreeNodeKind gkind, const char* title,
                                   uint8_t accent, auto pred) {
            std::vector<int32_t> hits;
            for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.consts_and_dlls.size()); ++i) {
                const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(i)];
                if (!pred(it)) continue;
                if (ec_public_only && !it.is_public &&
                    it.kind != EcConstantItem::Kind::Picture && it.kind != EcConstantItem::Kind::Sound) {
                    continue;
                }
                if (!searching || contains_ci(it.name, q) || contains_ci(it.value_or_sig, q) ||
                    contains_ci(it.remark, q)) {
                    hits.push_back(i);
                }
            }
            if (hits.empty()) return;
            const bool exp = is_exp(key);
            sync_chevron(key, exp);
            tree_nodes.push_back(TreeNode{
                key, "", gkind, title, std::to_string(hits.size()), 0, -1, -1, true, exp, accent
            });
            if (exp) {
                for (int32_t idx : hits) {
                    const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(idx)];
                    tree_nodes.push_back(TreeNode{
                        "ec:const:" + std::to_string(idx), key, TreeNodeKind::EcConstItem,
                        it.name, it.type_label, 1, idx, -1, false, false, accent
                    });
                    ++tree_match_leaves;
                }
            }
        };

        add_const_group("ec:consts", TreeNodeKind::EcConstGroup, "常量", 3,
                        [](const EcConstantItem& it) { return it.kind == EcConstantItem::Kind::Constant; });
        add_const_group("ec:globals", TreeNodeKind::EcGlobalGroup, "全局变量", 0,
                        [](const EcConstantItem& it) { return it.kind == EcConstantItem::Kind::Global; });
        add_const_group("ec:res", TreeNodeKind::EcResourceGroup, "图片与声音资源", 4,
                        [](const EcConstantItem& it) {
                            return it.kind == EcConstantItem::Kind::Picture || it.kind == EcConstantItem::Kind::Sound;
                        });

        // 10. 归档段与 JSON
        if (!searching) {
            tree_nodes.push_back(TreeNode{
                "ec:sections", "", TreeNodeKind::EcSectionsJson, "归档段与 JSON",
                std::to_string(ec_mod.sections.size()), 0, -1, -1, false, false, 0
            });
        }
    } else if (doc_mode == DocMode::BinaryFile && has_bin) {
        tree_nodes.push_back(TreeNode{
            "bin:info", "", TreeNodeKind::BinOverview, "二进制信息与依赖", "", 0, -1, -1, false, false, 2
        });
        for (int32_t i = 0; i < static_cast<int32_t>(bin_file.imports.size()); ++i) {
            const auto& il = bin_file.imports[static_cast<size_t>(i)];
            bool hit = !searching || contains_ci(il.name, q);
            if (!hit && searching) {
                for (const auto& fn : il.functions) {
                    if (contains_ci(fn.name, q)) { hit = true; break; }
                }
            }
            if (!hit) continue;
            tree_nodes.push_back(TreeNode{
                "bin:imp:" + std::to_string(i), "bin:info", TreeNodeKind::BinImportLib,
                il.name, il.functions.empty() ? "SO" : std::to_string(il.functions.size()),
                0, i, -1, false, false, 5
            });
            ++tree_match_leaves;
        }
        if (!bin_file.exports.empty() && !searching) {
            tree_nodes.push_back(TreeNode{
                "bin:exports", "", TreeNodeKind::BinExports, "导出符号表",
                std::to_string(bin_file.exports.size()), 0, -1, -1, false, false, 1
            });
        }
    }

    const float total_h = static_cast<float>(tree_nodes.size()) * kTreeRowH + 12.0f;
    tree_max_scroll = std::max(0.0f, total_h - std::max(1.0f, tree_list_rect.h));
    if (tree_scroll.target > tree_max_scroll) {
        alg_spring_set_target(&tree_scroll, tree_max_scroll);
    }

    const int32_t sel_row = find_tree_row_by_key(selected_key);
    if (sel_row >= 0) {
        const float ty = static_cast<float>(sel_row) * kTreeRowH;
        if (!tree_sel_initialized) {
            alg_spring_snap(&tree_sel_y, ty);
            tree_sel_initialized = true;
        } else {
            alg_spring_set_target(&tree_sel_y, ty);
        }
    }
}

void LibViewApp::scroll_tree_row_into_view(int32_t row) {
    if (row < 0 || tree_list_rect.h <= 10.0f) return;
    const float row_top = static_cast<float>(row) * kTreeRowH;
    const float row_bot = row_top + kTreeRowH;
    const float cur = tree_scroll.target;
    if (row_top < cur + 6.0f) {
        alg_spring_set_target(&tree_scroll, clampf(row_top - 6.0f, 0.0f, tree_max_scroll));
        wake_animation();
    } else if (row_bot > cur + tree_list_rect.h - 8.0f) {
        alg_spring_set_target(&tree_scroll, clampf(row_bot - tree_list_rect.h + 8.0f, 0.0f, tree_max_scroll));
        wake_animation();
    }
}

void LibViewApp::select_tree_key(const std::string& key, bool push_history, bool ensure_visible) {
    if (key.empty()) return;
    if (push_history && !selected_key.empty() && selected_key != key) {
        nav_history.push_back(selected_key);
        if (nav_history.size() > 32) nav_history.erase(nav_history.begin());
    }

    if (ensure_visible && find_tree_row_by_key(key) < 0) {
        if (key.rfind("lib:cmd:", 0) == 0) {
            expanded_keys.insert("lib:cmds");
            const int32_t cid = std::atoi(key.c_str() + 8);
            for (int32_t ci = 0; ci < static_cast<int32_t>(cmd_cat_items.size()); ++ci) {
                const auto& v = cmd_cat_items[static_cast<size_t>(ci)];
                if (std::find(v.begin(), v.end(), cid) != v.end()) {
                    expanded_keys.insert("lib:cat:" + std::to_string(ci));
                    break;
                }
            }
            rebuild_tree();
        } else if (key.rfind("lib:cat:", 0) == 0) {
            expanded_keys.insert("lib:cmds");
            rebuild_tree();
        } else if (key.rfind("lib:type:", 0) == 0) {
            expanded_keys.insert("lib:types");
            rebuild_tree();
        } else if (key.rfind("lib:const:", 0) == 0) {
            expanded_keys.insert("lib:consts");
            rebuild_tree();
        } else if (key.rfind("lib:bin:", 0) == 0) {
            expanded_keys.insert("lib:deps");
            rebuild_tree();
        } else if (key.rfind("lib:binimp:", 0) == 0 || key.rfind("lib:binexp:", 0) == 0) {
            expanded_keys.insert("lib:deps");
            const int32_t bi = std::atoi(key.c_str() + 11);
            expanded_keys.insert("lib:bin:" + std::to_string(bi));
            rebuild_tree();
        } else if (key.rfind("ec:sub:", 0) == 0) {
            const int32_t sid = std::atoi(key.c_str() + 7);
            if (sid >= 0 && static_cast<size_t>(sid) < ec_mod.subroutines.size()) {
                const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
                if (!sub.is_public && ec_public_only) ec_public_only = false;
                if (sub.is_class_method) {
                    expanded_keys.insert("ec:classes");
                    for (int32_t ti = 0; ti < static_cast<int32_t>(ec_mod.types_and_classes.size()); ++ti) {
                        const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
                        if (std::find(tc.method_indices.begin(), tc.method_indices.end(), sid) != tc.method_indices.end()) {
                            expanded_keys.insert("ec:type:" + std::to_string(ti));
                            break;
                        }
                    }
                } else {
                    expanded_keys.insert("ec:subs");
                    for (int32_t ai = 0; ai < static_cast<int32_t>(ec_assemblies.size()); ++ai) {
                        const auto& v = ec_assemblies[static_cast<size_t>(ai)].sub_indices;
                        if (std::find(v.begin(), v.end(), sid) != v.end()) {
                            expanded_keys.insert("ec:asm:" + std::to_string(ai));
                            break;
                        }
                    }
                }
            }
            rebuild_tree();
        } else if (key.rfind("ec:asm:", 0) == 0) {
            expanded_keys.insert("ec:subs");
            rebuild_tree();
        } else if (key.rfind("ec:dll:", 0) == 0) {
            expanded_keys.insert("ec:dlls");
            rebuild_tree();
        } else if (key.rfind("ec:type:", 0) == 0) {
            const int32_t ti = std::atoi(key.c_str() + 8);
            if (ti >= 0 && static_cast<size_t>(ti) < ec_mod.types_and_classes.size()) {
                const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
                if (!tc.is_public && ec_public_only) ec_public_only = false;
                expanded_keys.insert(tc.kind == EcTypeOrClass::Kind::Class ? "ec:classes" : "ec:datatypes");
            }
            rebuild_tree();
        } else if (key.rfind("ec:const:", 0) == 0) {
            const int32_t ci = std::atoi(key.c_str() + 9);
            if (ci >= 0 && static_cast<size_t>(ci) < ec_mod.consts_and_dlls.size()) {
                const auto& item = ec_mod.consts_and_dlls[static_cast<size_t>(ci)];
                if (!item.is_public && ec_public_only) ec_public_only = false;
                if (item.kind == EcConstantItem::Kind::Constant) expanded_keys.insert("ec:consts");
                else if (item.kind == EcConstantItem::Kind::Global) expanded_keys.insert("ec:globals");
                else if (item.kind == EcConstantItem::Kind::DllCommand) {
                    expanded_keys.insert("ec:dlls");
                    for (int32_t gi = 0; gi < static_cast<int32_t>(ec_dll_groups.size()); ++gi) {
                        const auto& v = ec_dll_groups[static_cast<size_t>(gi)].item_indices;
                        if (std::find(v.begin(), v.end(), ci) != v.end()) {
                            expanded_keys.insert("ec:dll:" + std::to_string(gi));
                            break;
                        }
                    }
                } else {
                    expanded_keys.insert("ec:res");
                }
            }
            rebuild_tree();
        }
    }

    selected_key = key;

    if (key.rfind("lib:type:", 0) == 0 && has_lib) {
        const int32_t ti = std::atoi(key.c_str() + 9);
        if (ti >= 0 && static_cast<size_t>(ti) < lib.meta.types.size()) {
            const auto& tm = lib.meta.types[static_cast<size_t>(ti)];
            if (!tm.properties.empty())          type_subtab = 0;
            else if (!tm.elements.empty())       type_subtab = 1;
            else if (!tm.events.empty())         type_subtab = 2;
            else if (!tm.method_cmd_ids.empty()) type_subtab = 3;
            else                                 type_subtab = 0;
        }
    } else if (key.rfind("ec:type:", 0) == 0 && has_ec) {
        const int32_t ti = std::atoi(key.c_str() + 8);
        if (ti >= 0 && static_cast<size_t>(ti) < ec_mod.types_and_classes.size()) {
            const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
            // For classes: subtab 0 = 类方法 (default), subtab 1 = 内部成员变量.
            ec_type_subtab = (tc.kind == EcTypeOrClass::Kind::Class && tc.method_indices.empty() && !tc.members.empty())
                                 ? 1 : 0;
        }
    }

    alg_spring_snap(&detail_scroll, 0.0f);
    trigger_view_entrance();
    if (key == "lib:info" || key == "ec:info" || key == "bin:info") {
        alg_spring_snap(&ring_anim, 0.0f);
        alg_spring_set_target(&ring_anim, 1.0f);
    }

    const int32_t row = find_tree_row_by_key(selected_key);
    if (row >= 0) {
        const float ty = static_cast<float>(row) * kTreeRowH;
        if (!tree_sel_initialized) {
            alg_spring_snap(&tree_sel_y, ty);
            tree_sel_initialized = true;
        } else {
            alg_spring_set_target(&tree_sel_y, ty);
        }
        if (ensure_visible) scroll_tree_row_into_view(row);
    }
    wake_animation();
}

void LibViewApp::toggle_tree_expand(const std::string& key) {
    if (expanded_keys.count(key) > 0) {
        expanded_keys.erase(key);
    } else {
        expanded_keys.insert(key);
    }
    alg_spring_snap(&tree_expand_anim, 0.0f);
    alg_spring_set_target(&tree_expand_anim, 1.0f);
    rebuild_tree();
    wake_animation();
}

void LibViewApp::expand_or_collapse_all(bool expand) {
    expanded_keys.clear();
    if (expand) {
        if (doc_mode == DocMode::SupportLib && has_lib) {
            expanded_keys.insert("lib:cmds");
            for (int32_t ci = 0; ci < static_cast<int32_t>(cmd_categories.size()); ++ci) {
                expanded_keys.insert("lib:cat:" + std::to_string(ci));
            }
            expanded_keys.insert("lib:types");
            expanded_keys.insert("lib:consts");
            expanded_keys.insert("lib:deps");
            for (int32_t bi = 0; bi < static_cast<int32_t>(lib.binary_deps.size()); ++bi) {
                expanded_keys.insert("lib:bin:" + std::to_string(bi));
            }
        } else if (doc_mode == DocMode::EcModule && has_ec) {
            expanded_keys.insert("ec:classes");
            expanded_keys.insert("ec:subs");
            for (int32_t ai = 0; ai < static_cast<int32_t>(ec_assemblies.size()); ++ai) {
                expanded_keys.insert("ec:asm:" + std::to_string(ai));
            }
            expanded_keys.insert("ec:datatypes");
            expanded_keys.insert("ec:dlls");
            for (int32_t gi = 0; gi < static_cast<int32_t>(ec_dll_groups.size()); ++gi) {
                expanded_keys.insert("ec:dll:" + std::to_string(gi));
            }
            expanded_keys.insert("ec:consts");
            expanded_keys.insert("ec:globals");
            expanded_keys.insert("ec:res");
        }
    }
    alg_spring_snap(&tree_expand_anim, 0.0f);
    alg_spring_set_target(&tree_expand_anim, 1.0f);
    rebuild_tree();
    wake_animation();
}

void LibViewApp::set_drawer_open(bool open) {
    drawer_open = open;
    alg_spring_set_target(&drawer_anim, open ? 1.0f : 0.0f);
    if (open) {
        rebuild_drawer_filter();
    } else if (drawer_search) {
        alg_widget_set_visible(drawer_search, 0);
    }
    wake_animation();
}

} // namespace libview::ui
