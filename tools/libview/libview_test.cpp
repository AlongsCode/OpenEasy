#include "ec_module_core.hpp"
#include "fne_sandbox_client.hpp"
#include "libview_core.hpp"

#include <edk/ids.hpp>
#include <eobjparse/project.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

int g_failures = 0;

void check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "[失败] 行 %d: %s\n", line, expr);
        ++g_failures;
    }
}

#define EXPECT(cond) check((cond), #cond, __LINE__)

} // namespace

int main() {
    using namespace libview;

    // 1. ABI 解码与状态标签
    EXPECT(clean_category_name("0000网络通讯") == "网络通讯");
    EXPECT(decode_data_type_name(edk::abi::Raw(edk::abi::SystemDataType::Text)) == "文本型");
    EXPECT(decode_data_type_name(edk::abi::Raw(edk::abi::SystemDataType::Int64)) == "长整数型");
    EXPECT(decode_property_kind_name(edk::abi::Raw(edk::abi::PropertyKind::Color)) == "颜色");
    EXPECT(decode_language_name(edk::abi::Raw(edk::abi::lang::utf8)).find("UTF-8") != std::string::npos);
    const auto cmd_tags = decode_cmd_state_tags(
        static_cast<std::uint16_t>(edk::abi::Raw(edk::abi::CommandState::Async) |
                                   edk::abi::Raw(edk::abi::CommandState::Fallible)));
    EXPECT(cmd_tags == (std::vector<std::string>{"异步", "可错误"}));

    // 2. 发现 bin/libs 并离线加载包元数据
    const auto cwd = std::filesystem::current_path();
    const auto libs_root = discover_libs_root(cwd / "bin");
    EXPECT(!libs_root.empty());
    EXPECT(scan_installed_libraries(libs_root).size() >= 60);

    if (!libs_root.empty()) {
        LoadOptions opts{.exe_dir = libs_root.parent_path()};
        LoadedLibrary loaded;
        std::string err;
        EXPECT(load_library_target(libs_root / "internet", opts, loaded, err));
        EXPECT(loaded.source == LoadSource::OfflineMetaJson && loaded.meta.file_stem == "internet");
        EXPECT(loaded.meta.commands.size() > 10 && loaded.package.has_meta_json && !loaded.binary_deps.empty());
    }

#ifdef _WIN32
    // 3. 32/64 位独立沙盒加载与旧版 GBK .fne 探测
    if (!libs_root.empty()) {
        LoadOptions opts{.exe_dir = libs_root.parent_path()};
        auto check_sandbox = [&](const std::filesystem::path& p, uint32_t bits, LoadSource src) {
            EXPECT(std::filesystem::is_regular_file(p));
            EXPECT(inspect_pe_file(p).bitness == bits);
            LoadedLibrary loaded;
            std::string err;
            EXPECT(load_library_target(p, opts, loaded, err));
            EXPECT(loaded.source == src && loaded.pe_bitness == bits && loaded.sandbox_isolated &&
                   loaded.sha256_hex.size() == 64u && !loaded.meta.commands.empty());
        };
        check_sandbox(libs_root / "internet" / "native" / "win64" / "internet.fne", 64u, LoadSource::SandboxProbe64);
        check_sandbox(libs_root / "ert" / "native" / "win32" / "ert.fne", 32u, LoadSource::SandboxProbe32);

        const auto gbk_fne = libs_root.parent_path() / "ToBeDel" / "krnln.fne";
        if (std::filesystem::is_regular_file(gbk_fne)) {
            LoadedLibrary loaded;
            std::string err;
            EXPECT(load_library_target(gbk_fne, opts, loaded, err) && loaded.source == LoadSource::SandboxProbe32 &&
                   loaded.meta.commands.size() > 300);
        }
    }
#endif

    // 4. 真实 .ec 模块解析（若存在）与合成 .ec 回归（剥离私有类型、krnln 控件、公开 DLL）
    const auto sample_ec = cwd / "out" / "dictqa" / edk::pkg::utf8_to_path("精易模块.ec");
    if (std::filesystem::is_regular_file(sample_ec) && !libs_root.empty()) {
        LoadedEcModule mod;
        std::string err;
        EXPECT(load_ec_module_file(sample_ec, libs_root, mod, err) && mod.public_sub_count > 100 && mod.sha256_hex.size() == 64u);
        for (const auto& s : mod.subroutines)
            for (const auto& a : s.args)
                EXPECT(a.type_name.find("核心支持库.类型#") == std::string::npos && a.type_name.find("用户类型#") == std::string::npos);
    }

    if (!libs_root.empty()) {
        eobjparse::Project proj;
        proj.hasSystemInfo = true; proj.systemInfo.charset = eobjparse::text::Charset::Utf8;
        proj.systemInfo.fileType = eobjparse::sections::FileType::Module;
        proj.systemInfo.target = eobjparse::sections::CompileTarget::WindowsModule;
        proj.hasUserInfo = true; proj.userInfo.programName = "合成回归模块"; proj.userInfo.exportPublicClassMethods = 1;
        proj.hasProgram = true;
        proj.program.libraries.push_back({.guid = "d09f2340818511d396f6aaf844c7e325", .major = 5, .minor = 7, .wellFormed = true, .file = "krnln", .name = "系统核心支持库"});

        constexpr uint32_t kDt = 0x41015C4Eu, kCls = 0x49010001u, kMethod = 0x04010001u, kDll = 0x0A010001u;
        eobjparse::sections::DataType dt{.id = kDt, .flags = 0u, .memberCount = 3};
        for (int i = 0; i < 3; ++i)
            dt.memberList.push_back({.id = 0x15010001u + i, .type = edk::abi::Raw(edk::abi::SystemDataType::Int), .decoded = true});
        proj.program.dataTypes.push_back(dt);
        proj.program.assemblies.push_back({.id = kCls, .classFlags = 1u, .name = "外部树型框", .members = {kMethod},
                                           .variableCount = 1, .variableList = {{.id = 0x15010010u, .type = kDt, .name = "集_单一项目", .decoded = true}}});
        proj.program.handlers.push_back({.id = kMethod, .assembly = kCls, .flags = 0x08u, .resultType = kDt, .name = "绘制控件",
                                         .argumentCount = 2,
                                         .argumentVariables = {{.id = 0x25010001u, .type = 0x00010001u, .name = "目标窗口", .decoded = true},
                                                               {.id = 0x25010002u, .type = 0x00010008u, .name = "目标画板", .decoded = true}}});
        proj.program.dllCommands.push_back({.id = kDll, .flags = 0x08u, .returnType = edk::abi::Raw(edk::abi::SystemDataType::Int),
                                            .name = "取窗口句柄", .library = "user32.dll", .api = "GetDesktopWindow"});

        const auto bytes = eobjparse::WriteProjectBytes(proj, {.rebuildVariableTables = true});
        const auto tmp_ec = std::filesystem::temp_directory_path() / "easy_libview_synthetic_test.ec";
        {
            std::ofstream ofs(tmp_ec, std::ios::binary);
            ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        }
        LoadedEcModule smod;
        std::string serr;
        EXPECT(load_ec_module_file(tmp_ec, libs_root, smod, serr));
        std::error_code rm_ec;
        std::filesystem::remove(tmp_ec, rm_ec);

        EXPECT(smod.subroutines.size() == 1u && smod.subroutines[0].return_type == "私有结构#1" &&
               smod.subroutines[0].args.size() == 2u && smod.subroutines[0].args[0].type_name == "窗口" &&
               smod.subroutines[0].args[1].type_name == "画板");
        EXPECT(smod.public_dll_count == 1);
    }

    // 5. 静态 PE64 / ELF64 导入导出依赖解析
    if (!libs_root.empty()) {
        const auto pe64_p = libs_root / "internet" / "native" / "win64" / "internet.fne";
        if (std::filesystem::is_regular_file(pe64_p)) {
            const auto bi = inspect_binary_dependencies(pe64_p, "Win64 internet.fne");
            EXPECT(bi.ok && bi.format == BinaryFormat::PE64 && bi.total_imported_functions() > 10 && !bi.exports.empty());
        }
        const auto elf_p = libs_root / "internet" / "native" / "linux-x64-glibc" / "libinternet.so";
        if (std::filesystem::is_regular_file(elf_p)) {
            const auto bi = inspect_binary_dependencies(elf_p, "Linux libinternet.so");
            EXPECT(bi.ok && bi.format == BinaryFormat::ELF64 && !bi.imports.empty());
        }
    }

    if (g_failures == 0) {
        std::printf("ALL EASYLIBVIEW TESTS PASSED.\n");
        return 0;
    }
    std::fprintf(stderr, "EASYLIBVIEW TESTS FAILED: %d failure(s).\n", g_failures);
    return 1;
}
