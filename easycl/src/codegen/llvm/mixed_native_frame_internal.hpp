#pragma once

#include "llvm/scalar_method.hpp"

#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace easyc::codegen::llvm_ir::detail {

struct MixedNativeFrameBuilder {
    struct ParamSlot {
        u32 id;
        u32 type;
        int offset;
        u32 slotBytes;
        bool indirect;
        bool arrayParam;
        bool rawAnyWord;
        bool hasPresent;
        int presentOffset;
    };

    ScalarMethod &self;
    bool dirSearchUsed = false;
    bool isClassMethod = false;
    bool rawAny = false;
    bool fpReturn = false;
    std::vector<ParamSlot> paramSlots;
    u32 pop = 0;
    std::map<u32, const program::Variable *> localById;
    std::map<u32, int> localOffsets;
    u32 hiddenCursor = 0;
    int dirSearchOffset = 0;
    bool needsInit = false;
    bool needsCleanup = false;
    string baseName;
    string labelPrefix;
    string initSym;
    string cleanupSym;
    string abiResult;
    string retDoneLbl;
    unsigned labelCounter = 0;
    unsigned helperCounter = 0;
    std::ostringstream helperDefs;
    std::vector<string> symbolOperands;
    config::TargetSpec helperTarget;
    string body;
    std::vector<std::vector<u8>> asmChunks;
    std::vector<std::pair<string, string>> asmLoops; // (continueLabel, breakLabel)
    size_t mpos = 0;
    bool prevWasAsm = false;

    explicit MixedNativeFrameBuilder(ScalarMethod &owner);

    int allocHiddenI32();
    string nextLabel(const char *tag);
    string addSymbol(const string &symbol);
    void bindFrameHelper(ScalarMethod &h) const;
    void finalizeHelper(const string &helperSym, const string &retTypeIr, ScalarMethod &h);
    string emitDynamicHelper(const string &helperSym,
                             const std::function<string(ScalarMethod &)> &buildFn);
    void emitHelper(const string &helperSym, const string &retTypeIr,
                    const std::function<void(ScalarMethod &)> &buildFn);
    void emitCallHelper(const string &sym, bool saveEdx);
    string emitCondHelper(const Argument &condArg, const Statement &srcRow);
    std::optional<string> assembleNakedFunction(const string &params, const string &fnName,
                                                bool internalLinkage);

    bool rowIsActiveMachineCode(size_t idx) const;
    size_t nextActiveRowIndex(size_t from) const;
    Token mtag() const;
    void mconsume(Token expected);
    void emitSwitch();
    void emitWhileLoop(const Statement &row, bool pretest);
    void emitForLoop(const Statement &row);
    void emitCounterLoop(const Statement &row);
    void emitIfStatement(const Statement &row, bool both);
    void emitReturnStatement(const Statement &row);
    void emitGeneralStatement(const Statement &row, size_t rowIdx);
    void emitSequence();
};

} // namespace easyc::codegen::llvm_ir::detail
