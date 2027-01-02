#include "llvm/module_internal.hpp"
#include "llvm/boundary_encoding.hpp"
#include "llvm/text_compare.hpp"

#include <cstddef>
#include <format>

namespace easyc::codegen::llvm_ir::detail {

namespace abi = edk::abi;

void emitSubptrThunks(std::ostringstream &out,
                      const program::ProgramModel &model,
                      RecordEmitter &records) {
    for (u32 id : records.subptrThunks) {
        const auto *method = model.FindHandler(id);
        if (!method) continue;
        const auto targetName = scalarName(id);
        const std::string result = records.userReturnType(method->resultType);
        const bool rawAny = records.rawAnyParameters(*method);
        std::string params, passed;
        std::vector<std::string> textSlots;
        std::ostringstream prep;
        for (const auto &arg : method->argumentVariables) {
            if (!params.empty()) params += ", ";
            if (!passed.empty()) passed += ", ";
            const auto argName = "%arg" + std::to_string(arg.id);
            const bool isPlainText = arg.type == abi::sdt_text && !(arg.flags & (2 | 8));
            const std::string paramTy = isPlainText
                ? std::string("ptr")
                : (records.indirectParam(arg)
                       ? std::string("ptr")
                       : (rawAny && arg.type == abi::sdt_all ? std::string("i32") : records.scalarType(arg.type)));
            params += paramTy + " " + argName;
            std::string value = argName;
            if (isPlainText) {
                const auto slot = "%text" + std::to_string(arg.id);
                prep << "  " << slot << " = alloca ptr\n"
                     << "  %copy" << arg.id << " = call ptr @easy_copy(ptr " << argName << ", i1 false)\n"
                     << "  store ptr %copy" << arg.id << ", ptr " << slot << "\n";
                value = slot;
                textSlots.push_back(slot);
            }
            passed += paramTy + " " + value;
            if (arg.flags & 4)
                passed += ", i32 1";
        }
        const char *thunkCc = records.handlerCallingConvention(*method);
        const std::string decThunkParams = records.decorateHandlerArgs(*method, params);
        const std::string decThunkPassed = records.decorateHandlerArgs(*method, passed);
        const bool ownedRet = ScalarMethod::ownedType(method->resultType);
        const std::string returnSlot = std::format("@easy_subptr_result_{:08X}", id);
        if (ownedRet)
            out << returnSlot << " = internal global ptr null\n";
        out << "define internal " << thunkCc << result
            << " @easy_subptr_" << std::format("{:08X}", id) << "(" << decThunkParams << ") {\n"
            << prep.str()
            << (method->resultType ? "  %result = " : "  ")
            << "call " << thunkCc << result << " @" << targetName
            << "(" << decThunkPassed << ")\n";
        for (const auto &slot : textSlots)
            out << "  call void @easy_release_string_slot(ptr " << slot << ")\n";
        std::string retVal = method->resultType ? " %result" : "";
        if (ownedRet) {
            out << "  call void @easy_release_string_slot(ptr " << returnSlot << ")\n"
                << "  store ptr %result, ptr " << returnSlot << "\n";
            if (method->resultType == abi::sdt_bin) {
                out << "  %nil = icmp eq ptr %result, null\n"
                    << "  %data = getelementptr i8, ptr %result, i32 8\n"
                    << "  %bytes = select i1 %nil, ptr null, ptr %data\n";
                retVal = " %bytes";
            }
        }
        out << "  ret " << result << retVal << "\n}\n";
    }
}

void emitAnyAndDllScratchHelpers(std::ostringstream &out,
                                 const RecordEmitter &records) {
    out << R"IR(define internal ptr @easy_any_owned(%easy_any %v) {
  %tag = extractvalue %easy_any %v, 2
  %text = icmp eq i32 %tag, -2147483644
  %binary = icmp eq i32 %tag, -2147483643
  %owned = or i1 %text, %binary
  %slot = alloca %easy_any
  store %easy_any %v, ptr %slot
  %p = load ptr, ptr %slot, align 1
  %result = select i1 %owned, ptr %p, ptr null
  ret ptr %result
}
define internal ptr @easy_dll_scratch(ptr %head, i32 %bytes) {
  %node = call ptr @krnl_MMalloc(i32 ptrtoint (ptr getelementptr (ptr, ptr null, i32 2) to i32))
  %buf = call ptr @krnl_MMalloc(i32 %bytes)
  %prev = load ptr, ptr %head
  store ptr %prev, ptr %node
  %data = getelementptr ptr, ptr %node, i32 1
  store ptr %buf, ptr %data
  store ptr %node, ptr %head
  ret ptr %buf
}
define internal void @easy_dll_scratch_track(ptr %head, ptr %buf) {
entry:
  %nil = icmp eq ptr %buf, null
  br i1 %nil, label %done, label %push
push:
  %node = call ptr @krnl_MMalloc(i32 ptrtoint (ptr getelementptr (ptr, ptr null, i32 2) to i32))
  %prev = load ptr, ptr %head
  store ptr %prev, ptr %node
  %data = getelementptr ptr, ptr %node, i32 1
  store ptr %buf, ptr %data
  store ptr %node, ptr %head
  br label %done
done:
  ret void
}
define internal void @easy_free_dll_scratch(ptr %head) {
entry:
  %first = load ptr, ptr %head
  store ptr null, ptr %head
  br label %loop
loop:
  %node = phi ptr [%first, %entry], [%next, %free]
  %done = icmp eq ptr %node, null
  br i1 %done, label %end, label %free
free:
  %next = load ptr, ptr %node
  %data = getelementptr ptr, ptr %node, i32 1
  %buf = load ptr, ptr %data
  call void @krnl_MFree(ptr %buf)
  call void @krnl_MFree(ptr %node)
  br label %loop
end:
  ret void
}
define internal ptr @easy_dll_binary_array(ptr %array) {
entry:
  %count = call i32 @easy_array_length(ptr %array)
  %empty = icmp eq i32 %count, 0
  br i1 %empty, label %none, label %allocate
none:
  ret ptr null
allocate:
  %bytes = ptrtoint ptr getelementptr (ptr, ptr null, i32 1) to i32
  %size = mul i32 %count, %bytes
  %copy = call ptr @krnl_MMalloc(i32 %size)
  %rank = load i32, ptr %array, align 1
  %offset = add i32 %rank, 1
  %data = getelementptr i32, ptr %array, i32 %offset
  br label %loop
loop:
  %i = phi i32 [0, %allocate], [%next, %loop]
  %src = getelementptr ptr, ptr %data, i32 %i
  %bin = load ptr, ptr %src, align 1
  %missing = icmp eq ptr %bin, null
  %payload = getelementptr i8, ptr %bin, i32 8
  %item = select i1 %missing, ptr null, ptr %payload
  %dst = getelementptr ptr, ptr %copy, i32 %i
  store ptr %item, ptr %dst, align 1
  %next = add i32 %i, 1
  %done = icmp eq i32 %next, %count
  br i1 %done, label %end, label %loop
end:
  ret ptr %copy
}
)IR";
    // Generic %easy_any release & copy dispatching across sdt_text, sdt_bin, and all emitted recordType IDs
    // (custom structs, user classes, and library classes like JSON) via records.cpp's @easy_release_<id> / @easy_copy_<id>.
    out << "define internal void @easy_release_any(ptr %slot) {\n"
           "entry:\n"
           "  %v = load %easy_any, ptr %slot, align 1\n"
           "  %tag = extractvalue %easy_any %v, 2\n"
           "  switch i32 %tag, label %clear [\n"
           "    i32 -2147483644, label %free_owned\n"
           "    i32 -2147483643, label %free_owned\n";
    for (u32 recId : records.types) {
        out << std::format("    i32 {}, label %rel_{:08X}\n", static_cast<i32>(recId), recId);
    }
    out << "  ]\n"
           "free_owned:\n"
           "  %p = load ptr, ptr %slot, align 1\n"
           "  call void @krnl_MFree(ptr %p)\n"
           "  br label %clear\n";
    for (u32 recId : records.types) {
        out << std::format("rel_{:08X}:\n  call void @{}(ptr %slot)\n  br label %clear\n",
                           recId, recordOp("release", recId));
    }
    out << "clear:\n"
           "  store %easy_any zeroinitializer, ptr %slot, align 1\n"
           "  ret void\n"
           "}\n"
           "define internal %easy_any @easy_any_copy(%easy_any %v) {\n"
           "entry:\n"
           "  %tag = extractvalue %easy_any %v, 2\n"
           "  %slot = alloca %easy_any, align 4\n"
           "  store %easy_any %v, ptr %slot, align 1\n"
           "  switch i32 %tag, label %keep [\n"
           "    i32 -2147483644, label %clone_text\n"
           "    i32 -2147483643, label %clone_bin\n";
    for (u32 recId : records.types) {
        out << std::format("    i32 {}, label %copy_{:08X}\n", static_cast<i32>(recId), recId);
    }
    out << "  ]\n"
           "clone_text:\n"
           "  %pt = load ptr, ptr %slot, align 1\n"
           "  %nt = call ptr @easy_copy(ptr %pt, i1 false)\n"
           "  store ptr %nt, ptr %slot, align 1\n"
           "  br label %done\n"
           "clone_bin:\n"
           "  %pb = load ptr, ptr %slot, align 1\n"
           "  %nb = call ptr @easy_copy(ptr %pb, i1 true)\n"
           "  store ptr %nb, ptr %slot, align 1\n"
           "  br label %done\n";
    for (u32 recId : records.types) {
        out << std::format("copy_{:08X}:\n"
                           "  %pr_{:08X} = load ptr, ptr %slot, align 1\n"
                           "  %nr_{:08X} = call ptr @{}(ptr %pr_{:08X})\n"
                           "  store ptr %nr_{:08X}, ptr %slot, align 1\n"
                           "  br label %done\n",
                           recId, recId, recId, recordOp("copy", recId), recId, recId);
    }
    out << "done:\n"
           "  %res = load %easy_any, ptr %slot, align 1\n"
           "  ret %easy_any %res\n"
           "keep:\n"
           "  ret %easy_any %v\n"
           "}\n";
}

void emitValueAndStringRuntimeHelpers(std::ostringstream &out,
                                      const config::TargetSpec &target,
                                      RecordEmitter &records) {
    out << R"IR(
declare void @llvm.memmove.p0.p0.i32(ptr, ptr, i32, i1 immarg)
declare i64 @krnl_MReadProperty(i32, i32, i32, i32)
declare void @krnl_MWriteProperty(i32, i32, i32, i32, i32, i32)
declare void @krnl_WritePropertyNative(i32, i32, i32, i32, ptr, ptr)
declare i32 @memcmp(ptr, ptr, i32)
define internal %easy_any @easy_load_any(ptr %arg) {
  %payload = load %easy_any, ptr %arg, align 1
  %tagptr = getelementptr %MDATA_INF, ptr %arg, i32 0, i32 1
  %tag = load i32, ptr %tagptr, align 1
  %result = insertvalue %easy_any %payload, i32 %tag, 2
  ret %easy_any %result
}
define internal void @easy_store_any(ptr %arg, %easy_any %v) {
  %lo = extractvalue %easy_any %v, 0
  %hi = extractvalue %easy_any %v, 1
  %tag = extractvalue %easy_any %v, 2
  %hiptr = getelementptr i32, ptr %arg, i32 1
  %tagptr = getelementptr %MDATA_INF, ptr %arg, i32 0, i32 1
  store i32 %lo, ptr %arg, align 1
  store i32 %hi, ptr %hiptr, align 1
  store i32 %tag, ptr %tagptr, align 1
  ret void
}
define internal ptr @easy_binary_or_empty(ptr %p) {
  %empty = icmp eq ptr %p, null
  %r = select i1 %empty, ptr @easy_empty_binary, ptr %p
  ret ptr %r
}
define internal i1 @easy_binary_equal(ptr %a, ptr %b) {
  %l = call ptr @easy_binary_or_empty(ptr %a)
  %r = call ptr @easy_binary_or_empty(ptr %b)
  %lp = getelementptr i32, ptr %l, i32 1
  %rp = getelementptr i32, ptr %r, i32 1
  %ln = load i32, ptr %lp, align 1
  %rn = load i32, ptr %rp, align 1
  %same = icmp eq i32 %ln, %rn
  br i1 %same, label %compare, label %different
compare:
  %ld = getelementptr i32, ptr %l, i32 2
  %rd = getelementptr i32, ptr %r, i32 2
  %cmp = call i32 @memcmp(ptr %ld, ptr %rd, i32 %ln)
  %equal = icmp eq i32 %cmp, 0
  ret i1 %equal
different:
  ret i1 false
}
define internal ptr @easy_concat_binary(ptr %a, ptr %b) {
  %l = call ptr @easy_binary_or_empty(ptr %a)
  %r = call ptr @easy_binary_or_empty(ptr %b)
  %lp = getelementptr i32, ptr %l, i32 1
  %rp = getelementptr i32, ptr %r, i32 1
  %ln = load i32, ptr %lp, align 1
  %rn = load i32, ptr %rp, align 1
  %n = add i32 %ln, %rn
  %empty = icmp eq i32 %n, 0
  br i1 %empty, label %none, label %join
none:
  ret ptr null
join:
  %size = add i32 %n, 8
  %p = call ptr @krnl_MMalloc(i32 %size)
  store i32 1, ptr %p, align 1
  %np = getelementptr i32, ptr %p, i32 1
  store i32 %n, ptr %np, align 1
  %data = getelementptr i32, ptr %p, i32 2
  %ld = getelementptr i32, ptr %l, i32 2
  %rd = getelementptr i32, ptr %r, i32 2
  call void @llvm.memcpy.p0.p0.i32(ptr %data, ptr %ld, i32 %ln, i1 false)
  %tail = getelementptr i8, ptr %data, i32 %ln
  call void @llvm.memcpy.p0.p0.i32(ptr %tail, ptr %rd, i32 %rn, i1 false)
  ret ptr %p
}
declare i32 @strcmp(ptr,ptr)
)IR";
    if (records.usedTextCompare) emitTextCompare(out, target);
    out << (target.is64Bit() ? "declare i64 @strlen(ptr)\n" : "declare i32 @strlen(ptr)\n");
    out << "define internal i32 @easy_length(ptr %s) {\n"
           "entry:\n"
        << (target.is64Bit() ? "  %n = call i64 @strlen(ptr %s)\n  %len = trunc i64 %n to i32\n  ret i32 %len\n"
                             : "  %len = call i32 @strlen(ptr %s)\n  ret i32 %len\n")
        << "}\n";
    if (records.usedBoundaryEncoding) emitBoundaryEncodingHelpers(out, target);
    if (records.usedDllTextPtrCheck) emitDllReadableCStrHelper(out, target);
    out << records.emitRecordTranscodes();
    out << R"IR(define internal ptr @easy_concat_text(ptr %a, ptr %b) {
  %left = call i32 @easy_length(ptr %a)
  %right = call i32 @easy_length(ptr %b)
  %tail = add i32 %right, 1
  %size = add i32 %left, %tail
  %p = call ptr @krnl_MMalloc(i32 %size)
  call void @llvm.memcpy.p0.p0.i32(ptr %p, ptr %a, i32 %left, i1 false)
  %end = getelementptr i8, ptr %p, i32 %left
  call void @llvm.memcpy.p0.p0.i32(ptr %end, ptr %b, i32 %tail, i1 false)
  ret ptr %p
}
declare double @llvm.fabs.f64(double)
declare double @llvm.copysign.f64(double, double)
declare dllimport x86_stdcallcc void @RaiseException(i32, i32, i32, ptr)
declare ptr @_GetDllCmdAdr(i32)
declare ptr @krnl_MMalloc(i32)
declare ptr @krnl_MRealloc(ptr, i32)
declare ptr @_krnl_MADir(ptr, i32, i32, ptr)
declare void @_krnl_MAFindClose(ptr)
declare void @krnl_MFree(ptr)
declare i32 @krnl_MFreeSafe(ptr)
declare void @krnl_MExitProcess(i32) noreturn
declare void @krnl_MReportError(i32, i32, i32)
declare void @llvm.memcpy.p0.p0.i32(ptr, ptr, i32, i1)
define internal ptr @easy_copy(ptr %source, i1 %binary) {
entry:
  %empty = icmp eq ptr %source, null
  br i1 %empty, label %none, label %kind
none:
  ret ptr null
kind:
  br i1 %binary, label %bin, label %text
bin:
  %lenptr = getelementptr i32, ptr %source, i32 1
  %len = load i32, ptr %lenptr, align 1
  %bin_size = add i32 %len, 8
  br label %copy
text:
  %text_len = call i32 @easy_length(ptr %source)
  %text_size = add i32 %text_len, 1
  br label %copy
copy:
  %size = phi i32 [ %bin_size, %bin ], [ %text_size, %text ]
  %owned = call ptr @krnl_MMalloc(i32 %size)
  call void @llvm.memcpy.p0.p0.i32(ptr %owned, ptr %source, i32 %size, i1 false)
  ret ptr %owned
}
define internal void @easy_assign_copy(ptr %slot, ptr %source, i1 %binary) {
entry:
  %old = load ptr, ptr %slot, align 1
  %same = icmp eq ptr %old, %source
  br i1 %same, label %done, label %check_src
check_src:
  %empty = icmp eq ptr %source, null
  br i1 %empty, label %clear, label %kind
clear:
  call void @krnl_MFree(ptr %old)
  store ptr null, ptr %slot, align 1
  ret void
kind:
  br i1 %binary, label %bin, label %text
bin:
  %lenptr = getelementptr i32, ptr %source, i32 1
  %len = load i32, ptr %lenptr, align 1
  %bin_size = add i32 %len, 8
  br label %alloc
text:
  %text_len = call i32 @easy_length(ptr %source)
  %text_size = add i32 %text_len, 1
  br label %alloc
alloc:
  %size = phi i32 [ %bin_size, %bin ], [ %text_size, %text ]
  %no_old = icmp eq ptr %old, null
  br i1 %no_old, label %fresh, label %reuse
fresh:
  %p_fresh = call ptr @krnl_MMalloc(i32 %size)
  br label %copy
reuse:
  %p_reuse = call ptr @krnl_MRealloc(ptr %old, i32 %size)
  br label %copy
copy:
  %owned = phi ptr [ %p_fresh, %fresh ], [ %p_reuse, %reuse ]
  call void @llvm.memcpy.p0.p0.i32(ptr %owned, ptr %source, i32 %size, i1 false)
  store ptr %owned, ptr %slot, align 1
  br label %done
done:
  ret void
}
define internal void @easy_append_text_inplace(ptr %slot, ptr %rhs) {
entry:
  %r_null = icmp eq ptr %rhs, null
  br i1 %r_null, label %done, label %check_rlen
check_rlen:
  %rlen = call i32 @easy_length(ptr %rhs)
  %r_empty = icmp eq i32 %rlen, 0
  br i1 %r_empty, label %done, label %load_old
load_old:
  %old = load ptr, ptr %slot, align 1
  %o_null = icmp eq ptr %old, null
  br i1 %o_null, label %fresh, label %grow
fresh:
  %fsize = add i32 %rlen, 1
  %fp = call ptr @krnl_MMalloc(i32 %fsize)
  call void @llvm.memcpy.p0.p0.i32(ptr %fp, ptr %rhs, i32 %fsize, i1 false)
  store ptr %fp, ptr %slot, align 1
  ret void
grow:
  %llen = call i32 @easy_length(ptr %old)
  %tail = add i32 %rlen, 1
  %total = add i32 %llen, %tail
  %self = icmp eq ptr %old, %rhs
  %p = call ptr @krnl_MRealloc(ptr %old, i32 %total)
  %end = getelementptr i8, ptr %p, i32 %llen
  %src = select i1 %self, ptr %p, ptr %rhs
  call void @llvm.memcpy.p0.p0.i32(ptr %end, ptr %src, i32 %rlen, i1 false)
  %nul = getelementptr i8, ptr %end, i32 %rlen
  store i8 0, ptr %nul, align 1
  store ptr %p, ptr %slot, align 1
  br label %done
done:
  ret void
}
define internal void @easy_append_binary_inplace(ptr %slot, ptr %rhs) {
entry:
  %r_null = icmp eq ptr %rhs, null
  br i1 %r_null, label %done, label %check_rlen
check_rlen:
  %rlenptr = getelementptr i32, ptr %rhs, i32 1
  %rlen = load i32, ptr %rlenptr, align 1
  %r_empty = icmp eq i32 %rlen, 0
  br i1 %r_empty, label %done, label %load_old
load_old:
  %old = load ptr, ptr %slot, align 1
  %o_null = icmp eq ptr %old, null
  br i1 %o_null, label %fresh, label %grow
fresh:
  %fsize = add i32 %rlen, 8
  %fp = call ptr @krnl_MMalloc(i32 %fsize)
  call void @llvm.memcpy.p0.p0.i32(ptr %fp, ptr %rhs, i32 %fsize, i1 false)
  store ptr %fp, ptr %slot, align 1
  ret void
grow:
  %llenptr = getelementptr i32, ptr %old, i32 1
  %llen = load i32, ptr %llenptr, align 1
  %new_len = add i32 %llen, %rlen
  %total = add i32 %new_len, 8
  %self = icmp eq ptr %old, %rhs
  %p = call ptr @krnl_MRealloc(ptr %old, i32 %total)
  store i32 1, ptr %p, align 1
  %plenptr = getelementptr i32, ptr %p, i32 1
  store i32 %new_len, ptr %plenptr, align 1
  %pdata = getelementptr i8, ptr %p, i32 8
  %dst_tail = getelementptr i8, ptr %pdata, i32 %llen
  %src_obj = select i1 %self, ptr %p, ptr %rhs
  %src_data = getelementptr i8, ptr %src_obj, i32 8
  call void @llvm.memcpy.p0.p0.i32(ptr %dst_tail, ptr %src_data, i32 %rlen, i1 false)
  store ptr %p, ptr %slot, align 1
  br label %done
done:
  ret void
}
declare void @llvm.memset.p0.i32(ptr, i8, i32, i1)
define internal i1 @easy_check_index(i32 %idx, i32 %size, i32 %method, i32 %line) {
entry:
  %negative = icmp slt i32 %idx, 0
  br i1 %negative, label %low, label %upper
low:
  call void @krnl_MReportError(i32 4, i32 %method, i32 %line)
  ret i1 true
upper:
  %outside = icmp sge i32 %idx, %size
  br i1 %outside, label %high, label %done
high:
  call void @krnl_MReportError(i32 1, i32 %method, i32 %line)
  ret i1 true
done:
  ret i1 false
}
)IR";
}

void emitLiteralsAndArrayRuntimeHelpers(std::ostringstream &out,
                                        const config::TargetSpec &target,
                                        const std::vector<std::string> &addressConstants,
                                        const std::vector<std::pair<u32, std::string>> &literals) {
    static_assert(sizeof(abi::mdata_inf) == (sizeof(void *) == 8 ? 20 : 12) &&
                  offsetof(abi::mdata_inf, m_dtDataType) == (sizeof(void *) == 8 ? 16 : 8));
    out << "@easy_empty_text = private constant [1 x i8] zeroinitializer\n"
           "@easy_empty_utf16 = private constant [2 x i8] zeroinitializer, align 2\n"
           "@easy_empty_binary = private constant [2 x i32] [i32 1, i32 0]\n";
    for (const auto &constant : addressConstants) out << constant;
    for (size_t i = 0; i < literals.size(); ++i) {
        const auto &[type, value] = literals[i];
        out << "@easy_literal_" << i << " = private unnamed_addr constant ";
        if (type == abi::sdt_bin) {
            out << "<{ i32, i32, [" << value.size() << " x i8] }> <{ i32 1, i32 " << value.size()
                << ", [" << value.size() << " x i8] c\"" << llvmBytes(value) << "\" }>, align 4\n";
        } else if (type == 0x80000014u) {
            out << "[" << value.size() + 2 << " x i8] c\"" << llvmBytes(value) << "\\00\\00\", align 2\n";
        } else {
            out << "[" << value.size() + 1 << " x i8] c\"" << llvmBytes(value) << "\\00\"\n";
        }
    }
    out << R"IR(declare void @krnl_InitUserProgram()
declare void @_krnl_MANotifyFreeFunc(ptr)
declare void @krnl_MMessageLoop()
declare void @krnl_MLoadBeginWin(i32)
)IR";
    if (target.isWindows()) {
        out << "declare void @_fpreset()\n"
               "declare i32 @_control87(i32, i32)\n";
    }
    out << R"IR(define internal i32 @easy_array_bound(ptr %a, i32 %dim) {
  %nil = icmp eq ptr %a, null
  br i1 %nil, label %empty, label %rank
rank:
  %n = load i32, ptr %a, align 1
  %positive = icmp sgt i32 %dim, 0
  %inrank = icmp sle i32 %dim, %n
  %valid = and i1 %positive, %inrank
  br i1 %valid, label %found, label %empty
found:
  %p = getelementptr i32, ptr %a, i32 %dim
  %bound = load i32, ptr %p, align 1
  ret i32 %bound
empty:
  ret i32 0
}
define internal i32 @easy_array_length(ptr %a) {
entry:
  %empty = icmp eq ptr %a, null
  br i1 %empty, label %none, label %size
none:
  ret i32 0
size:
  %rank = load i32, ptr %a, align 1
  br label %test
test:
  %i = phi i32 [0, %size], [%next, %dim]
  %product = phi i32 [1, %size], [%p, %dim]
  %more = icmp ult i32 %i, %rank
  br i1 %more, label %dim, label %done
dim:
  %next = add i32 %i, 1
  %addr = getelementptr i32, ptr %a, i32 %next
  %bound = load i32, ptr %addr, align 1
  %p = mul i32 %product, %bound
  br label %test
done:
  ret i32 %product
}
declare {i32, i1} @llvm.umul.with.overflow.i32(i32, i32)
declare {i32, i1} @llvm.uadd.with.overflow.i32(i32, i32)
define internal void @easy_release_string_slot(ptr %slot) {
  %s = load ptr, ptr %slot, align 1
  call void @krnl_MFree(ptr %s)
  ret void
}
define internal i1 @easy_resize(ptr %slot, ptr %shape, i32 %rank, i32 %width, i1 %keep, ptr %init, ptr %destroy, i32 %method, i32 %line) {
entry:
  %min = icmp eq i32 %rank, 1
  br label %scan
scan:
  %i = phi i32 [0, %entry], [%next, %valid]
  %count = phi i32 [1, %entry], [%prod, %valid]
  %end = icmp eq i32 %i, %rank
  br i1 %end, label %allocate, label %dim
dim:
  %cell = getelementptr i32, ptr %shape, i32 %i
  %bound = load i32, ptr %cell, align 1
  %positive = icmp sgt i32 %bound, 0
  %zero = icmp eq i32 %bound, 0
  %allowzero = and i1 %min, %zero
  %inrange = or i1 %positive, %allowzero
  %mul = call {i32,i1} @llvm.umul.with.overflow.i32(i32 %count, i32 %bound)
  %prod = extractvalue {i32,i1} %mul, 0
  %over = extractvalue {i32,i1} %mul, 1
  %badbound = xor i1 %inrange, true
  %bad = or i1 %badbound, %over
  br i1 %bad, label %error, label %valid
valid:
  %next = add i32 %i, 1
  br label %scan
error:
  call void @krnl_MReportError(i32 10, i32 %method, i32 %line)
  ret i1 true
allocate:
  %shape_bytes = shl i32 %rank, 2
  %header = add i32 %shape_bytes, 4
  %payload = call {i32,i1} @llvm.umul.with.overflow.i32(i32 %count, i32 %width)
  %bytes = extractvalue {i32,i1} %payload, 0
  %oversize = extractvalue {i32,i1} %payload, 1
  %allocation = call {i32,i1} @llvm.uadd.with.overflow.i32(i32 %bytes, i32 %header)
  %total = extractvalue {i32,i1} %allocation, 0
  %wrap = extractvalue {i32,i1} %allocation, 1
  %invalid = or i1 %wrap, %oversize
  br i1 %invalid, label %error, label %check_inplace
check_inplace:
  %old = load ptr, ptr %slot, align 1
  %has_old = icmp ne ptr %old, null
  %can_check_rank = and i1 %has_old, %keep
  br i1 %can_check_rank, label %check_rank, label %build
check_rank:
  %cur_rank = load i32, ptr %old, align 1
  %same_rank = icmp eq i32 %cur_rank, %rank
  br i1 %same_rank, label %inplace, label %build
inplace:
  %in_old_count = call i32 @easy_array_length(ptr %old)
  %in_smaller = icmp ult i32 %in_old_count, %count
  %in_kept = select i1 %in_smaller, i32 %in_old_count, i32 %count
  %in_discard_count = sub i32 %in_old_count, %in_kept
  %in_has_destroy = icmp ne ptr %destroy, null
  %in_has_discard = icmp ne i32 %in_discard_count, 0
  %in_need_drop = and i1 %in_has_destroy, %in_has_discard
  br i1 %in_need_drop, label %inplace_drop, label %inplace_realloc
inplace_drop:
  %in_old_data = getelementptr i8, ptr %old, i32 %header
  %in_discard = getelementptr ptr, ptr %in_old_data, i32 %in_kept
  call void @easy_each_slot(ptr %in_discard, i32 %in_discard_count, ptr %destroy)
  br label %inplace_realloc
inplace_realloc:
  %ra = call ptr @krnl_MRealloc(ptr %old, i32 %total)
  store i32 %rank, ptr %ra, align 1
  %rdims = getelementptr i32, ptr %ra, i32 1
  call void @llvm.memcpy.p0.p0.i32(ptr %rdims, ptr %shape, i32 %shape_bytes, i1 false)
  %rdata = getelementptr i8, ptr %ra, i32 %header
  %in_grow = sub i32 %count, %in_kept
  %in_need_zero = icmp ne i32 %in_grow, 0
  br i1 %in_need_zero, label %inplace_zero, label %initialize
inplace_zero:
  %in_tail_off = mul i32 %in_kept, %width
  %in_tail_ptr = getelementptr i8, ptr %rdata, i32 %in_tail_off
  %in_tail_bytes = mul i32 %in_grow, %width
  call void @llvm.memset.p0.i32(ptr %in_tail_ptr, i8 0, i32 %in_tail_bytes, i1 false)
  br label %initialize
build:
  %a = call ptr @krnl_MMalloc(i32 %total)
  store i32 %rank, ptr %a, align 1
  %dims = getelementptr i32, ptr %a, i32 1
  call void @llvm.memcpy.p0.p0.i32(ptr %dims, ptr %shape, i32 %shape_bytes, i1 false)
  %data = getelementptr i8, ptr %a, i32 %header
  call void @llvm.memset.p0.i32(ptr %data, i8 0, i32 %bytes, i1 false)
  %none = icmp eq ptr %old, null
  br i1 %none, label %initialize, label %move
move:
  %oldrank = load i32, ptr %old, align 1
  %offset = add i32 %oldrank, 1
  %source = getelementptr i32, ptr %old, i32 %offset
  %old_count = call i32 @easy_array_length(ptr %old)
  %smaller = icmp ult i32 %old_count, %count
  %minimum = select i1 %smaller, i32 %old_count, i32 %count
  %kept = select i1 %keep, i32 %minimum, i32 0
  %length = mul i32 %kept, %width
  call void @llvm.memcpy.p0.p0.i32(ptr %data, ptr %source, i32 %length, i1 false)
  %trivial = icmp eq ptr %destroy, null
  br i1 %trivial, label %free, label %drop
drop:
  %discard = getelementptr ptr, ptr %source, i32 %kept
  %discard_count = sub i32 %old_count, %kept
  call void @easy_each_slot(ptr %discard, i32 %discard_count, ptr %destroy)
  br label %free
free:
  call void @krnl_MFree(ptr %old)
  br label %initialize
initialize:
  %final_a = phi ptr [%ra, %inplace_realloc], [%ra, %inplace_zero], [%a, %build], [%a, %free]
  %final_data = phi ptr [%rdata, %inplace_realloc], [%rdata, %inplace_zero], [%data, %build], [%data, %free]
  %used = phi i32 [%in_kept, %inplace_realloc], [%in_kept, %inplace_zero], [0, %build], [%kept, %free]
  store ptr %final_a, ptr %slot, align 1
  %plain = icmp eq ptr %init, null
  br i1 %plain, label %done, label %construct
construct:
  %tail = getelementptr ptr, ptr %final_data, i32 %used
  %remaining = sub i32 %count, %used
  call void @easy_each_slot(ptr %tail, i32 %remaining, ptr %init)
  br label %done
done:
  ret i1 false
}
define internal void @easy_each_slot(ptr %start, i32 %count, ptr %operation) {
entry:
  br label %check
check:
  %i = phi i32 [0, %entry], [%next, %body]
  %more = icmp ult i32 %i, %count
  br i1 %more, label %body, label %done
body:
  %slot = getelementptr ptr, ptr %start, i32 %i
  call void %operation(ptr %slot)
  %next = add i32 %i, 1
  br label %check
done:
  ret void
}
)IR";
}

} // namespace easyc::codegen::llvm_ir::detail
