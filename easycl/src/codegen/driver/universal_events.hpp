#pragma once
#include "easyc/program/source_offsets.hpp"

#include "easyc/command/builtin.hpp"
#include "easyc/project/events.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/statement.hpp"
#include "event_binding.hpp"
#include "universal_types.hpp"
#include "edk/abi.hpp"
#include "edk/ids.hpp"
#include "eobjparse/binary_io.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/universal_events.hpp"
#include "eobjparse/universal_layout.hpp"
#include "yyjson/yyjson.h"
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easyc::codegen {

namespace detail {

inline bool argCallsRunUi(const eobjparse::program::Argument& arg, std::optional<u16> alguiSlot) {
    using Kind = eobjparse::program::Argument::Kind;
    if (arg.kind == Kind::Call && alguiSlot && arg.library == *alguiSlot && arg.command == 1u) {
        return true;
    }
    for (const auto& r : arg.receiver) {
        if (argCallsRunUi(r, alguiSlot)) return true;
    }
    for (const auto& a : arg.args) {
        if (argCallsRunUi(a, alguiSlot)) return true;
    }
    for (const auto& acc : arg.accessors) {
        if (argCallsRunUi(acc, alguiSlot)) return true;
    }
    return false;
}

inline bool handlerCallsRunUi(const program::ProgramModel& model,
                              const program::Handler& handler,
                              eobjparse::text::Charset charset) {
    std::optional<u16> alguiSlot;
    for (size_t i = 0; i < model.libraries.size(); ++i) {
        if (edk::runtime::same_id(model.libraries[i].guid, edk::abi::kAlGuiLibraryGuid)) {
            alguiSlot = static_cast<u16>(i);
            break;
        }
    }
    if (handler.code.statements.empty()) return false;
    auto decoded = program::DecodeStatementStream(
        edk::bytes::view{handler.code.statements.data(), handler.code.statements.size()}, charset);
    if (!decoded) {
        const auto enc = eobjparse::text::EncodeFromUtf8("运行界面", charset);
        if (enc.empty()) return false;
        const std::string_view raw(reinterpret_cast<const char*>(handler.code.statements.data()),
                                   handler.code.statements.size());
        return raw.find(enc) != std::string_view::npos;
    }
    for (const auto& st : *decoded) {
        if (st.library == eobjparse::program::CallLibrary::kPendingText) {
            if (st.firstText.contains("运行界面")) return true;
            continue;
        }
        if (st.hasCall && alguiSlot && st.library == *alguiSlot && st.command == 1u) {
            return true;
        }
        if (argCallsRunUi(st.receiver, alguiSlot)) return true;
        for (const auto& arg : st.arguments) {
            if (argCallsRunUi(arg, alguiSlot)) return true;
        }
    }
    return false;
}

struct UniversalEvent {
    std::string key;
    PackageFormEvent signature;
};

inline std::vector<UniversalEvent> universalEvents(const edk::abi::lib_info& lib, unsigned slot,
                                                   const edk::abi::lib_data_type_info& type) {
    namespace abi = edk::abi;
    std::vector<UniversalEvent> events;
    if (!type.m_nEventCount) return events;
    const auto* rows = type.m_pEventBegin;
    if (!rows || type.m_nEventCount < 0) throw std::runtime_error("全平台组件的事件表无效");
    const auto* legacy = reinterpret_cast<const abi::event_info*>(rows);
    const bool modern = abi::HasFlag(legacy->m_dwState, abi::EventState::Version2);
    std::unordered_set<std::string> aliases;
    for (int i = 0; i < type.m_nEventCount; ++i) {
        const auto* ext = modern ? rows + i : nullptr;
        const auto* row = modern ? reinterpret_cast<const abi::event_info*>(ext) : legacy + i;
        if (!row->m_szName || abi::HasFlag(row->m_dwState, abi::EventState::Hidden)) continue;
        if (static_cast<size_t>(row->m_nArgCount) > abi::kMaxEvent2ArgCount ||
            (row->m_nArgCount && !row->m_pEventArgInfo))
            throw std::runtime_error("全平台组件的事件参数表无效");
        auto signature = SdkEvent(row, ext, slot, i, abi::Raw(lib.m_nLanguage));
        const auto description = text::DecodeLibraryText(row->m_szExplain ? row->m_szExplain : "", lib.m_nLanguage);
        std::string key(edk::universal::parse_event_description(description).key);
        if (key.empty()) key = signature.name;
        if (key.empty() || !aliases.insert(key).second ||
            (key != signature.name && !aliases.insert(signature.name).second))
            throw std::runtime_error("全平台组件事件名或别名重复：" + signature.name);
        events.push_back({std::move(key), std::move(signature)});
    }
    return events;
}

inline bool matchesUniversalSignature(const program::Handler& handler, const PackageFormEvent& event) {
    namespace abi = edk::abi;
    if (handler.resultType != event.resultType || handler.argumentVariables.size() != event.parameters.size())
        return false;
    if (event.resultType && event.resultType != abi::sdt_int && event.resultType != abi::sdt_bool &&
        event.resultType != abi::sdt_double) return false;
    for (size_t i = 0; i < event.parameters.size(); ++i) {
        const auto& expected = event.parameters[i];
        const auto& actual = handler.argumentVariables[i];
        const auto type = actual.type ? actual.type : abi::sdt_int;
        if (type != expected.type || (actual.flags & 14u) || actual.dimensions || expected.flags || expected.array)
            return false;
        if (type != abi::sdt_int && type != abi::sdt_bool && type != abi::sdt_double && type != abi::sdt_text)
            return false;
    }
    return true;
}

// Emit the ordinary statement stream with actual form resource and handler IDs.
// No intermediate source names are needed, including for private procedures.
struct UiCalls {
    eobjparse::ByteWriter code;
    eobjparse::text::Charset charset;
    const edk::abi::lib_info& library;
    u16 slot;

    void token(eobjparse::program::Token t) { code.U8(eobjparse::program::TokenByte(t)); }
    void call(u16 lib, u32 id, bool nested = false) {
        using T = eobjparse::program::Token;
        token(nested ? T::CallExpression : T::CallStatement);
        code.U32(id);
        code.U16(lib);
        code.U16(0);
        code.U32(0);
        code.U32(0);
        token(T::NoCallTarget);
    }
    u32 require(std::string_view symbol) const {
        for (int i = 0; i < library.m_nCmdCount; ++i) {
            const auto& cmd = library.m_pBeginCmdInfo[i];
            if (cmd.m_shtCategory != -1 && cmd.m_szEgName && cmd.m_szEgName == symbol) return i;
        }
        throw std::runtime_error("AlGUI 支持库缺少命令 " + std::string(symbol));
    }
    void invoke(std::string_view symbol, bool nested = false) {
        call(slot, require(symbol), nested);
    }
    void text(const std::string& value) {
        const auto encoded = eobjparse::text::EncodeFromUtf8(value, charset);
        if (eobjparse::text::DecodeToUtf8(encoded, charset) != value)
            throw std::runtime_error("工程字符集无法表示界面标识 " + value);
        token(eobjparse::program::Token::TextLiteral);
        code.U32(static_cast<u32>(encoded.size() + 1));
        code.ZeroTerminatedRaw(encoded);
    }
    void resources(const eobjparse::universal::Window& window) {
        token(eobjparse::program::Token::ProjectConstant);
        code.U32(window.layoutId);
        token(eobjparse::program::Token::ProjectConstant);
        code.U32(window.styleId);
    }
    void handler(u32 id) {
        token(eobjparse::program::Token::SubprogramAddress);
        code.U32(id);
    }
    void end() { token(eobjparse::program::Token::ArgumentsEnd); }
};

struct UiTarget {
    std::string key;
    u32 type;
    bool page = false;
};

struct UiLayout {
    const eobjparse::universal::TypeIndex types;
    const std::vector<const edk::abi::lib_info*>& libraries;
    std::set<std::pair<u32, u32>>* usedTypes;
    std::unordered_map<u32, std::vector<UniversalEvent>> events;
    std::unordered_map<u32, UiTarget> targets;
    std::unordered_set<std::string_view> pages;
    eobjparse::universal::InitialPages initialPages;

    void prepare(eobjparse::sections::Form& form, eobjparse::sections::ProgramResource& resources,
                 eobjparse::text::Charset charset, bool child) {
        using namespace eobjparse::universal;
        auto* layout = eobjparse::universal::layout(resources, form);
        if (!layout || !style(resources, form))
            throw std::runtime_error(form.name + " 的布局或样式资源不存在。");
        const auto& text = layout->decodedValue.text;
        using Json = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
        Json doc(yyjson_read(text.data(), text.size(), 0), yyjson_doc_free);
        if (!doc) throw std::runtime_error(form.name + " 的布局 JSON 无效。");
        using MutableJson = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;
        MutableJson runtime(yyjson_doc_mut_copy(doc.get(), nullptr), yyjson_mut_doc_free);
        if (!runtime) throw std::runtime_error("无法复制窗口布局 " + form.name);

        const bool page = is_page(form);
        const std::string prefix = child ? form.name + "." : "";
        auto& root = form.units.front();
        targets.emplace(root.id, UiTarget{prefix, 0, page});
        std::unordered_map<std::string, eobjparse::sections::FormUnit*> units;
        for (auto& u : form.units)
            if (&u != &root && !units.emplace(u.name, &u).second)
                throw std::runtime_error(form.name + " 存在重复组件：" + u.name);
        std::unordered_set<std::string> names, keys;
        bool changed = false;
        auto field = [](yyjson_mut_val* node, const char* name) -> std::string {
            const auto* value = yyjson_mut_get_str(yyjson_mut_obj_get(node, name));
            return value ? value : "";
        };
        auto checkInitialPage = [&](yyjson_mut_val* node, bool root) {
            const auto* initial = yyjson_mut_obj_get(node, "initialPage");
            if (!initial) return;
            if (!yyjson_mut_is_str(initial))
                throw std::runtime_error(form.name + " 的 initialPage 必须是页面名称。");
            const std::string_view name(yyjson_mut_get_str(initial), yyjson_mut_get_len(initial));
            if (name.empty()) return;
            if (page && root) throw std::runtime_error(form.name + " 请在页面容器上指定初始页面。");
            if (!pages.contains(name))
                throw std::runtime_error(form.name + " 指定的初始页面不存在或不是页面：" + std::string(name));
            if (page) {
                const std::string target(name);
                if (auto error = initialPages.cycle(form.name, target); !error.empty())
                    throw std::runtime_error(error);
                initialPages.link(form.name, target);
            }
        };
        auto visit = [&](auto&& self, yyjson_mut_val* parent, unsigned depth, LayoutOrigin origin) -> void {
            if (depth > 64) throw std::runtime_error(form.name + " 布局嵌套过深。");
            auto* children = yyjson_mut_obj_get(parent, "children");
            // Legacy window records already contain surface coordinates.
            const auto mode = page ? layout_mode(parent, depth == 0) : std::string{};
            size_t i, count;
            yyjson_mut_val* node;
            yyjson_mut_arr_foreach(children, i, count, node) {
                self(self, node, depth + 1, origin.place(node, mode));
                if (yyjson_mut_obj_get(node, "events") || yyjson_mut_obj_get(node, "onClick"))
                    throw std::runtime_error(form.name + " 请在窗口程序集中使用 _组件名_事件名，移除布局中的 events 或 onClick。");
                auto name = field(node, "name");
                auto id = field(node, "id");
                if (name.empty()) name = id;
                if (id.empty() && !name.empty()) {
                    if (!yyjson_mut_obj_add_strcpy(runtime.get(), node, "id", name.c_str()))
                        throw std::runtime_error("无法关联组件 " + name);
                    id = name;
                    changed = true;
                }
                if (!name.empty() && (!names.insert(name).second || !keys.insert(id).second))
                    throw std::runtime_error(form.name + " 存在重复组件名称或标识：" + name);
                const auto tag = field(node, "type");
                const auto type = resolveUniversalType(types, tag);
                if (!type && tag == "page_host")
                    throw std::runtime_error(form.name + " 需要支持页面容器的 AlGUI 支持库。");
                if (!type) continue; // Unbound JSON nodes may have no FNE type.
                const auto slot = (type >> 16) - 1;
                // Anonymous layout nodes also need their widget provider at runtime.
                if (usedTypes) usedTypes->emplace(slot, (type & 0xffffu) - 1);
                const auto& lib = *libraries[slot];
                const auto& dt = lib.m_pDataType[(type & 0xffffu) - 1];
                const auto runtimeTag = dt.m_szEgName ? easyc::text::DecodeLibraryText(dt.m_szEgName, lib.m_nLanguage) : tag;
                if (runtimeTag == "page_host") {
                    if (name.empty()) throw std::runtime_error(form.name + " 中的页面容器需要名称。");
                    checkInitialPage(node, false);
                }
                if (!runtimeTag.empty() && runtimeTag != tag && canonical_tag(tag) == tag) {
                    if (!yyjson_mut_obj_put(node, yyjson_mut_str(runtime.get(), "type"),
                                             yyjson_mut_strcpy(runtime.get(), runtimeTag.c_str())))
                        throw std::runtime_error("无法转换组件类型：" + tag);
                    changed = true;
                }
                if (name.empty()) continue;
                const auto unit = units.find(name);
                if (unit == units.end()) throw std::runtime_error(form.name + " 缺少组件记录：" + name);
                unit->second->dataType = type;
                targets.emplace(unit->second->id, UiTarget{prefix + id, type});
                auto [table, added] = events.try_emplace(type);
                if (added) table->second = universalEvents(lib, slot, dt);
            }
        };
        auto* window = yyjson_mut_obj_get(yyjson_mut_doc_get_root(runtime.get()), "window");
        if (!yyjson_mut_is_obj(window))
            throw std::runtime_error(form.name + " 的布局缺少 window 对象。");
        checkInitialPage(window, true);
        // Only the .e form record determines the kind. Never let manually
        // edited layout JSON turn a native window into a page or vice versa.
        if (yyjson_mut_obj_remove_str(window, "page")) changed = true;
        if (page) {
            if (!yyjson_mut_obj_add_bool(runtime.get(), window, "page", true))
                throw std::runtime_error("无法标记页面 " + form.name);
            changed = true;
        }
        visit(visit, window, 0, {});
        if (changed) {
            std::unique_ptr<char, decltype(&std::free)> json(yyjson_mut_write(runtime.get(), 0, nullptr), std::free);
            if (!json) throw std::runtime_error("无法写入窗口布局 " + form.name);
            layout->decodedValue.text = json.get();
            layout->rawBody.clear();
            layout->rawValue = eobjparse::sections::EncodeConstantValue(layout->decodedValue, charset);
        }
    }

    void bind(const project::EventBinding& event, const program::Handler& h, UiCalls& code) const {
        const auto target = targets.find(event.unitId);
        if (target == targets.end())
            throw std::runtime_error(event.unitName + " 的界面事件找不到对应的组件类型。");
        const auto& [key, type, page] = target->second;
        if (event.owner == project::EventOwner::Form) {
            const auto specs = eobjparse::universal::form_events(page);
            const auto spec = std::ranges::find(specs, event.eventName, &eobjparse::universal::FormEventSpec::name);
            if (spec == specs.end()) return;
            if (!h.argumentVariables.empty() || h.resultType != (spec->veto ? edk::abi::sdt_bool : 0u))
                throw std::runtime_error(h.name + (spec->veto ? " 应为无参数、返回逻辑型的子程序" : " 应为无参数、无返回值的子程序"));
            if (spec->key == "ready" && key.empty()) {
                code.invoke("BindAction");
                code.text("__window_ready__");
            } else {
                code.invoke(spec->veto ? "BindTypedEvent" : "BindEvent");
                code.text(key);
                code.text(std::string(spec->key));
            }
        } else {
            const auto& table = events.at(type);
            const auto found = std::ranges::find_if(table, [&](const auto& e) {
                return e.signature.name == event.eventName;
            });
            if (found == table.end()) return; // An ordinary method may share the unit prefix.
            const bool typed = h.resultType || !h.argumentVariables.empty();
            if (typed && !matchesUniversalSignature(h, found->signature))
                throw std::runtime_error(h.name + " 的参数或返回值与 " + event.unitName + "." + event.eventName + " 不匹配");
            code.invoke(typed ? "BindTypedEvent" : "BindEvent");
            code.text(key);
            code.text(found->key);
        }
        code.handler(h.id);
        code.end();
    }
};

} // namespace detail

// ResolveEventHandlers owns the window assembly and event naming rules. The
// adapter translates those bindings to AlGUI calls only on the build copy.
inline void prepareUniversalEvents(program::ProgramModel& model,
                                   eobjparse::sections::ProgramResource& resources,
                                   u32 entryId, eobjparse::text::Charset charset,
                                   const std::vector<const edk::abi::lib_info*>& libraries,
                                   std::set<std::pair<u32, u32>>* usedTypes = nullptr,
                                   program::SourceIndex* sources = nullptr) {
    namespace ui = eobjparse::universal;
    if (std::ranges::none_of(resources.forms, ui::is_form)) return; // Manual RunUi programs have no designed windows.
    const auto lib = std::ranges::find_if(libraries, [](const auto* l) {
        return l && l->m_szGuid && edk::runtime::same_id(l->m_szGuid, edk::abi::kAlGuiLibraryGuid);
    });
    if (lib == libraries.end()) throw std::runtime_error("全平台窗口需要 AlGUI 支持库。");
    detail::UiCalls calls{{}, charset, **lib, static_cast<u16>(lib - libraries.begin())};
    detail::UiLayout layout{universalTypeIndex(libraries), libraries, usedTypes, {}, {}, {}, {}};
    const auto main = ui::describe(resources.forms.front());
    if (!main.id || main.page) throw std::runtime_error("全平台程序必须以窗口作为主界面。");
    for (const auto& form : resources.forms)
        if (ui::is_page(form)) layout.pages.insert(form.name);
    if (!layout.pages.empty()) calls.require("PushPage");
    std::unordered_set<std::string> names;
    std::unordered_set<u32> windows;
    for (auto& form : resources.forms) {
        const auto window = ui::describe(form);
        if (!window.id) continue; // An imported module may contain unused Win32 resources.
        if (window.page && window.id == entryId)
            throw std::runtime_error(window.name + " 是页面，请将它设为窗口的初始页面。");
        const auto* owner = model.FindAssembly(window.assemblyId);
        if (!owner || !owner->IsWindow() || owner->owner != window.id)
            throw std::runtime_error("窗口“" + window.name + "”没有关联到有效的窗口程序集。");
        if (!windows.insert(window.id).second) throw std::runtime_error("窗口 ID 重复。");
        if (window.name.empty() || !names.insert(window.name).second)
            throw std::runtime_error("窗口名称为空或重复：" + window.name);
        const bool child = window.id != main.id;
        layout.prepare(form, resources, charset, child);
        if (child) {
            calls.invoke("RegisterDesign");
            calls.text(window.name);
            calls.resources(window);
            calls.end();
        }
    }

    auto entry = std::ranges::find(model.handlers, entryId, &program::Handler::id);
    const auto events = project::ResolveEventHandlers(model, resources);
    for (const auto& b : events.bindings) {
        if (!windows.contains(b.formId)) continue;
        if (b.handlerId == entryId && b.formId == main.id && b.owner == project::EventOwner::Form &&
            b.eventName == "创建完毕") entry = model.handlers.end();
        layout.bind(b, *model.FindHandler(b.handlerId), calls);
    }

    if (entry != model.handlers.end() && detail::handlerCallsRunUi(model, *entry, charset)) {
        auto& body = entry->code;
        if (sources && !calls.code.buffer.empty())
            if (auto* origins = sources->find(entry->id))
                origins->passes.push_back({{static_cast<u32>(calls.code.buffer.size()), 0}});
        calls.code.Raw(body.statements.data(), body.statements.size());
        body.statements = std::move(calls.code.buffer);
        if (!program::ReindexHandlerCode(body)) throw std::runtime_error("无法为界面事件重建入口索引。");
        model.mainMethod = entry->id;
        return;
    }
    if (entry != model.handlers.end()) {
        calls.call(eobjparse::program::CallLibrary::kUserSubprogram, entry->id);
        calls.end();
    }
    const auto* ret = command::FindByReserved(static_cast<u16>(command::ReservedCode::Return));
    if (!ret) throw std::runtime_error("缺少内置返回命令。");
    calls.call(0, ret->command);
    calls.invoke("RunUi", true);
    calls.resources(main);
    calls.end();
    calls.end();

    program::Handler startup{};
    startup.id = 0x0401F001u;
    while (model.FindHandler(startup.id)) ++startup.id;
    startup.assembly = main.assemblyId;
    startup.resultType = edk::abi::sdt_int;
    startup.name = "_easy_universal_main";
    startup.code.statements = std::move(calls.code.buffer);
    if (!program::ReindexHandlerCode(startup.code))
        throw std::runtime_error("无法为全平台自动启动入口生成语句索引。");
    for (auto& a : model.assemblies)
        if (a.id == startup.assembly) a.members.push_back(startup.id);
    model.mainMethod = startup.id;
    model.handlers.push_back(std::move(startup));
}

} // namespace easyc::codegen
