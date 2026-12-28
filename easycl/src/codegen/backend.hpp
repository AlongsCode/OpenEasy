#pragma once
#include <edk/abi.hpp>
#include <edk/bytes.hpp>
#include "easyc/types.hpp"
#include "easyc/program/source_offsets.hpp"
#include "edk/source_debug_wire.hpp"
#include "eobjparse/sections/system_info.hpp"
#include <string>
#include <set>
#include <map>
#include <optional>
#include <vector>
#include "easyc/config/target_spec.hpp"

namespace easyc::projection { struct Input; }
namespace easyc::program { struct ProgramModel; }
namespace eobjparse::sections { struct PackageInfo; }

namespace easyc::codegen {

using config::LinkMode;
using config::SourceDebug;

struct EncodedProgram {
    eobjparse::sections::CompileTarget kind = eobjparse::sections::CompileTarget::WindowsForm;
    config::TargetSpec target;
    std::string llvmModule;
    std::vector<u32> ids;
    std::optional<std::set<u32>> liveStaticClassObjects;
    struct Unit {
        u32 form, unit, type;
    };
    std::map<u32, Unit> units;
    std::vector<u32> initializers, dllIds;
    std::vector<std::string> staticLibraryLists;
    edk::bytes forms;
    std::vector<std::pair<u32, u32>> formHandlers;
    std::vector<u32> formHandlerUnitTypes;
    std::set<std::pair<u32, u32>> usedTypes;
    bool usesOdbc = false;
    bool windowEntry = false;
    bool epackage = false;
    std::set<std::pair<u32, u32>> usedCommands;
    std::set<u32> usedLibraries;
    std::vector<std::string> diagnostics;
    std::vector<std::string> warnings;
    std::vector<std::string> exportNames;
    std::vector<u32> exportBytes;
    std::vector<bool> exportCdecl;
    std::vector<u8> exportCallingConventions; // edk::attrs::CallingConvention raw values
    // Keep the exact LLVM export symbol and its typed signature together. PE
    // export bytes alone cannot describe an Android JNI call.
    struct AndroidExport {
        std::string symbol, name;
        u32 result;
        std::vector<u32> params;
        std::vector<bool> arrays;
        bool fallible{};
    };
    struct AndroidField {
        std::string name;
        u32 type, offset;
        bool array;
        u32 count;
    };
    struct AndroidRecord {
        std::string name;
        std::vector<AndroidField> fields;
        u32 size{};
    };
    std::string androidLibrary;
    std::vector<AndroidExport> androidExports;
    std::map<u32, AndroidRecord> androidRecords;
    struct DebugVariableMeta {
        u32 handler = 0;
        u32 id = 0;
        u32 offset = 0;
        u32 width = 4;
        u32 group = 0;
    };
    std::vector<DebugVariableMeta> debugVariables;
    std::vector<source_debug::wire::DebugField> debugFields;
    program::SourceIndex debugSources;
};

void EmitLlvmProgram(const program::ProgramModel &model, const projection::Input &input,
                     const std::vector<const edk::abi::lib_info *> &libraries, bool checkBounds,
                     EncodedProgram &output, const config::TargetSpec &target,
                     bool checkX64 = false,
                     const std::map<u32, std::string> *epkHandlerPackages = nullptr);

void EmitLlvmProgram(const program::ProgramModel &model, const projection::Input &input,
                     const std::vector<const edk::abi::lib_info *> &libraries, bool checkBounds,
                     EncodedProgram &output, bool checkX64 = false, bool targetX64 = false,
                     bool nativeStaticX64 = false, LinkMode linkMode = LinkMode::Static,
                     SourceDebug debug = SourceDebug::Disabled,
                     const std::map<u32, std::string> *epkHandlerPackages = nullptr,
                     bool targetLinux = false);

}  // namespace easyc::codegen
