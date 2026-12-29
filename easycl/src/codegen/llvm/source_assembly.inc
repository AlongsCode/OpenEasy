    std::vector<u8> sourceBytes(const Argument &arg) const {
        if (arg.kind == Argument::Kind::Constant && arg.token == TokenByte(Token::ProjectConstant) && input.resource) {
            const auto &data = input.resource->constants;
            auto it = std::ranges::find(data,arg.id,&eobjparse::sections::ResourceConstant::id);
            if (it == data.end() || it->kind == edk::ids::ResourceKind::Constant || it->rawValue.size() < 4 ||
                ReadU32At(it->rawValue,0) != it->rawValue.size() - 4) throw Incomplete{};
            return {it->rawValue.data() + 4, it->rawValue.data() + it->rawValue.size()};
        }
        if (arg.kind == Argument::Kind::ByteSet) return {arg.text.begin(), arg.text.end()};
        if (arg.token != TokenByte(Token::ArrayLiteralBegin)) throw Incomplete{};
        std::vector<u8> result;
        for (const auto &item : arg.args) {
            auto n = consoleInteger(item);
            if (!n || *n < 0 || *n > 255) throw Incomplete{};
            result.push_back(static_cast<u8>(*n));
        }
        return result;
    }
    static string byteDirective(std::span<const u8> bytes) {
        string s;
        for (auto b : bytes) {
            if (!s.empty()) s += ',';
            s += to_string(b);
        }
        return s;
    }
    // Expose only the source fragment's EBP-relative operands, in the slots
    // defined by the E ABI. The surrounding LLVM procedure keeps its normal frame.
    struct FramePlace {
        string value, address;
    };
    FramePlace frameWord(int offset, bool output) {
        auto localWord = [&](const program::Variable &v) -> FramePlace {
            auto &slot = locals.at(v.id);
            if (v.type == abi::sdt_all || slot.isArray() || scalarType(v.type) == string("ptr") || scalarType(v.type) == string("i32"))
                return {output ? string{} : w.value("load i32, ptr " + slot.ptr + ", align 1"), slot.ptr};
            throw Incomplete{};
        };
        int distance = 0;
        for (const auto &v : method.localVariables) {
            distance -= x86StackBytes(v);
            if (distance == offset) return localWord(v);
        }
        distance = 8;
        if (edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class) {
            if (distance == offset && !output) return {w.value("ptrtoint ptr %self to i32"), {}};
            distance += 4;
        }
        for (const auto &v : method.argumentVariables) {
            if (distance == offset) {
                if (!indirectParam(v)) return localWord(v);
                if (output) throw Incomplete{};
                return {w.value("ptrtoint ptr %arg" + to_string(v.id) + " to i32"), {}};
            }
            distance += x86StackBytes(v,true);
            if (v.flags & 4) {
                if (distance == offset && !output) return {"%present" + to_string(v.id), {}};
                distance += 4;
            }
        }
        throw Incomplete{};
    }
    bool canAccessFrameWord(int offset, bool output) const {
        auto canLocalWord = [&](const program::Variable &v) -> bool {
            const auto it = locals.find(v.id);
            if (it == locals.end()) return false;
            const auto &slot = it->second;
            return v.type == abi::sdt_all || slot.isArray() ||
                   scalarType(v.type) == string("ptr") || scalarType(v.type) == string("i32");
        };
        int distance = 0;
        for (const auto &v : method.localVariables) {
            distance -= x86StackBytes(v);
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
            distance += x86StackBytes(v, true);
            if (v.flags & 4) {
                if (distance == offset) return !output;
                distance += 4;
            }
        }
        return false;
    }
    // A raw Easy 置入代码 block addresses its arguments and locals through the
    // original compiler's EBP frame. LLVM gives our ordinary procedure a
    // different frame, so temporarily point EBP at a shadow frame laid out
    // with the same offsets, run the opaque bytes, and copy modified words
    // back. LLVM's integrated assembler still emits the machine code.
    bool sourceFragmentShadow(std::span<const u8> bytes) {
        x86::EbpWriteSummary ebpWrites{};
        if (!target.supportsInlineX86Asm() || !x86::isSafeLeafFragment(bytes, &ebpWrites) ||
            x86::readsUndefinedEntryRegister(bytes) || x86::isDeadFrameLoadOnly(bytes))
            return false;
        bool hasMachineCode = false;
        for (const auto& row : rows)
            if (keyword(row, ReservedCode::MachineCode)) { hasMachineCode = true; break; }
        if (!hasMachineCode) return false;
        std::vector<int> offsets;
        int low = 0, high = 0;
        auto addOffset = [&](int offset) {
            offsets.push_back(offset);
            low = (std::min)(low, offset);
            high = (std::max)(high, offset);
        };
        auto supportedWord = [&](const program::Variable& v) {
            if (v.dimensions || (v.flags & (2 | 8))) return true;
            const std::string_view ty = scalarType(v.type);
            return v.type == abi::sdt_all || v.type == abi::sdt_text || v.type == abi::sdt_bin ||
                   ty == "ptr" || ty == "i32";
        };
        int distance = 0;
        for (const auto& v : method.localVariables) {
            if (!supportedWord(v) || (!v.dimensions && v.type == abi::sdt_all)) return false;
            distance -= static_cast<int>(x86StackBytes(v));
            addOffset(distance);
        }
        distance = 8;
        if (edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class) {
            addOffset(distance);
            distance += 4;
        }
        for (const auto& v : method.argumentVariables) {
            if ((v.flags & 4) || !supportedWord(v)) return false;
            addOffset(distance);
            distance += static_cast<int>(x86StackBytes(v, true));
        }

        // Validate every slot before emitting any IR into entry/w.
        for (int offset : offsets) {
            if (!canAccessFrameWord(offset, false)) return false;
        }
        // Reject shadow lowering if the fragment writes a read-only frame slot (e.g. indirect
        // param / %self) or escapes/clobbers EBP while any read-only slot exists, so writes are
        // never silently dropped and Architecture C handles the real frame instead.
        if (ebpWrites.unknown) {
            for (int offset : offsets)
                if (!canAccessFrameWord(offset, true)) return false;
        } else {
            for (int offset : ebpWrites.offsets)
                if (!canAccessFrameWord(offset, true)) return false;
        }

        // 保证影子帧始终涵盖 [ebp+0]（调用者 EBP）与 [ebp+4]（返回地址），
        // 供 `类_取内部方法地址` 这类沿栈帧链回溯调用者参数的置入代码读取。
        high = (std::max)(high, 4);
        usedShadowFrame = true;
        const string frame = "%" + fresh("source_frame");
        entry << "  " << frame << " = alloca [" << (high - low + 4) << " x i8], align 4\n";
        auto address = [&](int offset) {
            return w.value("getelementptr i8, ptr " + frame + ", i32 " + to_string(-low + offset));
        };
        for (int offset : offsets) {
            const auto place = frameWord(offset, false);
            w.line("store i32 " + place.value + ", ptr " + address(offset) + ", align 1");
        }
        const auto bp = w.value("getelementptr i8, ptr " + frame + ", i32 " + to_string(-low));
        // 先把真实栈帧的 saved_ebp / ret_addr 抄进影子帧的 [ebp+0] / [ebp+4]，再切 EBP。
        // %esi / %edi 已入栈保护，用 %edi 暂存影子帧基址避免 $0 恰好分配到 scratch 寄存器。
        w.line("call void asm sideeffect \"pushl %esi\\0Apushl %edi\\0Apushl %ebp\\0A"
               "movl $0,%edi\\0Amovl (%ebp),%esi\\0Amovl %esi,(%edi)\\0A"
               "movl 4(%ebp),%esi\\0Amovl %esi,4(%edi)\\0Amovl %edi,%ebp\\0A.byte " +
               byteDirective(bytes) +
               "\\0Acld\\0Apopl %ebp\\0Apopl %edi\\0Apopl %esi\", \"r,~{eax},~{ebx},~{ecx},~{edx},~{dirflag},~{fpsr},~{flags},~{memory}\"(ptr " +
               bp + ")");
        for (int offset : offsets) {
            // Only local and plain by-value argument slots can be written back.
            if (!canAccessFrameWord(offset, true)) continue;
            const auto place = frameWord(offset, true);
            if (place.address.empty()) continue;
            const auto value = w.value("load i32, ptr " + address(offset) + ", align 1");
            w.line("store i32 " + value + ", ptr " + place.address + ", align 1");
        }
        return true;
    }
    // MOV-only fragments have bounded effects that can be expressed as LLVM
    // asm constraints. Keep the operand bytes verbatim, including displacements.
    bool sourceFragmentMovOnly(std::span<const u8> bytes) {
        std::set<int> reads, writes;
        unsigned defined = 0;
        int low = 0, high = 0;
        for (size_t idx = 0; idx < bytes.size();) {
            if (idx + 2 > bytes.size()) return false;
            const u8 op = bytes[idx++], modrm = bytes[idx++];
            if (op != 0x8b && op != 0x89) return false;
            unsigned reg = (modrm >> 3) & 7, base = modrm & 7;
            if (reg >= 4) return false;
            if ((modrm & 0xc7) == 0x45 && idx < bytes.size()) {
                int disp = static_cast<int8_t>(bytes[idx++]);
                if (op == 0x8b) {
                    if (!writes.contains(disp)) reads.insert(disp);
                    defined |= 1u << reg;
                } else {
                    if (!(defined & (1u << reg))) return false;
                    writes.insert(disp);
                }
                low = (std::min)(low, disp);
                high = (std::max)(high, disp);
            } else if (op == 0x8b && !(modrm & 0xc0) && base == 4 && idx < bytes.size()) {
                const unsigned sib = bytes[idx++], index = (sib >> 3) & 7, address = sib & 7;
                if (!(defined & (1u << address)) || !(defined & (1u << index))) return false;
                defined |= 1u << reg;
            } else if (op == 0x8b && !(modrm & 0xc0) && base < 4 && (defined & (1u << base))) {
                defined |= 1u << reg;
            } else {
                return false;
            }
        }
        if (writes.empty()) return false;
        // Validate every referenced displacement before emitting any IR.
        // Fall through to sourceFragmentShadow when accessing saved EBP/return address ([ebp+0]/[ebp+4])
        // or slots that the MOV-only path cannot map directly.
        for (int disp : reads)
            if (!canAccessFrameWord(disp, false)) return false;
        for (int disp : writes)
            if (!canAccessFrameWord(disp, true)) return false;
        auto frame = "%" + fresh("source_frame");
        entry << "  " << frame << " = alloca [" << high - low + 4 << " x i8], align 4\n";
        auto bp = w.value("getelementptr i8, ptr " + frame + ", i32 " + to_string(-low));
        auto address = [&](int disp) { return w.value("getelementptr i8, ptr " + bp + ", i32 " + to_string(disp)); };
        for (int disp : reads) {
            auto v = frameWord(disp, false);
            w.line("store i32 " + v.value + ", ptr " + address(disp) + ", align 1");
        }
        w.line("call void asm sideeffect \"pushl %ebp\\0Amovl $0,%ebp\\0A.byte " + byteDirective(bytes) +
               "\\0Apopl %ebp\", \"r,~{eax},~{ebx},~{ecx},~{edx},~{memory}\"(ptr " + bp + ")");
        for (int disp : writes) {
            auto place = frameWord(disp, true);
            auto value = w.value("load i32, ptr " + address(disp) + ", align 1");
            w.line("store i32 " + value + ", ptr " + place.address + ", align 1");
        }
        return true;
    }
    void sourceFragment(const Argument &literal) {
        auto bytes = sourceBytes(literal);
        if (bytes.empty()) return;
        if (std::ranges::all_of(bytes, [](u8 byte) { return byte == 0x90; })) {
            w.line("call void asm sideeffect \".byte " + byteDirective(bytes) + "\", \"\"()");
            return;
        }
        // The E variant-return ABI uses EAX/EDX for the payload and ECX for
        // the type. Keep explicitly assigned tags live across source branches.
        if (method.resultType == abi::sdt_all && bytes.size() == 5 && bytes[0] == 0xb9) {
            const auto tag = w.value("call i32 asm sideeffect \".byte " + byteDirective(bytes) + "\", \"={ecx}\"()");
            w.line("store i32 " + tag + ", ptr %source_type, align 4");
            return;
        }
        const bool fromLocal = bytes.size() == 7 && bytes[0] == 0x8b && bytes[1] == 0x45;
        const bool zero = bytes.size() == 6 && bytes[0] == 0x31 && bytes[1] == 0xc0;
        if (method.resultType == abi::sdt_all && (fromLocal || zero)) {
            const size_t op = fromLocal ? 3 : 2;
            unsigned pop = edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class ? 4 : 0;
            for (const auto &a : method.argumentVariables) {
                pop += x86StackBytes(a,true) + (a.flags & 4 ? 4 : 0);
            }
            if (bytes[op] != 0xc9 || bytes[op+1] != 0xc2 || (bytes[op+2] | bytes[op+3] << 8) != pop)
                throw Incomplete{};
            const auto value = fromLocal ? frameWord(static_cast<int8_t>(bytes[2]),false).value : string("0");
            const auto high = w.value("call i32 asm sideeffect \"\", \"={edx}\"()");
            const auto type = w.value("load i32, ptr %source_type, align 4");
            auto result = w.value("insertvalue %easy_any zeroinitializer, i32 " + value + ", 0");
            result = w.value("insertvalue %easy_any " + result + ", i32 " + high + ", 1");
            result = w.value("insertvalue %easy_any " + result + ", i32 " + type + ", 2");
            w.line("ret %easy_any " + result);
            label(fresh("after_source_ret"));
            return;
        }
        // Prefer the bounded MOV-only path before falling back to the full
        // shadow Easy EBP frame for opaque leaf 置入代码 fragments.
        if (sourceFragmentMovOnly(bytes)) return;
        if (sourceFragmentShadow(bytes)) return;
        throw Incomplete{};
    }
    // Soundly lowers the fastcall idiom:
    //   置入代码({ 0x8B, 0x4D, disp8 })  // mov ecx, [ebp+disp8]
    //   [dst =] NativeHelper()           // 0-arg native-asm callee reading ecx (e.g. E_WCSLEN)
    // as a single LLVM inline-asm call with explicit "{ecx}" input and "={eax},={ecx}"
    // outputs, eliminating UB register carryover across LLVM IR statements.
    bool tryLowerFastcallMachineCodeCall(const Argument &literal) {
        if (!target.supportsInlineX86Asm()) return false;
        std::vector<u8> bytes;
        try {
            bytes = sourceBytes(literal);
        } catch (const Incomplete &) {
            return false;
        }
        if (bytes.size() != 3u || bytes[0] != 0x8Bu || bytes[1] != 0x4Du) return false;
        const int disp = static_cast<int8_t>(bytes[2]);
        if (!canAccessFrameWord(disp, false)) return false;

        size_t nextPos = pos;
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
        if (nextRow.tag != TokenByte(Token::CallStatement) || !nextRow.hasCall ||
            (nextRow.flags & ~allowedFlags))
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
        const string retTy = scalarType(callee->resultType);
        if (isAssign) {
            if (retTy != "i32" && retTy != "ptr") return false;
        } else {
            // Do not discard %easy_any via inline asm without owned-variant cleanup;
            // float/double return in EAX/EDX:EAX on Win32 x86 and do not touch st(0).
            if (callee->resultType == abi::sdt_all)
                return false;
        }

        const auto ecxVal = frameWord(disp, false).value;
        records.requireMethod(callee->id);
        const string calleeSym = "@" + scalarName(callee->id);
        const auto pair = w.value(
            "call { i32, i32 } asm sideeffect \"calll ${3:c}\", "
            "\"={eax},={ecx},{ecx},i,~{edx},~{dirflag},~{fpsr},~{flags},~{memory}\"(i32 " +
            ecxVal + ", ptr " + calleeSym + ")");
        const bool needsOwnedTrack = ownedType(callee->resultType);
        const bool needsRecordTrack = recordType(callee->resultType);
        if (isAssign || needsOwnedTrack || needsRecordTrack) {
            const auto eaxVal = w.value("extractvalue { i32, i32 } " + pair + ", 0");
            const string typedVal = (retTy == "ptr") ? w.value("inttoptr i32 " + eaxVal + " to ptr") : eaxVal;
            if (needsOwnedTrack) temporaries.push_back(typedVal);
            if (needsRecordTrack) {
                records.require(callee->resultType);
                auto tmp = "%" + fresh("returned_record");
                entry << "  " << tmp << " = alloca ptr, align 4\n";
                w.line("store ptr " + typedVal + ", ptr " + tmp + ", align 1");
                recordTemporaries.push_back({callee->resultType, tmp, typedVal});
            }
            if (isAssign) {
                auto dst = address(nextRow.arguments[0]);
                if (dst.isArray()) throw Incomplete{};
                storeValue(dst, implicitIntegerCast({callee->resultType, typedVal}, dst.type, nextRow.offset));
            }
        }
        pos = nextPos + 1;
        return true;
    }

    // Raw x86 source can use EBP-relative arguments, repurpose ESP, and return itself.
    // Keep its frame separate from the LLVM caller's nonvolatile registers and stack,
    // except for direct-frame hidden-arg/tail-jmp/SEH helpers that require caller's frame.
    std::optional<string> sourceAssembly(const string &params, const string &fnName = {}, bool internalLinkage = false) {
        if (!target.supportsInlineX86Asm()) return {};
        const string result = scalarType(method.resultType);
        const bool fpReturn = (result == "float" || result == "double");
        if (result != "void" && result != "i32" && result != "i64" && result != "i16" &&
            result != "i8" && result != "ptr" && !fpReturn)
            return {};
        std::map<u32,string> slots;
        unsigned localBytes = 0;
        for (const auto &v : method.localVariables) {
            if (v.flags || v.dimensions || v.type != abi::sdt_int) return {};
        }
        for (u32 locId : computeLocalFrameOrder()) {
            localBytes += 4;
            slots.emplace(locId,"-" + to_string(localBytes) + "(%ebp)");
        }
        const bool isClassMethod = edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class;
        unsigned pop = isClassMethod ? 4 : 0;
        std::map<u32, unsigned> binaryParams;
        for (const auto &v : method.argumentVariables) {
            if (v.type == abi::sdt_bin && indirectParam(v) && !v.flags && !v.dimensions)
                binaryParams.emplace(v.id, pop + 8);
            if (!indirectParam(v) && v.type == abi::sdt_int)
                slots.emplace(v.id,to_string(pop + 8) + "(%ebp)");
            pop += x86StackBytes(v,true) + (v.flags & 4 ? 4 : 0);
        }
        std::vector<string> symbolOperands;
        auto addSymbol = [&](const string &symbol) -> string {
            auto it = std::ranges::find(symbolOperands, symbol);
            size_t index = it - symbolOperands.begin();
            if (it == symbolOperands.end()) symbolOperands.push_back(symbol);
            return "${" + to_string(index) + ":c}";
        };
        auto address = [&](const Argument &a) -> string {
            if (a.kind != Argument::Kind::Variable || !a.accessors.empty()) return {};
            if (auto it = slots.find(a.id); it != slots.end()) return it->second;
            auto g = globals.find(a.id);
            if (g == globals.end() || g->second.isArray() || g->second.type != abi::sdt_int) return {};
            return addSymbol(g->second.ptr);
        };
        auto emitStructFieldLoad = [&](const Argument &a, const string &dst, string &outAsm) -> bool {
            if (a.kind != Argument::Kind::Variable || a.accessors.size() != 1 ||
                a.accessors[0].kind != Argument::Kind::Member)
                return false;
            auto g = globals.find(a.id);
            if (g == globals.end() || g->second.isArray() || !recordType(g->second.type)) return false;
            records.require(g->second.type);
            const auto &[fields, header] = records.layout(g->second.type);
            const u32 memberId = a.accessors[0].id;
            auto it = std::ranges::find(fields, memberId, &program::Variable::id);
            if (it == fields.end() && input.savedNames) {
                const auto &names = input.savedNames->savedNames;
                auto saved = std::ranges::find(names, memberId, &eobjparse::sections::SavedNameEntry::id);
                if (saved != names.end() && !saved->name.empty()) {
                    auto sameName = [](std::string_view lhs, std::string_view rhs) {
                        if (lhs.size() != rhs.size()) return false;
                        for (size_t k = 0; k < lhs.size(); ++k) {
                            auto ca = static_cast<unsigned char>(lhs[k]);
                            auto cb = static_cast<unsigned char>(rhs[k]);
                            if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
                            if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
                            if (ca != cb) return false;
                        }
                        return true;
                    };
                    it = std::ranges::find_if(fields, [&](const auto &f) { return sameName(f.name, saved->name); });
                }
            }
            if (it == fields.end() || it->dimensions) return false;
            const std::string_view sty = scalarType(it->type);
            if (sty != "i32" && sty != "ptr" && sty != "i16") return false;
            u32 byteOffset = static_cast<u32>(header) * 4u;
            for (auto cur = fields.begin(); cur != it; ++cur)
                byteOffset += irBytes(fieldType(*cur));
            const auto sym = addSymbol(g->second.ptr);
            const char *loadOp = (it->type == abi::sdt_uint16) ? "movzwl "
                               : (sty == "i16") ? "movswl "
                               : "movl ";
            outAsm += "movl " + sym + ",%eax\\0A" + loadOp + to_string(byteOffset) + "(%eax),%eax\\0Amovl %eax," + dst + "\\0A";
            return true;
        };
        auto emitSimpleUserCall = [&](u32 calleeId, std::span<const Argument> callArgs, string &outAsm) -> bool {
            const auto *callee = model.FindHandler(calleeId);
            if (!callee || records.classes.Find(callee->assembly) ||
                isAsyncHandler(*callee, input) || isFallibleHandler(*callee, input))
                return false;
            const auto calleeCc = handlerCallingConventionMode(*callee, input);
            if (calleeCc != edk::attrs::CallingConvention::Default &&
                calleeCc != edk::attrs::CallingConvention::Stdcall)
                return false;
            const bool allAbsent = std::ranges::all_of(callArgs, [&](const Argument &a) { return absentArgument(a); });
            if (allAbsent && callee->argumentVariables.empty()) {
                records.requireMethod(callee->id);
                outAsm += "calll " + addSymbol("@" + scalarName(callee->id)) + "\\0A";
                return true;
            }
            if (records.rawAnyParameters(*callee) || callArgs.size() > callee->argumentVariables.size())
                return false;
            string pushAsm;
            const auto &formals = callee->argumentVariables;
            for (size_t i = formals.size(); i-- > 0;) {
                const auto &formal = formals[i];
                const bool absent = i >= callArgs.size() || absentArgument(callArgs[i]);
                if (absent && !(formal.flags & 4)) return false;
                if (formal.flags & 4)
                    pushAsm += absent ? "pushl $$0\\0A" : "pushl $$1\\0A";
                if (absent) {
                    // Never push raw null/4B zeros for absent %easy_any or indirect/reference params.
                    if (formal.type == abi::sdt_all || indirectParam(formal)) return false;
                    const std::string_view fty = scalarType(formal.type);
                    if (fty != "i32" && fty != "i64" && fty != "i16" && fty != "i8" &&
                        fty != "float" && fty != "double")
                        return false;
                    const unsigned words = x86StackBytes(formal, false) / 4u;
                    for (unsigned wIdx = 0; wIdx < words; ++wIdx) pushAsm += "pushl $$0\\0A";
                    continue;
                }
                const auto &arg = callArgs[i];
                if (indirectParam(formal)) {
                    if ((formal.flags & 8) || arg.kind != Argument::Kind::Variable || !arg.accessors.empty())
                        return false;
                    if (auto it = slots.find(arg.id); it != slots.end()) {
                        if (formal.type != abi::sdt_all && formal.type != abi::sdt_int) return false;
                        pushAsm += "leal " + it->second + ",%eax\\0Apushl %eax\\0A";
                    } else if (auto g = globals.find(arg.id); g != globals.end() && !g->second.isArray()) {
                        if (formal.type != abi::sdt_all && formal.type != g->second.type &&
                            !records.derives(g->second.type, formal.type))
                            return false;
                        pushAsm += "pushl $$" + addSymbol(g->second.ptr) + "\\0A";
                    } else {
                        return false;
                    }
                } else if (formal.type == abi::sdt_int || formal.type == abi::sdt_bool ||
                           formal.type == abi::sdt_uint32 || formal.type == abi::sdt_sub_ptr) {
                    if (auto n = semantics::FoldIntegerResult(arg, method.name, &input)) {
                        pushAsm += "pushl $$" + to_string(*n) + "\\0A";
                    } else if (arg.kind == Argument::Kind::Boolean) {
                        pushAsm += "pushl $$" + to_string(arg.number ? 1 : 0) + "\\0A";
                    } else if (const auto addr = address(arg); !addr.empty()) {
                        pushAsm += "pushl " + addr + "\\0A";
                    } else {
                        return false;
                    }
                } else if (formal.type == abi::sdt_int64 || formal.type == abi::sdt_uint64) {
                    if (arg.kind == Argument::Kind::Variable && arg.accessors.empty()) {
                        auto g = globals.find(arg.id);
                        if (g == globals.end() || g->second.isArray() ||
                            (g->second.type != abi::sdt_int64 && g->second.type != abi::sdt_uint64))
                            return false;
                        const auto sym = addSymbol(g->second.ptr);
                        pushAsm += "pushl " + sym + "+4\\0Apushl " + sym + "\\0A";
                    } else if (auto n = semantics::FoldIntegerResult(arg, method.name, &input)) {
                        pushAsm += "pushl $$" + to_string(*n < 0 ? -1 : 0) + "\\0Apushl $$" + to_string(*n) + "\\0A";
                    } else {
                        return false;
                    }
                } else {
                    return false;
                }
            }
            records.requireMethod(callee->id);
            outAsm += pushAsm + "calll " + addSymbol("@" + scalarName(callee->id)) + "\\0A";
            return true;
        };

        const auto methodCc = handlerCallingConventionMode(method, input);
        if (methodCc == edk::attrs::CallingConvention::Fastcall ||
            methodCc == edk::attrs::CallingConvention::Thiscall ||
            methodCc == edk::attrs::CallingConvention::Vectorcall)
            return {};
        const bool isCdecl = methodCc == edk::attrs::CallingConvention::Cdecl;
        const string ret = (!isCdecl && pop) ? "retl $$" + to_string(pop) : "retl";
        string body;
        size_t begin = 0;
        // The native frame can also contain an early return for an empty
        // by-reference byte set, before a self-returning machine-code body.
        if (rows.size() >= 4 && method.resultType == abi::sdt_bool && !localBytes &&
            rows[0].tag == TokenByte(Token::IfTrueStatement) && !rows[0].flags &&
            keyword(rows[0], ReservedCode::IfTrue) && rows[0].arguments.size() == 1) {
            const auto &test = rows[0].arguments.front();
            const auto &early = rows[1];
            if (test.kind == Argument::Kind::Call && keyword(test, ReservedCode::Equal) &&
                test.args.size() == 2 && early.tag == TokenByte(Token::CallStatement) &&
                !early.flags && keyword(early, ReservedCode::Return) && early.arguments.size() == 1 &&
                early.arguments.front().kind == Argument::Kind::Boolean &&
                !early.arguments.front().number && rows[2].tag == TokenByte(Token::IfTrueBranchEnd)) {
                const auto &param = test.args[0];
                const auto &empty = test.args[1];
                const auto slot = binaryParams.find(param.id);
                if (param.kind == Argument::Kind::Variable && param.accessors.empty() &&
                    slot != binaryParams.end() && empty.token == TokenByte(Token::ArrayLiteralBegin) &&
                    empty.args.empty()) {
                    body = "movl " + to_string(slot->second) +
                           "(%ebp),%eax\\0Amovl (%eax),%eax\\0Atestl %eax,%eax\\0Ajz 2f\\0A"
                           "cmpl $$0,4(%eax)\\0Ajne 3f\\0A2:\\0Axorl %eax,%eax\\0Aleave\\0A" +
                           ret + "\\0A3:\\0A";
                    begin = 3;
                    if (rows[begin].tag == TokenByte(Token::IfTrueEnd)) ++begin;
                }
            }
        }
        bool hasBytes = false, ended = false, endedWithCall = false;
        u32 fallbackLo = 0, fallbackHi = 0;
        std::vector<std::vector<u8>> asmChunks;
        for (const auto &row : std::span(rows).subspan(begin)) {
            if (row.tag == TokenByte(Token::CallStatement) && (row.flags & 0x20u)) continue;
            const u16 allowedFlags = kBenignEditorStatementFlags |
                ((row.tag == TokenByte(Token::CallStatement) && row.library == 0xfffeu) ? 0x8010u : 0u);
            if (row.tag != TokenByte(Token::CallStatement) || (row.flags & ~allowedFlags)) return {};
            if (row.library == 0xffff && row.firstText.empty()) continue;
            if (ended) return {};
            if (keyword(row, ReservedCode::Return) && hasBytes && row.arguments.size() == 1) {
                const auto &arg = row.arguments.front();
                if (arg.kind == Argument::Kind::Call && arg.library == 0xfffeu && arg.receiver.empty()) {
                    const auto *callee = model.FindHandler(arg.command);
                    if (!callee || scalarType(callee->resultType) != result) return {};
                    if (!emitSimpleUserCall(callee->id, arg.args, body)) return {};
                    ended = true;
                    endedWithCall = true;
                } else if (auto n = semantics::FoldIntegerResult(arg,method.name,&input)) {
                    if (result == "float") {
                        const float f = static_cast<float>(*n);
                        fallbackLo = std::bit_cast<u32>(f);
                        fallbackHi = 0;
                    } else if (result == "double") {
                        const double d = static_cast<double>(*n);
                        const u64 bits = std::bit_cast<u64>(d);
                        fallbackLo = static_cast<u32>(bits);
                        fallbackHi = static_cast<u32>(bits >> 32);
                    } else {
                        fallbackLo = static_cast<u32>(*n);
                        fallbackHi = *n < 0 ? 0xFFFFFFFFu : 0u;
                    }
                    ended = true;
                } else if (arg.kind == Argument::Kind::Boolean) {
                    fallbackLo = arg.number != 0 ? 1u : 0u;
                    fallbackHi = 0u;
                    ended = true;
                } else if ((arg.kind == Argument::Kind::Number || arg.kind == Argument::Kind::DateTime) && fpReturn) {
                    if (result == "float") {
                        const float f = static_cast<float>(arg.number);
                        fallbackLo = std::bit_cast<u32>(f);
                        fallbackHi = 0u;
                    } else {
                        const u64 bits = std::bit_cast<u64>(arg.number);
                        fallbackLo = static_cast<u32>(bits);
                        fallbackHi = static_cast<u32>(bits >> 32);
                    }
                    ended = true;
                } else if (method.resultType == abi::sdt_text && arg.kind == Argument::Kind::Text &&
                           std::string_view(arg.text.c_str()).empty()) {
                    fallbackLo = 0u;
                    fallbackHi = 0u;
                    ended = true;
                } else if (method.resultType == abi::sdt_bin &&
                           arg.token == TokenByte(Token::ArrayLiteralBegin) && arg.args.empty()) {
                    fallbackLo = 0u;
                    fallbackHi = 0u;
                    ended = true;
                } else if (!method.resultType && arg.kind == Argument::Kind::Empty) {
                    ended = true;
                } else {
                    return {};
                }
            } else if (keyword(row, ReservedCode::Assign) && row.arguments.size() == 2) {
                const auto dst = address(row.arguments[0]);
                if (dst.empty()) return {};
                const auto &rhs = row.arguments[1];
                if (auto n = semantics::FoldIntegerResult(rhs,method.name,&input))
                    body += "movl $$" + to_string(*n) + "," + dst + "\\0A";
                else if (rhs.kind == Argument::Kind::Constant &&
                         rhs.token == TokenByte(Token::SubprogramAddress)) {
                    if (!model.FindHandler(rhs.id)) return {};
                    records.requireMethod(rhs.id);
                    const auto sym = addSymbol("@" + scalarName(rhs.id));
                    body += "movl $$" + sym + ",%eax\\0Amovl %eax," + dst + "\\0A";
                } else if (emitStructFieldLoad(rhs, dst, body)) {
                    // Emitted global struct field load into %eax and dst.
                } else {
                    const auto src = address(rhs);
                    if (src.empty()) return {};
                    body += "movl " + src + ",%eax\\0Amovl %eax," + dst + "\\0A";
                }
            } else if (keyword(row, ReservedCode::MachineCode) && row.arguments.size() == 1) {
                auto bytes = sourceBytes(row.arguments.front());
                if (!bytes.empty()) {
                    body += ".byte " + byteDirective(bytes) + "\\0A";
                    asmChunks.push_back(std::move(bytes));
                    hasBytes = true;
                }
            } else if (row.library == 0xfffeu && row.receiver.kind == Argument::Kind::None) {
                if (!emitSimpleUserCall(row.command, row.arguments, body)) return {};
            } else if (keyword(row, ReservedCode::Choose) && row.receiver.kind == Argument::Kind::None &&
                       row.arguments.size() >= 2 &&
                       std::ranges::all_of(row.arguments, [&](const Argument &a) {
                           return semantics::FoldIntegerResult(a, method.name, &input).has_value() ||
                                  !address(a).empty();
                       })) {
                // Pure discardable 多项选择(var/const, const...) marker (e.g. Api静态加速优化/内存分配加速优化).
                body += "nop\\0A";
            } else return {};
        }
        if (!hasBytes) return {};
        const auto frameMode = x86::classifyNativeFrame(
            asmChunks, pop, isClassMethod, method.IsPublic(), fpReturn);
        if (frameMode == x86::NativeFrameMode::Unsupported) return {};
        const bool directFrame = (frameMode == x86::NativeFrameMode::Direct);
        const string prologue = "pushl %ebp\\0Amovl %esp,%ebp\\0A";
        string frame;
        if (directFrame) {
            frame = prologue;
            for (unsigned n = 0; n < localBytes; n += 4) frame += "pushl $$0\\0A";
        } else {
            frame = prologue + "pushl %ebx\\0Apushl %esi\\0Apushl %edi\\0A";
            for (unsigned offset = pop; offset; offset -= 4)
                frame += "pushl " + to_string(offset + 4) + "(%ebp)\\0A";
            frame += "calll 1f\\0Aleal -12(%ebp),%esp\\0Acld\\0A"
                     "popl %edi\\0Apopl %esi\\0Apopl %ebx\\0Aleave\\0A" + ret + "\\0A1:\\0A" + prologue;
            for (unsigned n = 0; n < localBytes; n += 4) frame += "pushl $$0\\0A";
        }
        string constraints, operands;
        for (const auto &symbol : symbolOperands) {
            constraints += "i,";
            if (!operands.empty()) operands += ", ";
            operands += "ptr " + symbol;
        }
        const string abiResult = userReturnType(method.resultType);
        string fallbackAsm;
        if (!endedWithCall && abiResult != "void") {
            if (abiResult == "i64") {
                fallbackAsm = "movl $$" + to_string(static_cast<i32>(fallbackLo)) + ",%eax\\0A"
                              "movl $$" + to_string(static_cast<i32>(fallbackHi)) + ",%edx\\0A";
            } else {
                fallbackAsm = "movl $$" + to_string(static_cast<i32>(fallbackLo)) + ",%eax\\0A";
            }
        }
        const string sym = fnName.empty() ? scalarName(method.id) : fnName;
        return string("define ") + (internalLinkage ? "internal " : "") + methodCallingConvention() + abiResult + " @" + sym + "(" + params +
               ") noinline naked {\n  call void asm sideeffect \"" + frame + body + fallbackAsm +
               "leave\\0A" + ret + "\", \"" + constraints +
               "~{memory}\"(" + operands + ")\n  unreachable\n}\n";
    }
