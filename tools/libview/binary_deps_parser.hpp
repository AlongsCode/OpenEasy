#pragma once

// EasyLibView Static PE / ELF Dependency & Import/Export Table Inspector
// Pure read-only static binary parser (ZERO code execution, zero Win32 loader
// calls). Inspects:
//   - Windows PE32 & PE32+ (.fne / .fnl / .dll / .exe):
//       * Standard Import Directory (DLLs + imported functions / ordinals)
//       * Delay-Load Import Directory (delay-loaded DLLs + functions)
//       * Export Directory (exported function names + ordinals)
//   - Linux / Android / HarmonyOS ELF32 & ELF64 (.so):
//       * DT_NEEDED shared library dependencies, DT_SONAME, DT_RUNPATH/RPATH
//       * Dynamic undefined imported symbols (.dynsym UND, grouped by GNU
//         VERNEED library when versioned)
//       * Dynamic exported symbols (.dynsym defined)

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace libview {

enum class BinaryFormat : uint8_t {
    Unknown = 0,
    PE32,
    PE64,
    ELF32,
    ELF64,
};

struct ImportedSymbol {
    std::string name;
    uint32_t    ordinal = 0;
    bool        by_ordinal = false;
    bool        delay_load = false;
    std::string version; // Optional ELF symbol version (e.g. "GLIBC_2.2.5")
};

struct ImportedLibrary {
    std::string                 name;        // e.g. "KERNEL32.dll", "libc.so.6"
    bool                        delay_load = false;
    std::vector<ImportedSymbol> functions;
};

struct ExportedSymbol {
    std::string name;
    uint32_t    ordinal = 0;
};

struct BinaryDepsInfo {
    std::filesystem::path        path;
    std::string                  target_label; // e.g. "Win64", "Win32", "Linux x64", or filename
    std::string                  filename;
    BinaryFormat                 format = BinaryFormat::Unknown;
    std::string                  format_label; // e.g. "PE64 (x64)", "ELF64 (ARM64)"
    std::string                  subsystem;    // e.g. "Windows GUI / DLL" or "ELF Shared Object"
    std::string                  soname;       // ELF DT_SONAME or PE Export DLL Name
    std::string                  runpath;      // ELF DT_RUNPATH / DT_RPATH
    uint64_t                     file_bytes = 0;
    std::vector<ImportedLibrary> imports;
    std::vector<ExportedSymbol>  exports;
    std::string                  error;
    bool                         ok = false;

    [[nodiscard]] size_t total_imported_functions() const noexcept {
        size_t n = 0;
        for (const auto& lib : imports) n += lib.functions.size();
        return n;
    }
};

[[nodiscard]] BinaryDepsInfo inspect_binary_dependencies(const std::filesystem::path& path,
                                                         std::string target_label = {});

} // namespace libview
