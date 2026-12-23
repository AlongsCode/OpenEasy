#pragma once
#include "llvm/ir_types.hpp"

namespace easyc::codegen::llvm_ir {
namespace {

struct ScalarMethod : IrTypes {
    const program::ProgramModel &model;
    const program::Handler &method;
    const abi::lib_info &lib;
    const std::vector<const char *const *> &symbols;
    std::vector<std::pair<u32, string>> &literals;
    std::set<std::pair<u32,u32>> &usedCommands;
    const std::map<u32, EncodedProgram::Unit> &units;
    std::vector<u32> &dllIds;
    std::vector<string> &staticLibraryLists;
    std::map<string, string> &externalDeclarations;
    const projection::Input &input;
    const std::vector<Statement> &rows;
    bool checkBounds;

    struct Local {
        u32 type, count;
        string ptr;
        bool borrowed = false;
        std::span<const u32> shape;
        bool arrayParam = false;
        bool boundaryTextParam = false;
        bool isArray() const { return arrayParam || !shape.empty(); }
    };
    const std::map<u32, Local> &globals;
    RecordEmitter &records;
    std::vector<string> &statementBodies;
    std::vector<string> &addressConstants;
    DebugEmitState *debugState = nullptr;
    const program::SourceOffsets *runtimeHooks = nullptr;
    Writer w;
    std::map<u32, Local> locals;
    std::ostringstream entry;
    size_t pos = 0;
    u32 runtimeOffset = 0; // Token offset of the last statement or nested call entered by the emitter.
    string block = "entry";
    bool blockReachable = true;
    const Statement *currentRow = nullptr;
    bool trackEventReturn = false;
    bool sourceVariant = false;
    bool rounded = false;
    bool searchesDirectory = false;
    std::vector<std::pair<string, string>> loops;
    struct RecordTemporary {
        u32 type;
        string slot;
        string valueIr;
    };
    struct AnyTemporary {
        string slot;
        string valueIr;
    };
    std::vector<string> temporaries;
    std::vector<RecordTemporary> recordTemporaries;
    std::vector<AnyTemporary> anyTemporaries;
    struct TemporaryFrame {
        std::vector<string> temps;
        std::vector<RecordTemporary> records;
        std::vector<AnyTemporary> anys;
    };
    std::vector<TemporaryFrame> outerTemporaries;
    // Slots already initialized by all enclosing calls, including a call
    // whose remaining arguments or receiver are still being evaluated.
    struct ArgumentSlot {
        u32 type;
        string ptr;
        bool array;
    };
    std::vector<ArgumentSlot> pendingArguments;
    struct PreparedChoiceCall {
        const Argument *argument;
        ScalarValue value;
    };
    std::vector<PreparedChoiceCall> preparedChoiceCalls;
    struct JsonByValParam {
        u32 id;
        string argIr;
        string localPtr;
    };
    std::vector<JsonByValParam> jsonByValParams;
    struct AsyncByValParam {
        u32 id;
        u32 type;
        string argIr;
        string localPtr;
    };
    std::vector<AsyncByValParam> asyncByValParams;
    bool isAsyncMethod = false;
    bool statementThunk = false;
    bool usedShadowFrame = false;
    bool callsMachineCode = false;
    bool isFallibleMethod = false;
    bool suppressAutoAwait = false;
    struct TryFrame {
        string catchLabel;
        string endLabel;
        string errSlotPtr;
        bool inCatch = false;
    };
    std::vector<TryFrame> tryStack;
    struct ConcurrentTask {
        string taskIdSlotPtr;
        bool hasDst = false;
        Local dst{};
        u32 expectedType = 0;
        bool isFallible = false;
    };
    struct ConcurrentFrame {
        string timeoutIr;
        bool hasTimeout = false;
        std::vector<ConcurrentTask> tasks;
    };
    std::optional<ConcurrentFrame> concurrentFrame;
    std::set<string> commands;
    edk::attrs::BoundaryEncoding handlerEnc = edk::attrs::BoundaryEncoding::Utf8;

    static constexpr u32 kJsonGetChainCmd = 736u;
    static constexpr u32 kJsonSetChainCmd = 737u;
    static constexpr u32 kJsonFromStructCmd = 739u;
    static constexpr u32 kJsonToStructCmd = 740u;
    static constexpr u32 kJsonFromStructDescCmd = 741u;
    static constexpr u32 kJsonToStructDescCmd = 742u;
    static constexpr u32 kAsyncRuntimeOpCmd = 749u;

#include "llvm/scalar_values.inc"
#include "llvm/scalar_async_error.inc"
#include "llvm/scalar_json_array.inc"
#include "llvm/scalar_sdk_call.inc"
#include "llvm/scalar_dll_user_call.inc"
#include "llvm/scalar_expr.inc"
#include "llvm/scalar_control_flow.inc"
#include "llvm/scalar_method_emit.inc"
};

} // namespace
} // namespace easyc::codegen::llvm_ir
