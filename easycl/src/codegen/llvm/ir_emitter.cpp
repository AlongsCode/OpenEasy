#include "llvm/ir_emitter.hpp"

#include <cctype>
#include <format>

namespace easyc::codegen::llvm_ir::detail {

bool IrEmitter::needsDebugLoc(std::string_view s) noexcept {
    return s.starts_with("call ") || s.starts_with("ret ");
}

std::string IrEmitter::escapeBytes(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (unsigned char c : value) {
        if (c < 32 || c > 126 || c == '"' || c == '\\')
            result += std::format("\\{:02X}", c);
        else
            result += static_cast<char>(c);
    }
    return result;
}

std::string IrEmitter::quoteSymbol(std::string_view name) {
    return "\"" + escapeBytes(name) + "\"";
}

std::string IrEmitter::quotedGlobal(std::string_view name) {
    return "@\"" + escapeBytes(name) + "\"";
}

std::string IrEmitter::windowsSymbol(std::string_view name, const config::TargetSpec &target, int stackBytes) {
    if (!target.isWindows())
        return quotedGlobal(name);
    std::string mangled(name);
    if (target.usesX86Stdcall())
        mangled = "_" + mangled + "@" + std::to_string(stackBytes);
    return "@\"\\01" + escapeBytes(mangled) + "\"";
}

std::string_view IrEmitter::zeroLiteral(std::string_view irType) noexcept {
    if (irType == "ptr") return "null";
    if (irType == "float" || irType == "double") return "0.0";
    if (irType == "%easy_any") return "zeroinitializer";
    return "0";
}

std::string IrEmitter::libraryStemLower(std::string_view file) {
    const auto slash = file.find_last_of("\\/");
    if (slash != std::string_view::npos) file.remove_prefix(slash + 1);
    const auto dot = file.rfind('.');
    if (dot != std::string_view::npos) file = file.substr(0, dot);
    std::string stem(file);
    for (char &ch : stem)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return stem;
}

bool IrEmitter::registerExternDecl(std::map<std::string, std::string> &decls,
                                   std::string_view key,
                                   std::string_view declLine) {
    return decls.try_emplace(std::string(key), std::string(declLine)).second;
}

std::string IrEmitter::registerCommandDecl(std::set<std::string> &commands, std::string_view rawName) {
    std::string quoted = quoteSymbol(rawName);
    commands.insert(quoted);
    return quoted;
}

void IrEmitter::writeCStringConst(std::ostream &os,
                                  std::string_view sym,
                                  std::string_view textWithoutNul,
                                  bool unnamedAddr,
                                  int align) {
    os << sym << " = private ";
    if (unnamedAddr) os << "unnamed_addr ";
    os << "constant [" << (textWithoutNul.size() + 1) << " x i8] c\""
       << escapeBytes(textWithoutNul) << "\\00\"";
    if (align > 0) os << ", align " << align;
    os << '\n';
}

void IrEmitter::writeBytesConst(std::ostream &os,
                                std::string_view sym,
                                std::string_view rawBytes,
                                bool unnamedAddr,
                                int align) {
    os << sym << " = private ";
    if (unnamedAddr) os << "unnamed_addr ";
    os << "constant [" << rawBytes.size() << " x i8] c\""
       << escapeBytes(rawBytes) << "\"";
    if (align > 0) os << ", align " << align;
    os << '\n';
}

std::string IrEmitter::fresh(std::string_view prefix) {
    std::string name;
    name.reserve(prefix.size() + 10);
    name.append(prefix);
    name += std::to_string(next++);
    return name;
}

std::string IrEmitter::value(std::string_view expr) {
    const std::string name = "%v" + std::to_string(next++);
    out << "  " << name << " = " << expr;
    if (!debugLocSuffix.empty() && needsDebugLoc(expr))
        out << debugLocSuffix;
    out << '\n';
    return name;
}

void IrEmitter::line(std::string_view inst) {
    out << "  " << inst;
    if (!debugLocSuffix.empty() && needsDebugLoc(inst))
        out << debugLocSuffix;
    out << '\n';
}

void IrEmitter::raw(std::string_view text) {
    out << text;
}

void IrEmitter::label(std::string_view name) {
    out << name << ":\n";
}

void IrEmitter::comment(std::string_view text) {
    out << "; " << text << '\n';
}

void IrEmitter::br(std::string_view targetLabel) {
    out << "  br label %" << targetLabel << '\n';
}

void IrEmitter::condBr(std::string_view cond, std::string_view trueLabel, std::string_view falseLabel) {
    out << "  br i1 " << cond << ", label %" << trueLabel << ", label %" << falseLabel << '\n';
}

void IrEmitter::ret(std::string_view typeAndValue) {
    out << "  ret " << typeAndValue;
    if (!debugLocSuffix.empty())
        out << debugLocSuffix;
    out << '\n';
}

void IrEmitter::retVoid() {
    out << "  ret void";
    if (!debugLocSuffix.empty())
        out << debugLocSuffix;
    out << '\n';
}

void IrEmitter::beginDefine(std::string_view linkage,
                            std::string_view cc,
                            std::string_view retTy,
                            std::string_view symbol,
                            std::string_view params,
                            std::string_view attrs) {
    out << "define ";
    if (!linkage.empty()) {
        out << linkage;
        if (linkage.back() != ' ') out << ' ';
    }
    if (!cc.empty()) {
        out << cc;
        if (cc.back() != ' ') out << ' ';
    }
    out << retTy << ' ' << symbol << '(' << params << ')';
    if (!attrs.empty())
        out << ' ' << attrs;
    out << " {\n";
}

void IrEmitter::endDefine() {
    out << "}\n";
}

void IrEmitter::declareFn(std::string_view signature) {
    out << "declare " << signature << '\n';
}

void IrEmitter::emitCStringConst(std::string_view sym,
                                 std::string_view textWithoutNul,
                                 bool unnamedAddr,
                                 int align) {
    writeCStringConst(out, sym, textWithoutNul, unnamedAddr, align);
}

void IrEmitter::emitBytesConst(std::string_view sym,
                               std::string_view rawBytes,
                               bool unnamedAddr,
                               int align) {
    writeBytesConst(out, sym, rawBytes, unnamedAddr, align);
}

} // namespace easyc::codegen::llvm_ir::detail
