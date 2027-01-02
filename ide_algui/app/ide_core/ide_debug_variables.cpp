#include "ide_debug_session_internal.hpp"

#include "edk/abi.hpp"
#include "edk/ids.hpp"

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace debug_detail {

void SourceIndex::load(const eobjparse::Project& proj) {
    target_charset = proj.Charset();

    for (const auto& dt : proj.program.dataTypes) {
        type_names.emplace(dt.id, dt.name);
        for (const auto& m : dt.memberList) member_names.emplace(m.id, m.name);
    }
    for (const auto& g : proj.program.globals) {
        declarations.emplace(g.id, VarDeclInfo{g.name, g.type, g.flags, 0u, 4u, g.dimensions != 0u});
    }
    for (const auto& a : proj.program.assemblies) {
        asm_names.emplace(a.id, a.name);
        if (edk::ids::AssemblyKindOf(a.id) == edk::ids::AssemblyKind::Class) {
            type_names.emplace(a.id, a.name);
            declarations.emplace(a.id, VarDeclInfo{"_自身", a.id, 0, a.id, 3, false});
            for (const auto& m : a.variableList) member_names.emplace(m.id, m.name);
        }
        for (const auto& v : a.variableList) {
            declarations.emplace(v.id, VarDeclInfo{v.name, v.type, v.flags, a.id, 3u, v.dimensions != 0u});
        }
    }
    for (const auto& h : proj.program.handlers) {
        asm_by_handler.emplace(h.id, h.assembly);
        handler_names.emplace(h.id, h.name);
        stmt_rows_by_handler.emplace(h.id, collect_handler_statement_rows(h, target_charset));
        for (const auto& p : h.argumentVariables) {
            declarations.emplace(p.id, VarDeclInfo{p.name, p.type, p.flags, h.id, 1u,
                                                   p.dimensions != 0u || (p.flags & 0x08u) != 0u});
        }
        for (const auto& l : h.localVariables) {
            const VarDeclInfo info{l.name, l.type, l.flags, h.id, 2u, l.dimensions != 0u};
            declarations.emplace(l.id, info);
            // PrepareStaticLocals 会把静态局部迁入全局段并清掉高 4 位作用域（id &= 0x0FFFFFFF），
            // 调试符号表（.edbg / easy_debug_scope_0）里记录的都是迁移后的 ID。
            if ((l.flags & 0x01u) != 0u) {
                declarations.emplace(l.id & 0x0FFFFFFFu, info);
            }
        }
    }
}

std::vector<DebugThread> SourceIndex::build_ui_threads(std::span<const wire::Thread> threads) const {
    std::vector<DebugThread> result;
    result.reserve(threads.size());
    for (const auto& t : threads) {
        const auto name = handler_names.find(t.handler);
        if (name == handler_names.end()) result.push_back({t.tid, 0, {}});
        else result.push_back({t.tid, t.frames, name->second});
    }
    return result;
}

std::vector<DebugStackFrame> SourceIndex::build_ui_frames(std::span<const StepFrame> stack) const {
    std::vector<DebugStackFrame> frames;
    frames.reserve(stack.size());
    for (const auto& sf : stack) {
        DebugStackFrame df;
        df.handler_id = sf.handler;
        df.stmt_offset = sf.source;
        df.frame_ebp = sf.frame;
        if (auto it = handler_names.find(sf.handler); it != handler_names.end())
            df.handler_name = it->second;
        if (auto ait = asm_by_handler.find(sf.handler); ait != asm_by_handler.end()) {
            if (auto nit = asm_names.find(ait->second); nit != asm_names.end())
                df.assembly_name = nit->second;
        }
        if (auto rit = stmt_rows_by_handler.find(sf.handler); rit != stmt_rows_by_handler.end()) {
            for (size_t i = 0; i < rit->second.size(); ++i) {
                if (rit->second[i].offset == sf.source) {
                    df.stmt_index = static_cast<int32_t>(i);
                    break;
                }
                if (rit->second[i].offset <= sf.source) {
                    df.stmt_index = static_cast<int32_t>(i);
                }
            }
        }
        frames.push_back(std::move(df));
    }
    return frames;
}

std::vector<DebugVariableSnapshot> describe_rows(const SourceIndex& index, uint32_t handler,
                                                 const std::vector<values::Row>& rows,
                                                 uint32_t pointer_width) {
    std::vector<DebugVariableSnapshot> vars;
    vars.reserve(rows.size());
    std::vector<size_t> parents(rows.size(), rows.size());
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& [var, text] = rows[i];
        DebugVariableSnapshot snap;
        snap.node = static_cast<uint32_t>(i + 1);
        snap.handler_id = handler;
        snap.var_id = var.id;
        snap.group = var.group;
        snap.type_id = var.type ? var.type : edk::abi::sdt_int;
        snap.is_array = (var.flags & wire::Array) != 0;
        if (!var.parent) {
            auto it = index.declarations.find(var.id);
            if (it == index.declarations.end()) continue;
            const auto& decl = it->second;
            const bool is_static_local = decl.group == 2u && (decl.flags & 0x01u) != 0u;
            const bool group_ok = decl.group == var.group || (is_static_local && var.group == 4u);
            if (!group_ok || (decl.group < 3 && decl.owner_id != handler)) continue;
            if (decl.group == 3) {
                auto owner = index.asm_by_handler.find(handler);
                if (owner == index.asm_by_handler.end() || owner->second != decl.owner_id) continue;
            }
            snap.group = decl.group;
            snap.is_static = is_static_local;
            snap.name = snap.display_name = decl.name;
        } else {
            if (var.parent > i || parents[var.parent - 1] >= vars.size()) continue;
            const auto& parent = vars[parents[var.parent - 1]];
            const bool child_group_ok = parent.group == var.group || (parent.group == 2u && parent.is_static && var.group == 4u);
            if (parent.depth >= values::MaxDepth || !parent.expanded || !child_group_ok) continue;
            snap.group = parent.group;
            snap.is_static = parent.is_static;
            snap.depth = parent.depth + 1;
            if (var.flags & wire::Range) {
                snap.display_name = "[" + std::to_string(var.lo) + " … " + std::to_string(var.hi) + "]";
                snap.name = parent.name;
            } else if (var.flags & wire::Element) {
                snap.display_name = "[" + std::to_string(var.id) + "]";
                snap.name = parent.name + snap.display_name;
            } else {
                auto m = index.member_names.find(var.id);
                if (m == index.member_names.end()) continue;
                snap.display_name = m->second;
                snap.name = parent.name + "." + snap.display_name;
            }
        }
        if (auto it = index.type_names.find(snap.type_id); it != index.type_names.end())
            snap.type_name = it->second;
        else snap.type_name = format_debug_type_name(snap.type_id);
        snap.width = var.width;
        snap.raw_lo = var.lo;
        snap.raw_hi = var.hi;
        snap.readable = (var.flags & wire::Readable) != 0;
        snap.expandable = (var.flags & wire::Expandable) != 0;
        snap.expanded = (var.flags & wire::Expanded) != 0;
        if (!snap.readable) {
            snap.value_text = "<不可读>";
        } else if (snap.is_array) {
            snap.readable = false;
            snap.type_name += "[]";
            if (!(var.flags & wire::Range))
                snap.value_text = (var.hi > 1 ? std::to_string(var.hi) + " 维，" : "") +
                                  std::to_string(var.lo) + " 项";
        } else if (var.flags & wire::Complex) {
            snap.readable = false;
            snap.value_text = snap.expandable ? std::to_string(var.lo) + " 个成员" :
                (var.hi || !index.type_names.contains(var.type) ? "<" + snap.type_name + ">" : "未初始化");
        } else if (var.flags & wire::Binary) {
            snap.value_text = "字节集 (" + std::to_string(var.lo) + " 字节)";
            for (unsigned char byte : text) {
                char hex[4]{};
                std::snprintf(hex, sizeof(hex), " %02X", static_cast<unsigned>(byte));
                snap.value_text += hex;
            }
            if (var.lo > text.size()) snap.value_text += " …";
        } else if (var.flags & wire::Truncated) {
            snap.readable = false;
            snap.value_text = quote_text_preview(text) + " (已截断)";
        } else {
            if (var.flags & wire::Text) snap.text_value = text;
            format_scalar(snap);
            snap.editable = !(var.flags & wire::ReadOnly) && var.width &&
                snap.type_id != edk::abi::Raw(detail::Scalar::DateTime) &&
                detail::scalar_width(snap.type_id, pointer_width) == var.width;
        }
        parents[i] = vars.size();
        vars.push_back(std::move(snap));
    }
    std::stable_sort(vars.begin(), vars.end(), [](const auto& a, const auto& b) { return a.group < b.group; });
    return vars;
}

} // namespace debug_detail

// 6. IdeDebugSession::Impl 线程/帧/变量检查与修改实现

bool IdeDebugSession::Impl::can_inspect(std::string& error) const {
    if (!active || !paused || !can_step || pause_seq == resume_after_seq) {
        error = "当前未暂停在源码位置。";
        return false;
    }
    if (editing) {
        error = "变量正在刷新。";
        return false;
    }
    return true;
}

bool IdeDebugSession::Impl::request_edit(const DebugVariableSnapshot& target, uint32_t op,
                                         std::string_view input, std::string& error) {
    namespace wire = debug_detail::wire;
    namespace values = debug_detail::values;
    std::lock_guard lock(mu);
    if (!can_inspect(error)) return false;
    if (target.revision != revision || !target.node) {
        error = "暂停位置、线程或调用层已改变，请重新选择变量。";
        return false;
    }
    auto it = std::find_if(latest_variables.begin(), latest_variables.end(),
        [&](const auto& item) { return item.node == target.node; });
    if (it == latest_variables.end() || (op == wire::Assign ? !it->editable : !it->expandable)) {
        error = "当前变量不支持此操作。";
        return false;
    }
    values::Request req{op, it->node, {}};
    if (op == wire::Assign && !detail::parse_edit(*it, input, req.bytes)) {
        error = it->type_id == edk::abi::sdt_text ? "文本最多 16 KiB，不能包含空字符。" :
            "输入格式不正确或超出" + it->type_name + "的范围。";
        return false;
    }
    if (op == wire::Assign && it->type_id == edk::abi::sdt_text &&
        !can_replace_text && input.size() > it->text_value.size()) {
        error = "此程序使用旧调试载体，无法加长文本。请使用当前工具链重新编译。";
        return false;
    }
    pending_edit = std::move(req);
    editing = true;
    return true;
}

debug_detail::values::Request IdeDebugSession::Impl::take_edit() {
    std::lock_guard lock(mu);
    return std::exchange(pending_edit, {});
}

void IdeDebugSession::Impl::publish_variables(uint32_t frame, std::vector<DebugVariableSnapshot> vars,
                                              bool success, const char* error,
                                              uint32_t tid, std::vector<DebugStackFrame> frames) {
    {
        std::lock_guard lock(mu);
        if (tid) {
            latest_stack.selected_tid = tid;
            latest_stack.frames = std::move(frames);
            events.push_back(latest_stack);
        }
        selected = frame;
        ++revision;
        for (auto& v : vars) {
            v.revision = revision;
            // 旧载体只能原地覆盖，不能改变调用者表达式已借用的文本，包括展开的成员。
            if (latest_stack.selected_tid != latest_stack.stopped_tid ||
                (frame && !can_replace_text && v.type_id == edk::abi::sdt_text)) v.editable = false;
        }
        latest_variables = vars;
        editing = false;
        DebugEvent event;
        event.kind = DebugEvent::Kind::Variables;
        event.frame_index = frame;
        event.variables = std::move(vars);
        if (!success) {
            event.is_error = true;
            event.text = error ? error : "变量操作失败，请检查展开数量、变量可写性和文本长度。";
        }
        events.push_back(std::move(event));
    }
    cv.notify_all();
}

#ifdef _WIN32

std::vector<DebugVariableSnapshot> IdeDebugSession::Impl::read_live_variables(
    HANDLE process, WorkerRequest& r,
    std::span<const debug_detail::StepFrame> frames, uint32_t frame) const {
    namespace wire = debug_detail::wire;
    using debug_detail::LiveDebugEngine;
    using debug_detail::VarDeclInfo;
    r.slots.clear();
    if (frame >= frames.size()) return {};
    const auto& activation = frames[frame];
    const uint32_t handler = activation.handler;
    const uint64_t bp = activation.frame;
    const uint32_t ptr_size = r.engine.ptr_size();
    // LLVM x86 只有在栈重对齐时才以对齐后的 ESP 为基准。建立 EBP 后、
    // 对齐前可能已保存 EBX/ESI/EDI，必须先扣掉这些槽，不能扫描任意指令字节。
    uint64_t local_frame_base = bp;
    if (r.engine.payload.llvm_debug_map && !r.engine.target_is_64 && bp) {
        for (const auto& h : r.engine.payload.handlers) {
            if (h.handler != handler) continue;
            uint8_t pro[16]{};
            if (!LiveDebugEngine::read_mem(process, r.engine.code_base + h.start, pro, sizeof(pro))) break;
            if (pro[0] != 0x55 || !((pro[1] == 0x89 && pro[2] == 0xe5) ||
                                   (pro[1] == 0x8b && pro[2] == 0xec))) break;
            size_t i = 3;
            while (i < 6 && (pro[i] == 0x53 || pro[i] == 0x56 || pro[i] == 0x57)) ++i;
            if (pro[i] == 0x83 && pro[i + 1] == 0xe4) {
                const auto alignment = 256u - pro[i + 2];
                if (alignment && (alignment & (alignment - 1)) == 0)
                    local_frame_base = (bp - 4u * static_cast<uint64_t>(i - 3)) & ~static_cast<uint64_t>(alignment - 1);
            }
            break;
        }
    }
    const auto asm_it = r.asm_by_handler.find(handler);

    for (const auto& row : r.engine.payload.variables) {
        if (row.handler != handler && row.group != 3u) continue;
        uint64_t address = 0;
        switch (row.group) {
            case 1u: address = bp + row.offset; break;
            case 2u: address = local_frame_base - row.offset; break;
            case 3u: address = r.engine.variable_base + row.offset; break;
            case 4u: address = bp + row.offset; break;
            case 5u: address = bp - row.offset; break;
            case 6u: address = bp + row.offset; break;
            default: continue;
        }

        const auto dit = r.declarations.find(row.id);
        if (dit == r.declarations.end()) continue;
        const VarDeclInfo& decl = dit->second;
        if (decl.group < 3u && decl.owner_id != handler) continue;
        if (decl.group == 3u &&
            (asm_it == r.asm_by_handler.end() || decl.owner_id != asm_it->second)) continue;
        const auto type = decl.type_id ? decl.type_id : edk::abi::sdt_int;
        const bool by_ref = edk::abi::HasFlag(decl.flags, edk::abi::EventArgState::ByRef);
        const bool record = r.type_names.contains(type);
        const bool owned = type == edk::abi::sdt_text || type == edk::abi::sdt_bin;
        const bool explicit_indirect = (row.group == 5u || row.group == 6u);
        const bool legacy_indirect = (row.group == 1u && (by_ref || decl.is_array ||
            (r.engine.payload.llvm_debug_map && (owned || type == edk::abi::kJsonDataType || record))));
        if (explicit_indirect || legacy_indirect) {
            uint64_t ptr = 0;
            address = LiveDebugEngine::read_mem(process, address, &ptr, ptr_size) ? ptr : 0;
        }
        uint32_t flags = decl.is_array ? wire::Array : 0u;
        uint32_t width = detail::scalar_width(type, ptr_size);
        if (type == edk::abi::sdt_text) {
            flags |= wire::Text;
            if (decl.group == 1 && by_ref) flags |= wire::ReadOnly;
        } else if (type == edk::abi::sdt_bin) flags |= wire::Binary;
        else if (record) flags |= wire::Complex;
        else if (!width) flags |= wire::Complex | wire::ReadOnly;
        if (!r.engine.payload.llvm_debug_map) flags |= wire::ReadOnly;
        r.slots.push_back({address, row.id, type, decl.group, width ? width : ptr_size, flags});
    }
    if (r.engine.target_is_64) {
        detail::WindowsMemory<8> memory{process, r.target_charset};
        r.tree.capture(memory, r.slots);
    } else {
        detail::WindowsMemory<4> memory{process, r.target_charset};
        r.tree.capture(memory, r.slots);
    }
    return debug_detail::describe_rows(r, handler, r.tree.rows, ptr_size);
}

#endif // _WIN32

} // namespace easycore_ide::core
