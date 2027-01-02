#include <easy_libmeta/meta_abi_view.hpp>

#include "meta_json_internal.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <deque>
#include <set>
#include <utility>
#include <vector>

namespace easy_libmeta {

namespace abi  = edk::abi;
namespace attr = edk::attrs;
namespace plat = edk::platform;

#ifdef _WIN32
#define EASY_LIBMETA_STDCALL __stdcall
#else
#define EASY_LIBMETA_STDCALL
#endif

namespace detail {

struct MetaAbiViewStorage {
    static constexpr std::size_t kInvalidSlot = static_cast<std::size_t>(-1);

    abi::lib_info info{};

    std::string arch;
    std::string file_stem;
    std::string guid;
    std::string super_template_info;
    abi::lang   declared_language = abi::lang::utf8;

    // 稳定指针字符串池与原始字节缓冲池（deque 保证 push_back 不使已有元素地址失效）
    std::deque<std::string>            strings;
    std::deque<std::vector<char>>      char_buffers;
    std::deque<std::vector<abi::byte_t>> byte_buffers;

    // 命令与参数表
    std::vector<abi::cmd_info>              cmds;
    std::deque<std::vector<abi::arg_info>>  cmd_args;

    // 数据类型及其嵌套表
    std::vector<abi::lib_data_type_info>              types;
    std::deque<std::vector<std::int32_t>>             type_methods;
    std::deque<std::vector<abi::unit_property>>       type_properties;
    std::deque<std::vector<abi::lib_data_type_element>> type_elements;
    std::deque<std::vector<abi::event_info>>          type_events_v1;
    std::deque<std::vector<abi::event_arg_info>>      event_args_v1;
    std::deque<std::vector<abi::event_info2>>         type_events_v2;
    std::deque<std::vector<abi::event_arg_info2>>     event_args_v2;

    // 常量表
    std::vector<abi::lib_const_info> constants;

    // 静态链接元数据
    std::vector<const char*> cmd_sym_ptrs;
    bool                     has_any_cmd_symbol = false;
    std::string              notify_symbol;
    std::vector<std::string> dependent_libs;
    std::vector<char>        dependent_libs_szz;

    // 扩展属性表
    std::vector<AttrSchemaMeta>         attr_schemas;
    std::vector<attr::attr_schema_item> attr_items;
    std::string                         attr_namespace;
    attr::attr_schema_table             attr_table{};

    // 扩展平台表
    std::optional<plat::TableSnapshot> platform_snapshot;
    plat::platform_support_table       platform_table{};

    std::size_t notify_slot = kInvalidSlot;

    [[nodiscard]] const char* intern_str(const std::string& s) {
        strings.push_back(s);
        return strings.back().c_str();
    }

    [[nodiscard]] const char* intern_str_or_null(const std::string& s) {
        if (s.empty()) return nullptr;
        return intern_str(s);
    }

    [[nodiscard]] const char* intern_double_nul(const std::vector<std::string>& items) {
        if (items.empty()) return nullptr;
        std::vector<char> buf;
        std::size_t total = 1u;
        for (const auto& s : items) total += s.size() + 1u;
        buf.reserve(total);
        for (const auto& s : items) {
            buf.insert(buf.end(), s.begin(), s.end());
            buf.push_back('\0');
        }
        buf.push_back('\0');
        char_buffers.push_back(std::move(buf));
        return char_buffers.back().data();
    }

    [[nodiscard]] const char* intern_filename_picks(const std::vector<std::string>& picks) {
        if (picks.empty()) return nullptr;
        const std::size_t count = (std::max)(std::size_t{4u}, picks.size());
        std::vector<char> buf;
        for (std::size_t i = 0u; i < count; ++i) {
            if (i < picks.size()) {
                buf.insert(buf.end(), picks[i].begin(), picks[i].end());
            }
            buf.push_back('\0');
        }
        buf.push_back('\0');
        char_buffers.push_back(std::move(buf));
        return char_buffers.back().data();
    }

    [[nodiscard]] const char* intern_super_template(const std::string& text) {
        if (text.empty()) return nullptr;
        std::vector<char> buf;
        buf.reserve(text.size() + 2u);
        buf.insert(buf.end(), text.begin(), text.end());
        buf.push_back('\0');
        buf.push_back('\0');
        char_buffers.push_back(std::move(buf));
        return char_buffers.back().data();
    }

    [[nodiscard]] const abi::byte_t* intern_ary_spec(const std::vector<std::int32_t>& dims) {
        if (dims.empty()) return nullptr;
        const std::size_t n = (std::min)(dims.size(), std::size_t{200u});
        std::vector<abi::byte_t> buf(1u + n * sizeof(std::int32_t), 0u);
        buf[0] = static_cast<abi::byte_t>(n);
        for (std::size_t i = 0u; i < n; ++i) {
            const std::int32_t bound = dims[i];
            std::memcpy(buf.data() + 1u + i * sizeof(std::int32_t), &bound, sizeof(bound));
        }
        byte_buffers.push_back(std::move(buf));
        return byte_buffers.back().data();
    }

    [[nodiscard]] abi::notify_ret_t dispatch_notify(abi::NotifyLib msg) const noexcept {
        switch (msg) {
            case abi::NotifyLib::GetCmdFuncNames:
                return has_any_cmd_symbol ? abi::NotifyPtr(cmd_sym_ptrs.data()) : abi::notify_ret_t{0};
            case abi::NotifyLib::GetNotifyLibFuncName:
                return !notify_symbol.empty() ? abi::NotifyPtr(notify_symbol.c_str()) : abi::notify_ret_t{0};
            case abi::NotifyLib::GetDependentLibs:
                return !dependent_libs_szz.empty() ? abi::NotifyPtr(dependent_libs_szz.data()) : abi::notify_ret_t{0};
            case abi::NotifyLib::NasGetAttrSchema:
                return !attr_items.empty() ? abi::NotifyPtr(&attr_table) : abi::notify_ret_t{0};
            case abi::NotifyLib::NasGetPlatformTable:
                return platform_snapshot.has_value() ? abi::NotifyPtr(&platform_table) : abi::notify_ret_t{0};
            default:
                return abi::notify_ret_t{0};
        }
    }

    ~MetaAbiViewStorage() noexcept;
};

} // namespace detail

namespace {

using Storage = detail::MetaAbiViewStorage;

constexpr std::size_t kNotifyBridgeSlotCount = 256u;

std::array<std::atomic<const Storage*>, kNotifyBridgeSlotCount> g_notify_slots{};

template <std::size_t Slot>
abi::notify_ret_t EASY_LIBMETA_STDCALL offline_notify_trampoline(
    abi::NotifyLib msg, abi::notify_param_t, abi::notify_param_t) noexcept {
    const auto* storage = g_notify_slots[Slot].load(std::memory_order_acquire);
    return storage ? storage->dispatch_notify(msg) : abi::notify_ret_t{0};
}

template <std::size_t... Is>
constexpr std::array<abi::pfn_notify_lib_t, sizeof...(Is)> make_trampoline_table(
    std::index_sequence<Is...>) noexcept {
    return {&offline_notify_trampoline<Is>...};
}

constexpr auto kNotifyTrampolines =
    make_trampoline_table(std::make_index_sequence<kNotifyBridgeSlotCount>{});

[[nodiscard]] std::size_t acquire_notify_slot(const Storage* storage) noexcept {
    for (std::size_t i = 0u; i < kNotifyBridgeSlotCount; ++i) {
        const Storage* expected = nullptr;
        if (g_notify_slots[i].compare_exchange_strong(
                expected, storage, std::memory_order_acq_rel, std::memory_order_relaxed)) {
            return i;
        }
    }
    return Storage::kInvalidSlot;
}

void release_notify_slot(std::size_t slot, const Storage* storage) noexcept {
    if (slot >= kNotifyBridgeSlotCount) return;
    const Storage* expected = storage;
    (void)g_notify_slots[slot].compare_exchange_strong(
        expected, nullptr, std::memory_order_release, std::memory_order_relaxed);
}

abi::pfn_interface_t EASY_LIBMETA_STDCALL offline_get_interface_stub(abi::InterfaceId) noexcept {
    return nullptr;
}

[[nodiscard]] std::string to_ascii_lower(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            out.push_back(c);
        }
    }
    return out;
}

[[nodiscard]] const ArchOverride* find_arch_entry(const LibraryMeta& lib,
                                                  std::string_view arch) noexcept {
    if (arch.empty()) return nullptr;
    if (const auto it = lib.arch_overrides.find(std::string(arch));
        it != lib.arch_overrides.end()) {
        return &it->second;
    }
    const std::string lower = to_ascii_lower(arch);
    for (const auto& [k, v] : lib.arch_overrides) {
        if (to_ascii_lower(k) == lower) {
            return &v;
        }
    }
    return nullptr;
}

[[nodiscard]] std::vector<const ArchOverride*> collect_arch_chain(const LibraryMeta& lib,
                                                                  std::string_view arch) {
    std::vector<const ArchOverride*> rev;
    std::set<std::string> visited;
    std::string current = to_ascii_lower(arch);
    while (!current.empty()) {
        if (!visited.insert(current).second) break;
        const ArchOverride* entry = find_arch_entry(lib, current);
        if (!entry) break;
        rev.push_back(entry);
        current = to_ascii_lower(entry->inherits);
    }
    std::reverse(rev.begin(), rev.end());
    return rev;
}

[[nodiscard]] std::intptr_t encode_typed_default(
    const std::optional<TypedDefault>& def,
    Storage& st) {
    if (!def.has_value()) return 0;
    switch (def->kind) {
        case TypedDefault::Kind::Bool:
            return def->bool_value ? 1 : 0;
        case TypedDefault::Kind::Text: {
            const char* p = st.intern_str(def->text_value);
            return reinterpret_cast<std::intptr_t>(p);
        }
        case TypedDefault::Kind::Int:
        default:
            return static_cast<std::intptr_t>(def->int_value);
    }
}

} // namespace

namespace detail {

MetaAbiViewStorage::~MetaAbiViewStorage() noexcept {
    release_notify_slot(notify_slot, this);
}

} // namespace detail

MetaAbiView::MetaAbiView() noexcept = default;

MetaAbiView::MetaAbiView(const LibraryMeta& meta, std::string_view arch,
                         const MetaAbiViewOptions& opts)
    : storage_(std::make_unique<detail::MetaAbiViewStorage>()) {
    auto& st = *storage_;
    st.arch = std::string(arch);
    st.file_stem = meta.file_stem;
    st.guid = meta.guid;
    st.super_template_info = meta.super_template_info;
    st.declared_language = static_cast<abi::lang>(meta.language);

    const auto arch_chain = collect_arch_chain(meta, arch);

    // ---- 顶层 lib_info 基础字段 ----
    auto& info = st.info;
    info.m_dwLibFormatVer        = meta.format_version;
    info.m_szGuid                = st.intern_str(meta.guid);
    info.m_nMajorVersion         = meta.version.major;
    info.m_nMinorVersion         = meta.version.minor;
    info.m_nBuildNumber          = meta.version.build;
    info.m_nRqSysMajorVer        = meta.requirements.sys_major;
    info.m_nRqSysMinorVer        = meta.requirements.sys_minor;
    info.m_nRqSysKrnlLibMajorVer = meta.requirements.core_major;
    info.m_nRqSysKrnlLibMinorVer = meta.requirements.core_minor;
    info.m_szName                = st.intern_str(meta.name);
    info.m_nLanguage             = opts.force_utf8_language ? abi::lang::utf8 : st.declared_language;
    info.m_szExplain             = st.intern_str(meta.explain);
    info.m_dwState               = static_cast<abi::LibState>(meta.state);

    info.m_szAuthor   = st.intern_str(meta.author.name);
    info.m_szZipCode  = st.intern_str(meta.author.zip_code);
    info.m_szAddress  = st.intern_str(meta.author.address);
    info.m_szPhoto    = st.intern_str(meta.author.phone);
    info.m_szFax      = st.intern_str(meta.author.fax);
    info.m_szEmail    = st.intern_str(meta.author.email);
    info.m_szHomePage = st.intern_str(meta.author.homepage);
    info.m_szOther    = st.intern_str(meta.author.other);

    info.m_nCategoryCount = static_cast<std::int32_t>(meta.categories.size());
    info.m_szzCategory    = st.intern_double_nul(meta.categories);

    info.m_szzDependFiles       = st.intern_double_nul(meta.depend_files);
    info.m_szzSuperTemplateInfo = st.intern_super_template(meta.super_template_info);

    // ---- 命令表（应用 arch_overrides）与静态命令符号表 ----
    st.cmds.reserve(meta.commands.size());
    st.cmd_sym_ptrs.reserve(meta.commands.size());
    for (std::size_t ci = 0u; ci < meta.commands.size(); ++ci) {
        const auto& src = meta.commands[ci];
        abi::cmd_info dst{};
        dst.m_szName         = st.intern_str(src.name);
        dst.m_szEgName       = st.intern_str(src.english);
        dst.m_szExplain      = st.intern_str(src.explain);
        dst.m_shtCategory    = src.category;
        dst.m_wState         = static_cast<abi::CommandState>(src.state);
        dst.m_dtRetValType   = src.return_type;
        dst.m_wReserved      = src.syntax_key;
        dst.m_shtUserLevel   = static_cast<abi::level>(src.user_level);
        dst.m_shtBitmapIndex = src.bitmap_index;
        dst.m_shtBitmapCount = src.bitmap_count;

        if (!src.args.empty()) {
            std::vector<abi::arg_info> args;
            args.reserve(src.args.size());
            for (const auto& a : src.args) {
                abi::arg_info da{};
                da.m_szName         = st.intern_str(a.name);
                da.m_szExplain      = st.intern_str(a.explain);
                da.m_shtBitmapIndex = a.bitmap_index;
                da.m_shtBitmapCount = a.bitmap_count;
                da.m_dtType         = a.type;
                da.m_dwState        = static_cast<abi::ArgState>(a.state);
                if (a.default_value.has_value()) {
                    da.m_dwState = da.m_dwState | abi::ArgState::HasDefaultValue;
                    da.m_nDefault = encode_typed_default(a.default_value, st);
                } else {
                    da.m_nDefault = 0;
                }
                args.push_back(da);
            }
            st.cmd_args.push_back(std::move(args));
            dst.m_nArgCount     = static_cast<std::int32_t>(st.cmd_args.back().size());
            dst.m_pBeginArgInfo = st.cmd_args.back().data();
        }

        // 应用架构覆盖链中的命令返回类型与参数类型
        for (const ArchOverride* ov : arch_chain) {
            for (const auto& cov : ov->commands) {
                if (cov.index != static_cast<std::int32_t>(ci)) continue;
                if (cov.return_type.has_value()) {
                    dst.m_dtRetValType = *cov.return_type;
                }
                if (!cov.args.empty() && dst.m_nArgCount > 0) {
                    auto& mutable_args = st.cmd_args.back();
                    for (const auto& aov : cov.args) {
                        if (aov.index >= 0 && static_cast<std::size_t>(aov.index) < mutable_args.size()) {
                            mutable_args[static_cast<std::size_t>(aov.index)].m_dtType = aov.type;
                        }
                    }
                }
            }
        }

        st.cmds.push_back(dst);

        if (!src.symbol.empty()) {
            st.has_any_cmd_symbol = true;
            st.cmd_sym_ptrs.push_back(st.intern_str(src.symbol));
        } else {
            st.cmd_sym_ptrs.push_back(nullptr);
        }
    }
    info.m_nCmdCount     = static_cast<std::int32_t>(st.cmds.size());
    info.m_pBeginCmdInfo = st.cmds.empty() ? nullptr : st.cmds.data();

    // ---- 数据类型表（应用 arch_overrides，兼容 v1/v2 事件与 FileName 4 段 pick_strings） ----
    st.types.reserve(meta.types.size());
    for (std::size_t ti = 0u; ti < meta.types.size(); ++ti) {
        const auto& src = meta.types[ti];
        abi::lib_data_type_info dst{};
        dst.m_szName          = st.intern_str(src.name);
        dst.m_szEgName        = st.intern_str(src.english);
        dst.m_szExplain       = st.intern_str(src.explain);
        dst.m_dwState         = static_cast<abi::DataTypeState>(src.state);
        dst.m_dwUnitBmpID     = src.unit_bmp_id;
        dst.m_pfnGetInterface = (src.has_interface && opts.synthesize_interface_stub)
                                    ? &offline_get_interface_stub
                                    : nullptr;

        if (!src.method_cmd_ids.empty()) {
            st.type_methods.push_back(src.method_cmd_ids);
            dst.m_nCmdCount  = static_cast<std::int32_t>(st.type_methods.back().size());
            dst.m_pnCmdsIndex = st.type_methods.back().data();
        }

        if (!src.properties.empty()) {
            std::vector<abi::unit_property> props;
            props.reserve(src.properties.size());
            for (const auto& pr : src.properties) {
                abi::unit_property dp{};
                dp.m_szName    = st.intern_str(pr.name);
                dp.m_szEgName  = st.intern_str(pr.english);
                dp.m_szExplain = st.intern_str(pr.explain);
                dp.m_shtType   = static_cast<abi::PropertyKind>(pr.kind);
                dp.m_wState    = static_cast<abi::PropertyState>(pr.state);
                if (!pr.pick_strings.empty()) {
                    if (dp.m_shtType == abi::PropertyKind::FileName) {
                        dp.m_szzPickStr = st.intern_filename_picks(pr.pick_strings);
                    } else {
                        dp.m_szzPickStr = st.intern_double_nul(pr.pick_strings);
                    }
                }
                props.push_back(dp);
            }
            st.type_properties.push_back(std::move(props));
            dst.m_nPropertyCount = static_cast<std::int32_t>(st.type_properties.back().size());
            dst.m_pPropertyBegin = st.type_properties.back().data();
        }

        if (!src.elements.empty()) {
            std::vector<abi::lib_data_type_element> elems;
            elems.reserve(src.elements.size());
            for (const auto& el : src.elements) {
                abi::lib_data_type_element de{};
                de.m_dtType    = el.type;
                de.m_pArySpec  = st.intern_ary_spec(el.array_dims);
                de.m_szName    = st.intern_str_or_null(el.name);
                de.m_szEgName  = st.intern_str(el.english);
                de.m_szExplain = st.intern_str(el.explain);
                de.m_dwState   = static_cast<abi::ElementState>(el.state);
                if (el.default_value.has_value()) {
                    de.m_dwState = de.m_dwState | abi::ElementState::HasDefaultValue;
                    de.m_nDefault = encode_typed_default(el.default_value, st);
                } else {
                    de.m_nDefault = 0;
                }
                elems.push_back(de);
            }

            // 应用架构覆盖链中的类型成员类型
            for (const ArchOverride* ov : arch_chain) {
                for (const auto& tov : ov->types) {
                    if (tov.index != static_cast<std::int32_t>(ti)) continue;
                    for (const auto& eov : tov.elements) {
                        if (eov.index >= 0 && static_cast<std::size_t>(eov.index) < elems.size()) {
                            elems[static_cast<std::size_t>(eov.index)].m_dtType = eov.type;
                        }
                    }
                }
            }

            st.type_elements.push_back(std::move(elems));
            dst.m_nElementCount = static_cast<std::int32_t>(st.type_elements.back().size());
            dst.m_pElementBegin = st.type_elements.back().data();
        }

        if (!src.events.empty()) {
            if (src.event_version == 1) {
                std::vector<abi::event_info> evs;
                evs.reserve(src.events.size());
                for (const auto& ev : src.events) {
                    abi::event_info de{};
                    de.m_szName    = st.intern_str(ev.name);
                    de.m_szExplain = st.intern_str(ev.explain);
                    const std::uint32_t clean_state = ev.state & ~abi::Raw(abi::EventState::Version2);
                    de.m_dwState = static_cast<abi::EventState>(clean_state);
                    if (!ev.args.empty()) {
                        std::vector<abi::event_arg_info> eargs;
                        eargs.reserve(ev.args.size());
                        for (const auto& ea : ev.args) {
                            abi::event_arg_info dea{};
                            dea.m_szName    = st.intern_str(ea.name);
                            dea.m_szExplain = st.intern_str(ea.explain);
                            dea.m_dwState   = static_cast<abi::EventArgState>(ea.state);
                            eargs.push_back(dea);
                        }
                        st.event_args_v1.push_back(std::move(eargs));
                        de.m_nArgCount     = static_cast<std::int32_t>(st.event_args_v1.back().size());
                        de.m_pEventArgInfo = st.event_args_v1.back().data();
                    }
                    evs.push_back(de);
                }
                st.type_events_v1.push_back(std::move(evs));
                dst.m_nEventCount = static_cast<std::int32_t>(st.type_events_v1.back().size());
                dst.m_pEventBegin = reinterpret_cast<const abi::event_info2*>(st.type_events_v1.back().data());
            } else {
                std::vector<abi::event_info2> evs;
                evs.reserve(src.events.size());
                for (const auto& ev : src.events) {
                    abi::event_info2 de{};
                    de.m_szName       = st.intern_str(ev.name);
                    de.m_szExplain    = st.intern_str(ev.explain);
                    de.m_dwState      = static_cast<abi::EventState>(ev.state) | abi::EventState::Version2;
                    de.m_dtRetDataType = ev.return_type;
                    if (!ev.args.empty()) {
                        std::vector<abi::event_arg_info2> eargs;
                        eargs.reserve(ev.args.size());
                        for (const auto& ea : ev.args) {
                            abi::event_arg_info2 dea{};
                            dea.m_szName     = st.intern_str(ea.name);
                            dea.m_szExplain  = st.intern_str(ea.explain);
                            dea.m_dwState    = static_cast<abi::EventArgState>(ea.state);
                            dea.m_dtDataType = ea.type;
                            eargs.push_back(dea);
                        }
                        st.event_args_v2.push_back(std::move(eargs));
                        de.m_nArgCount     = static_cast<std::int32_t>(st.event_args_v2.back().size());
                        de.m_pEventArgInfo = st.event_args_v2.back().data();
                    }
                    evs.push_back(de);
                }
                st.type_events_v2.push_back(std::move(evs));
                dst.m_nEventCount = static_cast<std::int32_t>(st.type_events_v2.back().size());
                dst.m_pEventBegin = st.type_events_v2.back().data();
            }
        }

        st.types.push_back(dst);
    }
    info.m_nDataTypeCount = static_cast<std::int32_t>(st.types.size());
    info.m_pDataType      = st.types.empty() ? nullptr : st.types.data();

    // ---- 常量表（保持 IEEE-754 64 位位模式） ----
    st.constants.reserve(meta.constants.size());
    for (const auto& c : meta.constants) {
        abi::lib_const_info dc{};
        dc.m_szName    = st.intern_str(c.name);
        dc.m_szEgName  = st.intern_str(c.english);
        dc.m_szExplain = st.intern_str(c.explain);
        dc.m_shtLayout = c.layout;
        dc.m_shtType   = c.kind;
        switch (c.kind) {
            case abi::ConstType::Num: {
                double val = c.num_value;
                if (!c.num_bits_hex.empty()) {
                    std::uint64_t bits = 0u;
                    if (detail::parse_hex_u64(c.num_bits_hex, bits)) {
                        std::memcpy(&val, &bits, sizeof(bits));
                    }
                }
                dc.m_dbValue = val;
                break;
            }
            case abi::ConstType::Bool:
                dc.m_dbValue = c.bool_value ? 1.0 : 0.0;
                break;
            case abi::ConstType::Text:
                dc.m_szText = st.intern_str(c.text_value);
                break;
            case abi::ConstType::Null:
            default:
                break;
        }
        st.constants.push_back(dc);
    }
    info.m_nLibConstCount = static_cast<std::int32_t>(st.constants.size());
    info.m_pLibConst      = st.constants.empty() ? nullptr : st.constants.data();

    // ---- 静态链接辅助表 ----
    st.notify_symbol = meta.static_link.notify_symbol;
    st.dependent_libs = meta.static_link.dependent_libs;
    if (!st.dependent_libs.empty()) {
        std::size_t total = 1u;
        for (const auto& dep : st.dependent_libs) total += dep.size() + 1u;
        st.dependent_libs_szz.reserve(total);
        for (const auto& dep : st.dependent_libs) {
            st.dependent_libs_szz.insert(st.dependent_libs_szz.end(), dep.begin(), dep.end());
            st.dependent_libs_szz.push_back('\0');
        }
        st.dependent_libs_szz.push_back('\0');
    }

    // ---- 扩展属性表（v2 C-ABI） ----
    st.attr_schemas = meta.attr_schemas;
    if (!meta.attr_schemas.empty()) {
        st.attr_items.reserve(meta.attr_schemas.size());
        for (const auto& a : meta.attr_schemas) {
            if (st.attr_namespace.empty() && !a.namespace_name.empty()) {
                st.attr_namespace = a.namespace_name;
            }
            attr::attr_schema_item item{};
            item.name_utf8          = st.intern_str(a.name);
            item.alias_utf8         = st.intern_str_or_null(a.alias);
            item.group_utf8         = st.intern_str_or_null(a.group);
            item.doc_utf8           = st.intern_str_or_null(a.doc);
            item.default_value_utf8 = st.intern_str_or_null(a.default_value);
            item.enum_options_utf8  = st.intern_str_or_null(a.enum_options);
            item.target_mask        = a.target_mask;
            item.value_kind         = a.value_kind;
            item.origin             = a.origin;
            item.flags              = a.flags;
            item.hook_cmd_slot      = a.hook_cmd_slot;
            item.hook_flags         = a.hook_flags;
            st.attr_items.push_back(item);
        }
        if (st.attr_namespace.empty()) {
            st.attr_namespace = meta.name;
        }
        st.attr_table.abi_version    = attr::kAttrSchemaAbiVersion;
        st.attr_table.struct_size    = static_cast<std::uint32_t>(sizeof(attr::attr_schema_table));
        st.attr_table.namespace_utf8 = st.attr_namespace.c_str();
        st.attr_table.count          = static_cast<std::uint32_t>(st.attr_items.size());
        st.attr_table.items          = st.attr_items.data();
        st.attr_table.item_size      = static_cast<std::uint32_t>(sizeof(attr::attr_schema_item));
        st.attr_table.reserved       = 0u;
    }

    // ---- 扩展平台表（v1 C-ABI） ----
    if (meta.platform_table.has_value()) {
        st.platform_snapshot = *meta.platform_table;
        st.platform_table = st.platform_snapshot->as_abi_table();
    }

    // ---- 绑定只读 NotifyLib 桥接槽位 ----
    if (opts.enable_notify_bridge) {
        st.notify_slot = acquire_notify_slot(&st);
        if (st.notify_slot != Storage::kInvalidSlot) {
            info.m_pfnNotify = kNotifyTrampolines[st.notify_slot];
        }
    }
}

MetaAbiView::~MetaAbiView() noexcept = default;
MetaAbiView::MetaAbiView(MetaAbiView&&) noexcept = default;
MetaAbiView& MetaAbiView::operator=(MetaAbiView&&) noexcept = default;

MetaAbiView MetaAbiView::from_library_meta(const LibraryMeta& meta, std::string_view arch,
                                           const MetaAbiViewOptions& opts) {
    return MetaAbiView(meta, arch, opts);
}

const abi::lib_info* MetaAbiView::data() const noexcept {
    return storage_ ? &storage_->info : nullptr;
}

const abi::lib_info& MetaAbiView::lib_info() const noexcept {
    static const abi::lib_info kEmpty{};
    return storage_ ? storage_->info : kEmpty;
}

std::string_view MetaAbiView::arch() const noexcept {
    return storage_ ? std::string_view(storage_->arch) : std::string_view{};
}

std::string_view MetaAbiView::file_stem() const noexcept {
    return storage_ ? std::string_view(storage_->file_stem) : std::string_view{};
}

std::string_view MetaAbiView::guid() const noexcept {
    return storage_ ? std::string_view(storage_->guid) : std::string_view{};
}

abi::lang MetaAbiView::declared_language() const noexcept {
    return storage_ ? storage_->declared_language : abi::lang::utf8;
}

std::string_view MetaAbiView::super_template_info() const noexcept {
    return storage_ ? std::string_view(storage_->super_template_info) : std::string_view{};
}

std::span<const abi::cmd_info> MetaAbiView::commands() const noexcept {
    return storage_ ? std::span<const abi::cmd_info>(storage_->cmds)
                    : std::span<const abi::cmd_info>{};
}

std::span<const abi::lib_data_type_info> MetaAbiView::types() const noexcept {
    return storage_ ? std::span<const abi::lib_data_type_info>(storage_->types)
                    : std::span<const abi::lib_data_type_info>{};
}

std::span<const abi::lib_const_info> MetaAbiView::constants() const noexcept {
    return storage_ ? std::span<const abi::lib_const_info>(storage_->constants)
                    : std::span<const abi::lib_const_info>{};
}

const char* const* MetaAbiView::cmd_func_names() const noexcept {
    if (!storage_ || !storage_->has_any_cmd_symbol) return nullptr;
    return storage_->cmd_sym_ptrs.data();
}

std::span<const char* const> MetaAbiView::cmd_func_name_span() const noexcept {
    return storage_ ? std::span<const char* const>(storage_->cmd_sym_ptrs)
                    : std::span<const char* const>{};
}

const char* MetaAbiView::notify_symbol() const noexcept {
    if (!storage_ || storage_->notify_symbol.empty()) return nullptr;
    return storage_->notify_symbol.c_str();
}

const char* MetaAbiView::dependent_libs_szz() const noexcept {
    if (!storage_ || storage_->dependent_libs_szz.empty()) return nullptr;
    return storage_->dependent_libs_szz.data();
}

std::span<const std::string> MetaAbiView::dependent_libs() const noexcept {
    return storage_ ? std::span<const std::string>(storage_->dependent_libs)
                    : std::span<const std::string>{};
}

const attr::attr_schema_table* MetaAbiView::attr_schema_table() const noexcept {
    if (!storage_ || storage_->attr_items.empty()) return nullptr;
    return &storage_->attr_table;
}

std::span<const attr::attr_schema_item> MetaAbiView::attr_schema_items() const noexcept {
    return storage_ ? std::span<const attr::attr_schema_item>(storage_->attr_items)
                    : std::span<const attr::attr_schema_item>{};
}

std::span<const AttrSchemaMeta> MetaAbiView::attr_schemas() const noexcept {
    return storage_ ? std::span<const AttrSchemaMeta>(storage_->attr_schemas)
                    : std::span<const AttrSchemaMeta>{};
}

const plat::platform_support_table* MetaAbiView::platform_table() const noexcept {
    if (!storage_ || !storage_->platform_snapshot.has_value()) return nullptr;
    return &storage_->platform_table;
}

const std::optional<plat::TableSnapshot>& MetaAbiView::platform_snapshot() const noexcept {
    static const std::optional<plat::TableSnapshot> kEmpty{};
    return storage_ ? storage_->platform_snapshot : kEmpty;
}

abi::notify_ret_t MetaAbiView::query_notify(abi::NotifyLib msg) const noexcept {
    return storage_ ? storage_->dispatch_notify(msg) : abi::notify_ret_t{0};
}

} // namespace easy_libmeta
