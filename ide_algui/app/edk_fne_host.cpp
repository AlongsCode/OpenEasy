#include "edk_fne_host.hpp"
#include "edk/runtime_identity.hpp"

#include "ide_core/ide_lib_discovery.hpp"
#include "ide_core/ide_settings.hpp"
#include "platform/ec_os_platform.h"
#include "platform/ec_platform.h"

#include <edk/abi.hpp>
#include <edk/ids.hpp>
#include <edk/lib_package.hpp>
#include <eobjparse/library_identity.hpp>
#include <eobjparse/text.hpp>

#if defined(_WIN32)
// Windows 统一经独立沙盒宿主（easy_fne_host64/32.exe）+ IPC 加载 .fne；
// 其余桥接实现拆分在 app/fne_host/fne_bridge_*.cpp 独立编译单元中。
#include "fne_host/fne_bridge_internal.hpp"
#endif

#include <algorithm>
#include <cctype>
#include <filesystem>

#if defined(_WIN32)

namespace easycore_ide {

using namespace fne_host_detail;

EdkFneHost::EdkFneHost() : bridge_(std::make_unique<FneBridgeImpl>()) {}
EdkFneHost::~EdkFneHost() {
    destroy_all_forms();
    if (bridge_) bridge_->shutdown(true);
}

bool EdkFneHost::is_bridged() const noexcept { return true; }
uint32_t EdkFneHost::bridge_pid() const noexcept { return bridge_ ? bridge_->child_pid : 0u; }
uint8_t EdkFneHost::bridge_bitness() const noexcept { return bridge_ ? bridge_->host_bitness : 0u; }
bool EdkFneHost::bridge_sandboxed() const noexcept { return bridge_ && bridge_->sandboxed; }
uint32_t EdkFneHost::crash_recovery_count() const noexcept { return bridge_ ? bridge_->recovery_count : 0u; }
const edk::abi::lib_info* EdkFneHost::core_lib_info() const noexcept { return nullptr; }

std::string EdkFneHost::core_stem() const {
    if (!core_.file_name.empty()) {
        const std::string stem = core::normalize_core_aware_lib_stem(core_.file_name);
        if (!stem.empty()) return stem;
    }
    return core::kCanonicalCoreLibStem;
}

bool EdkFneHost::is_property_kind_editable(edk::abi::PropertyKind kind) noexcept {
    switch (kind) {
        case abi::PropertyKind::Bool:
        case abi::PropertyKind::Int:
        case abi::PropertyKind::Double:
        case abi::PropertyKind::DateTime:
        case abi::PropertyKind::PickInt:
        case abi::PropertyKind::PickSpecInt:
        case abi::PropertyKind::PickText:
        case abi::PropertyKind::EditPickText:
        case abi::PropertyKind::Cursor:
        case abi::PropertyKind::Font:
        case abi::PropertyKind::Color:
        case abi::PropertyKind::ColorTrans:
        case abi::PropertyKind::FileName:
        case abi::PropertyKind::ColorBack:
            return true;
        default:
            return abi::IsUnitTextProperty(kind);
    }
}

bool EdkFneHost::is_property_kind_blob_editable(edk::abi::PropertyKind kind) noexcept {
    switch (kind) {
        case abi::PropertyKind::Pic:
        case abi::PropertyKind::Icon:
        case abi::PropertyKind::Cursor:
        case abi::PropertyKind::Music:
        case abi::PropertyKind::Font:
        case abi::PropertyKind::ImageList:
            return true;
        default:
            return false;
    }
}

bool EdkFneHost::is_win32_fne(const std::string& path_utf8) {
    return detect_pe_bitness(path_utf8) == kIdeFneHostBitness;
}

std::vector<std::pair<uint16_t, FneLibrarySummary>> EdkFneHost::active_libraries() const {
    std::vector<std::pair<uint16_t, FneLibrarySummary>> out;
    if (core_.loaded) out.emplace_back(static_cast<uint16_t>(0u), core_);
    for (const auto& kv : active_extra_) out.emplace_back(kv.first, kv.second);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    return out;
}

size_t EdkFneHost::find_scanned_index(std::string_view file_or_stem, std::string_view guid) const {
    const std::string target_guid = to_lower_hex(std::string(guid));
    const std::string target_stem = core::normalize_core_aware_lib_stem(file_or_stem);
    using edk::runtime::CoreKind;
    const auto expected = edk::runtime::from_guid(target_guid);
    const auto named = edk::runtime::from_stem(target_stem);
    if (named != CoreKind::Unknown || expected != CoreKind::Unknown) {
        if (!target_guid.empty() && !target_stem.empty() && named != expected)
            return static_cast<size_t>(-1);
        const auto kind = expected != CoreKind::Unknown ? expected : named;
        for (size_t i = 0; i < scanned_.size(); ++i) {
            const auto& candidate = scanned_[i];
            if (candidate.loaded_slot == 0u && edk::runtime::from_guid(candidate.guid) == kind) return i;
        }
        return static_cast<size_t>(-1);
    }
    const bool allow_guid = !target_guid.empty() && !eobjparse::library_identity::shared_guid(target_guid);
    auto search_pass = [&](bool want_project_dir) -> size_t {
        if (allow_guid) {
            for (size_t i = 0; i < scanned_.size(); ++i) {
                const auto& s = scanned_[i];
                if (s.from_project_dir != want_project_dir) continue;
                if (want_project_dir && (core::is_core_lib_stem(s.file_name) || core::is_core_lib_guid(s.guid))) continue;
                if (!s.guid.empty() && to_lower_hex(s.guid) == target_guid) return i;
            }
        }
        if (!target_stem.empty()) {
            for (size_t i = 0; i < scanned_.size(); ++i) {
                const auto& s = scanned_[i];
                if (s.from_project_dir != want_project_dir) continue;
                if (want_project_dir && (core::is_core_lib_stem(s.file_name) || core::is_core_lib_guid(s.guid))) continue;
                if (core::normalize_core_aware_lib_stem(s.file_name) == target_stem) return i;
            }
        }
        return static_cast<size_t>(-1);
    };
    // 优先级：IDE lib/ 永远高于当前工程目录回退（GUID 与短名均先检索 lib/）
    if (const size_t hit = search_pass(false); hit != static_cast<size_t>(-1)) return hit;
    return search_pass(true);
}

uint32_t EdkFneHost::find_unit_type_by_name(const char* name_utf8) const {
    if (!name_utf8) return 0;
    for (const auto& u : core_.win_units) {
        if (u.name == name_utf8) return u.data_type;
    }
    std::vector<uint16_t> slots;
    slots.reserve(active_extra_.size());
    for (const auto& kv : active_extra_) slots.push_back(kv.first);
    std::sort(slots.begin(), slots.end());
    for (uint16_t s : slots) {
        const auto& lib = active_extra_.at(s);
        for (const auto& u : lib.win_units) {
            if (u.name == name_utf8) return u.data_type;
        }
    }
    return 0;
}

const FneUnitTypeInfo* EdkFneHost::find_unit_type_info(uint32_t data_type) const noexcept {
    for (const auto& u : core_.win_units) {
        if (u.data_type == data_type) return &u;
    }
    for (const auto& kv : active_extra_) {
        for (const auto& u : kv.second.win_units) {
            if (u.data_type == data_type) return &u;
        }
    }
    return nullptr;
}

bool EdkFneHost::is_unit_type_container(uint32_t data_type) const noexcept {
    const auto* info = find_unit_type_info(data_type);
    return info && info->is_container && !info->is_window;
}

bool EdkFneHost::is_unit_type_function_provider(uint32_t data_type) const noexcept {
    const auto* info = find_unit_type_info(data_type);
    return info && info->is_function_provider;
}

bool EdkFneHost::is_unit_type_tab(uint32_t data_type) const noexcept {
    const auto* info = find_unit_type_info(data_type);
    return info && info->is_tab_unit;
}

} // namespace easycore_ide

#else // !_WIN32 (Linux / macOS POSIX 宿主：必须加载真实系统核心支持库运行时，不允许离线回退)

namespace easycore_ide {

namespace abi = edk::abi;

namespace {

std::string to_lower_ascii(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

} // namespace

struct FneBridgeImpl {};

#ifdef __linux__
// Only metadata compiled into this executable is trusted. A scanned shared
// object cannot provide the identity or the entry points of a built-in library.
extern "C" const abi::lib_info* ert_static_lib_info();
extern "C" abi::lib_info* GetNewInf();
static const abi::lib_info* linked_core() { return ert_static_lib_info(); }

static void add_builtin_gui(std::vector<FneLibrarySummary>& scanned) {
    const auto* info = GetNewInf();
    if (!info || !info->m_szGuid || !edk::runtime::same_id(info->m_szGuid, abi::kAlGuiLibraryGuid)) return;
    FneLibrarySummary gui{};
    gui.file_name = "algui";
    gui.guid = info->m_szGuid;
    gui.name = info->m_szName;
    gui.explain = info->m_szExplain;
    gui.major_ver = info->m_nMajorVersion;
    gui.minor_ver = info->m_nMinorVersion;
    gui.language = info->m_nLanguage;
    gui.os_mask = core::library_os_mask(static_cast<uint32_t>(info->m_dwState));
    gui.ext_os_mask = core::query_library_ext_os_mask(info);
    gui.cmd_count = info->m_nCmdCount;
    gui.type_count = info->m_nDataTypeCount;
    gui.const_count = info->m_nLibConstCount;
    gui.bitness = sizeof(void*) * 8;
    gui.binary_authorized = true;
    scanned.insert(scanned.begin(), std::move(gui));
}
#endif

EdkFneHost::EdkFneHost() = default;

EdkFneHost::~EdkFneHost() {
    destroy_form();
    unload_all_extra_libraries();
}

std::string EdkFneHost::core_stem() const {
    if (!core_.file_name.empty()) {
        const std::string stem = core::normalize_core_aware_lib_stem(core_.file_name);
        if (!stem.empty()) return stem;
    }
    return core::kCanonicalCoreLibStem;
}

bool EdkFneHost::init_default_libraries(std::string& out_error) {
    namespace fs = std::filesystem;
    core_ = FneLibrarySummary{};
    scanned_.clear();
    std::vector<fs::path> candidates;
    std::error_code ec;
    char exe_buf[4096]{};
    fs::path exe_dir;
    bool is_portable = false;
    if (ec_executable_dir(exe_buf, sizeof(exe_buf)) > 0 && exe_buf[0]) {
        exe_dir = fs::path(exe_buf);
        is_portable = (fs::exists(exe_dir / "portable", ec) && !ec) ||
                      (exe_dir.has_parent_path() && fs::exists(exe_dir.parent_path() / "portable", ec) && !ec);
    }
    if (!is_portable) {
        for (const char* env_var : {"OPENEASY_LIB_DIR", "EASY_LIB_DIR"}) {
            char env_buf[4096]{};
            if (ec_env_get(env_var, env_buf, sizeof(env_buf)) > 0 && env_buf[0])
                candidates.emplace_back(env_buf);
        }
        if (!preferred_lib_dir_utf8_.empty()) {
            candidates.emplace_back(preferred_lib_dir_utf8_);
        }
    }
    if (!exe_dir.empty()) {
        candidates.push_back(exe_dir / "libs");
        if (!is_portable) {
            for (const char* env_var : {"OPENEASY_HOME", "EASYCORE_HOME"}) {
                char env_buf[4096]{};
                if (ec_env_get(env_var, env_buf, sizeof(env_buf)) > 0 && env_buf[0])
                    candidates.push_back(fs::path(env_buf) / "libs");
            }
            candidates.push_back(exe_dir.parent_path().parent_path() / "bin" / "libs");
        }
        candidates.push_back(exe_dir / "lib" / "linux-x64");
        candidates.push_back(exe_dir / "lib");
        if (!is_portable)
            candidates.push_back(exe_dir.parent_path().parent_path() / "bin" / "lib" / "linux-x64");
    }
    for (const auto& dir : candidates) {
        if (fs::is_directory(dir, ec)) {
            lib_dir_utf8_ = dir.string();
            scan_library_directory(lib_dir_utf8_);
            break;
        }
    }
#ifdef __linux__
    const auto* info = linked_core();
    if (!info || !info->m_pCmdsFunc || !info->m_pBeginCmdInfo || info->m_nCmdCount <= 0) {
        out_error = "内置系统核心库未提供命令表";
        return false;
    }
    core::SdkMetadataIndex metadata;
    metadata.add_library_metadata(0, info);
    const auto* library = metadata.find_library_info(0);
    if (!library || !edk::runtime::same_id(library->guid, abi::kErtLibraryGuid)) {
        out_error = "内置系统核心库元数据无效";
        return false;
    }
    core_.file_name = "ert";
    core_.name = library->name;
    core_.guid = library->guid;
    core_.explain = library->explain;
    core_.major_ver = library->major_ver;
    core_.minor_ver = library->minor_ver;
    core_.categories = library->categories;
    core_.language = info->m_nLanguage;
    core_.os_mask = core::library_os_mask(static_cast<uint32_t>(info->m_dwState));
    core_.ext_os_mask = library->ext_os_mask;
    core_.cmd_count = info->m_nCmdCount;
    core_.type_count = info->m_nDataTypeCount;
    core_.const_count = info->m_nLibConstCount;
    core_.bitness = sizeof(void*) * 8;
    core_.binary_authorized = core_.loaded = true;
    core_.loaded_slot = 0;
    add_builtin_gui(scanned_);
    scanned_.insert(scanned_.begin(), core_);
    out_error.clear();
    return true;
#else
    core_.loaded = false;
    out_error = "缺少必要 ERT 运行时，当前平台尚未启用原生支持库沙盒加载";
    return false;
#endif
}

bool EdkFneHost::load_core_library(const std::string& core_path_utf8, std::string& out_error) {
    (void)core_path_utf8;
    out_error = "POSIX/Linux 宿主暂未启用原生支持库沙盒加载";
    return false;
}

void EdkFneHost::scan_library_directory(const std::string& dir_utf8) {
    namespace fs = std::filesystem;
    scanned_.clear();
#ifdef __linux__
    if (core_.loaded) add_builtin_gui(scanned_);
#endif
    if (core_.loaded) scanned_.insert(scanned_.begin(), core_);
    std::error_code ec;
    const fs::path root = core::utf8_to_fs_path(dir_utf8);
    if (fs::is_directory(root, ec) && !ec) {
        lib_dir_utf8_ = dir_utf8;
        const auto discovered = core::discover_directory_libraries(
            dir_utf8,
            /*from_project_dir=*/false,
            /*skip_core=*/true,
            /*include_com=*/true,
            /*include_posix_exts=*/true,
            {},
            {},
            /*package_arch_subdir=*/"linux-x64-glibc");
        for (const auto& f : discovered) {
            if (!f.is_com) {
                bool matched_active = false;
                for (auto& kv : active_extra_) {
                    if (!kv.second.path_utf8.empty() && core::are_same_fs_path(kv.second.path_utf8, f.path_utf8)) {
                        kv.second.from_project_dir = false;
                        scanned_.push_back(kv.second);
                        matched_active = true;
                        break;
                    }
                }
                if (matched_active) continue;
            }
            FneLibrarySummary s;
            s.file_name = f.file_name;
            s.path_utf8 = f.path_utf8;
            if (f.is_com) {
                s.name = f.stem_lower;
                s.explain = "COM 包装支持库（仅列表登记，不加载本地 DLL）";
                s.is_com = true;
            }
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
              {},
              /*include_posix_exts=*/true);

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
            if (!kv.second.path_utf8.empty() && core::are_same_fs_path(kv.second.path_utf8, f.path_utf8)) {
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
    (void)per_lib_timeout_ms;
    for (size_t i = 0; i < requests.size(); ++i) {
        if (cancel_flag && cancel_flag->load(std::memory_order_acquire)) break;
        FneProbeOutcome out{};
        out.ok = false;
        out.error = "POSIX/Linux 宿主暂未启用原生 .fne 隔离探测沙盒";
        if (on_result) on_result(i, std::move(out));
    }
}

bool EdkFneHost::probe_authorized_library(size_t scanned_index, const std::string& authorized_sha256,
                                          std::string& out_error) {
    (void)scanned_index;
    (void)authorized_sha256;
    out_error = "POSIX/Linux 宿主暂未启用原生支持库沙盒探测";
    return false;
}

bool EdkFneHost::load_authorized_library_slot(size_t scanned_index, uint16_t slot,
                                              const std::string& authorized_sha256,
                                              std::string& out_error) {
#ifdef __linux__
    if (slot && scanned_index < scanned_.size()) {
        auto& gui = scanned_[scanned_index];
        if (gui.path_utf8.empty() && gui.binary_authorized &&
            edk::runtime::same_id(gui.guid, abi::kAlGuiLibraryGuid)) {
            gui.loaded = true;
            gui.loaded_slot = slot;
            active_extra_[slot] = gui;
            out_error.clear();
            return true;
        }
    }
#endif
    (void)scanned_index;
    (void)slot;
    (void)authorized_sha256;
    out_error = "POSIX/Linux 宿主暂未启用原生支持库槽位加载";
    return false;
}

bool EdkFneHost::unload_library_slot(uint16_t slot) {
    if (slot == 0u) return false;
    active_extra_.erase(slot);
    for (auto& s : scanned_) {
        if (s.loaded_slot == slot) s.loaded_slot = 0xFFFFu;
    }
    return true;
}

void EdkFneHost::unload_all_extra_libraries() {
    active_extra_.clear();
    for (auto& s : scanned_) {
        if (s.loaded_slot != 0u) s.loaded_slot = 0xFFFFu;
    }
}

bool EdkFneHost::populate_library_metadata(uint16_t slot, core::SdkMetadataIndex& sdk,
                                           eobjparse::text::Charset charset) {
#ifdef __linux__
    if (slot != 0 && active_extra_.contains(slot)) {
        sdk.add_library_metadata(slot, GetNewInf(), charset);
        return sdk.has_live_lib_info(slot);
    }
#endif
    if (slot != 0 || !core_lib_info()) return false;
    sdk.add_library_metadata(0, core_lib_info(), charset);
    return sdk.has_live_lib_info(0);
}

std::vector<std::pair<uint16_t, FneLibrarySummary>> EdkFneHost::active_libraries() const {
    std::vector<std::pair<uint16_t, FneLibrarySummary>> out;
    if (core_.loaded) out.emplace_back(static_cast<uint16_t>(0u), core_);
    for (const auto& kv : active_extra_) out.emplace_back(kv.first, kv.second);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    return out;
}

size_t EdkFneHost::find_scanned_index(std::string_view file_or_stem, std::string_view guid) const {
    const std::string target_guid = to_lower_ascii(std::string(guid));
    const std::string target_stem = core::normalize_core_aware_lib_stem(file_or_stem);
    using edk::runtime::CoreKind;
    const auto expected = edk::runtime::from_guid(target_guid);
    const auto named = edk::runtime::from_stem(target_stem);
    if (named != CoreKind::Unknown || expected != CoreKind::Unknown) {
        if (!target_guid.empty() && !target_stem.empty() && named != expected)
            return static_cast<size_t>(-1);
        const auto kind = expected != CoreKind::Unknown ? expected : named;
        for (size_t i = 0; i < scanned_.size(); ++i) {
            const auto& candidate = scanned_[i];
            if (candidate.loaded_slot == 0u && edk::runtime::from_guid(candidate.guid) == kind) return i;
        }
        return static_cast<size_t>(-1);
    }
    const bool allow_guid = !target_guid.empty() && !eobjparse::library_identity::shared_guid(target_guid);
    auto search_pass = [&](bool want_project_dir) -> size_t {
        if (allow_guid) {
            for (size_t i = 0; i < scanned_.size(); ++i) {
                const auto& s = scanned_[i];
                if (s.from_project_dir != want_project_dir) continue;
                if (want_project_dir && (core::is_core_lib_stem(s.file_name) || core::is_core_lib_guid(s.guid))) continue;
                if (!s.guid.empty() && to_lower_ascii(s.guid) == target_guid) return i;
            }
        }
        if (!target_stem.empty()) {
            for (size_t i = 0; i < scanned_.size(); ++i) {
                const auto& s = scanned_[i];
                if (s.from_project_dir != want_project_dir) continue;
                if (want_project_dir && (core::is_core_lib_stem(s.file_name) || core::is_core_lib_guid(s.guid))) continue;
                if (core::normalize_core_aware_lib_stem(s.file_name) == target_stem) return i;
            }
        }
        return static_cast<size_t>(-1);
    };
    if (const size_t hit = search_pass(false); hit != static_cast<size_t>(-1)) return hit;
    return search_pass(true);
}

uint32_t EdkFneHost::find_unit_type_by_name(const char* name_utf8) const {
    if (!name_utf8) return 0;
    for (const auto& u : core_.win_units) {
        if (u.name == name_utf8) return u.data_type;
    }
    return 0;
}

const FneUnitTypeInfo* EdkFneHost::find_unit_type_info(uint32_t data_type) const noexcept {
    for (const auto& u : core_.win_units) {
        if (u.data_type == data_type) return &u;
    }
    for (const auto& kv : active_extra_) {
        for (const auto& u : kv.second.win_units) {
            if (u.data_type == data_type) return &u;
        }
    }
    return nullptr;
}

bool EdkFneHost::is_unit_type_container(uint32_t data_type) const noexcept {
    const auto* info = find_unit_type_info(data_type);
    return info && info->is_container && !info->is_window;
}

bool EdkFneHost::is_unit_type_function_provider(uint32_t data_type) const noexcept {
    const auto* info = find_unit_type_info(data_type);
    return info && info->is_function_provider;
}

bool EdkFneHost::is_unit_type_tab(uint32_t data_type) const noexcept {
    const auto* info = find_unit_type_info(data_type);
    return info && info->is_tab_unit;
}

bool EdkFneHost::create_demo_form(alg_native_handle host_handle, int32_t w, int32_t h,
                                  const std::string& title_utf8, std::string& out_error) {
    (void)host_handle; (void)w; (void)h; (void)title_utf8;
    destroy_form();
    out_error = "Linux 宿主当前聚焦非窗口工程（控制台/模块），暂不创建原生设计窗体";
    return false;
}

bool EdkFneHost::load_form_from_project(alg_native_handle host_handle,
                                        const eobjparse::sections::Form& form,
                                        std::string& out_error) {
    (void)host_handle; (void)form;
    destroy_form();
    out_error = "Linux 宿主当前暂不回放原生设计窗体";
    return false;
}

bool EdkFneHost::export_form_snapshot(std::vector<core::FormUnitSnapshot>& out_units) const {
    out_units.clear();
    return false;
}

bool EdkFneHost::export_dsl_snapshot(
    std::vector<core::FormUnitSnapshot>& out_units,
    std::vector<std::vector<std::pair<std::string, std::string>>>& out_props) const {
    out_units.clear();
    out_props.clear();
    return false;
}

bool EdkFneHost::add_unit_by_type(uint32_t data_type, int32_t x, int32_t y, int32_t w, int32_t h,
                                  std::string& out_error, uint32_t parent_id) {
    (void)data_type; (void)x; (void)y; (void)w; (void)h; (void)parent_id;
    out_error = "Linux 宿主暂不支持添加原生窗口组件";
    return false;
}

void EdkFneHost::sync_form_bounds(alg_native_handle host_handle, int32_t w, int32_t h,
                                  const std::string& title_utf8) {
    (void)host_handle; (void)w; (void)h; (void)title_utf8;
}

void EdkFneHost::destroy_form() {
    live_units_.clear();
    host_hwnd_ = 0;
}

bool EdkFneHost::is_property_kind_editable(abi::PropertyKind kind) noexcept {
    switch (kind) {
        case abi::PropertyKind::PickSpecInt:
        case abi::PropertyKind::Int:
        case abi::PropertyKind::Double:
        case abi::PropertyKind::Bool:
        case abi::PropertyKind::DateTime:
        case abi::PropertyKind::Text:
        case abi::PropertyKind::PickInt:
        case abi::PropertyKind::PickText:
        case abi::PropertyKind::EditPickText:
        case abi::PropertyKind::Cursor:
        case abi::PropertyKind::Font:
        case abi::PropertyKind::Color:
        case abi::PropertyKind::ColorTrans:
        case abi::PropertyKind::FileName:
        case abi::PropertyKind::ColorBack:
        case abi::PropertyKind::DataSource:
        case abi::PropertyKind::DataProvider:
        case abi::PropertyKind::DataColumn:
        case abi::PropertyKind::QueryText:
        case abi::PropertyKind::QuerySql:
            return true;
        default:
            return false;
    }
}

bool EdkFneHost::is_property_kind_blob_editable(abi::PropertyKind kind) noexcept {
    switch (kind) {
        case abi::PropertyKind::Pic:
        case abi::PropertyKind::Icon:
        case abi::PropertyKind::Cursor:
        case abi::PropertyKind::Music:
        case abi::PropertyKind::Font:
        case abi::PropertyKind::ImageList:
            return true;
        default:
            return false;
    }
}

bool EdkFneHost::read_unit_properties(size_t unit_index, std::vector<FnePropertyItem>& out) const {
    (void)unit_index;
    out.clear();
    return false;
}

bool EdkFneHost::read_units_properties_batch(const std::vector<size_t>& unit_indices,
                                             std::vector<std::vector<FnePropertyItem>>& out) const {
    (void)unit_indices;
    out.clear();
    return false;
}

bool EdkFneHost::recreate_live_unit(size_t unit_index) {
    (void)unit_index;
    return false;
}

bool EdkFneHost::set_unit_property(size_t unit_index, int32_t prop_index,
                                   const std::string& value_utf8, uint32_t color_argb,
                                   std::string* out_tip_utf8, bool* out_recreated) {
    (void)unit_index; (void)prop_index; (void)value_utf8; (void)color_argb;
    if (out_tip_utf8) out_tip_utf8->clear();
    if (out_recreated) *out_recreated = false;
    return false;
}

bool EdkFneHost::set_unit_property_blob(size_t unit_index, int32_t prop_index,
                                        const std::vector<uint8_t>& blob,
                                        std::string* out_tip_utf8, bool* out_recreated) {
    (void)unit_index; (void)prop_index; (void)blob;
    if (out_tip_utf8) out_tip_utf8->clear();
    if (out_recreated) *out_recreated = false;
    return false;
}

bool EdkFneHost::invoke_customize_dialog(size_t unit_index, int32_t prop_index, bool& out_modified,
                                         uintptr_t owner_hwnd) {
    (void)unit_index; (void)prop_index; (void)owner_hwnd;
    out_modified = false;
    return false;
}

bool EdkFneHost::click_tab_header(size_t unit_index, int32_t local_x, int32_t local_y,
                                  bool& out_hit_header, bool& out_switched,
                                  int32_t* out_tab_index) {
    (void)unit_index; (void)local_x; (void)local_y;
    out_hit_header = false;
    out_switched = false;
    if (out_tab_index) *out_tab_index = -1;
    return false;
}

bool EdkFneHost::convert_unit_properties(uint32_t data_type, eobjparse::bytes& in_out_props, bool to_gbk) {
    (void)data_type; (void)in_out_props; (void)to_gbk;
    return false;
}

size_t EdkFneHost::convert_project_win32_properties(eobjparse::Project& project, bool to_gbk) {
    (void)project; (void)to_gbk;
    return 0;
}

const edk::abi::lib_info* EdkFneHost::core_lib_info() const noexcept {
#ifdef __linux__
    if (core_.loaded) return linked_core();
#endif
    return nullptr;
}

bool EdkFneHost::populate_sdk_metadata(core::SdkMetadataIndex& sdk, eobjparse::text::Charset charset) {
    return populate_library_metadata(0, sdk, charset);
}
bool EdkFneHost::is_bridged() const noexcept { return false; }
uint32_t EdkFneHost::bridge_pid() const noexcept { return 0; }
uint8_t EdkFneHost::bridge_bitness() const noexcept { return 0; }
bool EdkFneHost::bridge_sandboxed() const noexcept { return false; }
uint32_t EdkFneHost::crash_recovery_count() const noexcept { return 0; }
bool EdkFneHost::set_active_form(uint32_t) { return false; }
bool EdkFneHost::has_form(uint32_t) const { return false; }
void EdkFneHost::destroy_all_forms() { destroy_form(); }
void EdkFneHost::set_grid_options(bool show_grid, int32_t grid_w, int32_t grid_h) {
    show_grid_ = show_grid; grid_w_ = grid_w; grid_h_ = grid_h;
}
bool EdkFneHost::set_form_menus(const std::vector<eobjparse::sections::FormMenu>&) { return false; }
bool EdkFneHost::move_unit(size_t, int32_t, int32_t, int32_t, int32_t) { return false; }
bool EdkFneHost::move_units_batch(const std::vector<UnitMoveSpec>&) { return false; }
bool EdkFneHost::set_units_zorder(const std::vector<size_t>&, bool) { return false; }
bool EdkFneHost::add_unit_with_data(uint32_t, const std::string&, int32_t, int32_t, int32_t, int32_t,
                                    const std::vector<uint8_t>&, std::string& out_error, uint32_t,
                                    const UnitBaseProps*) {
    out_error = "POSIX/Linux 宿主未启用原生窗体设计器";
    return false;
}
bool EdkFneHost::remove_unit(size_t) { return false; }
size_t EdkFneHost::remove_units_batch(const std::vector<uint32_t>&) { return 0u; }
bool EdkFneHost::render_active_form(alg_engine, alg_image&, bool, bool) { return false; }
uint64_t EdkFneHost::active_form_content_revision() const noexcept { return 0; }
uint64_t EdkFneHost::active_form_visual_revision() const noexcept { return 0; }
bool EdkFneHost::is_rendered_frame_fresh(alg_image, bool, bool) const noexcept { return false; }
bool EdkFneHost::recover_bridge_after_crash(std::string& out_error) {
    out_error = "POSIX/Linux 宿主未启用原生支持库沙盒";
    return false;
}
bool EdkFneHost::simulate_bridge_crash_and_recover(std::string& out_error) {
    out_error = "POSIX/Linux 宿主未启用原生支持库沙盒";
    return false;
}

} // namespace easycore_ide

#endif // _WIN32
