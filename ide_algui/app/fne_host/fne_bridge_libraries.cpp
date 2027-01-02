// Windows 支持库沙盒桥接客户端：支持库目录扫描、沙盒探测、槽位加载与 SDK 元数据导入

#ifdef _WIN32

#include "fne_bridge_internal.hpp"

#include "edk/runtime_identity.hpp"
#include "ide_core/ide_lib_discovery.hpp"
#include "ide_core/ide_settings.hpp"

#include <edk/lib_package.hpp>
#include <eobjparse/library_identity.hpp>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <optional>
#include <unordered_set>

namespace easycore_ide {

using namespace fne_host_detail;

bool EdkFneHost::init_default_libraries(std::string& out_error) {
    namespace fs = std::filesystem;
    wchar_t exe_buf[MAX_PATH]{};
    ::GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    const fs::path exe_dir = fs::path(exe_buf).parent_path();

    std::error_code ec;
    const bool is_portable =
        (fs::exists(exe_dir / L"portable", ec) && !ec) ||
        (exe_dir.has_parent_path() && fs::exists(exe_dir.parent_path() / L"portable", ec) && !ec);

    std::vector<fs::path> candidates;
    auto push_env_dir = [&](const wchar_t* name, bool append_libs) {
        wchar_t env_buf[4096]{};
        const DWORD env_len = ::GetEnvironmentVariableW(name, env_buf, 4096);
        if (env_len > 0 && env_len < 4096) {
            fs::path p(std::wstring(env_buf, env_len));
            if (append_libs) p /= L"libs";
            candidates.push_back(std::move(p));
        }
    };
    if (is_portable) {
        candidates.push_back(exe_dir / L"libs");
        candidates.push_back(exe_dir / L"lib" / L"win32");
    } else {
        push_env_dir(L"OPENEASY_LIB_DIR", false);
        push_env_dir(L"EASY_LIB_DIR", false);
        if (!preferred_lib_dir_utf8_.empty()) {
            candidates.emplace_back(utf8_to_wide(preferred_lib_dir_utf8_));
        }
        candidates.push_back(exe_dir / L"libs");
        push_env_dir(L"OPENEASY_HOME", true);
        push_env_dir(L"EASYCORE_HOME", true);
        candidates.push_back(exe_dir / L"lib" / L"win32");
    }

    fs::path spec;
    if (!is_portable) {
        wchar_t core_env[4096]{};
        const DWORD clen = ::GetEnvironmentVariableW(L"EASYCORE_CORE_LIB", core_env, 4096);
        if (clen >= std::size(core_env)) {
            out_error = "EASYCORE_CORE_LIB 路径过长。";
            return false;
        }
        spec = clen ? std::wstring(core_env, clen) : utf8_to_wide(preferred_core_lib_utf8_);
    }
    if (!spec.empty()) {
        // Explicit directories may relocate ERT, but cannot select a different runtime.
        const auto name = spec.filename().wstring();
        if (_wcsicmp(name.c_str(), L"ert.fne") != 0 && _wcsicmp(name.c_str(), L"ert") != 0) {
            out_error = "IDE 只接受 ert.fne。请检查 EASYCORE_CORE_LIB 或支持库设置。";
            return false;
        }
        if (spec.has_parent_path()) candidates = {spec.parent_path()};
    }
    for (const auto& dir : candidates) {
        const fs::path file = edk::pkg::find_fne_in_root(dir, "ert.fne", "win32");
        if (file.empty() || !fs::is_regular_file(file, ec)) continue;
        if (!load_core_library(wide_to_utf8(file.wstring()), out_error)) return false;
        fs::path scan_dir = dir;
        if (!edk::pkg::is_package_libs_root(scan_dir)) {
            const fs::path file_dir = file.parent_path();
            const fs::path parent_native = file_dir.parent_path();
            if (!parent_native.empty() &&
                edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(parent_native.filename()),
                                        edk::pkg::kNativeDirName)) {
                const fs::path pkg_libs = edk::pkg::install_root_from_lib_dir(file_dir) / L"libs";
                scan_dir = edk::pkg::is_package_libs_root(pkg_libs) ? pkg_libs : file_dir;
            } else {
                scan_dir = file_dir;
            }
        }
        scan_library_directory(wide_to_utf8(scan_dir.wstring()));
        return true;
    }
    const fs::path expected_hint =
        edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(candidates.front().filename()), edk::pkg::kLibsDirName)
            ? (candidates.front() / L"ert" / L"native" / L"win32" / L"ert.fne")
            : (candidates.front() / L"ert.fne");
    out_error = "未找到 x86 ERT 运行时。请检查 " + wide_to_utf8(expected_hint.wstring());
    return false;
}

bool EdkFneHost::load_core_library(const std::string& core_path_utf8, std::string& out_error) {
    if (!is_win32_fne(core_path_utf8)) {
        out_error = "Windows IDE 元数据需要 x86 核心支持库：" + core_path_utf8;
        return false;
    }
    if (!bridge_) bridge_ = std::make_unique<FneBridgeImpl>();
    if (bridge_->pipe == INVALID_HANDLE_VALUE || bridge_->host_bitness != kIdeFneHostBitness) {
        if (!bridge_->start_process(kIdeFneHostBitness, out_error)) return false;
    }
    fb::WireWriter w;
    w.str(core_path_utf8);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::LoadCore, w.data(), w.size(), rh, rp, &out_error)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    FneLibrarySummary loaded{};
    if (!read_lib_summary(rd, loaded, true)) {
        out_error = "解码核心支持库桥接元数据失败";
        return false;
    }
    const auto stem = core::normalize_core_aware_lib_stem(core_path_utf8);
    if (!edk::runtime::matches(stem, loaded.guid)) {
        out_error = "核心库文件名与实际 GUID 不匹配：" + core_path_utf8 + " (" + loaded.guid + ")";
        bridge_.reset();
        core_ = {};
        return false;
    }
    loaded.sha256 = sha256_file(core_path_utf8);
    loaded.bitness = kIdeFneHostBitness;
    loaded.loaded_slot = 0u;
    core_ = std::move(loaded);
    bridge_->core_path_utf8 = core_path_utf8;
    return true;
}

void EdkFneHost::scan_library_directory(const std::string& dir_utf8) {
    namespace fs = std::filesystem;
    scanned_.clear();
    if (core_.loaded) {
        scanned_.push_back(core_);
    }
    const fs::path root(utf8_to_wide(dir_utf8));
    std::error_code ec;
    if (fs::is_directory(root, ec) && !ec) {
        lib_dir_utf8_ = dir_utf8;
        const auto discovered = core::discover_directory_libraries(
            dir_utf8,
            /*from_project_dir=*/false,
            /*skip_core=*/true,
            /*include_com=*/true,
            /*include_posix_exts=*/false,
            {},
            [](const std::string& p) { return EdkFneHost::is_win32_fne(p); },
            /*package_arch_subdir=*/"win32");

        for (const auto& f : discovered) {
            if (f.is_com) {
                FneLibrarySummary s;
                s.file_name = f.file_name;
                s.path_utf8 = f.path_utf8;
                s.name = wide_to_utf8(fs::path(utf8_to_wide(f.file_name)).stem().wstring());
                s.explain = "COM 包装支持库（仅列表登记，不加载本地 DLL）";
                s.is_com = true;
                s.loaded = false;
                s.binary_authorized = false;
                s.from_project_dir = false;
                scanned_.push_back(std::move(s));
                continue;
            }
            bool matched_active = false;
            for (auto& kv : active_extra_) {
                if (core::are_same_fs_path(kv.second.path_utf8, f.path_utf8)) {
                    kv.second.from_project_dir = false;
                    scanned_.push_back(kv.second);
                    matched_active = true;
                    break;
                }
            }
            if (matched_active) continue;
            FneLibrarySummary s;
            s.file_name = f.file_name;
            s.path_utf8 = f.path_utf8;
            s.bitness = kIdeFneHostBitness;
            s.loaded = false;
            s.binary_authorized = false;
            s.from_project_dir = false;
            scanned_.push_back(std::move(s));
        }
    }
    refresh_project_library_entries();
}

void EdkFneHost::refresh_project_library_entries() {
    scanned_.erase(
        std::remove_if(scanned_.begin(), scanned_.end(),
                       [](const FneLibrarySummary& s) { return s.from_project_dir; }),
        scanned_.end());

    std::unordered_set<std::string> lib_stems;
    for (const auto& s : scanned_) {
        if (s.from_project_dir || s.is_com) continue;
        const std::string stem = core::normalize_core_aware_lib_stem(s.file_name);
        if (!stem.empty()) lib_stems.insert(stem);
    }

    const auto proj_files = project_lib_dir_utf8_.empty()
        ? std::vector<core::DiscoveredLibFile>{}
        : core::discover_project_fallback_libraries(
              project_lib_dir_utf8_,
              lib_dir_utf8_,
              lib_stems,
              [](const std::string& p) { return EdkFneHost::is_win32_fne(p); },
              /*include_posix_exts=*/false);

    // 若已激活的工程目录回退槽位被新的 lib/ 同名库覆盖，或其磁盘文件已不再属于当前工程回退集合，立即卸载该槽位
    std::vector<uint16_t> stale_proj_slots;
    for (const auto& kv : active_extra_) {
        if (!kv.second.from_project_dir) continue;
        const std::string stem = core::normalize_core_aware_lib_stem(kv.second.file_name);
        bool still_valid = !stem.empty() && lib_stems.find(stem) == lib_stems.end();
        if (still_valid) {
            still_valid = std::any_of(proj_files.begin(), proj_files.end(),
                                      [&](const core::DiscoveredLibFile& f) {
                                          return core::are_same_fs_path(kv.second.path_utf8, f.path_utf8);
                                      });
        }
        if (!still_valid) stale_proj_slots.push_back(kv.first);
    }
    for (uint16_t slot : stale_proj_slots) {
        unload_library_slot(slot);
    }

    for (const auto& f : proj_files) {
        bool matched_active = false;
        for (auto& kv : active_extra_) {
            if (core::are_same_fs_path(kv.second.path_utf8, f.path_utf8)) {
                kv.second.from_project_dir = true;
                scanned_.push_back(kv.second);
                matched_active = true;
                break;
            }
        }
        if (matched_active) continue;
        FneLibrarySummary s;
        s.file_name = f.file_name;
        s.path_utf8 = f.path_utf8;
        s.bitness = kIdeFneHostBitness;
        s.loaded = false;
        s.binary_authorized = false;
        s.from_project_dir = true;
        scanned_.push_back(std::move(s));
    }
}

void EdkFneHost::set_project_library_directory(const std::string& project_dir_utf8) {
    const bool dir_changed = !core::are_same_directory_path(project_lib_dir_utf8_, project_dir_utf8);
    if (dir_changed) {
        std::vector<uint16_t> proj_slots;
        for (const auto& kv : active_extra_) {
            if (kv.second.from_project_dir) proj_slots.push_back(kv.first);
        }
        for (uint16_t slot : proj_slots) {
            unload_library_slot(slot);
        }
    }
    project_lib_dir_utf8_ = project_dir_utf8;
    refresh_project_library_entries();
}

void EdkFneHost::probe_files_isolated(
    const std::vector<FneProbeRequest>& requests,
    const std::function<void(size_t index, FneProbeOutcome&& outcome)>& on_result,
    const std::atomic<bool>* cancel_flag,
    uint32_t per_lib_timeout_ms) {
    if (requests.empty()) return;
    const DWORD timeout_ms = (per_lib_timeout_ms == 0u) ? 5000u : static_cast<DWORD>(per_lib_timeout_ms);

    // 独立的一次性探针沙盒（按位宽各最多 1 个），完全独立于主 IDE 与活跃设计器 bridge_。
    // 批处理完毕析构自动销毁进程与 JobObject，不留任何句柄或文件锁。
    FneBridgeImpl probe32;
    FneBridgeImpl probe64;

    for (size_t i = 0; i < requests.size(); ++i) {
        if (cancel_flag && cancel_flag->load(std::memory_order_acquire)) break;
        const auto& req = requests[i];
        FneProbeOutcome out{};
        if (req.path_utf8.empty()) {
            out.error = "支持库路径为空";
            if (on_result) on_result(i, std::move(out));
            continue;
        }

        const std::string actual_sha = sha256_file(req.path_utf8);
        if (actual_sha.empty()) {
            out.error = "无法读取支持库文件或计算 SHA-256 指纹";
            if (on_result) on_result(i, std::move(out));
            continue;
        }
        if (!req.expected_sha256.empty()) {
            const std::string expected = to_lower_hex(req.expected_sha256);
            if (expected.empty() || actual_sha != expected) {
                out.error = "二进制 SHA-256 校验未通过，拒绝加载未授权 .fne";
                if (on_result) on_result(i, std::move(out));
                continue;
            }
        }

        const uint8_t bits = detect_pe_bitness(req.path_utf8);
        if (bits != 32u && bits != 64u) {
            out.error = "非有效 PE 支持库文件（无法识别 x86/x64 位宽）：" + req.file_name;
            if (on_result) on_result(i, std::move(out));
            continue;
        }

        FneBridgeImpl& worker = (bits == 64u) ? probe64 : probe32;
        if (worker.pipe == INVALID_HANDLE_VALUE || worker.pipe_broken) {
            std::string start_err;
            if (!worker.start_process(bits, start_err, /*is_probe_only=*/true, timeout_ms, cancel_flag)) {
                out.error = start_err;
                if (on_result) on_result(i, std::move(out));
                continue;
            }
        }

        fb::WireWriter w;
        w.str(req.file_name);
        w.str(req.path_utf8);
        fb::RpcReplyHeader rh{};
        std::vector<uint8_t> rp;
        std::string rpc_err;
        if (!worker.call_raw(fb::RpcOp::ProbeLibrary, w.data(), w.size(), rh, rp, &rpc_err)) {
            if (worker.pipe_broken) {
                // 该 .fne 导致探针崩溃或超时：立即销毁损坏探针，下一轮自动拉起全新探针继续扫描其余库
                worker.shutdown(false);
                if (cancel_flag && cancel_flag->load(std::memory_order_acquire)) break;
                if (rpc_err.empty()) {
                    rpc_err = "独立探测沙盒读取该库时异常退出，已自动隔离并回收探针";
                }
            }
            out.error = std::move(rpc_err);
            if (on_result) on_result(i, std::move(out));
            continue;
        }

        fb::WireReader rd(rp.data(), rp.size());
        FneLibrarySummary probed{};
        if (!read_lib_summary(rd, probed, !req.expected_sha256.empty())) {
            out.error = "解码支持库元数据失败";
            if (on_result) on_result(i, std::move(out));
            continue;
        }
        probed.sha256 = actual_sha;
        probed.bitness = bits;
        probed.loaded_slot = 0xFFFFu;
        out.ok = true;
        out.summary = std::move(probed);
        if (on_result) on_result(i, std::move(out));
    }
}

bool EdkFneHost::probe_authorized_library(size_t scanned_index, const std::string& authorized_sha256,
                                          std::string& out_error) {
    if (scanned_index >= scanned_.size()) {
        out_error = "支持库索引越界";
        return false;
    }
    auto& entry = scanned_[scanned_index];
    if (entry.is_com) {
        out_error = "COM 包装支持库不执行原生 .fne 探测";
        return false;
    }
    const std::string expected = to_lower_hex(authorized_sha256);
    if (expected.empty()) {
        out_error = "二进制 SHA-256 校验未通过，拒绝加载未授权 .fne";
        return false;
    }

    FneProbeRequest req;
    req.file_name = entry.file_name;
    req.path_utf8 = entry.path_utf8;
    req.expected_sha256 = expected;

    FneProbeOutcome res{};
    probe_files_isolated(
        {std::move(req)},
        [&](size_t, FneProbeOutcome&& o) { res = std::move(o); },
        nullptr,
        5000u);

    if (!res.ok) {
        out_error = res.error.empty() ? "独立沙盒探测支持库失败" : res.error;
        entry.error = out_error;
        return false;
    }
    const bool from_proj = entry.from_project_dir;
    res.summary.loaded_slot = entry.loaded_slot;
    res.summary.from_project_dir = from_proj;
    entry = std::move(res.summary);
    return true;
}

bool EdkFneHost::load_authorized_library_slot(size_t scanned_index, uint16_t slot,
                                              const std::string& authorized_sha256,
                                              std::string& out_error) {
    if (slot == 0u) {
        out_error = "槽位 0 固定保留给核心运行时 (" + core_stem() + ")";
        return false;
    }
    if (scanned_index >= scanned_.size()) {
        out_error = "支持库索引越界";
        return false;
    }
    auto& entry = scanned_[scanned_index];
    const bool from_proj = entry.from_project_dir;
    if (entry.loaded_slot == 0u || core::is_core_lib_stem(entry.file_name) || core::is_core_lib_guid(entry.guid)) {
        out_error = "核心运行时不能作为扩展支持库重复加载";
        return false;
    }
    if (entry.is_com) {
        out_error = "COM 包装支持库暂不支持在原生槽位常驻加载";
        return false;
    }
    if (from_proj) {
        const std::string entry_stem = core::normalize_core_aware_lib_stem(entry.file_name);
        for (const auto& s : scanned_) {
            if (s.from_project_dir || s.is_com) continue;
            if (!entry_stem.empty() && core::normalize_core_aware_lib_stem(s.file_name) == entry_stem) {
                out_error = "本地 lib/ 已存在同名支持库，禁止从工程目录覆盖加载：" + entry.file_name;
                return false;
            }
        }
    }
    const std::string expected = to_lower_hex(authorized_sha256);
    const std::string actual = sha256_file(entry.path_utf8);
    if (expected.empty() || actual.empty() || actual != expected) {
        out_error = "二进制 SHA-256 校验未通过，拒绝加载未授权 .fne";
        return false;
    }
    if (!is_win32_fne(entry.path_utf8)) {
        out_error = "Windows IDE 读取元数据需要 x86 版支持库：" + entry.file_name;
        entry.error = out_error;
        return false;
    }
    if (!bridge_) bridge_ = std::make_unique<FneBridgeImpl>();
    if (bridge_->pipe == INVALID_HANDLE_VALUE && !bridge_->start_process(kIdeFneHostBitness, out_error)) return false;
    fb::WireWriter w;
    w.u32(static_cast<uint32_t>(slot));
    w.str(entry.file_name);
    w.str(entry.path_utf8);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::LoadLibrarySlot, w.data(), w.size(), rh, rp, &out_error)) {
        if (bridge_->pipe_broken) {
            std::string rec_err;
            const bool recovered = recover_bridge_after_crash(rec_err);
            out_error = recovered
                ? "独立沙盒载入该库时异常退出，已自动隔离并恢复沙盒"
                : ("独立沙盒载入崩溃且恢复失败: " + rec_err);
        }
        entry.error = out_error;
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    FneLibrarySummary loaded{};
    if (!read_lib_summary(rd, loaded, true)) {
        out_error = "解码第三方支持库元数据失败";
        entry.error = out_error;
        return false;
    }
    if (core::is_core_lib_guid(loaded.guid)) {
        unload_library_slot(slot);
        out_error = "扩展支持库返回了核心运行时标识：" + entry.file_name;
        entry.error = out_error;
        return false;
    }
    if (from_proj && !loaded.guid.empty() && !eobjparse::library_identity::shared_guid(loaded.guid)) {
        const std::string loaded_guid_low = to_lower_hex(loaded.guid);
        for (const auto& s : scanned_) {
            if (s.from_project_dir || s.guid.empty()) continue;
            if (to_lower_hex(s.guid) == loaded_guid_low) {
                unload_library_slot(slot);
                out_error = "工程目录支持库与本地 lib/ 已有支持库 GUID 冲突，已禁止覆盖：" + entry.file_name;
                entry.error = out_error;
                return false;
            }
        }
    }
    loaded.sha256 = actual;
    loaded.bitness = kIdeFneHostBitness;
    loaded.loaded_slot = slot;
    loaded.from_project_dir = from_proj;
    for (auto& s : scanned_) {
        if (s.loaded_slot == slot) s.loaded_slot = 0xFFFFu;
    }
    entry = loaded;
    active_extra_[slot] = std::move(loaded);
    return true;
}

bool EdkFneHost::unload_library_slot(uint16_t slot) {
    if (slot == 0u) return false;
    if (bridge_ && bridge_->pipe != INVALID_HANDLE_VALUE) {
        fb::WireWriter w;
        w.u32(static_cast<uint32_t>(slot));
        fb::RpcReplyHeader rh{};
        std::vector<uint8_t> rp;
        bridge_->call_raw(fb::RpcOp::UnloadLibrarySlot, w.data(), w.size(), rh, rp, nullptr);
    }
    const uint32_t dt_hi = static_cast<uint32_t>(slot) + 1u;
    for (size_t i = live_units_.size(); i-- > 1; ) {
        if ((live_units_[i].data_type >> 16) == dt_hi) {
            live_units_.erase(live_units_.begin() + static_cast<ptrdiff_t>(i));
        }
    }
    active_extra_.erase(slot);
    for (auto& s : scanned_) {
        if (s.loaded_slot == slot) s.loaded_slot = 0xFFFFu;
    }
    return true;
}

void EdkFneHost::unload_all_extra_libraries() {
    std::vector<uint16_t> slots;
    slots.reserve(active_extra_.size());
    for (const auto& kv : active_extra_) slots.push_back(kv.first);
    for (uint16_t s : slots) unload_library_slot(s);
}

bool EdkFneHost::populate_library_metadata(uint16_t slot, core::SdkMetadataIndex& sdk_meta,
                                           eobjparse::text::Charset project_charset) {
    if (!bridge_ || bridge_->pipe == INVALID_HANDLE_VALUE) return false;
    if (slot == 0u && !core_.loaded) return false;
    if (slot != 0u && active_extra_.find(slot) == active_extra_.end()) return false;

    fb::WireWriter w;
    w.u32(static_cast<uint32_t>(slot));
    w.u32(project_charset == eobjparse::text::Charset::Utf8 ? 1u : 0u);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ExportSdkMeta, w.data(), w.size(), rh, rp, nullptr)) return false;

    fb::WireReader rd(rp.data(), rp.size());
    // 0. Library header info
    core::SdkLibraryInfo lib_info{};
    lib_info.slot = slot;
    if (slot == 0u) {
        lib_info.file_stem = core_stem();
        lib_info.file_path = core_.path_utf8;
    } else if (auto it = active_extra_.find(slot); it != active_extra_.end()) {
        lib_info.file_stem = core::normalize_core_aware_lib_stem(it->second.file_name);
        lib_info.file_path = it->second.path_utf8;
    }
    lib_info.name = rd.str();
    lib_info.guid = rd.str();
    lib_info.explain = rd.str();
    lib_info.major_ver = rd.i32();
    lib_info.minor_ver = rd.i32();
    lib_info.state = rd.u32();
    lib_info.language = rd.i32();
    lib_info.req_sys_major = rd.i32();
    lib_info.req_sys_minor = rd.i32();
    lib_info.author = rd.str();
    lib_info.zip_code = rd.str();
    lib_info.address = rd.str();
    lib_info.phone = rd.str();
    lib_info.qq_fax = rd.str();
    lib_info.email = rd.str();
    lib_info.homepage = rd.str();
    lib_info.other = rd.str();
    const uint32_t cat_n = rd.u32();
    lib_info.categories.reserve(cat_n);
    for (uint32_t i = 0; i < cat_n && rd.ok(); ++i) lib_info.categories.push_back(rd.str());

    // 1. Commands
    const uint32_t cmd_n = rd.u32();
    std::vector<core::SdkCommandMeta> cmds;
    cmds.reserve(cmd_n);
    for (uint32_t i = 0; i < cmd_n && rd.ok(); ++i) {
        core::SdkCommandMeta m;
        m.library_slot = slot;
        m.command_id = rd.u32();
        m.state = rd.u16();
        m.syntax_key = rd.u16();
        m.return_type = rd.u32();
        m.arg_count = rd.i32();
        m.category = static_cast<int16_t>(rd.i32());
        m.user_level = static_cast<int16_t>(rd.i32());
        m.hidden = rd.b();
        m.name = rd.str();
        m.english = rd.str();
        m.explain = rd.str();
        const uint32_t an = rd.u32();
        m.args.reserve(an);
        for (uint32_t j = 0; j < an && rd.ok(); ++j) {
            core::SdkArgMeta am;
            am.type = rd.u32();
            am.state = rd.u32();
            am.name = rd.str();
            am.explain = rd.str();
            am.default_token = rd.blob();
            m.args.push_back(std::move(am));
        }
        cmds.push_back(std::move(m));
    }

    // 2. Types + Properties/Elements + Events + Methods
    const uint32_t type_n = rd.u32();
    std::vector<core::SdkTypeMeta> types;
    types.reserve(type_n);
    for (uint32_t i = 0; i < type_n && rd.ok(); ++i) {
        core::SdkTypeMeta tm;
        tm.library_slot = slot;
        tm.type_id = rd.u32();
        tm.state = rd.u32();
        tm.is_enum = rd.b();
        tm.is_window_unit = rd.b();
        tm.hidden = rd.b();
        tm.name = rd.str();
        tm.english = rd.str();
        tm.explain = rd.str();
        const uint32_t pn = rd.u32();
        tm.properties.reserve(pn);
        for (uint32_t j = 0; j < pn && rd.ok(); ++j) {
            core::SdkPropertyMeta pm;
            pm.owner_type = tm.type_id;
            pm.member_id = rd.u32();
            pm.value_type = rd.u32();
            pm.prop_state = rd.u16();
            pm.prop_kind = static_cast<int16_t>(rd.i32());
            pm.is_element = rd.b();
            pm.element_state = rd.u32();
            pm.default_value = rd.i32();
            pm.default_text = rd.str();
            pm.array_spec = rd.str();
            const uint32_t pk_n = rd.u32();
            pm.pick_options.reserve(pk_n);
            for (uint32_t k = 0; k < pk_n && rd.ok(); ++k) pm.pick_options.push_back(rd.str());
            pm.name = rd.str();
            pm.english = rd.str();
            pm.explain = rd.str();
            tm.properties.push_back(std::move(pm));
        }
        const uint32_t ev_n = rd.u32();
        tm.events.reserve(ev_n);
        for (uint32_t j = 0; j < ev_n && rd.ok(); ++j) {
            core::SdkEventMeta em;
            em.state = rd.u32();
            em.return_type = rd.u32();
            em.name = rd.str();
            em.explain = rd.str();
            if (edk::runtime::is_universal_unit(tm.state)) em.decode_universal_description();
            const uint32_t ean = rd.u32();
            em.args.reserve(ean);
            for (uint32_t k = 0; k < ean && rd.ok(); ++k) {
                core::SdkEventArgMeta ea;
                ea.type = rd.u32();
                ea.by_ref = rd.b();
                ea.name = rd.str();
                ea.explain = rd.str();
                em.args.push_back(std::move(ea));
            }
            tm.events.push_back(std::move(em));
        }
        const uint32_t mn = rd.u32();
        tm.method_cmd_ids.reserve(mn);
        for (uint32_t j = 0; j < mn && rd.ok(); ++j) tm.method_cmd_ids.push_back(rd.u32());
        types.push_back(std::move(tm));
    }

    // 3. Constants
    const uint32_t const_n = rd.u32();
    std::vector<core::SdkConstMeta> consts;
    consts.reserve(const_n);
    for (uint32_t i = 0; i < const_n && rd.ok(); ++i) {
        core::SdkConstMeta cm;
        cm.library_slot = slot;
        cm.encoded_id = rd.u32();
        cm.const_type = static_cast<int16_t>(rd.i32());
        const uint32_t lo = rd.u32();
        const uint32_t hi = rd.u32();
        const uint64_t db_bits = static_cast<uint64_t>(lo) | (static_cast<uint64_t>(hi) << 32u);
        std::memcpy(&cm.num_value, &db_bits, sizeof(cm.num_value));
        cm.text_value = rd.str();
        cm.name = rd.str();
        cm.english = rd.str();
        cm.explain = rd.str();
        consts.push_back(std::move(cm));
    }
    // 4. Extension Attribute Schemas (optional trailing block for backward compatibility)
    std::vector<core::SdkAttrSchemaMeta> attr_schemas;
    if (rd.ok() && rd.remaining() >= 4u) {
        const uint32_t attr_n = rd.u32();
        if (rd.ok() && attr_n <= 512u) {
            attr_schemas.reserve(attr_n);
            for (uint32_t i = 0; i < attr_n && rd.ok(); ++i) {
                core::SdkAttrSchemaMeta sm;
                sm.library_slot = slot;
                sm.name = rd.str();
                sm.alias = rd.str();
                sm.group = rd.str();
                sm.doc = rd.str();
                sm.default_value = rd.str();
                sm.enum_options = rd.str();
                sm.namespace_name = rd.str();
                sm.target_mask = rd.u32();
                sm.value_kind = rd.u8();
                sm.origin = rd.u8();
                sm.flags = rd.u16();
                if (!sm.name.empty()) attr_schemas.push_back(std::move(sm));
            }
        }
    }
    // 5. Extended Target Platform Support Table (optional trailing block for backward compatibility)
    std::optional<edk::platform::TableSnapshot> platform_table;
    if (rd.ok() && rd.remaining() >= 1u) {
        const uint8_t present = rd.u8();
        if (rd.ok() && present == 1u && rd.remaining() >= 32u) {
            edk::platform::TableSnapshot pt;
            pt.lib_os = rd.u64();
            pt.default_cmd_os = rd.u64();
            pt.default_type_os = rd.u64();
            pt.table_flags = rd.u32();
            const uint32_t ov_n = rd.u32();
            if (rd.ok() && ov_n <= edk::platform::kMaxPlatformOverrides) {
                pt.overrides.reserve(ov_n);
                for (uint32_t i = 0; i < ov_n && rd.ok(); ++i) {
                    edk::platform::platform_override ov{};
                    ov.kind = rd.u32();
                    ov.index = rd.u32();
                    ov.mode = rd.u32();
                    ov.reserved = 0u;
                    ov.os_mask = rd.u64();
                    pt.overrides.push_back(ov);
                }
                if (rd.ok()) platform_table = std::move(pt);
            }
        }
    }
    // 6. Extension Attribute Schema Hook Metadata (optional trailing block for backward compatibility)
    if (rd.ok() && rd.remaining() >= 4u) {
        const uint32_t hook_n = rd.u32();
        if (rd.ok() && hook_n == attr_schemas.size() &&
            rd.remaining() >= static_cast<size_t>(hook_n) * 8u) {
            for (uint32_t i = 0; i < hook_n && rd.ok(); ++i) {
                attr_schemas[i].hook_cmd_slot = rd.i32();
                attr_schemas[i].hook_flags = rd.u32();
            }
        }
    }
    if (!rd.ok()) return false;
    sdk_meta.replace_library_metadata(slot, std::move(cmds), std::move(types), std::move(consts),
                                      std::move(lib_info), std::move(attr_schemas), std::move(platform_table));
    return true;
}

bool EdkFneHost::populate_sdk_metadata(core::SdkMetadataIndex& sdk_meta,
                                       eobjparse::text::Charset project_charset) {
    bool any = populate_library_metadata(0u, sdk_meta, project_charset);
    sdk_meta.clear_extra_libraries();
    std::vector<uint16_t> slots;
    slots.reserve(active_extra_.size());
    for (const auto& kv : active_extra_) slots.push_back(kv.first);
    std::sort(slots.begin(), slots.end());
    for (uint16_t slot : slots) {
        any |= populate_library_metadata(slot, sdk_meta, project_charset);
    }
    return any;
}

} // namespace easycore_ide

#endif // _WIN32
