#pragma once

#include "llvm/ir_emitter.hpp"
#include "llvm/records.hpp"
#include "llvm/scalar_method.hpp"
#include "driver/compile.hpp"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace easyc::codegen::llvm_ir::detail {

void emitEpkLazyStub(std::ostringstream &out,
                     const program::Handler &method,
                     const program::Assembly &owner,
                     const projection::Input &input,
                     RecordEmitter &records,
                     const std::string &packageName);

std::string registerExportedMethod(const program::Handler &method,
                                   const program::Assembly &owner,
                                   const projection::Input &input,
                                   RecordEmitter &records,
                                   EncodedProgram &p,
                                   const config::TargetSpec &target,
                                   bool hasMachineCode,
                                   const std::string &publicName,
                                   const std::map<u32, size_t> &exportSlots);

void emitSubptrThunks(std::ostringstream &out,
                      const program::ProgramModel &model,
                      RecordEmitter &records);

void emitAnyAndDllScratchHelpers(std::ostringstream &out,
                                 const RecordEmitter &records);

void emitValueAndStringRuntimeHelpers(std::ostringstream &out,
                                      const config::TargetSpec &target,
                                      RecordEmitter &records);

void emitLiteralsAndArrayRuntimeHelpers(std::ostringstream &out,
                                        const config::TargetSpec &target,
                                        const std::vector<std::string> &addressConstants,
                                        const std::vector<std::pair<u32, std::string>> &literals);

struct StartupEmitContext {
    const program::ProgramModel &model;
    const projection::Input &input;
    RecordEmitter &records;
    const EncodedProgram &p;
    const config::TargetSpec &target;
    const std::vector<u32> &globalObjects;
    const std::map<u32, ScalarMethod::Local> &globals;
    const std::map<u32, std::string> &exportedMethods;
    const std::function<u32(size_t)> &formSiteCp;
    const program::Handler *startup = nullptr;
    u32 mainId = 0;
    const std::string &mainName;
    bool dll = false;
    bool dynamicLink = false;
    bool emitDebug = false;
    bool startupIsAsync = false;
    bool startupIsFallible = false;
    const std::string &startupAsyncOpSym;
    bool hasAutoRoutes = false;
    bool hasAutoRpc = false;
    bool hasAutoAttrHooks = false;
    bool hasAutoTimers = false;
};

void emitDestroyAndStartup(std::ostringstream &out, const StartupEmitContext &ctx);

void emitDllTablesAndProgramInfo(std::ostringstream &out,
                                 const program::ProgramModel &model,
                                 const projection::Input &input,
                                 const std::vector<const edk::abi::lib_info *> &libs,
                                 const std::vector<const char *const *> &symbols,
                                 RecordEmitter &records,
                                 const std::map<u32, ScalarMethod::Local> &globals,
                                 EncodedProgram &p,
                                 const config::TargetSpec &target,
                                 const std::set<std::string> &commands,
                                 const std::map<std::string, std::string> &externalDeclarations,
                                 bool emittedEpkStub,
                                 bool emitDebug);

void emitDebugMetadataSection(std::ostringstream &out,
                              const config::TargetSpec &target,
                              RecordEmitter &records,
                              const std::map<u32, ScalarMethod::Local> &globals,
                              const std::set<u32> &trackedEventReturns,
                              DebugEmitState &debugState,
                              EncodedProgram &p,
                              bool emitDebug);

} // namespace easyc::codegen::llvm_ir::detail
