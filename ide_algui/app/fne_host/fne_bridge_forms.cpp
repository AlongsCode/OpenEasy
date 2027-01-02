// Windows 支持库沙盒桥接客户端：设计窗体生命周期、组件增删改位、Z 序、快照导出与离屏取帧

#ifdef _WIN32

#include "fne_bridge_internal.hpp"

#include "edk/form_layout.hpp"

#include <algorithm>

namespace easycore_ide {

using namespace fne_host_detail;

bool EdkFneHost::create_demo_form(alg_native_handle /*host_handle*/, int32_t w, int32_t h,
                                  const std::string& title_utf8, std::string& out_error) {
    if (!core_.loaded || !bridge_) {
        out_error = "核心库未就绪";
        return false;
    }
    const uint32_t fid = 0x52010001u;
    fb::WireWriter wr;
    wr.u32(fid);
    wr.i32(w);
    wr.i32(h);
    wr.str(title_utf8);
    wr.b(show_grid_);
    wr.i32(grid_w_);
    wr.i32(grid_h_);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::CreateDemoForm, wr.data(), wr.size(), rh, rp, &out_error)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!read_live_units(rd, rfid, rw, rh_v, units)) {
        out_error = "解码示例窗体单元失败";
        return false;
    }
    BridgedFormCache cache{};
    cache.form_id = rfid;
    cache.title = title_utf8;
    cache.width = rw;
    cache.height = rh_v;
    cache.is_demo = true;
    cache.has_loaded_props = false;
    cache.synced_valid = true;
    cache.synced_show_grid = show_grid_;
    cache.synced_grid_w = grid_w_;
    cache.synced_grid_h = grid_h_;
    const uint64_t rev = ++bridge_->rev_seq;
    cache.content_revision = rev;
    cache.visual_revision = rev;
    cache.units = units;
    bridge_->forms[rfid] = std::move(cache);
    form_id_ = rfid;
    live_units_ = std::move(units);
    return true;
}

bool EdkFneHost::load_form_from_project(alg_native_handle /*host_handle*/,
                                        const eobjparse::sections::Form& form,
                                        std::string& out_error) {
    if (!core_.loaded || !bridge_) {
        out_error = "核心库未就绪";
        return false;
    }
    const uint32_t fid = form.id ? form.id : 0x52010001u;
    fb::WireWriter wr;
    wr.u32(fid);
    wr.str(form.name);
    wr.b(show_grid_);
    wr.i32(grid_w_);
    wr.i32(grid_h_);
    wr.u32(static_cast<uint32_t>(form.units.size()));
    for (const auto& u : form.units) {
        wr.u32(u.id);
        wr.u32(u.parent);
        wr.u32(u.dataType);
        wr.str(u.name);
        wr.i32(u.left);
        wr.i32(u.top);
        wr.i32(u.width);
        wr.i32(u.height);
        wr.blob(u.properties.data(), u.properties.size());
        wr.str(u.tag);
        wr.b(edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Visible));
        wr.b(edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Disabled));
        wr.blob(u.cursorData.data(), u.cursorData.size());
    }
    std::vector<std::string> top_menus;
    for (const auto& m : form.menus) {
        if (m.level == 0 && !m.caption.empty() && m.caption != "-") {
            top_menus.push_back(m.caption);
        }
    }
    wr.u32(static_cast<uint32_t>(top_menus.size()));
    for (const auto& mt : top_menus) wr.str(mt);
    // 尾段附加各组件 childIds（含选择夹 0 分页分隔符，向后兼容旧版宿主）
    wr.u32(static_cast<uint32_t>(form.units.size()));
    for (const auto& u : form.units) {
        wr.u32(static_cast<uint32_t>(u.childIds.size()));
        for (uint32_t cid : u.childIds) wr.u32(cid);
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::LoadForm, wr.data(), wr.size(), rh, rp, &out_error)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!read_live_units(rd, rfid, rw, rh_v, units)) {
        out_error = "解码工程设计窗体失败";
        return false;
    }
    BridgedFormCache cache{};
    cache.form_id = rfid;
    cache.title = form.name;
    cache.width = rw;
    cache.height = rh_v;
    cache.is_demo = false;
    cache.has_loaded_props = (!form.units.empty() && !form.units.front().properties.empty());
    cache.synced_valid = true;
    cache.synced_show_grid = show_grid_;
    cache.synced_grid_w = grid_w_;
    cache.synced_grid_h = grid_h_;
    const uint64_t rev = ++bridge_->rev_seq;
    cache.content_revision = rev;
    cache.visual_revision = rev;
    cache.replay_form = form;
    cache.units = units;
    bridge_->forms[rfid] = std::move(cache);
    form_id_ = rfid;
    live_units_ = std::move(units);
    return true;
}

bool EdkFneHost::set_active_form(uint32_t form_id) {
    if (!bridge_) return false;
    auto it = bridge_->forms.find(form_id);
    if (it == bridge_->forms.end()) return false;
    form_id_ = form_id;
    live_units_ = it->second.units;
    return true;
}

bool EdkFneHost::has_form(uint32_t form_id) const {
    return bridge_ && bridge_->forms.find(form_id) != bridge_->forms.end();
}

void EdkFneHost::set_grid_options(bool show_grid, int32_t grid_w, int32_t grid_h) {
    show_grid_ = show_grid;
    grid_w_ = std::clamp(grid_w, 2, 64);
    grid_h_ = std::clamp(grid_h, 2, 64);
}

bool EdkFneHost::set_form_menus(const std::vector<eobjparse::sections::FormMenu>& menus) {
    if (!bridge_ || !core_.loaded || live_units_.empty()) return false;
    std::vector<std::string> top_menus;
    for (const auto& m : menus) {
        if (m.level == 0 && !m.caption.empty() && m.caption != "-") {
            top_menus.push_back(m.caption);
        }
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(top_menus.size()));
    for (const auto& mt : top_menus) wr.str(mt);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::SetFormMenus, wr.data(), wr.size(), rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (read_live_units(rd, rfid, rw, rh_v, units)) {
        live_units_ = units;
        if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
            it->second.units = std::move(units);
            it->second.replay_form.menus = menus;
            it->second.synced_valid = false;
            const uint64_t rev = ++bridge_->rev_seq;
            it->second.content_revision = rev;
            it->second.visual_revision = rev;
        }
    }
    return true;
}

void EdkFneHost::sync_form_bounds(alg_native_handle /*host_handle*/, int32_t w, int32_t h,
                                  const std::string& title_utf8) {
    if (!bridge_ || bridge_->pipe == INVALID_HANDLE_VALUE || live_units_.empty()) return;
    const int32_t eff_w = std::max<int32_t>(120, w);
    const int32_t eff_h = std::max<int32_t>(100, h);
    bool size_same = false;
    bool grid_same = false;
    bool title_same = false;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        size_same = (it->second.width == eff_w && it->second.height == eff_h);
        grid_same = (it->second.synced_show_grid == show_grid_ &&
                     it->second.synced_grid_w == grid_w_ &&
                     it->second.synced_grid_h == grid_h_);
        title_same = (title_utf8.empty() || it->second.has_loaded_props || it->second.title == title_utf8);
        if (it->second.synced_valid && size_same && grid_same && title_same) {
            return;
        }
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.i32(eff_w);
    wr.i32(eff_h);
    wr.str(title_utf8);
    wr.b(show_grid_);
    wr.i32(grid_w_);
    wr.i32(grid_h_);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (bridge_->call_raw(fb::RpcOp::SyncForm, wr.data(), wr.size(), rh, rp, nullptr)) {
        bool synced_units = false;
        if (!rp.empty()) {
            fb::WireReader rd(rp.data(), rp.size());
            uint32_t rfid = 0;
            int32_t rw = 0, rh_v = 0;
            std::vector<FneLiveUnit> units;
            if (read_live_units(rd, rfid, rw, rh_v, units) && !units.empty()) {
                live_units_ = units;
                if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                    it->second.width = eff_w;
                    it->second.height = eff_h;
                    if (!title_utf8.empty()) it->second.title = title_utf8;
                    it->second.synced_valid = true;
                    it->second.synced_show_grid = show_grid_;
                    it->second.synced_grid_w = grid_w_;
                    it->second.synced_grid_h = grid_h_;
                    if (!size_same || !grid_same || !title_same) {
                        const uint64_t rev = ++bridge_->rev_seq;
                        it->second.visual_revision = rev;
                        if (!size_same || !title_same) it->second.content_revision = rev;
                    }
                    it->second.units = std::move(units);
                }
                synced_units = true;
            }
        }
        if (!synced_units) {
            live_units_.front().width = eff_w;
            live_units_.front().height = eff_h;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.width = eff_w;
                it->second.height = eff_h;
                if (!title_utf8.empty()) it->second.title = title_utf8;
                it->second.synced_valid = true;
                it->second.synced_show_grid = show_grid_;
                it->second.synced_grid_w = grid_w_;
                it->second.synced_grid_h = grid_h_;
                if (!size_same || !grid_same || !title_same) {
                    const uint64_t rev = ++bridge_->rev_seq;
                    it->second.visual_revision = rev;
                    if (!size_same || !title_same) it->second.content_revision = rev;
                }
                if (!it->second.units.empty()) {
                    it->second.units.front().width = eff_w;
                    it->second.units.front().height = eff_h;
                }
            }
        }
    }
}

bool EdkFneHost::add_unit_by_type(uint32_t data_type, int32_t x, int32_t y, int32_t w, int32_t h,
                                  std::string& out_error, uint32_t parent_id) {
    if (!bridge_ || live_units_.empty()) {
        out_error = "尚未创建设计窗体";
        return false;
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(data_type);
    wr.i32(x);
    wr.i32(y);
    wr.i32(w);
    wr.i32(h);
    wr.u32(parent_id);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::AddUnit, wr.data(), wr.size(), rh, rp, &out_error)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!read_live_units(rd, rfid, rw, rh_v, units)) {
        out_error = "解码新增组件列表失败";
        return false;
    }
    live_units_ = units;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.units = std::move(units);
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

bool EdkFneHost::add_unit_with_data(uint32_t data_type, const std::string& preferred_name,
                                    int32_t x, int32_t y, int32_t w, int32_t h,
                                    const std::vector<uint8_t>& prop_blob,
                                    std::string& out_error, uint32_t parent_id,
                                    const UnitBaseProps* base_props) {
    if (!bridge_ || live_units_.empty()) {
        out_error = "尚未创建设计窗体";
        return false;
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(data_type);
    wr.str(preferred_name);
    wr.i32(x);
    wr.i32(y);
    wr.i32(w);
    wr.i32(h);
    wr.blob(prop_blob.empty() ? nullptr : prop_blob.data(), prop_blob.size());
    wr.u32(parent_id);
    if (base_props) {
        wr.b(true);
        wr.str(base_props->tag);
        wr.b(base_props->visible);
        wr.b(base_props->disabled);
        wr.blob(base_props->cursor_data.empty() ? nullptr : base_props->cursor_data.data(),
                base_props->cursor_data.size());
        wr.i32(base_props->tab_page);
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::AddUnitWithData, wr.data(), wr.size(), rh, rp, &out_error)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!read_live_units(rd, rfid, rw, rh_v, units)) {
        out_error = "解码克隆组件列表失败";
        return false;
    }
    live_units_ = units;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.units = std::move(units);
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

bool EdkFneHost::remove_unit(size_t unit_index) {
    if (!bridge_ || unit_index == 0 || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::RemoveUnit, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!read_live_units(rd, rfid, rw, rh_v, units)) return false;
    live_units_ = units;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.units = std::move(units);
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

size_t EdkFneHost::remove_units_batch(const std::vector<uint32_t>& unit_ids) {
    if (!bridge_ || unit_ids.empty() || live_units_.size() <= 1u) return 0u;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_ids.size()));
    for (uint32_t uid : unit_ids) wr.u32(uid);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (bridge_->call_raw(fb::RpcOp::RemoveUnitsBatch, wr.data(), wr.size(), rh, rp, nullptr)) {
        fb::WireReader rd(rp.data(), rp.size());
        const uint32_t removed = rd.u32();
        uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (rd.ok() && read_live_units(rd, rfid, rw, rh_v, units)) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.units = std::move(units);
                if (removed > 0u) {
                    const uint64_t rev = ++bridge_->rev_seq;
                    it->second.content_revision = rev;
                    it->second.visual_revision = rev;
                }
            }
            return static_cast<size_t>(removed);
        }
    }
    // 兼容旧版宿主二进制的回退路径
    size_t deleted = 0u;
    for (auto it = unit_ids.rbegin(); it != unit_ids.rend(); ++it) {
        size_t found_idx = 0u;
        for (size_t k = 1u; k < live_units_.size(); ++k) {
            if (live_units_[k].id == *it) { found_idx = k; break; }
        }
        if (found_idx > 0u && remove_unit(found_idx)) ++deleted;
    }
    return deleted;
}

bool EdkFneHost::move_unit(size_t unit_index, int32_t left, int32_t top, int32_t width, int32_t height) {
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    wr.i32(left);
    wr.i32(top);
    wr.i32(width);
    wr.i32(height);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::MoveUnit, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!read_live_units(rd, rfid, rw, rh_v, units)) return false;
    live_units_ = units;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.units = std::move(units);
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

bool EdkFneHost::move_units_batch(const std::vector<UnitMoveSpec>& moves) {
    if (!bridge_ || moves.empty() || live_units_.empty()) return false;
    if (moves.size() == 1u) {
        const auto& m = moves.front();
        return move_unit(m.unit_index, m.left, m.top, m.width, m.height);
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(moves.size()));
    for (const auto& m : moves) {
        wr.u32(static_cast<uint32_t>(m.unit_index));
        wr.i32(m.left);
        wr.i32(m.top);
        wr.i32(m.width);
        wr.i32(m.height);
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (bridge_->call_raw(fb::RpcOp::MoveUnitsBatch, wr.data(), wr.size(), rh, rp, nullptr)) {
        fb::WireReader rd(rp.data(), rp.size());
        uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (read_live_units(rd, rfid, rw, rh_v, units)) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.units = std::move(units);
                const uint64_t rev = ++bridge_->rev_seq;
                it->second.content_revision = rev;
                it->second.visual_revision = rev;
            }
            return true;
        }
    }
    bool any = false;
    for (const auto& m : moves) {
        if (move_unit(m.unit_index, m.left, m.top, m.width, m.height)) any = true;
    }
    return any;
}

bool EdkFneHost::set_units_zorder(const std::vector<size_t>& unit_indices, bool bring_to_front) {
    if (!bridge_ || unit_indices.empty() || live_units_.size() <= 1u) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.b(bring_to_front);
    wr.u32(static_cast<uint32_t>(unit_indices.size()));
    for (size_t idx : unit_indices) {
        wr.u32(static_cast<uint32_t>(idx));
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::SetUnitsZOrder, wr.data(), wr.size(), rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!read_live_units(rd, rfid, rw, rh_v, units)) return false;
    live_units_ = units;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.units = std::move(units);
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

bool EdkFneHost::export_form_snapshot(std::vector<core::FormUnitSnapshot>& out_units) const {
    out_units.clear();
    if (!bridge_ || live_units_.empty()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ExportSnapshot, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    const uint32_t n = rd.u32();
    out_units.reserve(n);
    for (uint32_t i = 0; i < n && rd.ok(); ++i) {
        core::FormUnitSnapshot s;
        s.id = rd.u32();
        s.data_type = rd.u32();
        s.parent_id = rd.u32();
        s.name = rd.str();
        s.left = rd.i32();
        s.top = rd.i32();
        s.width = rd.i32();
        s.height = rd.i32();
        s.properties = rd.blob();
        s.tag = rd.str();
        s.visible = rd.b();
        s.disabled = rd.b();
        s.cursor_data = rd.blob();
        out_units.push_back(std::move(s));
    }
    if (rd.ok() && rd.remaining() >= static_cast<size_t>(n) * 4u) {
        for (uint32_t i = 0; i < n && rd.ok(); ++i) {
            out_units[i].z_order = rd.u32();
        }
        read_tab_child_ids_trailer(rd, out_units);
    }
    return rd.ok() && !out_units.empty();
}

bool EdkFneHost::export_dsl_snapshot(
    std::vector<core::FormUnitSnapshot>& out_units,
    std::vector<std::vector<std::pair<std::string, std::string>>>& out_props) const {
    out_units.clear();
    out_props.clear();
    if (!bridge_ || live_units_.empty()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ExportDslSnapshot, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    const uint32_t n = rd.u32();
    out_units.reserve(n);
    out_props.reserve(n);
    for (uint32_t i = 0; i < n && rd.ok(); ++i) {
        core::FormUnitSnapshot s;
        s.id = rd.u32();
        s.data_type = rd.u32();
        s.parent_id = rd.u32();
        s.name = rd.str();
        s.left = rd.i32();
        s.top = rd.i32();
        s.width = rd.i32();
        s.height = rd.i32();
        s.tag = rd.str();
        s.visible = rd.b();
        s.disabled = rd.b();
        const uint32_t pcnt = rd.u32();
        std::vector<std::pair<std::string, std::string>> plist;
        plist.reserve(pcnt);
        for (uint32_t k = 0; k < pcnt && rd.ok(); ++k) {
            std::string pk = rd.str();
            std::string pv = rd.str();
            plist.emplace_back(std::move(pk), std::move(pv));
        }
        out_units.push_back(std::move(s));
        out_props.push_back(std::move(plist));
    }
    if (rd.ok() && rd.remaining() >= static_cast<size_t>(n) * 4u) {
        for (uint32_t i = 0; i < n && rd.ok(); ++i) {
            out_units[i].z_order = rd.u32();
        }
        read_tab_child_ids_trailer(rd, out_units);
    }
    return rd.ok() && !out_units.empty();
}

uint64_t EdkFneHost::active_form_content_revision() const noexcept {
    if (!bridge_) return 0;
    const auto it = bridge_->forms.find(form_id_);
    return it != bridge_->forms.end() ? it->second.content_revision : 0;
}

uint64_t EdkFneHost::active_form_visual_revision() const noexcept {
    if (!bridge_) return 0;
    const auto it = bridge_->forms.find(form_id_);
    return it != bridge_->forms.end() ? it->second.visual_revision : 0;
}

bool EdkFneHost::is_rendered_frame_fresh(alg_image current_image, bool preview,
                                         bool hide_nonvisual) const noexcept {
    if (!bridge_ || !current_image || !bridge_->has_rendered_frame) return false;
    return bridge_->last_rendered_form_id == form_id_ &&
           bridge_->last_rendered_visual_rev == active_form_visual_revision() &&
           bridge_->last_rendered_preview == preview &&
           bridge_->last_rendered_hide_nonvisual == hide_nonvisual;
}

#ifndef EASY_FNE_METADATA_ONLY
bool EdkFneHost::render_active_form(alg_engine engine, alg_image& in_out_image, bool preview,
                                    bool hide_nonvisual) {
    if (!engine || !bridge_ || !bridge_->shm_base || live_units_.empty()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    if (preview || hide_nonvisual || designer_notify_window_) {
        wr.b(preview);
        if (!preview) {
            wr.u64(designer_notify_window_);
            if (hide_nonvisual) wr.b(true);
        }
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::RenderForm, wr.data(), wr.size(), rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    (void)rd.u32(); // generation
    const uint32_t w = rd.u32();
    const uint32_t h = rd.u32();
    const uint32_t stride = rd.u32();
    (void)rd.u32(); // render_us
    if (!rd.ok() || w == 0 || h == 0 || stride < w * 4u ||
        fb::kShmPixelOffset + static_cast<size_t>(stride) * h > fb::kShmMaxBytes) {
        return false;
    }
    if (rd.remaining() >= 16) {
        form_client_x_ = rd.i32();
        form_client_y_ = rd.i32();
        form_client_w_ = rd.i32();
        form_client_h_ = rd.i32();
    } else {
        form_client_x_ = 8;
        form_client_y_ = 31;
        form_client_w_ = std::max<int32_t>(0, static_cast<int32_t>(w) - 16);
        form_client_h_ = std::max<int32_t>(0, static_cast<int32_t>(h) - 39);
    }
    const alg_image next_img = alg_image_create_bgra(
        engine, static_cast<int32_t>(w), static_cast<int32_t>(h),
        bridge_->shm_base + fb::kShmPixelOffset, static_cast<int32_t>(stride));
    if (!next_img) return false;
    if (in_out_image) alg_image_destroy(in_out_image);
    in_out_image = next_img;
    bridge_->last_rendered_form_id = form_id_;
    bridge_->last_rendered_visual_rev = active_form_visual_revision();
    bridge_->last_rendered_preview = preview;
    bridge_->last_rendered_hide_nonvisual = hide_nonvisual;
    bridge_->has_rendered_frame = true;
    return true;
}
#endif

void EdkFneHost::destroy_form() {
    if (bridge_ && bridge_->pipe != INVALID_HANDLE_VALUE && !live_units_.empty()) {
        fb::WireWriter wr;
        wr.u32(form_id_);
        fb::RpcReplyHeader rh{};
        std::vector<uint8_t> rp;
        bridge_->call_raw(fb::RpcOp::DestroyForm, wr.data(), wr.size(), rh, rp, nullptr);
        bridge_->forms.erase(form_id_);
    }
    if (bridge_ && bridge_->last_rendered_form_id == form_id_) {
        bridge_->has_rendered_frame = false;
    }
    live_units_.clear();
}

void EdkFneHost::destroy_all_forms() {
    if (bridge_ && bridge_->pipe != INVALID_HANDLE_VALUE) {
        fb::WireWriter wr;
        wr.u32(0u);
        fb::RpcReplyHeader rh{};
        std::vector<uint8_t> rp;
        bridge_->call_raw(fb::RpcOp::DestroyForm, wr.data(), wr.size(), rh, rp, nullptr);
        bridge_->forms.clear();
    }
    if (bridge_) bridge_->has_rendered_frame = false;
    live_units_.clear();
}

bool EdkFneHost::recreate_live_unit(size_t) {
    return false;
}

} // namespace easycore_ide

#endif // _WIN32
