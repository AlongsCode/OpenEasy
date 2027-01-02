// Windows 支持库沙盒桥接客户端：组件属性读写、自定义对话框、选择夹点击与编码转换

#ifdef _WIN32

#include "fne_bridge_internal.hpp"

#include <algorithm>
#include <cstdlib>

namespace easycore_ide {

using namespace fne_host_detail;

bool EdkFneHost::read_unit_properties(size_t unit_index, std::vector<FnePropertyItem>& out) const {
    out.clear();
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ReadProperties, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    return read_property_list(rd, out);
}

bool EdkFneHost::read_units_properties_batch(const std::vector<size_t>& unit_indices,
                                             std::vector<std::vector<FnePropertyItem>>& out) const {
    out.clear();
    if (!bridge_ || live_units_.empty() || unit_indices.empty()) return false;
    for (size_t uidx : unit_indices) {
        if (uidx >= live_units_.size()) return false;
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_indices.size()));
    for (size_t uidx : unit_indices) {
        wr.u32(static_cast<uint32_t>(uidx));
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (bridge_->call_raw(fb::RpcOp::ReadPropertiesBatch, wr.data(), wr.size(), rh, rp, nullptr)) {
        fb::WireReader rd(rp.data(), rp.size());
        const uint32_t n = rd.u32();
        if (rd.ok() && n == unit_indices.size()) {
            out.resize(n);
            bool all_ok = true;
            for (uint32_t i = 0; i < n; ++i) {
                if (!read_property_list(rd, out[i])) {
                    all_ok = false;
                    break;
                }
            }
            if (all_ok) return true;
        }
        out.clear();
    }
    // Fallback for older host binaries without ReadPropertiesBatch
    out.resize(unit_indices.size());
    for (size_t i = 0; i < unit_indices.size(); ++i) {
        if (!read_unit_properties(unit_indices[i], out[i])) {
            out.clear();
            return false;
        }
    }
    return true;
}

bool EdkFneHost::set_unit_property(size_t unit_index, int32_t prop_index,
                                   const std::string& value_utf8, uint32_t color_argb,
                                   std::string* out_tip_utf8,
                                   bool* out_recreated) {
    if (out_tip_utf8) out_tip_utf8->clear();
    if (out_recreated) *out_recreated = false;
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    wr.i32(prop_index);
    wr.str(value_utf8);
    wr.u32(color_argb);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::SetProperty, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    const bool recreated = rd.b();
    const std::string tip = rd.str();
    if (!rd.ok()) return false;
    if (out_recreated) *out_recreated = recreated;
    if (out_tip_utf8) *out_tip_utf8 = tip;
    if (rd.remaining() > 0) {
        uint32_t rfid = 0;
        int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (read_live_units(rd, rfid, rw, rh_v, units) && !units.empty()) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.width = rw;
                it->second.height = rh_v;
                it->second.units = std::move(units);
                it->second.synced_valid = false;
                const uint64_t rev = ++bridge_->rev_seq;
                it->second.content_revision = rev;
                it->second.visual_revision = rev;
            }
            return true;
        }
    }
    // 宿主公共属性写回成功后同步本地缓存（-1=名称, 0=左边, 1=顶边, 2=宽度, 3=高度）
    if (prop_index < 8) {
        auto& lu = live_units_[unit_index];
        if (prop_index == -1) {
            std::string trimmed = value_utf8;
            while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t')) trimmed.erase(trimmed.begin());
            while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t')) trimmed.pop_back();
            if (!trimmed.empty()) lu.name = trimmed;
        } else if (prop_index >= 0 && prop_index <= 3) {
            char* ep = nullptr;
            const long v = std::strtol(value_utf8.c_str(), &ep, 10);
            if (ep && ep != value_utf8.c_str()) {
                if (prop_index == 0) lu.left = static_cast<int32_t>(v);
                else if (prop_index == 1) lu.top = static_cast<int32_t>(v);
                else if (prop_index == 2) lu.width = std::max<int32_t>(unit_index == 0 ? 120 : 4, static_cast<int32_t>(v));
                else if (prop_index == 3) lu.height = std::max<int32_t>(unit_index == 0 ? 100 : 4, static_cast<int32_t>(v));
            }
        }
        if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end() &&
            unit_index < it->second.units.size()) {
            it->second.units[unit_index] = lu;
            if (unit_index == 0) {
                it->second.width = lu.width;
                it->second.height = lu.height;
            }
        }
    }
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.synced_valid = false;
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

bool EdkFneHost::set_unit_property_blob(size_t unit_index, int32_t prop_index,
                                        const std::vector<uint8_t>& blob,
                                        std::string* out_tip_utf8,
                                        bool* out_recreated) {
    if (out_tip_utf8) out_tip_utf8->clear();
    if (out_recreated) *out_recreated = false;
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    wr.i32(prop_index);
    wr.blob(blob.data(), blob.size());
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::SetPropertyBlob, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    const bool recreated = rd.b();
    const std::string tip = rd.str();
    if (!rd.ok()) return false;
    if (out_recreated) *out_recreated = recreated;
    if (out_tip_utf8) *out_tip_utf8 = tip;
    if (rd.remaining() > 0) {
        uint32_t rfid = 0;
        int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (read_live_units(rd, rfid, rw, rh_v, units) && !units.empty()) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.width = rw;
                it->second.height = rh_v;
                it->second.units = std::move(units);
            }
        }
    }
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.synced_valid = false;
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

bool EdkFneHost::invoke_customize_dialog(size_t unit_index, int32_t prop_index, bool& out_modified,
                                         uintptr_t owner_hwnd) {
    out_modified = false;
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    if (bridge_->child_pid != 0) {
        ::AllowSetForegroundWindow(bridge_->child_pid);
    }
    // 第三方支持库可能派生独立外部属性编辑器进程（如 ExuiAttributeEditor.exe），允许其平滑置前
    ::AllowSetForegroundWindow(ASFW_ANY);
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    wr.i32(prop_index);
    wr.u64(static_cast<uint64_t>(owner_hwnd));
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    HWND owner = reinterpret_cast<HWND>(owner_hwnd);
    if (!bridge_->call_raw_modal(fb::RpcOp::InvokeCustomize, wr.data(), wr.size(), owner, rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    const bool ok = rd.b();
    const bool mod = rd.b();
    if (!rd.ok()) return false;
    out_modified = mod;
    if (rd.remaining() > 0) {
        uint32_t rfid = 0;
        int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (read_live_units(rd, rfid, rw, rh_v, units) && !units.empty()) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.width = rw;
                it->second.height = rh_v;
                it->second.units = std::move(units);
            }
        }
    }
    if (mod) {
        if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
            it->second.synced_valid = false;
            const uint64_t rev = ++bridge_->rev_seq;
            it->second.content_revision = rev;
            it->second.visual_revision = rev;
        }
    }
    return ok;
}

bool EdkFneHost::click_tab_header(size_t unit_index, int32_t local_x, int32_t local_y,
                                  bool& out_hit_header, bool& out_switched,
                                  int32_t* out_tab_index) {
    out_hit_header = false;
    out_switched = false;
    if (out_tab_index) *out_tab_index = -1;
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    wr.i32(local_x);
    wr.i32(local_y);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ClickTabHeader, wr.data(), wr.size(), rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    const bool hit_header = rd.b();
    const bool switched = rd.b();
    const int32_t tab_index = rd.i32();
    if (!rd.ok()) return false;
    out_hit_header = hit_header;
    out_switched = switched;
    if (out_tab_index) *out_tab_index = tab_index;
    if (rd.remaining() > 0) {
        uint32_t rfid = 0;
        int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (read_live_units(rd, rfid, rw, rh_v, units) && !units.empty()) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.width = rw;
                it->second.height = rh_v;
                it->second.units = std::move(units);
            }
        }
    }
    if (switched) {
        if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
            it->second.synced_valid = false;
            const uint64_t rev = ++bridge_->rev_seq;
            it->second.content_revision = rev;
            it->second.visual_revision = rev;
        }
    }
    return true;
}

bool EdkFneHost::convert_unit_properties(uint32_t data_type, eobjparse::bytes& in_out_props, bool to_gbk) {
    if (!bridge_ || in_out_props.empty()) return false;
    fb::WireWriter wr;
    wr.u32(data_type);
    wr.b(to_gbk);
    wr.blob(in_out_props.data(), in_out_props.size());
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ConvertUnitProperties, wr.data(), wr.size(), rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    const bool converted = rd.b();
    const std::vector<uint8_t> out = rd.blob();
    if (!rd.ok() || !converted || out.empty()) return false;
    in_out_props.assign(out.data(), out.size());
    return true;
}

size_t EdkFneHost::convert_project_win32_properties(eobjparse::Project& project, bool to_gbk) {
    if (!bridge_ || project.resource.forms.empty()) return 0;
    size_t count = 0;
    for (auto& form : project.resource.forms) {
        bool form_changed = false;
        for (auto& unit : form.units) {
            if (unit.properties.empty()) continue;
            if (convert_unit_properties(unit.dataType, unit.properties, to_gbk)) {
                unit.rawPayload.clear();
                form_changed = true;
                ++count;
            }
        }
        if (form_changed) form.rawUnitTable.clear();
    }
    return count;
}

} // namespace easycore_ide

#endif // _WIN32
