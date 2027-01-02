#include "statements_internal.hpp"

#include <algorithm>
#include <cstdio>

namespace migrate {
namespace {
using namespace stmt_detail;

static std::string synth_module_symbol(const char* prefix, u32 sym_id) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%s_%08X", prefix, sym_id);
    return std::string(buf);
}

struct Writer {
    Resolver resolver;
    eobjparse::ByteWriter out;
    std::unordered_set<u32>* used_module_synth_ids = nullptr;

    Result copy(std::span<const u8> stream, u32 base, u32 depth = 0, bool masked_parent = false) {
        if (depth > 64) return std::unexpected("缩略程序块嵌套过深。");
        const auto cs = resolver.ctx.proj.Charset();
        auto rows = prog::DecodeStatements(stream, cs);
        if (!rows) return std::unexpected(rows.error().ToString());
        for (auto& st : *rows) {
            resolver.offset = base + st.offset;
            auto bytes = stream.subspan(st.offset, st.span);
            if (!st.hasCall) {
                out.Raw(bytes.data(), bytes.size());
                continue;
            }
            if (prog::IsFoldedBlockHeader(st.tag, st.library, st.flags)) {
                if (st.command > st.span || st.span - st.command < prog::kCallFixedHeaderBytes)
                    return std::unexpected("缩略程序块长度或头部无效。");
                const auto at = out.buffer.size();
                const u32 prefix = st.span - st.command;
                out.Raw(bytes.data(), prefix);
                const bool child_masked = masked_parent || prog::IsMaskedStatement(st.flags);
                if (auto r = copy(bytes.subspan(prefix), resolver.offset + prefix, depth + 1, child_masked); !r)
                    return r;
                eobjparse::WriteU32At(out.buffer, at + prog::kCallCommandOffset,
                                      static_cast<u32>(out.buffer.size() - at - prefix));
                continue;
            }
            if (auto r = row(st, bytes, masked_parent); !r) return r;
        }
        return {};
    }

    Result row(prog::Statement& st, std::span<const u8> raw, bool masked_parent = false) {
        const auto& ctx = resolver.ctx;
        auto& report = resolver.report;
        const auto head = parse_call_header(raw);
        if (!head) return std::unexpected(head.error());
        const auto [comment, tokens] = *head;
        const bool empty = tokens + 2 == raw.size() && raw[tokens] == prog::TokenByte(Token::NoCallTarget) &&
                           raw[tokens + 1] == prog::TokenByte(Token::ArgumentsEnd);
        const bool effectively_masked = masked_parent || prog::IsMaskedStatement(st.flags);
        const bool pending = prog::IsPendingStatementFlags(st.flags) &&
                             comment != prog::kCallFirstTextDataOffset && empty;
        if (st.library == prog::CallLibrary::kPendingText || pending) {
            if (!empty) return std::unexpected("待预编译行仍包含旧调用令牌。");
            if (pending) {
                if (prog::IsPureCommentText(st.firstText)) {
                    if (st.tag == prog::TokenByte(Token::CallStatement)) {
                        const std::string normalized = normalize_pure_comment_text(st.firstText, st.secondText);
                        const auto cs = ctx.proj.Charset();
                        if (normalized.empty()) {
                            out.U8(st.tag);
                            out.U32(0u);
                            out.U16(prog::CallLibrary::kPendingText);
                            out.U16(static_cast<u16>(st.flags & ~0x40u));
                            out.U32(0u);
                            out.U32(0u);
                            out.U8(prog::TokenByte(Token::NoCallTarget));
                            out.U8(prog::TokenByte(Token::ArgumentsEnd));
                            return {};
                        }
                        const std::string encoded = eobjparse::text::EncodeFromUtf8(normalized, cs);
                        if (!encoded.empty() && eobjparse::text::DecodeToUtf8(encoded, cs) == normalized) {
                            out.U8(st.tag);
                            out.U32(0u);
                            out.U16(prog::CallLibrary::kPendingText);
                            out.U16(static_cast<u16>(st.flags & ~0x40u));
                            out.U32(0u);
                            out.U32(static_cast<u32>(encoded.size() + 1u));
                            out.ZeroTerminatedRaw(encoded);
                            out.U8(prog::TokenByte(Token::NoCallTarget));
                            out.U8(prog::TokenByte(Token::ArgumentsEnd));
                            return {};
                        }
                    }
                    // Pure-comment pending row could not be normalized cleanly; preserve verbatim without repair.
                } else {
                    ++report.pending;
                    if (resolver.target && !effectively_masked)
                        report.problem("repair", "原工程含待预编译行，请编译核对正文。", &resolver.handler, resolver.offset);
                }
            }
            // Re-save textual rows without a historical provider, including saved control statements.
            out.U8(st.tag);
            out.U32(0);
            out.U16(prog::CallLibrary::kPendingText);
            out.Raw(raw.data() + prog::kCallFlagsOffset, raw.size() - prog::kCallFlagsOffset);
            return {};
        }
        const auto method = st.receiver.kind != Arg::Kind::None;
        resolver.reset_row_state();
        const u32 orig_cmd = st.command;
        u32 resolved_cmd = st.command;
        auto dest = resolver.call(st.library, st.command, method, method ? &st.receiver : nullptr, &resolved_cmd);
        if (!dest) return std::unexpected(dest.error());
        st.command = resolved_cmd;
        const auto start = out.buffer.size();
        out.U8(st.tag);
        out.U32(*dest ? (*dest)->command_id : resolved_cmd);
        out.U16(*dest ? (*dest)->library_slot : st.library);
        out.Raw(raw.subspan(prog::kCallFlagsOffset, tokens - prog::kCallFlagsOffset));
        resolver.index_nested_receivers(st);
        if (auto r = resolver.relocate(raw, tokens, out); !r) return r;
        if (auto r = resolver.check_argument_references(st.receiver); !r) return r;
        for (auto& a : st.arguments)
            if (auto r = resolver.check_argument_references(a); !r) return r;
        if (!resolver.complete) {
            if (auto r = resolver.prepare_pending_literals(st.receiver); !r) return r;
            for (auto& a : st.arguments)
                if (auto r = resolver.prepare_pending_literals(a); !r) return r;
        }
        const bool control = st.tag != prog::TokenByte(Token::CallStatement);
        if (control && resolver.target && (!*dest || (*dest)->library_slot != 0))
            return std::unexpected("控制流命令未能绑定到 ERT。");
        auto* binding = report.append(report.bindings);
        report.put(binding, "handlerId", resolver.handler.id);
        report.put(binding, "offset", resolver.offset);
        report.put(binding, "slot", st.library);
        report.put(binding, "command", orig_cmd);
        if (st.library && st.library < ctx.proj.program.libraries.size()) {
            report.put(binding, "newSlot", st.library);
            report.put(binding, "newCommand", orig_cmd);
        } else {
            report.put(binding, "name", ctx.resolve_cmd(st.library, resolved_cmd));
        }
        if (*dest) {
            report.put(binding, "newSlot", (*dest)->library_slot);
            report.put(binding, "newCommand", (*dest)->command_id);
        } else if (resolved_cmd != orig_cmd) {
            report.put(binding, "newSlot", st.library);
            report.put(binding, "newCommand", resolved_cmd);
        }
        ++report.restored;
        if (!resolver.target) return {};
        report.put(binding, "newOffset", start);
        if (resolver.complete) return {};
        out.buffer.resize(start);
        ++report.pending;

        // Kept names are authoritative only for the human-readable pending
        // text; they must not turn a stale binary reference into a live one.
        Context format = ctx;
        std::vector<u16> unloaded_ext_slots;
        if (resolver.has_extension && resolver.lazy_ext) {
            unloaded_ext_slots = resolver.lazy_ext->resolve_slots(resolver.extension_slots);
            format.sdk = resolver.lazy_ext->active_sdk();
        } else if (resolver.has_extension) {
            for (const u16 s : resolver.extension_slots) {
                const bool has_meta =
                    std::ranges::any_of(ctx.sdk->commands(), [s](const auto& c) { return c.library_slot == s; }) ||
                    std::ranges::any_of(ctx.sdk->types(), [s](const auto& t) { return t.library_slot == s; }) ||
                    std::ranges::any_of(ctx.sdk->constants(), [s](const auto& c) { return c.library_slot == s; });
                if (!has_meta) unloaded_ext_slots.push_back(s);
            }
        }
        if (resolver.current_assembly && resolver.current_assembly->IsClass()) {
            std::unordered_set<u32> visited_cls;
            visited_cls.insert(resolver.current_assembly->id);
            for (u32 cur_id = resolver.current_assembly->baseClass;
                 cur_id && cur_id != 0xFFFFFFFFu && visited_cls.insert(cur_id).second; ) {
                const auto* base_asm = ctx.proj.program.FindAssembly(cur_id);
                if (!base_asm) break;
                for (const auto& v : base_asm->variableList) {
                    if (!v.name.empty()) {
                        format.sym_names.try_emplace(v.id, v.name);
                        format.sym_types.try_emplace(v.id, v.type);
                    }
                }
                cur_id = base_asm->baseClass;
            }
        }
        for (const auto& asm_item : ctx.proj.program.assemblies) {
            if (!asm_item.IsWindow()) continue;
            for (const auto& v : asm_item.variableList) {
                if (!v.name.empty()) format.member_names.try_emplace(v.id, v.name);
            }
        }
        for (const auto& entry : ctx.proj.lostProgram.savedNames) {
            if (entry.name.empty()) continue;
            format.sym_names.try_emplace(entry.id, entry.name);
            format.member_names.try_emplace(entry.id, entry.name);
        }
        auto set_if_empty_sym = [&](u32 sym_id, std::string value) {
            if (auto lit = format.local_names.find(sym_id); lit != format.local_names.end()) {
                if (lit->second.empty()) lit->second = std::move(value);
                return;
            }
            auto it = format.sym_names.find(sym_id);
            if (it == format.sym_names.end() || it->second.empty())
                format.sym_names[sym_id] = std::move(value);
        };
        for (const auto& [sym_id, placeholder] : resolver.fallback_sym_names) {
            set_if_empty_sym(sym_id, placeholder);
        }
        for (const auto& [mem_id, placeholder] : resolver.fallback_member_names) {
            auto it = format.member_names.find(mem_id);
            if (it == format.member_names.end() || it->second.empty())
                format.member_names[mem_id] = placeholder;
        }
        if (resolver.is_module) {
            // Synthesize deterministic names when a compiled .ec stripped private symbol
            // names and a row must fall back to pending text, and record referenced IDs
            // so the persisted .ert.ec declarations remain resolvable by easycl.
            auto ensure_sym = [&](u32 sym_id, const char* prefix) {
                set_if_empty_sym(sym_id, synth_module_symbol(prefix, sym_id));
            };
            for (const auto& v : resolver.handler.localVariables) ensure_sym(v.id, "_loc");
            for (const auto& v : resolver.handler.argumentVariables) ensure_sym(v.id, "_arg");
            for (const auto& g : ctx.proj.program.globals) ensure_sym(g.id, "_glb");
            for (const auto& a : ctx.proj.program.assemblies) {
                ensure_sym(a.id, "_asm");
                for (const auto& v : a.variableList) {
                    ensure_sym(v.id, "_var");
                    auto mit = format.member_names.find(v.id);
                    if (mit == format.member_names.end() || mit->second.empty())
                        format.member_names[v.id] = synth_module_symbol("_var", v.id);
                }
            }
            for (const auto& dt : ctx.proj.program.dataTypes) {
                for (const auto& m : dt.memberList) {
                    auto mit = format.member_names.find(m.id);
                    if (mit == format.member_names.end() || mit->second.empty())
                        format.member_names[m.id] = synth_module_symbol("_mem", m.id);
                }
            }
            for (const auto& h : ctx.proj.program.handlers) ensure_sym(h.id, "_sub");
            for (const auto& d : ctx.proj.program.dllCommands) ensure_sym(d.id, "_dll");
            if (used_module_synth_ids) {
                if (st.library == prog::CallLibrary::kUserSubprogram || st.library == prog::CallLibrary::kDllCommand)
                    used_module_synth_ids->insert(st.command);
                const auto record_ids = [&](const auto& self, const Arg& a) -> void {
                    if (a.kind == Arg::Kind::Variable || a.kind == Arg::Kind::Member ||
                        (a.kind == Arg::Kind::Constant && a.token == prog::TokenByte(Token::SubprogramAddress))) {
                        used_module_synth_ids->insert(a.id);
                    } else if (a.kind == Arg::Kind::Call &&
                               (a.library == prog::CallLibrary::kUserSubprogram ||
                                a.library == prog::CallLibrary::kDllCommand)) {
                        used_module_synth_ids->insert(a.command);
                    }
                    for (const auto* list : {&a.receiver, &a.args, &a.accessors})
                        for (const auto& child : *list) self(self, child);
                };
                record_ids(record_ids, st.receiver);
                for (const auto& a : st.arguments) record_ids(record_ids, a);
            }
            if (resolver.is_class_handler) {
                const auto fill_implicit_this = [&](const auto& self, const Arg& a) -> void {
                    if (a.kind == Arg::Kind::Variable && (a.id & 0xF0000000u) == 0x20000000u &&
                        !resolver.live_var_ids.contains(a.id))
                        format.sym_names[a.id] = "_自身";
                    for (const auto* list : {&a.receiver, &a.args, &a.accessors})
                        for (const auto& child : *list) self(self, child);
                };
                fill_implicit_this(fill_implicit_this, st.receiver);
                for (const auto& a : st.arguments) fill_implicit_this(fill_implicit_this, a);
            }
        }
        const auto text = format.format_call(st.library, st.command, method ? &st.receiver : nullptr, st.arguments);
        const auto cs = ctx.proj.Charset();
        const auto encoded = eobjparse::text::EncodeFromUtf8(text, cs);
        if (encoded.empty() || eobjparse::text::DecodeToUtf8(encoded, cs) != text)
            return std::unexpected("当前工程字符集无法无损保留语句。");
        if (!effectively_masked) {
            std::string summary;
            for (const auto& reason : resolver.degrade_reasons) {
                if (!summary.empty()) summary += "；";
                summary += reason;
            }
            if (summary.empty()) summary = "悬空引用已恢复为待预编译文本，请编译核对。";
            if (!unloaded_ext_slots.empty()) {
                std::string libs;
                for (const u16 s : unloaded_ext_slots) {
                    if (s >= ctx.proj.program.libraries.size()) continue;
                    if (!libs.empty()) libs += "、";
                    libs += ctx.proj.program.libraries[s].file;
                }
                if (!libs.empty())
                    summary += "；同时含未加载第三方库（" + libs + "）引用，补齐支持库后请核对";
            }
            if (!summary.ends_with("。") && !summary.contains("已保留源码"))
                summary += "，已恢复为待预编译文本，请编译核对。";
            report.problem("repair", summary, &resolver.handler, resolver.offset);
        }
        // Control prefixes carry the verified new syntax command. Text is recompiled by the normal compiler.
        out.U8(st.tag);
        out.U32(control ? (*dest)->command_id : 0u);
        out.U16(control ? 0u : prog::CallLibrary::kPendingText);
        out.U16(static_cast<u16>(st.flags | 0x40u));
        out.U32(static_cast<u32>(encoded.size() + 1));
        out.ZeroTerminatedRaw(encoded);
        out.Raw(raw.subspan(comment, tokens - comment));
        out.U8(prog::TokenByte(Token::NoCallTarget));
        out.U8(prog::TokenByte(Token::ArgumentsEnd));
        return {};
    }
};

} // namespace

Result restore_statements(Project& p, const Environment& old, const Environment* target, Report& report,
                          const ExtSearchPaths* ext_search) {
    SavedReconnect reconnect;
    reconnect.reconnect_declarations(p);
    LazyExtSdk lazy_ext{p, old.sdk, ext_search};
    std::unordered_set<u32> used_module_synth_ids;
    for (auto& h : p.program.handlers) {
        if (h.code.statements.empty()) continue;
        const auto* asm_cur = p.program.FindAssembly(h.assembly);
        const Context ctx(p, asm_cur, &h, &old.sdk);
        Writer w{{ctx, target, h, report, reconnect, &lazy_ext}, {}, &used_module_synth_ids};
        w.resolver.init_var_types(asm_cur);
        if (auto r = w.copy({h.code.statements.data(), h.code.statements.size()}, 0); !r)
            return std::unexpected(h.name + " (" + std::to_string(h.id) + ", +" +
                                   std::to_string(w.resolver.offset) + ")：" + r.error());
        if (!target) continue;
        h.code.statements = std::move(w.out.buffer);
        if (!prog::ReindexHandlerBlocks(h.code))
            return std::unexpected(h.name + "：无法重建语句与引用索引。");
        h.code.offsets = prog::DecodeStatementOffsets(h.code.statementOffsets);
    }
    if (target && !used_module_synth_ids.empty()) {
        auto persist_if_empty = [&](u32 id, std::string& name, const char* prefix) {
            if (name.empty() && used_module_synth_ids.contains(id))
                name = synth_module_symbol(prefix, id);
        };
        for (auto& h : p.program.handlers) {
            persist_if_empty(h.id, h.name, "_sub");
            for (auto& v : h.localVariables) persist_if_empty(v.id, v.name, "_loc");
            for (auto& v : h.argumentVariables) persist_if_empty(v.id, v.name, "_arg");
        }
        for (auto& g : p.program.globals) persist_if_empty(g.id, g.name, "_glb");
        for (auto& a : p.program.assemblies) {
            persist_if_empty(a.id, a.name, "_asm");
            for (auto& v : a.variableList) persist_if_empty(v.id, v.name, "_var");
        }
        for (auto& dt : p.program.dataTypes) {
            for (auto& m : dt.memberList) persist_if_empty(m.id, m.name, "_mem");
        }
        for (auto& d : p.program.dllCommands) persist_if_empty(d.id, d.name, "_dll");
    }
    return {};
}

} // namespace migrate
