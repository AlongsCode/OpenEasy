#include "easyc/config/target_spec.hpp"

#include "easyc/config/command_line.hpp"
#include "eobjparse/sections/system_info.hpp"

namespace easyc::config {
namespace {

bool ExtMatches(std::string_view ext, std::string_view wantedNoDot) noexcept {
    if (!ext.empty() && ext.front() == '.')
        ext.remove_prefix(1);
    if (ext.size() != wantedNoDot.size())
        return false;
    for (std::size_t i = 0; i < ext.size(); ++i) {
        auto a = static_cast<unsigned char>(ext[i]);
        auto b = static_cast<unsigned char>(wantedNoDot[i]);
        if (a >= 'A' && a <= 'Z')
            a = static_cast<unsigned char>(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z')
            b = static_cast<unsigned char>(b + ('a' - 'A'));
        if (a != b)
            return false;
    }
    return true;
}

std::string_view ExtractExtension(std::string_view path) noexcept {
    const auto sep = path.find_last_of("/\\");
    const auto file = (sep == std::string_view::npos) ? path : path.substr(sep + 1);
    const auto dot = file.rfind('.');
    if (dot == std::string_view::npos)
        return {};
    return file.substr(dot);
}

}  // namespace

TargetSpec TargetSpec::FromCommandLine(
    const CommandLine& line,
    const eobjparse::sections::SystemInfo* system,
    std::string_view outputExt) {
    using eobjparse::sections::CompileTarget;

    TargetSpec spec;
    const bool staticAnalysis = line.checkX64 || line.emitX64Ir;

    if (line.targetAndroidArm64) {
        spec.os = TargetOs::Android;
        spec.arch = TargetArch::Arm64;
    } else if (line.targetAndroidArmv7a) {
        spec.os = TargetOs::Android;
        spec.arch = TargetArch::Armv7a;
    } else if (line.targetAndroidX64) {
        spec.os = TargetOs::Android;
        spec.arch = TargetArch::X64;
    } else if (line.targetLinuxX64 ||
               (system && (system->target == CompileTarget::LinuxConsole ||
                           system->target == CompileTarget::LinuxModule))) {
        spec.os = TargetOs::Linux;
        spec.arch = TargetArch::X64;
    } else {
        spec.os = TargetOs::Windows;
        spec.arch = (line.targetX64 || staticAnalysis) ? TargetArch::X64 : TargetArch::X86;
    }

    spec.link = (line.staticLink || spec.isElf() || staticAnalysis)
        ? LinkMode::Static
        : LinkMode::Dynamic;

    if (line.sourceDebugToken.has_value()) {
        spec.debug = SourceDebug::RuntimeHooks;
    } else if (line.debug) {
        spec.debug = SourceDebug::CodeView;
    } else {
        spec.debug = SourceDebug::Disabled;
    }

    spec.universal = system != nullptr && system->target == CompileTarget::UniversalApp;

    const std::string_view ext = outputExt.empty() ? ExtractExtension(line.output) : outputExt;
    if (line.staticLib) {
        spec.output = OutputKind::StaticLibrary;
    } else if (ExtMatches(ext, "epk")) {
        spec.output = OutputKind::EasyPackage;
    } else if (spec.isAndroid() && ExtMatches(ext, "aar")) {
        spec.output = OutputKind::AndroidAar;
    } else if (line.debug) {
        spec.output = OutputKind::Executable;
    } else if (ExtMatches(ext, "lib") || ExtMatches(ext, "a")) {
        spec.output = OutputKind::StaticLibrary;
    } else if (system && (system->target == CompileTarget::WindowsModule ||
                          system->target == CompileTarget::LinuxModule)) {
        spec.output = OutputKind::Module;
    } else if (!system && ExtMatches(ext, "ec")) {
        spec.output = OutputKind::Module;
    } else if ((system && system->target == CompileTarget::WindowsDll) ||
               (!system && ExtMatches(ext, "dll"))) {
        spec.output = OutputKind::SharedLibrary;
    } else {
        spec.output = OutputKind::Executable;
    }
    if (spec.isStaticLib())
        spec.link = LinkMode::Static;

    return spec;
}

}  // namespace easyc::config
