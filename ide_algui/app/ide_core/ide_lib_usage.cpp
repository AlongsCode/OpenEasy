#include "ide_lib_usage.hpp"

#include "ide_text_utils.hpp"
#include "ide_universal_symbols.hpp"
#include "easy_lang/statement_compiler.hpp"
#include "edk/ids.hpp"
#include "edk/runtime_identity.hpp"
#include "eobjparse/library_identity.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/universal_controls.hpp"

#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include <yyjson/yyjson.h>
#endif

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

namespace {

constexpr unsigned kMaxExprWalkDepth = 64u;
constexpr unsigned kMaxLayoutWalkDepth = 64u;

std::optional<uint32_t> lib_slot_of_data_type(uint32_t type_id) noexcept {
    if (type_id == 0u || (type_id & edk::ids::kTypeCategoryMask) != 0u) return std::nullopt;
    const uint32_t hi = type_id >> 16u;
    const uint32_t lo = type_id & 0xFFFFu;
    if (hi == 0u || lo == 0u) return std::nullopt;
    return hi - 1u;
}

std::optional<uint32_t> lib_slot_of_const_id(uint32_t encoded_id,
                                             const SdkMetadataIndex& sdk,
                                             std::string* out_name = nullptr) {
    for (const auto& c : sdk.constants()) {
        if (c.encoded_id == encoded_id) {
            if (out_name) *out_name = c.name;
            return static_cast<uint32_t>(c.library_slot);
        }
    }
    const uint32_t hi = encoded_id >> 16u;
    const uint32_t lo = encoded_id & 0xFFFFu;
    if (lo == 0u || hi == 0u) return std::nullopt;
    if (out_name) *out_name = sdk.resolve_const_name(encoded_id);
    return lo - 1u;
}

std::string resolve_command_symbol(const SdkMetadataIndex& sdk, uint16_t lib_slot, uint32_t cmd_id) {
    std::string name = sdk.resolve_command_name(lib_slot, cmd_id);
    if (!name.empty()) return name;
    return "命令#" + std::to_string(cmd_id);
}

std::string resolve_type_symbol(const SdkMetadataIndex& sdk, uint32_t type_id) {
    std::string name = sdk.resolve_type_name(type_id);
    if (!name.empty()) return name;
    return "类型#" + std::to_string(type_id & 0xFFFFu);
}

std::string resolve_unit_symbol(const SdkMetadataIndex& sdk, uint32_t type_id,
                                std::string_view fallback_tag = {}) {
    std::string name = sdk.resolve_type_name(type_id);
    if (!name.empty()) return name;
    if (!fallback_tag.empty()) return std::string(fallback_tag);
    return "组件#" + std::to_string(type_id & 0xFFFFu);
}

struct UsageCollector {
    bool filter_slot = false;
    uint32_t target_slot = 0u;
    size_t max_hits = 0u;
    std::vector<LibraryUsageHit>* hits_out = nullptr;
    std::set<uint32_t>* slots_out = nullptr;
    std::unordered_set<std::string> dedup;

    bool full() const noexcept {
        return filter_slot && hits_out != nullptr && max_hits > 0u && hits_out->size() >= max_hits;
    }

    void record(uint32_t slot, std::string_view kind, std::string_view symbol_name,
                std::string_view location) {
        if (slots_out) slots_out->insert(slot);
        if (!hits_out) return;
        if (filter_slot && slot != target_slot) return;
        if (max_hits > 0u && hits_out->size() >= max_hits) return;

        std::string key;
        key.reserve(kind.size() + symbol_name.size() + location.size() + 4u);
        key.append(kind);
        key.push_back('\x1F');
        key.append(symbol_name);
        key.push_back('\x1F');
        key.append(location);
        if (!dedup.insert(std::move(key)).second) return;

        LibraryUsageHit hit;
        hit.kind = std::string(kind);
        hit.symbol_name = std::string(symbol_name);
        hit.location = std::string(location);
        hits_out->push_back(std::move(hit));
    }
};

void walk_argument(const eobjparse::program::Argument& arg,
                   const SdkMetadataIndex& sdk,
                   std::string_view handler_loc,
                   UsageCollector& out,
                   unsigned depth) {
    using eobjparse::program::Argument;
    namespace CallLibrary = eobjparse::program::CallLibrary;
    using eobjparse::program::Token;
    using eobjparse::program::TokenByte;

    if (depth > kMaxExprWalkDepth || out.full()) return;

    switch (arg.kind) {
        case Argument::Kind::Call:
            if (arg.library < CallLibrary::kSpecialTarget) {
                out.record(static_cast<uint32_t>(arg.library), "函数",
                           resolve_command_symbol(sdk, arg.library, arg.command), handler_loc);
            }
            break;

        case Argument::Kind::Constant:
            if (arg.token == TokenByte(Token::LibraryConstant)) {
                std::string cname;
                if (auto slot = lib_slot_of_const_id(arg.id, sdk, &cname)) {
                    if (cname.empty()) cname = "常量#" + std::to_string(arg.id >> 16u);
                    out.record(*slot, "常量", cname, handler_loc);
                }
            }
            break;

        case Argument::Kind::Member:
            if (auto slot = lib_slot_of_data_type(arg.owner)) {
                const auto* tm = sdk.find_type_by_id(arg.owner);
                const std::string tname = resolve_type_symbol(sdk, arg.owner);
                const std::string pname = sdk.resolve_property_name(arg.owner, arg.id);
                const std::string sym = pname.empty() ? tname : (tname + "." + pname);
                const std::string_view kind = (tm && tm->is_window_unit) ? "组件" : "数据类型";
                out.record(*slot, kind, sym, handler_loc);
            }
            break;

        case Argument::Kind::Other:
            if (arg.token == TokenByte(Token::SdkTypeElement)) {
                if (auto slot = lib_slot_of_data_type(arg.owner)) {
                    const auto* tm = sdk.find_type_by_id(arg.owner);
                    const std::string tname = resolve_type_symbol(sdk, arg.owner);
                    const std::string ename = sdk.resolve_property_name(arg.owner, arg.id);
                    const std::string sym = ename.empty() ? tname : (tname + "." + ename);
                    const std::string_view kind = (!tm || tm->is_enum) ? "常量" : "数据类型";
                    out.record(*slot, kind, sym, handler_loc);
                }
            }
            break;

        default:
            break;
    }

    for (const auto& r : arg.receiver) {
        walk_argument(r, sdk, handler_loc, out, depth + 1u);
        if (out.full()) return;
    }
    for (const auto& a : arg.args) {
        walk_argument(a, sdk, handler_loc, out, depth + 1u);
        if (out.full()) return;
    }
    for (const auto& acc : arg.accessors) {
        walk_argument(acc, sdk, handler_loc, out, depth + 1u);
        if (out.full()) return;
    }
}

void record_decl_type(uint32_t type_id,
                      const SdkMetadataIndex& sdk,
                      std::string_view location,
                      UsageCollector& out) {
    if (out.full()) return;
    if (auto slot = lib_slot_of_data_type(type_id)) {
        out.record(*slot, "数据类型", resolve_type_symbol(sdk, type_id), location);
    }
}

struct UniversalWidgetResolver {
    eobjparse::universal::TypeIndex primary;
    eobjparse::universal::TypeIndex fallback;

    explicit UniversalWidgetResolver(const SdkMetadataIndex& sdk) {
        for (const auto& type : sdk.types()) {
            if (!type.is_window_unit || type.hidden) continue;
            if (edk::runtime::is_universal_unit(type.state)) {
                primary.add(type.type_id, type.english, type.name);
            } else {
                fallback.add(type.type_id, type.english, type.name);
            }
        }
    }

    uint32_t resolve(std::string_view tag) const {
        if (tag.empty()) return 0u;
        if (const uint32_t id = primary.resolve(tag); id != 0u) return id;
        return fallback.resolve(tag);
    }
};

void scan_project_library_usages(const eobjparse::Project& proj,
                                 const SdkMetadataIndex& sdk,
                                 UsageCollector& out) {
    namespace CallLibrary = eobjparse::program::CallLibrary;
    using eobjparse::program::CallReferenceKind;
    using eobjparse::program::Token;
    using eobjparse::program::TokenByte;

    const auto charset = proj.Charset();

    // Build fast assembly id -> display name lookup for handler locations.
    std::unordered_map<uint32_t, std::string> asm_names;
    asm_names.reserve(proj.program.assemblies.size());
    for (const auto& a : proj.program.assemblies) {
        asm_names.emplace(a.id, a.name.empty() ? ("程序集#" + std::to_string(a.id)) : a.name);
    }

    auto format_handler_location = [&](const eobjparse::sections::Handler& h) -> std::string {
        const std::string hname = h.name.empty() ? ("子程序#" + std::to_string(h.id)) : h.name;
        if (const auto it = asm_names.find(h.assembly); it != asm_names.end() && !it->second.empty()) {
            return it->second + "." + hname;
        }
        return hname;
    };

    // Precompute O(1) symbol sets for scanning 0x40 pending-text statements (e.g. `lib::cmd`, `#lib::const`).
    const auto target_ext_os = edk::platform::from_legacy_os(project_target_os(proj));
    std::unordered_set<std::string> user_call_names;
    user_call_names.reserve(proj.program.handlers.size() + proj.program.dllCommands.size());
    for (const auto& h : proj.program.handlers) {
        if (!h.name.empty()) user_call_names.insert(to_lower_ascii(h.name));
    }
    for (const auto& d : proj.program.dllCommands) {
        if (!d.name.empty()) user_call_names.insert(to_lower_ascii(d.name));
    }
    std::unordered_set<std::string> proj_const_names;
    proj_const_names.reserve(proj.resource.constants.size());
    for (const auto& c : proj.resource.constants) {
        if (!c.name.empty()) proj_const_names.insert(to_lower_ascii(c.name));
    }
    std::unordered_set<std::string> non_lib_qualifiers;
    non_lib_qualifiers.reserve(proj.program.assemblies.size() + proj.moduleRecords.modules.size() * 2u);
    for (const auto& a : proj.program.assemblies) {
        if (!a.name.empty() && a.name != "__HIDDEN_TEMP_MOD__") {
            non_lib_qualifiers.insert(to_lower_ascii(a.name));
        }
    }
    for (const auto& m : proj.moduleRecords.modules) {
        if (!m.name.empty()) non_lib_qualifiers.insert(to_lower_ascii(m.name));
        if (const auto stem = module_path_stem(m.path); !stem.empty()) {
            non_lib_qualifiers.insert(to_lower_ascii(stem));
        }
    }

    auto collect_matching_lib_slots = [&](std::string_view qual, std::vector<uint16_t>& slots) {
        slots.clear();
        if (qual.empty()) return;
        for (size_t li = 0; li < proj.program.libraries.size(); ++li) {
            const uint16_t slot = static_cast<uint16_t>(li);
            if (sdk.matches_library(slot, qual) ||
                matches_library_descriptor_qualifier(slot, proj.program.libraries[li], qual)) {
                slots.push_back(slot);
            }
        }
        for (const auto& [slot, _] : sdk.library_infos()) {
            if (slot < proj.program.libraries.size()) continue;
            if (sdk.matches_library(slot, qual)) {
                slots.push_back(slot);
            }
        }
    };

    auto scan_pending_text = [&](std::string_view src, std::string_view hloc) {
        if (const size_t nul = src.find('\0'); nul != std::string_view::npos) {
            src = src.substr(0u, nul);
        }
        if (src.empty() || out.full()) return;
        const auto lex = easy_lang::lex_statement_tokens(src);
        if (!lex.ok || lex.tokens.size() <= 1u) return;
        using K = easy_lang::StatementTokenKind;
        std::vector<uint16_t> matched_slots;
        const size_t ntok = lex.tokens.size() - 1u; // exclude trailing End
        for (size_t ti = 0; ti < ntok; ++ti) {
            if (out.full()) return;
            const auto& tk = lex.tokens[ti];
            if (tk.kind == K::Ident) {
                const bool preceded_by_dot = (ti > 0u && lex.tokens[ti - 1u].kind == K::Dot);
                const bool followed_by_lparen = (ti + 1u < ntok && lex.tokens[ti + 1u].kind == K::LParen);
                const bool standalone_call = (ntok == 1u && ti == 0u);
                if (preceded_by_dot || (!followed_by_lparen && !standalone_call)) continue;

                const CallName key(tk.text);
                if (!key.source.empty()) {
                    if (const auto* cmd = sdk.find_global_command(tk.text, target_ext_os)) {
                        out.record(static_cast<uint32_t>(cmd->library_slot), "函数",
                                   !cmd->name.empty() ? cmd->name : std::string(key.name), hloc);
                        continue;
                    }
                    collect_matching_lib_slots(key.source, matched_slots);
                    bool matched_cmd = false;
                    for (const uint16_t slot : matched_slots) {
                        bool slot_unavail = false;
                        if (const auto* cmd = sdk.find_global_command_in_slot(slot, key.name, target_ext_os, &slot_unavail)) {
                            out.record(static_cast<uint32_t>(slot), "函数",
                                       !cmd->name.empty() ? cmd->name : std::string(key.name), hloc);
                            matched_cmd = true;
                            break;
                        } else if (slot_unavail) {
                            out.record(static_cast<uint32_t>(slot), "函数", key.name, hloc);
                            matched_cmd = true;
                            break;
                        }
                    }
                    if (!matched_cmd && !matched_slots.empty() &&
                        !non_lib_qualifiers.contains(to_lower_ascii(key.source))) {
                        for (const uint16_t slot : matched_slots) {
                            if (!sdk.has_live_lib_info(slot)) {
                                out.record(static_cast<uint32_t>(slot), "函数", key.name, hloc);
                                break;
                            }
                        }
                    }
                } else if (!user_call_names.contains(to_lower_ascii(key.name))) {
                    if (const auto* cmd = sdk.find_global_command(key.name, target_ext_os)) {
                        out.record(static_cast<uint32_t>(cmd->library_slot), "函数",
                                   !cmd->name.empty() ? cmd->name : std::string(key.name), hloc);
                    }
                }
            } else if (tk.kind == K::ConstRef) {
                const std::string_view cname = tk.text;
                if (const size_t dot = cname.find('.'); dot != std::string_view::npos) {
                    const std::string_view type_n = cname.substr(0u, dot);
                    const std::string_view elem_n = cname.substr(dot + 1u);
                    if (const auto* tm = sdk.find_type_by_name(type_n)) {
                        const std::string sym = elem_n.empty() ? tm->name : (tm->name + "." + std::string(elem_n));
                        out.record(static_cast<uint32_t>(tm->library_slot),
                                   tm->is_enum ? "常量" : "数据类型", sym, hloc);
                    }
                } else if (const size_t sep = cname.find("::"); sep != std::string_view::npos) {
                    const std::string_view qual = trim_ascii_sv(cname.substr(0u, sep));
                    const std::string_view bare = trim_ascii_sv(cname.substr(sep + 2u));
                    if (const auto* lc = sdk.find_qualified_const(qual, bare)) {
                        out.record(static_cast<uint32_t>(lc->library_slot), "常量",
                                   !lc->name.empty() ? lc->name : std::string(bare), hloc);
                        continue;
                    }
                    collect_matching_lib_slots(qual, matched_slots);
                    bool matched_const = false;
                    for (const uint16_t slot : matched_slots) {
                        if (const auto* lc = sdk.find_const_in_slot(slot, bare)) {
                            out.record(static_cast<uint32_t>(slot), "常量",
                                       !lc->name.empty() ? lc->name : std::string(bare), hloc);
                            matched_const = true;
                            break;
                        }
                    }
                    if (!matched_const && !matched_slots.empty() &&
                        !non_lib_qualifiers.contains(to_lower_ascii(qual))) {
                        for (const uint16_t slot : matched_slots) {
                            if (!sdk.has_live_lib_info(slot)) {
                                out.record(static_cast<uint32_t>(slot), "常量", bare, hloc);
                                break;
                            }
                        }
                    }
                } else if (!proj_const_names.contains(to_lower_ascii(cname))) {
                    if (const auto* lc = sdk.find_const(cname)) {
                        out.record(static_cast<uint32_t>(lc->library_slot), "常量",
                                   !lc->name.empty() ? lc->name : std::string(cname), hloc);
                    }
                }
            }
        }
    };

    // 1. Scan ALL encoded statements & reference tables across proj.program.handlers
    for (const auto& h : proj.program.handlers) {
        if (out.full()) return;
        const std::string hloc = format_handler_location(h);

        if (!h.code.statements.empty()) {
            const auto decoded = eobjparse::program::DecodeHandlerCode(h.code, charset);
            for (const auto& stmt : decoded.statements) {
                if (out.full()) return;
                if (stmt.hasCall && stmt.library < CallLibrary::kSpecialTarget) {
                    out.record(static_cast<uint32_t>(stmt.library), "函数",
                               resolve_command_symbol(sdk, stmt.library, stmt.command), hloc);
                }
                if (eobjparse::program::IsPendingStatementFlags(stmt.flags) &&
                    !eobjparse::program::IsMaskedStatement(stmt.flags) &&
                    !stmt.firstText.empty()) {
                    scan_pending_text(stmt.firstText, hloc);
                    if (out.full()) return;
                }
                walk_argument(stmt.receiver, sdk, hloc, out, 0u);
                for (const auto& arg : stmt.arguments) {
                    walk_argument(arg, sdk, hloc, out, 0u);
                    if (out.full()) return;
                }
            }

            // Supplement with binary reference tables (blob[2]/blob[3]/blob[4]) in case
            // a handler contains partially un-decodable statements.
            const auto refs = eobjparse::program::DecodeHandlerReferences(h.code, charset);
            for (const auto& ref : refs.calls) {
                if (out.full()) return;
                if (ref.valid && ref.kind == CallReferenceKind::LibraryCommand &&
                    ref.library < CallLibrary::kSpecialTarget) {
                    out.record(static_cast<uint32_t>(ref.library), "函数",
                               resolve_command_symbol(sdk, ref.library, ref.targetId), hloc);
                }
            }
            for (const auto& ref : refs.constants) {
                if (out.full()) return;
                if (ref.valid && ref.token == TokenByte(Token::LibraryConstant)) {
                    std::string cname;
                    if (auto slot = lib_slot_of_const_id(ref.constantId, sdk, &cname)) {
                        if (cname.empty()) cname = "常量#" + std::to_string(ref.constantId >> 16u);
                        out.record(*slot, "常量", cname, hloc);
                    }
                }
            }
            for (const auto& ref : refs.variables) {
                if (out.full()) return;
                if (ref.valid) {
                    walk_argument(ref.chain, sdk, hloc, out, 0u);
                }
            }
        }
    }

    // 2. Scan ALL forms (Win32 FormUnit::dataType, FormMenu::dataType, and AlGUI UniversalUnit layout JSON)
    const UniversalWidgetResolver universal_resolver(sdk);
    for (const auto& form : proj.resource.forms) {
        if (out.full()) return;
        const std::string form_name = form.name.empty() ? std::string(form.DisplayName()) : form.name;
        const auto universal_info = eobjparse::universal::describe(form);
        const bool is_universal_form = (universal_info.id != 0u);

        for (size_t ui = 0; ui < form.units.size(); ++ui) {
            if (out.full()) return;
            const auto& u = form.units[ui];
            if (auto slot = lib_slot_of_data_type(u.dataType)) {
                std::string loc = form_name;
                if (ui > 0u || (!u.name.empty() && u.name != form_name)) {
                    const std::string uname = u.name.empty() ? ("组件#" + std::to_string(u.id)) : u.name;
                    loc += "." + uname;
                }
                out.record(*slot, "组件", resolve_unit_symbol(sdk, u.dataType), loc);
            }
        }

        for (const auto& m : form.menus) {
            if (out.full()) return;
            if (auto slot = lib_slot_of_data_type(m.dataType)) {
                const std::string mname = !m.name.empty() ? m.name
                                        : (!m.caption.empty() ? m.caption : ("菜单#" + std::to_string(m.id)));
                out.record(*slot, "组件", resolve_unit_symbol(sdk, m.dataType, "菜单"),
                           form_name + "." + mname);
            }
        }

        if (is_universal_form) {
            // If the project registers the AlGUI provider library, a Universal form itself depends on it.
            for (size_t li = 0; li < proj.program.libraries.size(); ++li) {
                if (is_algui_slot(proj, li)) {
                    out.record(static_cast<uint32_t>(li), "组件",
                               universal_info.page ? "页面" : "窗口", form_name);
                    break;
                }
            }

            if (const auto* layout_entry = eobjparse::universal::layout(proj.resource, form)) {
                const auto& text = layout_entry->decodedValue.text;
                std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
                    yyjson_read(text.data(), text.size(),
                                YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS),
                    yyjson_doc_free);
                if (doc) {
                    yyjson_val* root = yyjson_doc_get_root(doc.get());
                    yyjson_val* win_obj = yyjson_obj_get(root, "window");
                    yyjson_val* top_children = yyjson_is_obj(win_obj)
                        ? yyjson_obj_get(win_obj, "children")
                        : yyjson_obj_get(root, "children");

                    auto walk_layout = [&](auto&& self, yyjson_val* arr, unsigned depth) -> void {
                        if (!yyjson_is_arr(arr) || depth > kMaxLayoutWalkDepth || out.full()) return;
                        size_t idx = 0, count = 0;
                        yyjson_val* node = nullptr;
                        yyjson_arr_foreach(arr, idx, count, node) {
                            if (out.full()) return;
                            if (!yyjson_is_obj(node)) continue;
                            auto get_str = [node](const char* key) -> std::string_view {
                                const char* v = yyjson_get_str(yyjson_obj_get(node, key));
                                return v ? std::string_view(v) : std::string_view{};
                            };
                            const std::string_view raw_tag = get_str("type");
                            if (!raw_tag.empty()) {
                                const uint32_t type_id = universal_resolver.resolve(raw_tag);
                                if (auto slot = lib_slot_of_data_type(type_id)) {
                                    std::string_view wname = get_str("name");
                                    if (wname.empty()) wname = get_str("id");
                                    if (wname.empty()) wname = raw_tag;
                                    out.record(*slot, "组件",
                                               resolve_unit_symbol(sdk, type_id, raw_tag),
                                               form_name + "." + std::string(wname));
                                }
                            }
                            self(self, yyjson_obj_get(node, "children"), depth + 1u);
                        }
                    };
                    walk_layout(walk_layout, top_children, 0u);
                }
            }
        }
    }

    // 3. Scan ALL declarations (globals, assembly variables, handler return/params/locals,
    //    user data type members, DLL command return/params)
    for (const auto& g : proj.program.globals) {
        if (out.full()) return;
        const std::string loc = g.name.empty() ? "全局变量" : ("全局变量." + g.name);
        record_decl_type(g.type, sdk, loc, out);
    }

    for (const auto& a : proj.program.assemblies) {
        if (out.full()) return;
        const std::string aname = a.name.empty() ? ("程序集#" + std::to_string(a.id)) : a.name;
        for (const auto& v : a.variableList) {
            if (out.full()) return;
            const std::string vname = v.name.empty() ? ("变量#" + std::to_string(v.id)) : v.name;
            record_decl_type(v.type, sdk, aname + "." + vname, out);
        }
    }

    for (const auto& h : proj.program.handlers) {
        if (out.full()) return;
        const std::string hloc = format_handler_location(h);
        record_decl_type(h.resultType, sdk, hloc + " 返回值", out);
        for (const auto& p : h.argumentVariables) {
            if (out.full()) return;
            const std::string pname = p.name.empty() ? ("参数#" + std::to_string(p.id)) : p.name;
            record_decl_type(p.type, sdk, hloc + "." + pname, out);
        }
        for (const auto& l : h.localVariables) {
            if (out.full()) return;
            const std::string lname = l.name.empty() ? ("局部变量#" + std::to_string(l.id)) : l.name;
            record_decl_type(l.type, sdk, hloc + "." + lname, out);
        }
    }

    for (const auto& dt : proj.program.dataTypes) {
        if (out.full()) return;
        const std::string dtname = dt.name.empty() ? ("数据类型#" + std::to_string(dt.id)) : dt.name;
        for (const auto& m : dt.memberList) {
            if (out.full()) return;
            const std::string mname = m.name.empty() ? ("成员#" + std::to_string(m.id)) : m.name;
            record_decl_type(m.type, sdk, dtname + "." + mname, out);
        }
    }

    for (const auto& dll : proj.program.dllCommands) {
        if (out.full()) return;
        const std::string dname = dll.name.empty() ? ("DLL命令#" + std::to_string(dll.id)) : dll.name;
        record_decl_type(dll.returnType, sdk, "DLL命令." + dname + " 返回值", out);
        for (const auto& p : dll.parameterList) {
            if (out.full()) return;
            const std::string pname = p.name.empty() ? ("参数#" + std::to_string(p.id)) : p.name;
            record_decl_type(p.type, sdk, "DLL命令." + dname + "." + pname, out);
        }
    }
}

} // namespace

std::vector<LibraryUsageHit> find_library_usages(
    const eobjparse::Project& proj,
    const SdkMetadataIndex& sdk,
    uint32_t lib_slot,
    size_t max_hits) {
    std::vector<LibraryUsageHit> hits;
    UsageCollector collector;
    collector.filter_slot = true;
    collector.target_slot = lib_slot;
    collector.max_hits = max_hits;
    collector.hits_out = &hits;
    scan_project_library_usages(proj, sdk, collector);
    return hits;
}

std::set<uint32_t> compute_used_library_slots(
    const eobjparse::Project& proj,
    const SdkMetadataIndex& sdk) {
    std::set<uint32_t> slots;
    UsageCollector collector;
    collector.filter_slot = false;
    collector.slots_out = &slots;
    scan_project_library_usages(proj, sdk, collector);
    return slots;
}

std::string format_uncheck_blocked_message(
    std::string_view lib_name,
    const std::vector<LibraryUsageHit>& hits) {
    if (hits.empty()) return {};

    constexpr size_t kMaxPreviewHits = 5u;
    std::string out;
    out.append(lib_name.empty() ? std::string_view("支持库") : lib_name);
    out += " 取消引用失败：仍有 " + std::to_string(hits.size()) + " 处在使用 — ";

    const size_t shown = std::min(hits.size(), kMaxPreviewHits);
    for (size_t i = 0; i < shown; ++i) {
        if (i > 0u) out += "、";
        const auto& h = hits[i];
        if (!h.location.empty()) {
            out += h.location;
            out.push_back(' ');
        }
        out += h.kind.empty() ? std::string("引用") : h.kind;
        if (!h.symbol_name.empty()) {
            out += "「" + h.symbol_name + "」";
        }
    }
    if (hits.size() > shown) {
        out += " 等共 " + std::to_string(hits.size()) + " 处";
    }
    return out;
}

} // namespace easycore_ide::core
