#include "binary_deps_parser.hpp"

#include <edk/lib_package.hpp>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <unordered_map>

namespace libview {

namespace {

constexpr uint64_t kMaxInspectBytes = 96ull * 1024ull * 1024ull; // 96 MB safety cap

bool read_file_bytes(const std::filesystem::path& path, std::vector<uint8_t>& out, std::string& err) {
    std::error_code ec;
    const auto sz = std::filesystem::file_size(path, ec);
    if (ec) {
        err = "无法读取文件大小";
        return false;
    }
    if (sz < 64) {
        err = "文件过小，非有效 PE/ELF 二进制";
        return false;
    }
    if (sz > kMaxInspectBytes) {
        err = "二进制文件超过 96 MB 静态扫描上限";
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        err = "无法打开二进制文件";
        return false;
    }
    out.resize(static_cast<size_t>(sz));
    in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(sz));
    if (!in) {
        err = "读取二进制文件内容失败";
        return false;
    }
    return true;
}

uint16_t rd_u16(const std::vector<uint8_t>& b, size_t off) {
    if (off + 2 > b.size()) return 0;
    return static_cast<uint16_t>(b[off]) | (static_cast<uint16_t>(b[off + 1]) << 8);
}

uint32_t rd_u32(const std::vector<uint8_t>& b, size_t off) {
    if (off + 4 > b.size()) return 0;
    return static_cast<uint32_t>(b[off]) |
           (static_cast<uint32_t>(b[off + 1]) << 8) |
           (static_cast<uint32_t>(b[off + 2]) << 16) |
           (static_cast<uint32_t>(b[off + 3]) << 24);
}

uint64_t rd_u64(const std::vector<uint8_t>& b, size_t off) {
    if (off + 8 > b.size()) return 0;
    return static_cast<uint64_t>(rd_u32(b, off)) |
           (static_cast<uint64_t>(rd_u32(b, off + 4)) << 32);
}

std::string rd_cstr(const std::vector<uint8_t>& b, size_t off, size_t max_len = 512) {
    if (off >= b.size()) return {};
    size_t end = off;
    const size_t lim = std::min(b.size(), off + max_len);
    while (end < lim && b[end] != 0) ++end;
    return std::string(reinterpret_cast<const char*>(b.data() + off), end - off);
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

// Static PE32 / PE32+ Parser

struct PeSection {
    uint32_t vaddr = 0;
    uint32_t vsize = 0;
    uint32_t raw_ptr = 0;
    uint32_t raw_size = 0;
};

bool pe_rva_to_off(const std::vector<PeSection>& secs, uint32_t rva, size_t file_size, size_t& out_off) {
    if (rva == 0) return false;
    for (const auto& s : secs) {
        const uint32_t span = std::max(s.vsize, s.raw_size);
        if (rva >= s.vaddr && rva < s.vaddr + span) {
            const uint64_t delta = static_cast<uint64_t>(rva - s.vaddr);
            if (delta < s.raw_size && static_cast<uint64_t>(s.raw_ptr) + delta < file_size) {
                out_off = static_cast<size_t>(s.raw_ptr + delta);
                return true;
            }
        }
    }
    return false;
}

bool parse_pe(const std::vector<uint8_t>& buf, BinaryDepsInfo& out) {
    if (buf.size() < 0x40 || buf[0] != 'M' || buf[1] != 'Z') return false;
    const uint32_t pe_off = rd_u32(buf, 0x3C);
    if (pe_off + 24 > buf.size()) return false;
    if (buf[pe_off] != 'P' || buf[pe_off + 1] != 'E' || buf[pe_off + 2] != 0 || buf[pe_off + 3] != 0) {
        return false;
    }

    const uint16_t machine = rd_u16(buf, pe_off + 4);
    const uint16_t num_secs = rd_u16(buf, pe_off + 6);
    const uint16_t opt_size = rd_u16(buf, pe_off + 20);
    const uint16_t chars = rd_u16(buf, pe_off + 22);
    const size_t opt_off = static_cast<size_t>(pe_off) + 24;
    if (opt_off + opt_size > buf.size() || opt_size < 96) return false;

    const uint16_t magic = rd_u16(buf, opt_off);
    const bool is64 = (magic == 0x20B);
    if (!is64 && magic != 0x10B) return false;

    out.format = is64 ? BinaryFormat::PE64 : BinaryFormat::PE32;
    const char* arch = (machine == 0x8664) ? "x64"
                       : (machine == 0x014C) ? "x86"
                       : (machine == 0xAA64) ? "ARM64"
                       : (machine == 0x01C4) ? "ARM" : "Unknown";
    out.format_label = std::string(is64 ? "PE64 (" : "PE32 (") + arch + ")";

    const uint16_t subsys = rd_u16(buf, opt_off + 68);
    const bool is_dll = (chars & 0x2000u) != 0;
    out.subsystem = is_dll ? "Windows DLL / FNE"
                           : (subsys == 2 ? "Windows GUI" : (subsys == 3 ? "Windows Console" : "Windows PE"));

    const uint64_t image_base = is64 ? rd_u64(buf, opt_off + 24) : static_cast<uint64_t>(rd_u32(buf, opt_off + 28));
    const size_t dd_off = opt_off + (is64 ? 112 : 96);
    const uint32_t num_rvas = rd_u32(buf, opt_off + (is64 ? 108 : 92));
    const size_t sec_off = opt_off + opt_size;

    std::vector<PeSection> secs;
    secs.reserve(num_secs);
    for (uint16_t i = 0; i < num_secs; ++i) {
        const size_t so = sec_off + static_cast<size_t>(i) * 40;
        if (so + 40 > buf.size()) break;
        PeSection ps{};
        ps.vsize = rd_u32(buf, so + 8);
        ps.vaddr = rd_u32(buf, so + 12);
        ps.raw_size = rd_u32(buf, so + 16);
        ps.raw_ptr = rd_u32(buf, so + 20);
        secs.push_back(ps);
    }

    auto read_dd = [&](uint32_t idx, uint32_t& rva, uint32_t& sz) -> bool {
        if (idx >= num_rvas || dd_off + static_cast<size_t>(idx + 1) * 8 > buf.size()) return false;
        rva = rd_u32(buf, dd_off + static_cast<size_t>(idx) * 8);
        sz = rd_u32(buf, dd_off + static_cast<size_t>(idx) * 8 + 4);
        return rva != 0;
    };

    auto parse_thunk_array = [&](uint32_t thunk_rva, bool delay_flag, std::vector<ImportedSymbol>& syms) {
        size_t toff = 0;
        if (!pe_rva_to_off(secs, thunk_rva, buf.size(), toff)) return;
        const size_t stride = is64 ? 8 : 4;
        for (size_t guard = 0; guard < 16384 && toff + stride <= buf.size(); ++guard, toff += stride) {
            const uint64_t entry = is64 ? rd_u64(buf, toff) : static_cast<uint64_t>(rd_u32(buf, toff));
            if (entry == 0) break;
            const bool by_ord = is64 ? ((entry & (1ull << 63)) != 0) : ((entry & (1ull << 31)) != 0);
            ImportedSymbol sym{};
            sym.delay_load = delay_flag;
            if (by_ord) {
                sym.by_ordinal = true;
                sym.ordinal = static_cast<uint32_t>(entry & 0xFFFFu);
                sym.name = "#" + std::to_string(sym.ordinal);
            } else {
                const uint32_t hn_rva = static_cast<uint32_t>(entry & 0x7FFFFFFFu);
                size_t hn_off = 0;
                if (pe_rva_to_off(secs, hn_rva, buf.size(), hn_off) && hn_off + 2 < buf.size()) {
                    sym.ordinal = rd_u16(buf, hn_off);
                    sym.name = rd_cstr(buf, hn_off + 2, 256);
                }
            }
            if (!sym.name.empty()) syms.push_back(std::move(sym));
        }
    };

    // 1. Standard Import Directory (DD[1])
    uint32_t imp_rva = 0, imp_sz = 0;
    if (read_dd(1, imp_rva, imp_sz)) {
        size_t ioff = 0;
        if (pe_rva_to_off(secs, imp_rva, buf.size(), ioff)) {
            for (size_t guard = 0; guard < 1024 && ioff + 20 <= buf.size(); ++guard, ioff += 20) {
                const uint32_t orig_ft = rd_u32(buf, ioff + 0);
                const uint32_t name_rva = rd_u32(buf, ioff + 12);
                const uint32_t first_ft = rd_u32(buf, ioff + 16);
                if (orig_ft == 0 && name_rva == 0 && first_ft == 0) break;
                size_t noff = 0;
                if (!pe_rva_to_off(secs, name_rva, buf.size(), noff)) continue;
                ImportedLibrary lib{};
                lib.name = rd_cstr(buf, noff, 256);
                lib.delay_load = false;
                if (lib.name.empty()) continue;
                const uint32_t trva = orig_ft != 0 ? orig_ft : first_ft;
                parse_thunk_array(trva, false, lib.functions);
                out.imports.push_back(std::move(lib));
            }
        }
    }

    // 2. Delay-Load Import Directory (DD[13])
    uint32_t dimp_rva = 0, dimp_sz = 0;
    if (read_dd(13, dimp_rva, dimp_sz)) {
        size_t doff = 0;
        if (pe_rva_to_off(secs, dimp_rva, buf.size(), doff)) {
            for (size_t guard = 0; guard < 512 && doff + 32 <= buf.size(); ++guard, doff += 32) {
                const uint32_t attrs = rd_u32(buf, doff + 0);
                const uint32_t raw_name = rd_u32(buf, doff + 4);
                const uint32_t raw_int = rd_u32(buf, doff + 16);
                if (raw_name == 0) break;
                const bool is_rva = (attrs & 1u) != 0;
                const uint32_t name_rva = is_rva ? raw_name
                                                 : (raw_name >= image_base ? static_cast<uint32_t>(raw_name - image_base) : 0);
                const uint32_t int_rva = is_rva ? raw_int
                                                : (raw_int >= image_base ? static_cast<uint32_t>(raw_int - image_base) : 0);
                size_t noff = 0;
                if (!pe_rva_to_off(secs, name_rva, buf.size(), noff)) continue;
                ImportedLibrary lib{};
                lib.name = rd_cstr(buf, noff, 256);
                lib.delay_load = true;
                if (lib.name.empty()) continue;
                if (int_rva != 0) parse_thunk_array(int_rva, true, lib.functions);
                out.imports.push_back(std::move(lib));
            }
        }
    }

    // 3. Export Directory (DD[0])
    uint32_t exp_rva = 0, exp_sz = 0;
    if (read_dd(0, exp_rva, exp_sz)) {
        size_t eoff = 0;
        if (pe_rva_to_off(secs, exp_rva, buf.size(), eoff) && eoff + 40 <= buf.size()) {
            const uint32_t name_rva = rd_u32(buf, eoff + 12);
            const uint32_t ord_base = rd_u32(buf, eoff + 16);
            const uint32_t num_names = std::min<uint32_t>(rd_u32(buf, eoff + 24), 16384u);
            const uint32_t names_rva = rd_u32(buf, eoff + 32);
            const uint32_t ords_rva = rd_u32(buf, eoff + 36);
            size_t noff = 0;
            if (pe_rva_to_off(secs, name_rva, buf.size(), noff)) {
                out.soname = rd_cstr(buf, noff, 256);
            }
            size_t ntable_off = 0, otable_off = 0;
            if (num_names > 0 && pe_rva_to_off(secs, names_rva, buf.size(), ntable_off)) {
                const bool has_ords = pe_rva_to_off(secs, ords_rva, buf.size(), otable_off);
                out.exports.reserve(num_names);
                for (uint32_t i = 0; i < num_names; ++i) {
                    if (ntable_off + static_cast<size_t>(i + 1) * 4 > buf.size()) break;
                    const uint32_t fn_rva = rd_u32(buf, ntable_off + static_cast<size_t>(i) * 4);
                    size_t fn_off = 0;
                    if (!pe_rva_to_off(secs, fn_rva, buf.size(), fn_off)) continue;
                    ExportedSymbol es{};
                    es.name = rd_cstr(buf, fn_off, 256);
                    if (has_ords && otable_off + static_cast<size_t>(i + 1) * 2 <= buf.size()) {
                        es.ordinal = ord_base + rd_u16(buf, otable_off + static_cast<size_t>(i) * 2);
                    }
                    if (!es.name.empty()) out.exports.push_back(std::move(es));
                }
            }
        }
    }

    // Sort imported DLLs by function count descending
    std::sort(out.imports.begin(), out.imports.end(), [](const ImportedLibrary& a, const ImportedLibrary& b) {
        if (a.delay_load != b.delay_load) return !a.delay_load;
        if (a.functions.size() != b.functions.size()) return a.functions.size() > b.functions.size();
        return to_lower_ascii(a.name) < to_lower_ascii(b.name);
    });
    out.ok = true;
    return true;
}

// Static ELF32 / ELF64 Parser (.so for Linux / Android / HarmonyOS)

struct ElfSec {
    uint32_t type = 0;
    uint64_t offset = 0;
    uint64_t size = 0;
    uint32_t link = 0;
    uint64_t entsize = 0;
};

bool parse_elf(const std::vector<uint8_t>& buf, BinaryDepsInfo& out) {
    if (buf.size() < 64 || buf[0] != 0x7F || buf[1] != 'E' || buf[2] != 'L' || buf[3] != 'F') {
        return false;
    }
    const uint8_t elf_class = buf[4]; // 1=ELF32, 2=ELF64
    const uint8_t elf_data = buf[5];  // 1=little-endian
    if ((elf_class != 1 && elf_class != 2) || elf_data != 1) {
        out.error = "暂不支持非小端 ELF 格式";
        return false;
    }
    const bool is64 = (elf_class == 2);
    out.format = is64 ? BinaryFormat::ELF64 : BinaryFormat::ELF32;

    const uint16_t e_type = rd_u16(buf, 16);
    const uint16_t e_machine = rd_u16(buf, 18);
    const char* arch = (e_machine == 62) ? "x86_64"
                       : (e_machine == 3) ? "x86"
                       : (e_machine == 183) ? "ARM64"
                       : (e_machine == 40) ? "ARM"
                       : (e_machine == 243) ? "RISC-V" : "Unknown";
    out.format_label = std::string(is64 ? "ELF64 (" : "ELF32 (") + arch + ")";
    out.subsystem = (e_type == 3) ? "ELF Shared Object (.so)" : "ELF Binary";

    const uint64_t shoff = is64 ? rd_u64(buf, 40) : static_cast<uint64_t>(rd_u32(buf, 32));
    const uint16_t shentsize = rd_u16(buf, is64 ? 58 : 46);
    const uint16_t shnum = rd_u16(buf, is64 ? 60 : 48);

    std::vector<ElfSec> secs;
    if (shoff > 0 && shentsize >= (is64 ? 64 : 40)) {
        secs.reserve(shnum);
        for (uint16_t i = 0; i < shnum; ++i) {
            const uint64_t off = shoff + static_cast<uint64_t>(i) * shentsize;
            if (off + shentsize > buf.size()) break;
            ElfSec s{};
            s.type = rd_u32(buf, static_cast<size_t>(off + 4));
            if (is64) {
                s.offset = rd_u64(buf, static_cast<size_t>(off + 24));
                s.size = rd_u64(buf, static_cast<size_t>(off + 32));
                s.link = rd_u32(buf, static_cast<size_t>(off + 40));
                s.entsize = rd_u64(buf, static_cast<size_t>(off + 56));
            } else {
                s.offset = rd_u32(buf, static_cast<size_t>(off + 16));
                s.size = rd_u32(buf, static_cast<size_t>(off + 20));
                s.link = rd_u32(buf, static_cast<size_t>(off + 24));
                s.entsize = rd_u32(buf, static_cast<size_t>(off + 36));
            }
            secs.push_back(s);
        }
    }

    constexpr uint32_t SHT_DYNAMIC     = 6;
    constexpr uint32_t SHT_DYNSYM      = 11;
    constexpr uint32_t SHT_GNU_VERNEED = 0x6FFFFFFEu;
    constexpr uint32_t SHT_GNU_VERSYM  = 0x6FFFFFFFu;

    int dyn_idx = -1, dynsym_idx = -1, verneed_idx = -1, versym_idx = -1;
    for (int i = 0; i < static_cast<int>(secs.size()); ++i) {
        if (secs[i].type == SHT_DYNAMIC)     dyn_idx = i;
        else if (secs[i].type == SHT_DYNSYM) dynsym_idx = i;
        else if (secs[i].type == SHT_GNU_VERNEED) verneed_idx = i;
        else if (secs[i].type == SHT_GNU_VERSYM)  versym_idx = i;
    }

    auto read_strtab = [&](uint32_t str_sec_idx, uint64_t str_off) -> std::string {
        if (str_sec_idx >= secs.size()) return {};
        const auto& st = secs[str_sec_idx];
        if (str_off >= st.size || st.offset + str_off >= buf.size()) return {};
        return rd_cstr(buf, static_cast<size_t>(st.offset + str_off), 256);
    };

    // 1. Parse DT_NEEDED, DT_SONAME, DT_RPATH, DT_RUNPATH from SHT_DYNAMIC
    std::unordered_map<std::string, size_t> lib_index;
    auto ensure_lib = [&](const std::string& name) -> size_t {
        auto it = lib_index.find(name);
        if (it != lib_index.end()) return it->second;
        const size_t idx = out.imports.size();
        lib_index.emplace(name, idx);
        out.imports.push_back(ImportedLibrary{name, false, {}});
        return idx;
    };

    if (dyn_idx >= 0) {
        const auto& ds = secs[dyn_idx];
        const size_t step = is64 ? 16 : 8;
        for (uint64_t pos = 0; pos + step <= ds.size && ds.offset + pos + step <= buf.size(); pos += step) {
            const size_t cur = static_cast<size_t>(ds.offset + pos);
            const uint64_t tag = is64 ? rd_u64(buf, cur) : static_cast<uint64_t>(rd_u32(buf, cur));
            const uint64_t val = is64 ? rd_u64(buf, cur + 8) : static_cast<uint64_t>(rd_u32(buf, cur + 4));
            if (tag == 0) break; // DT_NULL
            if (tag == 1) { // DT_NEEDED
                const std::string needed = read_strtab(ds.link, val);
                if (!needed.empty()) (void)ensure_lib(needed);
            } else if (tag == 14) { // DT_SONAME
                out.soname = read_strtab(ds.link, val);
            } else if (tag == 15 || tag == 29) { // DT_RPATH / DT_RUNPATH
                const std::string rp = read_strtab(ds.link, val);
                if (!rp.empty()) out.runpath = rp;
            }
        }
    }

    // 2. Parse GNU VERNEED (maps ver_idx -> (library_name, version_name))
    std::unordered_map<uint16_t, std::pair<std::string, std::string>> ver_map;
    if (verneed_idx >= 0) {
        const auto& vn = secs[verneed_idx];
        uint64_t off = 0;
        for (int guard = 0; guard < 512 && off + 16 <= vn.size && vn.offset + off + 16 <= buf.size(); ++guard) {
            const size_t base = static_cast<size_t>(vn.offset + off);
            const uint16_t cnt = rd_u16(buf, base + 2);
            const uint32_t file_off = rd_u32(buf, base + 4);
            const uint32_t aux_off = rd_u32(buf, base + 8);
            const uint32_t next_off = rd_u32(buf, base + 12);
            const std::string lib_name = read_strtab(vn.link, file_off);
            uint64_t aoff = off + aux_off;
            for (uint16_t ai = 0; ai < cnt && aoff + 16 <= vn.size && vn.offset + aoff + 16 <= buf.size(); ++ai) {
                const size_t ab = static_cast<size_t>(vn.offset + aoff);
                const uint16_t other = rd_u16(buf, ab + 6) & 0x7FFFu;
                const uint32_t vname_off = rd_u32(buf, ab + 8);
                const uint32_t anext = rd_u32(buf, ab + 12);
                const std::string vname = read_strtab(vn.link, vname_off);
                if (other >= 2 && !lib_name.empty()) {
                    ver_map[other] = {lib_name, vname};
                }
                if (anext == 0) break;
                aoff += anext;
            }
            if (next_off == 0) break;
            off += next_off;
        }
    }

    // 3. Parse SHT_DYNSYM (imported UND functions + defined exported functions)
    if (dynsym_idx >= 0) {
        const auto& syms = secs[dynsym_idx];
        const size_t step = is64 ? 24 : 16;
        const size_t count = static_cast<size_t>(syms.size / step);
        std::vector<ImportedSymbol> unmapped_imports;

        for (size_t i = 1; i < count && i < 32768; ++i) {
            const size_t so = static_cast<size_t>(syms.offset + static_cast<uint64_t>(i) * step);
            if (so + step > buf.size()) break;
            const uint32_t st_name = rd_u32(buf, so);
            const uint8_t st_info = is64 ? buf[so + 4] : buf[so + 12];
            const uint16_t st_shndx = is64 ? rd_u16(buf, so + 6) : rd_u16(buf, so + 14);
            const uint8_t bind = st_info >> 4;
            const std::string name = read_strtab(syms.link, st_name);
            if (name.empty()) continue;

            if (st_shndx == 0) { // SHN_UNDEF -> imported symbol
                ImportedSymbol imp{};
                imp.name = name;
                std::string owner_lib;
                if (versym_idx >= 0) {
                    const auto& vs = secs[versym_idx];
                    const uint64_t voff = static_cast<uint64_t>(i) * 2;
                    if (voff + 2 <= vs.size && vs.offset + voff + 2 <= buf.size()) {
                        const uint16_t vid = rd_u16(buf, static_cast<size_t>(vs.offset + voff)) & 0x7FFFu;
                        if (auto vit = ver_map.find(vid); vit != ver_map.end()) {
                            owner_lib = vit->second.first;
                            imp.version = vit->second.second;
                        }
                    }
                }
                if (!owner_lib.empty()) {
                    const size_t li = ensure_lib(owner_lib);
                    out.imports[li].functions.push_back(std::move(imp));
                } else {
                    unmapped_imports.push_back(std::move(imp));
                }
            } else if (bind == 1 || bind == 2) { // STB_GLOBAL / STB_WEAK -> exported
                out.exports.push_back(ExportedSymbol{name, static_cast<uint32_t>(i)});
            }
        }

        if (!unmapped_imports.empty()) {
            const size_t li = ensure_lib("未绑定版本动态符号 (.dynsym)");
            out.imports[li].functions = std::move(unmapped_imports);
        }
    }

    out.ok = true;
    return true;
}

} // namespace

BinaryDepsInfo inspect_binary_dependencies(const std::filesystem::path& path,
                                           std::string target_label) {
    BinaryDepsInfo out{};
    out.path = path;
    out.filename = edk::pkg::path_to_utf8(path.filename());
    out.target_label = target_label.empty() ? out.filename : std::move(target_label);

    std::vector<uint8_t> buf;
    if (!read_file_bytes(path, buf, out.error)) {
        return out;
    }
    out.file_bytes = buf.size();

    if (buf.size() >= 2 && buf[0] == 'M' && buf[1] == 'Z') {
        if (!parse_pe(buf, out) && out.error.empty()) {
            out.error = "PE 头结构无效";
        }
        return out;
    }
    if (buf.size() >= 4 && buf[0] == 0x7F && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F') {
        if (!parse_elf(buf, out) && out.error.empty()) {
            out.error = "ELF 头结构无效";
        }
        return out;
    }
    out.error = "非 PE 或 ELF 二进制格式";
    return out;
}

} // namespace libview
