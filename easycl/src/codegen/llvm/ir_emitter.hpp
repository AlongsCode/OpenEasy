#pragma once

#include "easyc/config/target_spec.hpp"
#include <map>
#include <ostream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>

namespace easyc::codegen::llvm_ir::detail {

// Lightweight LLVM IR emitter & formatting helper shared across llvm codegen TUs.
struct IrEmitter {
    std::ostringstream out;
    unsigned next = 0;
    std::string debugLocSuffix;

    static bool needsDebugLoc(std::string_view s) noexcept;

    // Pure IR formatting & quoting helpers.
    static std::string escapeBytes(std::string_view value);
    static std::string quoteSymbol(std::string_view name);
    static std::string quotedGlobal(std::string_view name);
    static std::string windowsSymbol(std::string_view name, const config::TargetSpec &target, int stackBytes);
    static std::string_view zeroLiteral(std::string_view irType) noexcept;
    static std::string libraryStemLower(std::string_view file);

    // Deduplicating declaration helpers.
    static bool registerExternDecl(std::map<std::string, std::string> &decls,
                                   std::string_view key,
                                   std::string_view declLine);
    static std::string registerCommandDecl(std::set<std::string> &commands, std::string_view rawName);

    // Stream-level constant emission helpers (usable both standalone and via member methods).
    static void writeCStringConst(std::ostream &os,
                                  std::string_view sym,
                                  std::string_view textWithoutNul,
                                  bool unnamedAddr = false,
                                  int align = 0);
    static void writeBytesConst(std::ostream &os,
                                std::string_view sym,
                                std::string_view rawBytes,
                                bool unnamedAddr = false,
                                int align = 0);

    // SSA / basic-block / instruction emission helpers.
    std::string fresh(std::string_view prefix);
    std::string value(std::string_view expr);
    void line(std::string_view inst);
    void raw(std::string_view text);
    void label(std::string_view name);
    void comment(std::string_view text);
    void br(std::string_view targetLabel);
    void condBr(std::string_view cond, std::string_view trueLabel, std::string_view falseLabel);
    void ret(std::string_view typeAndValue);
    void retVoid();
    void beginDefine(std::string_view linkage,
                     std::string_view cc,
                     std::string_view retTy,
                     std::string_view symbol,
                     std::string_view params,
                     std::string_view attrs = {});
    void endDefine();
    void declareFn(std::string_view signature);
    void emitCStringConst(std::string_view sym,
                          std::string_view textWithoutNul,
                          bool unnamedAddr = false,
                          int align = 0);
    void emitBytesConst(std::string_view sym,
                        std::string_view rawBytes,
                        bool unnamedAddr = false,
                        int align = 0);

    std::string str() const { return out.str(); }
};

using Writer = IrEmitter;

} // namespace easyc::codegen::llvm_ir::detail

namespace easyc::codegen::llvm_ir {
using detail::IrEmitter;
} // namespace easyc::codegen::llvm_ir
