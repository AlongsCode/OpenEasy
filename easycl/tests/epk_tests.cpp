// 易包导出符号名、配套 .ec 裁剪与 0x12 扩展属性写出测试

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "dll_export.hpp"
#include "driver/module_compile.hpp"
#include "easyc/project/package_functions.hpp"
#include "eobjparse/archive/reader.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::cerr << "FAIL " << __LINE__ << ": " << #cond << '\n';           \
        }                                                                        \
    } while (false)

edk::bytes ReadFileBytes(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const auto sz = in ? in.tellg() : std::streampos(0);
    if (sz <= 0) return {};
    edk::bytes out(static_cast<std::size_t>(sz), 0);
    in.seekg(0);
    in.read(reinterpret_cast<char*>(out.mutable_data()), sz);
    return out;
}

}  // namespace

int main() {
    using namespace easyc;
    using namespace easyc::codegen;

    // 1. 纯 ASCII 十六进制导出符号名（公开类方法带类名隔离）
    CHECK(dll_export::EpkSymbolName("Alpha") == "__easy_epk_416c706861");
    CHECK(dll_export::EpkSymbolName("整数加法") == "__easy_epk_e695b4e695b0e58aa0e6b395");
    CHECK(dll_export::EpkSymbolName("Inc", "Counter") == "__easy_epk_cls_436f756e746572_496e63");
    CHECK(dll_export::EpkSymbolName("递增", "计数器类") != dll_export::EpkSymbolName("递增"));

    const auto raw = ReadFileBytes(std::filesystem::path(EASYCL_TESTS_SOURCE_DIR) / "data" / "dll_exports_gbk.e");
    auto srcArch = eobjparse::archive::ReadArchive(raw);
    CHECK(srcArch.has_value());
    if (!srcArch) return EXIT_FAILURE;
    auto sys = eobjparse::sections::ReadSystemInfo(*srcArch);
    auto prog = eobjparse::sections::ReadProgram(*srcArch, sys->charset);
    auto res = eobjparse::sections::ReadProgramResource(*srcArch, sys->charset);
    CHECK(sys && prog && res && prog->handlers.size() == 4u);
    if (!sys || !prog || !res) return EXIT_FAILURE;

    // 2. 配套 .ec：剔除私有 _启动子程序、清空公开子程序体、写 0x0D 与 _-@M<EPK_...> 备注
    eobjparse::sections::AuxInfo3 noProt;
    auto ecArch = eobjparse::archive::ReadArchive(
        BuildPackageCompanionEcBytes(*srcArch, *prog, *res, "测试易包", noProt, sys->charset));
    CHECK(ecArch.has_value());
    if (ecArch) {
        auto ecSys = eobjparse::sections::ReadSystemInfo(*ecArch);
        auto ecProg = eobjparse::sections::ReadProgram(*ecArch, sys->charset);
        CHECK(ecSys && ecSys->fileType == eobjparse::sections::FileType::Module &&
              ecSys->target == eobjparse::sections::CompileTarget::WindowsModule);
        CHECK(ecProg && ecProg->mainMethod == 0u && ecProg->handlers.size() == 3u &&
              ecProg->assemblies[0].remark.find("_-@M<EPK_测试易包>") != std::string::npos);
        if (ecProg) {
            for (const auto& h : ecProg->handlers)
                CHECK(h.IsPublic() && h.code.statements.empty() && h.localCount == 0u);
            auto ecPkgs = eobjparse::sections::ReadPackageInfo(*ecArch, ecProg->handlers.size(), sys->charset);
            CHECK(ecPkgs && ecPkgs->NonEmptyCount() == 3u && ecPkgs->packageNames[0] == "测试易包");
        }
    }

    // 3. 公开类保留成员布局与虚表方法顺序、剔除空析构与私有类
    program::ProgramModel withClasses = *prog;
    program::Assembly pubCls;
    pubCls.id = 0x49010010u; pubCls.classFlags = 1u; pubCls.baseClass = 0xFFFFFFFFu; pubCls.name = "计数器类";
    pubCls.variableCount = 1u;
    pubCls.variablesRaw = edk::bytes{0x01,0x00,0x01,0x15,0x00,0x00,0x00,0x00,0x0A,0x00,0x00,0x00,
                                     0x01,0x03,0x00,0x80,0x00,0x00,0x00,'v',0x00,0x00};
    pubCls.variableList = eobjparse::sections::DecodeVariables(1u, pubCls.variablesRaw, sys->charset);
    auto mkH = [](u32 id, u32 asmId, u32 flg, u32 ret, const char* nm, bool hasBody) {
        program::Handler h;
        h.id = id; h.assembly = asmId; h.flags = flg; h.resultType = ret; h.name = nm;
        if (hasBody) h.code.statements = edk::bytes{0x6A, 0x0D};
        return h;
    };
    const u32 pubMethodId = 0x04010021u;
    pubCls.members = {0x04010020u, 0x04010024u, pubMethodId, 0x04010022u};
    program::Assembly privCls;
    privCls.id = 0x49010011u; privCls.baseClass = 0xFFFFFFFFu; privCls.name = "私有类";
    withClasses.assemblies.push_back(pubCls);
    withClasses.assemblies.push_back(privCls);
    withClasses.handlers.push_back(mkH(0x04010020u, pubCls.id, 0x30u, 0, "_初始化", true));
    withClasses.handlers.push_back(mkH(0x04010024u, pubCls.id, 0x30u, 0, "_销毁", false));
    withClasses.handlers.push_back(mkH(pubMethodId, pubCls.id, 0x38u, 0x80000301u, "递增", true));
    withClasses.handlers.push_back(mkH(0x04010022u, pubCls.id, 0x30u, 0x80000301u, "内部步进", true));
    withClasses.handlers.push_back(mkH(0x04010023u, privCls.id, 8u, 0, "不会导出", false));

    auto clsArch = eobjparse::archive::ReadArchive(
        BuildPackageCompanionEcBytes(*srcArch, withClasses, *res, "类易包", noProt, sys->charset));
    CHECK(clsArch.has_value());
    if (clsArch) {
        auto clsProg = eobjparse::sections::ReadProgram(*clsArch, sys->charset);
        CHECK(clsProg.has_value());
        if (clsProg) {
            const auto* outCls = clsProg->FindAssembly(pubCls.id);
            CHECK(clsProg->assemblies.size() == 2u && clsProg->handlers.size() == 6u &&
                  clsProg->FindAssembly(privCls.id) == nullptr);
            CHECK(outCls && outCls->IsPublicClass() && outCls->members.size() == 3u &&
                  outCls->variableList.size() == 1u && outCls->variableList[0].name == "v");
            auto pkgs = eobjparse::sections::ReadPackageInfo(*clsArch, clsProg->handlers.size(), sys->charset);
            CHECK(pkgs && pkgs->NonEmptyCount() == 6u);
        }
    }

    // 4. 源归档无 0x12 段时，模块/易包 .ec 仍须写出扩展属性并剥离 @启用条件
    CHECK(srcArch->Find(eobjparse::archive::SectionKind::ExtendedAttributes) == nullptr);
    eobjparse::sections::ExtendedAttributes attrs;
    attrs.present = true;
    attrs.Add({0x0A010001u, 0u, eobjparse::sections::AttrTargetKind::DllCommand, 0, 0, "边界编码", "GBK"});
    attrs.Add({pubMethodId, 0u, eobjparse::sections::AttrTargetKind::Handler, 0, 0, "异步", "真"});
    attrs.Add({pubMethodId, 0u, eobjparse::sections::AttrTargetKind::Handler, 0, 0, "启用条件", "DEBUG"});

    auto checkAttrsOut = [&](const edk::bytes& archiveBytes) {
        auto a = eobjparse::archive::ReadArchive(archiveBytes);
        CHECK(a.has_value());
        if (!a) return;
        auto p = eobjparse::sections::ReadExtendedAttributes(*a);
        CHECK(p && p->present && p->entries.size() == 2u &&
              p->FindFirst(0x0A010001u, 0u, "边界编码") != nullptr &&
              p->FindFirst(pubMethodId, 0u, "启用条件") == nullptr);
    };
    eobjparse::sections::InitialModules emptyInit;
    eobjparse::sections::PackageInfo emptyPkg;
    checkAttrsOut(BuildModuleArchiveBytes(*srcArch, *prog, *res, emptyInit, emptyPkg, noProt,
                                          sys->charset, true, true, &attrs));
    checkAttrsOut(BuildPackageCompanionEcBytes(*srcArch, withClasses, *res, "类易包", noProt, sys->charset, &attrs));

    std::cout << "epk_tests: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
