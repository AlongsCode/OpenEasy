// ScalarMethod slice: DLL boundary marshaling/call and user subprogram calls.
    string dllBinaryPayload(const string &value) {
        auto empty = w.value("icmp eq ptr " + value + ", null");
        auto data = w.value("getelementptr i8, ptr " + value + ", i32 8");
        return w.value("select i1 " + empty + ", ptr null, ptr " + data);
    }
    string encodeBoundaryText(const string &srcPtr, const string &minCapIr,
                              edk::attrs::BoundaryEncoding enc) {
        records.usedBoundaryEncoding = true;
        if (enc == edk::attrs::BoundaryEncoding::Utf16)
            return w.value("call ptr @easy_dll_utf8_to_utf16(ptr " + srcPtr + ", i32 " + minCapIr + ")");
        const char *cp = (enc == edk::attrs::BoundaryEncoding::Gbk) ? "936" : "0";
        return w.value("call ptr @easy_dll_utf8_to_cp(ptr " + srcPtr + ", i32 " + cp + ", i32 " + minCapIr + ")");
    }
    string decodeBoundaryText(const string &nativePtr, edk::attrs::BoundaryEncoding enc) {
        records.usedBoundaryEncoding = true;
        if (enc == edk::attrs::BoundaryEncoding::Utf16)
            return w.value("call ptr @easy_dll_utf16_to_utf8(ptr " + nativePtr + ")");
        const char *cp = (enc == edk::attrs::BoundaryEncoding::Gbk) ? "936" : "0";
        return w.value("call ptr @easy_dll_cp_to_utf8(ptr " + nativePtr + ", i32 " + cp + ")");
    }
    void ensureDllScratch(string &scratch) {
        if (scratch.empty()) {
            scratch = "%" + fresh("dll_scratch");
            entry << "  " << scratch << " = alloca ptr\n  store ptr null, ptr " << scratch << "\n";
        }
    }
    void trackDllScratch(string &scratch, const string &bufPtr) {
        ensureDllScratch(scratch);
        w.line("call void @easy_dll_scratch_track(ptr " + scratch + ", ptr " + bufPtr + ")");
    }
    void dllElement(const program::Variable &f, const string &m, const string &n, bool unpack, string &scratch,
                    edk::attrs::BoundaryEncoding enc = edk::attrs::BoundaryEncoding::Utf8) {
        if (f.type == abi::sdt_text && enc != edk::attrs::BoundaryEncoding::Utf8) {
            if (!unpack) {
                auto cur = w.value("load ptr, ptr " + m + ", align 1");
                auto minCap = w.value("call i32 @easy_dll_text_min_cap(ptr " + cur + ")");
                auto nativeBuf = encodeBoundaryText(cur, minCap, enc);
                trackDllScratch(scratch, nativeBuf);
                w.line("store ptr " + nativeBuf + ", ptr " + n + ", align 1");
            } else {
                auto old = w.value("load ptr, ptr " + m + ", align 1");
                auto nativeVal = w.value("load ptr, ptr " + n + ", align 1");
                auto isNull = w.value("icmp eq ptr " + nativeVal + ", null");
                auto doNull = fresh("dll_txt_null"), checkPtr = fresh("dll_txt_chk"),
                     doDec = fresh("dll_txt_dec"), done = fresh("dll_txt_done");
                w.line("br i1 " + isNull + ", label %" + doNull + ", label %" + checkPtr);
                label(doNull);
                w.line("call void @easy_boundary_free_text(ptr " + old + ")");
                w.line("store ptr null, ptr " + m + ", align 1");
                w.line("br label %" + done);
                label(checkPtr);
                records.usedDllTextPtrCheck = true;
                auto valid = w.value("call i1 @easy_dll_is_readable_cstr(ptr " + nativeVal + ", i1 " +
                                     (enc == edk::attrs::BoundaryEncoding::Utf16 ? "true" : "false") + ")");
                w.line("br i1 " + valid + ", label %" + doDec + ", label %" + done);
                label(doDec);
                auto utf8New = decodeBoundaryText(nativeVal, enc);
                w.line("call void @easy_boundary_free_text(ptr " + old + ")");
                w.line("store ptr " + utf8New + ", ptr " + m + ", align 1");
                w.line("br label %" + done);
                label(done);
            }
            return;
        }
        if (f.flags & 2) {
            if (recordType(f.type)) {
                if (enc != edk::attrs::BoundaryEncoding::Utf8 && edk::ids::KindByte(f.type) == 0x41u &&
                    records.recordContainsText(f.type)) {
                    auto childObj = w.value("load ptr, ptr " + m + ", align 1");
                    if (!unpack) {
                        auto isNull = w.value("icmp eq ptr " + childObj + ", null");
                        auto doNull = fresh("dll_ptr_rec_null"), doLive = fresh("dll_ptr_rec_live"),
                             done = fresh("dll_ptr_rec_done");
                        w.line("br i1 " + isNull + ", label %" + doNull + ", label %" + doLive);
                        label(doNull);
                        w.line("store ptr null, ptr " + n + ", align 1");
                        w.line("br label %" + done);
                        label(doLive);
                        ensureDllScratch(scratch);
                        std::set<u32> parents;
                        const auto lay = nativeDllLayout(f.type, parents);
                        auto buf = w.value("call ptr @easy_dll_scratch(ptr " + scratch + ", i32 " + to_string(lay.byteSize) + ")");
                        if (lay.hasPadding)
                            w.line("call void @llvm.memset.p0.i32(ptr " + buf + ", i8 0, i32 " + to_string(lay.byteSize) + ", i1 false)");
                        dllFields(f.type, childObj, buf, false, scratch, enc);
                        w.line("store ptr " + buf + ", ptr " + n + ", align 1");
                        w.line("br label %" + done);
                        label(done);
                    } else {
                        auto childBuf = w.value("load ptr, ptr " + n + ", align 1");
                        auto ok1 = w.value("icmp ne ptr " + childObj + ", null");
                        auto ok2 = w.value("icmp ne ptr " + childBuf + ", null");
                        auto both = w.value("and i1 " + ok1 + ", " + ok2);
                        auto doUnpack = fresh("dll_ptr_rec_up"), done = fresh("dll_ptr_rec_up_done");
                        w.line("br i1 " + both + ", label %" + doUnpack + ", label %" + done);
                        label(doUnpack);
                        dllFields(f.type, childObj, childBuf, true, scratch, enc);
                        w.line("br label %" + done);
                        label(done);
                    }
                    return;
                }
                if (!unpack) {
                    auto ptr = w.value("load ptr, ptr " + m + ", align 1");
                    w.line("store ptr " + ptr + ", ptr " + n + ", align 1");
                }
            } else if (f.type == abi::sdt_text) {
                if (!unpack) {
                    auto ptr = w.value("load ptr, ptr " + m + ", align 1");
                    w.line("store ptr " + ptr + ", ptr " + n + ", align 1");
                }
            } else if (!unpack) w.line("store ptr " + m + ", ptr " + n + ", align 1");
        } else if (recordType(f.type)) {
            auto object = w.value("load ptr, ptr " + m + ", align 1");
            dllFields(f.type, object, n, unpack, scratch, enc);
        } else if (f.type == abi::sdt_bin) {
            if (!unpack) {
                auto bin = w.value("load ptr, ptr " + m + ", align 1");
                w.line("store ptr " + dllBinaryPayload(bin) + ", ptr " + n + ", align 1");
            }
        } else if (f.type == abi::sdt_text && unpack) {
            auto old = w.value("load ptr, ptr " + m + ", align 1");
            auto value = w.value("load ptr, ptr " + n + ", align 1");
            auto changed = w.value("icmp ne ptr " + old + ", " + value);
            auto checkNull = fresh("replace_text_chk"), doNull = fresh("replace_text_null"),
                 checkPtr = fresh("replace_text_ptr"), copy = fresh("replace_text"), done = fresh("text_done");
            w.line("br i1 " + changed + ", label %" + checkNull + ", label %" + done);
            label(checkNull);
            auto isNull = w.value("icmp eq ptr " + value + ", null");
            w.line("br i1 " + isNull + ", label %" + doNull + ", label %" + checkPtr);
            label(doNull);
            w.line("call void @krnl_MFree(ptr " + old + ")");
            w.line("store ptr null, ptr " + m + ", align 1");
            w.line("br label %" + done);
            label(checkPtr);
            records.usedDllTextPtrCheck = true;
            auto valid = w.value("call i1 @easy_dll_is_readable_cstr(ptr " + value + ", i1 false)");
            w.line("br i1 " + valid + ", label %" + copy + ", label %" + done);
            label(copy);
            auto replacement = copyValue({u32(abi::sdt_text), value});
            w.line("call void @krnl_MFree(ptr " + old + ")");
            w.line("store ptr " + replacement + ", ptr " + m + ", align 1");
            w.line("br label %" + done);
            label(done);
        } else {
            const string ir = scalarType(f.type);
            auto value = w.value("load " + ir + ", ptr " + (unpack ? n : m) + ", align 1");
            w.line("store " + ir + " " + value + ", ptr " + (unpack ? m : n) + ", align 1");
        }
    }
    std::set<u32> activeDllLayouts;
    void dllFields(u32 type, const string &managed, const string &native, bool unpack, string &scratch,
                   edk::attrs::BoundaryEncoding enc = edk::attrs::BoundaryEncoding::Utf8) {
        std::set<u32> parents;
        const auto lay = nativeDllLayout(type, parents);
        if (!activeDllLayouts.insert(type).second) throw Incomplete{};
        const auto &fields = records.layout(type).fields;
        for (size_t i = 0; i < fields.size(); ++i) {
            const auto &f = fields[i];
            auto m = w.value("getelementptr " + recordName(type) + ", ptr " + managed + ", i32 0, i32 " + to_string(i));
            auto n = w.value("getelementptr " + lay.llvmType + ", ptr " + native + ", i32 0, i32 " + to_string(lay.fieldSlots[i]));
            if (!f.dimensions) { dllElement(f, m, n, unpack, scratch, enc); continue; }
            auto count = fixedArray(f.type, f.arrayBounds, f.dimensions).count;
            auto a = w.value("load ptr, ptr " + m + ", align 1");
            auto data = w.value("getelementptr i32, ptr " + a + ", i32 " + to_string(1 + f.dimensions));
            if (f.flags & 2) {
                if (!recordType(f.type)) {
                    if (f.type == abi::sdt_text && enc != edk::attrs::BoundaryEncoding::Utf8) {
                        string buf;
                        string skipDone;
                        if (!unpack) {
                            ensureDllScratch(scratch);
                            auto end = w.value("getelementptr ptr, ptr null, i32 " + to_string(count));
                            auto bytes = w.value("ptrtoint ptr " + end + " to i32");
                            buf = w.value("call ptr @easy_dll_scratch(ptr " + scratch + ", i32 " + bytes + ")");
                            w.line("store ptr " + buf + ", ptr " + n + ", align 1");
                        } else {
                            buf = w.value("load ptr, ptr " + n + ", align 1");
                            auto isNull = w.value("icmp eq ptr " + buf + ", null");
                            auto go = fresh("dll_tarr_up");
                            skipDone = fresh("dll_tarr_up_done");
                            w.line("br i1 " + isNull + ", label %" + skipDone + ", label %" + go);
                            label(go);
                        }
                        string from = block, test = fresh("dll_tarr"), body = fresh("dll_tarr_body"),
                               step = fresh("dll_tarr_next"), end = fresh("dll_tarr_done");
                        auto next = "%" + fresh("idx");
                        w.line("br label %" + test);
                        label(test);
                        auto index = w.value("phi i32 [0, %" + from + "], [" + next + ", %" + step + "]");
                        auto valid = w.value("icmp ult i32 " + index + ", " + to_string(count));
                        w.line("br i1 " + valid + ", label %" + body + ", label %" + end);
                        label(body);
                        auto src = w.value("getelementptr ptr, ptr " + data + ", i32 " + index);
                        auto dst = w.value("getelementptr ptr, ptr " + buf + ", i32 " + index);
                        dllElement(f, src, dst, unpack, scratch, enc);
                        w.line("br label %" + step);
                        label(step);
                        w.line(next + " = add i32 " + index + ", 1");
                        w.line("br label %" + test);
                        label(end);
                        if (!skipDone.empty()) {
                            w.line("br label %" + skipDone);
                            label(skipDone);
                        }
                        continue;
                    }
                    if (!unpack) w.line("store ptr " + data + ", ptr " + n + ", align 1");
                    continue;
                }
                if (!unpack) {
                    ensureDllScratch(scratch);
                    auto end = w.value("getelementptr " + nativeDllType(f.type, parents) + ", ptr null, i32 " + to_string(count));
                    auto bytes = w.value("ptrtoint ptr " + end + " to i32");
                    auto buf = w.value("call ptr @easy_dll_scratch(ptr " + scratch + ", i32 " + bytes + ")");
                    w.line("store ptr " + buf + ", ptr " + n + ", align 1");
                }
                auto buf = w.value("load ptr, ptr " + n + ", align 1");
                dllRecordArray(f.type, data, buf, to_string(count), unpack, scratch, enc);
                continue;
            }
            string from = block, test = fresh("dll_array"), body = fresh("dll_field"), step = fresh("dll_next"), end = fresh("dll_done");
            auto next = "%" + fresh("idx");
            w.line("br label %" + test);
            label(test);
            auto index = w.value("phi i32 [0, %" + from + "], [" + next + ", %" + step + "]");
            auto valid = w.value("icmp ult i32 " + index + ", " + to_string(count));
            w.line("br i1 " + valid + ", label %" + body + ", label %" + end);
            label(body);
            auto src = w.value("getelementptr " + string(scalarType(f.type)) + ", ptr " + data + ", i32 " + index);
            auto dst = w.value("getelementptr " + nativeDllType(f.type, parents) + ", ptr " + n + ", i32 " + index);
            dllElement(f, src, dst, unpack, scratch, enc);
            w.line("br label %" + step);
            label(step);
            w.line(next + " = add i32 " + index + ", 1");
            w.line("br label %" + test);
            label(end);
        }
        activeDllLayouts.erase(type);
    }
    void dllVariantArray(const string &managed, const string &native, const string &count, bool unpack) {
        const u32 words = target.is64Bit() ? 3u : 2u; // Win32 VARIANT = 16B (2xi64), Win64 VARIANT = 24B (3xi64)
        const string varTy = target.is64Bit() ? "[3 x i64]" : "[2 x i64]";
        auto from = block, test = fresh("dll_vars"), body = fresh("dll_var"),
             copy = fresh("dll_var_cp"), step = fresh("dll_var_step"), end = fresh("dll_var_done");
        auto next = "%" + fresh("idx");
        w.line("br label %" + test);
        label(test);
        auto index = w.value("phi i32 [0, %" + from + "], [" + next + ", %" + step + "]");
        auto more = w.value("icmp ult i32 " + index + ", " + count);
        w.line("br i1 " + more + ", label %" + body + ", label %" + end);
        label(body);
        auto slot = w.value("getelementptr ptr, ptr " + managed + ", i32 " + index);
        auto object = w.value("load ptr, ptr " + slot + ", align 1");
        auto isNull = w.value("icmp eq ptr " + object + ", null");
        w.line("br i1 " + isNull + ", label %" + step + ", label %" + copy);
        label(copy);
        auto element = w.value("getelementptr " + varTy + ", ptr " + native + ", i32 " + index);
        const string &srcBase = unpack ? element : object;
        const string &dstBase = unpack ? object : element;
        for (u32 k = 0; k < words; ++k) {
            auto srcPtr = k ? w.value("getelementptr i64, ptr " + srcBase + ", i32 " + to_string(k)) : srcBase;
            auto dstPtr = k ? w.value("getelementptr i64, ptr " + dstBase + ", i32 " + to_string(k)) : dstBase;
            auto val = w.value("load i64, ptr " + srcPtr + ", align 1");
            w.line("store i64 " + val + ", ptr " + dstPtr + ", align 1");
        }
        w.line("br label %" + step);
        label(step);
        w.line(next + " = add i32 " + index + ", 1");
        w.line("br label %" + test);
        label(end);
    }
    void dllRecordArray(u32 type, const string &managed, const string &native, const string &count, bool unpack, string &scratch,
                        edk::attrs::BoundaryEncoding enc = edk::attrs::BoundaryEncoding::Utf8) {
        std::set<u32> parents;
        auto packed = nativeDllType(type, parents);
        auto from = block, test = fresh("dll_records"), body = fresh("dll_record"), step = fresh("dll_step"), end = fresh("dll_done");
        auto next = "%" + fresh("idx");
        w.line("br label %" + test);
        label(test);
        auto index = w.value("phi i32 [0, %" + from + "], [" + next + ", %" + step + "]");
        auto more = w.value("icmp ult i32 " + index + ", " + count);
        w.line("br i1 " + more + ", label %" + body + ", label %" + end);
        label(body);
        auto slot = w.value("getelementptr ptr, ptr " + managed + ", i32 " + index);
        auto object = w.value("load ptr, ptr " + slot + ", align 1");
        auto element = w.value("getelementptr " + packed + ", ptr " + native + ", i32 " + index);
        dllFields(type, object, element, unpack, scratch, enc);
        w.line("br label %" + step);
        label(step);
        w.line(next + " = add i32 " + index + ", 1");
        w.line("br label %" + test);
        label(end);
    }
    bool isReadMemPodScalar(u32 type) const {
        if (indirectScalar(type)) return true;
        if (const auto *sdk = sdkTypeInfo(type); sdk && abi::HasFlag(sdk->m_dwState, abi::DataTypeState::Enum))
            return true;
        return false;
    }
    std::optional<std::pair<u32, bool>> peekVariableSlotType(const Argument &a) {
        if (a.kind != Argument::Kind::Variable || units.contains(a.id) || unitProperty(a) ||
            splitJsonSubscript(a))
            return std::nullopt;
        u32 type = 0u;
        bool isArr = false;
        const auto &scope = locals.contains(a.id) ? locals : globals;
        if (auto it = scope.find(a.id); it != scope.end()) {
            type = it->second.type;
            isArr = it->second.isArray();
        } else if (edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class) {
            if (records.isSelf(a.id, method)) {
                type = method.assembly;
            } else {
                const auto &fields = records.layout(method.assembly).fields;
                auto fit = std::ranges::find(fields, a.id, &program::Variable::id);
                if (fit == fields.end()) return std::nullopt;
                type = fit->type;
                isArr = !fit->arrayBounds.empty();
            }
        } else {
            return std::nullopt;
        }
        for (size_t i = 0; i < a.accessors.size();) {
            const auto &acc = a.accessors[i];
            if (acc.kind == Argument::Kind::Index) {
                while (i < a.accessors.size() && a.accessors[i].kind == Argument::Kind::Index) ++i;
                if (isArr) {
                    isArr = false;
                } else if (type == abi::sdt_bin) {
                    type = abi::sdt_byte;
                } else {
                    return std::nullopt;
                }
            } else if (acc.kind == Argument::Kind::Member) {
                if (isArr || !recordType(type)) return std::nullopt;
                const auto &fields = records.layout(type).fields;
                auto it = std::ranges::find(fields, acc.id, &program::Variable::id);
                if (it == fields.end() && input.savedNames) {
                    const auto &names = input.savedNames->savedNames;
                    auto saved = std::ranges::find(names, acc.id, &eobjparse::sections::SavedNameEntry::id);
                    if (saved != names.end() && !saved->name.empty()) {
                        it = std::ranges::find_if(fields, [&](const auto &f) {
                            return edk::attrs::ascii_iequals(f.name, saved->name);
                        });
                    }
                }
                if (it == fields.end()) return std::nullopt;
                type = it->type;
                isArr = !it->arrayBounds.empty();
                ++i;
            } else {
                return std::nullopt;
            }
        }
        return std::pair<u32, bool>{type, isArr};
    }
    ScalarValue readMemIntrinsic(const std::vector<Argument> &args) {
        if (args.size() < 2 || args.size() > 3 || absentArgument(args[0]) || absentArgument(args[1])) {
            throw CompilationError({std::format(
                "错误(10048): “读自内存”需要内存区域指针和目标变量两个必填参数。 {}",
                currentRow ? statementLocation(currentRow->offset) : std::string())});
        }
        const auto &targetArg = args[1];
        if (targetArg.kind != Argument::Kind::Variable || units.contains(targetArg.id) ||
            unitProperty(targetArg) || splitJsonSubscript(targetArg)) {
            throw CompilationError({std::format(
                "错误(10051): “读自内存”库命令的参数“目标变量”需要直接提供数组或非数组变量。 {}",
                currentRow ? statementLocation(currentRow->offset) : std::string())});
        }
        auto rawAddr = cast(expr(args[0]), platformUInt);
        auto rawPtr = w.value("inttoptr " + string(scalarType(platformUInt)) + " " + rawAddr.ir + " to ptr");
        auto slot = address(targetArg);
        const bool hasCap = args.size() >= 3 && !absentArgument(args[2]);
        const string capIr = hasCap ? cast(expr(args[2]), abi::sdt_int).ir : string("-1");

        const string okSlot = "%" + fresh("rm_ok");
        entry << "  " << okSlot << " = alloca i32, align 4\n";
        w.line("store i32 0, ptr " + okSlot + ", align 4");

        auto nonNull = w.value("icmp ne ptr " + rawPtr + ", null");
        string valid = nonNull;
        if (hasCap) {
            auto capUnlim = w.value("icmp eq i32 " + capIr + ", -1");
            auto capPos = w.value("icmp sgt i32 " + capIr + ", 0");
            auto capValid = w.value("or i1 " + capUnlim + ", " + capPos);
            valid = w.value("and i1 " + nonNull + ", " + capValid);
        }
        const string doRead = fresh("rm_body"), done = fresh("rm_done");
        w.line("br i1 " + valid + ", label %" + doRead + ", label %" + done);
        label(doRead);

        if (!slot.isArray() && records.isNativeDllRecord(slot.type)) {
            records.require(slot.type);
            std::set<u32> parents;
            const auto lay = nativeDllLayout(slot.type, parents);
            auto managedObj = w.value("load ptr, ptr " + slot.ptr + ", align 1");
            auto isObjNull = w.value("icmp eq ptr " + managedObj + ", null");
            const string preAlloc = block;
            const string allocBlk = fresh("rm_rec_alloc"), readyBlk = fresh("rm_rec_ready");
            w.line("br i1 " + isObjNull + ", label %" + allocBlk + ", label %" + readyBlk);
            label(allocBlk);
            w.line("call void @" + recordOp("new", slot.type) + "(ptr " + slot.ptr + ")");
            auto newObj = w.value("load ptr, ptr " + slot.ptr + ", align 1");
            w.line("br label %" + readyBlk);
            label(readyBlk);
            auto liveObj = w.value("phi ptr [ " + managedObj + ", %" + preAlloc + " ], [ " + newObj + ", %" + allocBlk + " ]");
            string scratch;
            if (!hasCap) {
                dllFields(slot.type, liveObj, rawPtr, /*unpack=*/true, scratch, handlerEnc);
            } else {
                const string tmp = "%" + fresh("rm_rec_tmp");
                entry << "  " << tmp << " = alloca " << lay.llvmType
                      << ", align " << (std::max)(4u, lay.align) << "\n";
                const string szStr = to_string(lay.byteSize);
                w.line("call void @llvm.memset.p0.i32(ptr " + tmp + ", i8 0, i32 " + szStr + ", i1 false)");
                auto capNeg = w.value("icmp slt i32 " + capIr + ", 0");
                auto capOver = w.value("icmp sgt i32 " + capIr + ", " + szStr);
                auto useFull = w.value("or i1 " + capNeg + ", " + capOver);
                auto copyBytes = w.value("select i1 " + useFull + ", i32 " + szStr + ", i32 " + capIr);
                w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + tmp + ", ptr " + rawPtr + ", i32 " + copyBytes + ", i1 false)");
                dllFields(slot.type, liveObj, tmp, /*unpack=*/true, scratch, handlerEnc);
            }
            if (!scratch.empty())
                w.line("call void @easy_free_dll_scratch(ptr " + scratch + ")");
            w.line("store i32 1, ptr " + okSlot + ", align 4");
            w.line("br label %" + done);
        } else if (slot.isArray() && records.isNativeDllRecord(slot.type)) {
            records.require(slot.type);
            std::set<u32> parents;
            const auto lay = nativeDllLayout(slot.type, parents);
            auto array = w.value("load ptr, ptr " + slot.ptr + ", align 1");
            auto count = w.value("call i32 @easy_array_length(ptr " + array + ")");
            auto hasElems = w.value("icmp sgt i32 " + count + ", 0");
            const string arrLive = fresh("rm_rarr_live");
            w.line("br i1 " + hasElems + ", label %" + arrLive + ", label %" + done);
            label(arrLive);
            auto rank = w.value("load i32, ptr " + array + ", align 1");
            auto hdr = w.value("add i32 " + rank + ", 1");
            auto elements = w.value("getelementptr i32, ptr " + array + ", i32 " + hdr);
            string scratch;
            if (!hasCap) {
                dllRecordArray(slot.type, elements, rawPtr, count, /*unpack=*/true, scratch, handlerEnc);
            } else {
                auto totalBytes = w.value("mul i32 " + count + ", " + to_string(lay.byteSize));
                auto capNonNeg = w.value("icmp sge i32 " + capIr + ", 0");
                auto capLt = w.value("icmp slt i32 " + capIr + ", " + totalBytes);
                auto needClamp = w.value("and i1 " + capNonNeg + ", " + capLt);
                const string clampBlk = fresh("rm_rarr_clamp"), directBlk = fresh("rm_rarr_direct"),
                             afterArr = fresh("rm_rarr_after");
                w.line("br i1 " + needClamp + ", label %" + clampBlk + ", label %" + directBlk);
                label(clampBlk);
                auto tmpBuf = w.value("call ptr @krnl_MMalloc(i32 " + totalBytes + ")");
                w.line("call void @llvm.memset.p0.i32(ptr " + tmpBuf + ", i8 0, i32 " + totalBytes + ", i1 false)");
                w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + tmpBuf + ", ptr " + rawPtr + ", i32 " + capIr + ", i1 false)");
                dllRecordArray(slot.type, elements, tmpBuf, count, /*unpack=*/true, scratch, handlerEnc);
                w.line("call void @krnl_MFree(ptr " + tmpBuf + ")");
                w.line("br label %" + afterArr);
                label(directBlk);
                dllRecordArray(slot.type, elements, rawPtr, count, /*unpack=*/true, scratch, handlerEnc);
                w.line("br label %" + afterArr);
                label(afterArr);
            }
            if (!scratch.empty())
                w.line("call void @easy_free_dll_scratch(ptr " + scratch + ")");
            w.line("store i32 1, ptr " + okSlot + ", align 4");
            w.line("br label %" + done);
        } else if (!slot.isArray() && isReadMemPodScalar(slot.type)) {
            const u32 sz = irBytes(scalarType(slot.type));
            const string szStr = to_string(sz);
            if (!hasCap) {
                w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + slot.ptr + ", ptr " + rawPtr + ", i32 " + szStr + ", i1 false)");
            } else {
                auto capNonNeg = w.value("icmp sge i32 " + capIr + ", 0");
                auto capLt = w.value("icmp slt i32 " + capIr + ", " + szStr);
                auto partial = w.value("and i1 " + capNonNeg + ", " + capLt);
                const string partBlk = fresh("rm_pod_part"), fullBlk = fresh("rm_pod_full"),
                             afterPod = fresh("rm_pod_after");
                w.line("br i1 " + partial + ", label %" + partBlk + ", label %" + fullBlk);
                label(partBlk);
                w.line("call void @llvm.memset.p0.i32(ptr " + slot.ptr + ", i8 0, i32 " + szStr + ", i1 false)");
                w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + slot.ptr + ", ptr " + rawPtr + ", i32 " + capIr + ", i1 false)");
                w.line("br label %" + afterPod);
                label(fullBlk);
                w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + slot.ptr + ", ptr " + rawPtr + ", i32 " + szStr + ", i1 false)");
                w.line("br label %" + afterPod);
                label(afterPod);
            }
            w.line("store i32 1, ptr " + okSlot + ", align 4");
            w.line("br label %" + done);
        } else if (slot.isArray() && isReadMemPodScalar(slot.type)) {
            const u32 elemBytes = irBytes(scalarType(slot.type));
            auto array = w.value("load ptr, ptr " + slot.ptr + ", align 1");
            auto count = w.value("call i32 @easy_array_length(ptr " + array + ")");
            auto hasElems = w.value("icmp sgt i32 " + count + ", 0");
            const string parrLive = fresh("rm_parr_live");
            w.line("br i1 " + hasElems + ", label %" + parrLive + ", label %" + done);
            label(parrLive);
            auto rank = w.value("load i32, ptr " + array + ", align 1");
            auto hdr = w.value("add i32 " + rank + ", 1");
            auto data = w.value("getelementptr i32, ptr " + array + ", i32 " + hdr);
            string totalBytes = (elemBytes == 1u)
                ? count
                : w.value("mul i32 " + count + ", " + to_string(elemBytes));
            string copyBytes = totalBytes;
            if (hasCap) {
                auto capNonNeg = w.value("icmp sge i32 " + capIr + ", 0");
                auto capLt = w.value("icmp slt i32 " + capIr + ", " + totalBytes);
                auto useCap = w.value("and i1 " + capNonNeg + ", " + capLt);
                copyBytes = w.value("select i1 " + useCap + ", i32 " + capIr + ", i32 " + totalBytes);
            }
            w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + data + ", ptr " + rawPtr + ", i32 " + copyBytes + ", i1 false)");
            w.line("store i32 1, ptr " + okSlot + ", align 4");
            w.line("br label %" + done);
        } else if (!slot.isArray() && slot.type == abi::sdt_bin) {
            if (hasCap) {
                auto capPos = w.value("icmp sgt i32 " + capIr + ", 0");
                const string binAlloc = fresh("rm_bin_alloc"), binExist = fresh("rm_bin_exist");
                w.line("br i1 " + capPos + ", label %" + binAlloc + ", label %" + binExist);
                label(binAlloc);
                auto allocSz = w.value("add i32 " + capIr + ", 8");
                auto newBin = w.value("call ptr @krnl_MMalloc(i32 " + allocSz + ")");
                w.line("store i32 1, ptr " + newBin + ", align 1");
                auto lenPtr = w.value("getelementptr i32, ptr " + newBin + ", i32 1");
                w.line("store i32 " + capIr + ", ptr " + lenPtr + ", align 1");
                auto payload = w.value("getelementptr i8, ptr " + newBin + ", i32 8");
                w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + payload + ", ptr " + rawPtr + ", i32 " + capIr + ", i1 false)");
                auto oldBin = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                w.line("call void @krnl_MFree(ptr " + oldBin + ")");
                w.line("store ptr " + newBin + ", ptr " + slot.ptr + ", align 1");
                w.line("store i32 1, ptr " + okSlot + ", align 4");
                w.line("br label %" + done);
                label(binExist);
            }
            auto oldBin = w.value("load ptr, ptr " + slot.ptr + ", align 1");
            auto hasOld = w.value("icmp ne ptr " + oldBin + ", null");
            const string binHasOld = fresh("rm_bin_old"), binCopyOld = fresh("rm_bin_copy");
            w.line("br i1 " + hasOld + ", label %" + binHasOld + ", label %" + done);
            label(binHasOld);
            auto lenPtr = w.value("getelementptr i32, ptr " + oldBin + ", i32 1");
            auto oldLen = w.value("load i32, ptr " + lenPtr + ", align 1");
            auto hasLen = w.value("icmp sgt i32 " + oldLen + ", 0");
            w.line("br i1 " + hasLen + ", label %" + binCopyOld + ", label %" + done);
            label(binCopyOld);
            auto payload = w.value("getelementptr i8, ptr " + oldBin + ", i32 8");
            w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + payload + ", ptr " + rawPtr + ", i32 " + oldLen + ", i1 false)");
            w.line("store i32 1, ptr " + okSlot + ", align 4");
            w.line("br label %" + done);
        } else {
            throw CompilationError({std::format(
                "错误(10052): “读自内存”的目标变量仅支持基本数值/逻辑/指针类型、字节集、字节型/数值数组或自定义数据类型。 {}",
                currentRow ? statementLocation(currentRow->offset) : std::string())});
        }

        label(done);
        return {u32(abi::sdt_bool), w.value("load i32, ptr " + okSlot + ", align 4")};
    }
    bool tryEmitWriteMemRecord(const std::vector<Argument> &args) {
        if (args.size() < 2 || args.size() > 3 || absentArgument(args[0]) || absentArgument(args[1]))
            return false;
        const auto peeked = peekVariableSlotType(args[0]);
        if (!peeked || !records.isNativeDllRecord(peeked->first))
            return false;
        auto slot = address(args[0]);
        auto dstAddr = cast(expr(args[1]), platformUInt);
        auto dstPtr = w.value("inttoptr " + string(scalarType(platformUInt)) + " " + dstAddr.ir + " to ptr");
        const bool hasCap = args.size() >= 3 && !absentArgument(args[2]);
        const string capIr = hasCap ? cast(expr(args[2]), abi::sdt_int).ir : string("-1");

        auto nonNull = w.value("icmp ne ptr " + dstPtr + ", null");
        string valid = nonNull;
        if (hasCap) {
            auto capUnlim = w.value("icmp eq i32 " + capIr + ", -1");
            auto capPos = w.value("icmp sgt i32 " + capIr + ", 0");
            auto capValid = w.value("or i1 " + capUnlim + ", " + capPos);
            valid = w.value("and i1 " + nonNull + ", " + capValid);
        }
        const string doWrite = fresh("wm_body"), done = fresh("wm_done");
        w.line("br i1 " + valid + ", label %" + doWrite + ", label %" + done);
        label(doWrite);

        records.require(slot.type);
        std::set<u32> parents;
        const auto lay = nativeDllLayout(slot.type, parents);
        if (!slot.isArray()) {
            auto managedObj = w.value("load ptr, ptr " + slot.ptr + ", align 1");
            auto objNonNull = w.value("icmp ne ptr " + managedObj + ", null");
            const string recLive = fresh("wm_rec_live");
            w.line("br i1 " + objNonNull + ", label %" + recLive + ", label %" + done);
            label(recLive);
            const string tmp = "%" + fresh("wm_rec_tmp");
            entry << "  " << tmp << " = alloca " << lay.llvmType
                  << ", align " << (std::max)(4u, lay.align) << "\n";
            const string szStr = to_string(lay.byteSize);
            w.line("call void @llvm.memset.p0.i32(ptr " + tmp + ", i8 0, i32 " + szStr + ", i1 false)");
            string scratch;
            dllFields(slot.type, managedObj, tmp, /*unpack=*/false, scratch, handlerEnc);
            string copyBytes = szStr;
            if (hasCap) {
                auto capNeg = w.value("icmp slt i32 " + capIr + ", 0");
                auto capOver = w.value("icmp sgt i32 " + capIr + ", " + szStr);
                auto useFull = w.value("or i1 " + capNeg + ", " + capOver);
                copyBytes = w.value("select i1 " + useFull + ", i32 " + szStr + ", i32 " + capIr);
            }
            w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + dstPtr + ", ptr " + tmp + ", i32 " + copyBytes + ", i1 false)");
            if (!scratch.empty())
                w.line("call void @easy_free_dll_scratch(ptr " + scratch + ")");
            w.line("br label %" + done);
        } else {
            auto array = w.value("load ptr, ptr " + slot.ptr + ", align 1");
            auto count = w.value("call i32 @easy_array_length(ptr " + array + ")");
            auto hasElems = w.value("icmp sgt i32 " + count + ", 0");
            const string arrLive = fresh("wm_rarr_live");
            w.line("br i1 " + hasElems + ", label %" + arrLive + ", label %" + done);
            label(arrLive);
            auto rank = w.value("load i32, ptr " + array + ", align 1");
            auto hdr = w.value("add i32 " + rank + ", 1");
            auto elements = w.value("getelementptr i32, ptr " + array + ", i32 " + hdr);
            auto totalBytes = w.value("mul i32 " + count + ", " + to_string(lay.byteSize));
            auto tmpBuf = w.value("call ptr @krnl_MMalloc(i32 " + totalBytes + ")");
            w.line("call void @llvm.memset.p0.i32(ptr " + tmpBuf + ", i8 0, i32 " + totalBytes + ", i1 false)");
            string scratch;
            dllRecordArray(slot.type, elements, tmpBuf, count, /*unpack=*/false, scratch, handlerEnc);
            string copyBytes = totalBytes;
            if (hasCap) {
                auto capNeg = w.value("icmp slt i32 " + capIr + ", 0");
                auto capOver = w.value("icmp sgt i32 " + capIr + ", " + totalBytes);
                auto useFull = w.value("or i1 " + capNeg + ", " + capOver);
                copyBytes = w.value("select i1 " + useFull + ", i32 " + totalBytes + ", i32 " + capIr);
            }
            w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + dstPtr + ", ptr " + tmpBuf + ", i32 " + copyBytes + ", i1 false)");
            w.line("call void @krnl_MFree(ptr " + tmpBuf + ")");
            if (!scratch.empty())
                w.line("call void @easy_free_dll_scratch(ptr " + scratch + ")");
            w.line("br label %" + done);
        }

        label(done);
        return true;
    }
    ScalarValue dllCall(u32 id, const std::vector<Argument> &arguments) {
        const auto decl = std::ranges::find(model.dllCommands, id, &program::DllCommand::id);
        if (decl == model.dllCommands.end() || decl->parameterCount != arguments.size())
            throw Incomplete{};
        if (decl->returnType && (!(decl->returnType & 0x80000000u) || decl->returnType == abi::sdt_bin))
            throw std::runtime_error("错误(10016): Dll命令的返回值不能设定为非系统基本数据类型或字节集型。");
        const auto &libName = decl->library;
        const auto explicitStatic = dllStaticLinkMode(decl->id, input);
        const bool staticExternal = explicitStatic.has_value() ? *explicitStatic : hasStaticLibrarySuffix(libName);
        const auto declarations = program::ReadDeclarations(decl->parametersRaw, decl->parameterCount, decl->name);
        if (!declarations) throw Incomplete{};
        auto resolveBoundaryEncoding = [&](u32 targetId, u32 ownerId,
                                           edk::attrs::BoundaryEncoding fallback) -> edk::attrs::BoundaryEncoding {
            if (!input.extendedAttributes) return fallback;
            for (const auto *ea : input.extendedAttributes->FindForTarget(targetId, ownerId)) {
                if (edk::attrs::matches_attr_name("边界编码", "boundary_encoding", ea->name)) {
                    if (const auto enc = edk::attrs::try_parse_boundary_encoding(
                            ea->value, edk::attrs::BoundaryEncoding::Utf8))
                        return *enc;
                }
            }
            return fallback;
        };
        const auto cmdEnc = resolveBoundaryEncoding(id, 0u, edk::attrs::BoundaryEncoding::Utf8);
        std::vector<string> values(arguments.size());
        struct Converted {
            u32 type;
            string managed, native, count;
            edk::attrs::BoundaryEncoding encoding = edk::attrs::BoundaryEncoding::Utf8;
        };
        struct TextWriteBack { string slotPtr, nativeBuf; edk::attrs::BoundaryEncoding encoding; };
        struct TextArrayWriteBack { string easyArr, flatNative; edk::attrs::BoundaryEncoding encoding; };
        std::vector<Converted> converted;
        std::vector<TextWriteBack> textWriteBacks;
        std::vector<TextArrayWriteBack> textArrayWriteBacks;
        std::vector<string> nativeBuffers;
        string scratch;
        for (size_t i = arguments.size(); i-- > 0;) {
            const u32 paramId = (*declarations)[i].id;
            const auto paramEnc = resolveBoundaryEncoding(paramId, id, cmdEnc);
            const auto &body = (*declarations)[i].body;
            if (body.size() < 7 || body[6]) throw Incomplete{};
            const auto declaredType = ReadU32At(body, 0);
            const auto type = declaredType ? declaredType : u32(abi::sdt_int);
            const auto flags = ReadU16At(body, 4);
            if (flags & ~10u) throw Incomplete{};
            const auto &arg = arguments[i];
            if (!flags && (type == abi::sdt_int || type == abi::sdt_all ||
                           type == platformInt || type == platformUInt) &&
                arg.kind == Argument::Kind::Call &&
                keyword(arg,ReservedCode::ClassSelf) && arg.args.empty() && arg.accessors.empty() && arg.receiver.empty()) {
                if (!model.FindAssembly(method.assembly)->IsClass()) throw Incomplete{};
                values[i] = "ptr %self";
                continue;
            }
            if (flags & 8) {
                if (arg.token == TokenByte(Token::ArrayLiteralBegin) && !recordType(type)) {
                    const u32 element = type == abi::sdt_all ? literalArrayType(arg) : type;
                    const string ty = scalarType(element);
                    auto tmp = "%" + fresh("dll_array");
                    entry << "  " << tmp << " = alloca " << ty << ", i32 " << arg.args.size() << ", align " << stackAlign() << "\n";
                    for (size_t j = 0; j < arg.args.size(); ++j) {
                        auto value = cast(expr(arg.args[j]), element);
                        if (element == abi::sdt_text && paramEnc != edk::attrs::BoundaryEncoding::Utf8) {
                            auto nativeBuf = encodeBoundaryText(value.ir, "0", paramEnc);
                            nativeBuffers.push_back(nativeBuf);
                            value.ir = nativeBuf;
                        } else if (ownedType(element)) {
                            // A DLL can change either the payload or the temporary pointer table.
                            value.ir = copyValue(value);
                            temporaries.push_back(value.ir);
                            if (element == abi::sdt_bin) value.ir = dllBinaryPayload(value.ir);
                        }
                        auto cell = w.value("getelementptr " + ty + ", ptr " + tmp + ", i32 " + to_string(j));
                        w.line("store " + ty + " " + value.ir + ", ptr " + cell + ", align 1");
                    }
                    values[i] = "ptr " + tmp;
                    continue;
                }
                const auto slot = address(arguments[i]);
                if (!slot.isArray() || (type != abi::sdt_all && type != slot.type)) throw Incomplete{};
                auto array = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                if (slot.type == abi::sdt_bin) {
                    auto data = w.value("call ptr @easy_dll_binary_array(ptr " + array + ")");
                    values[i] = "ptr " + data;
                    nativeBuffers.push_back(data);
                    continue;
                }
                if (slot.type == abi::sdt_text && paramEnc != edk::attrs::BoundaryEncoding::Utf8) {
                    records.usedBoundaryEncoding = true;
                    const u32 cp = boundaryEncodingCp(paramEnc);
                    auto flat = w.value("call ptr @easy_dll_text_array_utf8_to_native(ptr " + array + ", i32 " + to_string(cp) + ")");
                    values[i] = "ptr " + flat;
                    textArrayWriteBacks.push_back({array, flat, paramEnc});
                    continue;
                }
                auto rank = w.value("load i32, ptr " + array + ", align 1");
                auto offset = w.value("add i32 " + rank + ", 1");
                auto elements = w.value("getelementptr i32, ptr " + array + ", i32 " + offset);
                if (!recordType(slot.type)) values[i] = "ptr " + elements;
                else if (isCoreVariant(slot.type)) {
                    const string varTy = target.is64Bit() ? "[3 x i64]" : "[2 x i64]";
                    auto count = w.value("call i32 @easy_array_length(ptr " + array + ")");
                    auto extent = w.value("getelementptr " + varTy + ", ptr null, i32 " + count);
                    auto size = w.value("ptrtoint ptr " + extent + " to i32");
                    auto buffer = w.value("call ptr @krnl_MMalloc(i32 " + size + ")");
                    dllVariantArray(elements, buffer, count, false);
                    converted.push_back({slot.type, elements, buffer, count, paramEnc});
                    values[i] = "ptr " + buffer;
                } else {
                    std::set<u32> parents;
                    const auto lay = nativeDllLayout(slot.type, parents);
                    auto count = w.value("call i32 @easy_array_length(ptr " + array + ")");
                    auto size = w.value("mul i32 " + count + ", " + to_string(lay.byteSize));
                    auto buffer = w.value("call ptr @krnl_MMalloc(i32 " + size + ")");
                    if (lay.hasPadding)
                        w.line("call void @llvm.memset.p0.i32(ptr " + buffer + ", i8 0, i32 " + size + ", i1 false)");
                    dllRecordArray(slot.type, elements, buffer, count, false, scratch, paramEnc);
                    converted.push_back({slot.type, elements, buffer, count, paramEnc});
                    values[i] = "ptr " + buffer;
                }
                continue;
            }
            auto marshalUserRecord = [&](u32 recType, const string &managedPtr,
                                         edk::attrs::BoundaryEncoding enc) -> string {
                records.require(recType);
                std::set<u32> parents;
                const auto lay = nativeDllLayout(recType, parents);
                const auto &fields = records.layout(recType).fields;
                const bool needTextEnc =
                    enc != edk::attrs::BoundaryEncoding::Utf8 && records.recordContainsText(recType);
                const bool convert = target.is64Bit() || target.isElf() || lay.hasCustomPack || lay.hasPadding || needTextEnc || std::ranges::any_of(fields, [this](const auto &f) {
                    return f.dimensions || (f.flags & 2) || recordType(f.type) || f.type == abi::sdt_bin ||
                           f.type == abi::sdt_byte || f.type == abi::sdt_short || f.type == abi::sdt_uint16;
                });
                if (convert) {
                    auto tmp = "%" + fresh("dll_record");
                    entry << "  " << tmp << " = alloca " << lay.llvmType
                          << ", align " << (std::max)(4u, lay.align) << "\n";
                    if (lay.hasPadding)
                        w.line("call void @llvm.memset.p0.i32(ptr " + tmp + ", i8 0, i32 " + to_string(lay.byteSize) + ", i1 false)");
                    dllFields(recType, managedPtr, tmp, false, scratch, enc);
                    converted.push_back({recType, managedPtr, tmp, {}, enc});
                    return tmp;
                }
                return managedPtr;
            };
            if (type == abi::sdt_all) {
                if (arguments[i].kind == Argument::Kind::Variable && !unitProperty(arguments[i])) {
                    auto slot = address(arguments[i]);
                    if (slot.isArray()) {
                        auto array = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                        if (slot.type == abi::sdt_text && paramEnc != edk::attrs::BoundaryEncoding::Utf8) {
                            records.usedBoundaryEncoding = true;
                            const u32 cp = boundaryEncodingCp(paramEnc);
                            auto flat = w.value("call ptr @easy_dll_text_array_utf8_to_native(ptr " + array + ", i32 " + to_string(cp) + ")");
                            values[i] = "ptr " + flat;
                            textArrayWriteBacks.push_back({array, flat, paramEnc});
                            continue;
                        }
                        if (isCoreVariant(slot.type)) {
                            const string varTy = target.is64Bit() ? "[3 x i64]" : "[2 x i64]";
                            auto rank = w.value("load i32, ptr " + array + ", align 1");
                            auto header = w.value("add i32 " + rank + ", 1");
                            auto elements = w.value("getelementptr i32, ptr " + array + ", i32 " + header);
                            auto count = w.value("call i32 @easy_array_length(ptr " + array + ")");
                            auto extent = w.value("getelementptr " + varTy + ", ptr null, i32 " + count);
                            auto size = w.value("ptrtoint ptr " + extent + " to i32");
                            auto buffer = w.value("call ptr @krnl_MMalloc(i32 " + size + ")");
                            dllVariantArray(elements, buffer, count, false);
                            converted.push_back({slot.type, elements, buffer, count, paramEnc});
                            values[i] = "ptr " + buffer;
                            continue;
                        }
                        if (edk::ids::KindByte(slot.type) == 0x41u &&
                            paramEnc != edk::attrs::BoundaryEncoding::Utf8 &&
                            records.recordContainsText(slot.type)) {
                            std::set<u32> parents;
                            auto packed = nativeDllType(slot.type, parents);
                            auto rank = w.value("load i32, ptr " + array + ", align 1");
                            auto header = w.value("add i32 " + rank + ", 1");
                            auto elements = w.value("getelementptr i32, ptr " + array + ", i32 " + header);
                            auto count = w.value("call i32 @easy_array_length(ptr " + array + ")");
                            auto extent = w.value("getelementptr " + packed + ", ptr null, i32 " + count);
                            auto size = w.value("ptrtoint ptr " + extent + " to i32");
                            auto buffer = w.value("call ptr @krnl_MMalloc(i32 " + size + ")");
                            dllRecordArray(slot.type, elements, buffer, count, false, scratch, paramEnc);
                            converted.push_back({slot.type, elements, buffer, count, paramEnc});
                            values[i] = "ptr " + buffer;
                            continue;
                        }
                        auto rank = w.value("load i32, ptr " + array + ", align 1");
                        auto header = w.value("add i32 " + rank + ", 1");
                        values[i] = "ptr " + w.value("getelementptr i32, ptr " + array + ", i32 " + header);
                        continue;
                    }
                    if ((flags & 2) && slot.type == abi::sdt_text &&
                        paramEnc != edk::attrs::BoundaryEncoding::Utf8) {
                        auto cur = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                        auto minCap = w.value("call i32 @easy_dll_text_min_cap(ptr " + cur + ")");
                        auto nativeBuf = encodeBoundaryText(cur, minCap, paramEnc);
                        values[i] = "ptr " + nativeBuf;
                        textWriteBacks.push_back({slot.ptr, nativeBuf, paramEnc});
                        continue;
                    }
                    if ((flags & 2) && slot.type != abi::sdt_text) {
                        if (recordType(slot.type)) {
                            auto object = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                            values[i] = "ptr " + (edk::ids::KindByte(slot.type) == 0x41
                                                      ? marshalUserRecord(slot.type, object, paramEnc)
                                                      : object);
                        } else {
                            values[i] = "ptr " + slot.ptr;
                        }
                        continue;
                    }
                }
                auto v = expr(arguments[i]);
                if ((flags & 2) && v.type != abi::sdt_text) {
                    if (recordType(v.type)) {
                        values[i] = "ptr " + (edk::ids::KindByte(v.type) == 0x41
                                                  ? marshalUserRecord(v.type, v.ir, paramEnc)
                                                  : v.ir);
                        continue;
                    }
                    throw Incomplete{};
                }
                if (v.type == abi::sdt_text && paramEnc != edk::attrs::BoundaryEncoding::Utf8) {
                    auto nativeBuf = encodeBoundaryText(v.ir, "0", paramEnc);
                    nativeBuffers.push_back(nativeBuf);
                    values[i] = "ptr " + nativeBuf;
                    continue;
                }
                if (edk::ids::KindByte(v.type) == 0x41u &&
                    paramEnc != edk::attrs::BoundaryEncoding::Utf8 &&
                    records.recordContainsText(v.type)) {
                    values[i] = "ptr " + marshalUserRecord(v.type, v.ir, paramEnc);
                    continue;
                }
                values[i] = string(scalarType(v.type)) + " " + v.ir;
                continue;
            }
            if (type == abi::sdt_bin) {
                auto value = cast(expr(arguments[i]), type);
                values[i] = "ptr " + dllBinaryPayload(value.ir);
                continue;
            }
            if (records.isNativeDllRecord(type)) {
                auto raw = expr(arguments[i]);
                if (raw.type != type && records.isNativeDllRecord(raw.type)) {
                    values[i] = "ptr " + marshalUserRecord(raw.type, raw.ir, paramEnc);
                    continue;
                }
                auto value = cast(std::move(raw), type);
                values[i] = "ptr " + marshalUserRecord(type, value.ir, paramEnc);
                continue;
            }
            if (type == abi::sdt_text && paramEnc != edk::attrs::BoundaryEncoding::Utf8) {
                if ((flags & 2) && arguments[i].kind == Argument::Kind::Variable && !unitProperty(arguments[i])) {
                    const auto slot = address(arguments[i]);
                    if (!slot.isArray() && slot.type == abi::sdt_text) {
                        auto cur = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                        auto minCap = w.value("call i32 @easy_dll_text_min_cap(ptr " + cur + ")");
                        auto nativeBuf = encodeBoundaryText(cur, minCap, paramEnc);
                        values[i] = "ptr " + nativeBuf;
                        textWriteBacks.push_back({slot.ptr, nativeBuf, paramEnc});
                        continue;
                    }
                }
                auto value = cast(expr(arguments[i]), type);
                auto nativeBuf = encodeBoundaryText(value.ir, "0", paramEnc);
                nativeBuffers.push_back(nativeBuf);
                values[i] = "ptr " + nativeBuf;
                continue;
            }
            // Win32 / C DLL 参数中，逻辑型与整型同为整数 ABI（如 BOOL / bInheritHandle），
            // 兼容原版 e.exe 在 DLL 实参位置允许 逻辑型 <-> 整型 隐式转换。
            auto dllCast = [&](ScalarValue raw, u32 targetType) -> ScalarValue {
                if (raw.type == abi::sdt_bool && integerRange(targetType).bits) {
                    auto norm = w.value("icmp ne i32 " + raw.ir + ", 0");
                    auto asInt = w.value("zext i1 " + norm + " to i32");
                    return cast({abi::sdt_int, asInt}, targetType);
                }
                if (targetType == abi::sdt_bool && integerRange(raw.type).bits) {
                    auto norm = w.value(string("icmp ne ") + scalarType(raw.type) + " " + raw.ir + ", 0");
                    return {abi::sdt_bool, w.value("zext i1 " + norm + " to i32")};
                }
                return cast(std::move(raw), targetType);
            };
            if ((flags & 2) && type != abi::sdt_text) {
                if (arguments[i].kind != Argument::Kind::Variable || unitProperty(arguments[i])) {
                    auto value = dllCast(expr(arguments[i]), type);
                    if (recordType(type)) {
                        values[i] = "ptr " + value.ir;
                        continue;
                    }
                    auto tmp = "%" + fresh("dll_reference");
                    entry << "  " << tmp << " = alloca " << scalarType(type) << ", align " << stackAlign() << "\n";
                    w.line("store " + string(scalarType(type)) + " " + value.ir + ", ptr " + tmp + ", align 1");
                    values[i] = "ptr " + tmp;
                    continue;
                }
                const auto slot = address(arguments[i]);
                if (slot.isArray()) throw Incomplete{};
                if (slot.type == type) {
                    if (recordType(type)) {
                        // A managed record is stored behind a pointer slot.  A
                        // native reference parameter (e.g. CreateStreamOnHGlobal's
                        // IStream** argument) wants the record itself — the same
                        // address the Easy original calls m_pCompoundData — not
                        // the address of our pointer slot.  Passing slot.ptr made
                        // the API overwrite the slot with IStream*, after which
                        // 对象.清除 released the interface vtable as a COM object.
                        auto object = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                        values[i] = "ptr " + object;
                    } else values[i] = "ptr " + slot.ptr;
                }
                else if (records.isNativeDllRecord(slot.type) &&
                         (type == abi::sdt_int || type == abi::sdt_ptr || type == abi::sdt_int64)) {
                    auto object = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                    values[i] = "ptr " + marshalUserRecord(slot.type, object, paramEnc);
                } else {
                    auto actual = w.value("load " + string(scalarType(slot.type)) + ", ptr " + slot.ptr + ", align 1");
                    auto v = dllCast({slot.type,actual},type);
                    if (recordType(type)) {
                        values[i] = "ptr " + v.ir;
                    } else {
                        auto tmp = "%" + fresh("dll_coerced");
                        entry << "  " << tmp << " = alloca " << scalarType(type) << ", align " << stackAlign() << "\n";
                        w.line("store " + string(scalarType(type)) + " " + v.ir + ", ptr " + tmp + ", align 1");
                        values[i] = "ptr " + tmp;
                    }
                }
            } else {
                auto raw = expr(arguments[i]);
                if (records.isNativeDllRecord(raw.type) &&
                    (type == abi::sdt_int || type == abi::sdt_ptr || type == abi::sdt_int64)) {
                    values[i] = "ptr " + marshalUserRecord(raw.type, raw.ir, paramEnc);
                    continue;
                }
                auto value = dllCast(std::move(raw), type);
                values[i] = string(scalarType(type)) + " " + value.ir;
            }
        }
        string fn, args;
        const auto rawDllCc = dllCallingConventionMode(decl->id, input);
        const auto effectiveDllCc =
            (rawDllCc == edk::attrs::CallingConvention::Default && decl->api.starts_with('@'))
                ? edk::attrs::CallingConvention::Cdecl
                : rawDllCc;
        const string convention = callingConventionIr(effectiveDllCc);
        for (const auto &v : values) args += (args.empty() ? "" : ", ") + v;
        const string decArgs = decorateCallingConventionArgs(args, effectiveDllCc);
        if (staticExternal) {
            const auto rawApi = decl->api.empty() ? decl->name : decl->api;
            auto symbol = target.isWindows() ? text::Utf8ToGbk(rawApi) : rawApi;
            if (symbol.starts_with('@') &&
                (rawDllCc == edk::attrs::CallingConvention::Default ||
                 rawDllCc == edk::attrs::CallingConvention::Cdecl))
                symbol.erase(0, 1);
            if (symbol.empty()) throw Incomplete{};
            // 含 '@' 的显式修饰名（如 _foo@8 / @foo@8 / foo@@8）或旧工程未写 @静态调用 且以 '_' 开头的
            // Win32 x86 原始 COFF 符号，保留 LLVM \x01 原样字面量；其余普通 C 符号交由 LLVM 按平台与调用约定自动修饰。
            const bool rawDecorated =
                symbol.find('@') != string::npos ||
                (target.usesX86Stdcall() && !explicitStatic.value_or(false) && symbol.starts_with('_'));
            fn = rawDecorated
                ? ("@\"" + llvmBytes("\x01" + symbol) + "\"")
                : ("@\"" + llvmBytes(symbol) + "\"");
            string types;
            for (const auto &v : values) types += (types.empty() ? "" : ", ") + v.substr(0,v.find(' '));
            const string decTypes = decorateCallingConventionArgs(types, effectiveDllCc);
            auto signature = "declare " + convention + scalarType(decl->returnType) + " " + fn + "(" + decTypes + ")";
            auto [it, inserted] = externalDeclarations.emplace(fn,signature);
            if (!inserted && it->second != signature) throw Incomplete{};
            if (!libName.empty() &&
                std::ranges::find(staticLibraryLists, libName) == staticLibraryLists.end())
                staticLibraryLists.push_back(libName);
        } else {
            auto it = std::ranges::find(dllIds, id);
            size_t index = it - dllIds.begin();
            if (it == dllIds.end()) dllIds.push_back(id);
            const char *resolver = (target.is64Bit() || target.isElf()) ? "krnl_ResolveDllCommand" : "_GetDllCmdAdr";
            fn = w.value("call ptr @" + string(resolver) + "(i32 " + to_string(index) + ")");
        }
        string call = "call " + convention + scalarType(decl->returnType) + " " + fn + "(" + decArgs + ")";
        string result;
        if (decl->returnType) result = w.value(call);
        else w.line(call);
        captureSourceType();
        for (const auto &c : converted) {
            if (c.count.empty()) dllFields(c.type, c.managed, c.native, true, scratch, c.encoding);
            else if (isCoreVariant(c.type)) {
                dllVariantArray(c.managed, c.native, c.count, true);
                w.line("call void @krnl_MFree(ptr " + c.native + ")");
            } else {
                dllRecordArray(c.type, c.managed, c.native, c.count, true, scratch, c.encoding);
                w.line("call void @krnl_MFree(ptr " + c.native + ")");
            }
        }
        if (!scratch.empty()) w.line("call void @easy_free_dll_scratch(ptr " + scratch + ")");
        for (const auto &wb : textWriteBacks) {
            auto isNull = w.value("icmp eq ptr " + wb.nativeBuf + ", null");
            auto doWb = fresh("dll_text_wb"), doneWb = fresh("dll_text_wb_done");
            w.line("br i1 " + isNull + ", label %" + doneWb + ", label %" + doWb);
            label(doWb);
            auto utf8New = decodeBoundaryText(wb.nativeBuf, wb.encoding);
            auto oldVal = w.value("load ptr, ptr " + wb.slotPtr + ", align 1");
            w.line("call void @easy_boundary_free_text(ptr " + oldVal + ")");
            w.line("store ptr " + utf8New + ", ptr " + wb.slotPtr + ", align 1");
            w.line("call void @easy_boundary_free_text(ptr " + wb.nativeBuf + ")");
            w.line("br label %" + doneWb);
            label(doneWb);
        }
        for (const auto &wb : textArrayWriteBacks) {
            const u32 cp = boundaryEncodingCp(wb.encoding);
            w.line("call void @easy_dll_text_array_writeback_and_free(ptr " + wb.easyArr + ", ptr " + wb.flatNative +
                   ", i32 " + to_string(cp) + ")");
        }
        for (const auto &buffer : nativeBuffers) w.line("call void @krnl_MFree(ptr " + buffer + ")");
        if (!decl->returnType) return {0, {}};
        ScalarValue value{decl->returnType, result};
        if (value.type == abi::sdt_text) {
            value.ir = (cmdEnc == edk::attrs::BoundaryEncoding::Utf8)
                ? copyValue(value)
                : decodeBoundaryText(value.ir, cmdEnc);
            temporaries.push_back(value.ir);
        }
        return value;
    }
    string sourceArgumentWord(const Argument &arg) {
        if (arg.kind == Argument::Kind::Variable && arg.accessors.empty()) {
            auto it = locals.find(arg.id);
            if (it != locals.end() && it->second.type == abi::sdt_all && !it->second.isArray() && it->second.borrowed)
                return w.value("load i32, ptr " + it->second.ptr + ", align 1");
        }
        auto value = expr(arg);
        if (scalarType(value.type) == std::string_view("ptr"))
            return w.value("ptrtoint ptr " + value.ir + " to i32");
        return w.value("extractvalue %easy_any " + cast(value,abi::sdt_all).ir + ", 0");
    }
    ScalarValue userCall(u32 id, const std::vector<Argument> &arguments, const Argument *receiver, u16 flags) {
        const auto *calleeHandler = model.FindHandler(id);
        if (!calleeHandler) throw Incomplete{};
        if (target.supportsInlineX86Asm() && records.hasMachineCode(*calleeHandler))
            callsMachineCode = true;
        for (size_t i = calleeHandler->argumentVariables.size(); i < arguments.size(); ++i)
            if (!absentArgument(arguments[i])) throw Incomplete{};
        records.requireMethod(id);
        const bool classMethod = records.classes.Find(calleeHandler->assembly) && edk::ids::AssemblyKindOf(calleeHandler->assembly) == edk::ids::AssemblyKind::Class;
        const bool virtualCall = classMethod &&
                                 (receiver || (!(flags & 0x10) && method.assembly == calleeHandler->assembly));
        const bool raw = !virtualCall && records.rawAnyParameters(*calleeHandler);
        const auto &formals = calleeHandler->argumentVariables;
        std::vector<string> values(formals.size());
        const size_t firstArgument = pendingArguments.size();
        for (size_t i = formals.size(); i-- > 0;) {
            const auto &param = formals[i];
            bool absent = i >= arguments.size() || absentArgument(arguments[i]);
            const bool indirect = indirectParam(param);
            if (absent && !(param.flags & 4) && !param.name.empty()) throw Incomplete{};
            size_t unitNext = 0;
            const auto *directUnit = !absent ? unitReference(arguments[i], unitNext) : nullptr;
            const bool isDirectUnitRef = directUnit && unitNext == arguments[i].accessors.size();
            std::optional<Local> reference;
            if (indirect && !absent && arguments[i].kind == Argument::Kind::Variable &&
                !units.contains(arguments[i].id) && !unitProperty(arguments[i]))
                reference = address(arguments[i]);
            const bool coercedReference = reference && param.type != abi::sdt_all &&
                reference->type != param.type && !records.derives(reference->type, param.type);
            if (reference && (reference->isArray() != bool(param.flags & 8) ||
                              (reference->isArray() && coercedReference)))
                throw Incomplete{};
            if (indirect && (!reference || coercedReference)) {
                // 原版 e.exe (0x433373–0x4333B6)：严格传址模式下允许把同类型资源常量（#常量）
                // 直接以静态持久槽地址传给“参考”形参（如 SetType(#文本常量) 后 _取指针文本）。
                const bool projectConstantByRef = !coercedReference && !absent && (param.flags & 2) &&
                    !(param.flags & 8) && param.type != abi::sdt_all &&
                    arguments[i].kind == Argument::Kind::Constant &&
                    arguments[i].token == TokenByte(Token::ProjectConstant) &&
                    arguments[i].accessors.empty();
                if (projectConstantByRef) {
                    const auto actual = expr(arguments[i]);
                    if (actual.type == param.type) {
                        const string slot = "@easy_const_byref_" + to_string(addressConstants.size());
                        addressConstants.push_back(slot + " = internal global " +
                                                   string(scalarType(actual.type)) + " " + actual.ir + ", align 4\n");
                        values[i] = "ptr " + slot;
                        if (param.flags & 4) values[i] += ", i32 1";
                        continue;
                    }
                }
                // 原版 e.exe 允许把窗口/窗口组件直接传给对应窗口组件类型的“参考”形参（底层以 8 字节句柄槽传递）。
                const bool windowUnitByRef = !coercedReference && isDirectUnitRef && (param.flags & 2) &&
                    !(param.flags & 8) &&
                    (param.type == directUnit->type ||
                     ((param.type == 0x10003 || isCoreMenu(param.type)) && windowUnitType(directUnit->type)) ||
                     param.type == abi::sdt_all);
                // 原版 e.exe 允许把字面量/右值传给非数组“通用型, 参考”形参（如 STDCALL_1_STR(fn, "ucrtbase.dll")、
                // 白银::取文本长度s("abc")），按实参类型物化临时槽并传槽地址；显式强类型“参考”形参仍执行 10165 检查。
                const bool anyScalarByRef = !coercedReference && !absent && (param.flags & 2) &&
                    !(param.flags & 8) && param.type == abi::sdt_all;
                // 预编译 .ec 模块内部子程序（如精易模块 11.1.5 里的 文本_取随机字符 -> 取指针_文本型("0123456789")）
                // 已由模块作者编译完成，原版 e.exe 不会在宿主工程里对其二次套用宿主严格传址检查。
                const bool importedModuleHandler =
                    input.importedHandlerModules && input.importedHandlerModules->contains(method.id);
                // A temporary has no caller variable to receive the callee's write-back.
                if ((param.flags & 2) && !absent && !windowUnitByRef && !anyScalarByRef &&
                    !importedModuleHandler && input.settings.rawByRefPassing == 0) {
                    const string paramLabel = param.name.empty()
                        ? std::format("第 {} 个参数", i + 1)
                        : std::format("第 {} 个参数“{}”", i + 1, param.name);
                    throw std::runtime_error(std::format(
                        "错误(10165): 所指定参数需要以“参考”方式传递，但是此处无法将所提供参数的地址传递过去。"
                        "（调用 {} 的{}；若需兼容旧源码，可在编译选项中关闭“严格参数参考传递检查”或传入 --no-check-byref） {}",
                        calleeHandler->name.empty() ? std::format("0x{:08X}", calleeHandler->id) : calleeHandler->name,
                        paramLabel,
                        statementLocation(currentRow ? currentRow->offset : runtimeOffset)));
                }
                if (param.flags & 8) {
                    auto tmp = arrayArgument(param.type,absent ? nullptr : &arguments[i]);
                    pendingArguments.push_back({param.type, tmp, true});
                    values[i] = "ptr " + tmp;
                    if (param.flags & 4) values[i] += absent ? ", i32 0" : ", i32 1";
                    continue;
                }
                auto tmp = "%" + fresh("arg_slot");
                ScalarValue actual{};
                if (coercedReference) {
                    // A coercion passes a temporary slot, so the callee cannot write back.
                    actual = {reference->type, w.value("load " + string(scalarType(reference->type)) +
                                                       ", ptr " + reference->ptr + ", align 1")};
                } else if (!absent) {
                    actual = expr(arguments[i]);
                }
                const u32 type = param.type == abi::sdt_all && !absent ? actual.type : param.type;
                const u32 slotAlign = irBytes(scalarType(type)) >= 8 ? 8u : 4u;
                entry << "  " << tmp << " = alloca " << scalarType(type) << ", align " << slotAlign << "\n";
                if (absent && recordType(type)) {
                    records.require(type);
                    w.line("call void @" + recordOp("new", type) + "(ptr " + tmp + ")");
                } else {
                    auto converted = absent ? ScalarValue{} : cast(actual, type);
                    const bool canSteal = !absent && (recordType(type) || ownedType(type));
                    const string value = absent ? "zeroinitializer"
                                                : (canSteal ? takeOrCopyValue(converted) : copyValue(converted));
                    w.line("store " + string(scalarType(type)) + " " + value + ", ptr " + tmp + ", align 1");
                }
                if (recordType(type) || ownedType(type) || type == abi::sdt_all)
                    pendingArguments.push_back({type, tmp, false});
                values[i] = "ptr " + tmp;
            } else if (raw && param.type == abi::sdt_all && !indirect) {
                if ((param.flags & 4) && !absent && records.rawAnyOptional8Byte(*calleeHandler)) {
                    // Original e.exe passes 8-byte scalars (int64/uint64/double/DateTime) across
                    // BOTH DWORD slots of an optional by-value 通用型 parameter in native-asm
                    // helpers without 是否为空 (e.g. 取高位_8字节 / 取低位_8字节: [esp+4]=lo32,
                    // [esp+8]=hi32, ret 8), while 4-byte/pointer/windowUnit/borrowed-any values
                    // pass [word0, present=1].
                    if (arguments[i].kind == Argument::Kind::Variable && arguments[i].accessors.empty()) {
                        auto it = locals.find(arguments[i].id);
                        if (it != locals.end() && it->second.type == abi::sdt_all && !it->second.isArray() && it->second.borrowed) {
                            const string word0 = w.value("load i32, ptr " + it->second.ptr + ", align 1");
                            values[i] = "i32 " + word0 + ", i32 1";
                            continue;
                        }
                    }
                    auto value = expr(arguments[i]);
                    const bool is8Scalar =
                        value.type == abi::sdt_int64 || value.type == abi::sdt_uint64 ||
                        value.type == abi::sdt_double || value.type == abi::sdt_date_time;
                    if (is8Scalar) {
                        const std::string_view ty = scalarType(value.type);
                        const string bits = (ty == "double")
                            ? w.value("bitcast double " + value.ir + " to i64") : value.ir;
                        const string lo = w.value("trunc i64 " + bits + " to i32");
                        const string shifted = w.value("lshr i64 " + bits + ", 32");
                        const string hi = w.value("trunc i64 " + shifted + " to i32");
                        values[i] = "i32 " + lo + ", i32 " + hi;
                        continue;
                    }
                    if (value.type == abi::sdt_all) {
                        const string lo = w.value("extractvalue %easy_any " + value.ir + ", 0");
                        const string hi = w.value("extractvalue %easy_any " + value.ir + ", 1");
                        const string tag = w.value("extractvalue %easy_any " + value.ir + ", 2");
                        const string isI64 = w.value("icmp eq i32 " + tag + ", " + to_string(static_cast<i32>(abi::sdt_int64)));
                        const string isU64 = w.value("icmp eq i32 " + tag + ", " + to_string(static_cast<i32>(abi::sdt_uint64)));
                        const string isDbl = w.value("icmp eq i32 " + tag + ", " + to_string(static_cast<i32>(abi::sdt_double)));
                        const string isDt  = w.value("icmp eq i32 " + tag + ", " + to_string(static_cast<i32>(abi::sdt_date_time)));
                        const string m1 = w.value("or i1 " + isI64 + ", " + isU64);
                        const string m2 = w.value("or i1 " + isDbl + ", " + isDt);
                        const string is8 = w.value("or i1 " + m1 + ", " + m2);
                        const string word1 = w.value("select i1 " + is8 + ", i32 " + hi + ", i32 1");
                        values[i] = "i32 " + lo + ", i32 " + word1;
                        continue;
                    }
                    const std::string_view ty = scalarType(value.type);
                    const string word0 = (ty == "ptr")
                        ? w.value("ptrtoint ptr " + value.ir + " to i32")
                        : w.value("extractvalue %easy_any " + cast(value, abi::sdt_all).ir + ", 0");
                    values[i] = "i32 " + word0 + ", i32 1";
                    continue;
                }
                values[i] = "i32 " + (absent ? string("0") : sourceArgumentWord(arguments[i]));
            } else if (absent) {
                values[i] = string(indirect ? "ptr" : scalarType(param.type)) + " zeroinitializer";
            } else if (indirect) {
                values[i] = "ptr " + reference->ptr;
            } else {
                auto v = implicitIntegerCast(expr(arguments[i]),param.type,currentRow ? currentRow->offset : runtimeOffset);
                values[i] = string(scalarType(param.type)) + " " + v.ir;
            }
            if (param.flags & 4) values[i] += absent ? ", i32 0" : ", i32 1";
        }
        string args, callee = "@" + scalarName(id);
        if (classMethod) {
            Local slot{method.assembly, 0, "%self", true};
            if (receiver && receiver->kind == Argument::Kind::Call && receiver->accessors.empty()) {
                auto value = expr(*receiver);
                if (!recordType(value.type)) throw Incomplete{};
                auto tmp = "%" + fresh("receiver");
                entry << "  " << tmp << " = alloca ptr, align 4\n";
                w.line("store ptr " + value.ir + ", ptr " + tmp + ", align 1");
                slot = {value.type,0,tmp,true};
            } else if (receiver) slot = address(*receiver);
            if (!records.derives(slot.type, calleeHandler->assembly)) throw Incomplete{};
            args = "ptr " + slot.ptr;
            // NativeEmitInternalCall dispatches explicit receivers virtually, but calls an implicit base directly.
            if (virtualCall) {
                const auto targets = records.classes.VirtualTargets(slot.type, id);
                for (auto implementation : targets)
                    records.requireMethod(implementation);
                const bool canDevirt = targets.size() == 1 &&
                    !target.isDllLike() && !target.isStaticLib() && !target.isEpk() && !records.hostBoundary;
                const auto *soleImpl = canDevirt ? model.FindHandler(targets[0]) : nullptr;
                if (soleImpl && !records.rawAnyParameters(*soleImpl)) {
                    callee = "@" + scalarName(targets[0]);
                } else {
                    auto object = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                    auto table = w.value("load ptr, ptr " + object + ", align 1");
                    auto index = records.virtualSlot(calleeHandler->assembly, id);
                    auto cell = w.value("getelementptr ptr, ptr " + table + ", i32 " + to_string(index));
                    callee = w.value("load ptr, ptr " + cell + ", align 1");
                }
            }
        } else if (receiver) throw Incomplete{};
        for (const auto &v : values) args += (args.empty() ? "" : ", ") + v;
        const bool calleeAsync = !virtualCall && isAsyncHandler(*calleeHandler, input);
        const bool calleeFallible = !virtualCall && isFallibleHandler(*calleeHandler, input);
        string callErrSlot;
        if (!calleeAsync && calleeFallible) {
            const string ety = errorRecordTy();
            callErrSlot = "%" + fresh("call_err");
            entry << "  " << callErrSlot << " = alloca " << ety << ", align " << stackAlign() << "\n";
            w.line("store " + ety + " zeroinitializer, ptr " + callErrSlot + ", align 1");
            if (!args.empty()) args += ", ";
            args += "ptr " + callErrSlot;
        }
        const u32 effectiveRetType = calleeAsync ? u32(abi::sdt_int64) : calleeHandler->resultType;
        const string callRetTy = calleeAsync ? string("i64") : string(userReturnType(effectiveRetType));
        // x86 置入代码里的通用指针调用器（如 `leave; pop eax; xchg [esp], eax; jmp eax`）可能按目标真实
        // 实参个数 pop 栈，少于声明形参字节数；调用前后用内联汇编保存并复位 ESP，防止 LLVM -O2 删掉复位指令导致返回踩坏栈帧。
        const bool guardNativeSp = target.supportsInlineX86Asm() && !virtualCall &&
                                   records.hasMachineCode(*calleeHandler);
        string savedSp;
        if (guardNativeSp)
            savedSp = w.value("call i32 asm sideeffect \"movl %esp, $0\", \"=r\"()");
        const char *callCc = virtualCall ? userCallingConvention() : records.handlerCallingConvention(*calleeHandler);
        const string decCallArgs = virtualCall ? args : records.decorateHandlerArgs(*calleeHandler, args);
        const string call = string("call ") + callCc + callRetTy + " " + callee + "(" + decCallArgs + ")";
        string result;
        if (effectiveRetType) {
            result = w.value(call);
            if (!calleeAsync && x86RegisterFloatReturn(effectiveRetType))
                result = w.value("bitcast " + callRetTy + " " + result + " to " + scalarType(effectiveRetType));
        } else {
            w.line(call);
        }
        captureSourceType();
        if (guardNativeSp)
            w.line("call void asm sideeffect \"movl $0, %esp\", \"r,~{memory}\"(i32 " + savedSp + ")");
        emitReleaseArguments(firstArgument);
        pendingArguments.resize(firstArgument);
        if (calleeAsync) {
            if (suppressAutoAwait) {
                return {abi::sdt_int64, result};
            }
            return awaitTaskHandle(result, calleeHandler->resultType, calleeFallible);
        }
        if (calleeFallible) {
            auto ecode = w.value("load i32, ptr " + callErrSlot + ", align 1");
            auto failed = w.value("icmp ne i32 " + ecode + ", 0");
            const auto lblErr = fresh("fallible_err");
            const auto lblOk = fresh("fallible_ok");
            w.line("br i1 " + failed + ", label %" + lblErr + ", label %" + lblOk);
            label(lblErr);
            emitPropagateOrCatchError(callErrSlot);
            label(lblOk);
        }
        if (effectiveRetType == abi::sdt_all) trackAnyTemporary(result);
        if (ownedType(effectiveRetType)) temporaries.push_back(result);
        if (recordType(effectiveRetType)) {
            records.require(effectiveRetType);
            auto tmp = "%" + fresh("returned_record");
            entry << "  " << tmp << " = alloca ptr, align 4\n";
            w.line("store ptr " + result + ", ptr " + tmp + ", align 1");
            recordTemporaries.push_back({effectiveRetType, tmp, result});
        }
        guardHostCall();
        return {effectiveRetType, result};
    }
