// ScalarMethod slice: async ops, error record lifecycle, temporary/local/arg
// cleanup frames, error propagation, and await/spawn/concurrent lowering.
    const char *requireAsyncOpSymbol() {
        if (lib.m_nCmdCount <= static_cast<int>(kAsyncRuntimeOpCmd))
            throw std::runtime_error("当前核心支持库版本过低，缺少异步协程运行时命令（需要新版 ERT）。");
        if (isDynamicLink()) return nullptr;
        if (!symbols[0])
            throw std::runtime_error("错误：核心支持库未提供用于静态链接的静态库");
        const char *sym = symbols[0][kAsyncRuntimeOpCmd];
        if (reinterpret_cast<uintptr_t>(sym) < 0x10000 || !*sym)
            throw std::runtime_error("错误：核心支持库未提供异步运行时命令(749)的静态链接符号");
        return sym;
    }

    struct AsyncArgSpec {
        u32 type = 0;       // SDT_INT, SDT_INT64, SDT_PTR (passed as ptr->uint), or 0 for raw mdata copy
        string ir;
        bool isRawMDataPtr = false;
    };

    string emitAsyncOpCall(int op, const std::vector<AsyncArgSpec> &extraArgs) {
        const char *sym = requireAsyncOpSymbol();
        const int totalCount = 1 + static_cast<int>(extraArgs.size());
        const string buf = "%" + fresh("async_args"), ret = "%" + fresh("async_ret");
        entry << "  " << buf << " = alloca [" << totalCount << " x %MDATA_INF], align " << stackAlign() << "\n"
              << "  " << ret << " = alloca %MDATA_INF, align " << stackAlign() << "\n";
        w.line("store %MDATA_INF zeroinitializer, ptr " + ret + ", align 1");
        // slot 0: op (i32)
        w.line("store %MDATA_INF zeroinitializer, ptr " + buf + ", align 1");
        w.line("store i32 " + to_string(op) + ", ptr " + buf + ", align 1");
        auto tag0 = w.value("getelementptr %MDATA_INF, ptr " + buf + ", i32 0, i32 1");
        w.line("store i32 " + to_string(static_cast<int>(abi::sdt_int)) + ", ptr " + tag0 + ", align 1");

        const char *ptrIntTy = target.is64Bit() ? "i64" : "i32";
        const u32 ptrTag = target.is64Bit() ? abi::sdt_uint64 : abi::sdt_uint32;
        for (size_t i = 0; i < extraArgs.size(); ++i) {
            const auto &ea = extraArgs[i];
            auto slotPtr = w.value("getelementptr %MDATA_INF, ptr " + buf + ", i32 " + to_string(i + 1));
            if (ea.isRawMDataPtr) {
                auto mv = w.value("load %MDATA_INF, ptr " + ea.ir + ", align 1");
                w.line("store %MDATA_INF " + mv + ", ptr " + slotPtr + ", align 1");
            } else if (ea.type == abi::sdt_ptr || ea.type == abi::sdt_sub_ptr) {
                w.line("store %MDATA_INF zeroinitializer, ptr " + slotPtr + ", align 1");
                auto iv = w.value("ptrtoint ptr " + ea.ir + " to " + ptrIntTy);
                w.line("store " + string(ptrIntTy) + " " + iv + ", ptr " + slotPtr + ", align 1");
                auto tag = w.value("getelementptr %MDATA_INF, ptr " + slotPtr + ", i32 0, i32 1");
                w.line("store i32 " + to_string(static_cast<int>(ptrTag)) + ", ptr " + tag + ", align 1");
            } else {
                storeScalarToMData(slotPtr, {ea.type, ea.ir});
            }
        }
        usedCommands.emplace(0u, kAsyncRuntimeOpCmd);
        if (isDynamicLink()) {
            w.line(std::format("call void @easy_dyn_call_lib_cmd(i32 0, i32 {}, ptr {}, i32 {}, ptr {})",
                               kAsyncRuntimeOpCmd, ret, totalCount, buf));
        } else {
            const string name = "\"" + llvmBytes(sym) + "\"";
            commands.insert(name);
            w.line("call void @" + name + "(ptr " + ret + ", i32 " + to_string(totalCount) + ", ptr " + buf + ")");
        }
        return w.value("load i64, ptr " + ret + ", align 1");
    }

    string errorRecordTy() {
        records.require(abi::kErrorInfoDataType);
        return recordName(abi::kErrorInfoDataType);
    }

    string makeRuntimeTextLiteral(std::string_view utf8) {
        const auto idx = literals.size();
        literals.emplace_back(abi::sdt_text, text::EncodeFromUtf8(utf8, input.runtimeCharset));
        return "@easy_literal_" + to_string(idx);
    }

    string methodTraceLabel() const {
        if (const auto *asmObj = model.FindAssembly(method.assembly);
            asmObj && asmObj->IsClass() && !asmObj->name.empty()) {
            return asmObj->name + "." + method.name;
        }
        return method.name;
    }

    void emitFreeErrFields(const string &errStructPtr) {
        const string ety = errorRecordTy();
        auto mp = w.value("getelementptr " + ety + ", ptr " + errStructPtr + ", i32 0, i32 1");
        auto mv = w.value("load ptr, ptr " + mp + ", align 1");
        w.line("call void @krnl_MFree(ptr " + mv + ")");
        auto sp = w.value("getelementptr " + ety + ", ptr " + errStructPtr + ", i32 0, i32 2");
        auto sv = w.value("load ptr, ptr " + sp + ", align 1");
        w.line("call void @krnl_MFree(ptr " + sv + ")");
        auto tp = w.value("getelementptr " + ety + ", ptr " + errStructPtr + ", i32 0, i32 3");
        auto tv = w.value("load ptr, ptr " + tp + ", align 1");
        w.line("call void @krnl_MFree(ptr " + tv + ")");
        w.line("store " + ety + " zeroinitializer, ptr " + errStructPtr + ", align 1");
    }

    void emitMoveErr(const string &dstErrPtr, const string &srcErrPtr) {
        const string ety = errorRecordTy();
        emitFreeErrFields(dstErrPtr);
        auto v = w.value("load " + ety + ", ptr " + srcErrPtr + ", align 1");
        w.line("store " + ety + " " + v + ", ptr " + dstErrPtr + ", align 1");
        w.line("store " + ety + " zeroinitializer, ptr " + srcErrPtr + ", align 1");
    }

    void pushTemporaryFrame() {
        auto &frame = outerTemporaries.emplace_back();
        frame.temps.swap(temporaries);
        frame.records.swap(recordTemporaries);
        frame.anys.swap(anyTemporaries);
    }
    void popTemporaryFrame() {
        auto &frame = outerTemporaries.back();
        frame.temps.swap(temporaries);
        frame.records.swap(recordTemporaries);
        frame.anys.swap(anyTemporaries);
        outerTemporaries.pop_back();
    }
    void emitReleaseArguments(size_t first) {
        // Preserve the existing order: array arguments before scalar slots.
        for (size_t i = first; i < pendingArguments.size(); ++i) {
            const auto &[type, slot, array] = pendingArguments[i];
            if (array) w.line("call void @" + recordOp("release_array", type) + "(ptr " + slot + ")");
        }
        for (size_t i = first; i < pendingArguments.size(); ++i) {
            const auto &[type, slot, array] = pendingArguments[i];
            if (array) continue;
            if (recordType(type)) w.line("call void @" + recordOp("release", type) + "(ptr " + slot + ")");
            else if (type == abi::sdt_all) w.line("call void @easy_release_any(ptr " + slot + ")");
            else w.line("call void @krnl_MFree(ptr " + w.value("load ptr, ptr " + slot + ", align 1") + ")");
        }
    }
    void emitReleaseTemps(const std::vector<string> &temps, const std::vector<RecordTemporary> &objects,
                          const std::vector<AnyTemporary> &anys) {
        for (const auto &item : anys)
            w.line("call void @easy_release_any(ptr " + item.slot + ")");
        for (const auto &item : objects)
            w.line("call void @" + recordOp("release", item.type) + "(ptr " + item.slot + ")");
        for (const auto &ptr : temps)
            w.line("call void @krnl_MFree(ptr " + ptr + ")");
    }
    void emitFreeCurrentTemporariesNoClear() {
        // Error edges bypass the normal call and branch epilogues. Keep the
        // emitter's state intact for the success edge that follows.
        emitReleaseArguments(0);
        emitReleaseTemps(temporaries, recordTemporaries, anyTemporaries);
        for (const auto &frame : outerTemporaries | std::views::reverse)
            emitReleaseTemps(frame.temps, frame.records, frame.anys);
    }

    void emitReleaseLocalsAndDirSearch() {
        emitDebugLeave();
        if (searchesDirectory) {
            auto handle = w.value("load ptr, ptr %directory_search, align 1");
            w.line("call void @_krnl_MAFindClose(ptr " + handle + ")");
        }
        for (const auto &[id, slot] : locals) {
            if (slot.borrowed) continue;
            if (slot.isArray())
                w.line("call void @" + recordOp("release_array", slot.type) + "(ptr " + slot.ptr + ")");
            else if (recordType(slot.type))
                w.line("call void @" + recordOp("release", slot.type) + "(ptr " + slot.ptr + ")");
            else if (slot.type == abi::sdt_all)
                w.line("call void @easy_release_any(ptr " + slot.ptr + ")");
            else if (ownedType(slot.type)) {
                auto p = w.value("load ptr, ptr " + slot.ptr + ", align 4");
                if (handlerEnc != edk::attrs::BoundaryEncoding::Utf8 && slot.type == abi::sdt_text) {
                    records.usedBoundaryEncoding = true;
                    w.line("call void @easy_boundary_free_text(ptr " + p + ")");
                } else {
                    w.line("call void @krnl_MFree(ptr " + p + ")");
                }
            }
        }
    }

    // A synchronous host call owns the error state. Unwind generated frames
    // normally, so each one releases only the values it owns.
    void emitHostFailureReturn() {
        emitFreeCurrentTemporariesNoClear();
        if (statementThunk) {
            w.line("store i32 0, ptr %type");
            w.line("ret i64 0");
            return;
        }
        emitReleaseLocalsAndDirSearch();
        w.line(method.resultType ? "ret " + string(userReturnType(method.resultType)) + " zeroinitializer" : "ret void");
    }

    void reportRuntimeError(u32 code, u32 offset) {
        w.line(std::format("call void @krnl_MReportError(i32 {}, i32 {}, i32 {})", code, method.id, offset));
        if (records.hostBoundary) emitHostFailureReturn();
        else w.line("unreachable");
    }

    void guardHostFailure(const string &failed) {
        auto bad = fresh("host_error"), ok = fresh("host_ok");
        w.line("br i1 " + failed + ", label %" + bad + ", label %" + ok);
        label(bad);
        emitHostFailureReturn();
        label(ok);
    }

    void guardHostCall() {
        if (!records.hostBoundary) return;
        auto pending = w.value("call i32 @krnl_HostErrorPending()");
        guardHostFailure(w.value("icmp ne i32 " + pending + ", 0"));
    }

    // Internal checks already know the outcome. Avoid a TLS lookup for every
    // array element in a loop.
    void checkedOperation(const string &call) {
        if (records.hostBoundary) guardHostFailure(w.value(call));
        else w.line(call);
    }

    void checkIndex(const string &index, const string &bound) {
        checkedOperation(std::format("call i1 @easy_check_index(i32 {}, i32 {}, i32 {}, i32 {})",
                                     index, bound, method.id, runtimeOffset));
    }

    TryFrame *activeTryBody() {
        for (auto it = tryStack.rbegin(); it != tryStack.rend(); ++it) {
            if (!it->inCatch) return &(*it);
        }
        return nullptr;
    }

    void emitPropagateOrCatchError(const string &srcErrPtr) {
        if (auto *tf = activeTryBody()) {
            emitMoveErr(tf->errSlotPtr, srcErrPtr);
            emitFreeCurrentTemporariesNoClear();
            w.line("br label %" + tf->catchLabel);
            return;
        }
        if (isAsyncMethod && isFallibleMethod) {
            const string ety = errorRecordTy();
            const string frameLit = makeRuntimeTextLiteral(methodTraceLabel());
            (void)emitAsyncOpCall(15, {
                {abi::sdt_ptr, srcErrPtr, false},
                {abi::sdt_text, frameLit, false},
            });
            auto ecode = w.value("load i32, ptr " + srcErrPtr + ", align 1");
            auto mp = w.value("getelementptr " + ety + ", ptr " + srcErrPtr + ", i32 0, i32 1");
            auto mv = w.value("load ptr, ptr " + mp + ", align 1");
            auto sp = w.value("getelementptr " + ety + ", ptr " + srcErrPtr + ", i32 0, i32 2");
            auto sv = w.value("load ptr, ptr " + sp + ", align 1");
            auto tp = w.value("getelementptr " + ety + ", ptr " + srcErrPtr + ", i32 0, i32 3");
            auto tv = w.value("load ptr, ptr " + tp + ", align 1");
            auto mNil = w.value("icmp eq ptr " + mv + ", null");
            auto mSafe = w.value("select i1 " + mNil + ", ptr @easy_empty_text, ptr " + mv);
            auto sNil = w.value("icmp eq ptr " + sv + ", null");
            auto sSafe = w.value("select i1 " + sNil + ", ptr @easy_empty_text, ptr " + sv);
            auto tNil = w.value("icmp eq ptr " + tv + ", null");
            auto tSafe = w.value("select i1 " + tNil + ", ptr @easy_empty_text, ptr " + tv);
            (void)emitAsyncOpCall(10, {
                {abi::sdt_int64, "%__task_id", false},
                {abi::sdt_int, ecode, false},
                {abi::sdt_text, mSafe, false},
                {abi::sdt_text, sSafe, false},
                {abi::sdt_text, tSafe, false},
            });
            w.line("call void @krnl_MFree(ptr " + mv + ")");
            w.line("call void @krnl_MFree(ptr " + sv + ")");
            w.line("call void @krnl_MFree(ptr " + tv + ")");
            w.line("store " + ety + " zeroinitializer, ptr " + srcErrPtr + ", align 1");
            emitFreeCurrentTemporariesNoClear();
            emitReleaseLocalsAndDirSearch();
            w.line("br label %__coro_cleanup");
            return;
        }
        if (!isAsyncMethod && isFallibleMethod) {
            const string frameLit = makeRuntimeTextLiteral(methodTraceLabel());
            (void)emitAsyncOpCall(15, {
                {abi::sdt_ptr, srcErrPtr, false},
                {abi::sdt_text, frameLit, false},
            });
            emitMoveErr("%__err_out", srcErrPtr);
            emitFreeCurrentTemporariesNoClear();
            emitReleaseLocalsAndDirSearch();
            w.line(method.resultType ? "ret " + string(userReturnType(method.resultType)) + " zeroinitializer" : "ret void");
            return;
        }
        // Uncaught error in a non-fallible sync method (defensive fallback)
        if (records.hostBoundary)
            throw std::runtime_error("AAR 中的可错误调用需要捕获错误或由 @可错误 子程序传递");
        const string frameLit = makeRuntimeTextLiteral(methodTraceLabel());
        (void)emitAsyncOpCall(15, {
            {abi::sdt_ptr, srcErrPtr, false},
            {abi::sdt_text, frameLit, false},
        });
        (void)emitAsyncOpCall(14, {{abi::sdt_ptr, srcErrPtr, false}});
        emitFreeErrFields(srcErrPtr);
        w.line("call void @krnl_MExitProcess(i32 1)");
        w.line("unreachable");
    }

    void emitReturnError(const std::vector<Argument> &args) {
        if (args.empty() || args.size() > 2) throw Incomplete{};
        const string ety = errorRecordTy();
        auto message = captureOwnedValue(cast(expr(args[0]), abi::sdt_text));
        string codeIr = "-1";
        if (args.size() == 2 && !absentArgument(args[1])) {
            auto rawCode = cast(expr(args[1]), abi::sdt_int).ir;
            auto isZero = w.value("icmp eq i32 " + rawCode + ", 0");
            codeIr = w.value("select i1 " + isZero + ", i32 -1, i32 " + rawCode);
        }
        const auto msgCopy = takeOrCopyValue(message);
        const string srcLit = makeRuntimeTextLiteral(methodTraceLabel());
        auto srcCopy = w.value("call ptr @easy_copy(ptr " + srcLit + ", i1 false)");
        auto traceCopy = w.value("call ptr @easy_copy(ptr " + srcLit + ", i1 false)");
        const string errTmp = "%" + fresh("ret_err");
        entry << "  " << errTmp << " = alloca " << ety << ", align " << stackAlign() << "\n";
        w.line("store " + ety + " zeroinitializer, ptr " + errTmp + ", align 1");
        w.line("store i32 " + codeIr + ", ptr " + errTmp + ", align 1");
        auto mp = w.value("getelementptr " + ety + ", ptr " + errTmp + ", i32 0, i32 1");
        w.line("store ptr " + msgCopy + ", ptr " + mp + ", align 1");
        auto sp = w.value("getelementptr " + ety + ", ptr " + errTmp + ", i32 0, i32 2");
        w.line("store ptr " + srcCopy + ", ptr " + sp + ", align 1");
        auto tp = w.value("getelementptr " + ety + ", ptr " + errTmp + ", i32 0, i32 3");
        w.line("store ptr " + traceCopy + ", ptr " + tp + ", align 1");
        emitPropagateOrCatchError(errTmp);
    }

    ScalarValue awaitTaskHandle(const string &taskIdIr, u32 expectedType, bool checkError = false) {
        const string outMData = "%" + fresh("await_out");
        entry << "  " << outMData << " = alloca %MDATA_INF, align " << stackAlign() << "\n";
        w.line("store %MDATA_INF zeroinitializer, ptr " + outMData + ", align 1");
        if (isAsyncMethod) {
            records.usedCoroutines = true;
            auto tok = w.value("call token @llvm.coro.save(ptr %__coro_hdl)");
            auto ready = emitAsyncOpCall(3, {
                {abi::sdt_int64, taskIdIr, false},
                {abi::sdt_ptr, "@easy_coro_resume", false},
                {abi::sdt_ptr, "%__coro_hdl", false},
                {abi::sdt_ptr, outMData, false},
            });
            auto isReady = w.value("icmp ne i64 " + ready + ", 0");
            const auto lblSusp = fresh("await_susp");
            const auto lblResumed = fresh("await_resumed");
            const auto lblDone = fresh("await_done");
            w.line("br i1 " + isReady + ", label %" + lblDone + ", label %" + lblSusp);
            label(lblSusp);
            // A suspended coroutine has no live debug frame on the scheduling thread.
            emitDebugLeave();
            auto suspRes = w.value("call i8 @llvm.coro.suspend(token " + tok + ", i1 false)");
            w.line("switch i8 " + suspRes + ", label %__coro_suspend [ i8 0, label %" + lblResumed + " i8 1, label %__coro_cleanup ]");
            label(lblResumed);
            emitDebugFrame();
            (void)emitAsyncOpCall(4, {
                {abi::sdt_int64, taskIdIr, false},
                {abi::sdt_ptr, outMData, false},
            });
            w.line("br label %" + lblDone);
            label(lblDone);
        } else {
            (void)emitAsyncOpCall(5, {
                {abi::sdt_int64, taskIdIr, false},
                {abi::sdt_ptr, outMData, false},
            });
        }
        if (checkError) {
            const string ety = errorRecordTy();
            const string errTmp = "%" + fresh("await_err_buf");
            entry << "  " << errTmp << " = alloca " << ety << ", align " << stackAlign() << "\n";
            w.line("store " + ety + " zeroinitializer, ptr " + errTmp + ", align 1");
            auto hasErr = emitAsyncOpCall(11, {
                {abi::sdt_int64, taskIdIr, false},
                {abi::sdt_ptr, errTmp, false},
            });
            auto failed = w.value("icmp ne i64 " + hasErr + ", 0");
            const auto lblErr = fresh("await_err");
            const auto lblOk = fresh("await_ok");
            w.line("br i1 " + failed + ", label %" + lblErr + ", label %" + lblOk);
            label(lblErr);
            (void)emitAsyncOpCall(8, {{abi::sdt_int64, taskIdIr, false}});
            emitPropagateOrCatchError(errTmp);
            label(lblOk);
        }
        (void)emitAsyncOpCall(8, {{abi::sdt_int64, taskIdIr, false}});
        return loadScalarFromMData(outMData, expectedType);
    }

    bool isAsyncSdkCall(const Argument &a) const {
        if (a.kind != Argument::Kind::Call || a.library >= libraries.size() || !libraries[a.library])
            return false;
        const auto &sdkLib = *libraries[a.library];
        if (a.command >= u32(sdkLib.m_nCmdCount)) return false;
        return abi::HasFlag(sdkLib.m_pBeginCmdInfo[a.command].m_wState, abi::CommandState::Async);
    }

    bool isLaunchableConcurrentCall(const Argument &a) const {
        if (a.kind != Argument::Kind::Call) return false;
        if (a.library == 0xFFFEu && a.receiver.empty()) {
            return model.FindHandler(a.command) != nullptr;
        }
        return isAsyncSdkCall(a);
    }

    ScalarValue awaitExpr(const std::vector<Argument> &args) {
        if (args.size() != 1) throw Incomplete{};
        const auto &a0 = args[0];
        if (a0.kind == Argument::Kind::Call && a0.library == 0xFFFEu) {
            if (const auto *callee = model.FindHandler(a0.command); callee && isAsyncHandler(*callee, input)) {
                const bool prev = suppressAutoAwait;
                suppressAutoAwait = true;
                auto tid = expr(a0);
                suppressAutoAwait = prev;
                return awaitTaskHandle(tid.ir, callee->resultType, isFallibleHandler(*callee, input));
            }
        }
        if (isAsyncSdkCall(a0)) {
            const auto &cmdInfo = libraries[a0.library]->m_pBeginCmdInfo[a0.command];
            const u32 realType = sdkQualified(cmdInfo.m_dtRetValType, a0.library);
            const bool prev = suppressAutoAwait;
            suppressAutoAwait = true;
            auto tid = expr(a0);
            suppressAutoAwait = prev;
            return awaitTaskHandle(tid.ir, realType, abi::HasFlag(cmdInfo.m_wState, abi::CommandState::Fallible));
        }
        auto v = expr(a0);
        if (v.type == abi::sdt_int64 || v.type == abi::sdt_int || v.type == platformInt || v.type == abi::sdt_uint64) {
            auto tid64 = cast(v, abi::sdt_int64).ir;
            return awaitTaskHandle(tid64, abi::sdt_all, false);
        }
        return v;
    }

    ScalarValue launchAsyncOrBlocking(const Argument &a0, bool &outFallible, u32 &outExpectedType) {
        if (records.hostBoundary)
            throw std::runtime_error("AAR 暂不支持启动异步或后台任务");
        outFallible = false;
        outExpectedType = 0;
        if (isAsyncSdkCall(a0)) {
            const auto &cmdInfo = libraries[a0.library]->m_pBeginCmdInfo[a0.command];
            outFallible = abi::HasFlag(cmdInfo.m_wState, abi::CommandState::Fallible);
            outExpectedType = sdkQualified(cmdInfo.m_dtRetValType, a0.library);
            const bool prev = suppressAutoAwait;
            suppressAutoAwait = true;
            auto tid = expr(a0);
            suppressAutoAwait = prev;
            return tid;
        }
        if (a0.kind == Argument::Kind::Call && a0.library == 0xFFFEu && a0.receiver.empty()) {
            const auto *callee = model.FindHandler(a0.command);
            if (!callee) throw Incomplete{};
            outFallible = isFallibleHandler(*callee, input);
            outExpectedType = callee->resultType;
            if (isAsyncHandler(*callee, input)) {
                const bool prev = suppressAutoAwait;
                suppressAutoAwait = true;
                auto tid = userCall(a0.command, a0.args, nullptr, a0.callFlags);
                suppressAutoAwait = prev;
                return tid;
            }
            // Synchronous Easy subprogram spawned onto ert blocking thread pool!
            records.requireMethod(callee->id);
            if (outFallible) records.require(abi::kErrorInfoDataType);
            const auto &formals = callee->argumentVariables;
            std::vector<ScalarValue> evalArgs;
            evalArgs.reserve(formals.size());
            std::vector<string> envFieldTys;
            envFieldTys.reserve(formals.size());
            for (size_t i = 0; i < formals.size(); ++i) {
                const auto &p = formals[i];
                if (p.flags & (2 | 8)) throw Incomplete{};
                const bool absent = i >= a0.args.size() || absentArgument(a0.args[i]);
                ScalarValue sv{};
                if (absent) {
                    if (!(p.flags & 4)) throw Incomplete{};
                    sv = {p.type, "zeroinitializer"};
                } else {
                    sv = implicitIntegerCast(expr(a0.args[i]), p.type, currentRow ? currentRow->offset : runtimeOffset);
                    if (ownedType(p.type) || recordType(p.type) || p.type == abi::sdt_all)
                        sv.ir = copyValue(sv);
                }
                evalArgs.push_back(sv);
                envFieldTys.push_back(string(scalarType(p.type)));
            }
            const string thunkName = std::format("@easy_block_thunk_{:08X}_{}", method.id, statementBodies.size());
            string envPtr = "null";
            string envStructTy = "{ i8 }";
            if (!envFieldTys.empty()) {
                envStructTy = "{ ";
                for (size_t i = 0; i < envFieldTys.size(); ++i)
                    envStructTy += (i ? ", " : "") + envFieldTys[i];
                envStructTy += " }";
                const string sz = "ptrtoint (ptr getelementptr (" + envStructTy + ", ptr null, i32 1) to i32)";
                envPtr = w.value("call ptr @krnl_MMalloc(i32 " + sz + ")");
                for (size_t i = 0; i < evalArgs.size(); ++i) {
                    auto fld = w.value("getelementptr " + envStructTy + ", ptr " + envPtr + ", i32 0, i32 " + to_string(i));
                    w.line("store " + envFieldTys[i] + " " + evalArgs[i].ir + ", ptr " + fld + ", align 1");
                }
            }
            std::ostringstream th;
            if (outFallible) {
                th << "define internal void " << thunkName << "(ptr %env, ptr %out_mdata, ptr %out_err) {\nentry:\n";
            } else {
                th << "define internal void " << thunkName << "(ptr %env, ptr %out_mdata) {\nentry:\n";
            }
            string callArgs;
            std::vector<std::pair<u32, string>> cleanupSlots;
            for (size_t i = 0; i < formals.size(); ++i) {
                const auto &p = formals[i];
                const string fty = envFieldTys[i];
                th << "  %ep" << i << " = getelementptr " << envStructTy << ", ptr %env, i32 0, i32 " << i << "\n";
                if (indirectParam(p)) {
                    if (!callArgs.empty()) callArgs += ", ";
                    callArgs += "ptr %ep" + to_string(i);
                    if (ownedType(p.type) || recordType(p.type))
                        cleanupSlots.emplace_back(p.type, "%ep" + to_string(i));
                } else {
                    th << "  %ev" << i << " = load " << fty << ", ptr %ep" << i << ", align 1\n";
                    if (!callArgs.empty()) callArgs += ", ";
                    callArgs += fty + " %ev" + to_string(i);
                }
                if (p.flags & 4) {
                    const bool present = i < a0.args.size() && !absentArgument(a0.args[i]);
                    callArgs += present ? ", i32 1" : ", i32 0";
                }
            }
            if (outFallible) {
                if (!callArgs.empty()) callArgs += ", ";
                callArgs += "ptr %out_err";
            }
            const string retTy = userReturnType(callee->resultType);
            const char *calleeCc = records.handlerCallingConvention(*callee);
            callArgs = records.decorateHandlerArgs(*callee, callArgs);
            if (callee->resultType) {
                th << "  %res = call " << calleeCc << retTy << " @" << scalarName(callee->id) << "(" << callArgs << ")\n";
                th << "  store %MDATA_INF zeroinitializer, ptr %out_mdata, align 1\n";
                if (outFallible) {
                    th << "  %tecode = load i32, ptr %out_err, align 1\n"
                       << "  %tok = icmp eq i32 %tecode, 0\n"
                       << "  br i1 %tok, label %th_store, label %th_cleanup\n"
                       << "th_store:\n";
                }
                if (callee->resultType == abi::sdt_all) {
                    th << "  call void @easy_store_any(ptr %out_mdata, %easy_any %res)\n";
                } else {
                    th << "  store " << retTy << " %res, ptr %out_mdata, align 1\n"
                       << "  %rtag = getelementptr %MDATA_INF, ptr %out_mdata, i32 0, i32 1\n"
                       << "  store i32 " << static_cast<int>(callee->resultType) << ", ptr %rtag, align 1\n";
                }
                if (outFallible) {
                    th << "  br label %th_cleanup\nth_cleanup:\n";
                }
            } else {
                th << "  call " << calleeCc << "void @" << scalarName(callee->id) << "(" << callArgs << ")\n";
                th << "  store %MDATA_INF zeroinitializer, ptr %out_mdata, align 1\n";
            }
            for (const auto &[ct, slot] : cleanupSlots) {
                if (recordType(ct)) th << "  call void @" << recordOp("release", ct) << "(ptr " << slot << ")\n";
                else th << "  call void @easy_release_string_slot(ptr " << slot << ")\n";
            }
            if (!envFieldTys.empty())
                th << "  call void @krnl_MFree(ptr %env)\n";
            th << "  ret void\n}\n";
            statementBodies.push_back(th.str());

            auto tid = emitAsyncOpCall(outFallible ? 13 : 7, {
                {abi::sdt_ptr, thunkName, false},
                {abi::sdt_ptr, envPtr, false},
            });
            return {abi::sdt_int64, tid};
        }
        auto v = expr(a0);
        return cast(v, abi::sdt_int64);
    }

    ScalarValue asyncSpawnExpr(const std::vector<Argument> &args, bool fireAndForget = false) {
        if (args.size() != 1) throw Incomplete{};
        bool fallible = false;
        u32 expectedType = 0;
        auto tid = launchAsyncOrBlocking(args[0], fallible, expectedType);
        if (fireAndForget) {
            (void)emitAsyncOpCall(8, {{abi::sdt_int64, tid.ir, false}});
            return {0, {}};
        }
        return tid;
    }

    ScalarValue awaitAllExpr(const std::vector<Argument> &args) {
        if (args.empty()) return {abi::sdt_bool, "1"};
        const string idsArr = "%" + fresh("await_all_ids");
        entry << "  " << idsArr << " = alloca [" << args.size() << " x i64], align 8\n";
        for (size_t i = 0; i < args.size(); ++i) {
            auto v = cast(expr(args[i]), abi::sdt_int64);
            auto elem = w.value("getelementptr [" + to_string(args.size()) + " x i64], ptr " + idsArr + ", i32 0, i32 " + to_string(i));
            w.line("store i64 " + v.ir + ", ptr " + elem + ", align 8");
        }
        auto joinedTid = emitAsyncOpCall(9, {
            {abi::sdt_ptr, idsArr, false},
            {abi::sdt_int, to_string(args.size()), false},
        });
        return awaitTaskHandle(joinedTid, abi::sdt_bool);
    }
