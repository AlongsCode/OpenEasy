#include "records.h"
#include "project.h"
#include <edk/runtime_identity.hpp>
#include <eobjparse/project.hpp>

#include <algorithm>
#include <string_view>
#include <variant>

namespace {
using namespace eobjparse;
namespace ids = edk::ids;
namespace sec = eobjparse::sections;
using Key = std::string_view;
using Value = std::variant<std::monostate, int, std::string, bytes>;

template<class T>
T* at(std::vector<T>& rows, int i) {
    return static_cast<std::size_t>(i) < rows.size() ? &rows[i] : nullptr;
}

Value read(const archive::Section& row, Key key) {
    if (key == "类型") {
        const auto kind = archive::ToSectionKind(row.id);
        return kind && *kind <= archive::SectionKind::CompileCondition ? int(row.id >> 24) : 0;
    }
    if (key == "重要") return int(row.important);
    if (key == "对齐") return int(row.align);
    if (key == "长度") return int(row.data.size());
    if (key == "数据") return row.data;
    if (key == "保留") return bytes(row.reserved.data(), row.reserved.size());
    return {};
}

Value read(const sec::SystemInfo& row, Key key) {
    if (key == "主版本") return int(row.major);
    if (key == "次版本") return int(row.minor);
    if (key == "源码主版本") return int(row.sourceMajor);
    if (key == "源码次版本") return int(row.sourceMinor);
    if (key == "字符集") return int(row.charset);
    if (key == "文件类型") return int(row.fileType);
    if (key == "编译目标") return int(row.target);
    return {};
}

Value read(const sec::UserInfo& row, Key key) {
    if (key == "名称" || key == "程序名称") return row.programName;
    if (key == "说明" || key == "程序说明") return row.programDescription;
    if (key == "作者") return row.author;
    if (key == "邮编") return row.postalCode;
    if (key == "地址") return row.address;
    if (key == "电话") return row.phone;
    if (key == "传真") return row.fax;
    if (key == "邮箱") return row.email;
    if (key == "主页") return row.homepage;
    if (key == "版权") return row.copyright;
    if (key == "主版本") return int(row.major);
    if (key == "次版本") return int(row.minor);
    if (key == "构建号") return int(row.build);
    if (key == "修订号") return int(row.revision);
    if (key == "编译插件") return row.compilerPlugin;
    if (key == "写入版本") return int(row.writeVersionInApp);
    if (key == "导出类方法") return int(row.exportPublicClassMethods);
    return {};
}

Value read(const sec::Program& row, Key key) {
    if (key == "分配编号") return int(row.allocatedId);
    if (key == "入口编号") return int(row.mainMethod);
    if (key == "图标") return row.programIcon;
    if (key == "调试命令行") return row.debugCommand;
    if (key == "标识" && row.hasProgramGuid) return bytes(row.programGuid.data(), row.programGuid.size());
    return {};
}

Value read(const sec::LibraryDescriptor& row, Key key) {
    if (key == "文件名") return row.file;
    if (key == "标识") return row.guid;
    if (key == "说明") return row.extra;
    if (key == "主版本") return int(row.major);
    if (key == "次版本") return int(row.minor);
    return {};
}

Value read(const sec::Assembly& row, Key key) {
    if (key == "窗口编号") return int(row.owner);
    if (key == "基类编号") return int(row.baseClass);
    if (key == "标志") return int(row.classFlags);
    if (key == "类型") return int(ids::AssemblyKindOf(row.id));
    return {};
}

Value read(const sec::Handler& row, Key key) {
    if (key == "程序集编号") return int(row.assembly);
    if (key == "返回类型") return int(row.resultType);
    if (key == "语句") return row.code.statements;
    if (key == "行偏移") return row.code.statementOffsets;
    if (key == "块配对") return row.code.blocks;
    if (key == "调用引用") return row.code.callReferences;
    if (key == "变量引用") return row.code.variableReferences;
    if (key == "常量引用") return row.code.constantReferences;
    return {};
}

Value read(const sec::Variable& row, Key key) {
    if (key == "类型") return int(row.type);
    if (key == "维数") return int(row.dimensions);
    if (key == "数组上界") return bytes(row.arrayBounds.data(), row.arrayBounds.size() * sizeof(u32));
    return {};
}

Value read(const sec::DataType& row, Key key) {
    if (key == "成员数") return int(row.memberList.size());
    return {};
}

Value read(const sec::DllCommand& row, Key key) {
    if (key == "文件名") return row.library;
    if (key == "命令名") return row.api;
    if (key == "返回类型") return int(row.returnType);
    return {};
}

Value read(const sec::Form& row, Key key) {
    if (key == "程序集编号") return int(row.record.assemblyId);
    if (key == "组件数") return int(row.units.size());
    if (key == "菜单数") return int(row.menus.size());
    return {};
}

Value read(const sec::FormUnit& row, Key key) {
    if (key == "父编号") return int(row.parent);
    if (key == "根") return int(ids::IsWindowUnitId(row.id));
    if (key == "类型") return int(row.dataType);
    if (key == "库索引") return ids::IsLibraryDataType(row.dataType) ? int(row.dataType >> 16) - 1 : -1;
    if (key == "类型索引") return ids::IsLibraryDataType(row.dataType) ? int(row.dataType & 0xffff) - 1 : -1;
    if (key == "左边") return row.left;
    if (key == "顶边") return row.top;
    if (key == "宽度") return row.width;
    if (key == "高度") return row.height;
    if (key == "停留顺序") return row.tabIndex;
    if (key == "标记") return row.tag;
    if (key == "完整") return int(row.complete);
    if (key == "事件数") return int(row.events.size());
    if (key == "事件") return bytes(row.events.data(), row.events.size() * sizeof(sec::UnitEventBinding));
    if (key == "子组件") return bytes(row.childIds.data(), row.childIds.size() * sizeof(u32));
    if (key == "鼠标指针") return row.cursorData;
    if (key == "属性") return row.properties;
    return {};
}

Value read(const sec::FormMenu& row, Key key) {
    if (key == "标题") return row.caption;
    if (key == "层级") return row.level;
    if (key == "快捷键") return int(row.hotKey);
    if (key == "子程序编号") return int(row.clickEventHandler);
    return {};
}

Value read(const sec::ResourceConstant& row, Key key) {
    if (key == "类型") return int(row.kind);
    if (key == "标志") return int(row.type);
    if (key == "值类型") return int(row.decodedValue.kind);
    if (key == "数据") return row.rawValue;
    if (key == "文本") return row.decodedValue.text;
    if (key == "资源") return row.decodedValue.binary;
    return {};
}

Value read(const sec::SavedNameEntry& row, Key key) {
    if (key == "键值") return int(row.key);
    return {};
}

Value read(const sec::DocumentTabRef& row, Key key) {
    if (key == "类型") return int(row.kind);
    if (key == "数据") return row.rawState;
    return {};
}

Value read(const sec::EventBindingRecord& row, Key key) {
    if (key == "窗口编号") return int(row.formId);
    if (key == "组件编号") return int(row.unitId);
    if (key == "事件索引") return int(row.eventIndex);
    if (key == "子程序编号") return int(row.handlerId);
    return {};
}

Value read(const sec::ClassPublicityRecord& row, Key key) {
    if (key == "编号") return int(row.classId);
    return {};
}

Value read(const sec::ModuleRecord& row, Key key) {
    if (key == "编号") return row.ranges.empty() ? 0 : int(row.ranges.front().id);
    if (key == "文件名") return row.path;
    if (key == "版本") return int(row.version);
    if (key == "长度") return int(row.fileSizeLow);
    return {};
}

Value read(const sec::ModuleRecord2& row, Key key) {
    if (key == "有凭据") return int(row.hasCredentialRecord);
    return {};
}

Value read(const sec::FolderGroup& row, Key key) {
    if (key == "编号") return int(row.index);
    if (key == "父编号") return int(row.parentIndex);
    if (key == "标志") return int(row.flags0);
    if (key == "成员") return bytes(row.memberIds.data(), row.memberIds.size() * sizeof(u32));
    return {};
}

Value read(const std::string& row, Key key) {
    if (key == "名称") return row;
    return {};
}

template<class Row>
Value get(const Row& row, Key key) {
    if constexpr (requires { row.id; })
        if (key == "编号") return int(row.id);
    if constexpr (requires { row.name; })
        if (key == "名称") return row.name;
    if constexpr (requires { row.remark; })
        if (key == "备注") return row.remark;
    if constexpr (requires { row.flags; })
        if (key == "标志") return int(row.flags);
    return read(row, key);
}

// 所有查询都按同一张表的实际大小校验。父索引是父表行号，不能和项目内部 ID 混用。
struct Query {
    int parent;
    int index;
    Key key;
    bool count;

    template<class T>
    Value one(bool present, const T& row) const {
        if (count) return int(present);
        return present && index == 0 ? get(row, key) : Value{};
    }

    template<class Rows>
    Value many(const Rows& rows) const {
        if (count) return int(rows.size());
        if (static_cast<std::size_t>(index) >= rows.size()) return {};
        return get(rows[index], key);
    }

    template<class Rows, class Member>
    Value nested(const Rows& rows, Member items) const {
        if (static_cast<std::size_t>(parent) >= rows.size()) return {};
        return many(rows[parent].*items);
    }

    Value lookup(const Project& p, Key table) const {
        const auto& code = p.program;
        if (table == "系统信息") return one(p.hasSystemInfo, p.systemInfo);
        if (table == "用户信息") return one(p.hasUserInfo, p.userInfo);
        if (table == "程序") return one(p.hasProgram, code);
        if (table == "支持库") return many(code.libraries);
        if (table == "程序集") return many(code.assemblies);
        if (table == "程序集变量") return nested(code.assemblies, &sec::Assembly::variableList);
        if (table == "子程序") return many(code.handlers);
        if (table == "参数") return nested(code.handlers, &sec::Handler::argumentVariables);
        if (table == "局部变量") return nested(code.handlers, &sec::Handler::localVariables);
        if (table == "全局变量") return many(code.globals);
        if (table == "自定义数据类型") return many(code.dataTypes);
        if (table == "成员") return nested(code.dataTypes, &sec::DataType::memberList);
        if (table == "DLL命令") return many(code.dllCommands);
        if (table == "DLL参数") return nested(code.dllCommands, &sec::DllCommand::parameterList);
        if (table == "窗口") return many(p.resource.forms);
        if (table == "组件") return nested(p.resource.forms, &sec::Form::units);
        if (table == "菜单") return nested(p.resource.forms, &sec::Form::menus);
        if (table == "常量") return many(p.resource.constants);
        if (table == "丢失程序") return many(p.lostProgram.savedNames);
        if (table == "旧编辑信息") return many(p.legacyEditInfo.documents);
        if (table == "编辑信息") return many(p.editInfo2.documents);
        if (table == "初始模块") {
            if (!count && key == "子程序编号") {
                const auto& ids = p.initialModules.handlerIds;
                if (static_cast<std::size_t>(index) < ids.size()) return int(ids[index]);
                return {};
            }
            return many(p.initialModules.names);
        }
        if (table == "事件绑定") return many(p.auxInfo1.bindings);
        if (table == "类公开信息") return many(p.auxInfo2.records);
        if (table == "模块") return many(p.moduleRecords.modules);
        if (table == "易包") return many(p.packageInfo.packageNames);
        if (table == "文件夹") return many(p.editFilter.groups);
        if (table == "模块记录2") return many(p.moduleRecords2.records);
        if (table == "关联文件") return many(p.auxInfo3.relatedExternalFiles);
        if (table == "编译条件") {
            if (!count && key == "宏") return many_names(p.compileConditions.macros);
            if (!count && key == "当前" && static_cast<std::size_t>(index) < p.compileConditions.labels.size())
                return int(index == p.compileConditions.activeIndex);
            return many(p.compileConditions.labels);
        }
        return {};
    }
    Value many_names(const std::vector<std::string>& names) const {
        if (static_cast<std::size_t>(index) >= names.size()) return {};
        return names[index];
    }
};

template<class T>
T field(int handle, Key table, Query query) {
    auto p = find_project(handle);
    if (!p) return {};
    auto value = table == "段" ? query.many(project_snapshot(handle).sections) : query.lookup(*p, table);
    if (auto v = std::get_if<T>(&value)) return std::move(*v);
    project_error("工程表、记录索引或字段无效：" + std::string(table) + "." + std::string(query.key));
    return {};
}
} // namespace

int recordCount(int handle, std::string table, int parent) {
    return field<int>(handle, table, {parent, 0, {}, true});
}

int recordNumber(int handle, std::string table, int parent, int index, std::string key) {
    return field<int>(handle, table, {parent, index, key, false});
}

std::string recordText(int handle, std::string table, int parent, int index, std::string key) {
    return field<std::string>(handle, table, {parent, index, key, false});
}

edk::bytes recordData(int handle, std::string table, int parent, int index, std::string key) {
    return field<edk::bytes>(handle, table, {parent, index, key, false});
}

namespace {
bool representable(const Project& p, Key value) {
    return text::DecodeToUtf8(text::EncodeFromUtf8(value, p.Charset()), p.Charset()) == value;
}

bool valid_name(const Project& p, Key name) {
    if (name.empty() || (name.front() >= '0' && name.front() <= '9') ||
        name.find_first_of(" \t\r\n.,:;!?><(){}[]$\\/+*=|\"'`~@#%^&-") != Key::npos ||
        !representable(p, name)) {
        project_error("名称为空、含无效字符或无法按工程字符集保存");
        return false;
    }
    return true;
}

bool named(const auto& collection, Key name) {
    return std::ranges::any_of(collection, [&](const auto& row) {
        return text::CaseInsensitiveEqualUtf8(row.name, name);
    });
}

// 不信任手工编辑过的分配计数器，编号需同时越过表中已使用的低 24 位。
u32 next_serial(const Project& p) {
    const auto& pg = p.program;
    u32 high = ids::Low24(pg.allocatedId);
    auto scan = [&](const auto& rows) {
        for (const auto& row : rows) high = std::max(high, ids::Low24(row.id));
    };
    scan(pg.assemblies); scan(pg.handlers); scan(pg.globals);
    scan(pg.dllCommands); scan(pg.dataTypes);
    scan(p.resource.constants); scan(p.resource.forms);
    for (auto& a : pg.assemblies) scan(a.variableList);
    for (auto& h : pg.handlers) {
        scan(h.argumentVariables);
        scan(h.localVariables);
    }
    for (auto& d : pg.dllCommands) scan(d.parameterList);
    for (auto& t : pg.dataTypes) scan(t.memberList);
    for (auto& f : p.resource.forms) {
        scan(f.units);
        scan(f.menus);
    }
    return high + 1;
}

// 工程中的文件名不含 .fne 后缀。这里只查询已保存的描述符，不执行支持库。
Key stem(Key file) {
    if (file.size() >= 4 && text::CaseInsensitiveEqualUtf8(file.substr(file.size() - 4), ".fne"))
        file.remove_suffix(4);
    return file;
}

bool classic(const Project& p) {
    return !p.program.libraries.empty() &&
           text::CaseInsensitiveEqualUtf8(stem(p.program.libraries.front().file), "krnln");
}

void update_requirements(sec::Program& pg, int library, u32 minTypes) {
    pg.libraryRequirements.resize(pg.libraries.size());
    auto& req = pg.libraryRequirements[library];
    if (req.types >= minTypes && pg.libMinTypeCountsRaw.size() == pg.libraries.size() * 2u) return;
    req.types = std::max(req.types, minTypes);
    auto blobs = sec::EncodeLibraryRequirements(pg.libraryRequirements);
    pg.libMinCmdCountsRaw = std::move(blobs.commandCounts);
    pg.libMinTypeCountsRaw = std::move(blobs.typeCounts);
    pg.libMinConstCountsRaw = std::move(blobs.constantCounts);
}

int fail(std::string message) {
    project_error(std::move(message));
    return -1;
}

void ensure_resource_section(Project& p) {
    p.resource.present = true;
    constexpr auto kind = archive::SectionKind::ProgramResource;
    const auto id = archive::SectionKindId(kind);
    auto& slots = p.sectionSlots;
    if (slots.empty() || std::ranges::find(slots, id, &SectionSlot::id) != slots.end()) return;
    SectionSlot slot;
    slot.id = id;
    slot.name = text::GbkToUtf8(archive::CanonicalSectionNameGbk(kind));
    slot.important = 1;
    slots.insert(std::ranges::find(slots, archive::kClosingSectionId, &SectionSlot::id), std::move(slot));
}
} // namespace

bool updateProjectUnit(int handle, int form, int unit, int x, int y, int width, int height,
                       edk::bytes_view properties, bool updateProperties) {
    auto p = find_project(handle);
    if (!p) return false;
    auto f = at(p->resource.forms, form);
    auto u = f ? at(f->units, unit) : nullptr;
    if (!u || !u->complete) {
        project_error("组件索引无效或组件记录不完整");
        return false;
    }
    if (updateProperties) u->properties.assign(properties.data(), properties.size());
    u->left = x;
    u->top = y;
    u->width = width;
    u->height = height;
    u->rawPayload.clear();
    f->rawUnitTable.clear();
    project_changed(handle);
    return true;
}

int addProjectUnit(int handle, int form, int library, int type, std::string name) {
    auto p = find_project(handle);
    if (!p || !valid_name(*p, name)) return -1;
    auto f = at(p->resource.forms, form);
    if (!f || f->units.empty() || !ids::IsWindowUnitId(f->units.front().id) || !f->units.front().complete)
        return fail("窗口不存在或缺少根组件");
    if (!at(p->program.libraries, library) || library >= 0x1fff || type < 0 || type >= 0xffff)
        return fail("支持库索引或组件类型超出范围");
    if (!p->program.libraryRequirementsValid) return fail("支持库需求表不完整");
    if (text::CaseInsensitiveEqualUtf8(name, f->name) || named(f->units, name) || named(f->menus, name))
        return fail("窗口中已有同名组件或菜单：" + name);
    const auto serial = next_serial(*p);
    if (serial > ids::kLow24Mask) return fail("工程编号已用尽");
    const bool legacy = classic(*p);
    sec::FormUnit u;
    u.id = ids::SetLow24(ids::kKindFormUnit, serial);
    u.dataType = (u32(library + 1) << 16) | u32(type + 1);
    u.name = std::move(name);
    u.flags = u32(edk::form::UnitFlag::Visible);
    u.tabIndex = legacy ? -1 : int(f->units.size()) - 1;
    u.cursorData = {0, 0, 0, 0};
    u.complete = true;
    // 原版直属窗体的组件 parent 为 0。容器已有的子组件及选择夹分隔符保持原顺序。
    if (!legacy) {
        u.parent = f->units.front().id;
        f->units.front().childIds.push_back(u.id);
    }
    const auto index = f->units.size();
    if (!f->itemOrder.empty()) f->itemOrder.push_back({false, index});
    f->units.push_back(std::move(u));
    f->rawUnitTable.clear();
    p->program.allocatedId = serial;
    update_requirements(p->program, library, u32(type + 1));
    project_changed(handle);
    return int(index);
}

int addProjectForm(int handle, std::string name) {
    auto p = find_project(handle);
    if (!p || !valid_name(*p, name)) return -1;
    auto& pg = p->program;
    if (!p->hasProgram || !pg.libraryRequirementsValid) return fail("程序段或支持库需求表不完整");
    if (named(p->resource.forms, name)) return fail("工程中已有同名窗口：" + name);
    const bool legacy = classic(*p);
    int slot = 0;
    if (!legacy) {
        auto win = std::ranges::find_if(pg.libraries, [](const auto& lib) {
            return edk::runtime::same_id(lib.guid, edk::abi::kWin32LibraryGuid);
        });
        if (win == pg.libraries.end() || p->systemInfo.target == sec::CompileTarget::UniversalApp)
            return fail("当前工程没有 Windows 窗口支持库");
        slot = int(win - pg.libraries.begin());
    }
    const auto serial = next_serial(*p);
    if (serial > ids::kLow24Mask - 2u) return fail("工程编号已用尽");
    sec::Form f;
    f.id = ids::SetLow24(ids::kKindForm, serial + 1);
    f.name = std::move(name);
    auto& root = f.units.emplace_back();
    root.id = ids::SetLow24(ids::kKindUnit, serial);
    root.dataType = (u32(slot + 1) << 16) | 1u;
    root.name = f.name;
    root.flags = u32(edk::form::UnitFlag::Visible);
    root.tabIndex = -1;
    root.left = root.top = 50;
    root.width = 380;
    root.height = 250;
    root.cursorData = {0, 0, 0, 0};
    root.complete = true;

    sec::Assembly a;
    a.id = ids::SetLow24(u32(ids::AssemblyKind::Window) << ids::kKindShift, serial + 2);
    a.owner = f.id;
    const auto base = "窗口程序集_" + f.name;
    a.name = base;
    for (int suffix = 1; named(pg.assemblies, a.name); ++suffix) a.name = base + std::to_string(suffix);
    f.record.assemblyId = a.id;

    ensure_resource_section(*p);
    update_requirements(pg, slot, 1u);
    pg.allocatedId = serial + 2;
    pg.assemblies.push_back(std::move(a));
    p->resource.forms.push_back(std::move(f));
    project_changed(handle);
    return int(p->resource.forms.size() - 1);
}

int addProjectLibrary(int handle, std::string file, std::string guid, std::string name, int major, int minor) {
    auto p = find_project(handle);
    if (!p) return -1;
    auto& pg = p->program;
    if (!p->hasProgram || !pg.libraryRequirementsValid) return fail("程序段或支持库需求表不完整");
    file.resize(stem(file).size());
    if (file.empty() || guid.empty() || name.empty() || major < 0 || minor < 0 ||
        file.find_first_of("\\/:.\r\n") != std::string::npos ||
        guid.find_first_of("\r\n") != std::string::npos || name.find_first_of("\r\n") != std::string::npos ||
        !representable(*p, file) || !representable(*p, name) || !representable(*p, guid))
        return fail("支持库文件名、标识、名称或版本不正确");
    for (std::size_t i = 0; i < pg.libraries.size(); ++i) {
        const auto& lib = pg.libraries[i];
        if (text::CaseInsensitiveEqualUtf8(lib.guid, guid)) return int(i);
        if (text::CaseInsensitiveEqualUtf8(stem(lib.file), file)) return fail("同名支持库标识不一致");
    }
    if (pg.libraries.size() >= 0x1fffu) return fail("工程支持库数量超出上限");
    sec::LibraryDescriptor lib;
    lib.file = std::move(file);
    lib.guid = std::move(guid);
    lib.name = std::move(name);
    lib.major = u32(major);
    lib.minor = u32(minor);
    lib.wellFormed = true;
    lib.raw = sec::FormatLibraryDescriptor(lib);
    const int slot = int(pg.libraries.size());
    pg.libraries.push_back(std::move(lib));
    update_requirements(pg, slot, 0);
    project_changed(handle);
    return slot;
}
