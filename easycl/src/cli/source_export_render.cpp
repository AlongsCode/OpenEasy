#include "source_export_internal.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/remap.hpp"
#include "easyc/program/statement.hpp"

#include <cstdlib>
#include <ostream>
#include <span>

namespace easyc::cli::source_export_detail {

easy_lang::ResolvedCommandDisplay EasyclFormatResolver::resolve_command(
    std::uint16_t library_slot,
    std::uint32_t command_id,
    bool has_receiver) const {
    auto disp = sdk_.CommandDisplay(library_slot, command_id);
    if (!has_receiver && disp.found && !disp.name.empty() &&
        !LazySdkMetadata::IsCoreSyntaxCommand(library_slot, command_id, disp.syntax_key) &&
        sdk_.IsGlobalCommand(library_slot, command_id)) {
        const std::string low = LowerAsciiCopy(disp.name);
        bool conflict = sdk_.HasOtherGlobalCommand(library_slot, command_id, disp.name) ||
                        symbols_.localDllNamesLow.contains(low) ||
                        symbols_.importedDllNamesLow.contains(low);
        if (!conflict && curAsmId_ != 0u) {
            if (const auto ait = symbols_.asmHandlerNamesLow.find(curAsmId_);
                ait != symbols_.asmHandlerNamesLow.end() && ait->second.contains(low)) {
                conflict = true;
            }
        }
        if (!conflict) {
            if (const auto hit = symbols_.callableHandlersByLow.find(low);
                hit != symbols_.callableHandlersByLow.end()) {
                for (const auto* h : hit->second) {
                    const auto oit = symbols_.assemblyById.find(h->assembly);
                    const Assembly* owner = (oit != symbols_.assemblyById.end()) ? oit->second : nullptr;
                    auto modIdx = symbols_.FindModuleIndexForId(h->id);
                    if (!modIdx && owner)
                        modIdx = symbols_.FindModuleIndexForId(owner->id);
                    const bool imp = modIdx.has_value() || (owner && owner->name == "__HIDDEN_TEMP_MOD__");
                    const bool winPriv = !imp && owner && owner->IsWindow() && !h->IsPublic();
                    if (!winPriv) {
                        conflict = true;
                        break;
                    }
                }
            }
        }
        if (conflict) {
            const std::string qual = sdk_.LibraryQualifier(library_slot);
            if (!qual.empty())
                return {qual + "::" + disp.name, 0u, true};
        }
    }
    return disp;
}

std::string EasyclFormatResolver::resolve_symbol(std::uint32_t id) const {
    if (const auto* found = symbols_.FindName(id))
        return *found;
    if (const auto* unit = symbols_.FindUnit(id))
        return *unit;
    return HexId(id);
}

std::string EasyclFormatResolver::resolve_unit_or_form(std::uint32_t id) const {
    return resolve_symbol(id);
}

std::string EasyclFormatResolver::resolve_member(std::uint32_t owner_type, std::uint32_t member_id) const {
    return resolve_property(owner_type, member_id).name;
}

easy_lang::ResolvedMemberDisplay EasyclFormatResolver::resolve_property(
    std::uint32_t owner_type, std::uint32_t member_id) const {
    if ((member_id & 0x0F000000u) == 0x06000000u) {
        if (const auto* unit = symbols_.FindUnit(member_id))
            return {*unit, symbols_.FindType(member_id)};
        return {"组件_" + HexId(member_id), 0u};
    }
    if ((member_id & 0xFF000000u) != 0u) {
        if (const auto* name = symbols_.FindName(member_id))
            return {*name, symbols_.FindType(member_id)};
    }
    u32 ownerType = owner_type;
    if ((owner_type & 0xF0000000u) == 0x50000000u) {
        if (auto it = symbols_.formUnitTypes.find(owner_type); it != symbols_.formUnitTypes.end())
            ownerType = it->second;
    }
    if (auto prop = sdk_.PropertyOrElementDisplay(ownerType, member_id); !prop.name.empty())
        return prop;
    if ((owner_type & 0xF0000000u) == 0x50000000u || (owner_type & 0xC0000000u) == 0u)
        return {"属性" + std::to_string(member_id), 0u};
    return {"成员_" + HexId(member_id), 0u};
}

std::string EasyclFormatResolver::resolve_constant(std::uint32_t const_id) const {
    if (auto it = symbols_.constants.find(const_id); it != symbols_.constants.end())
        return it->second;
    if (const auto* name = symbols_.FindName(const_id))
        return *name;
    return "常量_" + HexId(const_id);
}

std::string EasyclFormatResolver::resolve_library_constant(std::uint32_t encoded_id) const {
    std::string nm = sdk_.LibraryConstantName(encoded_id);
    if (nm.size() > 1u && nm.front() == '#') {
        const std::string_view bare = std::string_view(nm).substr(1u);
        const u32 slot1 = encoded_id & 0xFFFFu;
        if (slot1 > 0u &&
            (symbols_.projectConstNamesLow.contains(LowerAsciiCopy(bare)) ||
             sdk_.HasOtherLibraryConst(encoded_id, bare))) {
            const std::string qual = sdk_.LibraryQualifier(slot1 - 1u);
            if (!qual.empty())
                return "#" + qual + "::" + std::string(bare);
        }
    }
    return nm;
}

std::string EasyclFormatResolver::resolve_sdk_type_element(std::uint32_t owner_type, std::uint32_t elem_id) const {
    return sdk_.SdkElementName(owner_type, elem_id);
}

std::string EasyclFormatResolver::resolve_handler(std::uint32_t handler_id) const {
    if (const auto hit = symbols_.handlerById.find(handler_id);
        hit != symbols_.handlerById.end() && hit->second && !hit->second->name.empty()) {
        const Handler* h = hit->second;
        const auto oit = symbols_.assemblyById.find(h->assembly);
        const Assembly* owner = (oit != symbols_.assemblyById.end()) ? oit->second : nullptr;
        if (!owner || owner->IsClass())
            return h->name;

        auto modIdx = symbols_.FindModuleIndexForId(h->id);
        if (!modIdx)
            modIdx = symbols_.FindModuleIndexForId(owner->id);
        const bool imported = modIdx.has_value() || owner->name == "__HIDDEN_TEMP_MOD__";
        const std::string qual = imported
            ? (modIdx ? symbols_.ModuleQualifierForIndex(*modIdx) : std::string{})
            : owner->name;

        const std::string low = LowerAsciiCopy(h->name);
        const bool sameAsm = (curAsmId_ != 0u && h->assembly == curAsmId_);
        bool needsQual = sdk_.HasGlobalCommand(h->name);
        if (!needsQual && !sameAsm && curAsmId_ != 0u) {
            if (const auto ait = symbols_.asmHandlerNamesLow.find(curAsmId_);
                ait != symbols_.asmHandlerNamesLow.end() && ait->second.contains(low)) {
                needsQual = true;
            }
        }
        if (!needsQual && !sameAsm &&
            (symbols_.localDllNamesLow.contains(low) || symbols_.importedDllNamesLow.contains(low))) {
            needsQual = true;
        }
        if (!needsQual && !sameAsm) {
            if (const auto cit = symbols_.callableHandlersByLow.find(low);
                cit != symbols_.callableHandlersByLow.end()) {
                const bool hWinPriv = !imported && owner->IsWindow() && !h->IsPublic();
                for (const auto* h2 : cit->second) {
                    if (h2->id == h->id)
                        continue;
                    const auto o2it = symbols_.assemblyById.find(h2->assembly);
                    const Assembly* o2 = (o2it != symbols_.assemblyById.end()) ? o2it->second : nullptr;
                    auto mod2 = symbols_.FindModuleIndexForId(h2->id);
                    if (!mod2 && o2)
                        mod2 = symbols_.FindModuleIndexForId(o2->id);
                    if (modIdx && mod2 && *modIdx == *mod2)
                        continue;
                    const bool h2Imp = mod2.has_value() || (o2 && o2->name == "__HIDDEN_TEMP_MOD__");
                    const bool h2WinPriv = !h2Imp && o2 && o2->IsWindow() && !h2->IsPublic();
                    if (!h2WinPriv || hWinPriv) {
                        needsQual = true;
                        break;
                    }
                }
            }
        }
        if (needsQual && !qual.empty())
            return qual + "::" + h->name;
        return h->name;
    }
    if (auto it = symbols_.handlers.find(handler_id); it != symbols_.handlers.end())
        return it->second;
    if (const auto* name = symbols_.FindName(handler_id))
        return *name;
    return "子程序_" + HexId(handler_id);
}

std::string EasyclFormatResolver::resolve_dll_command(std::uint32_t dll_id) const {
    if (const auto dit = symbols_.dllById.find(dll_id);
        dit != symbols_.dllById.end() && dit->second && !dit->second->name.empty()) {
        const DllCommand* d = dit->second;
        if (d->IsHidden()) {
            if (const auto modIdx = symbols_.FindModuleIndexForId(d->id)) {
                const std::string low = LowerAsciiCopy(d->name);
                bool needsQual = symbols_.localDllNamesLow.contains(low) || sdk_.HasGlobalCommand(d->name);
                if (!needsQual && curAsmId_ != 0u) {
                    if (const auto ait = symbols_.asmHandlerNamesLow.find(curAsmId_);
                        ait != symbols_.asmHandlerNamesLow.end() && ait->second.contains(low)) {
                        needsQual = true;
                    }
                }
                if (!needsQual) {
                    if (const auto cit = symbols_.callableHandlersByLow.find(low);
                        cit != symbols_.callableHandlersByLow.end() && !cit->second.empty()) {
                        needsQual = true;
                    }
                }
                if (needsQual) {
                    const std::string qual = symbols_.ModuleQualifierForIndex(*modIdx);
                    if (!qual.empty())
                        return qual + "::" + d->name;
                }
            }
        }
        return d->name;
    }
    if (auto it = symbols_.dllCommands.find(dll_id); it != symbols_.dllCommands.end())
        return it->second;
    if (const auto* name = symbols_.FindName(dll_id))
        return *name;
    return "DLL命令_" + HexId(dll_id);
}

bool EasyclFormatResolver::is_json_command(std::uint16_t library_slot, std::uint32_t command_id,
                                           std::string* out_kind) const {
    if (library_slot == 0u && command_id == 750u) {
        if (out_kind) *out_kind = "object";
        return true;
    }
    if (library_slot == 0u && command_id == 751u) {
        if (out_kind) *out_kind = "array";
        return true;
    }
    return false;
}

std::uint32_t EasyclFormatResolver::resolve_symbol_type(std::uint32_t id) const {
    return symbols_.FindType(id);
}

bool EasyclFormatResolver::is_implicit_form_root(std::uint32_t id) const {
    return symbols_.IsImplicitFormRoot(id);
}

easy_lang::StatementFormatOptions SourceViewFormatOptions() {
    easy_lang::StatementFormatOptions opts;
    opts.use_fullwidth_assign = false;
    opts.use_fullwidth_operators = false;
    opts.use_fullwidth_comma = false;
    opts.dot_control_keywords = false;
    opts.prefer_smart_quotes = false;
    opts.indent_blocks = true;
    opts.indent_unit = "    ";
    opts.base_indent_level = 0;
    opts.preserve_comment_prefix = true;
    opts.emit_blank_lines = true;
    opts.include_masked = true;
    opts.double_high_precision = false;
    opts.space_before_index = false;
    opts.close_unclosed_blocks = false;
    return opts;
}

easy_lang::StatementFormatOptions EzExportFormatOptions() {
    easy_lang::StatementFormatOptions opts;
    opts.base_indent_level = 1;
    opts.emit_blank_lines = false;
    opts.double_high_precision = true;
    return opts;
}

std::string SourceRenderer::FormatVariableLine(const char* prefix, const Variable& v, bool includePublicFlag) {
    std::string line = std::string(prefix) + " " + v.name + ", " + sdk_.TypeName(v.type);
    std::string flags;
    if (includePublicFlag && (v.flags & 0x01u) != 0)
        flags += "公开";
    if ((v.flags & 0x02u) != 0) {
        if (!flags.empty()) flags += " ";
        flags += "参考";
    }
    if ((v.flags & 0x04u) != 0) {
        if (!flags.empty()) flags += " ";
        flags += "可空";
    }
    if ((v.flags & 0x08u) != 0) {
        if (!flags.empty()) flags += " ";
        flags += "数组";
    }
    if ((v.flags & 0x01u) != 0 && !includePublicFlag) {
        // 局部变量 bit0 = 静态
        if (!flags.empty()) flags += " ";
        flags += "静态";
    }
    const std::string dims = FormatArrayDims(v);
    if (!flags.empty() || !dims.empty() || !v.remark.empty())
        line += ", " + flags;
    if (!dims.empty() || !v.remark.empty())
        line += ", \"" + dims + "\"";
    if (!v.remark.empty())
        line += ", " + v.remark;
    return line;
}

std::string SourceRenderer::FormatHandlerSignature(const Handler& h) {
    std::string line = ".子程序 " + (h.name.empty() ? HexId(h.id) : h.name);
    const std::string ret = sdk_.TypeName(h.resultType);
    const std::string pub = h.IsPublic() ? "公开" : "";
    if (!ret.empty() || !pub.empty() || !h.remark.empty())
        line += ", " + ret;
    if (!pub.empty() || !h.remark.empty())
        line += ", " + pub;
    if (!h.remark.empty())
        line += ", " + h.remark;
    return line;
}

std::vector<Statement> SourceRenderer::DecodeHandlerForSource(const Handler& h, std::string& decodeError) const {
    const auto* idMap = view_.model ? view_.model->FindHandlerIdMap(h.id) : nullptr;
    const text::Charset hcs = h.sourceCharset != text::Charset::Unknown ? h.sourceCharset : view_.charset;
    const std::span<const u8> stream(h.code.statements.data(), h.code.statements.size());
    std::vector<Statement> statements;
    if (auto decoded = eobjparse::program::DecodeStatementsForSource(stream, hcs)) {
        statements = std::move(*decoded);
        if (idMap) {
            for (auto& st : statements)
                program::ApplyIdMap(st, *idMap);
        }
    } else {
        auto byLine = program::DecodeHandlerStatementsByLine(h, hcs, idMap);
        statements = std::move(byLine.statements);
        if (!byLine.failures.empty())
            decodeError = byLine.failures.front().ToString();
        else
            decodeError = FromEobjparse(decoded.error()).ToString();
    }
    return statements;
}

RenderedHandler SourceRenderer::RenderHandler(const Handler& h, const Assembly* owner,
                                              const easy_lang::StatementFormatOptions& opts) {
    RenderedHandler out;
    out.handler = &h;
    out.assembly = owner;
    out.signature = FormatHandlerSignature(h);
    resolver_.SetCurrentAssembly(h.assembly);
    const std::vector<Statement> statements = DecodeHandlerForSource(h, out.decodeError);
    out.lines = easy_lang::format_handler_lines(statements, resolver_, opts);
    return out;
}

std::vector<std::string> SourceRenderer::RenderHandlerBodyForEz(const Handler& h) const {
    std::string decodeError;
    resolver_.SetCurrentAssembly(h.assembly);
    const std::vector<Statement> statements = DecodeHandlerForSource(h, decodeError);
    return easy_lang::format_handler_body(statements, resolver_, EzExportFormatOptions());
}

JsonDoc::JsonDoc() : doc(yyjson_mut_doc_new(nullptr)) {
    if (doc) {
        root = yyjson_mut_obj(doc);
        yyjson_mut_doc_set_root(doc, root);
    }
}

JsonDoc::~JsonDoc() {
    if (doc) yyjson_mut_doc_free(doc);
}

void JsonDoc::AddStr(yyjson_mut_val* obj, const char* key, std::string_view value) const {
    yyjson_mut_obj_add_strncpy(doc, obj, key, value.data(), value.size());
}

void JsonDoc::PushStr(yyjson_mut_val* arr, std::string_view value) const {
    yyjson_mut_arr_add_strncpy(doc, arr, value.data(), value.size());
}

void JsonDoc::AddU64(yyjson_mut_val* obj, const char* key, std::uint64_t value) const {
    yyjson_mut_obj_add_uint(doc, obj, key, value);
}

void JsonDoc::AddI64(yyjson_mut_val* obj, const char* key, std::int64_t value) const {
    yyjson_mut_obj_add_int(doc, obj, key, value);
}

void JsonDoc::AddBool(yyjson_mut_val* obj, const char* key, bool value) const {
    yyjson_mut_obj_add_bool(doc, obj, key, value);
}

std::string JsonDoc::Write() const {
    if (!doc) return "{}\n";
    std::size_t len = 0;
    char* raw = yyjson_mut_write_opts(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
    if (!raw) return "{}\n";
    std::string out(raw, len);
    std::free(raw);
    if (out.empty() || out.back() != '\n')
        out.push_back('\n');
    return out;
}

void PrintFormBlock(std::ostream& out, const Form& f, LazySdkMetadata& sdk,
                    const easyc::project::EventHandlers* events) {
    out << ".窗口 " << f.DisplayName() << "  ' id=" << HexId(f.id);
    if (!f.remark.empty())
        out << "  " << f.remark;
    out << '\n';
    for (const auto& u : f.units) {
        out << "  .组件 " << (u.name.empty() ? HexId(u.id) : u.name)
            << ", " << sdk.TypeName(u.dataType);
        if (u.complete) {
            out << ", 位置=(" << u.left << "," << u.top << "), 尺寸=" << u.width << "x" << u.height;
            if (u.parent != 0)
                out << ", 父=" << HexId(u.parent);
            if (!u.tag.empty())
                out << ", 标记=" << QuoteEasyText(u.tag);
        }
        if (!u.remark.empty())
            out << "  ' " << u.remark;
        out << '\n';
    }
    for (const auto& m : f.menus) {
        out << "  .菜单 " << (m.name.empty() ? HexId(m.id) : m.name);
        if (!m.caption.empty())
            out << ", 标题=" << QuoteEasyText(m.caption);
        out << '\n';
    }
    if (events) {
        for (const auto& b : events->bindings) {
            if (b.formId != f.id)
                continue;
            out << "  .事件绑定 " << b.unitName << "." << b.eventName
                << " -> " << HexId(b.handlerId) << '\n';
        }
    }
}

yyjson_mut_val* BuildFormJson(const JsonDoc& j, const Form& f, LazySdkMetadata& sdk,
                              const SymbolTable& symbols,
                              const easyc::project::EventHandlers* events) {
    yyjson_mut_val* fObj = yyjson_mut_obj(j.doc);
    j.AddStr(fObj, "id", HexId(f.id));
    j.AddStr(fObj, "name", f.DisplayName());
    if (!f.remark.empty()) j.AddStr(fObj, "remark", f.remark);

    yyjson_mut_val* unitsArr = yyjson_mut_obj_add_arr(j.doc, fObj, "units");
    for (const auto& u : f.units) {
        yyjson_mut_val* uObj = yyjson_mut_arr_add_obj(j.doc, unitsArr);
        j.AddStr(uObj, "id", HexId(u.id));
        j.AddStr(uObj, "name", u.name);
        j.AddStr(uObj, "typeId", HexId(u.dataType));
        j.AddStr(uObj, "type", sdk.TypeName(u.dataType));
        if (u.complete) {
            j.AddI64(uObj, "left", u.left);
            j.AddI64(uObj, "top", u.top);
            j.AddI64(uObj, "width", u.width);
            j.AddI64(uObj, "height", u.height);
            if (u.parent != 0) j.AddStr(uObj, "parent", HexId(u.parent));
            if (!u.tag.empty()) j.AddStr(uObj, "tag", u.tag);
        }
        if (!u.remark.empty()) j.AddStr(uObj, "remark", u.remark);
    }

    yyjson_mut_val* eventsArr = yyjson_mut_obj_add_arr(j.doc, fObj, "events");
    if (events) {
        for (const auto& b : events->bindings) {
            if (b.formId != f.id)
                continue;
            yyjson_mut_val* eObj = yyjson_mut_arr_add_obj(j.doc, eventsArr);
            j.AddStr(eObj, "unit", b.unitName);
            j.AddStr(eObj, "event", b.eventName);
            j.AddStr(eObj, "handlerId", HexId(b.handlerId));
            if (auto it = symbols.handlers.find(b.handlerId); it != symbols.handlers.end())
                j.AddStr(eObj, "handler", it->second);
        }
    }
    return fObj;
}

}  // namespace easyc::cli::source_export_detail
