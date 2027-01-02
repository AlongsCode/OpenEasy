#include "llvm/mixed_native_frame_internal.hpp"
#include <stdexcept>

namespace easyc::codegen::llvm_ir::detail {

// Architecture C: Real Original-e.exe EBP Frame + LLVM Outlined Step Helpers.
// Handles Win32 x86 handlers that mix arbitrary 置入代码 (including leave; ret,
// mov esp, ebx, EAX carryover, entry ECX/EDX fastcall, and skipped local cleanup)
// with general Easy statements, FNE/DLL/user calls, owned locals, and full control flow.

void ScalarMethod::rejectUnsupportedModernConstructsForMachineCode() const {
    if (isAsyncHandler(method, input))
        throw std::runtime_error("错误: 置入代码暂不支持 @异步 子程序 (" + method.name + ")");
    if (isFallibleHandler(method, input))
        throw std::runtime_error("错误: 置入代码暂不支持 @可错误 子程序 (" + method.name + ")");
    auto checkCall = [&](const Argument &call) {
        if (keyword(call, ReservedCode::Await) || keyword(call, ReservedCode::AsyncSpawn) ||
            keyword(call, ReservedCode::AwaitAll))
            throw std::runtime_error("错误: 置入代码暂不支持异步等待/并发表达式 (" + method.name + ")");
    };
    for (const auto &row : rows) {
        if (row.tag == TokenByte(Token::CallStatement) && (row.flags & 0x20u)) continue;
        if (row.tag == TokenByte(Token::CallStatement) && row.hasCall) {
            if (keyword(row, ReservedCode::TryBegin) || keyword(row, ReservedCode::TryCatch) ||
                keyword(row, ReservedCode::TryEnd) || keyword(row, ReservedCode::ReturnError) ||
                keyword(row, ReservedCode::ConcurrentBegin) || keyword(row, ReservedCode::ConcurrentEnd) ||
                keyword(row, ReservedCode::Await) || keyword(row, ReservedCode::AsyncSpawn) ||
                keyword(row, ReservedCode::AwaitAll))
                throw std::runtime_error("错误: 置入代码暂不支持 .尝试/.出错/.并发/异步等待 语句 (" + method.name + ")");
        }
        if (!(row.flags & 0x20u)) {
            program::ForEachExpressionCall(row.receiver, checkCall);
            for (const auto &arg : row.arguments) program::ForEachExpressionCall(arg, checkCall);
        }
    }
}

// Original e.exe (0x419F10) allocates local EBP slots in first-reference order during
// statement scanning, followed by any locals only touched by raw 置入代码 in declaration order.
std::vector<u32> ScalarMethod::computeLocalFrameOrder() const {
    std::set<u32> localIds;
    for (const auto &v : method.localVariables) localIds.insert(v.id);
    std::vector<u32> ordered;
    std::set<u32> seen;
    auto recordId = [&](u32 id) {
        if (localIds.contains(id) && seen.insert(id).second)
            ordered.push_back(id);
    };
    std::function<void(const Argument &)> visitArg = [&](const Argument &a) {
        if (a.kind == Argument::Kind::Variable) recordId(a.id);
        for (const auto &r : a.receiver) visitArg(r);
        for (const auto &sub : a.args) visitArg(sub);
        for (const auto &acc : a.accessors) visitArg(acc);
    };
    for (const auto &row : rows) {
        const auto t = static_cast<Token>(row.tag);
        if ((t == Token::CallStatement || t == Token::CaseStatement ||
             t == Token::IfStatement || t == Token::IfTrueStatement ||
             t == Token::LoopBegin || t == Token::LoopTail) && (row.flags & 0x20u))
            continue;
        visitArg(row.receiver);
        for (const auto &arg : row.arguments) visitArg(arg);
    }
    for (const auto &v : method.localVariables) recordId(v.id);
    return ordered;
}

bool ScalarMethod::canAccessDeclaredFrameWord(int offset, bool output) const {
    auto canLocalWord = [&](const program::Variable &v) -> bool {
        const bool isArray = v.dimensions != 0 || (v.flags & 8u) != 0;
        if (v.type == abi::sdt_all || isArray) return true;
        const std::string_view ty = scalarType(v.type);
        return ty == "ptr" || ty == "i32";
    };
    int distance = 0;
    for (const auto &v : method.localVariables) {
        if (v.flags) return false;
        distance -= static_cast<int>(x86StackBytes(v));
        if (distance == offset) return canLocalWord(v);
    }
    distance = 8;
    if (edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class) {
        if (distance == offset) return !output;
        distance += 4;
    }
    for (const auto &v : method.argumentVariables) {
        if (distance == offset) {
            if (!indirectParam(v)) return canLocalWord(v);
            return !output;
        }
        distance += static_cast<int>(x86StackBytes(v, true));
        if (v.flags & 4u) {
            if (distance == offset) return !output;
            distance += 4;
        }
    }
    return false;
}

bool ScalarMethod::canLowerMovOnlyDecl(std::span<const u8> bytes) const {
    std::set<int> reads, writes;
    unsigned defined = 0;
    for (size_t idx = 0; idx < bytes.size();) {
        if (idx + 2 > bytes.size()) return false;
        const u8 op = bytes[idx++], modrm = bytes[idx++];
        if (op != 0x8bu && op != 0x89u) return false;
        const unsigned reg = (modrm >> 3) & 7u, base = modrm & 7u;
        if (reg >= 4u) return false;
        if ((modrm & 0xc7u) == 0x45u && idx < bytes.size()) {
            const int disp = static_cast<int8_t>(bytes[idx++]);
            if (op == 0x8bu) {
                if (!writes.contains(disp)) reads.insert(disp);
                defined |= 1u << reg;
            } else {
                if (!(defined & (1u << reg))) return false;
                writes.insert(disp);
            }
        } else if (op == 0x8bu && !(modrm & 0xc0u) && base == 4u && idx < bytes.size()) {
            const unsigned sib = bytes[idx++], index = (sib >> 3) & 7u, addr = sib & 7u;
            if (!(defined & (1u << addr)) || !(defined & (1u << index))) return false;
            defined |= 1u << reg;
        } else if (op == 0x8bu && !(modrm & 0xc0u) && base < 4u && (defined & (1u << base))) {
            defined |= 1u << reg;
        } else {
            return false;
        }
    }
    if (writes.empty()) return false;
    for (int disp : reads)
        if (!canAccessDeclaredFrameWord(disp, false)) return false;
    for (int disp : writes)
        if (!canAccessDeclaredFrameWord(disp, true)) return false;
    return true;
}

bool ScalarMethod::canLowerShadowDecl(std::span<const u8> bytes) const {
    x86::EbpWriteSummary ebpWrites{};
    if (!target.supportsInlineX86Asm() || !x86::isSafeLeafFragment(bytes, &ebpWrites) ||
        x86::readsUndefinedEntryRegister(bytes) || x86::isDeadFrameLoadOnly(bytes))
        return false;
    auto supportedWord = [&](const program::Variable &v) {
        if (v.dimensions || (v.flags & (2u | 8u))) return true;
        const std::string_view ty = scalarType(v.type);
        return v.type == abi::sdt_all || v.type == abi::sdt_text || v.type == abi::sdt_bin ||
               ty == "ptr" || ty == "i32";
    };
    std::vector<int> offsets;
    int distance = 0;
    for (const auto &v : method.localVariables) {
        if (v.flags || !supportedWord(v) || (!v.dimensions && v.type == abi::sdt_all)) return false;
        distance -= static_cast<int>(x86StackBytes(v));
        offsets.push_back(distance);
    }
    distance = 8;
    if (edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class) {
        offsets.push_back(distance);
        distance += 4;
    }
    for (const auto &v : method.argumentVariables) {
        if ((v.flags & 4u) || !supportedWord(v)) return false;
        offsets.push_back(distance);
        distance += static_cast<int>(x86StackBytes(v, true));
    }
    for (int off : offsets)
        if (!canAccessDeclaredFrameWord(off, false)) return false;
    if (ebpWrites.unknown) {
        for (int off : offsets)
            if (!canAccessDeclaredFrameWord(off, true)) return false;
    } else {
        for (int off : ebpWrites.offsets)
            if (!canAccessDeclaredFrameWord(off, true)) return false;
    }
    return true;
}

bool ScalarMethod::canLowerFastcallPairAt(size_t rowIdx, std::span<const u8> bytes) const {
    if (!target.supportsInlineX86Asm() || bytes.size() != 3u || bytes[0] != 0x8Bu || bytes[1] != 0x4Du) return false;
    if (!canAccessDeclaredFrameWord(static_cast<int8_t>(bytes[2]), false)) return false;
    size_t nextPos = rowIdx + 1;
    while (nextPos < rows.size()) {
        const auto &r = rows[nextPos];
        if (r.tag == TokenByte(Token::CallStatement) &&
            ((r.flags & 0x20u) || (r.hasCall && r.library == 0xffffu && r.firstText.empty()))) {
            ++nextPos;
            continue;
        }
        break;
    }
    if (nextPos >= rows.size()) return false;
    const auto &nextRow = rows[nextPos];
    const u16 allowedFlags = kBenignEditorStatementFlags | ((nextRow.library == 0xfffeu) ? 0x8010u : 0u);
    if (nextRow.tag != TokenByte(Token::CallStatement) || !nextRow.hasCall || (nextRow.flags & ~allowedFlags))
        return false;
    bool isAssign = false;
    u32 calleeId = 0;
    if (keyword(nextRow, ReservedCode::Assign) && nextRow.arguments.size() == 2 &&
        nextRow.arguments[1].kind == Argument::Kind::Call &&
        nextRow.arguments[1].library == 0xfffeu &&
        nextRow.arguments[1].receiver.empty() &&
        std::ranges::all_of(nextRow.arguments[1].args, [&](const Argument &a) { return absentArgument(a); })) {
        isAssign = true;
        calleeId = nextRow.arguments[1].command;
    } else if (nextRow.library == 0xfffeu && nextRow.receiver.kind == Argument::Kind::None &&
               std::ranges::all_of(nextRow.arguments, [&](const Argument &a) { return absentArgument(a); })) {
        calleeId = nextRow.command;
    } else {
        return false;
    }
    const auto *callee = model.FindHandler(calleeId);
    if (!callee || records.classes.Find(callee->assembly) || !callee->argumentVariables.empty() ||
        !records.hasMachineCode(*callee) ||
        isAsyncHandler(*callee, input) || isFallibleHandler(*callee, input))
        return false;
    const std::string_view retTy = scalarType(callee->resultType);
    if (isAssign) return retTy == "i32" || retTy == "ptr";
    return callee->resultType != abi::sdt_all;
}

// Pure pre-check (no IR mutation) determining whether semanticBody's fast inline
// fragment paths can lower every 置入代码 statement in this handler, or whether
// Architecture C (real original-e.exe EBP frame) is required.
bool ScalarMethod::needsMixedNativeFrame() const {
    if (!target.supportsInlineX86Asm()) return false;
    const auto ordered = computeLocalFrameOrder();
    if (ordered.size() != method.localVariables.size()) return true;
    for (size_t i = 0; i < ordered.size(); ++i) {
        if (ordered[i] != method.localVariables[i].id) return true;
    }
    unsigned pop = edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class ? 4u : 0u;
    for (const auto &a : method.argumentVariables)
        pop += x86StackBytes(a, true) + ((a.flags & 4u) ? 4u : 0u);

    for (size_t i = 0; i < rows.size(); ++i) {
        const auto &row = rows[i];
        if (row.tag != TokenByte(Token::CallStatement) || (row.flags & 0x20u) || !row.hasCall)
            continue;
        if (!keyword(row, ReservedCode::MachineCode)) continue;
        if (row.arguments.size() != 1) return true;
        std::vector<u8> bytes;
        try {
            bytes = sourceBytes(row.arguments.front());
        } catch (const Incomplete &) {
            return false;
        }
        if (bytes.empty() || std::ranges::all_of(bytes, [](u8 b) { return b == 0x90u; }))
            continue;
        if (method.resultType == abi::sdt_all) {
            if (bytes.size() == 5 && bytes[0] == 0xb9u) continue;
            const bool fromLocal = bytes.size() == 7 && bytes[0] == 0x8bu && bytes[1] == 0x45u;
            const bool zero = bytes.size() == 6 && bytes[0] == 0x31u && bytes[1] == 0xc0u;
            if (fromLocal || zero) {
                const size_t op = fromLocal ? 3u : 2u;
                if (bytes[op] == 0xc9u && bytes[op + 1] == 0xc2u &&
                    static_cast<unsigned>(bytes[op + 2] | (bytes[op + 3] << 8)) == pop &&
                    (!fromLocal || canAccessDeclaredFrameWord(static_cast<int8_t>(bytes[2]), false)))
                    continue;
            }
        }
        if (canLowerFastcallPairAt(i, bytes)) continue;
        if (canLowerMovOnlyDecl(bytes)) continue;
        if (canLowerShadowDecl(bytes)) continue;
        return true;
    }
    return false;
}

MixedNativeFrameBuilder::MixedNativeFrameBuilder(ScalarMethod &owner)
    : self(owner), helperTarget(owner.target) {
    helperTarget.debug = config::SourceDebug::Disabled;

    // Detect whether 寻找文件 is used anywhere in the handler.
    auto checkFind = [&](const Argument &arg) {
        program::ForEachExpressionCall(arg, [&](const Argument &call) {
            dirSearchUsed |= self.keyword(call, ReservedCode::FindFile);
        });
    };
    for (const auto &row : self.rows) {
        if (row.tag == TokenByte(Token::CallStatement) && (row.flags & 0x20u)) continue;
        dirSearchUsed |= row.hasCall && self.keyword(row, ReservedCode::FindFile);
        checkFind(row.receiver);
        for (const auto &arg : row.arguments) checkFind(arg);
    }

    isClassMethod = edk::ids::AssemblyKindOf(self.method.assembly) == edk::ids::AssemblyKind::Class;
    rawAny = self.records.rawAnyParameters(self.method);
    fpReturn = self.x86RegisterFloatReturn(self.method.resultType);

    u32 argCursor = isClassMethod ? 12u : 8u;
    for (const auto &a : self.method.argumentVariables) {
        const u32 sz = self.x86StackBytes(a, true);
        const bool indirect = self.indirectParam(a);
        const bool hasPresent = (a.flags & 4u) != 0;
        const bool rawAnyWord = rawAny && !indirect && a.type == abi::sdt_all;
        paramSlots.push_back({a.id, a.type, static_cast<int>(argCursor), sz, indirect,
                              (a.flags & 8u) != 0, rawAnyWord, hasPresent,
                              hasPresent ? static_cast<int>(argCursor + sz) : 0});
        argCursor += sz + (hasPresent ? 4u : 0u);
    }
    pop = argCursor - 8u;

    // Compute exact e.exe 0x419F10 first-reference local offsets.
    for (const auto &v : self.method.localVariables) localById.emplace(v.id, &v);
    const auto orderedLocals = self.computeLocalFrameOrder();
    u32 localCursor = 0;
    for (u32 id : orderedLocals) {
        const auto &v = *localById.at(id);
        localCursor += self.x86StackBytes(v, false);
        localOffsets.emplace(id, -static_cast<int>(localCursor));
    }

    hiddenCursor = localCursor;
    dirSearchOffset = dirSearchUsed ? allocHiddenI32() : 0;

    needsCleanup = dirSearchUsed;
    for (const auto &v : self.method.localVariables) {
        if (v.dimensions || self.recordType(v.type)) needsInit = true;
        if (v.dimensions || self.recordType(v.type) || IrTypes::ownedType(v.type) || v.type == abi::sdt_all)
            needsCleanup = true;
    }

    baseName = scalarName(self.method.id);
    labelPrefix = std::format(".L_m_{:08X}_", self.method.id);
    initSym = baseName + "__init";
    cleanupSym = baseName + "__cleanup";
    abiResult = self.userReturnType(self.method.resultType);
}

int MixedNativeFrameBuilder::allocHiddenI32() {
    hiddenCursor += 4u;
    return -static_cast<int>(hiddenCursor);
}

string MixedNativeFrameBuilder::nextLabel(const char *tag) {
    return labelPrefix + tag + "_" + to_string(labelCounter++);
}

string MixedNativeFrameBuilder::addSymbol(const string &symbol) {
    auto it = std::ranges::find(symbolOperands, symbol);
    const size_t index = static_cast<size_t>(it - symbolOperands.begin());
    if (it == symbolOperands.end()) symbolOperands.push_back(symbol);
    return "${" + to_string(index) + ":c}";
}

void MixedNativeFrameBuilder::bindFrameHelper(ScalarMethod &h) const {
    h.handlerEnc = self.handlerEnc;
    h.searchesDirectory = dirSearchUsed;
    if (isClassMethod) {
        h.entry << "  %__self_slot = getelementptr i8, ptr %__frame_ebp, i32 8\n"
                << "  %self = load ptr, ptr %__self_slot, align 1\n";
    }
    for (const auto &ps : paramSlots) {
        const string sid = to_string(ps.id);
        if (ps.hasPresent) {
            h.entry << "  %__pres_slot_" << sid << " = getelementptr i8, ptr %__frame_ebp, i32 "
                    << ps.presentOffset << "\n"
                    << "  %present" << sid << " = load i32, ptr %__pres_slot_" << sid << ", align 1\n";
        }
        const string slotName = "%__p_slot_" + sid;
        h.entry << "  " << slotName << " = getelementptr i8, ptr %__frame_ebp, i32 " << ps.offset << "\n";
        if (ps.indirect) {
            const string valName = "%__p_val_" + sid;
            h.entry << "  " << valName << " = load ptr, ptr " << slotName << ", align 1\n";
            const bool isBoundaryTextP = (self.handlerEnc != edk::attrs::BoundaryEncoding::Utf8) &&
                ps.type == abi::sdt_text && !ps.arrayParam;
            h.locals.emplace(ps.id, ScalarMethod::Local{ps.type, 0, valName, true, {}, ps.arrayParam, isBoundaryTextP});
        } else if (ps.rawAnyWord) {
            const string loName = "%__p_lo_" + sid;
            const string anySlot = "%__p_any_" + sid;
            const string boxName = "%__p_box_" + sid;
            h.entry << "  " << loName << " = load i32, ptr " << slotName << ", align 1\n"
                    << "  " << anySlot << " = alloca %easy_any, align 4\n"
                    << "  " << boxName << " = insertvalue %easy_any zeroinitializer, i32 " << loName << ", 0\n"
                    << "  store %easy_any " << boxName << ", ptr " << anySlot << ", align 4\n";
            // Match scalar_method.hpp:4950 (borrowed=false so Easy expressions can read
            // the boxed %easy_any; @F__cleanup only iterates method.localVariables).
            h.locals.emplace(ps.id, ScalarMethod::Local{ps.type, 0, anySlot, false});
        } else {
            h.locals.emplace(ps.id, ScalarMethod::Local{ps.type, 0, slotName, ps.type != abi::sdt_all});
        }
    }
    for (const auto &v : self.method.localVariables) {
        const string sid = to_string(v.id);
        const string locName = "%__loc_" + sid;
        const u32 count = v.dimensions ? self.fixedArray(v.type, v.arrayBounds, v.dimensions).count : 0;
        h.entry << "  " << locName << " = getelementptr i8, ptr %__frame_ebp, i32 "
                << localOffsets.at(v.id) << "\n";
        h.locals.emplace(v.id, ScalarMethod::Local{v.type, count, locName, false, v.arrayBounds});
    }
    if (dirSearchUsed) {
        h.entry << "  %directory_search = getelementptr i8, ptr %__frame_ebp, i32 "
                << dirSearchOffset << "\n";
    }
}

void MixedNativeFrameBuilder::finalizeHelper(const string &helperSym, const string &retTypeIr, ScalarMethod &h) {
    self.commands.insert(h.commands.begin(), h.commands.end());
    helperDefs << "define internal x86_stdcallcc " << retTypeIr << " @" << helperSym
               << "(ptr %__frame_ebp) noinline {\nentry:\n"
               << h.entry.str();
    if (h.rounded)
        helperDefs << "  %rounded = alloca double, align " << self.stackAlign() << "\n";
    helperDefs << h.w.out.str() << "}\n";
}

string MixedNativeFrameBuilder::emitDynamicHelper(
    const string &helperSym,
    const std::function<string(ScalarMethod &)> &buildFn) {
    ScalarMethod h{{self.libraries, helperTarget, self.libraryDeclaredLanguages}, self.model, self.method, self.lib, self.symbols,
                   self.literals, self.usedCommands, self.units, self.dllIds, self.staticLibraryLists,
                   self.externalDeclarations, self.input, self.rows, self.checkBounds, self.globals, self.records,
                   self.statementBodies, self.addressConstants, nullptr};
    bindFrameHelper(h);
    string retTypeIr;
    try {
        retTypeIr = buildFn(h);
    } catch (const Incomplete &) {
        if (h.currentRow) self.currentRow = h.currentRow;
        throw;
    }
    finalizeHelper(helperSym, retTypeIr, h);
    return retTypeIr;
}

void MixedNativeFrameBuilder::emitHelper(
    const string &helperSym,
    const string &retTypeIr,
    const std::function<void(ScalarMethod &)> &buildFn) {
    (void)emitDynamicHelper(helperSym, [&](ScalarMethod &h) {
        buildFn(h);
        return retTypeIr;
    });
}

void MixedNativeFrameBuilder::emitCallHelper(const string &sym, bool saveEdx) {
    body += "pushl %ecx\\0A";
    if (saveEdx) body += "pushl %edx\\0A";
    body += "pushl %ebp\\0Acalll " + addSymbol("@" + sym) + "\\0A";
    if (saveEdx) body += "popl %edx\\0A";
    body += "popl %ecx\\0A";
}

string MixedNativeFrameBuilder::emitCondHelper(const Argument &condArg, const Statement &srcRow) {
    const string sym = baseName + "__cond_" + to_string(helperCounter++);
    emitHelper(sym, "i32", [&](ScalarMethod &h) {
        h.currentRow = &srcRow;
        h.runtimeOffset = srcRow.offset;
        const auto pred = h.condition(condArg);
        h.freeTemporaries();
        const auto i32Pred = h.w.value("zext i1 " + pred + " to i32");
        h.w.line("ret i32 " + i32Pred);
    });
    return sym;
}

std::optional<string> MixedNativeFrameBuilder::assembleNakedFunction(
    const string &params, const string &fnName, bool internalLinkage) {
    const auto frameMode = x86::classifyNativeFrame(
        asmChunks, pop, isClassMethod, self.method.IsPublic(), fpReturn);
    if (frameMode == x86::NativeFrameMode::Unsupported) return {};
    const bool directFrame = (frameMode == x86::NativeFrameMode::Direct);
    const auto methodCc = handlerCallingConventionMode(self.method, self.input);
    if (methodCc == edk::attrs::CallingConvention::Fastcall ||
        methodCc == edk::attrs::CallingConvention::Thiscall ||
        methodCc == edk::attrs::CallingConvention::Vectorcall)
        return {};
    const bool isCdecl = methodCc == edk::attrs::CallingConvention::Cdecl;
    const string retInstr = (!isCdecl && pop) ? "retl $$" + to_string(pop) : "retl";
    const string prologue = "pushl %ebp\\0Amovl %esp,%ebp\\0A";

    // Zero-initialize all frame slots (user locals + hidden slots) using pushl $0
    // without clobbering ECX/EDX (and probing 4KB guard pages naturally on Windows).
    const u32 totalFrameBytes = hiddenCursor;
    string zeroLocalsAsm;
    if (totalFrameBytes > 0 && totalFrameBytes <= 32u) {
        for (u32 n = 0; n < totalFrameBytes; n += 4u)
            zeroLocalsAsm += "pushl $$0\\0A";
    } else if (totalFrameBytes > 32u) {
        const string zLbl = nextLabel("zero_frame");
        zeroLocalsAsm = "movl $$" + to_string(totalFrameBytes / 4u) + ",%eax\\0A" +
                        zLbl + ":\\0Apushl $$0\\0Adecl %eax\\0Ajnz " + zLbl + "\\0A";
    }

    string initAsm;
    if (needsInit) {
        initAsm = "pushl %ecx\\0Apushl %edx\\0Apushl %ebp\\0Acalll " +
                  addSymbol("@" + initSym) + "\\0Apopl %edx\\0Apopl %ecx\\0A";
    }

    string frame;
    if (directFrame) {
        frame = prologue + zeroLocalsAsm + initAsm;
    } else {
        const string innerLbl = nextLabel("inner");
        frame = prologue + "pushl %ebx\\0Apushl %esi\\0Apushl %edi\\0A";
        for (u32 off = pop; off; off -= 4u)
            frame += "pushl " + to_string(off + 4u) + "(%ebp)\\0A";
        frame += "calll " + innerLbl + "\\0Aleal -12(%ebp),%esp\\0Acld\\0A"
                 "popl %edi\\0Apopl %esi\\0Apopl %ebx\\0Aleave\\0A" + retInstr + "\\0A" +
                 innerLbl + ":\\0A" + prologue + zeroLocalsAsm + initAsm;
    }

    string fallthroughAsm;
    if (needsCleanup) {
        fallthroughAsm += "pushl %ebp\\0Acalll " + addSymbol("@" + cleanupSym) + "\\0A";
    }
    if (abiResult == "i64") {
        fallthroughAsm += "xorl %eax,%eax\\0Axorl %edx,%edx\\0A";
    } else if (abiResult == "%easy_any") {
        fallthroughAsm += "xorl %eax,%eax\\0Axorl %edx,%edx\\0Axorl %ecx,%ecx\\0A";
    } else if (abiResult != "void") {
        fallthroughAsm += "xorl %eax,%eax\\0A";
    }
    fallthroughAsm += retDoneLbl + ":\\0Aleave\\0A" + retInstr;

    string constraints, operands;
    for (const auto &symbol : symbolOperands) {
        constraints += "i,";
        if (!operands.empty()) operands += ", ";
        operands += "ptr " + symbol;
    }

    const string sym = fnName.empty() ? baseName : fnName;
    return helperDefs.str() +
           string("define ") + (internalLinkage ? "internal " : "") + self.methodCallingConvention() + abiResult + " @" + sym + "(" + params +
           ") noinline naked {\n  call void asm sideeffect \"" +
           frame + body + fallthroughAsm + "\", \"" + constraints +
           "~{memory}\"(" + operands + ")\n  unreachable\n}\n";
}

std::optional<string> ScalarMethod::mixedNativeFrame(const string &params, const string &fnName, bool internalLinkage) {
    if (!target.supportsInlineX86Asm()) return {};
    rejectUnsupportedModernConstructsForMachineCode();

    // Validate return type and local variable declarations upfront.
    (void)scalarType(method.resultType);
    for (const auto &v : method.localVariables) {
        if (v.flags) throw Incomplete{};
        (void)scalarType(v.type);
        if (v.dimensions) (void)fixedArray(v.type, v.arrayBounds, v.dimensions);
    }

    MixedNativeFrameBuilder builder(*this);

    if (builder.needsInit) {
        builder.emitHelper(builder.initSym, "void", [&](ScalarMethod &h) {
            for (const auto &v : method.localVariables) {
                const string locPtr = "%__loc_" + to_string(v.id);
                if (v.dimensions) {
                    records.requireArray(v.type, v.arrayBounds);
                    h.w.line("call void @" + records.arrayInit(v.type, v.arrayBounds) + "(ptr " + locPtr + ")");
                } else if (recordType(v.type)) {
                    records.require(v.type);
                    h.w.line("call void @" + recordOp("new", v.type) + "(ptr " + locPtr + ")");
                }
            }
            h.w.line("ret void");
        });
    }

    if (builder.needsCleanup) {
        builder.emitHelper(builder.cleanupSym, "void", [&](ScalarMethod &h) {
            h.emitReleaseLocalsAndDirSearch();
            h.w.line("ret void");
        });
    }

    builder.retDoneLbl = builder.nextLabel("ret_done");
    builder.emitSequence();
    if (builder.mpos != rows.size()) throw Incomplete{};

    return builder.assembleNakedFunction(params, fnName, internalLinkage);
}

} // namespace easyc::codegen::llvm_ir::detail
