#include "saved_statement_internal.hpp"
#include "easyc/command/builtin.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/util/reader.hpp"
#include "easyc/util/text.hpp"
#include "edk/ids.hpp"
#include "edk/universal_event.hpp"
#include "eobjparse/binary_io.hpp"

#include <algorithm>
#include <stdexcept>

namespace easyc::codegen {
namespace {

namespace abi = edk::abi;
using namespace saved_statement_detail;

bool isDesignOnlyUniversalProp(std::string_view eg, abi::PropertyState st, bool write) {
    if (edk::universal::design_property(eg, st)) return true;
    if (write && abi::HasFlag(st, abi::PropertyState::ReadOnly)) return true;
    return false;
}

int findLibraryCommand(const abi::lib_info& lib, std::string_view symbol) {
    for (int i = 0; i < lib.m_nCmdCount; ++i) {
        if (sdkName(symbol, lib.m_pBeginCmdInfo[i], lib)) return i;
    }
    return -1;
}

const char* universalGetterSymbol(abi::PropertyKind kind) {
    switch (abi::UnitPropertyDataType(kind)) {
    case abi::sdt_text:   return "GetTextProp";
    case abi::sdt_int:    return "GetIntProp";
    case abi::sdt_double: return "GetDoubleProp";
    case abi::sdt_bool:   return "GetBoolProp";
    default:              return "GetProp";
    }
}

// Window and page names both become UTF-8 strings in the FNE ABI. Check
// typed references before lowering, including calls inside conditions.
void validateDesignCalls(const Names& names, std::span<const u8> record) {
    namespace tok = eobjparse::program;
    using Arg = tok::Argument;
    auto check = [&](u16 slot, u32 index, const std::vector<Arg>& args) {
        if (slot >= names.libraries.size()) return;
        const auto* lib = names.libraries[slot];
        if (!lib || !lib->m_szGuid || !edk::runtime::same_id(lib->m_szGuid, abi::kAlGuiLibraryGuid) ||
            index >= static_cast<u32>(lib->m_nCmdCount)) return;
        const auto& cmd = lib->m_pBeginCmdInfo[index];
        if (!cmd.m_szEgName || cmd.m_shtCategory == -1) return;
        const std::string_view symbol(cmd.m_szEgName);
        const bool page = symbol == "PushPage" || symbol == "ReplacePage" || symbol == "ResetPage";
        if (!page && symbol != "LoadWin" && symbol != "DestroyDesign") return;
        const size_t count = symbol == "LoadWin" ? 2 : 1;
        for (size_t i = 0; i < count && i < args.size(); ++i) {
            const auto& arg = args[i];
            if (arg.kind != Arg::Kind::Variable || !arg.accessors.empty()) continue;
            const auto target = std::ranges::find(names.controls, arg.id, &eobjparse::universal::Control::id);
            if (target == names.controls.end()) continue; // Dynamic text is checked by the runtime.
            if (!target->is_window || (target->tag == "page") != page)
                throw std::runtime_error(target->name + (page ? " 不是页面，请指定页面。" : " 不是窗口，请指定窗口。"));
        }
    };
    auto visit = [&](auto&& self, const Arg& arg) -> void {
        if (arg.kind == Arg::Kind::Call) check(arg.library, arg.command, arg.args);
        for (const auto& nested : arg.args) self(self, nested);
        for (const auto& nested : arg.accessors) self(self, nested);
        for (const auto& nested : arg.receiver) self(self, nested);
    };
    const auto rows = tok::DecodeStatements(record, names.sourceCharset);
    if (!rows) throw std::runtime_error("无法分析窗口或页面引用");
    for (const auto& row : *rows) {
        if (row.hasCall) check(row.library, row.command, row.arguments);
        visit(visit, row.receiver);
        for (const auto& arg : row.arguments) visit(visit, arg);
    }
}

std::string formatSavedStatementError(int errorCode, std::string_view symbol, std::string_view detail) {
    const std::string sym(symbol);
    std::string msg;
    switch (errorCode) {
    case 27:
        msg = sym.empty()
            ? "找不到指定的子程序名称（无法获取子程序地址，请检查拼写或所属程序集）"
            : "找不到子程序“" + sym + "”（无法获取子程序地址，请检查拼写、所属程序集或模块引用）";
        break;
    case 30:
        msg = sym.empty()
            ? "找不到指定的变量、窗口或组件名称（请检查是否已定义）"
            : "找不到变量、窗口或组件“" + sym + "”（请检查是否已声明、作用域是否正确或拼写有误）";
        break;
    case 34:
        msg = sym.empty()
            ? "找不到指定的对象成员或属性"
            : "找不到对象成员或属性“" + sym + "”（请检查自定义数据类型成员名或组件属性名）";
        break;
    case 36:
        msg = sym.empty()
            ? "找不到指定的对象方法"
            : "找不到对象方法“" + sym + "”（请检查对象类型或所属支持库）";
        break;
    case 37:
        msg = sym.empty()
            ? "找不到指定的命令、子程序或 DLL 命令"
            : "找不到命令、子程序或 DLL 命令“" + sym + "”（请检查拼写，或确认所需支持库/模块已引用）";
        break;
    case 55:
        msg = sym.empty()
            ? "找不到指定的常量或资源名称"
            : "找不到常量或资源“#" + sym + "”（请检查常量表、资源表或支持库引用）";
        break;
    default:
        if (!detail.empty())
            msg = std::string(detail);
        else if (!sym.empty())
            msg = "语句中的符号“" + sym + "”无法解析或语法有误";
        else
            msg = "语句语法有误或无法编译";
        break;
    }
    if (errorCode > 0)
        msg += "（错误 " + std::to_string(errorCode) + "）";
    return msg;
}

// Resolve the property through the FNE type table first. Only then replace
// the bound operands in the build copy. Local variables, strings, comments
// and other libraries' properties never participate in this transformation.
void lowerControlProperties(Names& names, edk::bytes& record, u16 syntax) {
    namespace tok = eobjparse::program;
    program::HandlerCode code;
    code.statements = record;
    code.statements[0] = tok::TokenByte(tok::Token::CallStatement);
    if (!program::ReindexHandlerCode(code))
        throw std::runtime_error("无法分析组件属性引用");
    const std::span<const u8> bytes{record.data(), record.size()};
    auto refs = tok::DecodeVariableReferences(
        {code.variableReferences.data(), code.variableReferences.size()}, bytes, names.sourceCharset);
    std::ranges::sort(refs, {}, &tok::VariableReference::streamOffset);
    const size_t comment = tok::kCallFirstTextDataOffset + ReadU32At(bytes, tok::kCallFirstTextLenOffset);
    const size_t first = comment + sizeof(u32) + ReadU32At(bytes, comment) + 1;
    const bool assign = syntax == static_cast<u16>(command::ReservedCode::Assign);
    eobjparse::ByteWriter out;
    size_t copied = 0;
    bool checkedDesigns = false;
    for (const auto& ref : refs) {
        const auto kind = ref.variableId & ~edk::ids::kLow24Mask;
        if (kind != edk::ids::kKindForm && kind != edk::ids::kKindFormUnit) continue;
        const auto symbol = std::ranges::find(names.controls, ref.variableId, &eobjparse::universal::Control::id);
        if (!ref.valid || symbol == names.controls.end())
            throw std::runtime_error("组件引用无效");
        const auto& unit = *symbol;
        const auto& chain = ref.chain.accessors;
        const size_t at = ref.streamOffset;
        const bool write = assign && at == first;
        const auto encodedKey = text::EncodeFromUtf8(unit.key, names.sourceCharset);
        auto emitKey = [&] {
            out.U8(tok::TokenByte(tok::Token::TextLiteral));
            out.U32(u32(encodedKey.size() + 1));
            out.ZeroTerminatedRaw(encodedKey);
        };
        // A bare design symbol (e.g. 载入 (窗口1, 主界面, 假)) is a
        // reference to a registered window, page or component.
        if (chain.empty() && ref.kind == tok::VariableReferenceKind::ArgumentVariable) {
            if (!checkedDesigns) {
                validateDesignCalls(names, bytes);
                checkedDesigns = true;
            }
            constexpr size_t bare = 3 * sizeof(u8) + sizeof(u32);
            if (write || at < copied || at + bare > bytes.size() ||
                bytes[at + bare - 1] != tok::TokenByte(tok::Token::ReferenceEnd))
                throw std::runtime_error("窗口或组件引用无效：" + unit.name);
            out.Raw(bytes.subspan(copied, at - copied));
            emitKey();
            copied = at + bare;
            continue;
        }
        if (unit.is_window || ref.kind != tok::VariableReferenceKind::ArgumentVariable || chain.size() != 1 ||
            chain[0].kind != tok::Argument::Kind::Member || chain[0].owner != unit.type)
            throw std::runtime_error("请指定组件属性：" + unit.name);
        const auto* type = sdkRecord(names, unit.type);
        const auto member = chain[0].id;
        if (!type || !member || member > u32(type->m_nPropertyCount)) throw std::runtime_error("组件属性无效");
        const auto& prop = type->m_pPropertyBegin[member - 1];
        const std::string_view propKey = prop.m_szEgName ? std::string_view(prop.m_szEgName) : std::string_view{};
        if (isDesignOnlyUniversalProp(propKey, prop.m_wState, write))
            throw std::runtime_error(unit.name + " 的此属性只能在设计时设置");
        u16 slot = static_cast<u16>((unit.type >> 16) - 1);
        auto resolvePropCmd = [&](u16 candidateSlot, int& outCmd, bool& outPassKey) -> bool {
            if (candidateSlot >= names.libraries.size() || !names.libraries[candidateSlot]) return false;
            const auto& lib = *names.libraries[candidateSlot];
            outPassKey = true;
            if (write) {
                outCmd = findLibraryCommand(lib, "SetProp");
                if (outCmd < 0 && propKey == "text") {
                    outCmd = findLibraryCommand(lib, "SetText");
                    outPassKey = false;
                }
            } else {
                outCmd = findLibraryCommand(lib, universalGetterSymbol(prop.m_shtType));
                if (outCmd < 0 && propKey == "text") {
                    outCmd = findLibraryCommand(lib, "GetText");
                    outPassKey = false;
                }
            }
            return outCmd >= 0;
        };
        int cmd = -1;
        bool passPropKey = true;
        if (!resolvePropCmd(slot, cmd, passPropKey)) {
            // 第三方全平台组件库可复用宿主 AlGUI 支持库的统一 SetProp / Get*Prop 命令
            for (size_t l = 0; l < names.libraries.size(); ++l) {
                if (!names.libraries[l] || !names.libraries[l]->m_szGuid) continue;
                if (edk::runtime::same_id(names.libraries[l]->m_szGuid, abi::kAlGuiLibraryGuid)) {
                    if (resolvePropCmd(static_cast<u16>(l), cmd, passPropKey)) {
                        slot = static_cast<u16>(l);
                        break;
                    }
                }
            }
        }
        if (cmd < 0) throw std::runtime_error("当前全平台界面支持库缺少组件属性读写接口");
        // A direct unit reference has one member and no subscript.
        constexpr size_t size = 4 * sizeof(u8) + 3 * sizeof(u32);
        if (at < copied || at + size > bytes.size() || bytes[at + size - 1] != tok::TokenByte(tok::Token::ReferenceEnd))
            throw std::runtime_error("组件属性引用格式无效");
        if (write) {
            out.U8(bytes[0]);
            out.U32(u32(cmd));
            out.U16(slot);
            out.Raw(bytes.subspan(tok::kCallFlagsOffset, first - tok::kCallFlagsOffset));
        } else {
            out.Raw(bytes.subspan(copied, at - copied));
            out.U8(tok::TokenByte(tok::Token::CallExpression));
            out.U32(u32(cmd));
            out.U16(slot);
            out.U16(0);
            out.U32(0);
            out.U32(0);
            out.U8(tok::TokenByte(tok::Token::NoCallTarget));
        }
        emitKey();
        if (passPropKey) {
            const auto encodedProp = text::EncodeFromUtf8(propKey, names.sourceCharset);
            out.U8(tok::TokenByte(tok::Token::TextLiteral));
            out.U32(u32(encodedProp.size() + 1));
            out.ZeroTerminatedRaw(encodedProp);
        }
        if (!write) out.U8(tok::TokenByte(tok::Token::ArgumentsEnd));
        copied = at + size;
    }
    if (!copied) throw std::runtime_error("未解析组件属性");
    out.Raw(bytes.subspan(copied));
    record.assign(out.buffer.data(), out.buffer.size());
}

} // namespace

edk::bytes CompileSavedStatement(const program::ProgramModel &program, const program::Handler &handler,
                                 const eobjparse::sections::ProgramResource &resources,
                                 const std::vector<const abi::lib_info *> &libraries,
                                 std::string_view source, text::Charset charset, u8 originalTag, u16 flags,
                                 const std::map<u32, std::string>& importedHandlers,
                                 project::TargetAvailability target,
                                 const std::vector<eobjparse::universal::Control>& controls,
                                 const std::set<u32>* importedPublicHandlers,
                                 const ImportedDeclarationVisibility* importedDecls) {
    if (source.find('\0') != std::string_view::npos)
        throw std::runtime_error("语句包含非法空字符，无法编译");

    Names names{program, handler, resources, libraries, charset, importedHandlers, importedPublicHandlers, importedDecls, target, {}, controls};
    EasyclStatementCompileEnv env(names);

    easy_lang::StatementCompileOptions opts;
    opts.target_charset = charset;
    opts.preserved_flags = flags;
    opts.flags_preserve_mask = 0x8784u;
    opts.legacy_compat = true;
    opts.allow_slash_comments = true;
    opts.check_arity_overflow = true;
    opts.flatten_vararg_ops = true;

    const std::string sourceUtf8 =
        (charset == text::Charset::Utf8 || charset == text::Charset::Ascii)
            ? std::string(source)
            : text::DecodeToUtf8(source, charset);

    auto compiled = easy_lang::compile_statement_record(env, sourceUtf8, opts);
    if (!compiled.ok) {
        if (!names.unresolvedReference.empty() && names.unresolvedReference == names.lastName)
            throw std::runtime_error(std::string(target.android ? "Android" : "Linux") + " 目标下找不到名称“" + names.lastName +
                "”。引用 Win32 窗口或组件时，请为代码设置 Windows 启用条件。");
        const std::string &symbol = !compiled.failing_symbol.empty() ? compiled.failing_symbol : names.lastName;
        throw std::runtime_error(formatSavedStatementError(compiled.error_code, symbol, compiled.error_message));
    }

    edk::bytes result = std::move(compiled.record);
    if (result.size() < 7)
        throw std::runtime_error("语句编译结果不完整，请检查该行语法");
    const u32 cmd = ReadU32At(result, 1);
    const u16 lib = ReadU16At(result, 5);
    u16 key = (lib == 0u) ? compiled.syntax_key : u16{0};
    if (lib < libraries.size() && libraries[lib] && libraries[lib]->m_pBeginCmdInfo &&
        libraries[lib]->m_nCmdCount > 0 && cmd < static_cast<u32>(libraries[lib]->m_nCmdCount))
        key = libraries[lib]->m_pBeginCmdInfo[cmd].m_wReserved;
    const u8 tag = (lib == 0u) ? easy_lang::statement_tag_for_syntax_key(key) : u8{0x6a};
    if (tag != originalTag)
        throw std::runtime_error("该语句改变了原有代码块结构，请重新编辑并保存该行");
    if (names.referencedControl) lowerControlProperties(names, result, key);
    result[0] = tag;
    return result;
}

} // namespace easyc::codegen
