// ScalarMethod slice: inline assembly/mixed native frames, semanticBody(),
// emitHandlerBoundaryWrapper(), and write().
    const char *methodCallingConvention() const {
        return records.handlerCallingConvention(method);
    }
#include "llvm/source_assembly.inc"
#include "llvm/mixed_native_frame.inc"
    string semanticBody(const string &params, const string &fnName = {}, bool internalLinkage = false) {
        for (const auto &a : method.localVariables) {
            if (a.flags)
                throw Incomplete{};
            string type = scalarType(a.type), p;
            u32 count = 0;
            if (a.dimensions) {
                const auto array = fixedArray(a.type, a.arrayBounds, a.dimensions);
                count = array.count;
                p = w.value("alloca ptr, align 4");
                records.requireArray(a.type, a.arrayBounds);
                w.line("call void @" + records.arrayInit(a.type, a.arrayBounds) + "(ptr " + p + ")");
            } else {
                p = w.value("alloca " + type + ", align 4");
                w.line("store " + type + " zeroinitializer, ptr " + p + ", align 4");
            }
            if (recordType(a.type) && !a.dimensions) {
                records.require(a.type);
                w.line("call void @" + recordOp("new", a.type) + "(ptr " + p + ")");
            }
            emitDebugDeclare(p, a.id, a.type, a.dimensions != 0);
            locals.emplace(a.id, Local{a.type, count, p, false, a.arrayBounds});
        }
        for (const auto &jp : jsonByValParams) {
            // 值语义 JSON 形参（未标“参考”）：入口 O(1) COW 浅拷贝到本帧独立槽，
            // 避免子程序内修改（如 副本.置 / 副本["k"] ＝ v）穿透改写调用方变量。
            w.line("store ptr null, ptr " + jp.localPtr + ", align " + stackAlign());
            const auto checkSlot = fresh("json_arg_slot");
            const auto copySlot = fresh("json_arg_copy");
            const auto emptySlot = fresh("json_arg_empty");
            const auto doneSlot = fresh("json_arg_done");
            auto argNull = w.value("icmp eq ptr " + jp.argIr + ", null");
            w.line("br i1 " + argNull + ", label %" + emptySlot + ", label %" + checkSlot);
            label(checkSlot);
            auto srcObj = w.value("load ptr, ptr " + jp.argIr + ", align 1");
            auto objNull = w.value("icmp eq ptr " + srcObj + ", null");
            w.line("br i1 " + objNull + ", label %" + emptySlot + ", label %" + copySlot);
            label(copySlot);
            auto copied = w.value("call ptr @" + recordOp("copy", abi::kJsonDataType) + "(ptr " + srcObj + ")");
            w.line("store ptr " + copied + ", ptr " + jp.localPtr + ", align " + stackAlign());
            w.line("br label %" + doneSlot);
            label(emptySlot);
            w.line("call void @" + recordOp("new", abi::kJsonDataType) + "(ptr " + jp.localPtr + ")");
            w.line("br label %" + doneSlot);
            label(doneSlot);
            emitDebugDeclare(jp.localPtr, jp.id, abi::kJsonDataType, false);
        }
        for (const auto &ap : asyncByValParams) {
            w.line("store ptr null, ptr " + ap.localPtr + ", align " + stackAlign());
            const auto checkSlot = fresh("async_arg_slot");
            const auto copySlot = fresh("async_arg_copy");
            const auto emptySlot = fresh("async_arg_empty");
            const auto doneSlot = fresh("async_arg_done");
            auto argNull = w.value("icmp eq ptr " + ap.argIr + ", null");
            w.line("br i1 " + argNull + ", label %" + emptySlot + ", label %" + checkSlot);
            label(checkSlot);
            auto srcObj = w.value("load ptr, ptr " + ap.argIr + ", align 1");
            auto objNull = w.value("icmp eq ptr " + srcObj + ", null");
            w.line("br i1 " + objNull + ", label %" + emptySlot + ", label %" + copySlot);
            label(copySlot);
            if (recordType(ap.type)) {
                auto copied = w.value("call ptr @" + recordOp("copy", ap.type) + "(ptr " + srcObj + ")");
                w.line("store ptr " + copied + ", ptr " + ap.localPtr + ", align " + stackAlign());
            } else {
                auto copied = w.value("call ptr @easy_copy(ptr " + srcObj + ", i1 " + (ap.type == abi::sdt_bin ? "true)" : "false)"));
                w.line("store ptr " + copied + ", ptr " + ap.localPtr + ", align " + stackAlign());
            }
            w.line("br label %" + doneSlot);
            label(emptySlot);
            if (recordType(ap.type)) {
                w.line("call void @" + recordOp("new", ap.type) + "(ptr " + ap.localPtr + ")");
            }
            w.line("br label %" + doneSlot);
            label(doneSlot);
            emitDebugDeclare(ap.localPtr, ap.id, ap.type, false);
        }
        if (method.resultType == abi::sdt_all) {
            sourceVariant = std::ranges::any_of(rows,[&](const auto &row) {
                if (!keyword(row,ReservedCode::MachineCode) || row.arguments.size() != 1) return false;
                const auto bytes = sourceBytes(row.arguments.front());
                return bytes.size() == 5 && bytes.front() == 0xb9;
            });
            if (sourceVariant) {
                entry << "  %source_type = alloca i32, align 4\n";
                captureSourceType();
            }
        }
        auto checkFind = [&](const Argument &arg) {
            program::ForEachExpressionCall(arg,[&](const Argument &call) {
                searchesDirectory |= keyword(call,ReservedCode::FindFile);
            });
        };
        for (const auto &row : rows) {
            searchesDirectory |= row.hasCall && keyword(row,ReservedCode::FindFile);
            checkFind(row.receiver);
            for (const auto &arg : row.arguments) checkFind(arg);
        }
        if (searchesDirectory)
            entry << "  %directory_search = alloca ptr\n  store ptr null, ptr %directory_search\n";
        if (debugState)
            entry << "  %dbg_frame = alloca [" << sizeof(EasyDebugFrame) << " x i8], align 8\n";
        emitDebugFrame();
        sequence();
        if (pos != rows.size())
            throw Incomplete{};
        emitReturn("zeroinitializer");
        const string name = scalarName(method.id), result = userReturnType(method.resultType);
        std::ostringstream out;
        if (isAsyncMethod) {
            records.usedCoroutines = true;
            const char *sym = requireAsyncOpSymbol();
            usedCommands.emplace(0u, kAsyncRuntimeOpCmd);
            if (!isDynamicLink()) {
                commands.insert("\"" + llvmBytes(sym) + "\"");
            }
            // 1. Public launcher: creates krnln async task, starts LLVM presplitcoroutine, returns i64 task_id
            out << "define " << (internalLinkage ? "internal " : "") << userCallingConvention() << "i64 @" << name << "(" << params << ") {\n"
                << "entry:\n"
                << "  %l_buf = alloca [1 x %MDATA_INF], align " << stackAlign() << "\n"
                << "  %l_ret = alloca %MDATA_INF, align " << stackAlign() << "\n"
                << "  store %MDATA_INF zeroinitializer, ptr %l_buf, align 1\n"
                << "  store %MDATA_INF zeroinitializer, ptr %l_ret, align 1\n"
                << "  store i32 1, ptr %l_buf, align 1\n"
                << "  %l_tag = getelementptr %MDATA_INF, ptr %l_buf, i32 0, i32 1\n"
                << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %l_tag, align 1\n";
            if (isDynamicLink()) {
                out << "  call void @easy_dyn_call_lib_cmd(i32 0, i32 " << kAsyncRuntimeOpCmd
                    << ", ptr %l_ret, i32 1, ptr %l_buf)\n";
            } else {
                out << "  call void @\"" << llvmBytes(sym) << "\"(ptr %l_ret, i32 1, ptr %l_buf)\n";
            }
            out << "  %l_tid = load i64, ptr %l_ret, align 1\n"
                << "  %l_hdl = call ptr @" << name << ".coro(i64 %l_tid"
                << (params.empty() ? "" : ", " + params) << ")\n"
                << "  ret i64 %l_tid\n}\n";

            // 2. LLVM 22 presplitcoroutine body
            out << "define internal ptr @" << name << ".coro(i64 %__task_id"
                << (params.empty() ? "" : ", " + params) << ") presplitcoroutine {\n"
                << "entry:\n"
                << "  %__coro_id = call token @llvm.coro.id(i32 0, ptr null, ptr null, ptr null)\n";
            if (target.is64Bit()) {
                out << "  %__coro_sz64 = call i64 @llvm.coro.size.i64()\n"
                    << "  %__coro_sz = trunc i64 %__coro_sz64 to i32\n";
            } else {
                out << "  %__coro_sz = call i32 @llvm.coro.size.i32()\n";
            }
            out << "  %__coro_mem = call ptr @krnl_MMalloc(i32 %__coro_sz)\n"
                << "  %__coro_hdl = call ptr @llvm.coro.begin(token %__coro_id, ptr %__coro_mem)\n"
                << entry.str();
            if (rounded)
                out << "  %rounded = alloca double, align " << stackAlign() << "\n";
            out << w.out.str()
                << "__coro_cleanup:\n"
                << "  %__coro_fmem = call ptr @llvm.coro.free(token %__coro_id, ptr %__coro_hdl)\n"
                << "  call void @krnl_MFree(ptr %__coro_fmem)\n"
                << "  br label %__coro_suspend\n"
                << "__coro_suspend:\n"
                << "  call i1 @llvm.coro.end(ptr %__coro_hdl, i1 false, token none)\n"
                << "  ret ptr %__coro_hdl\n}\n";
            return out.str();
        }
        const string sym = fnName.empty() ? name : fnName;
        const char *cc = methodCallingConvention();
        const string decParams = records.decorateHandlerArgs(method, params);
        if (trackEventReturn) {
            // Ordinary callers keep the declared Easy signature and discard the presence flag.
            const string evCallArgs = records.decorateHandlerArgs(
                method, params + (params.empty() ? "ptr %present" : ", ptr %present"));
            out << "define " << (internalLinkage ? "internal " : "") << cc << result << " @" << sym << "(" << decParams << ") {\n"
                << "  %present = alloca i32, align 4\n"
                << "  %value = call " << cc << result << " @" << sym << ".event_body("
                << evCallArgs << ")\n  ret " << result << " %value\n}\n";
        }
        const string bodyParams = trackEventReturn
            ? records.decorateHandlerArgs(
                  method, params + (params.empty() ? "ptr %event_present" : ", ptr %event_present"))
            : decParams;
        out << "define " << ((trackEventReturn || internalLinkage) ? "internal " : "") << cc << result << " @" << sym
            << (trackEventReturn ? ".event_body" : "") << "(" << bodyParams << ")";
        if (debugState) {
            const auto [subMeta, _] = ensureHandlerSubprogram(sym);
            debugState->handlers.push_back(method.id);
            out << " #0 !dbg !" << subMeta;
        } else if (target.supportsInlineX86Asm()) {
            out << ((usedShadowFrame || callsMachineCode || records.hasMachineCode(method)) ? " #1" : " #2");
        }
        out << " {\nentry:\n" << entry.str();
        if (rounded)
            out << "  %rounded = alloca double, align " << stackAlign() << "\n";
        out << w.out.str() << "}\n";
        return out.str();
    }
    string emitHandlerBoundaryWrapper(const string &pubName, const string &innerName,
                                      const string &params, const string &result,
                                      bool isClassMethod, bool rawAny,
                                      edk::attrs::BoundaryEncoding enc,
                                      bool internalLinkage = false) {
        records.usedBoundaryEncoding = true;
        const u32 cp = boundaryEncodingCp(enc);
        const string cpStr = to_string(cp);
        const string pAlign = to_string(target.pointerBytes());
        const string cc = methodCallingConvention();

        struct CleanupItem {
            enum class Kind { TextVal, TextRef, TextArr, AnyRef, RecVal, RecRef, RecArr } kind;
            string idx;
            string arg;
            u32 type = 0;
        };
        std::vector<CleanupItem> cleanups;
        std::ostringstream allocs, pre, post;
        string callArgs = isClassMethod ? "ptr %self" : "";

        auto emitHasCheck = [&](const string &idx, const string &arg, bool isOpt, const string &presentVar) {
            if (isOpt) {
                pre << "  %w_nn_" << idx << " = icmp ne ptr " << arg << ", null\n"
                    << "  %w_pr_" << idx << " = icmp ne i32 " << presentVar << ", 0\n"
                    << "  %w_has_" << idx << " = and i1 %w_nn_" << idx << ", %w_pr_" << idx << "\n";
            } else {
                pre << "  %w_has_" << idx << " = icmp ne ptr " << arg << ", null\n";
            }
        };

        for (size_t i = 0; i < method.argumentVariables.size(); ++i) {
            const auto &a = method.argumentVariables[i];
            const string idx = to_string(i);
            const string arg = "%arg" + to_string(a.id);
            const string presentVar = "%present" + to_string(a.id);
            const bool isRef = (a.flags & 2u) != 0u;
            const bool isOpt = (a.flags & 4u) != 0u;
            const bool isArr = (a.flags & 8u) != 0u;
            if (!callArgs.empty()) callArgs += ", ";

            if (a.type == abi::sdt_text && !isArr) {
                // 2-pointer slot: [0] is the char* slot seen by native_enc/[ebp+8];
                // [1] tracks the live heap pointer owned by Easy/wrapper so conditional
                // Easy assignments + asm overwrites never leak and never double-free.
                allocs << "  %w_slot_" << idx << " = alloca [2 x ptr], align " << pAlign << "\n"
                       << "  store [2 x ptr] zeroinitializer, ptr %w_slot_" << idx << ", align " << pAlign << "\n";
                emitHasCheck(idx, arg, isOpt, presentVar);
                pre << "  br i1 %w_has_" << idx << ", label %w_enc_" << idx << ", label %w_rdy_" << idx << "\n"
                    << "w_enc_" << idx << ":\n"
                    << "  %w_u8_" << idx << " = load ptr, ptr " << arg << ", align 1\n";
                if (isRef) {
                    pre << "  %w_cap_" << idx << " = call i32 @easy_dll_text_min_cap(ptr %w_u8_" << idx << ")\n"
                        << "  %w_nat_" << idx << " = call ptr @easy_boundary_utf8_to_native(ptr %w_u8_" << idx
                        << ", i32 " << cpStr << ", i32 %w_cap_" << idx << ")\n";
                } else {
                    pre << "  %w_nat_" << idx << " = call ptr @easy_boundary_utf8_to_native(ptr %w_u8_" << idx
                        << ", i32 " << cpStr << ", i32 0)\n";
                }
                pre << "  store ptr %w_nat_" << idx << ", ptr %w_slot_" << idx << ", align " << pAlign << "\n"
                    << "  %w_tk0_" << idx << " = getelementptr ptr, ptr %w_slot_" << idx << ", i32 1\n"
                    << "  store ptr %w_nat_" << idx << ", ptr %w_tk0_" << idx << ", align " << pAlign << "\n"
                    << "  br label %w_rdy_" << idx << "\n"
                    << "w_rdy_" << idx << ":\n"
                    << "  %w_pass_" << idx << " = select i1 %w_has_" << idx << ", ptr %w_slot_" << idx << ", ptr null\n";
                callArgs += "ptr %w_pass_" + idx;
                if (isOpt) callArgs += ", i32 " + presentVar;
                cleanups.push_back({isRef ? CleanupItem::Kind::TextRef : CleanupItem::Kind::TextVal,
                                    idx, arg, a.type});
            } else if (a.type == abi::sdt_text && isArr) {
                allocs << "  %w_slot_" << idx << " = alloca ptr, align " << pAlign << "\n"
                       << "  store ptr null, ptr %w_slot_" << idx << ", align " << pAlign << "\n";
                emitHasCheck(idx, arg, isOpt, presentVar);
                pre << "  br i1 %w_has_" << idx << ", label %w_enc_" << idx << ", label %w_rdy_" << idx << "\n"
                    << "w_enc_" << idx << ":\n"
                    << "  %w_u8a_" << idx << " = load ptr, ptr " << arg << ", align 1\n"
                    << "  %w_nata_" << idx << " = call ptr @easy_boundary_text_array_transcode(ptr %w_u8a_" << idx
                    << ", i32 " << cpStr << ", i1 false)\n"
                    << "  store ptr %w_nata_" << idx << ", ptr %w_slot_" << idx << ", align " << pAlign << "\n"
                    << "  br label %w_rdy_" << idx << "\n"
                    << "w_rdy_" << idx << ":\n"
                    << "  %w_pass_" << idx << " = select i1 %w_has_" << idx << ", ptr %w_slot_" << idx << ", ptr null\n";
                callArgs += "ptr %w_pass_" + idx;
                if (isOpt) callArgs += ", i32 " + presentVar;
                cleanups.push_back({CleanupItem::Kind::TextArr, idx, arg, a.type});
            } else if (a.type == abi::sdt_all && isRef && !isArr) {
                emitHasCheck(idx, arg, isOpt, presentVar);
                pre << "  br i1 %w_has_" << idx << ", label %w_enc_" << idx << ", label %w_rdy_" << idx << "\n"
                    << "w_enc_" << idx << ":\n"
                    << "  call void @easy_boundary_any_transcode_slot(ptr " << arg << ", i32 " << cpStr << ", i1 false)\n"
                    << "  br label %w_rdy_" << idx << "\n"
                    << "w_rdy_" << idx << ":\n";
                callArgs += "ptr " + arg;
                if (isOpt) callArgs += ", i32 " + presentVar;
                cleanups.push_back({CleanupItem::Kind::AnyRef, idx, arg, a.type});
            } else if (records.recordContainsText(a.type)) {
                records.requireTranscode(a.type);
                if (!isArr && !isRef) {
                    allocs << "  %w_slot_" << idx << " = alloca ptr, align " << pAlign << "\n"
                           << "  store ptr null, ptr %w_slot_" << idx << ", align " << pAlign << "\n";
                    emitHasCheck(idx, arg, isOpt, presentVar);
                    pre << "  br i1 %w_has_" << idx << ", label %w_enc_" << idx << ", label %w_rdy_" << idx << "\n"
                        << "w_enc_" << idx << ":\n"
                        << "  %w_ro_" << idx << " = load ptr, ptr " << arg << ", align 1\n"
                        << "  %w_rc_" << idx << " = call ptr @" << recordOp("copy", a.type) << "(ptr %w_ro_" << idx << ")\n"
                        << "  call void @" << recordOp("rec_transcode", a.type) << "(ptr %w_rc_" << idx
                        << ", i32 " << cpStr << ", i1 false)\n"
                        << "  store ptr %w_rc_" << idx << ", ptr %w_slot_" << idx << ", align " << pAlign << "\n"
                        << "  br label %w_rdy_" << idx << "\n"
                        << "w_rdy_" << idx << ":\n"
                        << "  %w_pass_" << idx << " = select i1 %w_has_" << idx << ", ptr %w_slot_" << idx << ", ptr null\n";
                    callArgs += "ptr %w_pass_" + idx;
                    if (isOpt) callArgs += ", i32 " + presentVar;
                    cleanups.push_back({CleanupItem::Kind::RecVal, idx, arg, a.type});
                } else {
                    emitHasCheck(idx, arg, isOpt, presentVar);
                    pre << "  br i1 %w_has_" << idx << ", label %w_enc_" << idx << ", label %w_rdy_" << idx << "\n"
                        << "w_enc_" << idx << ":\n"
                        << "  %w_ro_" << idx << " = load ptr, ptr " << arg << ", align 1\n"
                        << "  call void @" << recordOp(isArr ? "rec_array_transcode" : "rec_transcode", a.type)
                        << "(ptr %w_ro_" << idx << ", i32 " << cpStr << ", i1 false)\n"
                        << "  br label %w_rdy_" << idx << "\n"
                        << "w_rdy_" << idx << ":\n";
                    callArgs += "ptr " + arg;
                    if (isOpt) callArgs += ", i32 " + presentVar;
                    cleanups.push_back({isArr ? CleanupItem::Kind::RecArr : CleanupItem::Kind::RecRef,
                                        idx, arg, a.type});
                }
            } else {
                const string ty = indirectParam(a)
                    ? string("ptr")
                    : (rawAny && a.type == abi::sdt_all ? string("i32") : string(scalarType(a.type)));
                callArgs += ty + " " + arg;
                if (isOpt) callArgs += ", i32 " + presentVar;
            }
        }
        if (!isAsyncMethod && isFallibleMethod) {
            if (!callArgs.empty()) callArgs += ", ";
            callArgs += "ptr %__err_out";
        }

        const bool trackRecRetAlias = records.recordContainsText(method.resultType) &&
            std::ranges::any_of(cleanups, [](const CleanupItem &c) { return c.kind == CleanupItem::Kind::RecRef; });
        if (trackRecRetAlias) {
            allocs << "  %w_ret_rec_al = alloca i1, align 1\n"
                   << "  store i1 false, ptr %w_ret_rec_al, align 1\n";
        }

        std::ostringstream retDecode, retFree;
        if (method.resultType == abi::sdt_text) {
            retDecode << "  %w_ret_u8 = call ptr @easy_boundary_native_to_utf8(ptr %w_ret, i32 " << cpStr << ")\n";
        }

        string aliasFlag = "false";
        int aliasIdx = 0;
        auto addRetAliasCheck = [&](const string &ptrIr) {
            if (method.resultType != abi::sdt_text) return;
            const string k = to_string(aliasIdx++);
            retDecode << "  %w_ral_" << k << " = icmp eq ptr %w_ret, " << ptrIr << "\n";
            if (aliasFlag == "false") {
                aliasFlag = "%w_ral_" + k;
            } else {
                const string nextFlag = "%w_ral_or_" + k;
                retDecode << "  " << nextFlag << " = or i1 " << aliasFlag << ", %w_ral_" << k << "\n";
                aliasFlag = nextFlag;
            }
        };

        for (const auto &c : cleanups) {
            const string &idx = c.idx;
            if (c.kind == CleanupItem::Kind::TextVal || c.kind == CleanupItem::Kind::TextRef) {
                retDecode << "  %w_aft_" << idx << " = load ptr, ptr %w_slot_" << idx << ", align " << pAlign << "\n"
                          << "  %w_trkp_" << idx << " = getelementptr ptr, ptr %w_slot_" << idx << ", i32 1\n"
                          << "  %w_trk_" << idx << " = load ptr, ptr %w_trkp_" << idx << ", align " << pAlign << "\n";
                addRetAliasCheck("%w_aft_" + idx);
                addRetAliasCheck("%w_trk_" + idx);
            }
            post << "  br i1 %w_has_" << idx << ", label %w_cln_" << idx << ", label %w_cln_done_" << idx << "\n"
                 << "w_cln_" << idx << ":\n";
            if (c.kind == CleanupItem::Kind::TextVal) {
                post << "  call void @easy_boundary_free_text(ptr %w_aft_" << idx << ")\n"
                     << "  %w_tnn_" << idx << " = icmp ne ptr %w_trk_" << idx << ", null\n"
                     << "  %w_diff_" << idx << " = icmp ne ptr %w_trk_" << idx << ", %w_aft_" << idx << "\n"
                     << "  %w_fneed_" << idx << " = and i1 %w_tnn_" << idx << ", %w_diff_" << idx << "\n"
                     << "  br i1 %w_fneed_" << idx << ", label %w_ftrk_" << idx << ", label %w_cln_done_" << idx << "\n"
                     << "w_ftrk_" << idx << ":\n"
                     << "  call void @easy_boundary_free_text(ptr %w_trk_" << idx << ")\n"
                     << "  br label %w_cln_done_" << idx << "\n";
            } else if (c.kind == CleanupItem::Kind::TextRef) {
                post << "  %w_nu8_" << idx << " = call ptr @easy_boundary_native_to_utf8(ptr %w_aft_" << idx << ", i32 " << cpStr << ")\n"
                     << "  %w_ou8_" << idx << " = load ptr, ptr " << c.arg << ", align 1\n"
                     << "  call void @easy_boundary_free_text(ptr %w_ou8_" << idx << ")\n"
                     << "  store ptr %w_nu8_" << idx << ", ptr " << c.arg << ", align 1\n"
                     << "  call void @easy_boundary_free_text(ptr %w_aft_" << idx << ")\n"
                     << "  %w_tnn_" << idx << " = icmp ne ptr %w_trk_" << idx << ", null\n"
                     << "  %w_diff_" << idx << " = icmp ne ptr %w_trk_" << idx << ", %w_aft_" << idx << "\n"
                     << "  %w_fneed_" << idx << " = and i1 %w_tnn_" << idx << ", %w_diff_" << idx << "\n"
                     << "  br i1 %w_fneed_" << idx << ", label %w_ftrk_" << idx << ", label %w_cln_done_" << idx << "\n"
                     << "w_ftrk_" << idx << ":\n"
                     << "  call void @easy_boundary_free_text(ptr %w_trk_" << idx << ")\n"
                     << "  br label %w_cln_done_" << idx << "\n";
            } else if (c.kind == CleanupItem::Kind::TextArr) {
                post << "  %w_afta_" << idx << " = load ptr, ptr %w_slot_" << idx << ", align " << pAlign << "\n"
                     << "  %w_nu8a_" << idx << " = call ptr @easy_boundary_text_array_transcode(ptr %w_afta_" << idx
                     << ", i32 " << cpStr << ", i1 true)\n"
                     << "  %w_ou8a_" << idx << " = load ptr, ptr " << c.arg << ", align 1\n"
                     << "  call void @easy_boundary_free_text_array(ptr %w_ou8a_" << idx << ")\n"
                     << "  store ptr %w_nu8a_" << idx << ", ptr " << c.arg << ", align 1\n"
                     << "  call void @easy_boundary_free_text_array(ptr %w_afta_" << idx << ")\n"
                     << "  br label %w_cln_done_" << idx << "\n";
            } else if (c.kind == CleanupItem::Kind::AnyRef) {
                post << "  call void @easy_boundary_any_transcode_slot(ptr " << c.arg << ", i32 " << cpStr << ", i1 true)\n"
                     << "  br label %w_cln_done_" << idx << "\n";
            } else if (c.kind == CleanupItem::Kind::RecVal) {
                post << "  call void @" << recordOp("rec_release_safe", c.type) << "(ptr %w_slot_" << idx << ")\n"
                     << "  br label %w_cln_done_" << idx << "\n";
            } else if (c.kind == CleanupItem::Kind::RecRef || c.kind == CleanupItem::Kind::RecArr) {
                post << "  %w_ra_" << idx << " = load ptr, ptr " << c.arg << ", align 1\n"
                     << "  call void @" << recordOp(c.kind == CleanupItem::Kind::RecArr ? "rec_array_transcode" : "rec_transcode", c.type)
                     << "(ptr %w_ra_" << idx << ", i32 " << cpStr << ", i1 true)\n";
                if (trackRecRetAlias && c.kind == CleanupItem::Kind::RecRef) {
                    post << "  %w_rral_" << idx << " = icmp eq ptr %w_ret, %w_ra_" << idx << "\n"
                         << "  %w_rral_prev_" << idx << " = load i1, ptr %w_ret_rec_al, align 1\n"
                         << "  %w_rral_next_" << idx << " = or i1 %w_rral_prev_" << idx << ", %w_rral_" << idx << "\n"
                         << "  store i1 %w_rral_next_" << idx << ", ptr %w_ret_rec_al, align 1\n";
                }
                post << "  br label %w_cln_done_" << idx << "\n";
            }
            post << "w_cln_done_" << idx << ":\n";
        }

        std::ostringstream wout;
        const string decWrapParams = records.decorateHandlerArgs(method, params);
        const string decWrapCallArgs = records.decorateHandlerArgs(method, callArgs);
        wout << "define " << (internalLinkage ? "internal " : "") << cc << result << " @" << pubName << "(" << decWrapParams << ") {\nentry:\n"
             << allocs.str() << pre.str()
             << (method.resultType ? "  %w_ret = call " : "  call ") << cc << result << " @" << innerName
             << "(" << decWrapCallArgs << ")\n"
             << retDecode.str()
             << post.str();
        if (method.resultType == abi::sdt_text) {
            if (aliasFlag == "false") {
                wout << "  call void @easy_boundary_free_text(ptr %w_ret)\n"
                     << "  ret ptr %w_ret_u8\n}\n";
            } else {
                wout << "  br i1 " << aliasFlag << ", label %w_ret_done, label %w_ret_free\n"
                     << "w_ret_free:\n"
                     << "  call void @easy_boundary_free_text(ptr %w_ret)\n"
                     << "  br label %w_ret_done\n"
                     << "w_ret_done:\n"
                     << "  ret ptr %w_ret_u8\n}\n";
            }
        } else if (method.resultType == abi::sdt_all) {
            wout << "  %w_ret_slot = alloca %easy_any, align 4\n"
                 << "  store %easy_any %w_ret, ptr %w_ret_slot, align 4\n"
                 << "  call void @easy_boundary_any_transcode_slot(ptr %w_ret_slot, i32 " << cpStr << ", i1 true)\n"
                 << "  %w_ret_u8 = load %easy_any, ptr %w_ret_slot, align 4\n"
                 << "  ret %easy_any %w_ret_u8\n}\n";
        } else if (records.recordContainsText(method.resultType)) {
            records.requireTranscode(method.resultType);
            if (trackRecRetAlias) {
                records.require(method.resultType);
                wout << "  %w_is_rec_al = load i1, ptr %w_ret_rec_al, align 1\n"
                     << "  br i1 %w_is_rec_al, label %w_ret_alias_copy, label %w_ret_dec\n"
                     << "w_ret_alias_copy:\n"
                     << "  %w_ret_dup = call ptr @" << recordOp("copy", method.resultType) << "(ptr %w_ret)\n"
                     << "  br label %w_ret_done\n"
                     << "w_ret_dec:\n"
                     << "  call void @" << recordOp("rec_transcode", method.resultType)
                     << "(ptr %w_ret, i32 " << cpStr << ", i1 true)\n"
                     << "  br label %w_ret_done\n"
                     << "w_ret_done:\n"
                     << "  %w_ret_final = phi ptr [ %w_ret_dup, %w_ret_alias_copy ], [ %w_ret, %w_ret_dec ]\n"
                     << "  ret ptr %w_ret_final\n}\n";
            } else {
                wout << "  call void @" << recordOp("rec_transcode", method.resultType)
                     << "(ptr %w_ret, i32 " << cpStr << ", i1 true)\n"
                     << "  ret ptr %w_ret\n}\n";
            }
        } else if (method.resultType) {
            wout << "  ret " << result << " %w_ret\n}\n";
        } else {
            wout << "  ret void\n}\n";
        }
        return wout.str();
    }
    string write(const string &exportName, bool internalAbiExport = false, bool internalMethods = false) {
        if (method.argumentCount != method.argumentVariables.size())
            throw Incomplete{};
        handlerEnc = resolveHandlerBoundaryEncoding();
        const bool native = records.hasMachineCode(method);
        if (native && target.supportsInlineX86Asm())
            rejectUnsupportedModernConstructsForMachineCode();
        isAsyncMethod = !native && isAsyncHandler(method, input);
        if (records.hostBoundary && isAsyncMethod)
            throw std::runtime_error("AAR 暂不支持异步子程序调用");
        isFallibleMethod = !native && isFallibleHandler(method, input);
        if (isAsyncMethod) records.usedCoroutines = true;
        if (isFallibleMethod) records.require(abi::kErrorInfoDataType);
        // LLVM splits @异步 bodies into entry/resume functions. Neither their
        // block labels nor their locals belong to the Win32 launcher EBP.
        // Cooperative targets keep their enter/leave hooks across suspension.
        if (isAsyncMethod) debugState = nullptr;
        if (debugState) {
            const auto [subMeta, locMeta] = ensureHandlerSubprogram(scalarName(method.id));
            w.debugLocSuffix = std::format(", !dbg !{}", locMeta);
        }
        const bool rawAny = records.rawAnyParameters(method);
        const bool isClassMethod = edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class;
        string params = isClassMethod ? "ptr %self" : "";
        u32 argStackOffset = isClassMethod ? 12u : 8u;
        if ((debugState || useRuntimeHooks()) && !native && isClassMethod) {
            records.layout(method.assembly);
            if (debugState) {
                if (target.is64Bit()) {
                    const auto selfSlot = w.value("alloca ptr, align 8");
                    w.line("store ptr %self, ptr " + selfSlot + ", align 8");
                    emitDebugDeclare(selfSlot, method.assembly, method.assembly, false, true);
                } else {
                    debugState->argVariables.push_back({method.id, method.assembly, 8u, irBytes("ptr"), 1u});
                }
            }
        }
        for (const auto &a : method.argumentVariables) {
            if ((a.dimensions && !(a.flags & 8)) || (a.flags & ~14u))
                throw Incomplete{};
            const auto arg = "%arg" + to_string(a.id);
            if (!params.empty())
                params += ", ";
            const u32 argBytes = records.x86StackBytes(a, native) + ((a.flags & 4) ? 4u : 0u);
            if (indirectParam(a)) {
                if ((debugState || useRuntimeHooks()) && !native && userRecord(a.type)) records.layout(a.type);
                params += "ptr " + arg;
                if (a.flags & 4) params += ", i32 %present" + to_string(a.id);
                if (!native && a.type == abi::kJsonDataType && !(a.flags & (2 | 8))) {
                    records.require(a.type);
                    const auto localPtr = "%" + fresh("param_json");
                    entry << "  " << localPtr << " = alloca ptr, align " << stackAlign() << "\n";
                    jsonByValParams.push_back({a.id, arg, localPtr});
                    argStackOffset += argBytes;
                    locals.emplace(a.id, Local{a.type, 0, localPtr, false, {}, false});
                    continue;
                }
                if (isAsyncMethod && !(a.flags & (2 | 8)) && (ownedType(a.type) || recordType(a.type))) {
                    if (recordType(a.type)) records.require(a.type);
                    const auto localPtr = "%" + fresh("param_async");
                    entry << "  " << localPtr << " = alloca ptr, align " << stackAlign() << "\n";
                    asyncByValParams.push_back({a.id, a.type, arg, localPtr});
                    argStackOffset += argBytes;
                    locals.emplace(a.id, Local{a.type, 0, localPtr, false, {}, false});
                    continue;
                }
                if (debugState && !native) {
                    if (target.is64Bit()) {
                        const auto dbgSlot = w.value("alloca ptr, align 8");
                        w.line("store ptr " + arg + ", ptr " + dbgSlot + ", align 8");
                        emitDebugDeclare(dbgSlot, a.id, a.type, bool(a.flags & 8), true);
                    } else {
                        debugState->argVariables.push_back({
                            method.id, a.id, argStackOffset,
                            irBytes(scalarType(a.type)), 1u});
                    }
                }
                argStackOffset += argBytes;
                const bool isBoundaryTextP = (handlerEnc != edk::attrs::BoundaryEncoding::Utf8) &&
                    a.type == abi::sdt_text && !(a.flags & 8u);
                locals.emplace(a.id, Local{a.type, 0, arg, true, {}, bool(a.flags & 8), isBoundaryTextP});
                continue;
            }
            const string type = scalarType(a.type);
            const bool word = rawAny && a.type == abi::sdt_all;
            params += (word ? "i32" : type) + " " + arg;
            if (a.flags & 4) params += ", i32 %present" + to_string(a.id);
            auto p = w.value("alloca " + type + ", align 4");
            // Untagged native ingress only supplies the low word. Never read adjacent arguments for a tag.
            auto value = word ? w.value("insertvalue %easy_any zeroinitializer, i32 " + arg + ", 0") : copyValue({a.type,arg});
            w.line("store " + type + " " + value + ", ptr " + p + ", align 4");
            if (!native)
                emitDebugDeclare(p, a.id, a.type, false);
            argStackOffset += argBytes;
            locals.emplace(a.id, Local{a.type, 0, p});
        }
        if (!isAsyncMethod && isFallibleMethod) {
            if (!params.empty()) params += ", ";
            params += "ptr %__err_out";
        }
        const auto name = scalarName(method.id);
        const string result = userReturnType(method.resultType);
        const bool wrapBoundary = (handlerEnc != edk::attrs::BoundaryEncoding::Utf8);
        const string bodyName = wrapBoundary ? (name + ".native_enc") : name;
        std::ostringstream out;
        const bool bodyInternal = wrapBoundary || internalMethods;
        auto source = native ? sourceAssembly(params, bodyName, bodyInternal) : std::nullopt;
        if (!source && native && target.supportsInlineX86Asm() && needsMixedNativeFrame())
            source = mixedNativeFrame(params, bodyName, bodyInternal);
        out << (source ? *source : semanticBody(params, bodyName, bodyInternal));
        if (wrapBoundary)
            out << emitHandlerBoundaryWrapper(name, bodyName, params, result, isClassMethod, rawAny, handlerEnc, internalMethods);
        auto emitRawOptionalAnyUnpack = [&](std::ostringstream &u, const string &pfx, u32 id,
                                            const string &arg, const string &presentVar) -> string {
            const string hi = pfx + "_hi" + to_string(id);
            const string tag = pfx + "_tag" + to_string(id);
            const string i64 = pfx + "_i64_" + to_string(id);
            const string u64 = pfx + "_u64_" + to_string(id);
            const string dbl = pfx + "_dbl_" + to_string(id);
            const string dt  = pfx + "_dt_" + to_string(id);
            const string m1  = pfx + "_m1_" + to_string(id);
            const string m2  = pfx + "_m2_" + to_string(id);
            const string is8 = pfx + "_is8_" + to_string(id);
            const string presNonZero = pfx + "_pnz_" + to_string(id);
            const string useHi = pfx + "_uhi_" + to_string(id);
            const string word1 = pfx + "_w1_" + to_string(id);
            u << "  " << hi << " = extractvalue %easy_any " << arg << ", 1\n"
              << "  " << tag << " = extractvalue %easy_any " << arg << ", 2\n"
              << "  " << i64 << " = icmp eq i32 " << tag << ", " << static_cast<i32>(abi::sdt_int64) << "\n"
              << "  " << u64 << " = icmp eq i32 " << tag << ", " << static_cast<i32>(abi::sdt_uint64) << "\n"
              << "  " << dbl << " = icmp eq i32 " << tag << ", " << static_cast<i32>(abi::sdt_double) << "\n"
              << "  " << dt  << " = icmp eq i32 " << tag << ", " << static_cast<i32>(abi::sdt_date_time) << "\n"
              << "  " << m1  << " = or i1 " << i64 << ", " << u64 << "\n"
              << "  " << m2  << " = or i1 " << dbl << ", " << dt << "\n"
              << "  " << is8 << " = or i1 " << m1 << ", " << m2 << "\n"
              << "  " << presNonZero << " = icmp ne i32 " << presentVar << ", 0\n"
              << "  " << useHi << " = and i1 " << is8 << ", " << presNonZero << "\n"
              << "  " << word1 << " = select i1 " << useHi << ", i32 " << hi << ", i32 " << presentVar << "\n";
            return word1;
        };
        const bool rawOpt8 = records.rawAnyOptional8Byte(method);
        if (rawAny && model.FindAssembly(method.assembly)->IsClass()) {
            // All overrides share the typed virtual slot; the native implementation gets one word
            // (or [lo32, hi32] for optional 8-byte scalars when rawOpt8 is active).
            string typed = "ptr %self", passed = typed;
            std::ostringstream unpack;
            for (const auto &a : method.argumentVariables) {
                auto arg = "%arg" + to_string(a.id);
                const string ty = indirectParam(a) ? "ptr" : scalarType(a.type);
                typed += ", " + ty + " " + arg;
                if (ty == "%easy_any") {
                    auto lo = "%low" + to_string(a.id);
                    unpack << "  " << lo << " = extractvalue %easy_any " << arg << ", 0\n";
                    passed += ", i32 " + lo;
                } else passed += ", " + ty + " " + arg;
                if (a.flags & 4) {
                    const auto presentVar = "%present" + to_string(a.id);
                    typed += ", i32 " + presentVar;
                    if (ty == "%easy_any" && rawOpt8) {
                        passed += ", i32 " + emitRawOptionalAnyUnpack(unpack, "%disp", a.id, arg, presentVar);
                    } else {
                        passed += ", i32 " + presentVar;
                    }
                }
            }
            out << "define internal " << userCallingConvention() << result << " @" << name << "_dispatch(" << typed << ") {\n"
                << unpack.str() << "  " << (method.resultType ? "%r = " : "") << "call " << userCallingConvention() << result
                << " @" << name << "(" << passed << ")\n  ret " << result << (method.resultType ? " %r" : "") << "\n}\n";
        }
        if (!exportName.empty() && internalAbiExport) {
            // 易包和 AAR 的调用方均遵守易语言内部 ABI，接收带原始头的字节集并负责释放返回值。
            string epkParams = isClassMethod ? "ptr %self" : "";
            string epkPassed = isClassMethod ? "ptr %self" : "";
            std::ostringstream epkUnpack;
            for (const auto &arg : method.argumentVariables) {
                if (!epkParams.empty()) epkParams += ", ";
                if (!epkPassed.empty()) epkPassed += ", ";
                const auto argName = "%arg" + to_string(arg.id);
                const string publicTy = indirectParam(arg) ? "ptr" : scalarType(arg.type);
                epkParams += publicTy + " " + argName;
                const bool isRawAnyArg = rawAny && !indirectParam(arg) && arg.type == abi::sdt_all;
                if (isRawAnyArg) {
                    const auto lo = "%epk_lo" + to_string(arg.id);
                    epkUnpack << "  " << lo << " = extractvalue %easy_any " << argName << ", 0\n";
                    epkPassed += "i32 " + lo;
                } else {
                    epkPassed += publicTy + " " + argName;
                }
                if (arg.flags & 4) {
                    const auto presentVar = "%present" + to_string(arg.id);
                    epkParams += ", i32 " + presentVar;
                    if (isRawAnyArg && rawOpt8) {
                        epkPassed += ", i32 " + emitRawOptionalAnyUnpack(epkUnpack, "%epk", arg.id, argName, presentVar);
                    } else {
                        epkPassed += ", i32 " + presentVar;
                    }
                }
            }
            if (!isAsyncMethod && isFallibleMethod) {
                if (!epkParams.empty()) epkParams += ", ";
                if (!epkPassed.empty()) epkPassed += ", ";
                epkParams += "ptr %__err_out";
                epkPassed += "ptr %__err_out";
            }
            const string epkRetTy = isAsyncMethod ? string("i64") : result;
            const bool epkHasRet = isAsyncMethod || method.resultType != 0;
            const char *exportCc = methodCallingConvention();
            const string decEpkParams = records.decorateHandlerArgs(method, epkParams);
            const string decEpkPassed = records.decorateHandlerArgs(method, epkPassed);
            out << "define " << exportCc << epkRetTy << " @\"" << llvmBytes(exportName) << "\"(" << decEpkParams << ") {\n";
            if (isDynamicLink())
                out << "  call void @easy_dyn_ensure_started()\n";
            out << epkUnpack.str()
                << (epkHasRet ? "  %result = " : "  ") << "call " << exportCc << epkRetTy << " @" << name
                << "(" << decEpkPassed << ")\n"
                << "  ret " << epkRetTy << (epkHasRet ? " %result" : "") << "\n}\n";
        } else if (!exportName.empty()) {
            const auto returnSlot = "@easy_export_result_" + to_string(method.id);
            if (ownedType(method.resultType)) out << returnSlot << " = internal global ptr null\n";
            // Public Win32 DLL exports follow C ABI (float/double in ST(0)),
            // bridging from Easy's internal Win32 x86 EAX/EDX:EAX return ABI.
            const string exportRet = scalarType(method.resultType);
            const char *exportCc = methodCallingConvention();
            const string decExportParams = records.decorateHandlerArgs(method, params);
            out << "define " << exportCc << exportRet << " @\"" << llvmBytes(exportName) << "\"(" << decExportParams << ") {\n";
            if (isDynamicLink())
                out << "  call void @easy_dyn_ensure_started()\n";
            string passed = model.FindAssembly(method.assembly)->IsClass() ? "ptr %self" : "";
            std::vector<string> textSlots;
            for (const auto &arg : method.argumentVariables) {
                if (!passed.empty()) passed += ", ";
                auto value = "%arg" + to_string(arg.id);
                if (arg.type == abi::sdt_text && !(arg.flags & 2)) {
                    auto slot = "%text" + to_string(arg.id);
                    out << "  " << slot << " = alloca ptr\n"
                        << "  %copy" << arg.id << " = call ptr @easy_copy(ptr " << value << ", i1 false)\n"
                        << "  store ptr %copy" << arg.id << ", ptr " << slot << "\n";
                    value = slot;
                    textSlots.push_back(slot);
                }
                passed += string(indirectParam(arg) ? "ptr" : rawAny && arg.type == abi::sdt_all ? "i32" : scalarType(arg.type)) + " " + value;
                if (arg.flags & 4) passed += ", i32 %present" + to_string(arg.id);
            }
            const string decPassed = records.decorateHandlerArgs(method, passed);
            out << (method.resultType ? "  %result = " : "  ") << "call " << exportCc << result << " @" << name
                << "(" << decPassed << ")\n";
            for (const auto &slot : textSlots) out << "  call void @easy_release_string_slot(ptr " << slot << ")\n";
            string value = method.resultType ? " %result" : "";
            if (x86RegisterFloatReturn(method.resultType)) {
                out << "  %fp_result = bitcast " << result << " %result to " << exportRet << "\n";
                value = " %fp_result";
            } else if (ownedType(method.resultType)) {
                out << "  call void @easy_release_string_slot(ptr " << returnSlot << ")\n"
                    << "  store ptr %result, ptr " << returnSlot << "\n";
                if (method.resultType == abi::sdt_bin) {
                    out << "  %nil = icmp eq ptr %result, null\n  %data = getelementptr i8, ptr %result, i32 8\n"
                        << "  %bytes = select i1 %nil, ptr null, ptr %data\n";
                    value = " %bytes";
                }
            }
            out << "  ret " << exportRet << value << "\n}\n";
        }
        return out.str();
    }
