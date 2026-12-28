#include "properties.hpp"
#include <variant>

namespace iext::list_view {
namespace {
using P = Properties;
using Number = std::int32_t P::*;
using Blob = edk::bytes P::*;
using Field = std::variant<std::monostate, Number, Blob>;

// 属性面板的次序和文件中字段的次序不同；新增属性严格追加在 EditingText 之后以保持旧 .e/.ec 索引兼容。
constexpr Field panel[] = {
    &P::border, &P::textColor, &P::textBackColor, &P::backColor, &P::font,
    &P::view, &P::align, &P::autoArrange, &P::wrapText, &P::columns, &P::noHeader,
    &P::headerImages, &P::clickableHeader, &P::fullRow, &P::grid, &P::dragColumns,
    &P::images, &P::stateImages, &P::hotTrack, &P::handCursor, &P::underlineCold,
    &P::underlineHot, &P::editable, &P::sort, &P::checkBoxes, &P::flatScroll,
    &P::singleSelect, &P::current, &P::showSelection, &P::items,
    std::monostate{}, // Property::EditingText (index 30, 由 window.cpp::get_property 直接处理)
    &P::dblClickEdit, &P::sortOnClick, &P::alternate, &P::alternateColor,
    &P::alternateColor2, &P::editColumn
};
static_assert(static_cast<int>(Property::EditingText) == 30);
static_assert(std::size(panel) == static_cast<int>(Property::EditColumn) + 1);

constexpr Number archived_numbers[] = {
    &P::border, &P::textColor, &P::textBackColor, &P::backColor, &P::view, &P::align,
    &P::autoArrange, &P::wrapText, &P::noHeader, &P::clickableHeader, &P::fullRow,
    &P::grid, &P::dragColumns, &P::hotTrack, &P::handCursor, &P::underlineHot,
    &P::underlineCold, &P::editable, &P::sort, &P::checkBoxes, &P::flatScroll,
    &P::singleSelect, &P::current, &P::showSelection
};
constexpr Blob archived_blobs[] = {
    &P::font, &P::headerImages, &P::images, &P::columns, &P::stateImages, &P::items
};
// 版本 2 在末尾追加了表头点击排序、隔行变色、隔行背景色三个字段；
// 版本 3 再追加第二隔行背景色和双击可编辑。
constexpr Number archived_numbers_v2[] = {&P::sortOnClick, &P::alternate, &P::alternateColor};
constexpr Number archived_numbers_v3[] = {&P::alternateColor2, &P::dblClickEdit};
constexpr std::uint32_t archive_version = 3;

std::string take_string(edk::bytes_view& input) {
    const auto end = std::find(input.begin(), input.end(), 0);
    if (end == input.end()) throw edk::archive_error("超级列表框属性文本缺少结束符");
    const auto size = static_cast<std::size_t>(end - input.begin());
    std::string text(reinterpret_cast<const char*>(input.data()), size);
    input = input.subspan(size + 1);
    return text;
}

bool is_strict_utf8_lv(std::string_view raw) {
    if (raw.empty()) return true;
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(), static_cast<int>(raw.size()), nullptr, 0) > 0;
}

std::string gbk_to_utf8_lv(std::string_view raw) {
    if (raw.empty()) return {};
    int wlen = MultiByteToWideChar(936, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
    if (wlen <= 0) return std::string(raw);
    std::wstring wide(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(936, 0, raw.data(), static_cast<int>(raw.size()), wide.data(), wlen);
    return edk::os::from_wide(wide);
}

void normalize_lv_batch(std::vector<std::string*>& texts) {
    bool use_gbk = false;
    bool has_3plus_utf8 = false;
    bool has_ambiguous_2byte_gbk = false;
    for (const std::string* p : texts) {
        if (!p || p->empty()) continue;
        const std::string_view s = *p;
        bool has_non_ascii = false;
        for (unsigned char c : s) {
            if (c >= 0x80) { has_non_ascii = true; break; }
        }
        if (!has_non_ascii) continue;
        if (!is_strict_utf8_lv(s)) { use_gbk = true; break; }
        for (size_t i = 0; i < s.size();) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < 0x80) ++i;
            else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
                const unsigned char c2 = static_cast<unsigned char>(s[i + 1]);
                if (c >= 0xC2 && c <= 0xDF && c2 >= 0xA1 && c2 <= 0xBF) has_ambiguous_2byte_gbk = true;
                i += 2;
            } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) { has_3plus_utf8 = true; i += 3; }
            else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) { has_3plus_utf8 = true; i += 4; }
            else { use_gbk = true; break; }
        }
        if (use_gbk) break;
    }
    if (!use_gbk) use_gbk = (!has_3plus_utf8 && has_ambiguous_2byte_gbk);
    if (use_gbk) {
        for (std::string* p : texts) {
            if (p && !p->empty()) *p = gbk_to_utf8_lv(*p);
        }
    }
}

template<class Record, class Decode>
std::vector<Record> read_records(const edk::bytes& data, Decode decode, bool normalize = true) {
    edk::bytes_view input{data.data(), data.size()};
    std::vector<Record> records;
    while (!input.empty()) {
        Record row{};
        edk::archive_reader header(input);
        decode(header, row);
        input = input.last(header.remaining());
        row.title = take_string(input);
        if constexpr (std::is_same_v<Record, Item>) row.tip = take_string(input);
        records.push_back(std::move(row));
    }
    if (normalize && !records.empty()) {
        std::vector<std::string*> texts;
        texts.reserve(records.size() * 2);
        for (auto& r : records) {
            texts.push_back(&r.title);
            if constexpr (std::is_same_v<Record, Item>) texts.push_back(&r.tip);
        }
        normalize_lv_batch(texts);
    }
    return records;
}
} // namespace

std::vector<Column> read_columns(const edk::bytes& data) {
    return read_records<Column>(data, [](auto& in, Column& c) {
        in >> c.imageOnRight >> c.image >> c.alignment >> c.width;
    });
}

std::vector<Item> read_items(const edk::bytes& data) {
    return read_records<Item>(data, [](auto& in, Item& i) {
        in >> i.subItem >> i.image >> i.stateImage >> i.indent >> i.data;
    });
}

Properties Properties::load(abi::byte_t* data, int size) {
    Properties props;
    if (size == 0) return props;
    if (size < 0 || !data) throw edk::archive_error("超级列表框属性长度无效");
    edk::archive_reader in(edk::bytes_view(data, static_cast<std::size_t>(size)));
    std::uint32_t version;
    in >> version;
    if (version > archive_version) throw edk::archive_error("超级列表框属性版本不受支持");
    for (auto field : archived_numbers) in >> props.*field;
    for (auto field : archived_blobs) in >> props.*field;
    if (version >= 2) {
        for (auto field : archived_numbers_v2) in >> props.*field;
    }
    if (version >= 3) {
        for (auto field : archived_numbers_v3) in >> props.*field;
    }
    return props;
}

HGLOBAL Properties::save(int* size) const {
    edk::bytes buffer;
    edk::archive_writer out(buffer);
    out << archive_version;
    for (auto field : archived_numbers) out << this->*field;
    for (auto field : archived_blobs) out << this->*field;
    for (auto field : archived_numbers_v2) out << this->*field;
    for (auto field : archived_numbers_v3) out << this->*field;
    if (buffer.size() > INT_MAX) return nullptr;
    auto block = GlobalAlloc(GMEM_MOVEABLE, buffer.size());
    if (!block) return nullptr;
    if (auto dst = GlobalLock(block)) {
        std::memcpy(dst, buffer.data(), buffer.size());
        GlobalUnlock(block);
        if (size) *size = static_cast<int>(buffer.size());
        return block;
    }
    GlobalFree(block);
    return nullptr;
}

void Properties::convert(abi::pfn_cnv_t convert, std::intptr_t param) {
    if (font.size() == sizeof(LOGFONTA)) {
        LOGFONTA lf{};
        std::memcpy(&lf, font.data(), sizeof(lf));
        lf.lfFaceName[LF_FACESIZE - 1] = 0;
        convert(lf.lfFaceName, abi::Raw(abi::LangCnvFlag::FontName), param);
        std::memcpy(&font[0], &lf, sizeof(lf));
    }
    auto write_text = [&](edk::archive_writer& out, std::string& text) {
        convert(text.data(), abi::Raw(abi::LangCnvFlag::None), param);
        const auto end = std::find(text.begin(), text.end(), '\0');
        out.write_raw({reinterpret_cast<const abi::byte_t*>(text.data()), static_cast<size_t>(end - text.begin())});
        out << std::uint8_t{0};
    };
    auto cols = read_records<Column>(columns, [](auto& in, Column& c) {
        in >> c.imageOnRight >> c.image >> c.alignment >> c.width;
    }, false);
    auto rows = read_records<Item>(items, [](auto& in, Item& i) {
        in >> i.subItem >> i.image >> i.stateImage >> i.indent >> i.data;
    }, false);
    columns = {};
    items = {};
    edk::archive_writer col_out(columns), item_out(items);
    for (auto& c : cols) {
        col_out << c.imageOnRight << c.image << c.alignment << c.width;
        write_text(col_out, c.title);
    }
    for (auto& i : rows) {
        item_out << i.subItem << i.image << i.stateImage << i.indent << i.data;
        write_text(item_out, i.title);
        write_text(item_out, i.tip);
    }
}

bool Properties::get(Property index, abi::unit_property_value& value) {
    const auto slot = static_cast<std::size_t>(index);
    if (slot >= std::size(panel) || std::holds_alternative<std::monostate>(panel[slot])) return false;
    if (auto field = std::get_if<Number>(&panel[slot])) {
        value.m_int = this->*(*field);
    } else {
        auto& data = this->*std::get<Blob>(panel[slot]);
        value.m_data = {data.empty() ? nullptr : &data[0], static_cast<int>(data.size())};
    }
    return true;
}

bool Properties::set(Property index, const abi::unit_property_value& value) {
    const auto slot = static_cast<std::size_t>(index);
    if (slot >= std::size(panel) || std::holds_alternative<std::monostate>(panel[slot])) return false;
    if (index == Property::EditColumn) return false;
    if (auto field = std::get_if<Number>(&panel[slot])) {
        int n = value.m_int;
        switch (index) {
        case Property::Border: n = std::clamp(n, 0, 5); break;
        case Property::View: n = std::clamp(n, 0, 3); break;
        case Property::Align: n = std::clamp(n, 0, 1); break;
        case Property::Sort: n = std::clamp(n, 0, 2); break;
        case Property::Current: n = std::max(-1, n); break;
        default: break;
        }
        this->*(*field) = n;
    } else {
        const auto [data, size] = value.m_data;
        if (size < 0 || (size && !data)) return false;
        edk::bytes copy;
        if (size) copy = edk::bytes(data, data + size);
        if (index == Property::Columns) (void)read_columns(copy);
        if (index == Property::Items) (void)read_items(copy);
        this->*std::get<Blob>(panel[slot]) = std::move(copy);
    }
    return true;
}

} // namespace iext::list_view
