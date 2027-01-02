#pragma once

#include "backend.hpp"
#include "llvm/ir_emitter.hpp"
#include "llvm/x86_leaf_validator.hpp"
#include "easyc/command/builtin.hpp"
#include "easyc/program/model.hpp"
#include "easyc/projection/input.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/binary_io.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"
#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/bytes.hpp>
#include <edk/reflect.hpp>
#include <edk/runtime_identity.hpp>
#include <algorithm>
#include <cstring>
#include <format>
#include <iostream>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace easyc::tests::codegen {

extern int g_failures;
extern int g_checks;

#define CHECK(condition)                                                                      \
    do {                                                                                      \
        ++::easyc::tests::codegen::g_checks;                                                  \
        if (!(condition)) {                                                                   \
            ++::easyc::tests::codegen::g_failures;                                            \
            std::cerr << "FAIL " << __FILE__ << ':' << __LINE__ << ": " << #condition << '\n'; \
        }                                                                                     \
    } while (false)

namespace abi = edk::abi;
using easyc::u8;
using easyc::u16;
using easyc::u32;
using Tok = eobjparse::program::Token;
using AttrKind = eobjparse::sections::AttrTargetKind;

u8 Tb(Tok t);
bool Has(std::string_view hay, std::string_view needle);
void AppendU16(edk::bytes& out, u16 v);
void AppendU32(edk::bytes& out, u32 v);

edk::bytes TagOnly(Tok t);
edk::bytes EmptyArg();
edk::bytes VarRef(u32 id, const std::vector<std::pair<u32, u32>>& members = {});
edk::bytes NumArg(double d);
edk::bytes BoolArg(bool v);
edk::bytes TextArg(std::string_view s);
edk::bytes SubPtrArg(u32 id);
edk::bytes ByteArrayArg(std::span<const u8> bytes);

edk::bytes Call(u8 tag, u32 cmd, u16 lib, const std::vector<edk::bytes>& args,
                u16 flags = 0, u32 receiver = 0);
edk::bytes CallStmt(u32 cmd, u16 lib, const std::vector<edk::bytes>& args = {},
                    u16 flags = 0, u32 receiver = 0);
edk::bytes CallExpr(u32 cmd, u16 lib, const std::vector<edk::bytes>& args = {}, u32 receiver = 0);

void SetStatements(easyc::program::Handler& h, const std::vector<edk::bytes>& rows);
easyc::program::Variable MakeVar(u32 id, const char* name, u32 type, u16 flags = 0, u32 arrLen = 0);
easyc::program::Handler& AddHandler(easyc::program::ProgramModel& m, u32 id, u32 asmId,
                                    const char* name, u32 retType = 0, u32 flags = 0,
                                    std::vector<easyc::program::Variable> args = {},
                                    std::vector<easyc::program::Variable> locals = {});
void AddDataType(easyc::program::ProgramModel& m, u32 id, const char* name,
                 std::vector<easyc::program::Variable> fields);
void AddDll(easyc::program::ProgramModel& m, u32 id, const char* name, u32 retType,
            std::vector<std::tuple<u32, u32, u16>> params, const char* lib = "test.dll");

// 截取 define 行到函数结束大括号的 IR 片段（禁止绑定临时 std::string 避免悬空视图）
std::string_view FnBody(std::string&&, std::string_view) = delete;
std::string_view FnBody(const std::string& ir, std::string_view sym);
std::string LlvmUtf8Literal(std::string_view value);

struct SyntheticEnv {
    abi::cmd_info coreCmds[3]{};
    abi::lib_data_type_info ertTypes[50]{};
    abi::lib_info ertLib{};

    abi::lib_data_type_element thirdFields[3]{};
    abi::unit_property thirdProps[1]{};
    abi::lib_data_type_info thirdTypes[3]{};
    abi::lib_info thirdLib{};

    abi::lib_data_type_element fontFields[2]{};
    abi::lib_data_type_info win32Types[50]{};
    abi::lib_info win32Lib{};
    std::string gbkComName, gbkVarName, gbkFontName;

    SyntheticEnv();
    std::vector<const abi::lib_info*> libs() const;
    static eobjparse::sections::LibraryDescriptor mkLib(const char* file, const char* guid, u32 maj = 1, u32 min = 0);
    easyc::program::ProgramModel makeBaseModel() const;
};

easyc::codegen::EncodedProgram Emit(const easyc::program::ProgramModel& model,
                                    const std::vector<const abi::lib_info*>& libs,
                                    std::vector<u32> ids,
                                    bool x64 = false,
                                    const eobjparse::sections::ExtendedAttributes* attrs = nullptr,
                                    bool checkBounds = false,
                                    bool targetLinux = false,
                                    eobjparse::sections::CompileTarget target = eobjparse::sections::CompileTarget::WindowsConsole,
                                    int llvmMajorVersion = 0);

// --- codegen_inline_asm_tests.cpp ---
void TestX86LeafValidator();
void TestInlineAsmShadowMovAndByRefStrictness();
void TestSourceAssemblyRawAnyAndFastcall();
void TestX86RegisterFloatReturnAbiAndNoX87Leak();
void TestMixedNativeFrameArchitectureC();

// --- codegen_dll_abi_tests.cpp ---
void TestDllByrefManagedRecordPassing();
void TestDllBoundaryEncodingCodegen();
void TestNonUtf8LibraryAutomaticBoundaryTranscoding();
void TestHandlerBoundaryEncodingCodegen();
void TestStructPackLayoutReadWriteMemAndVarAddr();

// --- codegen_compat_tests.cpp ---
void TestBatchRealWorldCompatibilityFixes();

// --- codegen_calling_reflect_tests.cpp ---
void TestCallingConventionAndStaticArchiveIr();
void TestCallSubprogramTextAndBinaryAbi();
void TestReflectV2ReceiveStructDescAndAutoAttrHooks();

// 探测 EASYCL_CLANG_PATH 对应的 Clang/LLVM 主版本号（失败时返回 0）。
int DetectClangMajorVersion();

// 通过外部 clang 官方 IR Verifier 校验生成的文本 .ll 模块（零 LLVM C/C++ API 耦合）。
// targetTriple 为空时默认使用 i686-pc-windows-msvc。
bool VerifyLlvmIrWithClang(std::string_view llvmIr,
                           std::string_view targetTriple = "i686-pc-windows-msvc",
                           std::string* stderrOut = nullptr);

// --- codegen_regression_tests.cpp ---
void TestVariantSizeAndLibraryScoping();
void TestFontWholePropertyAndThirdPartyControl();
void TestFlagsWarningsTargetSpecsAndDebugInfo();
void TestIrEmitterAndGoldenIrShapes();
void TestClangOfficialIrVerification();

} // namespace easyc::tests::codegen
