#pragma once
#include "llvm/records.hpp"

namespace easyc::codegen::llvm_ir::detail {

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
    static constexpr u32 kAsyncRuntimeOpCmd = detail::kAsyncRuntimeOpCmd;

    std::set<u32> activeDllLayouts;

    // --- scalar_values.cpp ---
    edk::attrs::BoundaryEncoding resolveHandlerBoundaryEncoding() const;
    ScalarValue emitEncodedTextLiteral(const string &utf8, edk::attrs::BoundaryEncoding enc);
    void trackAnyTemporary(const string &anyIr);
    void label(const string &s, bool reachable = true);
    string fresh(const char *name);
    u16 coreReserved(u32 cmd) const;
    template <class Call> bool keyword(const Call &a, ReservedCode code) const {
        return a.library == 0 && coreReserved(a.command) == static_cast<u16>(code);
    }
    string binary64(const string &value);
    ScalarValue box(ScalarValue v);
    ScalarValue unbox(const ScalarValue &v, u32 type);
    struct IntegerRange { unsigned bits; bool isUnsigned; };
    IntegerRange integerRange(u32 type) const;
    static bool fitsIntegerLiteral(const string &value, IntegerRange dst);
    void integerWarning(u32 from, u32 to, u32 offset, std::string_view detail);
    static bool fitsDoubleLiteral(const string &value, IntegerRange dst, double &decoded);
    void literalOverflowWarning(u32 to, u32 offset);
    ScalarValue implicitIntegerCast(ScalarValue value, u32 type, u32 offset);
    ScalarValue cast(ScalarValue v, u32 type);
    struct UnitProperty {
        u32 type;
        bool readOnly;
        const EncodedProgram::Unit *unit;
        const Argument *reference;
        size_t prefix;
        u32 index;
        int field;
        u16 library{};
        int getter = -1, setter = -1;
        bool isFont = false;

        Argument receiver() const {
            Argument object = *reference;
            object.accessors.resize(prefix);
            return object;
        }
    };
    void bindAccessors(UnitProperty &p, u32 owner, const abi::lib_data_type_info &type) const;
    bool hasSdkProperties(u32 owner) const;
    const EncodedProgram::Unit *unitReference(const Argument &a, size_t &next) const;
    std::optional<UnitProperty> unitProperty(const Argument &a) const;
    string propertyArgs(const UnitProperty &p);
    string currentFormName(u32 formId) const;
    void warnImplicitRootProperty(const UnitProperty &p);
    ScalarValue readProperty(const UnitProperty &p);
    void writeProperty(const UnitProperty &p, ScalarValue value);
    void storeScalarToMData(const string &dstMDataPtr, const ScalarValue &v);
    ScalarValue loadScalarFromMData(const string &srcMDataPtr, u32 expectedType);

    // --- scalar_async_error.cpp ---
    const char *requireAsyncOpSymbol();
    struct AsyncArgSpec {
        u32 type = 0;       // SDT_INT, SDT_INT64, SDT_PTR (passed as ptr->uint), or 0 for raw mdata copy
        string ir;
        bool isRawMDataPtr = false;
    };
    string emitAsyncOpCall(int op, const std::vector<AsyncArgSpec> &extraArgs);
    string errorRecordTy();
    string makeRuntimeTextLiteral(std::string_view utf8);
    string methodTraceLabel() const;
    void emitFreeErrFields(const string &errStructPtr);
    void emitMoveErr(const string &dstErrPtr, const string &srcErrPtr);
    void pushTemporaryFrame();
    void popTemporaryFrame();
    void emitReleaseArguments(size_t first);
    void emitReleaseTemps(const std::vector<string> &temps, const std::vector<RecordTemporary> &objects,
                          const std::vector<AnyTemporary> &anys);
    void emitFreeCurrentTemporariesNoClear();
    void emitReleaseLocalsAndDirSearch();
    void emitHostFailureReturn();
    void reportRuntimeError(u32 code, u32 offset);
    void guardHostFailure(const string &failed);
    void guardHostCall();
    void checkedOperation(const string &call);
    void checkIndex(const string &index, const string &bound);
    TryFrame *activeTryBody();
    void emitPropagateOrCatchError(const string &srcErrPtr);
    void emitReturnError(const std::vector<Argument> &args);
    ScalarValue awaitTaskHandle(const string &taskIdIr, u32 expectedType, bool checkError = false);
    bool isAsyncSdkCall(const Argument &a) const;
    bool isLaunchableConcurrentCall(const Argument &a) const;
    ScalarValue awaitExpr(const std::vector<Argument> &args);
    ScalarValue launchAsyncOrBlocking(const Argument &a0, bool &outFallible, u32 &outExpectedType);
    ScalarValue asyncSpawnExpr(const std::vector<Argument> &args, bool fireAndForget = false);
    ScalarValue awaitAllExpr(const std::vector<Argument> &args);

    // --- scalar_json_array.cpp ---
    ScalarValue jsonStructCall(u32 command, const std::vector<Argument> &args, const Argument *receiver);
    std::optional<size_t> splitJsonSubscript(const Argument &a);
    ScalarValue jsonChainRead(const Argument &a, size_t prefixCount);
    void jsonChainWrite(const Argument &left, size_t prefixCount, const Argument &rhs);
    void jsonChainWriteScalar(const Argument &left, size_t prefixCount, const ScalarValue &rhs);
    Local address(const Argument &a);
    Local variableRoot(const Argument &a);
    Local accessChain(Local slot, std::span<const Argument> chain);
    Local memberAddress(const Local &root, u32 id);
    Local arrayAddress(const Local &slot, std::span<const Argument> accessors);
    string arrayCount(const Local &slot);
    void assignArray(const Local &dst, const Argument &rhs);
    static bool numericType(u32 type);
    bool negativeWideLiteral(const Argument &a) const;
    u32 literalArrayType(const Argument &literal);
    std::optional<u32> sdkArrayResultType(const Argument &value) const;
    string arrayArgument(u32 type, const Argument *value);
    ScalarValue findFile(const std::vector<Argument> &args);
    ScalarValue deleteMembers(const std::vector<Argument> &args);
    void insertMembers(const std::vector<Argument> &args, bool insert);
    void resize(const Local &slot, const std::vector<string> &bounds, const string &keep, bool initialize = true);

    // --- scalar_sdk_call.cpp ---
    static bool absentArgument(const Argument &a);
    static const abi::event_info2 &memberEvent(const abi::lib_info &lib, u32 command, std::string_view symbol);
    ScalarValue universalEventAddress(const Argument& arg, u16 library, const abi::event_info2 *event);
    ScalarValue sdk(u16 library, u32 command, const std::vector<Argument> &args, std::optional<u32> arrayResult = {}, const Argument *receiver = nullptr,
                    const ScalarValue *assigned = nullptr);
    struct NativeDllLayout {
        string llvmType;                // always explicit packed `<{...}>` with exact `[pad x i8]` slots
        u32 byteSize = 0;               // exact C sizeof(T)
        u32 align = 1;                  // exact C alignof(T) (capped by packLimit if packLimit > 0)
        std::vector<u32> fieldSlots;    // fieldSlots[i] = LLVM struct member index for fields[i]
        bool hasCustomPack = false;     // true if this struct or any nested struct has @对齐长度 set
        bool hasPadding = false;        // true if this struct or any nested struct has explicit padding
    };
    NativeDllLayout nativeDllLayout(u32 type, std::set<u32> &parents);
    string nativeDllType(u32 type, std::set<u32> &parents);
    bool isStandardTypeSize(u16 library, u32 command) const;
    ScalarValue standardTypeSize(const std::vector<Argument> &args);
    bool isSpecLibrary(u16 library) const;
    std::optional<bool> pointerCommand(u16 library, u32 command) const;
    bool isSubprogramAddress(u16 library, u32 command) const;
    bool indirectScalar(u32 type) const;
    ScalarValue callSubprogram(const std::vector<Argument> &args);
    ScalarValue subprogramAddress(const std::vector<Argument> &args);
    ScalarValue pointerIntrinsic(const std::vector<Argument> &args, bool data);

    // --- statement_argument.cpp ---
    void statementArgument(const Argument &expression, const string &dest);

    // --- scalar_dll_call.cpp ---
    string dllBinaryPayload(const string &value);
    string encodeBoundaryText(const string &srcPtr, const string &minCapIr,
                              edk::attrs::BoundaryEncoding enc);
    string decodeBoundaryText(const string &nativePtr, edk::attrs::BoundaryEncoding enc);
    void ensureDllScratch(string &scratch);
    void trackDllScratch(string &scratch, const string &bufPtr);
    void dllElement(const program::Variable &f, const string &m, const string &n, bool unpack, string &scratch,
                    edk::attrs::BoundaryEncoding enc = edk::attrs::BoundaryEncoding::Utf8);
    void dllFields(u32 type, const string &managed, const string &native, bool unpack, string &scratch,
                   edk::attrs::BoundaryEncoding enc = edk::attrs::BoundaryEncoding::Utf8);
    void dllVariantArray(const string &managed, const string &native, const string &count, bool unpack);
    void dllRecordArray(u32 type, const string &managed, const string &native, const string &count, bool unpack, string &scratch,
                        edk::attrs::BoundaryEncoding enc = edk::attrs::BoundaryEncoding::Utf8);
    ScalarValue dllCall(u32 id, const std::vector<Argument> &arguments);

    // --- scalar_user_call.cpp ---
    bool isReadMemPodScalar(u32 type) const;
    std::optional<std::pair<u32, bool>> peekVariableSlotType(const Argument &a);
    ScalarValue readMemIntrinsic(const std::vector<Argument> &args);
    bool tryEmitWriteMemRecord(const std::vector<Argument> &args);
    string sourceArgumentWord(const Argument &arg);
    ScalarValue userCall(u32 id, const std::vector<Argument> &arguments, const Argument *receiver, u16 flags);

    // --- scalar_expr.cpp ---
    bool tryStealTemporary(const ScalarValue &v);
    string copyValue(const ScalarValue &v);
    string takeOrCopyValue(const ScalarValue &v);
    void raiseIf(const string &failed, u32 exception);
    void exchange(const Argument &a, const Argument &b, bool force);
    void storeValue(const Local &dst, const ScalarValue &v, bool allowMove = true);
    void freeTemporaries();
    void captureSourceType();
    void emitReturn(string value, bool explicitValue = false);
    enum class ChoiceMode { BooleanBranch, IndexedBranch, LegacyBoolean, LegacyIndexed };
    ScalarValue trackTemporary(ScalarValue value);
    ScalarValue captureOwnedValue(ScalarValue value);
    ScalarValue prepareChoiceCall(const Argument &call);
    ScalarValue choice(std::span<const Argument> args, ChoiceMode mode);
    ScalarValue expr(const Argument &a, u32 intHint = 0u);
    ScalarValue callCoreDoubleVarargs(u32 cmd, std::span<const ScalarValue> vals);
    ScalarValue emitDivMod(u32 cmd, const std::vector<Argument> &args, bool isMod);
    ScalarValue arithmetic(ScalarValue lhs, ScalarValue rhs, bool mul, bool sub, bool div,
                           std::optional<int> leftLiteral, std::optional<int> rightLiteral,
                           u32 intHint = 0u);
    string nonnullText(const string &text);
    bool isComparison(const Argument &a) const;
    string condition(const Argument &a);

    // --- scalar_control_flow.cpp ---
    Token tag() const;
    void consume(Token t);
    static void emitDebugSlot(Writer &writer, const IrTypes &types, u32 id, const Local &slot, u32 group,
                              bool byRef = false);
    static void emitDebugHooks(std::ostringstream &out, const IrTypes &types, const program::ProgramModel &model,
                               const std::map<u32, Local> &globals);
    bool useRuntimeHooks() const;
    string statementLocation(u32 offset) const;
    std::pair<u32, u32> ensureHandlerSubprogram(const string &symbolName);
    string emitDebugFrameAddress();
    void emitDebugTextFlush();
    void emitDebugLeave();
    bool isInlineScalarBuiltin(u16 library, u32 command) const;
    bool isPureScalarDebugArg(const Argument &a) const;
    bool canUseLightLoopDebugPoint(const Statement &row) const;
    void emitDebugFrame();
    void emitDebugPoint(u32 sourceOffset, bool lightInLoop = false);
    void emitDebugDeclare(const string &slotPtr, u32 varId, u32 varType, bool isArray, bool indirect = false);
    // 原版 e.exe 语句头 CallPrefix::flags 的纯编辑器 UI 标志位（bit0=展开子行、bit1=书签/UI 状态、
    // bit2=UI 折叠状态），不影响语义；真正影响语义/结构的位（0x08 缩略块、0x10 基础类、0x20 屏蔽、
    // 0x40 待预编译文本、0x8000 元数据）仍严格校验。
    static constexpr u16 kBenignEditorStatementFlags = 0x0007u;
    void sequence();
    std::optional<ScalarValue> emitSimpleStatement(const Statement &row);

    // --- source_assembly.cpp ---
    std::vector<u8> sourceBytes(const Argument &arg) const;
    static string byteDirective(std::span<const u8> bytes);
    // Expose only the source fragment's EBP-relative operands, in the slots
    // defined by the E ABI. The surrounding LLVM procedure keeps its normal frame.
    struct FramePlace {
        string value, address;
    };
    FramePlace frameWord(int offset, bool output);
    bool canAccessFrameWord(int offset, bool output) const;
    bool sourceFragmentShadow(std::span<const u8> bytes);
    bool sourceFragmentMovOnly(std::span<const u8> bytes);
    void sourceFragment(const Argument &literal);
    bool tryLowerFastcallMachineCodeCall(const Argument &literal);
    std::optional<string> sourceAssembly(const string &params, const string &fnName = {}, bool internalLinkage = false);

    // --- mixed_native_frame.cpp ---
    void rejectUnsupportedModernConstructsForMachineCode() const;
    std::vector<u32> computeLocalFrameOrder() const;
    bool canAccessDeclaredFrameWord(int offset, bool output) const;
    bool canLowerMovOnlyDecl(std::span<const u8> bytes) const;
    bool canLowerShadowDecl(std::span<const u8> bytes) const;
    bool canLowerFastcallPairAt(size_t rowIdx, std::span<const u8> bytes) const;
    bool needsMixedNativeFrame() const;
    std::optional<string> mixedNativeFrame(const string &params, const string &fnName = {}, bool internalLinkage = false);

    // --- scalar_method_emit.cpp ---
    const char *methodCallingConvention() const;
    string semanticBody(const string &params, const string &fnName = {}, bool internalLinkage = false);
    string emitHandlerBoundaryWrapper(const string &pubName, const string &innerName,
                                      const string &params, const string &result,
                                      bool isClassMethod, bool rawAny,
                                      edk::attrs::BoundaryEncoding enc,
                                      bool internalLinkage = false);
    string write(const string &exportName, bool internalAbiExport = false, bool internalMethods = false);
};

} // namespace easyc::codegen::llvm_ir::detail
