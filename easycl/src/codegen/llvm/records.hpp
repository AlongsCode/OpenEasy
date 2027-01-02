#pragma once

#include "llvm/ir_types.hpp"
#include <format>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easyc::codegen::llvm_ir::detail {

inline string recordName(u32 id) { return std::format("%easy_record_{:08X}", id); }
inline string recordOp(std::string_view op, u32 id) { return std::format("easy_{}_{:08X}", op, id); }

struct RecordEmitter : IrTypes {
    const program::ProgramModel &model;
    const program::ClassModel &classes;
    const projection::Input &input;
    const std::vector<const char *const *> &symbols;
    std::set<string> &commands;
    std::vector<std::pair<u32, string>> &literals;
    std::set<std::pair<u32, u32>> &usedCommands;
    std::vector<u32> &methods;
    std::function<bool(const program::Handler &)> hasMachineCode;
    std::function<bool(const program::Handler &)> usesIsMissing;
    std::vector<string> &warnings;

    std::set<u32> requested;
    std::vector<u32> types;
    struct Layout {
        std::vector<program::Variable> fields;
        size_t header;
    };
    std::map<u32, Layout> layouts;
    std::ostringstream definitions;
    bool usedCoroutines = false;
    bool hostBoundary = false;
    bool usedTextCompare = false;
    bool usedBoundaryEncoding = false;
    bool usedDllTextPtrCheck = false;
    std::set<u32> subptrThunks;
    std::set<u32> universalEventMethods;
    std::set<std::pair<u32, u32>> universalEventBindings;
    std::set<u32> transcodeRequested;
    std::vector<u32> transcodeOrder;
    std::map<u32, std::set<std::vector<u32>>> arrays;
    std::vector<u32> deferredVtables;
    std::set<u32> structDescRequested;
    std::vector<u32> structDescOrder;

    bool rawAnyParameters(const program::Handler &h) const;
    bool rawAnyOptional8Byte(const program::Handler &h) const;
    bool isTranscodableRecord(u32 type) const;
    bool isNativeDllRecord(u32 type) const;
    edk::attrs::StructPackMode dataTypePackMode(u32 type) const;
    const char *handlerCallingConvention(const program::Handler &h) const;
    std::string decorateHandlerArgs(const program::Handler &h, std::string_view argList) const;
    bool recordContainsText(u32 type, std::set<u32> &visited);
    bool recordContainsText(u32 type);
    void requireTranscode(u32 id);
    string emitRecordTranscodes();

    void requireMethod(u32 id);
    void require(u32 type);
    bool derives(u32 actual, u32 base) const;
    bool isSelf(u32 id, const program::Handler &method) const;
    const Layout &layout(u32 id);
    size_t virtualSlot(u32 type, u32 method) const;
    bool hasSdkLifetime(u32 type, abi::CommandState state) const;
    bool sdkLifetime(Writer &w, u32 type, abi::CommandState state, bool copy);

    void requireArray(u32 type, std::span<const u32> shape);
    string arrayInit(u32 type, std::span<const u32> shape) const;
    string emitArrays();

    static string stripAttrQuotes(std::string_view sv);
    u8 reflectTypeKind(u32 type) const;
    string requireStructDesc(u32 id);
    std::vector<source_debug::wire::DebugField> debugFields() const;
    string emitStructDescs();
    string vtable(u32 id);
    string emit(u32 id);
    bool canAssignInPlace(u32 id);
};

} // namespace easyc::codegen::llvm_ir::detail
