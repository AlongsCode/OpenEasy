#pragma once
#include "llvm/records.hpp"

namespace easyc::codegen::llvm_ir::detail {

// EVENT_NOTIFY2 may point at a single byte, a double, or a native pointer slot.
inline void emitEventValueWidth(std::ostream& out, const config::TargetSpec& target) {
    out << "define internal i32 @easy_event_value_width(i32 %tag, i32 %flags) {\n"
           "  %unit = and i32 %flags, 2\n"
           "  %isunit = icmp ne i32 %unit, 0\n"
           "  br i1 %isunit, label %width8, label %classify\nclassify:\n"
           "  switch i32 %tag, label %native [\n";
    for (const auto& [tag, width] : std::initializer_list<std::pair<abi::data_type_t, int>>{
            {0, 0}, {abi::sdt_byte, 1}, {abi::sdt_short, 2}, {abi::sdt_uint16, 2},
            {abi::sdt_int, 4}, {abi::sdt_uint32, 4}, {abi::sdt_bool, 4}, {abi::sdt_float, 4},
            {abi::sdt_int64, 8}, {abi::sdt_uint64, 8}, {abi::sdt_double, 8}, {abi::sdt_date_time, 8}})
        out << "    i32 " << static_cast<int32_t>(tag) << ", label %width" << width << "\n";
    out << "  ]\n";
    for (int width : {0, 1, 2, 4, 8})
        out << "width" << width << ":\n  ret i32 " << width << "\n";
    out << "native:\n  ret i32 " << target.pointerBytes() << "\n}\n";
}

// C ABI shared with ert. EVENT_ARG_VALUE retains the original width and
// reference flag. MDATA_INF::m_dtDataType == SDT_NULL denotes no explicit result.
// When eventCp != 0 (a non-UTF-8 support library control), text / SDT_ALL / text-record
// parameters are transcoded to UTF-8 before invoking the user handler, and symmetrically
// converted back to eventCp on by-ref writeback and return.
inline void emitEventAdapter(std::ostream& out, RecordEmitter& types, const program::Handler& method,
                             bool trackReturn, u32 eventCp = 0) {
    const auto& params = method.argumentVariables;
    const auto name = scalarName(method.id);
    const auto resultType = method.resultType;
    const std::string ret = types.userReturnType(resultType);
    const std::string suffix = types.eventAdapterSuffix(eventCp);
    const std::string cpStr = std::to_string(eventCp);
    if (edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class)
        throw std::runtime_error("窗口事件绑定缺少类接收者");

    out << "define internal void @" << name << suffix << "(i32 %argc, ptr %args, ptr %result) {\nentry:\n"
        << "  store %MDATA_INF zeroinitializer, ptr %result, align 1\n";
    size_t required = 0;
    const bool checked = types.universalEventMethods.contains(method.id);
    for (size_t i = 0; i < params.size(); ++i)
        if (!(params[i].flags & 4)) required = i + 1;
    if (required || checked)
        out << "  %enough = icmp " << (checked ? "eq" : "uge") << " i32 %argc, " << required
            << "\n  br i1 %enough, label %unpack, label %done\nunpack:\n";

    std::string passed;
    std::ostringstream prepare, cleanup;
    for (size_t i = 0; i < params.size(); ++i) {
        const auto& p = params[i];
        const bool optional = (p.flags & 4) != 0;
        const std::string n = std::to_string(i);
        const std::string ty = types.scalarType(p.type);
        std::string slot = "%slot" + n;
        out << "  " << slot << " = getelementptr %EasyEventArg, ptr %args, i32 " << i << "\n";
        // A plugin may ship different metadata at runtime. Check before
        // interpreting a scalar as a pointer or copying a string.
        if (checked) {
            // The plugin knows its type ordinal. Only the compiled handler
            // uses the project-qualified type for record copy and release.
            const bool sdkObject = types.sdkTypeInfo(p.type) && types.recordType(p.type);
            const u32 wireType = sdkObject ? (p.type & 0xffffu) : (p.type ? p.type : abi::sdt_int);
            out << "  %expected" << n << " = getelementptr %MDATA_INF, ptr " << slot << ", i32 0, i32 1\n"
                << "  %actual" << n << " = load i32, ptr %expected" << n << ", align 1\n"
                << "  %matches" << n << " = icmp eq i32 %actual" << n << ", " << static_cast<int32_t>(wireType) << "\n"
                << "  br i1 %matches" << n << ", label %matched" << n << ", label %done\nmatched" << n << ":\n";
        }
        if (optional) {
            out << "  %available" << n << " = icmp ugt i32 %argc, " << i << "\n"
                << "  %empty" << n << " = alloca %EasyEventArg\n"
                << "  store %EasyEventArg zeroinitializer, ptr %empty" << n << "\n"
                << "  %optional" << n << " = select i1 %available" << n << ", ptr " << slot << ", ptr %empty" << n << "\n";
            slot = "%optional" + n;
        }
        out << "  %flagptr" << n << " = getelementptr %EasyEventArg, ptr " << slot << ", i32 0, i32 1\n"
            << "  %flags" << n << " = load i32, ptr %flagptr" << n << ", align 1\n"
            << "  %indirect" << n << " = trunc i32 %flags" << n << " to i1\n"
            << "  %address" << n << " = load ptr, ptr " << slot << ", align 1\n"
            << "  %data" << n << " = select i1 %indirect" << n << ", ptr %address" << n << ", ptr " << slot << "\n"
            << "  %valid" << n << " = icmp ne ptr %data" << n << ", null\n"
            << "  br i1 %valid" << n << ", label %arg" << n << ", label %done\narg" << n << ":\n";
        if (!passed.empty()) passed += ", ";
        if (p.type == abi::sdt_all && !(p.flags & 8) && ((p.flags & 2) || !types.rawAnyParameters(method))) {
            // A native MDATA_INF tag has a different offset on Win64. Normalize to Easy's ANY.
            out << "  %anytagptr" << n << " = getelementptr %MDATA_INF, ptr " << slot << ", i32 0, i32 1\n"
                << "  %anytag" << n << " = load i32, ptr %anytagptr" << n << ", align 1\n"
                << "  %width" << n << " = call i32 @easy_event_value_width(i32 %anytag" << n << ", i32 %flags" << n << ")\n"
                << "  %any" << n << " = alloca %easy_any\n"
                << "  store %easy_any zeroinitializer, ptr %any" << n << "\n"
                << "  call void @llvm.memcpy.p0.p0.i32(ptr %any" << n << ", ptr %data" << n << ", i32 %width" << n << ", i1 false)\n"
                << "  %typeptr" << n << " = getelementptr %easy_any, ptr %any" << n << ", i32 0, i32 2\n"
                << "  store i32 %anytag" << n << ", ptr %typeptr" << n << "\n";
            if (eventCp != 0u) {
                types.usedBoundaryEncoding = true;
                out << "  %any_istext" << n << " = icmp eq i32 %anytag" << n << ", -2147483644\n"
                    << "  %any_orig" << n << " = load ptr, ptr %any" << n << ", align 1\n"
                    << "  br i1 %any_istext" << n << ", label %any_dec" << n << ", label %any_ready" << n << "\n"
                    << "any_dec" << n << ":\n"
                    << "  %any_utf8_raw" << n << " = call ptr @easy_dll_cp_to_utf8(ptr %any_orig" << n << ", i32 " << cpStr << ")\n"
                    << "  store ptr %any_utf8_raw" << n << ", ptr %any" << n << ", align 1\n"
                    << "  br label %any_ready" << n << "\n"
                    << "any_ready" << n << ":\n"
                    << "  %any_utf8" << n << " = phi ptr [ null, %arg" << n << " ], [ %any_utf8_raw" << n << ", %any_dec" << n << " ]\n";
            }
            if (p.flags & 2) {
                passed += "ptr %any" + n;
                if (eventCp != 0u) {
                    cleanup << "  %any_aft_tag" << n << " = load i32, ptr %typeptr" << n << ", align 1\n"
                            << "  %any_aft_istext" << n << " = icmp eq i32 %any_aft_tag" << n << ", -2147483644\n"
                            << "  %any_aft_ptr" << n << " = load ptr, ptr %any" << n << ", align 1\n"
                            << "  br i1 %any_aft_istext" << n << ", label %any_wb_enc" << n << ", label %any_wb_nontext" << n << "\n"
                            << "any_wb_enc" << n << ":\n"
                            << "  %any_nat" << n << " = call ptr @easy_dll_utf8_to_cp(ptr %any_aft_ptr" << n << ", i32 " << cpStr << ", i32 0)\n"
                            << "  call void @easy_boundary_free_text(ptr %any_aft_ptr" << n << ")\n"
                            << "  br i1 %any_istext" << n << ", label %any_wb_cmp" << n << ", label %any_wb_store" << n << "\n"
                            << "any_wb_cmp" << n << ":\n"
                            << "  %any_same" << n << " = call i1 @easy_boundary_cstr_equal(ptr %any_orig" << n << ", ptr %any_nat" << n << ")\n"
                            << "  br i1 %any_same" << n << ", label %any_wb_keep" << n << ", label %any_wb_free_orig" << n << "\n"
                            << "any_wb_keep" << n << ":\n"
                            << "  call void @easy_boundary_free_text(ptr %any_nat" << n << ")\n"
                            << "  br label %any_wb_done" << n << "\n"
                            << "any_wb_free_orig" << n << ":\n"
                            << "  call void @easy_boundary_free_text(ptr %any_orig" << n << ")\n"
                            << "  br label %any_wb_store" << n << "\n"
                            << "any_wb_store" << n << ":\n"
                            << "  store ptr %any_nat" << n << ", ptr %any" << n << ", align 1\n"
                            << "  br label %any_wb_copy" << n << "\n"
                            << "any_wb_nontext" << n << ":\n"
                            << "  br i1 %any_istext" << n << ", label %any_wb_free_orig_nt" << n << ", label %any_wb_copy" << n << "\n"
                            << "any_wb_free_orig_nt" << n << ":\n"
                            << "  call void @easy_boundary_free_text(ptr %any_orig" << n << ")\n"
                            << "  br label %any_wb_copy" << n << "\n"
                            << "any_wb_copy" << n << ":\n"
                            << "  call void @llvm.memcpy.p0.p0.i32(ptr %data" << n << ", ptr %any" << n << ", i32 %width" << n << ", i1 false)\n"
                            << "  br label %any_wb_done" << n << "\n"
                            << "any_wb_done" << n << ":\n";
                } else {
                    cleanup << "  call void @llvm.memcpy.p0.p0.i32(ptr %data" << n << ", ptr %any" << n << ", i32 %width" << n << ", i1 false)\n";
                }
            } else {
                out << "  %value" << n << " = load %easy_any, ptr %any" << n << "\n";
                passed += "%easy_any %value" + n;
                if (eventCp != 0u) {
                    cleanup << "  call void @easy_boundary_free_text(ptr %any_utf8" << n << ")\n";
                }
            }
        } else if (types.indirectParam(p)) {
            if (p.flags & (2 | 8)) {
                if (eventCp != 0u && !(p.flags & 8) && p.type == abi::sdt_text) {
                    types.usedBoundaryEncoding = true;
                    prepare << "  %orig" << n << " = load ptr, ptr %data" << n << ", align 1\n"
                            << "  %utf8" << n << " = call ptr @easy_dll_cp_to_utf8(ptr %orig" << n << ", i32 " << cpStr << ")\n"
                            << "  %local" << n << " = alloca ptr\n"
                            << "  store ptr %utf8" << n << ", ptr %local" << n << ", align 1\n";
                    cleanup << "  %after" << n << " = load ptr, ptr %local" << n << ", align 1\n"
                            << "  %nat" << n << " = call ptr @easy_dll_utf8_to_cp(ptr %after" << n << ", i32 " << cpStr << ", i32 0)\n"
                            << "  call void @easy_boundary_free_text(ptr %after" << n << ")\n"
                            << "  %same" << n << " = call i1 @easy_boundary_cstr_equal(ptr %orig" << n << ", ptr %nat" << n << ")\n"
                            << "  br i1 %same" << n << ", label %tkeep" << n << ", label %twb" << n << "\n"
                            << "twb" << n << ":\n"
                            << "  call void @easy_boundary_free_text(ptr %orig" << n << ")\n"
                            << "  store ptr %nat" << n << ", ptr %data" << n << ", align 1\n"
                            << "  br label %tdone" << n << "\n"
                            << "tkeep" << n << ":\n"
                            << "  call void @easy_boundary_free_text(ptr %nat" << n << ")\n"
                            << "  br label %tdone" << n << "\n"
                            << "tdone" << n << ":\n";
                    passed += "ptr %local" + n;
                } else if (eventCp != 0u && !(p.flags & 8) && types.recordContainsText(p.type)) {
                    types.requireTranscode(p.type);
                    prepare << "  %orig" << n << " = load ptr, ptr %data" << n << ", align 1\n"
                            << "  %copy" << n << " = call ptr @" << recordOp("copy", p.type) << "(ptr %orig" << n << ")\n"
                            << "  call void @" << recordOp("rec_transcode", p.type) << "(ptr %copy" << n << ", i32 " << cpStr << ", i1 true)\n"
                            << "  %local" << n << " = alloca ptr\n"
                            << "  store ptr %copy" << n << ", ptr %local" << n << ", align 1\n";
                    cleanup << "  %after" << n << " = load ptr, ptr %local" << n << ", align 1\n"
                            << "  call void @" << recordOp("rec_transcode", p.type) << "(ptr %after" << n << ", i32 " << cpStr << ", i1 false)\n"
                            << "  call void @" << recordOp("rec_release_safe", p.type) << "(ptr %data" << n << ")\n"
                            << "  store ptr %after" << n << ", ptr %data" << n << ", align 1\n";
                    passed += "ptr %local" + n;
                } else {
                    passed += "ptr %data" + n;
                }
            } else {
                // A by-value argument belongs to the handler for the duration of this call.
                const bool owned = types.ownedType(p.type);
                prepare << "  %source" << n << " = load ptr, ptr %data" << n << ", align 1\n";
                if (eventCp != 0u && p.type == abi::sdt_text) {
                    types.usedBoundaryEncoding = true;
                    prepare << "  %copy" << n << " = call ptr @easy_dll_cp_to_utf8(ptr %source" << n << ", i32 " << cpStr << ")\n";
                } else {
                    prepare << "  %copy" << n << " = call ptr @" << (owned ? "easy_copy" : recordOp("copy", p.type))
                            << "(ptr %source" << n << (owned ? (p.type == abi::sdt_bin ? ", i1 true" : ", i1 false") : "") << ")\n";
                    if (eventCp != 0u && types.recordContainsText(p.type)) {
                        types.requireTranscode(p.type);
                        prepare << "  call void @" << recordOp("rec_transcode", p.type)
                                << "(ptr %copy" << n << ", i32 " << cpStr << ", i1 true)\n";
                    }
                }
                prepare << "  %local" << n << " = alloca ptr\n  store ptr %copy" << n << ", ptr %local" << n << "\n";
                cleanup << "  call void @" << (owned ? "easy_release_string_slot" : recordOp("release", p.type))
                        << "(ptr %local" << n << ")\n";
                passed += "ptr %local" + n;
            }
        } else {
            const std::string wire = p.type == abi::sdt_all ? "i32" : ty;
            out << "  %value" << n << " = load " << wire << ", ptr %data" << n << ", align 1\n";
            passed += wire + " %value" + n;
        }
        if (optional) {
            out << "  %tagptr" << n << " = getelementptr %MDATA_INF, ptr " << slot << ", i32 0, i32 1\n"
                << "  %tag" << n << " = load i32, ptr %tagptr" << n << ", align 1\n"
                << "  %given" << n << " = icmp ne i32 %tag" << n << ", 0\n"
                << "  %present" << n << " = zext i1 %given" << n << " to i32\n";
            passed += ", i32 %present" + n;
        }
    }
    out << prepare.str();
    if (trackReturn) {
        out << "  %explicit = alloca i32, align 4\n";
        if (!passed.empty()) passed += ", ";
        passed += "ptr %explicit";
    }
    passed = types.decorateHandlerArgs(method, passed);
    out << (resultType ? "  %ret = call " : "  call ") << types.handlerCallingConvention(method) << ret << " @" << name
        << (trackReturn ? ".event_body" : "") << "(" << passed << ")\n";
    out << cleanup.str();
    if (trackReturn)
        out << "  %flag = load i32, ptr %explicit, align 4\n  %has = icmp ne i32 %flag, 0\n"
            << "  br i1 %has, label %returned, label %done\nreturned:\n";
    if (resultType == edk::abi::sdt_all) {
        out << "  call void @easy_store_any(ptr %result, %easy_any %ret)\n";
        if (eventCp != 0u) {
            types.usedBoundaryEncoding = true;
            out << "  call void @easy_boundary_mdata_utf8_to_cp_inplace(ptr %result, i32 " << cpStr << ", i1 true)\n";
        }
    } else if (resultType) {
        std::string retIr = "%ret";
        if (eventCp != 0u && resultType == abi::sdt_text) {
            types.usedBoundaryEncoding = true;
            out << "  %ret_native = call ptr @easy_dll_utf8_to_cp(ptr %ret, i32 " << cpStr << ", i32 0)\n"
                << "  call void @easy_boundary_free_text(ptr %ret)\n";
            retIr = "%ret_native";
        } else if (eventCp != 0u && types.recordContainsText(resultType)) {
            types.requireTranscode(resultType);
            out << "  call void @" << recordOp("rec_transcode", resultType)
                << "(ptr %ret, i32 " << cpStr << ", i1 false)\n";
        }
        out << "  store " << ret << " " << retIr << ", ptr %result, align 1\n"
            << "  %result_type = getelementptr %MDATA_INF, ptr %result, i32 0, i32 1\n"
            << "  store i32 " << static_cast<int32_t>(resultType) << ", ptr %result_type, align 1\n";
    }
    out << "  br label %done\ndone:\n  ret void\n}\n";
}

} // namespace easyc::codegen::llvm_ir::detail
