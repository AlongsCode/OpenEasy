#include "llvm/scalar_method.hpp"
#include "easyc/util/text.hpp"
#include <stdexcept>

namespace easyc::codegen::llvm_ir::detail {

// ScalarMethod: DLL 边界封送与外部命令调用。
string ScalarMethod::dllBinaryPayload(const string &value) {
    auto empty = w.value("icmp eq ptr " + value + ", null");
    auto data = w.value("getelementptr i8, ptr " + value + ", i32 8");
    return w.value("select i1 " + empty + ", ptr null, ptr " + data);
}

string ScalarMethod::encodeBoundaryText(const string &srcPtr, const string &minCapIr,
                              edk::attrs::BoundaryEncoding enc) {
    records.usedBoundaryEncoding = true;
    if (enc == edk::attrs::BoundaryEncoding::Utf16)
        return w.value("call ptr @easy_dll_utf8_to_utf16(ptr " + srcPtr + ", i32 " + minCapIr + ")");
    const char *cp = (enc == edk::attrs::BoundaryEncoding::Gbk) ? "936" : "0";
    return w.value("call ptr @easy_dll_utf8_to_cp(ptr " + srcPtr + ", i32 " + cp + ", i32 " + minCapIr + ")");
}

string ScalarMethod::decodeBoundaryText(const string &nativePtr, edk::attrs::BoundaryEncoding enc) {
    records.usedBoundaryEncoding = true;
    if (enc == edk::attrs::BoundaryEncoding::Utf16)
        return w.value("call ptr @easy_dll_utf16_to_utf8(ptr " + nativePtr + ")");
    const char *cp = (enc == edk::attrs::BoundaryEncoding::Gbk) ? "936" : "0";
    return w.value("call ptr @easy_dll_cp_to_utf8(ptr " + nativePtr + ", i32 " + cp + ")");
}

void ScalarMethod::ensureDllScratch(string &scratch) {
    if (scratch.empty()) {
        scratch = "%" + fresh("dll_scratch");
        entry << "  " << scratch << " = alloca ptr\n  store ptr null, ptr " << scratch << "\n";
    }
}

void ScalarMethod::trackDllScratch(string &scratch, const string &bufPtr) {
    ensureDllScratch(scratch);
    w.line("call void @easy_dll_scratch_track(ptr " + scratch + ", ptr " + bufPtr + ")");
}

void ScalarMethod::dllElement(const program::Variable &f, const string &m, const string &n, bool unpack, string &scratch,
                    edk::attrs::BoundaryEncoding enc) {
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

void ScalarMethod::dllFields(u32 type, const string &managed, const string &native, bool unpack, string &scratch,
                   edk::attrs::BoundaryEncoding enc) {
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

void ScalarMethod::dllVariantArray(const string &managed, const string &native, const string &count, bool unpack) {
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

void ScalarMethod::dllRecordArray(u32 type, const string &managed, const string &native, const string &count, bool unpack, string &scratch,
                        edk::attrs::BoundaryEncoding enc) {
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

ScalarValue ScalarMethod::dllCall(u32 id, const std::vector<Argument> &arguments) {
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
    auto containsJson = [&](auto &&self, u32 t, std::set<u32> &visiting) -> bool {
        if (t == abi::kJsonDataType) return true;
        if (edk::ids::KindByte(t) != 0x41u || !visiting.insert(t).second) return false;
        if (std::ranges::find(model.dataTypes, t, &program::DataType::id) == model.dataTypes.end()) {
            visiting.erase(t);
            return false;
        }
        const auto &fields = records.layout(t).fields;
        for (const auto &f : fields) {
            if (self(self, f.type, visiting)) {
                visiting.erase(t);
                return true;
            }
        }
        visiting.erase(t);
        return false;
    };
    auto rejectJson = [&](u32 t, size_t paramIdx) {
        if (t == abi::kJsonDataType)
            throw std::runtime_error(std::format(
                "错误(10057): DLL命令“{}”的参数 {} 的数据类型不能为 JSON。",
                decl->name, paramIdx + 1));
        std::set<u32> visiting;
        if (containsJson(containsJson, t, visiting))
            throw std::runtime_error(std::format(
                "错误(10053): DLL命令“{}”的参数 {} 的数据类型中不能包含 JSON 成员。",
                decl->name, paramIdx + 1));
    };
    for (size_t i = arguments.size(); i-- > 0;) {
        const u32 paramId = (*declarations)[i].id;
        const auto paramEnc = resolveBoundaryEncoding(paramId, id, cmdEnc);
        const auto &body = (*declarations)[i].body;
        if (body.size() < 7 || body[6]) throw Incomplete{};
        const auto declaredType = ReadU32At(body, 0);
        const auto type = declaredType ? declaredType : u32(abi::sdt_int);
        const auto flags = ReadU16At(body, 4);
        if (flags & ~10u) throw Incomplete{};
        rejectJson(type, i);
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
                rejectJson(element, i);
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
            rejectJson(slot.type, i);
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
            rejectJson(recType, i);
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
                rejectJson(slot.type, i);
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
            rejectJson(v.type, i);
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
                auto raw = expr(arguments[i]);
                rejectJson(raw.type, i);
                auto value = dllCast(std::move(raw), type);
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
            rejectJson(slot.type, i);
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
            rejectJson(raw.type, i);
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
            ? IrEmitter::quotedGlobal("\x01" + symbol)
            : IrEmitter::quotedGlobal(symbol);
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

} // namespace easyc::codegen::llvm_ir::detail
