#pragma once

#include "ide_code_compiler.hpp"
#include "ide_project_store.hpp"
#include "ide_window_types.hpp"

#include <edk/abi.hpp>
#include <edk/form_layout.hpp>
#include <edk/ids.hpp>
#include <eobjparse/sections/resource.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::core {

// 跨平台窗体设计器纯业务逻辑层（零 Win32 / 零 AlGUI 依赖）
//   1) 组件事件列表收集 & 事件处理子程序生成（对齐原版 e.exe / MFC PropertyPane.cpp）
//   2) 14 项对齐工具条 + 网格吸附 + 微调几何算法
//   3) 窗口菜单记录与 eobjparse::sections::Form::menus 双向编解码

struct UnitEventOption {
    int32_t     event_index = 0;       // >= 0 为支持库专有事件；-1..-12 为内置全局事件；0x7FFFFFFF 为分隔线
    bool        is_separator = false;
    bool        handled = false;
    std::string name;
    std::string explain;
    uint32_t    return_type = 0;
    std::vector<SdkEventArgMeta> args;
};

struct BuiltinGlobalEventDef {
    uint32_t    flags;
    const char* name;
    int         arg_count;
    const char* arg_names[3];
};

// 原版 e.exe 0x66DDA8（ide/PropertyPane.cpp:185-215）12 个内置全局事件
inline constexpr BuiltinGlobalEventDef kBuiltinGlobalEvents[12] = {
    {0x70000010u, "鼠标左键被按下", 3, {"横向位置", "纵向位置", "功能键状态"}},
    {0x70000010u, "鼠标左键被放开", 3, {"横向位置", "纵向位置", "功能键状态"}},
    {0x70000010u, "被双击",         3, {"横向位置", "纵向位置", "功能键状态"}},
    {0x70000010u, "鼠标右键被按下", 3, {"横向位置", "纵向位置", "功能键状态"}},
    {0x70000010u, "鼠标右键被放开", 3, {"横向位置", "纵向位置", "功能键状态"}},
    {0x70000010u, "鼠标位置被移动", 3, {"横向位置", "纵向位置", "功能键状态"}},
    {0x70000004u, "获得焦点",       0, {nullptr, nullptr, nullptr}},
    {0x70000004u, "失去焦点",       0, {nullptr, nullptr, nullptr}},
    {0x70000014u, "按下某键",       2, {"键代码", "功能键状态", nullptr}},
    {0x70000014u, "放开某键",       2, {"键代码", "功能键状态", nullptr}},
    {0x7000000Cu, "字符输入",       1, {"字符代码", nullptr, nullptr}},
    {0x70000010u, "滚轮被滚动",     2, {"滚动距离", "功能键状态", nullptr}},
};

inline std::string event_handler_name(std::string_view unit_name, std::string_view event_name) {
    if (unit_name.empty() || event_name.empty()) return {};
    std::string out;
    out.reserve(unit_name.size() + event_name.size() + 2);
    out.push_back('_');
    out.append(unit_name);
    out.push_back('_');
    out.append(event_name);
    return out;
}

/// 在易语言纯文本源码中判断是否存在指定名称的 `.子程序 <name>` 声明
inline bool source_has_subprogram(std::string_view source_utf8, std::string_view sub_name) {
    if (source_utf8.empty() || sub_name.empty()) return false;
    static constexpr std::string_view kPrefix = ".子程序 ";
    size_t pos = 0;
    while (pos < source_utf8.size()) {
        size_t nl = source_utf8.find('\n', pos);
        if (nl == std::string_view::npos) nl = source_utf8.size();
        std::string_view line = source_utf8.substr(pos, nl - pos);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.remove_suffix(1);
        }
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
            line.remove_prefix(1);
        }
        if (line.starts_with(kPrefix)) {
            std::string_view rest = line.substr(kPrefix.size());
            while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) rest.remove_prefix(1);
            size_t end = rest.find_first_of(",\t ");
            std::string_view decl_name = (end == std::string_view::npos) ? rest : rest.substr(0, end);
            if (decl_name == sub_name) return true;
        }
        pos = nl + 1;
    }
    return false;
}

/// 收集指定窗口组件类型的全部可选事件（支持库专有事件 + 分隔线 + 12 个内置全局事件）
inline std::vector<UnitEventOption> collect_unit_events(const SdkMetadataIndex& sdk,
                                                        uint32_t data_type,
                                                        std::string_view unit_name,
                                                        std::string_view assembly_source_utf8 = {}) {
    std::vector<UnitEventOption> out;
    const SdkTypeMeta* tm = sdk.find_type_by_id(data_type);
    const uint32_t type_state = tm ? tm->state : 0u;
    const auto dstate = static_cast<edk::abi::DataTypeState>(type_state);

    bool any_custom = false;
    if (tm) {
        for (size_t i = 0; i < tm->events.size(); ++i) {
            const auto& ev = tm->events[i];
            if (ev.name.empty()) continue;
            const auto es = static_cast<edk::abi::EventState>(ev.state);
            if (edk::abi::HasFlag(es, edk::abi::EventState::Hidden)) {
                continue;
            }
            UnitEventOption opt;
            opt.event_index = static_cast<int32_t>(i);
            opt.name = ev.name;
            opt.explain = ev.explain;
            opt.return_type = ev.return_type;
            opt.args = ev.args;
            const std::string hname = event_handler_name(unit_name, opt.name);
            opt.handled = source_has_subprogram(assembly_source_utf8, hname);
            out.push_back(std::move(opt));
            any_custom = true;
        }
    }

    // 非可视功能组件（如时钟、通用对话框）不附带鼠标/键盘/焦点全局事件（对齐 MFC PropertyPane.cpp:4536）
    if (edk::runtime::is_universal_unit(dstate) ||
        edk::abi::HasFlag(dstate, edk::abi::DataTypeState::FunctionProvider)) {
        return out;
    }

    bool sep_added = false;
    for (int g = 0; g < 12; ++g) {
        const auto& ge = kBuiltinGlobalEvents[g];
        const auto es = static_cast<edk::abi::EventState>(ge.flags);
        if (edk::abi::HasFlag(es, edk::abi::EventState::Hidden)) continue;
        if (edk::abi::HasFlag(es, edk::abi::EventState::KeyEvent) &&
            edk::abi::HasFlag(dstate, edk::abi::DataTypeState::CannotGetFocus)) {
            continue;
        }
        if (any_custom && !sep_added) {
            UnitEventOption sep;
            sep.event_index = 0x7FFFFFFF;
            sep.is_separator = true;
            sep.name = "────────────────";
            out.push_back(std::move(sep));
            sep_added = true;
        }
        UnitEventOption opt;
        opt.event_index = -(g + 1);
        opt.name = ge.name;
        if (edk::abi::HasFlag(es, edk::abi::EventState::ReturnInt)) {
            opt.return_type = edk::abi::Raw(edk::abi::SystemDataType::Int);
        } else if (edk::abi::HasFlag(es, edk::abi::EventState::ReturnBool)) {
            opt.return_type = edk::abi::Raw(edk::abi::SystemDataType::Bool);
        } else {
            opt.return_type = 0u;
        }
        for (int a = 0; a < ge.arg_count; ++a) {
            SdkEventArgMeta am;
            am.name = ge.arg_names[a];
            am.type = edk::abi::Raw(edk::abi::SystemDataType::Int);
            am.by_ref = false;
            opt.args.push_back(std::move(am));
        }
        const std::string hname = event_handler_name(unit_name, opt.name);
        opt.handled = source_has_subprogram(assembly_source_utf8, hname);
        out.push_back(std::move(opt));
    }
    return out;
}

/// 获取双击组件时应绑定的默认事件（对齐原版 e.exe / MFC PreviewOpenDefaultEvent59）
inline bool find_default_unit_event(const SdkMetadataIndex& sdk,
                                    uint32_t data_type,
                                    std::string_view unit_name,
                                    UnitEventOption& out_opt,
                                    std::string_view assembly_source_utf8 = {}) {
    const auto opts = collect_unit_events(sdk, data_type, unit_name, assembly_source_utf8);
    for (const auto& o : opts) {
        if (!o.is_separator) {
            out_opt = o;
            return true;
        }
    }
    return false;
}

/// 生成符合易语言语法的事件处理子程序声明块（.子程序 + .参数）
inline std::string build_event_handler_sub_source(std::string_view unit_name,
                                                  const UnitEventOption& ev,
                                                  const SdkMetadataIndex& sdk) {
    const std::string hname = event_handler_name(unit_name, ev.name);
    if (hname.empty()) return {};

    std::string out = "\n.子程序 " + hname;
    if (ev.return_type != 0u) {
        const std::string rtype = sdk.resolve_type_name(ev.return_type);
        if (!rtype.empty()) {
            out += ", " + rtype;
        }
    }
    out += "\n";

    for (size_t i = 0; i < ev.args.size(); ++i) {
        const auto& a = ev.args[i];
        std::string atype = sdk.resolve_type_name(a.type);
        if (atype.empty()) atype = "整数型";
        const std::string aname = a.name.empty() ? ("参数" + std::to_string(i + 1)) : a.name;
        out += ".参数 " + aname + ", " + atype;
        if (a.by_ref) out += ", 参考";
        out += "\n";
    }
    // 第一空行作为声明表与代码体之间的隐藏分隔符，第二空行成为可编辑首条语句行
    out += "\n\n";
    return out;
}

// 2) 窗体设计器对齐、等距、等尺寸、网格吸附与键盘微调几何计算

struct DesignerRect {
    int32_t left = 0;
    int32_t top = 0;
    int32_t width = 0;
    int32_t height = 0;
};

enum class DesignerAlignOp {
    AlignLeft,
    AlignRight,
    AlignTop,
    AlignBottom,
    CenterInFormV,
    CenterInFormH,
    CenterAlignH,
    CenterAlignV,
    DistributeH,
    DistributeV,
    SameWidth,
    SameHeight,
    SameSize,
    SnapToGrid,
};

/// 根据选中的组件索引列表（selected[0] 为主参照组件），计算对齐/等距/等宽等高后的目标矩形
inline bool compute_designer_alignment(DesignerAlignOp op,
                                       int32_t client_w,
                                       int32_t client_h,
                                       std::vector<DesignerRect>& rects,
                                       const std::vector<size_t>& selected,
                                       int32_t grid_w = 8,
                                       int32_t grid_h = 8) {
    std::vector<size_t> sel;
    sel.reserve(selected.size());
    for (size_t idx : selected) {
        if (idx < rects.size() && std::find(sel.begin(), sel.end(), idx) == sel.end()) {
            sel.push_back(idx);
        }
    }
    if (sel.empty()) return false;

    const auto orig = rects;
    const DesignerRect anchor = rects[sel[0]];
    const int32_t anchor_cx = anchor.left + anchor.width / 2;
    const int32_t anchor_cy = anchor.top + anchor.height / 2;
    const int32_t anchor_r  = anchor.left + anchor.width;
    const int32_t anchor_b  = anchor.top + anchor.height;

    switch (op) {
        case DesignerAlignOp::AlignLeft:
            if (sel.size() < 2) return false;
            for (size_t i = 1; i < sel.size(); ++i) rects[sel[i]].left = anchor.left;
            break;
        case DesignerAlignOp::AlignRight:
            if (sel.size() < 2) return false;
            for (size_t i = 1; i < sel.size(); ++i) rects[sel[i]].left = anchor_r - rects[sel[i]].width;
            break;
        case DesignerAlignOp::AlignTop:
            if (sel.size() < 2) return false;
            for (size_t i = 1; i < sel.size(); ++i) rects[sel[i]].top = anchor.top;
            break;
        case DesignerAlignOp::AlignBottom:
            if (sel.size() < 2) return false;
            for (size_t i = 1; i < sel.size(); ++i) rects[sel[i]].top = anchor_b - rects[sel[i]].height;
            break;
        case DesignerAlignOp::CenterInFormH: {
            int32_t min_l = std::numeric_limits<int32_t>::max();
            int32_t max_r = std::numeric_limits<int32_t>::min();
            for (size_t idx : sel) {
                min_l = std::min(min_l, rects[idx].left);
                max_r = std::max(max_r, rects[idx].left + rects[idx].width);
            }
            const int32_t grp_w = max_r - min_l;
            const int32_t dx = (client_w - grp_w) / 2 - min_l;
            for (size_t idx : sel) rects[idx].left = std::max<int32_t>(0, rects[idx].left + dx);
            break;
        }
        case DesignerAlignOp::CenterInFormV: {
            int32_t min_t = std::numeric_limits<int32_t>::max();
            int32_t max_b = std::numeric_limits<int32_t>::min();
            for (size_t idx : sel) {
                min_t = std::min(min_t, rects[idx].top);
                max_b = std::max(max_b, rects[idx].top + rects[idx].height);
            }
            const int32_t grp_h = max_b - min_t;
            const int32_t dy = (client_h - grp_h) / 2 - min_t;
            for (size_t idx : sel) rects[idx].top = std::max<int32_t>(0, rects[idx].top + dy);
            break;
        }
        case DesignerAlignOp::CenterAlignH:
            if (sel.size() < 2) return false;
            for (size_t i = 1; i < sel.size(); ++i) rects[sel[i]].left = anchor_cx - rects[sel[i]].width / 2;
            break;
        case DesignerAlignOp::CenterAlignV:
            if (sel.size() < 2) return false;
            for (size_t i = 1; i < sel.size(); ++i) rects[sel[i]].top = anchor_cy - rects[sel[i]].height / 2;
            break;
        case DesignerAlignOp::DistributeH: {
            if (sel.size() < 3) return false;
            auto ord = sel;
            std::sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { return rects[a].left < rects[b].left; });
            const int32_t first_l = rects[ord.front()].left;
            const int32_t last_r  = rects[ord.back()].left + rects[ord.back()].width;
            int32_t sum_w = 0;
            for (size_t idx : ord) sum_w += rects[idx].width;
            const double gap = static_cast<double>(last_r - first_l - sum_w) / static_cast<double>(ord.size() - 1);
            double cur_x = static_cast<double>(first_l) + rects[ord.front()].width + gap;
            for (size_t i = 1; i + 1 < ord.size(); ++i) {
                rects[ord[i]].left = static_cast<int32_t>(std::llround(cur_x));
                cur_x += rects[ord[i]].width + gap;
            }
            break;
        }
        case DesignerAlignOp::DistributeV: {
            if (sel.size() < 3) return false;
            auto ord = sel;
            std::sort(ord.begin(), ord.end(), [&](size_t a, size_t b) { return rects[a].top < rects[b].top; });
            const int32_t first_t = rects[ord.front()].top;
            const int32_t last_b  = rects[ord.back()].top + rects[ord.back()].height;
            int32_t sum_h = 0;
            for (size_t idx : ord) sum_h += rects[idx].height;
            const double gap = static_cast<double>(last_b - first_t - sum_h) / static_cast<double>(ord.size() - 1);
            double cur_y = static_cast<double>(first_t) + rects[ord.front()].height + gap;
            for (size_t i = 1; i + 1 < ord.size(); ++i) {
                rects[ord[i]].top = static_cast<int32_t>(std::llround(cur_y));
                cur_y += rects[ord[i]].height + gap;
            }
            break;
        }
        case DesignerAlignOp::SameWidth:
            if (sel.size() < 2) return false;
            for (size_t i = 1; i < sel.size(); ++i) rects[sel[i]].width = std::max<int32_t>(4, anchor.width);
            break;
        case DesignerAlignOp::SameHeight:
            if (sel.size() < 2) return false;
            for (size_t i = 1; i < sel.size(); ++i) rects[sel[i]].height = std::max<int32_t>(4, anchor.height);
            break;
        case DesignerAlignOp::SameSize:
            if (sel.size() < 2) return false;
            for (size_t i = 1; i < sel.size(); ++i) {
                rects[sel[i]].width  = std::max<int32_t>(4, anchor.width);
                rects[sel[i]].height = std::max<int32_t>(4, anchor.height);
            }
            break;
        case DesignerAlignOp::SnapToGrid: {
            const int32_t gw = std::max<int32_t>(1, grid_w);
            const int32_t gh = std::max<int32_t>(1, grid_h);
            for (size_t idx : sel) {
                rects[idx].left = ((rects[idx].left + gw / 2) / gw) * gw;
                rects[idx].top  = ((rects[idx].top  + gh / 2) / gh) * gh;
            }
            break;
        }
    }

    for (size_t idx : sel) {
        if (rects[idx].left != orig[idx].left || rects[idx].top != orig[idx].top ||
            rects[idx].width != orig[idx].width || rects[idx].height != orig[idx].height) {
            return true;
        }
    }
    return false;
}

// 3) 菜单编辑器 <-> eobjparse::sections::Form::menus 真实读写与快捷键表

struct DesignerMenuRow {
    uint32_t    id = 0;               // 0x26xxxxxx，新建项为 0，保存时自动分配
    int32_t     level = 0;
    std::string caption;
    std::string name;
    std::string remark;
    int32_t     shortcut_idx = 0;     // 对齐 krnln.fne GetAllQuickKeyStr 持久下标 0..76
    bool        checked = false;
    bool        enabled = true;
    bool        visible = true;
    uint32_t    click_handler_id = 0;
};

/// 完整 77 项快捷键表（与原版 krnln.fne GetAllQuickKeyStr 及 MFC form_menu_editor.h:180-194 顺序 1:1 一致）
inline const std::vector<std::string>& form_menu_shortcut_labels() {
    static const std::vector<std::string> kList = [] {
        std::vector<std::string> v;
        v.reserve(77);
        v.emplace_back("（无）");
        for (char c = 'A'; c <= 'Z'; ++c) {
            v.emplace_back(std::string("Ctrl+") + c);
        }
        static constexpr const char* kPre[] = {"", "Ctrl+", "Shift+", "Ctrl+Shift+"};
        for (const char* p : kPre) {
            for (int n = 1; n <= 12; ++n) {
                v.emplace_back(std::string(p) + "F" + std::to_string(n));
            }
        }
        v.emplace_back("Ins");
        v.emplace_back("Del");
        return v;
    }();
    return kList;
}

inline std::vector<DesignerMenuRow> load_form_menu_rows(const eobjparse::sections::Form& form) {
    std::vector<DesignerMenuRow> rows;
    rows.reserve(form.menus.size());
    const int32_t max_sc = static_cast<int32_t>(form_menu_shortcut_labels().size()) - 1;
    for (const auto& m : form.menus) {
        DesignerMenuRow r;
        r.id = m.id;
        r.level = std::max<int32_t>(0, m.level);
        r.caption = m.caption;
        r.name = m.name;
        r.remark = m.remark;
        r.shortcut_idx = std::clamp(static_cast<int32_t>(m.hotKey), 0, max_sc);
        r.checked = (m.flags & static_cast<uint32_t>(edk::form::MenuFlag::Checked)) != 0u;
        r.enabled = (m.flags & static_cast<uint32_t>(edk::form::MenuFlag::Disabled)) == 0u;
        r.visible = (m.flags & static_cast<uint32_t>(edk::form::MenuFlag::Hidden)) == 0u;
        r.click_handler_id = m.clickEventHandler;
        rows.push_back(std::move(r));
    }
    return rows;
}

inline bool save_form_menu_rows(eobjparse::sections::Form& form,
                                uint32_t& io_allocated_id,
                                const std::vector<DesignerMenuRow>& rows,
                                std::string& out_error) {
    // 校验层级合法性：首项层级为 0，后续项层级不可超过上一项 + 1
    int32_t prev_level = -1;
    for (size_t i = 0; i < rows.size(); ++i) {
        const int32_t lv = rows[i].level;
        if (lv < 0 || (i == 0 && lv != 0) || (i > 0 && lv > prev_level + 1)) {
            out_error = "第 " + std::to_string(i + 1) + " 个菜单项层级不合法（不能越级缩进）";
            return false;
        }
        prev_level = lv;
    }

    uint32_t max_low24 = edk::ids::Low24(io_allocated_id);
    for (const auto& u : form.units) max_low24 = std::max(max_low24, edk::ids::Low24(u.id));
    for (const auto& m : form.menus) max_low24 = std::max(max_low24, edk::ids::Low24(m.id));
    for (const auto& r : rows) {
        if (r.id != 0u) max_low24 = std::max(max_low24, edk::ids::Low24(r.id));
    }

    std::vector<eobjparse::sections::FormMenu> out_menus;
    out_menus.reserve(rows.size());
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        eobjparse::sections::FormMenu m;
        if (r.id != 0u && edk::ids::IsMenuItemId(r.id)) {
            m.id = r.id;
        } else {
            ++max_low24;
            m.id = edk::ids::kKindFormMenu | (max_low24 & edk::ids::kLow24Mask);
        }
        if (!form.units.empty() && form.units.front().dataType)
            m.dataType = window_menu_type(form.units.front().dataType);
        m.name = r.name.empty() ? ("菜单" + std::to_string(i + 1)) : r.name;
        m.remark = r.remark;
        m.hotKey = static_cast<uint32_t>(std::max<int32_t>(0, r.shortcut_idx));
        m.level = r.level;
        uint32_t fl = 0u;
        if (!r.visible) fl |= static_cast<uint32_t>(edk::form::MenuFlag::Hidden);
        if (!r.enabled) fl |= static_cast<uint32_t>(edk::form::MenuFlag::Disabled);
        if (r.checked)  fl |= static_cast<uint32_t>(edk::form::MenuFlag::Checked);
        m.flags = fl;
        m.caption = r.caption;
        m.clickEventHandler = r.click_handler_id;
        m.complete = true;
        out_menus.push_back(std::move(m));
    }

    form.menus = std::move(out_menus);
    form.rawUnitTable.clear();
    form.itemOrder.clear();
    io_allocated_id = std::max(io_allocated_id, max_low24);
    return true;
}

// 4) 跨平台窗体设计器撤销 / 重做快照栈（最多 64 步，新操作自动截断重做分支）

struct DesignerFormState {
    std::string layout_json, layout_css;
    std::vector<eobjparse::sections::FormUnit> layout_units; // 撤销改名或删除时保留组件 ID
    std::vector<std::pair<std::string, uint32_t>> initial_pages; // 页面改名后按窗体 ID 恢复引用
    int32_t form_w = 380;
    int32_t form_h = 250;
    std::vector<FormUnitSnapshot> units;
    std::vector<uint32_t> locked_ids;
    std::string action_label;
    std::vector<uint32_t> selected_ids; // 按选中顺序，首项为主选组件
};

class DesignerUndoStack {
public:
    static constexpr size_t kMaxDepth = 64u;

    void push_before(DesignerFormState before) {
        redo_stack_.clear();
        while (undo_stack_.size() >= kMaxDepth) {
            undo_stack_.pop_front();
        }
        undo_stack_.push_back(std::move(before));
    }

    bool can_undo() const noexcept { return !undo_stack_.empty(); }
    bool can_redo() const noexcept { return !redo_stack_.empty(); }

    size_t undo_depth() const noexcept { return undo_stack_.size(); }
    size_t redo_depth() const noexcept { return redo_stack_.size(); }

    bool undo(const DesignerFormState& current, DesignerFormState& out_target) {
        if (undo_stack_.empty()) return false;
        DesignerFormState target = std::move(undo_stack_.back());
        undo_stack_.pop_back();

        DesignerFormState redo_entry = current;
        redo_entry.action_label = target.action_label;
        while (redo_stack_.size() >= kMaxDepth) {
            redo_stack_.pop_front();
        }
        redo_stack_.push_back(std::move(redo_entry));

        out_target = std::move(target);
        return true;
    }

    bool redo(const DesignerFormState& current, DesignerFormState& out_target) {
        if (redo_stack_.empty()) return false;
        DesignerFormState target = std::move(redo_stack_.back());
        redo_stack_.pop_back();

        DesignerFormState undo_entry = current;
        undo_entry.action_label = target.action_label;
        while (undo_stack_.size() >= kMaxDepth) {
            undo_stack_.pop_front();
        }
        undo_stack_.push_back(std::move(undo_entry));

        out_target = std::move(target);
        return true;
    }

    const std::string& undo_label() const {
        static const std::string kEmpty;
        return undo_stack_.empty() ? kEmpty : undo_stack_.back().action_label;
    }

    const std::string& redo_label() const {
        static const std::string kEmpty;
        return redo_stack_.empty() ? kEmpty : redo_stack_.back().action_label;
    }

    void clear() noexcept {
        undo_stack_.clear();
        redo_stack_.clear();
    }

private:
    std::deque<DesignerFormState> undo_stack_;
    std::deque<DesignerFormState> redo_stack_;
};

} // namespace easycore_ide::core
