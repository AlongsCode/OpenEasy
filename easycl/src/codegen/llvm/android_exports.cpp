#include "llvm/android_exports.hpp"
#include <algorithm>
#include <stdexcept>

namespace easyc::codegen::llvm_ir::detail {

// Java consumes snapshots of public Easy records. Offsets and ownership come
// from RecordEmitter, including the pointer slots of arrays and child records.
void addAndroidType(EncodedProgram &p, RecordEmitter &records, u32 type, const std::string &where) {
    if (!records.recordType(type)) return;
    auto [it, fresh] = p.androidRecords.try_emplace(type);
    auto &record = it->second;
    if (!fresh) {
        if (!record.size) throw std::runtime_error("AAR 不支持循环嵌套的数据类型：" + where);
        return;
    }
    const auto &types = records.model.dataTypes;
    auto dt = std::ranges::find(types, type, &program::DataType::id);
    if (dt == types.end() || !(dt->flags & 1))
        throw std::runtime_error("AAR 复合类型必须是公开的自定义数据类型：" + where);
    record.name = dt->name;
    records.require(type);
    u32 offset = 0;
    for (const auto &field : records.layout(type).fields) {
        const auto name = record.name + "." + field.name;
        if (field.dimensions > 1 || field.dimensions != field.arrayBounds.size())
            throw std::runtime_error("AAR 数组成员只支持一维：" + name);
        addAndroidType(p, records, field.type, name);
        record.fields.push_back({field.name, field.type, offset, field.dimensions != 0,
                                 field.dimensions ? field.arrayBounds.front() : 0u});
        offset += records.irBytes(records.fieldType(field));
    }
    record.size = offset ? offset : 4u;
}

void addAndroidExport(EncodedProgram &p, RecordEmitter &records, const program::Handler &method,
                      const std::string &symbol) {
    if (!records.model.FindAssembly(method.assembly)->IsOrdinary() || isAsyncHandler(method, records.input))
        throw std::runtime_error("AAR 仅导出普通程序集内的同步公开子程序：" + method.name);
    EncodedProgram::AndroidExport api{symbol, method.name, method.resultType, {}, {},
                                      isFallibleHandler(method, records.input)};
    if (api.result) addAndroidType(p, records, api.result, api.name);
    for (const auto &arg : method.argumentVariables) {
        const auto name = api.name + " / " + arg.name;
        if ((arg.flags & (2 | 4)) || arg.dimensions > 1)
            throw std::runtime_error("AAR 不支持参考、可空或多维数组参数：" + name);
        const auto type = arg.type ? arg.type : abi::sdt_int;
        const bool array = (arg.flags & 8) != 0;
        addAndroidType(p, records, type, name);
        if (array) records.arrays.try_emplace(type);
        api.params.push_back(type);
        api.arrays.push_back(array);
    }
    p.androidExports.push_back(std::move(api));
}

// The caller owns the slot before and after a synchronous call. The callee
// may replace its contents, including the shape and elements of an array.
void emitAndroidRelease(std::ostream &out, const EncodedProgram &p, const RecordEmitter &records) {
    IrEmitter em;
    em.beginDefine("", "", "void", "@easy_aar_release", "i32 %type, i32 %array, ptr %slot");
    em.line("%isArray = icmp ne i32 %array, 0");
    em.condBr("%isArray", "arrays", "objects");
    auto dispatch = [&](const char *label, const auto &types, const char *op) {
        em.label(label);
        em.line("switch i32 %type, label %plain [");
        for (const auto &[id, _] : types)
            em.raw("    i32 " + std::to_string(static_cast<i32>(id)) + ", label %" + label + std::to_string(id) + "\n");
        em.line("]");
        for (const auto &[id, _] : types) {
            em.label(std::string(label) + std::to_string(id));
            em.line("call void @" + recordOp(op, id) + "(ptr %slot)");
            em.retVoid();
        }
    };
    dispatch("arrays", records.arrays, "release_array");
    dispatch("objects", p.androidRecords, "release");
    em.label("plain");
    em.line("call void @easy_release_string_slot(ptr %slot)");
    em.line("store ptr null, ptr %slot, align 1");
    em.retVoid();
    em.endDefine();
    out << em.str();
}

} // namespace easyc::codegen::llvm_ir::detail
