// 代码生成回归测试：@调用约定、跨平台静态库归档 IR、EDK 反射 ABI v2 与声明式属性启动期挂钩（auto_attr_hooks.cpp）。

#include "codegen_test_helpers.hpp"

namespace easyc::tests::codegen {

// @调用约定 (C调用/系统调用) + 跨平台调用子程序/取子程序地址 + StaticLibrary 静态归档 IR 回归
void TestCallingConventionAndStaticArchiveIr() {
    using AttrKind = eobjparse::sections::AttrTargetKind;
    using easyc::config::LinkMode;
    using easyc::config::OutputKind;
    using easyc::config::SourceDebug;
    using easyc::config::TargetArch;
    using easyc::config::TargetOs;
    using easyc::config::TargetSpec;

    SyntheticEnv env;

    // 1. Win32 x86: C调用子程序无 x86_stdcallcc，默认/系统调用带 x86_stdcallcc；
    //    直接调用、调用子程序(&cdecl_sub) 及 @调用约定=C调用 的 DLL 命令均匹配调用约定，DLL 导出正确填充 exportCdecl
    {
        auto m = env.makeBaseModel();
        const u32 asmId = m.assemblies[0].id;
        const u32 mainId = m.handlers[0].id;
        constexpr u32 kCdeclId = 0x04010011u, kStdId = 0x04010012u, kDllCdeclId = 0x0A010001u, kDllStdId = 0x0A010002u;
        AddHandler(m, kCdeclId, asmId, "mylib_Add", abi::sdt_int, 8u, {
            MakeVar(0x250C0001u, "a", abi::sdt_int),
            MakeVar(0x250C0002u, "b", abi::sdt_int),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0001u)})});

        AddHandler(m, kStdId, asmId, "GetNewInf", abi::sdt_int, 8u, {
            MakeVar(0x250C0003u, "x", abi::sdt_int),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0003u)})});

        AddDll(m, kDllCdeclId, "c_ext", abi::sdt_int, {{0x250C0011u, abi::sdt_int, 0}});
        AddDll(m, kDllStdId, "std_ext", abi::sdt_int, {{0x250C0012u, abi::sdt_int, 0}});

        constexpr u32 kRes = 0x250C0020u, kAddr = 0x250C0021u;
        m.handlers[0].localVariables = {
            MakeVar(kRes, "res", abi::sdt_int),
            MakeVar(kAddr, "addr", abi::sdt_ptr),
        };
        const edk::bytes absent{Tb(Tok::EmptyArgument)};
        SetStatements(m.handlers[0], {
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kCdeclId, 0xFFFEu, {NumArg(1), NumArg(2)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kStdId, 0xFFFEu, {NumArg(3)})}),
            CallStmt(692u, 0u, {SubPtrArg(kCdeclId), absent, VarRef(kRes), NumArg(4), NumArg(5)}),
            CallStmt(0u, 0u, {VarRef(kAddr), CallExpr(691u, 0u, {SubPtrArg(kCdeclId)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kDllCdeclId, 0xFFFDu, {NumArg(7)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kDllStdId, 0xFFFDu, {NumArg(8)})}),
            CallStmt(1u, 0u, {VarRef(kRes)}),
        });

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kCdeclId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "C调用"});
        attrs.Add({.targetId = kStdId, .targetKind = AttrKind::Handler, .name = "calling_convention", .value = "系统调用"});
        attrs.Add({.targetId = kDllCdeclId, .targetKind = AttrKind::DllCommand, .name = "cc", .value = "cdecl"});
        attrs.Add({.targetId = kDllStdId, .targetKind = AttrKind::DllCommand, .name = "调用约定", .value = "stdcall"});

        const auto ep = Emit(m, env.libs(), {mainId, kCdeclId, kStdId}, false, &attrs, false, false,
                             eobjparse::sections::CompileTarget::WindowsDll);
        const auto& ir = ep.llvmModule;
        CHECK(Has(ir, "define internal i32 @easy_method_04010011(i32 %arg621543425, i32 %arg621543426)"));
        CHECK(Has(ir, "define internal x86_stdcallcc i32 @easy_method_04010012(i32 %arg621543427)"));
        const auto mainFn = FnBody(ir, "@easy_method_04010001(");
        CHECK(Has(mainFn, "call i32 @easy_method_04010011(i32 1, i32 2)"));
        CHECK(Has(mainFn, "call x86_stdcallcc i32 @easy_method_04010012(i32 3)"));
        CHECK(Has(mainFn, "call i32 @easy_method_04010011(i32 4, i32 5)"));
        CHECK(Has(mainFn, "ptrtoint ptr @easy_method_04010011 to i32"));
        CHECK(Has(mainFn, "call i32 %v"));            // cdecl DLL call
        CHECK(Has(mainFn, "call x86_stdcallcc i32 %v")); // stdcall DLL call
        // WindowsDll 动态导出按名字排序：GetNewInf(stdcall), mylib_Add(cdecl)
        CHECK(ep.exportNames.size() == 2u && ep.exportCdecl.size() == 2u && ep.exportCallingConventions.size() == 2u);
        for (size_t i = 0; i < ep.exportNames.size(); ++i) {
            if (ep.exportNames[i] == "mylib_Add") {
                CHECK(ep.exportCdecl[i]);
                CHECK(ep.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Cdecl));
            }
            if (ep.exportNames[i] == "GetNewInf") {
                CHECK(!ep.exportCdecl[i]);
                CHECK(ep.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Stdcall));
            }
        }
    }

    // 1.5 Win32 x86 & Win64: 快速调用 (fastcall + inreg)、对象调用 (thiscall)、向量调用 (vectorcall + inreg/Win64 @@N)
    {
        auto m = env.makeBaseModel();
        const u32 asmId = m.assemblies[0].id;
        const u32 mainId = m.handlers[0].id;
        constexpr u32 kFastId = 0x04010031u, kThisId = 0x04010032u, kVecId = 0x04010033u;
        constexpr u32 kDllFastId = 0x0A010031u, kDllThisId = 0x0A010032u, kDllVecId = 0x0A010033u;

        AddHandler(m, kFastId, asmId, "mylib_Fast", abi::sdt_int, 8u, {
            MakeVar(0x250C0301u, "a", abi::sdt_int),
            MakeVar(0x250C0302u, "b", abi::sdt_int),
            MakeVar(0x250C0303u, "c", abi::sdt_int),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0301u)})});

        AddHandler(m, kThisId, asmId, "mylib_This", abi::sdt_int, 8u, {
            MakeVar(0x250C0304u, "self", abi::sdt_int),
            MakeVar(0x250C0305u, "v", abi::sdt_int),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0305u)})});

        AddHandler(m, kVecId, asmId, "mylib_Vec", abi::sdt_int, 8u, {
            MakeVar(0x250C0306u, "a", abi::sdt_int),
            MakeVar(0x250C0307u, "d", abi::sdt_double),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0306u)})});

        AddDll(m, kDllFastId, "dll_fast", abi::sdt_int,
               {{0x250C0311u, abi::sdt_int, 0}, {0x250C0312u, abi::sdt_int, 0}, {0x250C0313u, abi::sdt_int, 0}});
        m.dllCommands.back().api = "@dll_fast@12";
        AddDll(m, kDllThisId, "dll_this", abi::sdt_int,
               {{0x250C0314u, abi::sdt_int, 0}, {0x250C0315u, abi::sdt_int, 0}});
        AddDll(m, kDllVecId, "dll_vec", abi::sdt_int,
               {{0x250C0316u, abi::sdt_int, 0}, {0x250C0317u, abi::sdt_double, 0}});

        constexpr u32 kRes = 0x250C0320u;
        m.handlers[0].localVariables.push_back(MakeVar(kRes, "r", abi::sdt_int));
        SetStatements(m.handlers[0], {
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kFastId, 0xFFFEu, {NumArg(1), NumArg(2), NumArg(3)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kThisId, 0xFFFEu, {NumArg(4), NumArg(5)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kVecId, 0xFFFEu, {NumArg(6), NumArg(7.5)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kDllFastId, 0xFFFDu, {NumArg(1), NumArg(2), NumArg(3)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kDllThisId, 0xFFFDu, {NumArg(4), NumArg(5)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kDllVecId, 0xFFFDu, {NumArg(6), NumArg(7.5)})}),
            CallStmt(1u, 0u, {VarRef(kRes)}),
        });

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kFastId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "快速调用"});
        attrs.Add({.targetId = kThisId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "对象调用"});
        attrs.Add({.targetId = kVecId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "向量调用"});
        attrs.Add({.targetId = kDllFastId, .targetKind = AttrKind::DllCommand, .name = "cc", .value = "fastcall"});
        attrs.Add({.targetId = kDllThisId, .targetKind = AttrKind::DllCommand, .name = "cc", .value = "thiscall"});
        attrs.Add({.targetId = kDllVecId, .targetKind = AttrKind::DllCommand, .name = "cc", .value = "vectorcall"});

        const auto ep32 = Emit(m, env.libs(), {mainId, kFastId, kThisId, kVecId}, false, &attrs, false, false,
                               eobjparse::sections::CompileTarget::WindowsDll);
        CHECK(Has(ep32.llvmModule, "define internal x86_fastcallcc i32 @easy_method_04010031(i32 inreg %arg621544193, i32 inreg %arg621544194, i32 %arg621544195)"));
        CHECK(Has(ep32.llvmModule, "define internal x86_thiscallcc i32 @easy_method_04010032(i32 %arg621544196, i32 %arg621544197)"));
        CHECK(Has(ep32.llvmModule, "define internal x86_vectorcallcc i32 @easy_method_04010033(i32 inreg %arg621544198, double inreg %arg621544199)"));
        const auto main32 = FnBody(ep32.llvmModule, "@easy_method_04010001(");
        CHECK(Has(main32, "call x86_fastcallcc i32 @easy_method_04010031(i32 inreg 1, i32 inreg 2, i32 3)"));
        CHECK(Has(main32, "call x86_thiscallcc i32 @easy_method_04010032(i32 4, i32 5)"));
        CHECK(Has(main32, "call x86_vectorcallcc i32 @easy_method_04010033(i32 inreg 6, double inreg "));
        CHECK(Has(main32, "call x86_fastcallcc i32 %v"));
        CHECK(Has(main32, "call x86_thiscallcc i32 %v"));
        CHECK(Has(main32, "call x86_vectorcallcc i32 %v"));
        // 显式 @调用约定=快速调用 时不得剥离 MSVC 修饰名前导 @
        CHECK(Has(ep32.llvmModule, "c\"@dll_fast@12\\00\""));
        for (size_t i = 0; i < ep32.exportNames.size(); ++i) {
            if (ep32.exportNames[i] == "mylib_Fast") {
                CHECK(ep32.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Fastcall));
                CHECK(ep32.exportBytes[i] == 12u);
            }
            if (ep32.exportNames[i] == "mylib_This") {
                CHECK(ep32.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Thiscall));
            }
            if (ep32.exportNames[i] == "mylib_Vec") {
                CHECK(ep32.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Vectorcall));
                CHECK(ep32.exportBytes[i] == 12u);
            }
        }

        // Win64: fastcall/thiscall 退化为 Win64 标准 C ABI；vectorcall 保留 x86_vectorcallcc 且 @@N 按 8B/槽计数
        const auto ep64 = Emit(m, env.libs(), {mainId, kFastId, kThisId, kVecId}, true, &attrs, false, false,
                               eobjparse::sections::CompileTarget::WindowsDll);
        CHECK(Has(ep64.llvmModule, "define internal i32 @easy_method_04010031(i32 %arg621544193, i32 %arg621544194, i32 %arg621544195)"));
        CHECK(Has(ep64.llvmModule, "define internal i32 @easy_method_04010032(i32 %arg621544196, i32 %arg621544197)"));
        CHECK(Has(ep64.llvmModule, "define internal x86_vectorcallcc i32 @easy_method_04010033(i32 %arg621544198, double %arg621544199)"));
        for (size_t i = 0; i < ep64.exportNames.size(); ++i) {
            if (ep64.exportNames[i] == "mylib_Vec") {
                CHECK(ep64.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Vectorcall));
                CHECK(ep64.exportBytes[i] == 16u);
            }
        }

        // Linux x64: 所有调用约定均退化为平台标准 C ABI（无 x86_*cc）
        const auto epLin = Emit(m, env.libs(), {mainId, kFastId, kThisId, kVecId}, true, &attrs, false, true,
                                eobjparse::sections::CompileTarget::LinuxConsole);
        CHECK(Has(epLin.llvmModule, "define internal i32 @easy_method_04010031(i32 %arg621544193, i32 %arg621544194, i32 %arg621544195)"));
        CHECK(Has(epLin.llvmModule, "define internal i32 @easy_method_04010032(i32 %arg621544196, i32 %arg621544197)"));
        CHECK(Has(epLin.llvmModule, "define internal i32 @easy_method_04010033(i32 %arg621544198, double %arg621544199)"));
    }

    // 2. OutputKind::StaticLibrary 跨平台 IR 清洁度（Win32/Win64/Linux x64/Android ARM64）：
    //    直接公开导出真实 C 符号名，辅助函数与 @easy_code_base 全 internal，无 @EStartup / @__eapp_info / @com_LoadLibrary
    {
        auto m = env.makeBaseModel();
        m.mainMethod = 0; // 静态库不要求 _启动子程序
        m.handlers.clear();
        const u32 asmId = m.assemblies[0].id;
        m.assemblies[0].members.clear();
        constexpr u32 kAddId = 0x04010021u, kInfId = 0x04010022u, kHelperId = 0x04010023u;
        const edk::bytes absent{Tb(Tok::EmptyArgument)};

        AddHandler(m, kHelperId, asmId, "internal_helper", abi::sdt_int, 0u, {
            MakeVar(0x250C0101u, "v", abi::sdt_int),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0101u)})});

        AddHandler(m, kAddId, asmId, "mylib_Add", abi::sdt_int, 8u, {
            MakeVar(0x250C0102u, "a", abi::sdt_int),
        }, {
            MakeVar(0x250C0103u, "r", abi::sdt_int),
            MakeVar(0x250C0104u, "p", abi::sdt_ptr),
        });
        SetStatements(m.handlers.back(), {
            CallStmt(0u, 0u, {VarRef(0x250C0104u), CallExpr(691u, 0u, {SubPtrArg(kHelperId)})}),
            CallStmt(692u, 0u, {VarRef(0x250C0104u), absent, VarRef(0x250C0103u), VarRef(0x250C0102u)}),
            CallStmt(1u, 0u, {VarRef(0x250C0103u)}),
        });

        AddHandler(m, kInfId, asmId, "GetNewInf", abi::sdt_int, 8u, {});
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {NumArg(42)})});

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kAddId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "C调用"});
        attrs.Add({.targetId = kInfId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "系统调用"});

        const std::vector<TargetSpec> specs = {
            TargetSpec{TargetOs::Windows, TargetArch::X86, LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary},
            TargetSpec{TargetOs::Windows, TargetArch::X64, LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary},
            TargetSpec{TargetOs::Linux,   TargetArch::X64, LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary},
            TargetSpec{TargetOs::Android, TargetArch::Arm64, LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary},
        };
        for (const auto& spec : specs) {
            eobjparse::sections::SystemInfo sys;
            sys.target = eobjparse::sections::CompileTarget::WindowsDll;
            sys.charset = easyc::text::Charset::Utf8;
            eobjparse::sections::UserInfo uinfo;
            easyc::projection::Input in;
            in.program = &m;
            in.systemInfo = &sys;
            in.userInfo = &uinfo;
            in.extendedAttributes = &attrs;
            in.runtimeCharset = easyc::text::Charset::Utf8;
            in.settings.rawByRefPassing = 0;

            easyc::codegen::EncodedProgram ep;
            ep.ids = {kAddId, kInfId, kHelperId};
            easyc::codegen::EmitLlvmProgram(m, in, env.libs(), false, ep, spec, false, nullptr);
            const auto& ir = ep.llvmModule;
            CHECK(Has(ir, "define internal void @easy_code_base()"));
            CHECK(Has(ir, "define internal ") && Has(ir, "@easy_method_04010023("));
            CHECK(Has(ir, "define i32 @\"mylib_Add\"("));
            if (spec.usesX86Stdcall()) {
                CHECK(Has(ir, "define x86_stdcallcc i32 @\"GetNewInf\"()"));
            } else {
                CHECK(Has(ir, "define i32 @\"GetNewInf\"()"));
                CHECK(!Has(ir, "define x86_stdcallcc") && !Has(ir, "define internal x86_stdcallcc") &&
                      !Has(ir, "call x86_stdcallcc"));
            }
            CHECK(!Has(ir, "@EStartup(") && !Has(ir, "@__eapp_info") &&
                  !Has(ir, "@com_LoadLibrary") && !Has(ir, "@easy_dyn_ensure_started"));
            CHECK(Has(ir, spec.is64Bit() ? "ptrtoint ptr @easy_method_04010023 to i64"
                                         : "ptrtoint ptr @easy_method_04010023 to i32"));
        }
    }

    // 3. @静态调用（static_link）与 .lib / .a / 无后缀跨平台静态库调用 IR 生成：
    //    - 无后缀 + @静态调用=真：自动静态声明（LLVM 自动按调用约定与架构修饰），入 staticLibraryLists，不走运行期解析
    //    - .a / .lib 后缀自动静态链接；旧式 _raw_cdecl / _raw_std@8 保留 \x01 原样 COFF 修饰
    //    - @静态调用=假 强制走运行期动态解析
    {
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        constexpr u32 kBareStatic = 0x0A010041u;
        constexpr u32 kArchiveA   = 0x0A010042u;
        constexpr u32 kLegacyCoff = 0x0A010043u;
        constexpr u32 kForceDyn   = 0x0A010044u;
        AddDll(m, kBareStatic, "BareAdd", abi::sdt_int,
               {{0x250C0401u, abi::sdt_int, 0}, {0x250C0402u, abi::sdt_int, 0}}, "mymath");
        m.dllCommands.back().api = "mylib_Add";
        AddDll(m, kArchiveA, "ElfSub", abi::sdt_int,
               {{0x250C0403u, abi::sdt_int, 0}}, "libextra.a");
        m.dllCommands.back().api = "extra_sub";
        AddDll(m, kLegacyCoff, "OldCoff", abi::sdt_int,
               {{0x250C0404u, abi::sdt_int, 0}}, "legacy.lib");
        m.dllCommands.back().api = "_old_fn@4";
        AddDll(m, kForceDyn, "DynWeird", abi::sdt_int, {}, "weird.lib");
        m.dllCommands.back().api = "dyn_fn";

        constexpr u32 kRes = 0x250C0420u;
        m.handlers[0].localVariables.push_back(MakeVar(kRes, "r", abi::sdt_int));
        SetStatements(m.handlers[0], {
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kBareStatic, 0xFFFDu, {NumArg(1), NumArg(2)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kArchiveA, 0xFFFDu, {NumArg(3)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kLegacyCoff, 0xFFFDu, {NumArg(4)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kForceDyn, 0xFFFDu, {})}),
            CallStmt(1u, 0u, {VarRef(kRes)}),
        });

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kBareStatic, .targetKind = AttrKind::DllCommand, .name = "静态调用", .value = "真"});
        attrs.Add({.targetId = kBareStatic, .targetKind = AttrKind::DllCommand, .name = "调用约定", .value = "C调用"});
        attrs.Add({.targetId = kForceDyn,   .targetKind = AttrKind::DllCommand, .name = "static_link", .value = "假"});

        const auto ep32 = Emit(m, env.libs(), {mainId}, false, &attrs);
        CHECK(Has(ep32.llvmModule, "declare i32 @\"mylib_Add\"(i32, i32)"));
        CHECK(Has(ep32.llvmModule, "declare x86_stdcallcc i32 @\"extra_sub\"(i32)"));
        CHECK(Has(ep32.llvmModule, "declare x86_stdcallcc i32 @\"\\01_old_fn@4\"(i32)"));
        CHECK(ep32.staticLibraryLists.size() == 3u);
        CHECK(ep32.dllIds.size() == 1u && ep32.dllIds[0] == kForceDyn);

        const auto epLin = Emit(m, env.libs(), {mainId}, true, &attrs, false, true,
                                eobjparse::sections::CompileTarget::LinuxConsole);
        CHECK(Has(epLin.llvmModule, "declare i32 @\"mylib_Add\"(i32, i32)"));
        CHECK(Has(epLin.llvmModule, "declare i32 @\"extra_sub\"(i32)"));
        CHECK(epLin.staticLibraryLists.size() == 3u);
        CHECK(epLin.dllIds.size() == 1u && epLin.dllIds[0] == kForceDyn);
    }
}

// EDK 反射 ABI v2（ReflectStructDesc / ReflectAttrKv）、ArgState::ReceiveStructDesc 通用反射传参
// 与通用声明式属性槽号启动期挂钩（auto_attr_hooks.cpp）LLVM IR 回归
void TestReflectV2ReceiveStructDescAndAutoAttrHooks() {
    namespace attrs_ns = edk::attrs;
    namespace reflect  = edk::reflect;

    SyntheticEnv env;

    // 构造支持库槽位 1：带 ReceiveStructDesc 命令（值传/数组、仅参考单结构、参考+数组）与槽位 1 挂钩注册命令
    static const char* const kMockHookSyms[4] = {
        "mock_reflect_encode",
        "mock_register_attr_hook",
        "mock_reflect_decode_ref",
        "mock_reflect_decode_ref_or_arr",
    };
    auto mockNotify = [](abi::NotifyLib msg, abi::notify_param_t, abi::notify_param_t) -> abi::notify_ret_t {
        if (msg == abi::NotifyLib::GetCmdFuncNames) return abi::NotifyPtr(kMockHookSyms);
        return abi::nr_err;
    };

    abi::arg_info argAllDesc{"数据", "通用反射值/数组", 0, 0, abi::sdt_all, 0,
                             abi::ArgState::ReceiveAllType | abi::ArgState::ReceiveStructDesc};
    abi::arg_info argHookReg{"注册项", "AttrHookReg*", 0, 0, abi::sdt_ptr, 0, abi::ArgState::None};
    abi::arg_info argRefDesc{"目标", "参考反射单结构", 0, 0, abi::sdt_all, 0,
                             abi::ArgState::ReceiveVar | abi::ArgState::ReceiveStructDesc};
    abi::arg_info argRefArrDesc{"目标数组", "参考反射结构或数组", 0, 0, abi::sdt_all, 0,
                                abi::ArgState::ReceiveVarOrArray | abi::ArgState::ReceiveStructDesc};

    abi::cmd_info mockCmds[4]{};
    mockCmds[0].m_szName = "编码结构"; mockCmds[0].m_szEgName = "EncodeStruct";
    mockCmds[0].m_shtCategory = 1; mockCmds[0].m_dtRetValType = abi::sdt_int;
    mockCmds[0].m_nArgCount = 1; mockCmds[0].m_pBeginArgInfo = &argAllDesc;

    mockCmds[1].m_szName = "注册扩展钩子"; mockCmds[1].m_szEgName = "RegisterAttrHook";
    mockCmds[1].m_shtCategory = 1; mockCmds[1].m_dtRetValType = abi::sdt_null;
    mockCmds[1].m_nArgCount = 1; mockCmds[1].m_pBeginArgInfo = &argHookReg;

    mockCmds[2].m_szName = "解码结构"; mockCmds[2].m_szEgName = "DecodeStruct";
    mockCmds[2].m_shtCategory = 1; mockCmds[2].m_dtRetValType = abi::sdt_bool;
    mockCmds[2].m_nArgCount = 1; mockCmds[2].m_pBeginArgInfo = &argRefDesc;

    mockCmds[3].m_szName = "解码结构集"; mockCmds[3].m_szEgName = "DecodeStructOrArr";
    mockCmds[3].m_shtCategory = 1; mockCmds[3].m_dtRetValType = abi::sdt_bool;
    mockCmds[3].m_nArgCount = 1; mockCmds[3].m_pBeginArgInfo = &argRefArrDesc;

    abi::lib_info mockLib = env.thirdLib;
    mockLib.m_nCmdCount = 4;
    mockLib.m_pBeginCmdInfo = mockCmds;
    mockLib.m_pfnNotify = mockNotify;
    const std::vector<const abi::lib_info*> libs = {&env.ertLib, &mockLib, &env.win32Lib};

    // 1 & 2. Struct reflection v2 自定义 .属性 KV 表发射 + ArgState::ReceiveStructDesc 通用反射传参
    {
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        constexpr u32 kUserDt   = 0x410D0001u;
        constexpr u32 kFldId    = 0x350D0001u;
        constexpr u32 kFldName  = 0x350D0002u;
        constexpr u32 kVarOne   = 0x250D0001u;
        constexpr u32 kVarArr   = 0x250D0002u;

        AddDataType(m, kUserDt, "UserRow", {
            MakeVar(kFldId, "id", abi::sdt_int),
            MakeVar(kFldName, "name", abi::sdt_text),
        });
        m.handlers[0].localVariables = {
            MakeVar(kVarOne, "u", kUserDt),
            MakeVar(kVarArr, "users", kUserDt, 0, 2),
        };
        SetStatements(m.handlers[0], {
            CallStmt(0u, 1u, {VarRef(kVarOne)}), // ReceiveAllType | ReceiveStructDesc -> 值传 flags = 0
            CallStmt(0u, 1u, {VarRef(kVarArr)}), // ReceiveAllType | ReceiveStructDesc -> 数组 flags = 2 (IsArray)
            CallStmt(2u, 1u, {VarRef(kVarOne)}), // ReceiveVar | ReceiveStructDesc -> 参考 flags = 1 (ByRef)
            CallStmt(3u, 1u, {VarRef(kVarArr)}), // ReceiveVarOrArray | ReceiveStructDesc -> 参考+数组 flags = 3 (ByRef|IsArray)
            CallStmt(1u, 0u, {NumArg(0)}),
        });

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kUserDt, .ownerId = 0u, .targetKind = AttrKind::DataType, .name = "数据表", .value = "users"});
        attrs.Add({.targetId = kFldId, .ownerId = kUserDt, .targetKind = AttrKind::Member, .name = "字段号", .value = "1"});
        attrs.Add({.targetId = kFldId, .ownerId = kUserDt, .targetKind = AttrKind::Member, .name = "主键", .value = "真"});
        attrs.Add({.targetId = kFldName, .ownerId = kUserDt, .targetKind = AttrKind::Member, .name = "字段号", .value = "2"});
        attrs.Add({.targetId = kFldName, .ownerId = kUserDt, .targetKind = AttrKind::Member, .name = "JSON名", .value = "user_name"});
        attrs.Add({.targetId = kFldName, .ownerId = kUserDt, .targetKind = AttrKind::Member, .name = "空值省略", .value = "真"});

        for (bool x64 : {false, true}) {
            const auto ep = Emit(m, libs, {mainId}, x64, &attrs);
            const auto& ir = ep.llvmModule;

            // v2 %EasyStructDesc / %EasyFieldDesc / %EasyAttrKv 类型与数据定义
            const u32 ptrBytes  = x64 ? 8u : 4u;
            const u32 descSize  = 5u * ptrBytes + 32u;
            const u32 fieldSize = 4u * ptrBytes + 24u;
            const u32 sargSize  = 2u * ptrBytes + 16u;
            CHECK(Has(ir, "%EasyAttrKv = type { ptr, ptr }"));
            CHECK(Has(ir, "%EasyStructArg = type { ptr, ptr, i32, i32, i32, i32 }"));
            CHECK(Has(ir, "%EasyFieldDesc = type { ptr, ptr, ptr, i32, i32, i32, i8, i8, i16, ptr, i32, i32 }"));
            CHECK(Has(ir, "%EasyStructDesc = type { ptr, ptr, ptr, ptr, i32, i32, i32, i32, i32, i32, ptr, i32, i32 }"));

            // v2 ABI 版本 (i32 2)、descSize、dt attr_count (i32 1) 与 field_size 均匹配
            const std::string descTail = std::format(
                ", i32 {}, i32 {}, i32 {}, i32 {}, i32 2, i32 0, ptr @.easy_rattrs_",
                reflect::kReflectAbiVersion, descSize, static_cast<easyc::i32>(kUserDt), 4u + ptrBytes);
            CHECK(Has(ir, "@easy_struct_desc_410D0001 = private constant %EasyStructDesc {"));
            CHECK(Has(ir, descTail));
            CHECK(Has(ir, std::format(", i32 1, i32 {} }}, align {}", fieldSize, ptrBytes)));

            // 自定义 .属性 KV 常量表包含 数据表/users、字段号/1、主键/真
            CHECK(Has(ir, "[1 x %EasyAttrKv]"));
            CHECK(Has(ir, "[2 x %EasyAttrKv]"));
            CHECK(Has(ir, "[3 x %EasyAttrKv]"));
            CHECK(Has(ir, LlvmUtf8Literal("数据表")));
            CHECK(Has(ir, LlvmUtf8Literal("users")));
            CHECK(Has(ir, LlvmUtf8Literal("字段号")));
            CHECK(Has(ir, LlvmUtf8Literal("1")));
            CHECK(Has(ir, LlvmUtf8Literal("主键")));
            CHECK(Has(ir, LlvmUtf8Literal("真")));
            CHECK(Has(ir, LlvmUtf8Literal("user_name")));

            // ReceiveStructDesc 栈封包 %EasyStructArg：引用 @easy_struct_desc_410D0001 及 4 种 flags (0/2/1/3)
            const auto mainFn = FnBody(ir, "@easy_method_04010001(");
            CHECK(Has(mainFn, "= alloca %EasyStructArg, align "));
            CHECK(Has(mainFn, "store ptr @easy_struct_desc_410D0001, ptr "));
            CHECK(Has(mainFn, std::format("store i32 {}, ptr ", reflect::kReflectAbiVersion)));
            CHECK(Has(mainFn, std::format("store i32 {}, ptr ", sargSize)));
            CHECK(Has(mainFn, std::format("store i32 {}, ptr ", static_cast<easyc::i32>(kUserDt))));
            CHECK(Has(mainFn, "store i32 0, ptr ")); // 值传单结构: StructArgFlags::None
            CHECK(Has(mainFn, "store i32 2, ptr ")); // 值传数组: StructArgFlags::IsArray
            CHECK(Has(mainFn, "store i32 1, ptr ")); // 参考单结构: StructArgFlags::ByRef
            CHECK(Has(mainFn, "store i32 3, ptr ")); // 参考数组: StructArgFlags::ByRef | IsArray
            // ByRef 直接传入变量槽位地址 %v0 / %v1，而非先 load ptr
            CHECK(Has(mainFn, "store ptr %v0, ptr "));
            CHECK(Has(mainFn, "store ptr %v1, ptr "));
            CHECK(Has(mainFn, x64 ? "ptrtoint ptr %sarg" : "ptrtoint ptr %sarg"));
            CHECK(Has(mainFn, x64 ? " to i64" : " to i32"));
            CHECK(Has(mainFn, "call void @easy_dyn_call_lib_cmd(i32 1, i32 0,"));
            CHECK(Has(mainFn, "call void @easy_dyn_call_lib_cmd(i32 1, i32 2,"));
            CHECK(Has(mainFn, "call void @easy_dyn_call_lib_cmd(i32 1, i32 3,"));
        }

        // 不接受数组的 ReceiveVar | ReceiveStructDesc 参数传入数组必须报错
        auto mBadArr = env.makeBaseModel();
        AddDataType(mBadArr, kUserDt, "UserRow", {MakeVar(kFldId, "id", abi::sdt_int)});
        mBadArr.handlers[0].localVariables = {MakeVar(kVarArr, "users", kUserDt, 0, 2)};
        SetStatements(mBadArr.handlers[0], {
            CallStmt(2u, 1u, {VarRef(kVarArr)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        bool rejectedArr = false;
        try {
            (void)Emit(mBadArr, libs, {mBadArr.handlers[0].id});
        } catch (const std::exception& e) {
            rejectedArr = Has(e.what(), "不接受数组");
        }
        CHECK(rejectedArr);
    }

    // 3. 通用声明式属性槽号自动收集与启动期挂钩（auto_attr_hooks.cpp）
    {
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        SetStatements(m.handlers[0], {CallStmt(1u, 0u, {NumArg(0)})});

        constexpr u32 kSvcAsm  = 0x09010002u;
        constexpr u32 kReqDt   = 0x410E0001u;
        constexpr u32 kReqFld  = 0x350E0001u;
        constexpr u32 kRpcSub  = 0x04010020u;
        constexpr u32 kRpcArg0 = 0x250E0001u;

        auto& svcAsm = m.assemblies.emplace_back();
        svcAsm.id = kSvcAsm;
        svcAsm.name = "用户服务程序集";

        AddDataType(m, kReqDt, "UserReq", {MakeVar(kReqFld, "uid", abi::sdt_int)});
        auto& rpcH = AddHandler(m, kRpcSub, kSvcAsm, "获取用户", abi::sdt_text, 0u, {
            MakeVar(kRpcArg0, "req", kReqDt),
        });
        SetStatements(rpcH, {CallStmt(1u, 0u, {TextArg("ok")})});

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kSvcAsm, .ownerId = 0u, .targetKind = AttrKind::Assembly, .name = "gRPC服务", .value = "demo.UserService"});
        attrs.Add({.targetId = kRpcSub, .ownerId = 0u, .targetKind = AttrKind::Handler, .name = "gRPC方法", .value = "/demo.UserService/GetUser"});
        attrs.Add({.targetId = kRpcArg0, .ownerId = kRpcSub, .targetKind = AttrKind::Param, .name = "必填", .value = "真"});
        attrs.Add({.targetId = kReqDt, .ownerId = 0u, .targetKind = AttrKind::DataType, .name = "数据表", .value = "users"});

        std::vector<easyc::project::LibraryAttrSchema> schemas = {
            {
                "gRPC方法", "grpc_method", "", "",
                attrs_ns::Raw(attrs_ns::TargetMask::Handler),
                static_cast<u8>(attrs_ns::ValueKind::String),
                0u,
                1, // hookCmdSlot = 1
                attrs_ns::Raw(attrs_ns::HookFlags::StartupRegister | attrs_ns::HookFlags::CollectStruct | attrs_ns::HookFlags::PassOwnerAttrs),
                1u, // libraryIndex = 1
            },
            {
                "数据表", "table", "", "",
                attrs_ns::Raw(attrs_ns::TargetMask::DataType),
                static_cast<u8>(attrs_ns::ValueKind::String),
                0u,
                1, // hookCmdSlot = 1
                attrs_ns::Raw(attrs_ns::HookFlags::StartupRegister | attrs_ns::HookFlags::CollectStruct),
                1u, // libraryIndex = 1
            },
            {
                "越界钩子", "bad_slot_hook", "", "",
                attrs_ns::Raw(attrs_ns::TargetMask::Handler),
                static_cast<u8>(attrs_ns::ValueKind::String),
                0u,
                999, // 超出 mockLib.m_nCmdCount(4)，应产生告警并安全跳过
                attrs_ns::Raw(attrs_ns::HookFlags::StartupRegister),
                1u,
            },
        };

        for (bool x64 : {false, true}) {
            eobjparse::sections::SystemInfo sys;
            sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
            sys.charset = easyc::text::Charset::Utf8;
            eobjparse::sections::UserInfo uinfo;
            easyc::projection::Input in;
            in.program = &m;
            in.systemInfo = &sys;
            in.userInfo = &uinfo;
            in.extendedAttributes = &attrs;
            in.libraryAttrSchemas = schemas;
            in.runtimeCharset = easyc::text::Charset::Utf8;
            in.settings.rawByRefPassing = 0;

            easyc::codegen::EncodedProgram ep;
            ep.kind = sys.target;
            ep.ids = {mainId}; // 仅放主入口，验证 collectAutoAttrHooks 自动拉入 kRpcSub
            easyc::codegen::EmitLlvmProgram(m, in, libs, false, ep, false, x64, x64,
                                            easyc::codegen::LinkMode::Dynamic,
                                            easyc::codegen::SourceDebug::Disabled, nullptr, false);
            const auto& ir = ep.llvmModule;
            const u32 ptrBytes = x64 ? 8u : 4u;
            const u32 regSize  = 10u * ptrBytes + 40u;

            // 类型定义
            CHECK(Has(ir, "%EasyAttrHookParam = type { ptr, ptr, ptr, i32, i32 }"));
            CHECK(Has(ir, "%EasyAttrHookReg = type { ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr, "
                          "i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 }"));

            // 通用调用 Thunk 签名与体
            CHECK(Has(ir, "define internal i32 @easy_attr_hook_thunk_04010020(i32 %argc, ptr %args, ptr %out_ret, ptr %out_err)"));
            const auto thunkBody = FnBody(ir, "@easy_attr_hook_thunk_04010020(");
            CHECK(Has(thunkBody, "icmp eq i32 %argc, 1"));
            CHECK(Has(thunkBody, "@easy_method_04010020("));
            CHECK(Has(thunkBody, "ret i32 0"));

            // Handler 与 DataType 的注册描述符、参数表及属主属性（@gRPC服务）
            CHECK(Has(ir, "@.easy_hk_params_0 = private constant [1 x %EasyAttrHookParam]"));
            CHECK(Has(ir, "ptr @easy_struct_desc_410E0001"));
            CHECK(Has(ir, "@.easy_hk_reg_0 = private constant %EasyAttrHookReg {"));
            CHECK(Has(ir, "ptr @easy_attr_hook_thunk_04010020, ptr null, i32 1, i32 " + std::to_string(regSize) + ", i32 1, i32 8,"));
            CHECK(Has(ir, "@.easy_hk_reg_1 = private constant %EasyAttrHookReg {"));
            CHECK(Has(ir, "ptr @easy_struct_desc_410E0001, ptr null, ptr null, i32 1, i32 " + std::to_string(regSize) + ", i32 2, i32 0,"));
            CHECK(Has(ir, LlvmUtf8Literal("gRPC服务")));
            CHECK(Has(ir, LlvmUtf8Literal("demo.UserService")));
            CHECK(Has(ir, LlvmUtf8Literal("gRPC方法")));
            CHECK(Has(ir, LlvmUtf8Literal("/demo.UserService/GetUser")));
            CHECK(Has(ir, LlvmUtf8Literal("数据表")));
            CHECK(Has(ir, LlvmUtf8Literal("users")));

            // 启动注册函数 @easy_register_attr_hooks() 调用支持库 1 槽位 1
            const auto regFn = FnBody(ir, "@easy_register_attr_hooks(");
            CHECK(!regFn.empty());
            CHECK(Has(regFn, "ptr @.easy_hk_reg_0"));
            CHECK(Has(regFn, "ptr @.easy_hk_reg_1"));
            CHECK(Has(regFn, "call void @easy_dyn_call_lib_cmd(i32 1, i32 1, ptr %rret, i32 1, ptr %rbuf)"));
            CHECK(ep.usedLibraries.contains(1u));
            CHECK(ep.usedCommands.contains({1u, 1u}));

            // 主启动入口 @EStartup() 调用 @easy_register_attr_hooks()
            const auto startupFn = FnBody(ir, "@EStartup(");
            CHECK(Has(startupFn, "call void @easy_register_attr_hooks()"));

            // 越界槽位产生告警并跳过
            CHECK(std::ranges::any_of(ep.warnings, [](const std::string& w) { return Has(w, "999"); }));
        }

        // 静态链接模式下通过 GetCmdFuncNames 直接调用静态符号 @"mock_register_attr_hook"
        {
            eobjparse::sections::SystemInfo sys;
            sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
            sys.charset = easyc::text::Charset::Utf8;
            eobjparse::sections::UserInfo uinfo;
            easyc::projection::Input in;
            in.program = &m;
            in.systemInfo = &sys;
            in.userInfo = &uinfo;
            in.extendedAttributes = &attrs;
            in.libraryAttrSchemas = schemas;
            in.runtimeCharset = easyc::text::Charset::Utf8;
            in.settings.rawByRefPassing = 0;

            easyc::codegen::EncodedProgram epStatic;
            epStatic.kind = sys.target;
            epStatic.ids = {mainId};
            easyc::codegen::EmitLlvmProgram(m, in, libs, false, epStatic, false, false, false,
                                            easyc::codegen::LinkMode::Static,
                                            easyc::codegen::SourceDebug::Disabled, nullptr, false);
            const auto regStatic = FnBody(epStatic.llvmModule, "@easy_register_attr_hooks(");
            CHECK(Has(regStatic, "call void @\"mock_register_attr_hook\"(ptr %rret, i32 1, ptr %rbuf)"));
            CHECK(Has(epStatic.llvmModule, "declare void @\"mock_register_attr_hook\"(ptr, i32, ptr)"));
            CHECK(Has(FnBody(epStatic.llvmModule, "@EStartup("), "call void @easy_register_attr_hooks()"));
        }
    }
}

void TestCallSubprogramTextAndBinaryAbi() {
    using AttrKind = eobjparse::sections::AttrTargetKind;
    SyntheticEnv env;
    const int clangMajor = DetectClangMajorVersion();
    const edk::bytes absent{Tb(Tok::EmptyArgument)};

    auto m = env.makeBaseModel();
    const u32 asmId = m.assemblies[0].id;
    const u32 mainId = m.handlers[0].id;
    constexpr u32 kSubTextVoid  = 0x04010041u;
    constexpr u32 kSubRetText   = 0x04010042u;
    constexpr u32 kSubRetBin    = 0x04010043u;
    constexpr u32 kSubRetText2  = 0x04010044u;
    constexpr u32 kSubRetDouble = 0x04010045u;
    constexpr u32 kSubUtf16Call = 0x04010046u;

    // .子程序 sub_text_void (.参数 aa, 文本型)
    AddHandler(m, kSubTextVoid, asmId, "sub_text_void", 0u, 0u, {
        MakeVar(0x250C0401u, "aa", abi::sdt_text),
    });
    SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {})});

    // .子程序 sub_ret_text, 文本型 (.参数 s, 文本型)
    AddHandler(m, kSubRetText, asmId, "sub_ret_text", abi::sdt_text, 0u, {
        MakeVar(0x250C0402u, "s", abi::sdt_text),
    });
    SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0402u)})});

    // .子程序 sub_ret_bin, 字节集
    AddHandler(m, kSubRetBin, asmId, "sub_ret_bin", abi::sdt_bin, 0u, {});
    const u8 rawBin[] = {0x41, 0x42};
    SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {ByteArrayArg(rawBin)})});

    // .子程序 sub_ret_text2, 文本型 (.参数 s, 文本型; .参数 p, 平台无符号整数)
    AddHandler(m, kSubRetText2, asmId, "sub_ret_text2", abi::sdt_text, 0u, {
        MakeVar(0x250C0403u, "s", abi::sdt_text),
        MakeVar(0x250C0404u, "p", abi::sdt_ptr),
    });
    SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0403u)})});

    // .子程序 sub_ret_double, 双精度小数型
    AddHandler(m, kSubRetDouble, asmId, "sub_ret_double", abi::sdt_double, 0u, {});
    SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {NumArg(3.5)})});

    // @边界编码=UTF-16 子程序：验证 boundaryTextParam 2-slot 写入与 UTF-16 动态/直接调用
    AddHandler(m, kSubUtf16Call, asmId, "sub_utf16_call", 0u, 0u, {
        MakeVar(0x250C0405u, "t", abi::sdt_text),
        MakeVar(0x250C0406u, "fn", abi::sdt_ptr),
    });
    SetStatements(m.handlers.back(), {
        CallStmt(692u, 0u, {SubPtrArg(kSubRetText), absent, VarRef(0x250C0405u), VarRef(0x250C0405u)}),
        CallStmt(692u, 0u, {VarRef(0x250C0406u), absent, VarRef(0x250C0405u), VarRef(0x250C0405u)}),
        CallStmt(1u, 0u, {}),
    });

    constexpr u32 kCk = 0x250C0410u, kBin = 0x250C0411u, kDynFn = 0x250C0412u,
                  kBinAddr = 0x250C0413u, kIntRes = 0x250C0414u;
    m.handlers[0].localVariables = {
        MakeVar(kCk, "ck", abi::sdt_text),
        MakeVar(kBin, "bin", abi::sdt_bin),
        MakeVar(kDynFn, "dyn_fn", abi::sdt_ptr),
        MakeVar(kBinAddr, "bin_addr", abi::sdt_ptr),
        MakeVar(kIntRes, "int_res", abi::sdt_int),
    };
    SetStatements(m.handlers[0], {
        // 1) 调用子程序 (&sub_text_void, , , "aaaaa")
        CallStmt(692u, 0u, {SubPtrArg(kSubTextVoid), absent, absent, TextArg("aaaaa")}),
        // 2) 调用子程序 (&sub_ret_text, , ck, "hello") — @easy_subptr 保留返回槽，调用方克隆写入 ck
        CallStmt(692u, 0u, {SubPtrArg(kSubRetText), absent, VarRef(kCk), TextArg("hello")}),
        // 3) 调用子程序 (&sub_ret_text, , , "ignored") — 以完整返回类型调用并忽略（无泄漏/无双重释放）
        CallStmt(692u, 0u, {SubPtrArg(kSubRetText), absent, absent, TextArg("ignored")}),
        // 4) 调用子程序 (&sub_ret_bin, , bin_addr) & 忽略返回值 — @easy_subptr 剥离 8 字节头并保留返回槽
        CallStmt(692u, 0u, {SubPtrArg(kSubRetBin), absent, VarRef(kBinAddr)}),
        CallStmt(692u, 0u, {SubPtrArg(kSubRetBin), absent, absent}),
        // 5) 调用子程序 (dyn_fn, , ck, ck, bin) — 匹配 2 参子程序，传文本与字节集数据指针，返回文本经 @easy_copy 克隆写入
        CallStmt(0u, 0u, {VarRef(kDynFn), CallExpr(691u, 0u, {SubPtrArg(kSubRetText2)})}),
        CallStmt(692u, 0u, {VarRef(kDynFn), absent, VarRef(kCk), VarRef(kCk), VarRef(kBin)}),
        // 6) 调用子程序 (&sub_ret_double, , int_res) — 直接目标返回类型转换（含 x86 i64->double bitcast）
        CallStmt(692u, 0u, {SubPtrArg(kSubRetDouble), absent, VarRef(kIntRes)}),
        CallStmt(1u, 0u, {NumArg(0)}),
    });

    eobjparse::sections::ExtendedAttributes attrs;
    attrs.present = true;
    attrs.Add({.targetId = kSubUtf16Call, .targetKind = AttrKind::Handler, .name = "边界编码", .value = "UTF-16"});

    for (bool x64 : {false, true}) {
        const auto ep = Emit(m, env.libs(),
                             {mainId, kSubTextVoid, kSubRetText, kSubRetBin, kSubRetText2, kSubRetDouble, kSubUtf16Call},
                             x64, &attrs, false, false, eobjparse::sections::CompileTarget::WindowsConsole, clangMajor);
        const auto& ir = ep.llvmModule;
        // 静态返回槽保留 + 统一 @easy_subptr_* 包装
        CHECK(Has(ir, "@easy_subptr_04010041("));
        CHECK(Has(ir, "@easy_subptr_04010042("));
        CHECK(Has(ir, "@easy_subptr_04010043("));
        CHECK(Has(ir, "@easy_subptr_04010044("));
        CHECK(Has(ir, "@easy_subptr_result_04010042 = internal global ptr null"));
        CHECK(Has(ir, "@easy_subptr_result_04010043 = internal global ptr null"));
        CHECK(Has(ir, "@easy_subptr_result_04010044 = internal global ptr null"));

        const auto spRetText = FnBody(ir, "@easy_subptr_04010042(");
        CHECK(Has(spRetText, "call void @easy_release_string_slot(ptr @easy_subptr_result_04010042)"));
        CHECK(Has(spRetText, "store ptr %result, ptr @easy_subptr_result_04010042"));

        const auto spRetBin = FnBody(ir, "@easy_subptr_04010043(");
        CHECK(Has(spRetBin, "call void @easy_release_string_slot(ptr @easy_subptr_result_04010043)"));
        CHECK(Has(spRetBin, "store ptr %result, ptr @easy_subptr_result_04010043"));
        CHECK(Has(spRetBin, "getelementptr i8, ptr %result, i32 8"));

        // @easy_destroy 清理所有 @easy_subptr_result_* 槽
        const auto destroyFn = FnBody(ir, "@easy_destroy(");
        CHECK(Has(destroyFn, "call void @easy_release_string_slot(ptr @easy_subptr_result_04010042)"));
        CHECK(Has(destroyFn, "call void @easy_release_string_slot(ptr @easy_subptr_result_04010043)"));
        CHECK(Has(destroyFn, "call void @easy_release_string_slot(ptr @easy_subptr_result_04010044)"));

        const auto mainFn = FnBody(ir, "@easy_method_04010001(");
        CHECK(Has(mainFn, "@easy_empty_text"));
        CHECK(Has(mainFn, "@easy_subptr_04010041(ptr "));
        CHECK(Has(mainFn, "@easy_subptr_04010042(ptr "));
        CHECK(Has(mainFn, "@easy_subptr_04010043()"));
        CHECK(Has(mainFn, "call ptr @easy_copy(ptr "));
        CHECK(Has(mainFn, "getelementptr i8, ptr "));
        if (!x64)
            CHECK(Has(mainFn, "bitcast i64 "));

        const auto u16Fn = FnBody(ir, "@easy_method_04010046.native_enc(");
        CHECK(Has(u16Fn, "@easy_empty_utf16"));
        CHECK(Has(u16Fn, "@easy_boundary_copy_utf16("));
        CHECK(Has(u16Fn, "@easy_dll_utf16_to_utf8("));
        CHECK(Has(u16Fn, "@easy_dll_utf8_to_utf16("));
        CHECK(Has(u16Fn, "store_ftrk"));

        if (clangMajor > 0) {
            std::string stderrOut;
            const bool irOk = VerifyLlvmIrWithClang(
                ir, x64 ? "x86_64-pc-windows-msvc" : "i686-pc-windows-msvc", &stderrOut);
            if (!irOk) std::cerr << "Clang IR verify failed (CallSubprogram " << (x64 ? "x64" : "x86") << "):\n" << stderrOut << '\n';
            CHECK(irOk);
        }
    }

    auto expectThrow = [&](auto&& fn) {
        try {
            fn();
            return false;
        } catch (const std::runtime_error&) {
            return true;
        }
    };

    // 负例 1：传入 JSON 实参 / JSON 结果必须被拒绝
    {
        auto mBadArg = env.makeBaseModel();
        constexpr u32 kJsonVar = 0x250C0420u, kFnVar = 0x250C0421u;
        mBadArg.handlers[0].localVariables = {
            MakeVar(kJsonVar, "j", abi::kJsonDataType),
            MakeVar(kFnVar, "fn", abi::sdt_ptr),
        };
        SetStatements(mBadArg.handlers[0], {
            CallStmt(692u, 0u, {VarRef(kFnVar), absent, absent, VarRef(kJsonVar)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        CHECK(expectThrow([&] { (void)Emit(mBadArg, env.libs(), {mBadArg.handlers[0].id}, false); }));

        auto mBadRet = env.makeBaseModel();
        mBadRet.handlers[0].localVariables = {
            MakeVar(kJsonVar, "j", abi::kJsonDataType),
            MakeVar(kFnVar, "fn", abi::sdt_ptr),
        };
        SetStatements(mBadRet.handlers[0], {
            CallStmt(692u, 0u, {VarRef(kFnVar), absent, VarRef(kJsonVar)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        CHECK(expectThrow([&] { (void)Emit(mBadRet, env.libs(), {mBadRet.handlers[0].id}, false); }));
    }

    // 负例 2：结果变量为字节集（无论直接还是动态调用）必须被拒绝
    {
        auto mBinRetDirect = env.makeBaseModel();
        AddHandler(mBinRetDirect, kSubRetBin, mBinRetDirect.assemblies[0].id, "sub_ret_bin", abi::sdt_bin, 0u, {});
        SetStatements(mBinRetDirect.handlers.back(), {CallStmt(1u, 0u, {ByteArrayArg(rawBin)})});
        mBinRetDirect.handlers[0].localVariables = {MakeVar(kBin, "bin", abi::sdt_bin)};
        SetStatements(mBinRetDirect.handlers[0], {
            CallStmt(692u, 0u, {SubPtrArg(kSubRetBin), absent, VarRef(kBin)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        CHECK(expectThrow([&] { (void)Emit(mBinRetDirect, env.libs(), {mBinRetDirect.handlers[0].id, kSubRetBin}, false); }));

        auto mBinRetDyn = env.makeBaseModel();
        mBinRetDyn.handlers[0].localVariables = {
            MakeVar(kBin, "bin", abi::sdt_bin),
            MakeVar(kDynFn, "fn", abi::sdt_ptr),
        };
        SetStatements(mBinRetDyn.handlers[0], {
            CallStmt(692u, 0u, {VarRef(kDynFn), absent, VarRef(kBin)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        CHECK(expectThrow([&] { (void)Emit(mBinRetDyn, env.libs(), {mBinRetDyn.handlers[0].id}, false); }));
    }

    // 负例 3：无返回值直接目标提供结果变量 / 类方法 / @异步 / @可错误 / 非法形参（字节集）必须被拒绝
    {
        auto mVoidRet = env.makeBaseModel();
        AddHandler(mVoidRet, kSubTextVoid, mVoidRet.assemblies[0].id, "sub_void", 0u, 0u, {});
        SetStatements(mVoidRet.handlers.back(), {CallStmt(1u, 0u, {})});
        mVoidRet.handlers[0].localVariables = {MakeVar(kIntRes, "r", abi::sdt_int)};
        SetStatements(mVoidRet.handlers[0], {
            CallStmt(692u, 0u, {SubPtrArg(kSubTextVoid), absent, VarRef(kIntRes)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        CHECK(expectThrow([&] { (void)Emit(mVoidRet, env.libs(), {mVoidRet.handlers[0].id, kSubTextVoid}, false); }));

        auto mAsync = env.makeBaseModel();
        constexpr u32 kAsyncId = 0x04010051u;
        AddHandler(mAsync, kAsyncId, mAsync.assemblies[0].id, "async_sub", abi::sdt_int, 0u, {});
        SetStatements(mAsync.handlers.back(), {CallStmt(1u, 0u, {NumArg(1)})});
        SetStatements(mAsync.handlers[0], {
            CallStmt(692u, 0u, {SubPtrArg(kAsyncId), absent, absent}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        eobjparse::sections::ExtendedAttributes aAsync;
        aAsync.present = true;
        aAsync.Add({.targetId = kAsyncId, .targetKind = AttrKind::Handler, .name = "异步", .value = "真"});
        CHECK(expectThrow([&] { (void)Emit(mAsync, env.libs(), {mAsync.handlers[0].id, kAsyncId}, false, &aAsync); }));

        eobjparse::sections::ExtendedAttributes aFall;
        aFall.present = true;
        aFall.Add({.targetId = kAsyncId, .targetKind = AttrKind::Handler, .name = "可错误", .value = "真"});
        CHECK(expectThrow([&] { (void)Emit(mAsync, env.libs(), {mAsync.handlers[0].id, kAsyncId}, false, &aFall); }));

        auto mCls = env.makeBaseModel();
        constexpr u32 kClsId = 0x490C0001u, kClsMethod = 0x04010052u;
        mCls.assemblies.push_back({.id = kClsId, .name = "MyCls"});
        AddHandler(mCls, kClsMethod, kClsId, "m", 0u, 0u, {});
        SetStatements(mCls.handlers.back(), {CallStmt(1u, 0u, {})});
        SetStatements(mCls.handlers[0], {
            CallStmt(692u, 0u, {SubPtrArg(kClsMethod), absent, absent}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        CHECK(expectThrow([&] { (void)Emit(mCls, env.libs(), {mCls.handlers[0].id, kClsMethod}, false); }));

        auto mBinParam = env.makeBaseModel();
        constexpr u32 kBinParamSub = 0x04010053u;
        AddHandler(mBinParam, kBinParamSub, mBinParam.assemblies[0].id, "takes_bin", 0u, 0u, {
            MakeVar(0x250C0430u, "b", abi::sdt_bin),
        });
        SetStatements(mBinParam.handlers.back(), {CallStmt(1u, 0u, {})});
        mBinParam.handlers[0].localVariables = {MakeVar(kBin, "bin", abi::sdt_bin)};
        SetStatements(mBinParam.handlers[0], {
            CallStmt(692u, 0u, {SubPtrArg(kBinParamSub), absent, absent, VarRef(kBin)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        CHECK(expectThrow([&] { (void)Emit(mBinParam, env.libs(), {mBinParam.handlers[0].id, kBinParamSub}, false); }));
    }

    // 负例 4：DLL 命令参数为 JSON 或含 JSON 成员的自定义类型在代码生成阶段必须被拒绝
    {
        auto mDllJson = env.makeBaseModel();
        constexpr u32 kDllJson = 0x0A010061u, kJsonVar = 0x250C0440u;
        AddDll(mDllJson, kDllJson, "DllTakeJson", abi::sdt_int, {{0x250C0441u, abi::kJsonDataType, 0}});
        mDllJson.handlers[0].localVariables = {MakeVar(kJsonVar, "j", abi::kJsonDataType)};
        SetStatements(mDllJson.handlers[0], {
            CallStmt(kDllJson, 0xFFFDu, {VarRef(kJsonVar)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        CHECK(expectThrow([&] { (void)Emit(mDllJson, env.libs(), {mDllJson.handlers[0].id}, false); }));

        auto mDllJsonRec = env.makeBaseModel();
        constexpr u32 kDllRec = 0x0A010062u, kJsonRec = 0x410C0001u, kRecVar = 0x250C0442u;
        AddDataType(mDllJsonRec, kJsonRec, "HasJson", {
            MakeVar(0x350C0443u, "id", abi::sdt_int),
            MakeVar(0x350C0444u, "payload", abi::kJsonDataType),
        });
        AddDll(mDllJsonRec, kDllRec, "DllTakeJsonRec", abi::sdt_int, {{0x250C0445u, kJsonRec, 2}});
        mDllJsonRec.handlers[0].localVariables = {MakeVar(kRecVar, "r", kJsonRec)};
        SetStatements(mDllJsonRec.handlers[0], {
            CallStmt(kDllRec, 0xFFFDu, {VarRef(kRecVar)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        CHECK(expectThrow([&] { (void)Emit(mDllJsonRec, env.libs(), {mDllJsonRec.handlers[0].id}, false); }));

        auto mDllAnyJson = env.makeBaseModel();
        constexpr u32 kDllAny = 0x0A010063u;
        AddDll(mDllAnyJson, kDllAny, "DllTakeAny", abi::sdt_int, {{0x250C0446u, abi::sdt_all, 0}});
        mDllAnyJson.handlers[0].localVariables = {MakeVar(kJsonVar, "j", abi::kJsonDataType)};
        SetStatements(mDllAnyJson.handlers[0], {
            CallStmt(kDllAny, 0xFFFDu, {VarRef(kJsonVar)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        CHECK(expectThrow([&] { (void)Emit(mDllAnyJson, env.libs(), {mDllAnyJson.handlers[0].id}, false); }));
    }
}

} // namespace easyc::tests::codegen
