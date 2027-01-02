#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/bytes.hpp>
#include "easyc/command/builtin.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/program/types.hpp"
#include "easyc/project/package_functions.hpp"
#include "easyc/projection/input.hpp"
#include "easyc/semantics/checker.hpp"
#include "easyc/semantics/preprocess.hpp"
#include "easyc/semantics/symbols.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/resource.hpp"

namespace easyc::tests::sema {

extern int g_failures;
extern int g_checks;

#define CHECK(condition)                                                                      \
    do {                                                                                      \
        ++::easyc::tests::sema::g_checks;                                                     \
        if (!(condition)) {                                                                   \
            ++::easyc::tests::sema::g_failures;                                               \
            std::cerr << "FAIL " << __FILE__ << ':' << __LINE__ << ": " << #condition << '\n'; \
        }                                                                                     \
    } while (false)

using easyc::u8;
using easyc::u16;
using easyc::u32;
using easyc::u64;
using easyc::program::ProgramModel;
using Tok = eobjparse::program::Token;
using AttrKind = eobjparse::sections::AttrTargetKind;

inline constexpr u32 kAssemblyId = 0x09010000u;
inline constexpr u32 kHandlerId = 0x04010001u;
inline constexpr u32 kParamId = 0x25010001u;
inline constexpr u32 kIntType = 0x80000301u;

u8 Tb(Tok t);
void AppendU16(edk::bytes& out, u16 v);
void AppendU32(edk::bytes& out, u32 v);

edk::bytes Var(u32 id);
edk::bytes VarMember(u32 id, u32 memberId, u32 ownerType);
edk::bytes Number(double v);

edk::bytes Call(u8 tag, u32 cmd, const std::vector<edk::bytes>& args,
                u16 lib = 0, u32 receiver = 0, u16 flags = 0);
edk::bytes CallStmt(u32 cmd, const std::vector<edk::bytes>& args = {},
                    u16 lib = 0, u32 receiver = 0, u16 flags = 0);
edk::bytes CallExpr(u32 cmd, const std::vector<edk::bytes>& args = {},
                    u16 lib = 0, u32 receiver = 0);
edk::bytes CallResult(u32 cmd, u16 lib);

easyc::program::Variable MakeVar(u32 id, const char* name, u32 type, u16 flags = 0);
eobjparse::sections::ExtendedAttribute MakeAttr(u32 tid, u32 oid, AttrKind k, std::string n, std::string v);

bool HasDiag(const std::vector<easyc::Diagnostic>& ds, std::string_view code,
             easyc::Severity sev = easyc::Severity::Error, std::string_view needle = {});
void SetStmts(easyc::program::Handler& h, const std::vector<edk::bytes>& rows);

struct Fixture {
    edk::bytes code;
    ProgramModel model;
};

Fixture MakeFixture(std::vector<edk::bytes> stmts);

// --- sema_tests.cpp (声明、作用域、导出签名、目标平台与自定义类型诊断) ---
void TestBuiltinReservedTable();
void TestCoreSemaChecks();
void TestDllExportCallbackAndLocationTags();
void TestTargetPlatformSupport();
void TestDataTypeDiagnosticsAndDuplicates();

// --- sema_expr_stmt_tests.cpp (表达式、未编译语句词法、窄化/隐式窗口、屏蔽语句与死循环) ---
void TestRawStatementBrackets();
void TestNarrowingAndImplicitWindowMember();
void TestMaskedStatementSkippedByChecker();
void TestDeadLoopCheckToggle();

// --- sema_attr_modern_tests.cpp (JSON 下标、扩展属性 Schema 与子程序 @边界编码 检查) ---
void TestJsonSubscriptGating();
void TestExtendedAttributeSchemaValidation();
void TestHandlerBoundaryEncodingGate();

} // namespace easyc::tests::sema
