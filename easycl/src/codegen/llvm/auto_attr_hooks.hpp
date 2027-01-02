#pragma once

#include "llvm/records.hpp"
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace easyc::codegen::llvm_ir::detail {

struct AutoAttrHookSpec {
    u32 libIdx = 0;
    u32 cmdSlot = 0;
    u32 hookFlags = 0;
    edk::attrs::AttrHookTargetKind targetKind = edk::attrs::AttrHookTargetKind::Handler;
    u32 targetId = 0;
    u32 ownerId = 0;
    string attrName;
    string attrValue;
    string ownerName;
    string targetName;
    bool isAsync = false;
    bool isFallible = false;
    bool isClassItem = false;
};

std::vector<AutoAttrHookSpec> collectAutoAttrHooks(
    const program::ProgramModel &model,
    const projection::Input &input,
    std::span<const abi::lib_info *const> libs,
    RecordEmitter &records,
    std::vector<string> &warnings);

void emitAutoAttrHooksSection(
    std::ostringstream &out,
    const std::vector<AutoAttrHookSpec> &hooks,
    const program::ProgramModel &model,
    const projection::Input &input,
    std::span<const abi::lib_info *const> libs,
    const std::vector<const char *const *> &symbols,
    RecordEmitter &records,
    std::set<string> &commands,
    std::set<std::pair<u32, u32>> &usedCommands,
    std::set<u32> &usedLibraries);

} // namespace easyc::codegen::llvm_ir::detail
