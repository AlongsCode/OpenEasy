#pragma once

#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "edk/abi.hpp"
#if __has_include(<yyjson.h>)
#include <yyjson.h>
#else
#include <yyjson/yyjson.h>
#endif
#include <memory>
#include <algorithm>
#include <cctype>
#include <unordered_set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace eobjparse::universal {

inline constexpr std::string_view canonical_tag(std::string_view tag) noexcept {
    if (tag == "column" || tag == "row" || tag == "grid" || tag == "anchor" ||
        tag == "box" || tag == "div") return "container";
    return tag;
}

// A layout names a class by its exported tag or its display name. Never
// choose by library load order when two providers export the same identity.
class TypeIndex {
    std::unordered_map<std::string, uint32_t> types_;
public:
    void add(uint32_t id, std::string_view tag, std::string_view label) {
        for (auto key : {tag, label}) {
            if (key.empty()) continue;
            auto [it, added] = types_.try_emplace(std::string(key), id);
            if (!added && it->second != id) it->second = 0;
        }
    }
    uint32_t resolve(std::string_view tag, bool* ambiguous = nullptr) const {
        const auto it = types_.find(std::string(canonical_tag(tag)));
        if (ambiguous) *ambiguous = it != types_.end() && !it->second;
        return it == types_.end() ? 0 : it->second;
    }
};

// A component is identified by its project ID. The key is used only by
// the AlGUI document (old layouts can give a node distinct id and name).
struct Control {
    std::string name;
    std::string key;
    std::string tag;
    uint32_t type;
    std::string window;
    bool is_window = false;
    uint32_t id = 0;
};

// Provider-private root properties store references to layout resources.
// Window ownership and event targets use the normal .e form records.
inline void set_resources(sections::Form& form, u32 layoutId, u32 styleId, bool page = false) {
    ByteWriter w;
    // Keep the original window record. ALG v2 adds a form kind after the IDs.
    w.U32(page ? 0x02474c41u : 0x01474c41u);
    w.U32(layoutId);
    w.U32(styleId);
    if (page) w.U32(1);
    form.units.front().properties = std::move(w.buffer);
}

struct Window {
    std::string name;
    u32 id = 0, assemblyId = 0, layoutId = 0, styleId = 0;
    bool page = false;
};

inline Window describe(const sections::Form& form) {
    if (form.units.empty()) return {};
    const auto& p = form.units.front().properties;
    if (p.size() != 12 && p.size() != 16) return {};
    ByteReader r(p);
    u32 magic, layoutId, styleId, kind = 0;
    if (!r.U32(magic) || !r.U32(layoutId) || !r.U32(styleId)) return {};
    if (p.size() == 12) {
        if (magic != 0x01474c41u) return {};
    } else if (magic != 0x02474c41u || !r.U32(kind) || kind > 1) return {};
    return {form.name, form.id, form.record.assemblyId, layoutId, styleId, kind == 1};
}

inline constexpr u32 kMobilePageDataType = 0x71000000u;

inline bool is_form(const sections::Form& form) { return describe(form).id != 0; }
inline bool is_page(const sections::Form& form) { return describe(form).page; }
inline bool is_mobile_page(const sections::Form& form) noexcept {
    return !form.units.empty() && form.units.front().dataType == kMobilePageDataType;
}

// Validate the actual form records, including those imported from modules.
// A reference to a library with Windows controls does not by itself create a form.
inline std::string form_target_error(const sections::ProgramResource& resource,
                                     sections::CompileTarget target) {
    using Target = sections::CompileTarget;
    if (sections::IsMobileNativeTarget(target)) {
        for (const auto& form : resource.forms) {
            if (!is_mobile_page(form)) {
                return "移动原生程序 (实验性) 使用 Easy *.ui.ez 声明式界面，不支持 Win32 或 AlGUI 桌面窗体。";
            }
        }
        return {};
    }
    const bool universal = target == Target::UniversalApp;
    for (const auto& form : resource.forms) {
        const auto name = form.name.empty() ? std::string("未命名") : form.name;
        if (is_mobile_page(form)) {
            return "工程含移动原生页面“" + name + "”，请使用安卓/鸿蒙原生程序，或先移除该页面。";
        }
        const auto info = describe(form);
        if (info.id) {
            if (!universal)
                return std::string("工程含 AlGUI ") + (info.page ? "页面" : "窗口") + "“" + name +
                    "”，请使用全平台程序，或先移除该设计。";
        } else if (universal) {
            return "工程含 Win32 窗口“" + name + "”，全平台程序只能使用 AlGUI 窗口。请先迁移或移除该窗口。";
        }
    }
    return {};
}

template<class R>
auto* text_constant(R& resource, u32 id) {
    auto it = std::ranges::find(resource.constants, id, &sections::ResourceConstant::id);
    return it != resource.constants.end() && it->decodedValue.kind == sections::ConstantValue::Kind::Text
        ? &*it : nullptr;
}
template<class R>
auto* layout(R& resource, const sections::Form& f) { return text_constant(resource, describe(f).layoutId); }
template<class R>
auto* style(R& resource, const sections::Form& f) { return text_constant(resource, describe(f).styleId); }

inline std::vector<Window> windows(const sections::ProgramResource& resource) {
    std::vector<Window> result;
    for (const auto& f : resource.forms)
        if (auto w = describe(f); w.id) result.push_back(std::move(w));
    return result;
}

// Keep qualified access in the saved row. Only the expression parser sees
// flat temporary symbols, which cannot change when a control is moved.
struct Scope {
    std::vector<Control> locals;
    std::unordered_map<std::string, std::string> replacements;
    Scope() = default;
    Scope(const std::vector<Control>& all, const std::vector<Window>& forms, u32 assemblyId) {
        const auto current = std::ranges::find(forms, assemblyId, &Window::assemblyId);
        const std::string_view home = current == forms.end() ? std::string_view{} : current->name;
        for (const auto& c : all) {
            if (c.window == home) locals.push_back(c);
            auto alias = c;
            alias.name = "__easy_unit_" + std::to_string(locals.size());
            replacements.emplace(c.window + "." + c.name, alias.name);
            locals.push_back(std::move(alias));
        }
        // The FNE receives the registered name. Keep a symbol until binding so
        // normal variable lookup, source round-trips and diagnostics still apply.
        for (const auto& f : forms)
            locals.push_back({f.name, f.name, f.page ? "page" : "window", edk::abi::sdt_text, f.name, true, f.id});
    }
    // Leave free function calls to ordinary FNE overload resolution.
    std::string expand(std::string_view line) const {
        if (locals.empty() || (!line.contains(".") && !line.contains("。") && !line.contains("．"))) return {};
        return rewrite(line, {}, {});
    }
    static std::string rename_window(std::string_view line, std::string_view from, std::string_view to) {
        if (from.empty() || !line.contains(from)) return {};
        return Scope{}.rewrite(line, from, to);
    }

private:
    std::string rewrite(std::string_view line, std::string_view from, std::string_view to) const {
        auto consume = [&](size_t& i, std::string_view token) {
            if (!line.substr(i).starts_with(token)) return false;
            i += token.size();
            return true;
        };
        auto spaces = [&](size_t& i) {
            while (consume(i, " ") || consume(i, "\t") || consume(i, "　")) {}
        };
        auto dot = [&](size_t& i) { return consume(i, ".") || consume(i, "。") || consume(i, "．"); };
        auto length = [&](size_t i) {
            const auto c = static_cast<unsigned char>(line[i]);
            return std::min<size_t>(line.size() - i, c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4);
        };
        auto identifier = [&](size_t& i) {
            const auto begin = i;
            while (i < line.size()) {
                const auto c = static_cast<unsigned char>(line[i]);
                const auto n = length(i);
                if (c < 0x80 ? c != '_' && !std::isalnum(c)
                    : std::string_view("“”‘’（），。．＋－×÷＝≠＜＞≤≥［］｛｝：　").contains(line.substr(i, n))) break;
                i += n;
            }
            return line.substr(begin, i - begin);
        };
        std::string out;
        size_t last = 0;
        bool member = false;
        for (size_t i = 0; i < line.size();) {
            spaces(i);
            if (i == line.size()) break;
            if (dot(i)) { member = true; continue; }
            const bool nested = member;
            member = false;
            if (consume(i, "'") || consume(i, "//") || consume(i, "‘") || consume(i, "’")) break;
            if (consume(i, "\"")) {
                auto end = line.find('"', i);
                if (end == line.npos) break;
                i = end + 1;
                continue;
            }
            if (consume(i, "“")) {
                for (int depth = 1; depth && i < line.size();) {
                    if (consume(i, "“")) ++depth;
                    else if (consume(i, "”")) --depth;
                    else i += length(i);
                }
                continue;
            }
            const auto begin = i;
            const auto root = identifier(i);
            if (root.empty()) { i += length(i); continue; }
            if (nested) continue;
            size_t end = i;
            spaces(end);
            if (!from.empty()) {
                if (root == from && !(begin && (line[begin-1] == '#' || line[begin-1] == '&')) &&
                    !line.substr(end).starts_with("(") && !line.substr(end).starts_with("（")) {
                    out.append(line.substr(last, begin - last)).append(to);
                    last = i;
                }
                continue;
            }
            if (!dot(end)) continue;
            spaces(end);
            const auto name = identifier(end);
            size_t next = end;
            spaces(next);
            if (name == "销毁" && (consume(next, "(") || consume(next, "（")) &&
                std::ranges::any_of(locals, [&](const auto& c) { return c.is_window && c.tag != "page" && c.name == root; })) {
                spaces(next);
                out.append(line.substr(last, begin - last)).append("销毁设计窗口 (").append(root);
                if (!line.substr(next).starts_with(")") && !line.substr(next).starts_with("）")) out += ", ";
                i = last = next;
                continue;
            }
            const auto match = replacements.find(std::string(root) + "." + std::string(name));
            if (match == replacements.end()) continue;
            out.append(line.substr(last, begin - last)).append(match->second);
            i = last = end;
        }
        if (last) out.append(line.substr(last));
        return out;
    }
};

template<class Resolve>
std::vector<Control> controls(const sections::ProgramResource& resource, Resolve resolve) {
    std::vector<Control> result;
    for (const auto& form : resource.forms) {
        const auto* entry = layout(resource, form);
        if (!entry) continue;
        std::unordered_map<std::string_view, u32> ids;
        for (const auto& unit : form.units) ids.emplace(unit.name, unit.id);
        const auto& text = entry->decodedValue.text;
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
            yyjson_read(text.data(), text.size(), 0), yyjson_doc_free);
        if (!doc) continue;
        auto walk = [&](auto&& self, yyjson_val* array, unsigned depth) -> void {
            if (depth > 64) return;
            size_t i, count;
            yyjson_val* node;
            yyjson_arr_foreach(array, i, count, node) {
                auto get = [&](const char* field) -> std::string {
                    auto* value = yyjson_get_str(yyjson_obj_get(node, field));
                    return value ? value : "";
                };
                auto tag = get("type"), key = get("id"), name = get("name");
                if (name.empty()) name = key;
                if (key.empty()) key = name;
                if (canonical_tag(tag) != tag) tag = "container";
                if (!name.empty()) {
                    const auto type = resolve(tag);
                    const auto it = ids.find(name);
                    if (type && it != ids.end())
                        result.push_back({name, &form == &resource.forms.front() ? key : form.name + "." + key,
                                          tag, type, form.name, false, it->second});
                }
                self(self, yyjson_obj_get(node, "children"), depth + 1);
            }
        };
        walk(walk, yyjson_obj_get(yyjson_obj_get(yyjson_doc_get_root(doc.get()), "window"), "children"), 0);
    }
    return result;
}
} // namespace eobjparse::universal
