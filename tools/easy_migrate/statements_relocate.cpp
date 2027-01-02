#include "statements_internal.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace migrate::stmt_detail {

// Walk a decoded call in wire order. Only the fixed-width library references
// change. Leave declaration IDs, async flags, literal bytes and comments intact.
Result Resolver::relocate(std::span<const u8> raw, size_t start, eobjparse::ByteWriter& out) {
    using eobjparse::ReadU32At;
    for (size_t at = start; at < raw.size();) {
        const auto token = static_cast<Token>(raw[at]);
        const size_t remaining = raw.size() - at;
        size_t size = 1;
        switch (token) {
        case Token::CallExpression:
        case Token::CallExpressionVariant: {
            if (prog::IsEmptyCallPlaceholder(raw, at)) {
                out.Raw(raw.subspan(at, 19));
                at += 19;
                continue;
            }
            const auto nested = parse_call_header(raw.subspan(at));
            if (!nested) return std::unexpected(nested.error());
            size = nested->tokens;
            const auto slot = eobjparse::ReadU16At(raw, at + prog::kCallLibraryOffset);
            const auto cmd = ReadU32At(raw, at + prog::kCallCommandOffset);
            const bool has_recv = raw[at + size] != prog::TokenByte(Token::NoCallTarget);
            const Arg* recv = nullptr;
            if (has_recv) {
                if (const auto it = nested_receivers.find(static_cast<u32>(at)); it != nested_receivers.end())
                    recv = it->second;
            }
            u32 resolved_cmd = cmd;
            auto dest = call(slot, cmd, has_recv, recv, &resolved_cmd);
            if (!dest) return std::unexpected(dest.error());
            if (*dest || resolved_cmd != cmd) {
                out.U8(raw[at]);
                out.U32(*dest ? (*dest)->command_id : resolved_cmd);
                out.U16(*dest ? (*dest)->library_slot : slot);
                out.Raw(raw.subspan(at + prog::kCallFlagsOffset, size - prog::kCallFlagsOffset));
                if (resolved_cmd != cmd) reconnected_nested[static_cast<u32>(at)] = resolved_cmd;
                at += size;
                continue;
            }
            break;
        }
        case Token::ProjectConstant: {
            if (remaining < 5) return std::unexpected("工程常量引用不完整。");
            size = 5;
            const auto id = ReadU32At(raw, at + 1);
            if (!ec::core::find_constant(ctx.proj, id)) {
                if (const u32 mapped = reconnect.resolve_constant_id(ctx.proj, id)) {
                    out.U8(raw[at]);
                    out.U32(mapped);
                    at += 5;
                    continue;
                }
            }
            break;
        }
        case Token::SubprogramAddress: {
            if (remaining < 5) return std::unexpected("子程序指针引用不完整。");
            size = 5;
            const auto id = ReadU32At(raw, at + 1);
            if (!ctx.proj.program.FindHandler(id)) {
                if (const u32 mapped = reconnect.resolve_handler_id(ctx.proj, id, handler.assembly, false)) {
                    out.U8(raw[at]);
                    out.U32(mapped);
                    at += 5;
                    continue;
                }
            }
            break;
        }
        case Token::LibraryConstant: {
            if (remaining < 5) return std::unexpected("库常量引用不完整。");
            const auto id = ReadU32At(raw, at + 1);
            // Constants store slot + 1 in the low word, unlike data types.
            const auto key = id & 0xffffu;
            if (key > 1 && key <= ctx.proj.program.libraries.size() && (id >> 16)) {
                note_extension_slot(static_cast<u16>(key - 1));
                size = 5;
                break;
            }
            const auto& constants = ctx.sdk->constants();
            const auto source = std::ranges::find(constants, id, &core::SdkConstMeta::encoded_id);
            if (source == constants.end() || source->name.empty()) {
                mark_degraded("旧库常量不可识别：" + std::to_string(id));
                size = 5;
                break;
            }
            const auto& name = source->name;
            const core::SdkConstMeta* dest = nullptr;
            if (target) {
                bool conflict = false;
                for (const auto& c : target->sdk.constants()) {
                    if (c.name != name) continue;
                    if (dest || !provider(source->library_slot, c.library_slot)) {
                        mark_degraded("同名常量来源发生变化：" + name);
                        conflict = true;
                        break;
                    }
                    if (c.const_type != source->const_type) {
                        mark_degraded("目标常量类型已变：" + name);
                        conflict = true;
                        break;
                    }
                    dest = &c;
                }
                if (!conflict && !dest)
                    mark_degraded("缺少目标常量：" + name);
            }
            out.U8(raw[at]);
            out.U32(dest ? dest->encoded_id : id);
            at += 5;
            continue;
        }
        case Token::MemberAccess:
        case Token::SdkTypeElement: {
            if (remaining < 9) return std::unexpected("属性或成员引用不完整。");
            size = 9;
            const bool member = token == Token::MemberAccess;
            const auto owner = ReadU32At(raw, at + (member ? 5 : 1));
            const auto id = ReadU32At(raw, at + (member ? 1 : 5));
            if (retained_type(ctx.proj, owner)) {
                note_extension_slot(static_cast<u16>(((owner & ~0x20000000u) >> 16) - 1));
                break;
            }
            u32 effective_owner = owner;
            if (member && (owner & 0x0F000000u) == 0x02000000u) {
                const sec::Form* form_owner = ec::core::find_form(ctx.proj, owner);
                if (!form_owner) {
                    if (const u32 remapped_form = reconnect.resolve_form_id(ctx.proj, owner))
                        form_owner = ec::core::find_form(ctx.proj, remapped_form);
                }
                if (form_owner) {
                    effective_owner = form_owner->id;
                    if ((id & 0x0F000000u) == 0x06000000u) {
                        u32 live_child = 0;
                        if (SavedReconnect::form_has_child(*form_owner, id))
                            live_child = id;
                        else
                            live_child = reconnect.resolve_form_child_member(ctx.proj, *form_owner, id);
                        if (live_child) {
                            if (live_child != id || form_owner->id != owner) {
                                out.U8(raw[at]);
                                out.U32(live_child);
                                out.U32(form_owner->id);
                                at += size;
                                continue;
                            }
                            break;
                        }
                        const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
                        std::string reason = "未找到窗口组件成员：" + form_owner->name + "." + std::to_string(id);
                        if (saved && !saved->name.empty())
                            reason += "（" + saved->name + "）";
                        mark_degraded(std::move(reason), id, true, form_owner->id);
                        break;
                    }
                    if (edk::ids::KindByte(id) == (edk::ids::kKindAssemblyVariable >> edk::ids::kKindShift)) {
                        if (const auto* live_var = SavedReconnect::resolve_form_assembly_var(ctx.proj, *form_owner, id)) {
                            if (live_var->id != id || form_owner->id != owner) {
                                out.U8(raw[at]);
                                out.U32(live_var->id);
                                out.U32(form_owner->id);
                                at += size;
                                continue;
                            }
                            break;
                        }
                        const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
                        std::string reason = "未找到窗口程序集变量：" + form_owner->name + "." + std::to_string(id);
                        if (saved && !saved->name.empty())
                            reason += "（" + saved->name + "）";
                        mark_degraded(std::move(reason), id, true, form_owner->id);
                        break;
                    }
                }
            }
            if (member && (effective_owner & 0x0F000000u) == 0x06000000u) {
                if (const u32 remapped_unit = reconnect.resolve_unit_in_form(ctx.proj, current_form, effective_owner))
                    effective_owner = remapped_unit;
            }
            const auto* source = source_type(effective_owner);
            if (!source) {
                if (member) {
                    if (const u32 remapped_owner = reconnect.remap_type_id(owner)) {
                        if (const u32 mapped_member = reconnect.resolve_member_on_remapped_owner(
                                ctx.proj, remapped_owner, id)) {
                            out.U8(raw[at]);
                            out.U32(mapped_member);
                            out.U32(remapped_owner);
                            at += size;
                            continue;
                        }
                    }
                }
                if (member && current_member(effective_owner, id)) break;
                const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
                std::string reason = "未知成员所属类型：" + std::to_string(owner);
                if (saved && !saved->name.empty())
                    reason += "（" + saved->name + "）";
                mark_degraded(std::move(reason), member ? id : 0u, member, effective_owner);
                break;
            }
            const auto& props = source->properties;
            const auto property = std::ranges::find(props, id, &core::SdkPropertyMeta::member_id);
            if (property == props.end() || property->name.empty()) {
                const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
                std::string reason = "旧类型属性或成员无法还原：" + source->name + "." + std::to_string(id);
                if (saved && !saved->name.empty())
                    reason += "（" + saved->name + "）";
                mark_degraded(std::move(reason), member ? id : 0u, member, owner);
                break;
            }
            if (!target) break;
            const auto type = resolve_type(*source, *target);
            if (!type) {
                mark_degraded(type.error());
                break;
            }
            const core::SdkPropertyMeta* dest = nullptr;
            bool conflict = false;
            for (const auto& candidate : (*type)->properties) {
                if (candidate.name != property->name || candidate.is_element != property->is_element) continue;
                if (dest || candidate.prop_kind != property->prop_kind ||
                    !same_type(property->value_type, candidate.value_type)) {
                    mark_degraded("目标成员类型不符或不唯一：" + source->name + "." + property->name);
                    conflict = true;
                    break;
                }
                dest = &candidate;
            }
            if (conflict) break;
            if (!dest) {
                mark_degraded("缺少目标成员：" + source->name + "." + property->name);
                break;
            }
            out.U8(raw[at]);
            out.U32(member ? dest->member_id : (*type)->type_id);
            out.U32(member ? (*type)->type_id : dest->member_id);
            at += size;
            continue;
        }
        case Token::ReferenceBegin: {
            if (remaining < 5) return std::unexpected("变量引用不完整。");
            size = 5;
            const auto id = ReadU32At(raw, at + 1);
            if (const u32 mapped = resolve_reference_id(id)) {
                out.U8(raw[at]);
                out.U32(mapped);
                at += 5;
                continue;
            }
            break;
        }
        case Token::IntegerArrayIndex:
            size = 5;
            break;
        case Token::VariableReference:
        case Token::ArrayLiteralBegin:
        case Token::ArrayLiteralEnd:
        case Token::ArrayIndexBegin:
        case Token::NoCallTarget:
        case Token::ReferenceEnd:
        case Token::ArgumentsEnd:
            break;
        default:
            size = prog::EncodedRecordSize(raw, at);
            break;
        }
        if (!size || size > remaining) return std::unexpected("语句令牌超出范围。");
        out.Raw(raw.subspan(at, size));
        at += size;
    }
    return {};
}

// Pass 1: validate symbol/constant references across all arguments and
// finalize `complete` / `degrade_reasons` before any pending-text check.
Result Resolver::check_argument_references(Arg& a) {
    if (prog::IsAbsentArgument(a)) return {};
    switch (a.kind) {
    case Arg::Kind::Variable: {
        if (const u32 mapped = resolve_reference_id(a.id)) a.id = mapped;
        const auto* sym_name = ctx.find_sym_name(a.id);
        const bool is_live_form_root = current_form && !current_form->units.empty() &&
            (a.id & 0xFF000000u) == 0x06000000u && a.id == current_form->units.front().id;
        const bool is_live_form_child = current_form &&
            (a.id & 0x0F000000u) == 0x06000000u && (a.id & 0xF0000000u) != 0u &&
            SavedReconnect::form_has_child(*current_form, a.id);
        const bool is_implicit_this = is_module && is_class_handler &&
            (a.id & 0xF0000000u) == 0x20000000u && !live_var_ids.contains(a.id);
        const bool current = is_live_form_root || is_live_form_child ||
            (sym_name && !sym_name->empty()) ||
            inherited_var_ids.contains(a.id) ||
            (is_module && live_var_ids.contains(a.id)) ||
            is_implicit_this ||
            ctx.proj.program.FindHandler(a.id) || ec::core::find_constant(ctx.proj, a.id);
        if (!current) {
            const auto* saved = ctx.proj.lostProgram.FindSavedName(a.id);
            std::string reason = "原变量或组件无法还原：" + std::to_string(a.id);
            if (saved && !saved->name.empty()) {
                if (is_ambiguous_lexical_var(saved->name))
                    reason += "（" + saved->name + "，存在多个同名候选，无法自动重连）";
                else
                    reason += "（" + saved->name + "）";
            }
            mark_degraded(std::move(reason), a.id, false);
        }
        break;
    }
    case Arg::Kind::Constant:
        if (a.token == prog::TokenByte(Token::ProjectConstant) && !ec::core::find_constant(ctx.proj, a.id)) {
            if (const u32 mapped = reconnect.resolve_constant_id(ctx.proj, a.id)) {
                a.id = mapped;
            } else {
                const auto* saved = ctx.proj.lostProgram.FindSavedName(a.id);
                std::string reason = "未找到工程常量：" + std::to_string(a.id);
                if (saved && !saved->name.empty()) {
                    if (reconnect.is_ambiguous_constant(a.id, saved->name))
                        reason += "（" + saved->name + "，存在多个同名候选，无法自动重连）";
                    else
                        reason += "（" + saved->name + "）";
                }
                mark_degraded(std::move(reason), a.id, false);
            }
        } else if (a.token == prog::TokenByte(Token::SubprogramAddress) && !ctx.proj.program.FindHandler(a.id)) {
            if (const u32 mapped = reconnect.resolve_handler_id(ctx.proj, a.id, handler.assembly, false)) {
                a.id = mapped;
            } else {
                const auto* saved = ctx.proj.lostProgram.FindSavedName(a.id);
                std::string reason = "未找到子程序指针引用：" + std::to_string(a.id);
                if (saved && !saved->name.empty()) {
                    const auto cands = reconnect.collect_handler_candidates(saved->name, handler.assembly, false);
                    if (cands.size() >= 2)
                        reason += "（" + saved->name + "，" +
                                  reconnect.format_ambiguous_handler_hint(ctx.proj, cands, handler.assembly) + "）";
                    else
                        reason += "（" + saved->name + "）";
                }
                mark_degraded(std::move(reason), a.id, false);
            }
        }
        break;
    case Arg::Kind::Call:
        if (a.callOffset >= row_offset) {
            if (const auto it = reconnected_nested.find(a.callOffset - row_offset);
                it != reconnected_nested.end())
                a.command = it->second;
        }
        break;
    case Arg::Kind::Member:
        if ((a.owner & 0x0F000000u) == 0x02000000u) {
            const sec::Form* form_owner = ec::core::find_form(ctx.proj, a.owner);
            if (!form_owner) {
                if (const u32 remapped_form = reconnect.resolve_form_id(ctx.proj, a.owner))
                    form_owner = ec::core::find_form(ctx.proj, remapped_form);
            }
            if (form_owner) {
                a.owner = form_owner->id;
                if (const u32 mapped_child = reconnect.resolve_form_child_member(ctx.proj, *form_owner, a.id))
                    a.id = mapped_child;
                else if (const auto* live_var = SavedReconnect::resolve_form_assembly_var(ctx.proj, *form_owner, a.id))
                    a.id = live_var->id;
            }
        } else if (const u32 remapped_owner = reconnect.remap_type_id(a.owner)) {
            if (const u32 mapped_member = reconnect.resolve_member_on_remapped_owner(
                    ctx.proj, remapped_owner, a.id)) {
                a.owner = remapped_owner;
                a.id = mapped_member;
            }
        }
        break;
    case Arg::Kind::Other:
        if (a.token != prog::TokenByte(Token::ArrayLiteralBegin) && a.token != prog::TokenByte(Token::SdkTypeElement))
            mark_degraded("语句包含未识别的表达式或类型元素。");
        break;
    default:
        break;
    }
    for (auto* list : {&a.receiver, &a.args, &a.accessors})
        for (auto& item : *list)
            if (auto r = check_argument_references(item); !r) return r;
    return {};
}

// Pass 2: once the whole row is known to fall back to pending text
// (`!complete`), verify and normalize every literal in the row.
Result Resolver::prepare_pending_literals(Arg& a) {
    if (prog::IsAbsentArgument(a)) return {};
    switch (a.kind) {
    case Arg::Kind::ByteSet:
        return std::unexpected("二进制字节集字面量不能作为显示占位符写回。");
    case Arg::Kind::Text:
        if (a.text.find_first_of("\r\n") != std::string::npos ||
            (a.text.find('\0') != std::string::npos && a.text.find('\0') + 1 != a.text.size()) ||
            (a.text.contains('"') && a.text.contains("”")))
            return std::unexpected("文本字面量无法无损还原，请先转为资源常量。");
        break;
    case Arg::Kind::Number:
        // The display formatter uses ten significant digits. Archive source must round-trip the double.
        if (a.token == prog::TokenByte(Token::NumberLiteral)) {
            char buffer[64];
            const auto r = std::to_chars(buffer, buffer + sizeof(buffer), a.number);
            if (!std::isfinite(a.number) || r.ec != std::errc{})
                return std::unexpected("无法将特殊数值无损还原为源码。");
            a.text.assign(buffer, r.ptr);
        }
        break;
    case Arg::Kind::DateTime: {
        const auto seconds = a.number * 86400.0;
        if (!std::isfinite(a.number) || a.number < -657434 || a.number >= 2958466 ||
            std::abs(seconds - std::round(seconds)) > 0.00005)
            return std::unexpected("日期时间超出可表示范围或含不足一秒的精度。");
        break;
    }
    default:
        break;
    }
    for (auto* list : {&a.receiver, &a.args, &a.accessors})
        for (auto& item : *list)
            if (auto r = prepare_pending_literals(item); !r) return r;
    return {};
}

} // namespace migrate::stmt_detail
