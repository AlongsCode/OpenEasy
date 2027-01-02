#include "llvm/mixed_native_frame_internal.hpp"
#include <stdexcept>

namespace easyc::codegen::llvm_ir::detail {

bool MixedNativeFrameBuilder::rowIsActiveMachineCode(size_t idx) const {
    if (idx >= self.rows.size()) return false;
    const auto &r = self.rows[idx];
    return r.tag == TokenByte(Token::CallStatement) && !(r.flags & 0x20u) && r.hasCall &&
           self.keyword(r, ReservedCode::MachineCode);
}

size_t MixedNativeFrameBuilder::nextActiveRowIndex(size_t from) const {
    while (from < self.rows.size()) {
        const auto &r = self.rows[from];
        if (r.tag == TokenByte(Token::CallStatement) &&
            ((r.flags & 0x20u) || (r.hasCall && r.library == 0xffffu && r.firstText.empty()))) {
            ++from;
            continue;
        }
        break;
    }
    return from;
}

Token MixedNativeFrameBuilder::mtag() const {
    if (mpos >= self.rows.size()) throw Incomplete{};
    return static_cast<Token>(self.rows[mpos].tag);
}

void MixedNativeFrameBuilder::mconsume(Token expected) {
    if (mtag() != expected) throw Incomplete{};
    ++mpos;
}

void MixedNativeFrameBuilder::emitSwitch() {
    prevWasAsm = false;
    ++mpos;
    const string doneLbl = nextLabel("sw_end");
    while (mtag() == Token::CaseStatement) {
        const auto &test = self.rows[mpos++];
        self.currentRow = &test;
        const bool shielded = (test.flags & 0x20u) != 0u;
        if (!shielded && (test.arguments.size() != 1 || (test.flags & ~ScalarMethod::kBenignEditorStatementFlags)))
            throw Incomplete{};
        const string nextLbl = nextLabel("sw_next");
        if (!shielded) {
            const string condSym = emitCondHelper(test.arguments.front(), test);
            emitCallHelper(condSym, true);
            body += "testl %eax,%eax\\0Ajz " + nextLbl + "\\0A";
        }
        prevWasAsm = false;
        emitSequence();
        mconsume(Token::CaseBranchEnd);
        body += "jmp " + doneLbl + "\\0A" + nextLbl + ":\\0A";
    }
    if (mtag() == Token::DefaultSeparator) {
        ++mpos;
        prevWasAsm = false;
        emitSequence();
        mconsume(Token::DefaultBranchEnd);
    }
    mconsume(Token::SwitchEnd);
    body += doneLbl + ":\\0A";
    prevWasAsm = false;
}

void MixedNativeFrameBuilder::emitWhileLoop(const Statement &row, bool pretest) {
    const auto &args = row.arguments;
    prevWasAsm = false;
    if (args.size() != (pretest ? 1u : 0u)) throw Incomplete{};
    const string bodyLbl = nextLabel("whl_body");
    const string testLbl = nextLabel("whl_test");
    const string doneLbl = nextLabel("whl_done");
    if (pretest) {
        body += testLbl + ":\\0A";
        const string condSym = emitCondHelper(args.front(), row);
        emitCallHelper(condSym, true);
        body += "testl %eax,%eax\\0Ajz " + doneLbl + "\\0A";
    }
    body += bodyLbl + ":\\0A";
    asmLoops.emplace_back(testLbl, doneLbl);
    emitSequence();
    asmLoops.pop_back();
    mconsume(Token::LoopBodyEnd);
    if (mtag() != Token::LoopTail) throw Incomplete{};
    const auto &tail = self.rows[mpos++];
    self.currentRow = &tail;
    const bool tailShielded = (tail.flags & 0x20u) != 0u;
    if (!tailShielded &&
        (!self.keyword(tail, pretest ? ReservedCode::WhileTail : ReservedCode::DoWhileTail) ||
         tail.arguments.size() != (pretest ? 0u : 1u) ||
         (tail.flags & ~ScalarMethod::kBenignEditorStatementFlags)))
        throw Incomplete{};
    if (pretest) {
        body += "jmp " + testLbl + "\\0A";
    } else {
        body += testLbl + ":\\0A";
        if (!(tail.flags & 0x20u)) {
            const string condSym = emitCondHelper(tail.arguments.front(), tail);
            emitCallHelper(condSym, true);
            body += "testl %eax,%eax\\0Ajnz " + bodyLbl + "\\0A";
        }
    }
    body += doneLbl + ":\\0A";
    prevWasAsm = false;
}

void MixedNativeFrameBuilder::emitForLoop(const Statement &row) {
    const auto &args = row.arguments;
    prevWasAsm = false;
    if (args.size() != 4) throw Incomplete{};
    const bool zeroStep = semantics::FoldIntegerResult(args[2], self.method.name, &self.input) == 0;
    const bool hasCounter = args[3].kind != Argument::Kind::Empty;
    const int curOff = allocHiddenI32();
    const int endOff = allocHiddenI32();
    const int stepOff = allocHiddenI32();
    const int cntPtrOff = (hasCounter && !zeroStep) ? allocHiddenI32() : 0;
    const string initForSym = baseName + "__for_init_" + to_string(helperCounter++);
    emitHelper(initForSym, "void", [&](ScalarMethod &h) {
        h.currentRow = &row;
        h.runtimeOffset = row.offset;
        ScalarValue end{}, start{}, step{};
        if (!zeroStep) end = h.cast(h.expr(args[1]), abi::sdt_int);
        if (!zeroStep || hasCounter) start = h.cast(h.expr(args[0]), abi::sdt_int);
        if (!zeroStep) step = h.cast(h.expr(args[2]), abi::sdt_int);
        std::optional<ScalarMethod::Local> counter;
        if (hasCounter) {
            counter = h.address(args[3]);
            if (counter->type != abi::sdt_int || counter->isArray())
                throw std::runtime_error("错误(10052): 为“变量循环首”库命令参数“循环变量”所提供变量的数据类型错误。");
        }
        if (!zeroStep) {
            const auto curP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(curOff));
            const auto endP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(endOff));
            const auto stepP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(stepOff));
            h.w.line("store i32 " + start.ir + ", ptr " + curP + ", align 1");
            h.w.line("store i32 " + end.ir + ", ptr " + endP + ", align 1");
            h.w.line("store i32 " + step.ir + ", ptr " + stepP + ", align 1");
            if (counter) {
                const auto cntPtrSlot = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(cntPtrOff));
                h.w.line("store ptr " + counter->ptr + ", ptr " + cntPtrSlot + ", align 1");
            }
        } else if (counter) {
            h.w.line("store i32 " + start.ir + ", ptr " + counter->ptr + ", align 1");
        }
        h.freeTemporaries();
        h.w.line("ret void");
    });
    emitCallHelper(initForSym, true);
    const string headLbl = nextLabel("for_head");
    const string latchLbl = nextLabel("for_latch");
    const string doneLbl = nextLabel("for_done");
    body += headLbl + ":\\0A";
    if (!zeroStep) {
        const string testForSym = baseName + "__for_test_" + to_string(helperCounter++);
        emitHelper(testForSym, "i32", [&](ScalarMethod &h) {
            h.currentRow = &row;
            h.runtimeOffset = row.offset;
            const auto curP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(curOff));
            const auto endP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(endOff));
            const auto stepP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(stepOff));
            const auto cur = h.w.value("load i32, ptr " + curP + ", align 1");
            const auto end = h.w.value("load i32, ptr " + endP + ", align 1");
            const auto step = h.w.value("load i32, ptr " + stepP + ", align 1");
            if (hasCounter) {
                const auto cntPtrSlot = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(cntPtrOff));
                const auto cntPtr = h.w.value("load ptr, ptr " + cntPtrSlot + ", align 1");
                h.w.line("store i32 " + cur + ", ptr " + cntPtr + ", align 1");
            }
            const auto down = h.w.value("icmp slt i32 " + step + ", 0");
            const auto above = h.w.value("icmp sgt i32 " + cur + ", " + end);
            const auto below = h.w.value("icmp slt i32 " + cur + ", " + end);
            const auto exitCond = h.w.value("select i1 " + down + ", i1 " + below + ", i1 " + above);
            const auto keep = h.w.value("xor i1 " + exitCond + ", true");
            h.freeTemporaries();
            h.w.line("ret i32 " + h.w.value("zext i1 " + keep + " to i32"));
        });
        emitCallHelper(testForSym, true);
        body += "testl %eax,%eax\\0Ajz " + doneLbl + "\\0A";
    }
    asmLoops.emplace_back(latchLbl, doneLbl);
    emitSequence();
    asmLoops.pop_back();
    mconsume(Token::LoopBodyEnd);
    if (mtag() != Token::LoopTail || !self.keyword(self.rows[mpos], ReservedCode::ForTail))
        throw Incomplete{};
    ++mpos;
    body += latchLbl + ":\\0A";
    if (!zeroStep) {
        const string latchForSym = baseName + "__for_latch_" + to_string(helperCounter++);
        emitHelper(latchForSym, "void", [&](ScalarMethod &h) {
            const auto curP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(curOff));
            const auto stepP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(stepOff));
            const auto cur = h.w.value("load i32, ptr " + curP + ", align 1");
            const auto step = h.w.value("load i32, ptr " + stepP + ", align 1");
            const auto next = h.w.value("add i32 " + cur + ", " + step);
            h.w.line("store i32 " + next + ", ptr " + curP + ", align 1");
            h.w.line("ret void");
        });
        emitCallHelper(latchForSym, true);
    }
    body += "jmp " + headLbl + "\\0A" + doneLbl + ":\\0A";
    prevWasAsm = false;
}

void MixedNativeFrameBuilder::emitCounterLoop(const Statement &row) {
    const auto &args = row.arguments;
    prevWasAsm = false;
    if (!self.keyword(row, ReservedCode::Counter) || args.size() != 2) throw Incomplete{};
    const auto bound = consoleInteger(args[0]);
    if (bound && *bound < 0)
        throw std::runtime_error("错误(10065): 计次循环的“循环次数”参数值必须大于等于零。");
    const bool hasCounter = args[1].kind != Argument::Kind::Empty && bound != 0;
    const int cntOff = allocHiddenI32();
    const int limOff = allocHiddenI32();
    const int cntPtrOff = hasCounter ? allocHiddenI32() : 0;
    const string initCntSym = baseName + "__cnt_init_" + to_string(helperCounter++);
    emitHelper(initCntSym, "void", [&](ScalarMethod &h) {
        h.currentRow = &row;
        h.runtimeOffset = row.offset;
        const auto limit = h.cast(h.expr(args[0]), abi::sdt_int);
        if (hasCounter) {
            const auto counter = h.address(args[1]);
            if (counter.type != abi::sdt_int || counter.isArray())
                throw std::runtime_error("错误(10052): 为“计次循环首”库命令参数“已循环次数记录变量”所提供变量的数据类型错误。");
            const auto cntPtrSlot = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(cntPtrOff));
            h.w.line("store ptr " + counter.ptr + ", ptr " + cntPtrSlot + ", align 1");
        }
        const auto cntP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(cntOff));
        const auto limP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(limOff));
        h.w.line("store i32 0, ptr " + cntP + ", align 1");
        h.w.line("store i32 " + limit.ir + ", ptr " + limP + ", align 1");
        h.freeTemporaries();
        h.w.line("ret void");
    });
    const string stepCntSym = baseName + "__cnt_step_" + to_string(helperCounter++);
    emitHelper(stepCntSym, "i32", [&](ScalarMethod &h) {
        h.currentRow = &row;
        h.runtimeOffset = row.offset;
        if (bound == 0) {
            h.w.line("ret i32 0");
            return;
        }
        const auto cntP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(cntOff));
        const auto limP = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(limOff));
        const auto prev = h.w.value("load i32, ptr " + cntP + ", align 1");
        const auto next = h.w.value("add i32 " + prev + ", 1");
        h.w.line("store i32 " + next + ", ptr " + cntP + ", align 1");
        if (hasCounter) {
            const auto cntPtrSlot = h.w.value("getelementptr i8, ptr %__frame_ebp, i32 " + to_string(cntPtrOff));
            const auto cntPtr = h.w.value("load ptr, ptr " + cntPtrSlot + ", align 1");
            h.w.line("store i32 " + next + ", ptr " + cntPtr + ", align 1");
        }
        const auto lim = h.w.value("load i32, ptr " + limP + ", align 1");
        const auto cont = h.w.value("icmp sle i32 " + next + ", " + lim);
        h.freeTemporaries();
        h.w.line("ret i32 " + h.w.value("zext i1 " + cont + " to i32"));
    });
    const string headLbl = nextLabel("cnt_head");
    const string doneLbl = nextLabel("cnt_done");
    emitCallHelper(initCntSym, true);
    body += headLbl + ":\\0A";
    emitCallHelper(stepCntSym, true);
    body += "testl %eax,%eax\\0Ajz " + doneLbl + "\\0A";
    asmLoops.emplace_back(headLbl, doneLbl);
    emitSequence();
    asmLoops.pop_back();
    mconsume(Token::LoopBodyEnd);
    if (mtag() != Token::LoopTail || !self.keyword(self.rows[mpos], ReservedCode::CounterTail) ||
        !self.rows[mpos].arguments.empty())
        throw Incomplete{};
    ++mpos;
    body += "jmp " + headLbl + "\\0A" + doneLbl + ":\\0A";
    prevWasAsm = false;
}

void MixedNativeFrameBuilder::emitIfStatement(const Statement &row, bool both) {
    const auto &args = row.arguments;
    prevWasAsm = false;
    if (!self.keyword(row, both ? ReservedCode::If : ReservedCode::IfTrue) || args.size() != 1)
        throw Incomplete{};
    const string condSym = emitCondHelper(args[0], row);
    const string doneLbl = nextLabel("endif");
    const string elseLbl = both ? nextLabel("else") : doneLbl;
    emitCallHelper(condSym, true);
    body += "testl %eax,%eax\\0Ajz " + elseLbl + "\\0A";
    emitSequence();
    if (both) {
        body += "jmp " + doneLbl + "\\0A" + elseLbl + ":\\0A";
        mconsume(Token::ElseSeparator);
        prevWasAsm = false;
        emitSequence();
    }
    mconsume(both ? Token::IfBranchEnd : Token::IfTrueBranchEnd);
    mconsume(both ? Token::IfEnd : Token::IfTrueEnd);
    body += doneLbl + ":\\0A";
    prevWasAsm = false;
}

void MixedNativeFrameBuilder::emitReturnStatement(const Statement &row) {
    const auto &args = row.arguments;
    if (args.size() > 1) throw Incomplete{};
    const string retSym = baseName + "__ret_" + to_string(helperCounter++);
    emitHelper(retSym, abiResult, [&](ScalarMethod &h) {
        h.currentRow = &row;
        h.runtimeOffset = row.offset;
        string value = "zeroinitializer";
        if (args.size() == 1 && args[0].kind != Argument::Kind::Empty) {
            const auto &retArg = args[0];
            bool movedLocal = false;
            if (retArg.kind == Argument::Kind::Variable && retArg.accessors.empty() &&
                !self.units.contains(retArg.id) && !h.unitProperty(retArg) &&
                !h.splitJsonSubscript(retArg) && !self.records.isSelf(retArg.id, self.method)) {
                if (auto it = h.locals.find(retArg.id);
                    it != h.locals.end() && !it->second.borrowed && !it->second.isArray() &&
                    it->second.type == self.method.resultType &&
                    (IrTypes::ownedType(self.method.resultType) || self.recordType(self.method.resultType) ||
                     self.method.resultType == abi::sdt_all)) {
                    const string ty = self.scalarType(self.method.resultType);
                    value = h.w.value("load " + ty + ", ptr " + it->second.ptr + ", align 1");
                    h.w.line("store " + ty + (ty == "ptr" ? " null, ptr " : " zeroinitializer, ptr ") +
                             it->second.ptr + ", align 1");
                    movedLocal = true;
                }
            }
            if (!movedLocal)
                value = h.takeOrCopyValue(h.implicitIntegerCast(h.expr(retArg), self.method.resultType, row.offset));
        }
        h.freeTemporaries();
        if (needsCleanup)
            h.w.line("call x86_stdcallcc void @" + cleanupSym + "(ptr %__frame_ebp)");
        if (!self.method.resultType) {
            h.w.line("ret void");
        } else if (fpReturn) {
            const string bits = (value == "zeroinitializer")
                ? string("0")
                : h.w.value("bitcast " + string(self.scalarType(self.method.resultType)) + " " + value + " to " + abiResult);
            h.w.line("ret " + abiResult + " " + bits);
        } else {
            h.w.line("ret " + string(self.scalarType(self.method.resultType)) + " " + value);
        }
    });
    body += "pushl %ebp\\0Acalll " + addSymbol("@" + retSym) + "\\0Ajmp " + retDoneLbl + "\\0A";
    prevWasAsm = false;
}

void MixedNativeFrameBuilder::emitGeneralStatement(const Statement &row, size_t rowIdx) {
    const auto &args = row.arguments;
    const bool nextIsAsm = rowIsActiveMachineCode(nextActiveRowIndex(rowIdx + 1));
    // Fast path 1: Bare 0-arg non-owned UserCall adjacent to 置入代码 -> exact 5B `calll @sym`
    // (preserves incoming ECX/EDX, ESP, and cross-call offsets).
    if ((prevWasAsm || nextIsAsm) && row.library == 0xfffeu &&
        row.receiver.kind == Argument::Kind::None &&
        std::ranges::all_of(args, [&](const Argument &a) { return ScalarMethod::absentArgument(a); })) {
        const auto *callee = self.model.FindHandler(row.command);
        if (callee && !self.records.classes.Find(callee->assembly) &&
            callee->argumentVariables.empty() &&
            !isAsyncHandler(*callee, self.input) && !isFallibleHandler(*callee, self.input) &&
            !IrTypes::ownedType(callee->resultType) && !self.recordType(callee->resultType) &&
            callee->resultType != abi::sdt_all) {
            self.records.requireMethod(callee->id);
            body += "calll " + addSymbol("@" + scalarName(callee->id)) + "\\0A";
            prevWasAsm = false;
            return;
        }
    }
    // Fast path 2: `local = 0-arg native UserCall()` right after 置入代码 (e.g. mov ecx,[ebp+8]; len = E_WCSLEN()).
    if (prevWasAsm && self.keyword(row, ReservedCode::Assign) && args.size() == 2 &&
        args[0].kind == Argument::Kind::Variable && args[0].accessors.empty() &&
        args[1].kind == Argument::Kind::Call && args[1].library == 0xfffeu &&
        args[1].receiver.empty() &&
        std::ranges::all_of(args[1].args, [&](const Argument &a) { return ScalarMethod::absentArgument(a); })) {
        const auto locIt = localOffsets.find(args[0].id);
        const auto *callee = self.model.FindHandler(args[1].command);
        if (locIt != localOffsets.end() && callee &&
            !self.records.classes.Find(callee->assembly) && callee->argumentVariables.empty() &&
            self.records.hasMachineCode(*callee) &&
            !isAsyncHandler(*callee, self.input) && !isFallibleHandler(*callee, self.input)) {
            const auto &dstVar = *localById.at(args[0].id);
            const u32 dstT = dstVar.type;
            const u32 retT = callee->resultType;
            const std::string_view dstTy = self.scalarType(dstT);
            const std::string_view retTy = self.scalarType(retT);
            const bool wordCompatible =
                retT != 0u && dstT != 0u &&
                !IrTypes::ownedType(retT) && !self.recordType(retT) && !self.windowUnitType(retT) && retT != abi::sdt_all &&
                !dstVar.dimensions && !IrTypes::ownedType(dstT) && !self.recordType(dstT) && !self.windowUnitType(dstT) && dstT != abi::sdt_all &&
                (dstTy == "i32" || dstTy == "ptr") && (retTy == "i32" || retTy == "ptr") &&
                (retT == dstT ||
                 (retT == abi::sdt_sub_ptr && (dstT == abi::sdt_int || dstT == platformInt || dstT == platformUInt)) ||
                 ((retT == platformInt || retT == platformUInt) && dstT == abi::sdt_sub_ptr) ||
                 (dstTy == "i32" && retTy == "i32" && dstT != abi::sdt_bool && retT != abi::sdt_bool));
            if (wordCompatible) {
                self.records.requireMethod(callee->id);
                body += "calll " + addSymbol("@" + scalarName(callee->id)) + "\\0A"
                        "movl %eax," + to_string(locIt->second) + "(%ebp)\\0A";
                prevWasAsm = false;
                return;
            }
        }
    }

    // General Easy statement outlined into @F__step_k(ptr %__frame_ebp).
    // Returns non-owned scalar value in EAX (i32) or EDX:EAX (i64) so subsequent
    // 置入代码 sees EAX carryover (e.g. after 堆内存申请 / _memcpy).
    const string stepSym = baseName + "__step_" + to_string(helperCounter++);
    const string stepRetTy = emitDynamicHelper(stepSym, [&](ScalarMethod &h) -> string {
        string retTy = "void";
        h.currentRow = &row;
        h.runtimeOffset = row.offset;
        const auto res = h.emitSimpleStatement(row);
        h.freeTemporaries();
        if (res && res->type != 0 && !IrTypes::ownedType(res->type) &&
            !self.recordType(res->type) && res->type != abi::sdt_all) {
            const std::string_view sty = self.scalarType(res->type);
            string wireVal = res->ir;
            if (sty == "i8") {
                retTy = "i32";
                wireVal = h.w.value("zext i8 " + wireVal + " to i32");
            } else if (sty == "i16") {
                retTy = "i32";
                const char *extOp = (res->type == abi::sdt_uint16) ? "zext i16 " : "sext i16 ";
                wireVal = h.w.value(string(extOp) + wireVal + " to i32");
            } else if (sty == "i32") {
                retTy = "i32";
            } else if (sty == "ptr") {
                retTy = "i32";
                wireVal = h.w.value("ptrtoint ptr " + wireVal + " to i32");
            } else if (sty == "float") {
                retTy = "i32";
                wireVal = h.w.value("bitcast float " + wireVal + " to i32");
            } else if (sty == "i64") {
                retTy = "i64";
            } else if (sty == "double") {
                retTy = "i64";
                wireVal = h.w.value("bitcast double " + wireVal + " to i64");
            }
            if (retTy != "void")
                h.w.line("ret " + retTy + " " + wireVal);
            else
                h.w.line("ret void");
        } else {
            h.w.line("ret void");
        }
        return retTy;
    });
    emitCallHelper(stepSym, stepRetTy != "i64");
    prevWasAsm = false;
}

void MixedNativeFrameBuilder::emitSequence() {
    while (mpos < self.rows.size()) {
        const auto t = mtag();
        if (t == Token::SwitchBegin) {
            emitSwitch();
            continue;
        }
        if (t != Token::LoopBegin && t != Token::IfStatement &&
            t != Token::IfTrueStatement && t != Token::CallStatement)
            return;

        const size_t rowIdx = mpos;
        const auto &row = self.rows[mpos++];
        self.currentRow = &row;

        if (t == Token::LoopBegin && (row.flags & 0x20u)) {
            prevWasAsm = false;
            emitSequence();
            mconsume(Token::LoopBodyEnd);
            mconsume(Token::LoopTail);
            prevWasAsm = false;
            continue;
        }
        if (t == Token::CallStatement && (row.flags & 0x20u))
            continue;
        if (t == Token::CallStatement && row.hasCall && row.library == 0xffffu && row.firstText.empty())
            continue;

        const u16 metadataFlags = ScalarMethod::kBenignEditorStatementFlags |
            ((row.library == 0xfffeu && t == Token::CallStatement) ? 0x8010u : 0u);
        if ((row.flags & ~metadataFlags) || !row.hasCall ||
            (row.receiver.kind != Argument::Kind::None && row.library >= self.libraries.size() && row.library != 0xfffeu))
            throw Incomplete{};

        const auto &args = row.arguments;

        if (t == Token::LoopBegin && (self.keyword(row, ReservedCode::While) || self.keyword(row, ReservedCode::DoWhile))) {
            emitWhileLoop(row, self.keyword(row, ReservedCode::While));
        } else if (t == Token::LoopBegin && self.keyword(row, ReservedCode::For)) {
            emitForLoop(row);
        } else if (t == Token::LoopBegin) {
            emitCounterLoop(row);
        } else if (t == Token::IfStatement || t == Token::IfTrueStatement) {
            emitIfStatement(row, t == Token::IfStatement);
        } else if (self.keyword(row, ReservedCode::Continue) || self.keyword(row, ReservedCode::Break)) {
            if (asmLoops.empty() || !args.empty()) throw Incomplete{};
            body += "jmp " + (self.keyword(row, ReservedCode::Break) ? asmLoops.back().second : asmLoops.back().first) + "\\0A";
            prevWasAsm = false;
        } else if (self.keyword(row, ReservedCode::MachineCode) && args.size() == 1) {
            auto bytes = self.sourceBytes(args.front());
            if (!bytes.empty()) {
                body += ".byte " + ScalarMethod::byteDirective(bytes) + "\\0A";
                asmChunks.push_back(std::move(bytes));
            }
            prevWasAsm = true;
        } else if (self.keyword(row, ReservedCode::Return)) {
            emitReturnStatement(row);
        } else if (self.keyword(row, ReservedCode::End) && args.empty()) {
            if (self.records.hostBoundary) throw std::runtime_error("AAR 中不能使用结束命令退出宿主进程");
            const string exitSym = baseName + "__exit_" + to_string(helperCounter++);
            emitHelper(exitSym, "void", [&](ScalarMethod &h) {
                h.w.line("call void @krnl_MExitProcess(i32 0)");
                h.w.line("unreachable");
            });
            body += "pushl %ebp\\0Acalll " + addSymbol("@" + exitSym) + "\\0A";
            prevWasAsm = false;
        } else {
            emitGeneralStatement(row, rowIdx);
        }
    }
}

} // namespace easyc::codegen::llvm_ir::detail
