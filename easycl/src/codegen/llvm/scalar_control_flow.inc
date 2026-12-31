// ScalarMethod slice: token cursor, debug hooks/CodeView points,
// sequence(), and emitSimpleStatement().
    Token tag() const {
        if (pos >= rows.size())
            throw Incomplete{};
        return static_cast<Token>(rows[pos].tag);
    }
    void consume(Token t) {
        if (tag() != t)
            throw Incomplete{};
        ++pos;
    }
    // Runtime hooks use the actual LLVM slots. In particular a by-reference
    // parameter already points at the caller's value, not another pointer slot.
    static void emitDebugSlot(Writer &writer, const IrTypes &types, u32 id, const Local &slot, u32 group,
                              bool byRef = false) {
        const u32 flags = types.debugFlags(slot.type, slot.isArray(), byRef);
        const u32 width = types.irBytes(types.scalarType(slot.type));
        // An indirect 'any' argument can alias a single byte or an untyped
        // array. Its address alone does not identify the caller's storage.
        const auto debugPtr = slot.borrowed && slot.type == abi::sdt_all ? "null" : slot.ptr.c_str();
        writer.line(std::format("call void @easy_debug_var(ptr {}, i32 {}, i32 {}, i32 {}, i32 {}, i32 {})",
                                debugPtr, id, slot.type, group, width, flags));
    }
    // Emit a shared registration function per static scope rather than one
    // complete copy of all global variables at every method entry.
    static void emitDebugHooks(std::ostringstream &out, const IrTypes &types, const program::ProgramModel &model,
                               const std::map<u32, Local> &globals) {
        out << "declare void @easy_debug_enter(i32)\n"
               "declare void @easy_debug_var(ptr, i32, i32, i32, i32, i32)\n"
               "declare void @easy_debug_point(i32)\n"
               "declare void @easy_debug_leave()\n";
        auto scope = [&](u32 owner, const auto &vars) {
            if (vars.empty()) return;
            Writer body;
            for (const auto &var : vars)
                if (const auto it = globals.find(var.id); it != globals.end())
                    emitDebugSlot(body, types, var.id, it->second, owner ? 3u : 4u);
            out << "define internal void @easy_debug_scope_" << owner << "() noinline {\n"
                << body.out.str() << "  ret void\n}\n";
        };
        scope(0, model.globals);
        for (const auto &assembly : model.assemblies)
            if (!assembly.IsClass()) scope(assembly.id, assembly.variableList);
    }
    bool useRuntimeHooks() const {
        return target.debug == config::SourceDebug::RuntimeHooks && runtimeHooks != nullptr;
    }
    string statementLocation(u32 offset) const {
        return program::FormatHandlerStatementLocation(method.id, offset, runtimeHooks, input.sourceMap);
    }
    std::pair<u32, u32> ensureHandlerSubprogram(const string &symbolName) {
        u32 fileMetaId = 1u;
        u32 line = 1u;
        if (input.sourceMap) {
            if (const auto *loc = input.sourceMap->findHandlerLocation(method.id, method.assembly)) {
                fileMetaId = debugState->ensureFile(loc->file);
                line = loc->line;
            }
        }
        return debugState->ensureSubprogram(method.id, symbolName, fileMetaId, line);
    }
    string emitDebugFrameAddress() {
        // On Win64 SEH frames, llvm.frameaddress(0) yields RSP while CodeView
        // S_DEFRANGE_FRAMEPOINTER_REL offsets are relative to RBP.
        if (target.is64Bit())
            return w.value("call ptr asm \"movq %rbp, $0\", \"=r\"()");
        return w.value("call ptr @llvm.frameaddress.p0(i32 0)");
    }
    void emitDebugTextFlush() {
        const auto pending = w.value("load atomic i32, ptr getelementptr (%EasyDebugTextPool, ptr @easy_dbg_text, i32 0, i32 1) monotonic, align 4");
        const auto empty = w.value("icmp eq i32 " + pending + ", 0");
        const auto refill = fresh("dbg_refill"), body = fresh("dbg_body");
        w.line("br i1 " + empty + ", label %" + body + ", label %" + refill);
        label(refill);
        const auto frame = emitDebugFrameAddress();
        w.line("call void @easy_dyn_debug_flush(ptr @easy_dbg_text, ptr " + frame + ")");
        w.line("br label %" + body);
        label(body);
    }
    void emitDebugLeave() {
        if (useRuntimeHooks()) w.line("call void @easy_debug_leave()");
        else if (debugState) {
            emitDebugTextFlush();
            w.line("call void @easy_dyn_debug_leave(ptr %dbg_frame)");
        }
    }
    bool isInlineScalarBuiltin(u16 library, u32 command) const {
        if (library != 0u) return false;
        const auto *info = command::FindBuiltinCommand(0u, command);
        if (!info) return false;
        const u16 r = info->reserved;
        return r >= u16(ReservedCode::If) && r <= u16(ReservedCode::AssignChain) &&
               r != u16(ReservedCode::Return) && r != u16(ReservedCode::End);
    }
    bool isPureScalarDebugArg(const Argument &a) const {
        switch (a.kind) {
            case Argument::Kind::Number:
            case Argument::Kind::Boolean:
            case Argument::Kind::DateTime:
            case Argument::Kind::UInt64:
            case Argument::Kind::Empty:
            case Argument::Kind::Constant:
                return true;
            case Argument::Kind::Variable: {
                if (unitProperty(a) || !a.accessors.empty()) return false;
                u32 vtype = 0u;
                bool isArr = false;
                if (auto lit = locals.find(a.id); lit != locals.end()) {
                    vtype = lit->second.type; isArr = lit->second.isArray();
                } else if (auto git = globals.find(a.id); git != globals.end()) {
                    vtype = git->second.type; isArr = git->second.isArray();
                } else {
                    return false;
                }
                if (isArr || vtype == abi::sdt_text || vtype == abi::sdt_bin ||
                    vtype == abi::sdt_all || recordType(vtype))
                    return false;
                return std::ranges::all_of(a.args, [this](const Argument &sub) { return isPureScalarDebugArg(sub); });
            }
            case Argument::Kind::Call:
                return a.receiver.empty() && isInlineScalarBuiltin(a.library, a.command) &&
                       std::ranges::all_of(a.args, [this](const Argument &sub) { return isPureScalarDebugArg(sub); });
            default:
                return false;
        }
    }
    bool canUseLightLoopDebugPoint(const Statement &row) const {
        if (loops.empty() || !row.hasCall || row.receiver.kind != Argument::Kind::None) return false;
        if (!isInlineScalarBuiltin(row.library, row.command)) return false;
        return std::ranges::all_of(row.arguments, [this](const Argument &a) { return isPureScalarDebugArg(a); });
    }
    void emitDebugFrame() {
        if (debugState) {
            const auto bp = emitDebugFrameAddress();
            w.line("call void @easy_dyn_debug_enter(ptr %dbg_frame, ptr " + bp + ")");
        }
        if (!useRuntimeHooks()) return;
        w.line(std::format("call void @easy_debug_enter(i32 {})", method.id));
        for (const auto &v : method.argumentVariables)
            emitDebugSlot(w, *this, v.id, locals.at(v.id), 1, (v.flags & 2) != 0);
        for (const auto &v : method.localVariables)
            emitDebugSlot(w, *this, v.id, locals.at(v.id), 2);
        const auto &owner = *model.FindAssembly(method.assembly);
        if (owner.IsClass())
            emitDebugSlot(w, *this, owner.id, Local{owner.id, 0, "%self", true}, 3);
        else if (!owner.variableList.empty())
            w.line(std::format("call void @easy_debug_scope_{}()", method.assembly));
        if (!model.globals.empty())
            w.line("call void @easy_debug_scope_0()");
    }
    void emitDebugPoint(u32 sourceOffset, bool lightInLoop = false) {
        if (!blockReachable) return;
        if (useRuntimeHooks()) {
            if (auto original = runtimeHooks->original(sourceOffset))
                w.line(std::format("call void @easy_debug_point(i32 {})", *original));
            return;
        }
        if (!debugState) return;
        const std::optional<u32> resolvedOrig = runtimeHooks
            ? runtimeHooks->original(sourceOffset)
            : std::optional<u32>(sourceOffset);
        if (!resolvedOrig) return;
        const u32 origOffset = *resolvedOrig;
        const auto [subMeta, defaultLocMeta] = ensureHandlerSubprogram(scalarName(method.id));
        if (input.sourceMap) {
            if (const auto *loc = input.sourceMap->findStatement(method.id, origOffset)) {
                const u32 stmtFileMeta = debugState->ensureFile(loc->file);
                const u32 scopeMeta = (stmtFileMeta == debugState->handlerFileMetaId(method.id))
                    ? subMeta
                    : debugState->ensureLexicalBlockFile(subMeta, stmtFileMeta);
                const u32 stmtLocMeta = debugState->ensureLocation(scopeMeta, loc->line, loc->col);
                w.debugLocSuffix = std::format(", !dbg !{}", stmtLocMeta);
            } else {
                w.debugLocSuffix = std::format(", !dbg !{}", defaultLocMeta);
            }
        }
        const string blk = fresh("dbg_stmt");
        w.line("br label %" + blk);
        label(blk);
        w.line("call void asm sideeffect \"nop\", \"~{dirflag},~{fpsr},~{flags}\"()");
        const u32 flags = debugState->markedBreakpoints.contains({method.id, sourceOffset}) ? 4u : 0u;
        debugState->points.push_back({method.id, origOffset, blk, flags});
        // 循环体内的纯标量语句不会进入省略 EBP 的外部原生调用，跳过热路径上的
        // volatile 栈帧写与原子文本回收轮询（循环外、函数退出及含外部调用语句仍完整同步）。
        if (lightInLoop) return;
        // One store per debug statement lets another thread inspect this call inside native code.
        w.line(std::format("store volatile ptr blockaddress(@{}{}, %{}), ptr %dbg_frame, align {}",
                           scalarName(method.id), trackEventReturn ? ".event_body" : "", blk, stackAlign()));
        // Keep the breakpoint on the NOP. After resuming, reclaim exchanged
        // text before the user statement, without a call on the normal path.
        emitDebugTextFlush();
    }
    void emitDebugDeclare(const string &slotPtr, u32 varId, u32 varType, bool isArray, bool indirect = false) {
        if (!debugState) return;
        const auto [subMeta, locMeta] = ensureHandlerSubprogram(scalarName(method.id));
        const u32 fileMeta = debugState->handlerFileMetaId(method.id);
        const u32 declLine = debugState->handlerStartLine(method.id);
        const u32 width = irBytes(scalarType(varType));
        const u32 slotWidth = (isArray || indirect) ? irBytes("ptr") : width;
        const u32 varMeta = debugState->nextMetaId++;
        const char *diType = slotWidth == 8 ? "!7" : slotWidth == 2 ? "!5" : slotWidth == 1 ? "!4" : "!6";
        debugState->metadataDefs.push_back(std::format(
            "!{} = !DILocalVariable(name: \"evar_{:08X}_{:08X}_{}{}\", scope: !{}, file: !{}, line: {}, type: {})",
            varMeta, method.id, varId, width, indirect ? "_i" : "", subMeta, fileMeta, declLine, diType));
        w.line(std::format("#dbg_declare(ptr {}, !{}, !DIExpression(), !{})", slotPtr, varMeta, locMeta));
    }
    // 原版 e.exe 语句头 CallPrefix::flags 的纯编辑器 UI 标志位（bit0=展开子行、bit1=书签/UI 状态、
    // bit2=UI 折叠状态），不影响语义；真正影响语义/结构的位（0x08 缩略块、0x10 基础类、0x20 屏蔽、
    // 0x40 待预编译文本、0x8000 元数据）仍严格校验。
    static constexpr u16 kBenignEditorStatementFlags = 0x0007u;

    void sequence() {
        while (pos < rows.size()) {
            const auto t = tag();
            if (t == Token::SwitchBegin) {
                ++pos;
                auto done = fresh("switch_end");
                while (tag() == Token::CaseStatement) {
                    const auto &test = rows[pos++];
                    currentRow = &test;
                    runtimeOffset = test.offset;
                    const bool shielded = (test.flags & 0x20u) != 0u;
                    if (!shielded && (test.arguments.size() != 1 || (test.flags & ~kBenignEditorStatementFlags)))
                        throw Incomplete{};
                    emitDebugPoint(test.offset);
                    auto pred = shielded ? string("true") : condition(test.arguments.front());
                    freeTemporaries();
                    auto yes = fresh("case_body"), no = fresh("next_case");
                    w.line("br i1 " + pred + ", label %" + yes + ", label %" + no);
                    label(yes);
                    sequence();
                    consume(Token::CaseBranchEnd);
                    w.line("br label %" + done);
                    label(no);
                }
                if (tag() == Token::DefaultSeparator) {
                    ++pos;
                    sequence();
                    consume(Token::DefaultBranchEnd);
                }
                consume(Token::SwitchEnd);
                w.line("br label %" + done);
                label(done);
                continue;
            }
            if (t != Token::LoopBegin && t != Token::IfStatement && t != Token::IfTrueStatement &&
                t != Token::CallStatement)
                return;
            const auto &row = rows[pos++];
            currentRow = &row;
            runtimeOffset = row.offset;
            if (t == Token::LoopBegin && (row.flags & 0x20u)) {
                sequence();
                consume(Token::LoopBodyEnd);
                consume(Token::LoopTail);
                continue;
            }
            if (t == Token::CallStatement && (row.flags & 0x20u))
                continue;
            if (t == Token::CallStatement && row.hasCall && row.library == 0xffff && row.firstText.empty())
                continue;
            const u16 metadataFlags = kBenignEditorStatementFlags |
                (row.library == 0xfffe && t == Token::CallStatement ? 0x8010u : 0u);
            if ((row.flags & ~metadataFlags) || !row.hasCall || (row.receiver.kind != Argument::Kind::None && row.library >= libraries.size() && row.library != 0xfffe))
                throw Incomplete{};
            const auto &args = row.arguments;
            const bool isWhileLoop = t == Token::LoopBegin && keyword(row, ReservedCode::While);
            if (!isWhileLoop)
                emitDebugPoint(row.offset, canUseLightLoopDebugPoint(row));
            if (t == Token::LoopBegin && (keyword(row, ReservedCode::While) || keyword(row, ReservedCode::DoWhile))) {
                const bool pretest = keyword(row, ReservedCode::While);
                if (args.size() != (pretest ? 1 : 0)) throw Incomplete{};
                auto test = fresh("test"), body = fresh("body"), done = fresh("done");
                w.line("br label %" + (pretest ? test : body));
                if (pretest) {
                    label(test);
                    emitDebugPoint(row.offset);
                    auto predicate = condition(args.front());
                    freeTemporaries();
                    w.line("br i1 " + predicate + ", label %" + body + ", label %" + done);
                }
                label(body);
                loops.emplace_back(test, done);
                sequence();
                loops.pop_back();
                consume(Token::LoopBodyEnd);
                if (tag() != Token::LoopTail) throw Incomplete{};
                const auto &tail = rows[pos++];
                currentRow = &tail;
                runtimeOffset = tail.offset;
                const bool tailShielded = (tail.flags & 0x20u) != 0u;
                if (!tailShielded &&
                    (!keyword(tail, pretest ? ReservedCode::WhileTail : ReservedCode::DoWhileTail) ||
                     tail.arguments.size() != (pretest ? 0u : 1u) ||
                     (tail.flags & ~kBenignEditorStatementFlags))) throw Incomplete{};
                w.line("br label %" + test);
                if (!pretest) {
                    label(test);
                    emitDebugPoint(tail.offset, tailShielded || (!tail.arguments.empty() && isPureScalarDebugArg(tail.arguments.front())));
                    if (tail.flags & 0x20u) {
                        w.line("br label %" + done);
                    } else {
                        auto predicate = condition(tail.arguments.front());
                        freeTemporaries();
                        w.line("br i1 " + predicate + ", label %" + body + ", label %" + done);
                    }
                }
                label(done);
            } else if (t == Token::LoopBegin && keyword(row, ReservedCode::For)) {
                if (args.size() != 4) throw Incomplete{};
                // With a constant zero step, the native loop assigns start once and skips the end expression.
                const bool zeroStep = semantics::FoldIntegerResult(args[2], method.name, &input) == 0;
                const bool hasCounter = args[3].kind != Argument::Kind::Empty;
                ScalarValue end{}, start{}, step{};
                if (!zeroStep) end = cast(expr(args[1]), abi::sdt_int);
                if (!zeroStep || hasCounter) start = cast(expr(args[0]), abi::sdt_int);
                if (!zeroStep) step = cast(expr(args[2]), abi::sdt_int);
                std::optional<Local> counter;
                if (hasCounter) {
                    counter = address(args[3]);
                    if (counter->type != abi::sdt_int || counter->isArray())
                        throw std::runtime_error("错误(10052): 为“变量循环首”库命令参数“循环变量”所提供变量的数据类型错误。");
                }
                freeTemporaries();
                const auto pre = block, head = fresh("for_test"), body = fresh("for_body"),
                           latch = fresh("for_step"), done = fresh("for_done"), next = "%" + fresh("next_i");
                string i;
                if (zeroStep) {
                    if (counter) w.line("store i32 " + start.ir + ", ptr " + counter->ptr + ", align 1");
                    w.line("br label %" + body);
                } else {
                    w.line("br label %" + head);
                    label(head);
                    i = w.value("phi i32 [ " + start.ir + ", %" + pre + " ], [ " + next + ", %" + latch + " ]");
                    if (counter) w.line("store i32 " + i + ", ptr " + counter->ptr + ", align 1");
                    auto down = w.value("icmp slt i32 " + step.ir + ", 0");
                    auto above = w.value("icmp sgt i32 " + i + ", " + end.ir);
                    auto below = w.value("icmp slt i32 " + i + ", " + end.ir);
                    auto exit = w.value("select i1 " + down + ", i1 " + below + ", i1 " + above);
                    w.line("br i1 " + exit + ", label %" + done + ", label %" + body);
                }
                label(body);
                loops.emplace_back(latch,done);
                sequence();
                loops.pop_back();
                consume(Token::LoopBodyEnd);
                if (tag() != Token::LoopTail || !keyword(rows[pos],ReservedCode::ForTail)) throw Incomplete{};
                const u32 tailOffset = rows[pos++].offset;
                emitDebugPoint(tailOffset, true);
                w.line("br label %" + latch);
                label(latch);
                if (!zeroStep) w.line(next + " = add i32 " + i + ", " + step.ir);
                w.line("br label %" + (zeroStep ? body : head));
                label(done);
            } else if (t == Token::LoopBegin) {
                if (!keyword(row, ReservedCode::Counter) || args.size() != 2)
                    throw Incomplete{};
                auto limit = cast(expr(args[0]), abi::sdt_int);
                const auto bound = consoleInteger(args[0]);
                if (bound && *bound < 0) throw std::runtime_error("错误(10065): 计次循环的“循环次数”参数值必须大于等于零。");
                std::optional<Local> counter;
                if (args[1].kind != Argument::Kind::Empty && bound != 0) {
                    counter = address(args[1]);
                    if (counter->type != abi::sdt_int || counter->isArray())
                        throw std::runtime_error("错误(10052): 为“计次循环首”库命令参数“已循环次数记录变量”所提供变量的数据类型错误。");
                }
                freeTemporaries();
                const string pre = block, head = fresh("loop"), body = fresh("body"), latch = fresh("next"),
                             done = fresh("done");
                const string next = "%" + fresh("count");
                if (bound == 0)
                    w.line("br i1 true, label %" + done + ", label %" + head);
                else
                    w.line("br label %" + head);
                label(head);
                auto prev = w.value("phi i32 [ 0, %" + pre + " ], [ " + next + ", %" + latch + " ]");
                w.line(next + " = add i32 " + prev + ", 1");
                if (counter) w.line("store i32 " + next + ", ptr " + counter->ptr + ", align 1");
                auto exit = w.value("icmp sgt i32 " + next + ", " + limit.ir);
                w.line("br i1 " + exit + ", label %" + done + ", label %" + body);
                label(body);
                loops.emplace_back(latch, done);
                sequence();
                loops.pop_back();
                consume(Token::LoopBodyEnd);
                if (tag() != Token::LoopTail || !keyword(rows[pos], ReservedCode::CounterTail) ||
                    !rows[pos].arguments.empty())
                    throw Incomplete{};
                const u32 tailOffset = rows[pos++].offset;
                emitDebugPoint(tailOffset, true);
                w.line("br label %" + latch);
                label(latch);
                w.line("br label %" + head);
                label(done);
            } else if (t == Token::IfStatement || t == Token::IfTrueStatement) {
                bool both = t == Token::IfStatement;
                if (!keyword(row, both ? ReservedCode::If : ReservedCode::IfTrue) || args.size() != 1)
                    throw Incomplete{};
                auto test = condition(args[0]);
                freeTemporaries();
                auto yes = fresh("then"), done = fresh("endif"), no = both ? fresh("else") : done;
                w.line("br i1 " + test + ", label %" + yes + ", label %" + no);
                label(yes);
                sequence();
                w.line("br label %" + done);
                if (both) {
                    consume(Token::ElseSeparator);
                    label(no);
                    sequence();
                    w.line("br label %" + done);
                }
                consume(both ? Token::IfBranchEnd : Token::IfTrueBranchEnd);
                consume(both ? Token::IfEnd : Token::IfTrueEnd);
                label(done);
            } else if (keyword(row, ReservedCode::Continue) || keyword(row, ReservedCode::Break)) {
                if (loops.empty() || !args.empty()) throw Incomplete{};
                w.line("br label %" + (keyword(row, ReservedCode::Break) ? loops.back().second : loops.back().first));
                label(fresh("unreachable"), false);
            } else if (keyword(row, ReservedCode::End) && args.empty()) {
                if (records.hostBoundary) throw std::runtime_error("AAR 中不能使用结束命令退出宿主进程");
                w.line("call void @krnl_MExitProcess(i32 0)");
                w.line("unreachable");
                label(fresh("after_exit"), false);
            } else if (keyword(row, ReservedCode::Return)) {
                string value = "zeroinitializer";
                if (args.size() == 1 && args[0].kind != Argument::Kind::Empty) {
                    const auto &retArg = args[0];
                    bool movedLocal = false;
                    if (retArg.kind == Argument::Kind::Variable && retArg.accessors.empty() &&
                        !units.contains(retArg.id) && !unitProperty(retArg) && !splitJsonSubscript(retArg) &&
                        !records.isSelf(retArg.id, method)) {
                        if (auto it = locals.find(retArg.id);
                            it != locals.end() && !it->second.borrowed && !it->second.isArray() &&
                            it->second.type == method.resultType &&
                            (ownedType(method.resultType) || recordType(method.resultType) || method.resultType == abi::sdt_all)) {
                            const string ty = scalarType(method.resultType);
                            value = w.value("load " + ty + ", ptr " + it->second.ptr + ", align 1");
                            w.line("store " + ty + (ty == "ptr" ? " null, ptr " : " zeroinitializer, ptr ") +
                                   it->second.ptr + ", align 1");
                            movedLocal = true;
                        }
                    }
                    if (!movedLocal)
                        value = takeOrCopyValue(implicitIntegerCast(expr(retArg), method.resultType, row.offset));
                } else if (args.size() > 1)
                    throw Incomplete{};
                emitReturn(value, args.size() == 1 && args[0].kind != Argument::Kind::Empty);
                label(fresh("after_return"), false);
            } else if (keyword(row, ReservedCode::MachineCode) && args.size() == 1) {
                if (!tryLowerFastcallMachineCodeCall(args.front()))
                    sourceFragment(args.front());
            } else if (keyword(row, ReservedCode::Await)) {
                awaitExpr(args);
            } else if (keyword(row, ReservedCode::AsyncSpawn)) {
                asyncSpawnExpr(args, true);
            } else if (keyword(row, ReservedCode::AwaitAll)) {
                awaitAllExpr(args);
            } else if (keyword(row, ReservedCode::ReturnError)) {
                emitReturnError(args);
                label(fresh("after_return_err"), false);
            } else if (keyword(row, ReservedCode::TryBegin)) {
                const string ety = errorRecordTy();
                const string errSlot = "%" + fresh("try_err");
                entry << "  " << errSlot << " = alloca " << ety << ", align " << stackAlign() << "\n";
                w.line("store " + ety + " zeroinitializer, ptr " + errSlot + ", align 1");
                tryStack.push_back(TryFrame{fresh("try_catch"), fresh("try_end"), errSlot, false});
            } else if (keyword(row, ReservedCode::TryCatch)) {
                if (tryStack.empty() || tryStack.back().inCatch) throw Incomplete{};
                w.line("br label %" + tryStack.back().endLabel);
                label(tryStack.back().catchLabel);
                if (!args.empty() && !absentArgument(args[0])) {
                    auto varSlot = address(args[0]);
                    auto varObj = w.value("load ptr, ptr " + varSlot.ptr + ", align 1");
                    emitMoveErr(varObj, tryStack.back().errSlotPtr);
                } else {
                    emitFreeErrFields(tryStack.back().errSlotPtr);
                }
                tryStack.back().inCatch = true;
            } else if (keyword(row, ReservedCode::TryEnd)) {
                if (tryStack.empty()) throw Incomplete{};
                w.line("br label %" + tryStack.back().endLabel);
                label(tryStack.back().endLabel);
                tryStack.pop_back();
            } else if (keyword(row, ReservedCode::ConcurrentBegin)) {
                if (records.hostBoundary) throw std::runtime_error("AAR 暂不支持并发任务");
                if (concurrentFrame) throw Incomplete{};
                ConcurrentFrame cf{};
                if (!args.empty() && !absentArgument(args[0])) {
                    cf.hasTimeout = true;
                    cf.timeoutIr = cast(expr(args[0]), abi::sdt_int).ir;
                }
                concurrentFrame = std::move(cf);
            } else if (keyword(row, ReservedCode::ConcurrentEnd)) {
                if (!concurrentFrame) throw Incomplete{};
                auto cf = std::move(*concurrentFrame);
                concurrentFrame.reset();
                const size_t n = cf.tasks.size();
                if (n > 0) {
                    const string idsArr = "%" + fresh("conc_ids");
                    entry << "  " << idsArr << " = alloca [" << n << " x i64], align 8\n";
                    for (size_t i = 0; i < n; ++i) {
                        auto tidVal = w.value("load i64, ptr " + cf.tasks[i].taskIdSlotPtr + ", align 8");
                        auto elem = w.value("getelementptr [" + to_string(n) + " x i64], ptr " + idsArr + ", i32 0, i32 " + to_string(i));
                        w.line("store i64 " + tidVal + ", ptr " + elem + ", align 8");
                    }
                    string joinTid;
                    if (cf.hasTimeout) {
                        joinTid = emitAsyncOpCall(12, {
                            {abi::sdt_ptr, idsArr, false},
                            {abi::sdt_int, to_string(n), false},
                            {abi::sdt_int, cf.timeoutIr, false},
                        });
                    } else {
                        joinTid = emitAsyncOpCall(9, {
                            {abi::sdt_ptr, idsArr, false},
                            {abi::sdt_int, to_string(n), false},
                        });
                    }
                    auto joinOk = awaitTaskHandle(joinTid, abi::sdt_bool, false);
                    auto releaseAllChildren = [&]() {
                        for (size_t i = 0; i < n; ++i) {
                            auto tidVal = w.value("load i64, ptr " + cf.tasks[i].taskIdSlotPtr + ", align 8");
                            (void)emitAsyncOpCall(8, {{abi::sdt_int64, tidVal, false}});
                            w.line("store i64 0, ptr " + cf.tasks[i].taskIdSlotPtr + ", align 8");
                        }
                    };
                    if (cf.hasTimeout) {
                        auto timedOut = w.value("icmp eq i32 " + joinOk.ir + ", 0");
                        const auto lblTo = fresh("conc_timeout");
                        const auto lblAfterTo = fresh("conc_no_timeout");
                        w.line("br i1 " + timedOut + ", label %" + lblTo + ", label %" + lblAfterTo);
                        label(lblTo);
                        releaseAllChildren();
                        const string ety = errorRecordTy();
                        const string errTmp = "%" + fresh("conc_to_err");
                        entry << "  " << errTmp << " = alloca " << ety << ", align " << stackAlign() << "\n";
                        w.line("store " + ety + " zeroinitializer, ptr " + errTmp + ", align 1");
                        w.line("store i32 408, ptr " + errTmp + ", align 1");
                        const string toMsgLit = makeRuntimeTextLiteral("并发执行超时");
                        auto toMsgCopy = w.value("call ptr @easy_copy(ptr " + toMsgLit + ", i1 false)");
                        auto mp = w.value("getelementptr " + ety + ", ptr " + errTmp + ", i32 0, i32 1");
                        w.line("store ptr " + toMsgCopy + ", ptr " + mp + ", align 1");
                        const string srcLit = makeRuntimeTextLiteral(methodTraceLabel());
                        auto srcCopy = w.value("call ptr @easy_copy(ptr " + srcLit + ", i1 false)");
                        auto traceCopy = w.value("call ptr @easy_copy(ptr " + srcLit + ", i1 false)");
                        auto sp = w.value("getelementptr " + ety + ", ptr " + errTmp + ", i32 0, i32 2");
                        w.line("store ptr " + srcCopy + ", ptr " + sp + ", align 1");
                        auto tp = w.value("getelementptr " + ety + ", ptr " + errTmp + ", i32 0, i32 3");
                        w.line("store ptr " + traceCopy + ", ptr " + tp + ", align 1");
                        emitPropagateOrCatchError(errTmp);
                        label(lblAfterTo);
                    }
                    // Check fallible children for errors before writing destination variables
                    for (size_t i = 0; i < n; ++i) {
                        if (!cf.tasks[i].isFallible) continue;
                        const string ety = errorRecordTy();
                        const string errTmp = "%" + fresh("conc_child_err_buf");
                        entry << "  " << errTmp << " = alloca " << ety << ", align " << stackAlign() << "\n";
                        w.line("store " + ety + " zeroinitializer, ptr " + errTmp + ", align 1");
                        auto tidVal = w.value("load i64, ptr " + cf.tasks[i].taskIdSlotPtr + ", align 8");
                        auto hasErr = emitAsyncOpCall(11, {
                            {abi::sdt_int64, tidVal, false},
                            {abi::sdt_ptr, errTmp, false},
                        });
                        auto failed = w.value("icmp ne i64 " + hasErr + ", 0");
                        const auto lblErr = fresh("conc_child_err");
                        const auto lblOk = fresh("conc_child_ok");
                        w.line("br i1 " + failed + ", label %" + lblErr + ", label %" + lblOk);
                        label(lblErr);
                        releaseAllChildren();
                        emitPropagateOrCatchError(errTmp);
                        label(lblOk);
                    }
                    // All tasks succeeded: unpack results into destinations and release all task handles
                    for (size_t i = 0; i < n; ++i) {
                        auto tidVal = w.value("load i64, ptr " + cf.tasks[i].taskIdSlotPtr + ", align 8");
                        if (cf.tasks[i].hasDst) {
                            auto isLive = w.value("icmp ne i64 " + tidVal + ", 0");
                            const auto lblStore = fresh("conc_store");
                            const auto lblSkip = fresh("conc_skip");
                            w.line("br i1 " + isLive + ", label %" + lblStore + ", label %" + lblSkip);
                            label(lblStore);
                            const string outMData = "%" + fresh("conc_out");
                            entry << "  " << outMData << " = alloca %MDATA_INF, align " << stackAlign() << "\n";
                            w.line("store %MDATA_INF zeroinitializer, ptr " + outMData + ", align 1");
                            (void)emitAsyncOpCall(4, {
                                {abi::sdt_int64, tidVal, false},
                                {abi::sdt_ptr, outMData, false},
                            });
                            auto val = loadScalarFromMData(outMData, cf.tasks[i].expectedType);
                            storeValue(cf.tasks[i].dst, implicitIntegerCast(val, cf.tasks[i].dst.type, row.offset));
                            freeTemporaries();
                            w.line("br label %" + lblSkip);
                            label(lblSkip);
                        }
                        (void)emitAsyncOpCall(8, {{abi::sdt_int64, tidVal, false}});
                        w.line("store i64 0, ptr " + cf.tasks[i].taskIdSlotPtr + ", align 8");
                    }
                }
            } else {
                (void)emitSimpleStatement(row);
            }
            // After saved-code restoration, 0xFFFF consumes the whole row without a call (native 41E34B).
            freeTemporaries();
        }
    }

    // Shared non-control-flow statement emitter used by both sequence() and
    // Architecture C (mixedNativeFrame) outlined step helpers.
    std::optional<ScalarValue> emitSimpleStatement(const Statement &row) {
        const auto &args = row.arguments;
        if ((keyword(row, ReservedCode::ExchangeVariables) || keyword(row, ReservedCode::ForceExchangeVariables)) && args.size() == 2) {
            exchange(args[0], args[1], keyword(row, ReservedCode::ForceExchangeVariables));
            return std::nullopt;
        }
        if (keyword(row, ReservedCode::Assign) && args.size() == 2) {
            if (auto p = unitProperty(args[0])) {
                writeProperty(*p, expr(args[1]));
                return std::nullopt;
            }
            if (auto split = splitJsonSubscript(args[0])) {
                jsonChainWrite(args[0], *split, args[1]);
                return std::nullopt;
            }
            if (args[0].kind == Argument::Kind::Call && args[0].accessors.empty()) {
                // 旧版易语言把顶层 `a - b = 1` 编码成 赋值(Call, rhs)，部分已编译 .ec 含此类语句；
                // 左侧无存储位置时仅按求值顺序执行两侧表达式并丢弃结果。
                (void)expr(args[0]);
                (void)expr(args[1]);
                return std::nullopt;
            }
            auto dst = address(args[0]);
            if (dst.isArray()) {
                assignArray(dst, args[1]);
                return std::nullopt;
            }
            if (concurrentFrame && isLaunchableConcurrentCall(args[1])) {
                bool childFallible = false;
                u32 expectedType = 0;
                auto tid = launchAsyncOrBlocking(args[1], childFallible, expectedType);
                const string slotPtr = "%" + fresh("conc_tid");
                entry << "  " << slotPtr << " = alloca i64, align 8\n"
                      << "  store i64 0, ptr " << slotPtr << ", align 8\n";
                w.line("store i64 " + tid.ir + ", ptr " + slotPtr + ", align 8");
                concurrentFrame->tasks.push_back(ConcurrentTask{
                    slotPtr, true, dst, expectedType, childFallible});
                return std::nullopt;
            }
            if (handlerEnc == edk::attrs::BoundaryEncoding::Utf8 && !dst.boundaryTextParam &&
                (dst.type == abi::sdt_text || dst.type == abi::sdt_bin) &&
                args[0].kind == Argument::Kind::Variable && args[0].accessors.empty() &&
                args[1].kind == Argument::Kind::Call && keyword(args[1], ReservedCode::Add) &&
                args[1].args.size() == 2 &&
                args[1].args[0].kind == Argument::Kind::Variable && args[1].args[0].accessors.empty() &&
                args[1].args[0].id == args[0].id &&
                (locals.contains(args[0].id) || args[1].args[1].kind != Argument::Kind::Call)) {
                auto rhs = cast(expr(args[1].args[1]), dst.type);
                const char *fn = dst.type == abi::sdt_bin ? "@easy_append_binary_inplace" : "@easy_append_text_inplace";
                w.line(string("call void ") + fn + "(ptr " + dst.ptr + ", ptr " + rhs.ir + ")");
                return std::nullopt;
            }
            const u32 intHint = (dst.type == abi::sdt_int || dst.type == abi::sdt_short ||
                                 dst.type == abi::sdt_byte || dst.type == abi::sdt_int64)
                                    ? dst.type
                                    : 0u;
            auto rhs = implicitIntegerCast(expr(args[1], intHint), dst.type, row.offset);
            storeValue(dst, rhs);
            if (!ownedType(dst.type) && !recordType(dst.type) && dst.type != abi::sdt_all)
                return rhs;
            return std::nullopt;
        }
        if (keyword(row, ReservedCode::AssignChain) && !args.empty()) {
            auto source = expr(args.front());
            if (ownedType(source.type) || recordType(source.type) || source.type == abi::sdt_all) {
                source.ir = takeOrCopyValue(source);
                if (recordType(source.type)) {
                    auto slot = "%" + fresh("chain_source");
                    entry << "  " << slot << " = alloca ptr, align 4\n";
                    w.line("store ptr " + source.ir + ", ptr " + slot + ", align 1");
                    recordTemporaries.push_back({source.type, slot, source.ir});
                } else if (source.type == abi::sdt_all) trackAnyTemporary(source.ir);
                else temporaries.push_back(source.ir);
            }
            for (size_t i = 1; i < args.size(); ++i) {
                if (auto p = unitProperty(args[i])) {
                    writeProperty(*p, source);
                    continue;
                }
                if (auto split = splitJsonSubscript(args[i])) {
                    jsonChainWriteScalar(args[i], *split, source);
                    continue;
                }
                auto dst = address(args[i]);
                if (dst.isArray()) throw Incomplete{};
                const bool isLast = (i + 1 == args.size());
                storeValue(dst, implicitIntegerCast(source, dst.type, row.offset), isLast);
            }
            return std::nullopt;
        }
        if (keyword(row, ReservedCode::FindFile)) return findFile(args);
        if (keyword(row, ReservedCode::Select)) return choice(args, ChoiceMode::LegacyBoolean);
        if (keyword(row, ReservedCode::Choose)) return choice(args, ChoiceMode::LegacyIndexed);
        if (keyword(row, ReservedCode::ExecuteBranch)) return choice(args, ChoiceMode::IndexedBranch);
        if (keyword(row, ReservedCode::CopyArray) && args.size() == 2) {
            auto dst = address(args[0]);
            if (!dst.isArray()) throw Incomplete{};
            assignArray(dst, args[1]);
            return std::nullopt;
        }
        if (keyword(row, ReservedCode::ResizeArray) && args.size() >= 3) {
            auto slot = address(args[0]);
            std::vector<string> bounds;
            for (size_t i = 2; i < args.size(); ++i) bounds.push_back(cast(expr(args[i]), abi::sdt_int).ir);
            const auto keep = args[1].kind == Argument::Kind::Empty ? string("false") : condition(args[1]);
            resize(slot, bounds, keep);
            return std::nullopt;
        }
        if (keyword(row, ReservedCode::DeleteMember)) {
            deleteMembers(args);
            return std::nullopt;
        }
        if (keyword(row, ReservedCode::ClearArray) && args.size() == 1) {
            resize(address(args[0]), {"0"}, "false");
            return std::nullopt;
        }
        if (keyword(row, ReservedCode::AppendMember) || keyword(row, ReservedCode::InsertMember)) {
            insertMembers(args, keyword(row, ReservedCode::InsertMember));
            return std::nullopt;
        }
        if (isStandardTypeSize(row.library, row.command)) return standardTypeSize(args);
        if (keyword(row, ReservedCode::ReadMem) && row.receiver.kind == Argument::Kind::None) return readMemIntrinsic(args);
        if (keyword(row, ReservedCode::CallSubprogram)) return callSubprogram(args);
        if (isSubprogramAddress(row.library, row.command)) return subprogramAddress(args);
        if (const auto data = pointerCommand(row.library, row.command)) return pointerIntrinsic(args, *data);
        if (row.library == 0xfffd) return dllCall(row.command, args);
        if (row.library == 0xfffe) {
            if (concurrentFrame && row.receiver.kind == Argument::Kind::None) {
                Argument callArg{};
                callArg.kind = Argument::Kind::Call;
                callArg.library = row.library;
                callArg.command = row.command;
                callArg.callFlags = row.flags;
                callArg.callOffset = row.offset;
                callArg.args = args;
                bool childFallible = false;
                u32 expectedType = 0;
                auto tid = launchAsyncOrBlocking(callArg, childFallible, expectedType);
                const string slotPtr = "%" + fresh("conc_tid");
                entry << "  " << slotPtr << " = alloca i64, align 8\n"
                      << "  store i64 0, ptr " << slotPtr << ", align 8\n";
                w.line("store i64 " + tid.ir + ", ptr " + slotPtr + ", align 8");
                concurrentFrame->tasks.push_back(ConcurrentTask{
                    slotPtr, false, Local{}, 0, childFallible});
                return std::nullopt;
            }
            return userCall(row.command, args, row.receiver.kind == Argument::Kind::None ? nullptr : &row.receiver, row.flags);
        }
        if (row.library != 0xffff) {
            if (concurrentFrame && row.library < libraries.size() && libraries[row.library] &&
                row.command < u32(libraries[row.library]->m_nCmdCount) &&
                abi::HasFlag(libraries[row.library]->m_pBeginCmdInfo[row.command].m_wState, abi::CommandState::Async)) {
                Argument callArg{};
                callArg.kind = Argument::Kind::Call;
                callArg.library = row.library;
                callArg.command = row.command;
                callArg.callFlags = row.flags;
                callArg.callOffset = row.offset;
                callArg.args = args;
                if (row.receiver.kind != Argument::Kind::None) callArg.receiver.push_back(row.receiver);
                bool childFallible = false;
                u32 expectedType = 0;
                auto tid = launchAsyncOrBlocking(callArg, childFallible, expectedType);
                const string slotPtr = "%" + fresh("conc_tid");
                entry << "  " << slotPtr << " = alloca i64, align 8\n"
                      << "  store i64 0, ptr " << slotPtr << ", align 8\n";
                w.line("store i64 " + tid.ir + ", ptr " + slotPtr + ", align 8");
                concurrentFrame->tasks.push_back(ConcurrentTask{
                    slotPtr, false, Local{}, 0, childFallible});
                return std::nullopt;
            }
            if (row.library == 0u && row.command == 581u && row.receiver.kind == Argument::Kind::None) {
                if (tryEmitWriteMemRecord(args))
                    return std::nullopt;
            }
            return sdk(row.library, row.command, args, {}, row.receiver.kind == Argument::Kind::None ? nullptr : &row.receiver);
        }
        return std::nullopt;
    }
