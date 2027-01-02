#include "driver/compile_internal.hpp"
#include "driver/module_compile.hpp"
#include "driver/static_link.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "packaging/pe_resources.hpp"
#include "resource_ids.h"

#include <windows.h>

#include <algorithm>
#include <cwchar>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace easyc::codegen::compile_detail {
namespace {

void publishCompiledImage(const LinkPackageContext &ctx, const edk::bytes &image) {
    if (ctx.spec.isStaticLib()) {
        WriteNewBinaryFile(ctx.target, {image.data(), image.size()});
        return;
    }
    if (std::max({ctx.user.major, ctx.user.minor, ctx.user.build, ctx.user.revision}) > UINT16_MAX)
        throw std::runtime_error("version exceeds 16 bits");
    if (ctx.spec.isDynamic()) {
        const fs::path libInstallRoot = rt::InstallRootForLibraries(ctx.libDir);
        for (size_t i = 0; i < ctx.session.bindings.files.size(); ++i) {
            if (!ctx.generated.usedLibraries.contains(static_cast<u32>(i)))
                continue;
            (void)ctx.session.ensureLoaded(i);
            const auto &runtime = ctx.session.bindings.files[i];
            if (runtime.empty())
                continue;
            if (ctx.spec.is64Bit()) {
                const fs::path x64Runtime = FindX64LibraryFile(libInstallRoot, runtime.filename());
                if (x64Runtime.empty())
                    throw std::runtime_error("缺少 64 位动态支持库: libs/" +
                                             text::WideToUtf8(runtime.stem().wstring()) + "/native/win64/" +
                                             text::WideToUtf8(runtime.filename().wstring()));
                if (i == 0 && ctx.line.debug) {
                    auto release = x64Runtime.filename();
                    release.replace_extension(L".fnr");
                    // F5 调试载体固定加载同目录的 ert.fnr。
                    StageDependency(x64Runtime, ctx.target.parent_path() / release, true);
                } else {
                    StageDependency(x64Runtime, ctx.target.parent_path() / x64Runtime.filename(), ctx.line.debug);
                }
            } else if (i == 0) {
                if (!fs::is_regular_file(runtime))
                    throw std::runtime_error("缺少 32 位动态核心库: " + text::WideToUtf8(runtime.wstring()));
                if (ctx.line.debug) {
                    auto release = runtime;
                    release.replace_extension(L".fnr");
                    // F5 调试载体固定加载同目录的 ert.fnr。
                    StageDependency(runtime, ctx.target.parent_path() / release.filename(), true);
                } else {
                    // 标准链接直接调用核心库的 EasyclGetDynamicRuntimeApi。
                    StageDependency(runtime, ctx.target.parent_path() / runtime.filename(), false);
                }
            } else {
                if (!fs::is_regular_file(runtime))
                    throw std::runtime_error("缺少 32 位动态支持库: " + text::WideToUtf8(runtime.wstring()));
                // 支持库固定使用同目录 .fne，通过 GetNewInf 取命令表。
                StageDependency(runtime, ctx.target.parent_path() / runtime.filename(), ctx.line.debug);
            }
        }
    }
    if (ctx.spec.isAndroid() && !ctx.spec.isStaticLib()) {
        WriteNewBinaryFile(ctx.target, {image.data(), image.size()});
        return;
    }
    for (const auto &dll : ctx.program.dllCommands) {
        fs::path file = ctx.source.parent_path() / text::Utf8ToWide(dll.library);
        if (!dll.library.empty() && _wcsicmp(file.extension().c_str(), L".lib") &&
            _wcsicmp(file.extension().c_str(), L".obj") && fs::is_regular_file(file))
            StageDependency(file, ctx.target.parent_path() / file.filename());
    }
    if (ctx.spec.isElf()) {
        WriteNewBinaryFile(ctx.target, {image.data(), image.size()});
        return;
    }
    auto result = PublishNativeImage(ctx.target, image, ctx.user);
    if (!result)
        throw std::runtime_error(result.error().ToString());
}

}  // namespace

edk::bytes ReadBinaryFile(const fs::path &path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    auto size = f.tellg();
    if (size <= 0 || size > UINT32_MAX)
        throw std::runtime_error("cannot read " + text::WideToUtf8(path.wstring()));
    edk::bytes bytes(static_cast<size_t>(size));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char *>(bytes.mutable_data()), size))
        throw std::runtime_error("file read failed");
    return bytes;
}

edk::bytes LoadPackagingAsset(int id) {
    auto res = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
    const auto *data = res ? static_cast<const u8 *>(LockResource(LoadResource(nullptr, res))) : nullptr;
    if (!data)
        throw std::runtime_error("missing packaging resource");
    return {data, data + SizeofResource(nullptr, res)};
}

void StageDependency(const fs::path &file, const fs::path &dest, bool preferHardLink) {
    if (fs::exists(dest)) {
        if (fs::equivalent(file, dest) || std::ranges::equal(ReadBinaryFile(file), ReadBinaryFile(dest)))
            return;
        throw std::runtime_error("conflicting runtime dependency: " + text::WideToUtf8(dest.wstring()));
    }
    if (preferHardLink && CreateHardLinkW(dest.c_str(), file.c_str(), nullptr))
        return;
    fs::copy_file(file, dest);
}

edk::bytes BuildManifestBytes(const config::CommandLine &line, const config::TargetSpec &spec) {
    auto manifest = line.omitManifest       ? edk::bytes{}
                    : line.manifest.empty() ? LoadPackagingAsset(ID_DEFAULT_MANIFEST)
                                            : ReadBinaryFile(text::Utf8ToWide(line.manifest));
    if (spec.isWindows() && spec.is64Bit() && line.manifest.empty() && !manifest.empty()) {
        std::string xml(manifest.begin(), manifest.end());
        constexpr std::string_view attribute = "processorArchitecture=\"x86\"";
        for (size_t at = xml.find(attribute); at != std::string::npos; at = xml.find(attribute, at))
            xml.replace(at, attribute.size(), "processorArchitecture=\"amd64\"");
        manifest.assign(xml.data(), xml.size());
    }
    return manifest;
}

edk::bytes BuildIconBytes(const config::CommandLine &line, const program::ProgramModel &program) {
    auto icon = line.icon.empty() ? program.programIcon
                                  : ReadBinaryFile(text::Utf8ToWide(line.icon));
    if (icon.empty())
        icon = LoadPackagingAsset(ID_DEFAULT_ICON);
    return icon;
}

void LinkAndPackageOutput(const LinkPackageContext &ctx) {
    if (ctx.spec.isDynamic()) {
        edk::bytes payload;
        auto image = LinkDynamic(ctx.generated, ctx.line, ctx.spec,
                                 BuildIconBytes(ctx.line, ctx.program), ctx.manifest,
                                 ctx.line.debug ? &payload : nullptr);
        if (!ctx.line.debug) {
            publishCompiledImage(ctx, image);
            if (ctx.spec.isEpk())
                WriteNewBinaryFile(ctx.companionEcPath, {ctx.companionEcBytes.data(), ctx.companionEcBytes.size()});
            if (ctx.line.verbose)
                std::cout << (ctx.spec.isEpk() ? (ctx.spec.is64Bit() ? "EPK x64 dynamic: " : "EPK dynamic: ")
                                               : (ctx.spec.is64Bit() ? "LLVM x64 dynamic: " : "LLVM dynamic: "))
                          << "modules=" << ctx.modules.modules.size() << " forms=" << ctx.forms.size()
                          << " generated=" << ctx.generated.ids.size()
                          << " IR=" << ctx.generated.llvmModule.size() << " bytes"
                          << (ctx.spec.isEpk() ? (" ec=" + std::to_string(ctx.companionEcBytes.size()) + " bytes") : "")
                          << '\n';
            return;
        }
        auto payloadPath = ctx.target;
        payloadPath.replace_extension(L".debug.bin");
        // noreplace 避免并发编译覆盖现有调试数据；整组发布失败可重试。
        std::ofstream file(payloadPath, std::ios::binary | std::ios::noreplace);
        if (!file) throw std::runtime_error("cannot create new debug payload: " + text::WideToUtf8(payloadPath.wstring()));
        try {
            file.exceptions(std::ios::failbit | std::ios::badbit);
            file.write(reinterpret_cast<const char *>(payload.data()), payload.size());
            file.close();
            publishCompiledImage(ctx, image);
        } catch (...) {
            file.exceptions(std::ios::goodbit);
            if (file.is_open()) file.close();
            std::error_code ignored;
            fs::remove(payloadPath, ignored);
            throw;
        }
        if (ctx.line.verbose)
            std::cout << "LLVM debug: modules=" << ctx.modules.modules.size() << " forms=" << ctx.forms.size()
                      << " generated=" << ctx.generated.ids.size() << " payload=" << payload.size() << " bytes\n";
        return;
    }

    struct IrFile {
        HANDLE handle = INVALID_HANDLE_VALUE;
        bool committed = false;
        ~IrFile() {
            if (handle != INVALID_HANDLE_VALUE) {
                if (!committed) {
                    FILE_DISPOSITION_INFO remove{TRUE};
                    SetFileInformationByHandle(handle, FileDispositionInfo, &remove, sizeof(remove));
                }
                CloseHandle(handle);
            }
        }
    } ir;
    {
        ir.handle = CreateFileW(ctx.llvmPath.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
        if (ir.handle == INVALID_HANDLE_VALUE)
            throw std::runtime_error("cannot create LLVM IR: " + text::WideToUtf8(ctx.llvmPath.wstring()));
        const auto size = static_cast<DWORD>(ctx.generated.llvmModule.size());
        DWORD written = 0;
        if (!size || size != ctx.generated.llvmModule.size() ||
            !WriteFile(ir.handle, ctx.generated.llvmModule.data(), size, &written, nullptr) || written != size)
            throw std::runtime_error("cannot write LLVM IR");
    }
    if (ctx.line.emitX64Ir) {
        ir.committed = true;
        return;
    }
    auto image = ctx.spec.isStaticLib()
        ? LinkStaticArchive(ctx.generated, ctx.line, ctx.spec)
        : LinkStatic(ctx.generated, ctx.session.bindings, ctx.line, ctx.spec,
                     BuildIconBytes(ctx.line, ctx.program), ctx.manifest);
    publishCompiledImage(ctx, image);
    if (ctx.spec.isEpk())
        WriteNewBinaryFile(ctx.companionEcPath, {ctx.companionEcBytes.data(), ctx.companionEcBytes.size()});
    ir.committed = true;
    if (ctx.line.verbose)
        std::cout << (ctx.spec.isStaticLib() ? "StaticLib: " : (ctx.spec.isEpk() ? "EPK static: " : "LLVM: "))
                  << "modules=" << ctx.modules.modules.size() << " forms=" << ctx.forms.size()
                  << " generated=" << ctx.generated.ids.size()
                  << " IR=" << ctx.generated.llvmModule.size() << " bytes"
                  << (ctx.spec.isEpk() ? (" ec=" + std::to_string(ctx.companionEcBytes.size()) + " bytes") : "")
                  << '\n';
}

}  // namespace easyc::codegen::compile_detail
