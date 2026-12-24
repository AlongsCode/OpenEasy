    // Architecture C: Real Original-e.exe EBP Frame + LLVM Outlined Step Helpers.
    // Handles Win32 x86 handlers that mix arbitrary 置入代码 (including leave; ret,
    // mov esp, ebx, EAX carryover, entry ECX/EDX fastcall, and skipped local cleanup)
    // with general Easy statements, FNE/DLL/user calls, owned locals, and full control flow.

    void rejectUnsupportedModernConstructsForMachineCode() const {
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
    std::vector<u32> computeLocalFrameOrder() const {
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

    bool canAccessDeclaredFrameWord(int offset, bool output) const {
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

    bool canLowerMovOnlyDecl(std::span<const u8> bytes) const {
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

    bool canLowerShadowDecl(std::span<const u8> bytes) const {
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

    bool canLowerFastcallPairAt(size_t rowIdx, std::span<const u8> bytes) const {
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
    bool needsMixedNativeFrame() const {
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

    std::optional<string> mixedNativeFrame(const string &params, const string &fnName = {}, bool internalLinkage = false) {
        if (!target.supportsInlineX86Asm()) return {};
        rejectUnsupportedModernConstructsForMachineCode();

        // Validate return type and local variable declarations upfront.
        (void)scalarType(method.resultType);
        for (const auto &v : method.localVariables) {
            if (v.flags) throw Incomplete{};
            (void)scalarType(v.type);
            if (v.dimensions) (void)fixedArray(v.type, v.arrayBounds, v.dimensions);
        }

        // Detect whether 寻找文件 is used anywhere in the handler.
        bool dirSearchUsed = false;
        auto checkFind = [&](const Argument &arg) {
            program::ForEachExpressionCall(arg, [&](const Argument &call) {
                dirSearchUsed |= keyword(call, ReservedCode::FindFile);
            });
        };
        for (const auto &row : rows) {
            if (row.tag == TokenByte(Token::CallStatement) && (row.flags & 0x20u)) continue;
            dirSearchUsed |= row.hasCall && keyword(row, ReservedCode::FindFile);
            checkFind(row.receiver);
            for (const auto &arg : row.arguments) checkFind(arg);
        }

        const bool isClassMethod = edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class;
        const bool rawAny = records.rawAnyParameters(method);
        const bool fpReturn = x86RegisterFloatReturn(method.resultType);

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
        std::vector<ParamSlot> paramSlots;
        u32 argCursor = isClassMethod ? 12u : 8u;
        for (const auto &a : method.argumentVariables) {
            const u32 sz = x86StackBytes(a, true);
            const bool indirect = indirectParam(a);
            const bool hasPresent = (a.flags & 4u) != 0;
            const bool rawAnyWord = rawAny && !indirect && a.type == abi::sdt_all;
            paramSlots.push_back({a.id, a.type, static_cast<int>(argCursor), sz, indirect,
                                  (a.flags & 8u) != 0, rawAnyWord, hasPresent,
                                  hasPresent ? static_cast<int>(argCursor + sz) : 0});
            argCursor += sz + (hasPresent ? 4u : 0u);
        }
        const u32 pop = argCursor - 8u;

        // Compute exact e.exe 0x419F10 first-reference local offsets.
        std::map<u32, const program::Variable *> localById;
        for (const auto &v : method.localVariables) localById.emplace(v.id, &v);
        const auto orderedLocals = computeLocalFrameOrder();
        std::map<u32, int> localOffsets;
        u32 localCursor = 0;
        for (u32 id : orderedLocals) {
            const auto &v = *localById.at(id);
            localCursor += x86StackBytes(v, false);
            localOffsets.emplace(id, -static_cast<int>(localCursor));
        }

        u32 hiddenCursor = localCursor;
        auto allocHiddenI32 = [&]() -> int {
            hiddenCursor += 4u;
            return -static_cast<int>(hiddenCursor);
        };
        const int dirSearchOffset = dirSearchUsed ? allocHiddenI32() : 0;

        bool needsInit = false;
        bool needsCleanup = dirSearchUsed;
        for (const auto &v : method.localVariables) {
            if (v.dimensions || recordType(v.type)) needsInit = true;
            if (v.dimensions || recordType(v.type) || ownedType(v.type) || v.type == abi::sdt_all)
                needsCleanup = true;
        }

        const string baseName = scalarName(method.id);
        const string labelPrefix = std::format(".L_m_{:08X}_", method.id);
        unsigned labelCounter = 0;
        auto nextLabel = [&](const char *tag) -> string {
            return labelPrefix + tag + "_" + to_string(labelCounter++);
        };
        unsigned helperCounter = 0;
        std::ostringstream helperDefs;

        std::vector<string> symbolOperands;
        auto addSymbol = [&](const string &symbol) -> string {
            auto it = std::ranges::find(symbolOperands, symbol);
            const size_t index = static_cast<size_t>(it - symbolOperands.begin());
            if (it == symbolOperands.end()) symbolOperands.push_back(symbol);
            return "${" + to_string(index) + ":c}";
        };

        config::TargetSpec helperTarget = target;
        helperTarget.debug = config::SourceDebug::Disabled;

        // Construct a clean temporary ScalarMethod bound directly to the native %__frame_ebp slots.
        auto emitHelper = [&](const string &helperSym, const string &retTypeIr, const auto &buildFn) {
            ScalarMethod h{{libraries, helperTarget}, model, method, lib, symbols,
                           literals, usedCommands, units, dllIds, staticLibraryLists,
                           externalDeclarations, input, rows, checkBounds, globals, records,
                           statementBodies, addressConstants, nullptr};
            h.handlerEnc = handlerEnc;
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
                    const bool isBoundaryTextP = (handlerEnc != edk::attrs::BoundaryEncoding::Utf8) &&
                        ps.type == abi::sdt_text && !ps.arrayParam;
                    h.locals.emplace(ps.id, Local{ps.type, 0, valName, true, {}, ps.arrayParam, isBoundaryTextP});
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
                    h.locals.emplace(ps.id, Local{ps.type, 0, anySlot, false});
                } else {
                    h.locals.emplace(ps.id, Local{ps.type, 0, slotName, ps.type != abi::sdt_all});
                }
            }
            for (const auto &v : method.localVariables) {
                const string sid = to_string(v.id);
                const string locName = "%__loc_" + sid;
                const u32 count = v.dimensions ? fixedArray(v.type, v.arrayBounds, v.dimensions).count : 0;
                h.entry << "  " << locName << " = getelementptr i8, ptr %__frame_ebp, i32 "
                        << localOffsets.at(v.id) << "\n";
                h.locals.emplace(v.id, Local{v.type, count, locName, false, v.arrayBounds});
            }
            if (dirSearchUsed) {
                h.entry << "  %directory_search = getelementptr i8, ptr %__frame_ebp, i32 "
                        << dirSearchOffset << "\n";
            }
            try {
                buildFn(h);
            } catch (const Incomplete &) {
                if (h.currentRow) currentRow = h.currentRow;
                throw;
            }
            commands.insert(h.commands.begin(), h.commands.end());
            helperDefs << "define internal x86_stdcallcc " << retTypeIr << " @" << helperSym
                       << "(ptr %__frame_ebp) noinline {\nentry:\n"
                       << h.entry.str();
            if (h.rounded)
                helperDefs << "  %rounded = alloca double, align " << stackAlign() << "\n";
            helperDefs << h.w.out.str() << "}\n";
        };

        const string initSym = baseName + "__init";
        if (needsInit) {
            emitHelper(initSym, "void", [&](ScalarMethod &h) {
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

        const string cleanupSym = baseName + "__cleanup";
        if (needsCleanup) {
            emitHelper(cleanupSym, "void", [&](ScalarMethod &h) {
                h.emitReleaseLocalsAndDirSearch();
                h.w.line("ret void");
            });
        }

        const string abiResult = userReturnType(method.resultType);
        const string retDoneLbl = nextLabel("ret_done");
        string body;
        std::vector<std::vector<u8>> asmChunks;
        std::vector<std::pair<string, string>> asmLoops; // (continueLabel, breakLabel)

        auto emitCallHelper = [&](const string &sym, bool saveEdx) {
            body += "pushl %ecx\\0A";
            if (saveEdx) body += "pushl %edx\\0A";
            body += "pushl %ebp\\0Acalll " + addSymbol("@" + sym) + "\\0A";
            if (saveEdx) body += "popl %edx\\0A";
            body += "popl %ecx\\0A";
        };

        auto emitCondHelper = [&](const Argument &condArg, const Statement &srcRow) -> string {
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
        };

        auto rowIsActiveMachineCode = [&](size_t idx) -> bool {
            if (idx >= rows.size()) return false;
            const auto &r = rows[idx];
            return r.tag == TokenByte(Token::CallStatement) && !(r.flags & 0x20u) && r.hasCall &&
                   keyword(r, ReservedCode::MachineCode);
        };
        auto nextActiveRowIndex = [&](size_t from) -> size_t {
            while (from < rows.size()) {
                const auto &r = rows[from];
                if (r.tag == TokenByte(Token::CallStatement) &&
                    ((r.flags & 0x20u) || (r.hasCall && r.library == 0xffffu && r.firstText.empty()))) {
                    ++from;
                    continue;
                }
                break;
            }
            return from;
        };

        size_t mpos = 0;
        auto mtag = [&]() -> Token {
            if (mpos >= rows.size()) throw Incomplete{};
            return static_cast<Token>(rows[mpos].tag);
        };
        auto mconsume = [&](Token expected) {
            if (mtag() != expected) throw Incomplete{};
            ++mpos;
        };

        bool prevWasAsm = false;
        std::function<void()> emitSeq = [&]() {
            while (mpos < rows.size()) {
                const auto t = mtag();
                if (t == Token::SwitchBegin) {
                    prevWasAsm = false;
                    ++mpos;
                    const string doneLbl = nextLabel("sw_end");
                    while (mtag() == Token::CaseStatement) {
                        const auto &test = rows[mpos++];
                        currentRow = &test;
                        const bool shielded = (test.flags & 0x20u) != 0u;
                        if (!shielded && (test.arguments.size() != 1 || (test.flags & ~kBenignEditorStatementFlags)))
                            throw Incomplete{};
                        const string nextLbl = nextLabel("sw_next");
                        if (!shielded) {
                            const string condSym = emitCondHelper(test.arguments.front(), test);
                            emitCallHelper(condSym, true);
                            body += "testl %eax,%eax\\0Ajz " + nextLbl + "\\0A";
                        }
                        prevWasAsm = false;
                        emitSeq();
                        mconsume(Token::CaseBranchEnd);
                        body += "jmp " + doneLbl + "\\0A" + nextLbl + ":\\0A";
                    }
                    if (mtag() == Token::DefaultSeparator) {
                        ++mpos;
                        prevWasAsm = false;
                        emitSeq();
                        mconsume(Token::DefaultBranchEnd);
                    }
                    mconsume(Token::SwitchEnd);
                    body += doneLbl + ":\\0A";
                    prevWasAsm = false;
                    continue;
                }
                if (t != Token::LoopBegin && t != Token::IfStatement &&
                    t != Token::IfTrueStatement && t != Token::CallStatement)
                    return;

                const size_t rowIdx = mpos;
                const auto &row = rows[mpos++];
                currentRow = &row;

                if (t == Token::LoopBegin && (row.flags & 0x20u)) {
                    prevWasAsm = false;
                    emitSeq();
                    mconsume(Token::LoopBodyEnd);
                    mconsume(Token::LoopTail);
                    prevWasAsm = false;
                    continue;
                }
                if (t == Token::CallStatement && (row.flags & 0x20u))
                    continue;
                if (t == Token::CallStatement && row.hasCall && row.library == 0xffffu && row.firstText.empty())
                    continue;

                const u16 metadataFlags = kBenignEditorStatementFlags |
                    ((row.library == 0xfffeu && t == Token::CallStatement) ? 0x8010u : 0u);
                if ((row.flags & ~metadataFlags) || !row.hasCall ||
                    (row.receiver.kind != Argument::Kind::None && row.library >= libraries.size() && row.library != 0xfffeu))
                    throw Incomplete{};

                const auto &args = row.arguments;

                if (t == Token::LoopBegin && (keyword(row, ReservedCode::While) || keyword(row, ReservedCode::DoWhile))) {
                    prevWasAsm = false;
                    const bool pretest = keyword(row, ReservedCode::While);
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
                    emitSeq();
                    asmLoops.pop_back();
                    mconsume(Token::LoopBodyEnd);
                    if (mtag() != Token::LoopTail) throw Incomplete{};
                    const auto &tail = rows[mpos++];
                    currentRow = &tail;
                    const bool tailShielded = (tail.flags & 0x20u) != 0u;
                    if (!tailShielded &&
                        (!keyword(tail, pretest ? ReservedCode::WhileTail : ReservedCode::DoWhileTail) ||
                         tail.arguments.size() != (pretest ? 0u : 1u) ||
                         (tail.flags & ~kBenignEditorStatementFlags)))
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
                } else if (t == Token::LoopBegin && keyword(row, ReservedCode::For)) {
                    prevWasAsm = false;
                    if (args.size() != 4) throw Incomplete{};
                    const bool zeroStep = semantics::FoldIntegerResult(args[2], method.name, &input) == 0;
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
                        std::optional<Local> counter;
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
                    emitSeq();
                    asmLoops.pop_back();
                    mconsume(Token::LoopBodyEnd);
                    if (mtag() != Token::LoopTail || !keyword(rows[mpos], ReservedCode::ForTail))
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
                } else if (t == Token::LoopBegin) {
                    prevWasAsm = false;
                    if (!keyword(row, ReservedCode::Counter) || args.size() != 2) throw Incomplete{};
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
                    emitSeq();
                    asmLoops.pop_back();
                    mconsume(Token::LoopBodyEnd);
                    if (mtag() != Token::LoopTail || !keyword(rows[mpos], ReservedCode::CounterTail) ||
                        !rows[mpos].arguments.empty())
                        throw Incomplete{};
                    ++mpos;
                    body += "jmp " + headLbl + "\\0A" + doneLbl + ":\\0A";
                    prevWasAsm = false;
                } else if (t == Token::IfStatement || t == Token::IfTrueStatement) {
                    prevWasAsm = false;
                    const bool both = t == Token::IfStatement;
                    if (!keyword(row, both ? ReservedCode::If : ReservedCode::IfTrue) || args.size() != 1)
                        throw Incomplete{};
                    const string condSym = emitCondHelper(args[0], row);
                    const string doneLbl = nextLabel("endif");
                    const string elseLbl = both ? nextLabel("else") : doneLbl;
                    emitCallHelper(condSym, true);
                    body += "testl %eax,%eax\\0Ajz " + elseLbl + "\\0A";
                    emitSeq();
                    if (both) {
                        body += "jmp " + doneLbl + "\\0A" + elseLbl + ":\\0A";
                        mconsume(Token::ElseSeparator);
                        prevWasAsm = false;
                        emitSeq();
                    }
                    mconsume(both ? Token::IfBranchEnd : Token::IfTrueBranchEnd);
                    mconsume(both ? Token::IfEnd : Token::IfTrueEnd);
                    body += doneLbl + ":\\0A";
                    prevWasAsm = false;
                } else if (keyword(row, ReservedCode::Continue) || keyword(row, ReservedCode::Break)) {
                    if (asmLoops.empty() || !args.empty()) throw Incomplete{};
                    body += "jmp " + (keyword(row, ReservedCode::Break) ? asmLoops.back().second : asmLoops.back().first) + "\\0A";
                    prevWasAsm = false;
                } else if (keyword(row, ReservedCode::MachineCode) && args.size() == 1) {
                    auto bytes = sourceBytes(args.front());
                    if (!bytes.empty()) {
                        body += ".byte " + byteDirective(bytes) + "\\0A";
                        asmChunks.push_back(std::move(bytes));
                    }
                    prevWasAsm = true;
                } else if (keyword(row, ReservedCode::Return)) {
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
                                !units.contains(retArg.id) && !h.unitProperty(retArg) &&
                                !h.splitJsonSubscript(retArg) && !records.isSelf(retArg.id, method)) {
                                if (auto it = h.locals.find(retArg.id);
                                    it != h.locals.end() && !it->second.borrowed && !it->second.isArray() &&
                                    it->second.type == method.resultType &&
                                    (ownedType(method.resultType) || recordType(method.resultType) ||
                                     method.resultType == abi::sdt_all)) {
                                    const string ty = scalarType(method.resultType);
                                    value = h.w.value("load " + ty + ", ptr " + it->second.ptr + ", align 1");
                                    h.w.line("store " + ty + (ty == "ptr" ? " null, ptr " : " zeroinitializer, ptr ") +
                                             it->second.ptr + ", align 1");
                                    movedLocal = true;
                                }
                            }
                            if (!movedLocal)
                                value = h.takeOrCopyValue(h.implicitIntegerCast(h.expr(retArg), method.resultType, row.offset));
                        }
                        h.freeTemporaries();
                        if (needsCleanup)
                            h.w.line("call x86_stdcallcc void @" + cleanupSym + "(ptr %__frame_ebp)");
                        if (!method.resultType) {
                            h.w.line("ret void");
                        } else if (fpReturn) {
                            const string bits = (value == "zeroinitializer")
                                ? string("0")
                                : h.w.value("bitcast " + string(scalarType(method.resultType)) + " " + value + " to " + abiResult);
                            h.w.line("ret " + abiResult + " " + bits);
                        } else {
                            h.w.line("ret " + string(scalarType(method.resultType)) + " " + value);
                        }
                    });
                    body += "pushl %ebp\\0Acalll " + addSymbol("@" + retSym) + "\\0Ajmp " + retDoneLbl + "\\0A";
                    prevWasAsm = false;
                } else if (keyword(row, ReservedCode::End) && args.empty()) {
                    if (records.hostBoundary) throw std::runtime_error("AAR 中不能使用结束命令退出宿主进程");
                    const string exitSym = baseName + "__exit_" + to_string(helperCounter++);
                    emitHelper(exitSym, "void", [&](ScalarMethod &h) {
                        h.w.line("call void @krnl_MExitProcess(i32 0)");
                        h.w.line("unreachable");
                    });
                    body += "pushl %ebp\\0Acalll " + addSymbol("@" + exitSym) + "\\0A";
                    prevWasAsm = false;
                } else {
                    const bool nextIsAsm = rowIsActiveMachineCode(nextActiveRowIndex(rowIdx + 1));
                    // Fast path 1: Bare 0-arg non-owned UserCall adjacent to 置入代码 -> exact 5B `calll @sym`
                    // (preserves incoming ECX/EDX, ESP, and cross-call offsets).
                    if ((prevWasAsm || nextIsAsm) && row.library == 0xfffeu &&
                        row.receiver.kind == Argument::Kind::None &&
                        std::ranges::all_of(args, [&](const Argument &a) { return absentArgument(a); })) {
                        const auto *callee = model.FindHandler(row.command);
                        if (callee && !records.classes.Find(callee->assembly) &&
                            callee->argumentVariables.empty() &&
                            !isAsyncHandler(*callee, input) && !isFallibleHandler(*callee, input) &&
                            !ownedType(callee->resultType) && !recordType(callee->resultType) &&
                            callee->resultType != abi::sdt_all) {
                            records.requireMethod(callee->id);
                            body += "calll " + addSymbol("@" + scalarName(callee->id)) + "\\0A";
                            prevWasAsm = false;
                            continue;
                        }
                    }
                    // Fast path 2: `local = 0-arg native UserCall()` right after 置入代码 (e.g. mov ecx,[ebp+8]; len = E_WCSLEN()).
                    if (prevWasAsm && keyword(row, ReservedCode::Assign) && args.size() == 2 &&
                        args[0].kind == Argument::Kind::Variable && args[0].accessors.empty() &&
                        args[1].kind == Argument::Kind::Call && args[1].library == 0xfffeu &&
                        args[1].receiver.empty() &&
                        std::ranges::all_of(args[1].args, [&](const Argument &a) { return absentArgument(a); })) {
                        const auto locIt = localOffsets.find(args[0].id);
                        const auto *callee = model.FindHandler(args[1].command);
                        if (locIt != localOffsets.end() && callee &&
                            !records.classes.Find(callee->assembly) && callee->argumentVariables.empty() &&
                            records.hasMachineCode(*callee) &&
                            !isAsyncHandler(*callee, input) && !isFallibleHandler(*callee, input)) {
                            const auto &dstVar = *localById.at(args[0].id);
                            const u32 dstT = dstVar.type;
                            const u32 retT = callee->resultType;
                            const std::string_view dstTy = scalarType(dstT);
                            const std::string_view retTy = scalarType(retT);
                            const bool wordCompatible =
                                retT != 0u && dstT != 0u &&
                                !ownedType(retT) && !recordType(retT) && !windowUnitType(retT) && retT != abi::sdt_all &&
                                !dstVar.dimensions && !ownedType(dstT) && !recordType(dstT) && !windowUnitType(dstT) && dstT != abi::sdt_all &&
                                (dstTy == "i32" || dstTy == "ptr") && (retTy == "i32" || retTy == "ptr") &&
                                (retT == dstT ||
                                 (retT == abi::sdt_sub_ptr && (dstT == abi::sdt_int || dstT == platformInt || dstT == platformUInt)) ||
                                 ((retT == platformInt || retT == platformUInt) && dstT == abi::sdt_sub_ptr) ||
                                 (dstTy == "i32" && retTy == "i32" && dstT != abi::sdt_bool && retT != abi::sdt_bool));
                            if (wordCompatible) {
                                records.requireMethod(callee->id);
                                body += "calll " + addSymbol("@" + scalarName(callee->id)) + "\\0A"
                                        "movl %eax," + to_string(locIt->second) + "(%ebp)\\0A";
                                prevWasAsm = false;
                                continue;
                            }
                        }
                    }

                    // General Easy statement outlined into @F__step_k(ptr %__frame_ebp).
                    // Returns non-owned scalar value in EAX (i32) or EDX:EAX (i64) so subsequent
                    // 置入代码 sees EAX carryover (e.g. after 堆内存申请 / _memcpy).
                    string stepRetTy = "void";
                    const string stepSym = baseName + "__step_" + to_string(helperCounter++);
                    // Emit into a temporary ScalarMethod first so we know its exact return wire type.
                    {
                        ScalarMethod h{{libraries, helperTarget}, model, method, lib, symbols,
                                       literals, usedCommands, units, dllIds, staticLibraryLists,
                                       externalDeclarations, input, rows, checkBounds, globals, records,
                                       statementBodies, addressConstants, nullptr};
                        h.handlerEnc = handlerEnc;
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
                                const bool isBoundaryTextP = (handlerEnc != edk::attrs::BoundaryEncoding::Utf8) &&
                                    ps.type == abi::sdt_text && !ps.arrayParam;
                                h.locals.emplace(ps.id, Local{ps.type, 0, valName, true, {}, ps.arrayParam, isBoundaryTextP});
                            } else if (ps.rawAnyWord) {
                                const string loName = "%__p_lo_" + sid;
                                const string anySlot = "%__p_any_" + sid;
                                const string boxName = "%__p_box_" + sid;
                                h.entry << "  " << loName << " = load i32, ptr " << slotName << ", align 1\n"
                                        << "  " << anySlot << " = alloca %easy_any, align 4\n"
                                        << "  " << boxName << " = insertvalue %easy_any zeroinitializer, i32 " << loName << ", 0\n"
                                        << "  store %easy_any " << boxName << ", ptr " << anySlot << ", align 4\n";
                                h.locals.emplace(ps.id, Local{ps.type, 0, anySlot, false});
                            } else {
                                h.locals.emplace(ps.id, Local{ps.type, 0, slotName, ps.type != abi::sdt_all});
                            }
                        }
                        for (const auto &v : method.localVariables) {
                            const string sid = to_string(v.id);
                            const string locName = "%__loc_" + sid;
                            const u32 count = v.dimensions ? fixedArray(v.type, v.arrayBounds, v.dimensions).count : 0;
                            h.entry << "  " << locName << " = getelementptr i8, ptr %__frame_ebp, i32 "
                                    << localOffsets.at(v.id) << "\n";
                            h.locals.emplace(v.id, Local{v.type, count, locName, false, v.arrayBounds});
                        }
                        if (dirSearchUsed) {
                            h.entry << "  %directory_search = getelementptr i8, ptr %__frame_ebp, i32 "
                                    << dirSearchOffset << "\n";
                        }
                        try {
                            h.currentRow = &row;
                            h.runtimeOffset = row.offset;
                            const auto res = h.emitSimpleStatement(row);
                            h.freeTemporaries();
                            if (res && res->type != 0 && !ownedType(res->type) &&
                                !recordType(res->type) && res->type != abi::sdt_all) {
                                const std::string_view sty = scalarType(res->type);
                                string wireVal = res->ir;
                                if (sty == "i8") {
                                    stepRetTy = "i32";
                                    wireVal = h.w.value("zext i8 " + wireVal + " to i32");
                                } else if (sty == "i16") {
                                    stepRetTy = "i32";
                                    const char *extOp = (res->type == abi::sdt_uint16) ? "zext i16 " : "sext i16 ";
                                    wireVal = h.w.value(string(extOp) + wireVal + " to i32");
                                } else if (sty == "i32") {
                                    stepRetTy = "i32";
                                } else if (sty == "ptr") {
                                    stepRetTy = "i32";
                                    wireVal = h.w.value("ptrtoint ptr " + wireVal + " to i32");
                                } else if (sty == "float") {
                                    stepRetTy = "i32";
                                    wireVal = h.w.value("bitcast float " + wireVal + " to i32");
                                } else if (sty == "i64") {
                                    stepRetTy = "i64";
                                } else if (sty == "double") {
                                    stepRetTy = "i64";
                                    wireVal = h.w.value("bitcast double " + wireVal + " to i64");
                                }
                                if (stepRetTy != "void")
                                    h.w.line("ret " + stepRetTy + " " + wireVal);
                                else
                                    h.w.line("ret void");
                            } else {
                                h.w.line("ret void");
                            }
                        } catch (const Incomplete &) {
                            if (h.currentRow) currentRow = h.currentRow;
                            throw;
                        }
                        commands.insert(h.commands.begin(), h.commands.end());
                        helperDefs << "define internal x86_stdcallcc " << stepRetTy << " @" << stepSym
                                   << "(ptr %__frame_ebp) noinline {\nentry:\n"
                                   << h.entry.str();
                        if (h.rounded)
                            helperDefs << "  %rounded = alloca double, align " << stackAlign() << "\n";
                        helperDefs << h.w.out.str() << "}\n";
                    }
                    emitCallHelper(stepSym, stepRetTy != "i64");
                    prevWasAsm = false;
                }
            }
        };

        emitSeq();
        if (mpos != rows.size()) throw Incomplete{};

        const auto frameMode = x86::classifyNativeFrame(
            asmChunks, pop, isClassMethod, method.IsPublic(), fpReturn);
        if (frameMode == x86::NativeFrameMode::Unsupported) return {};
        const bool directFrame = (frameMode == x86::NativeFrameMode::Direct);
        const string retInstr = pop ? "retl $$" + to_string(pop) : "retl";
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
               string("define ") + (internalLinkage ? "internal " : "") + "x86_stdcallcc " + abiResult + " @" + sym + "(" + params +
               ") noinline naked {\n  call void asm sideeffect \"" +
               frame + body + fallthroughAsm + "\", \"" + constraints +
               "~{memory}\"(" + operands + ")\n  unreachable\n}\n";
    }
