#include "figures_internal.hpp"

#include <climits>
#include <cstring>
#include <unordered_set>

namespace support_components {

namespace detail {

namespace {

Operation* references(const void* record) {
    Operation* list{};
    if (record) std::memcpy(&list, record, sizeof(list));
    return list;
}

void store_references(void* record, Operation* list) {
    if (!record) return;
    std::memset(record, 0, record_size);
    std::memcpy(record, &list, sizeof(list));
}

void return_references(abi::mdata_inf& result, References list, std::shared_ptr<FigureWindow> window = {}) {
    auto storage = std::make_unique<Operation>(Operation{window, std::move(list)});
    if (auto* record = edk::host::alloc(record_size)) {
        store_references(record, storage.release());
        result.m_pCompoundData = record;
    }
}

References get_references(Shapes& shapes, const Arguments& args) {
    References found;
    const auto add = [&](int i) {
        if (i >= 0 && static_cast<std::size_t>(i) < shapes.size()) found.emplace_back(shapes[i]);
    };
    if (args.has(1) && (args.data[1].m_dtDataType & abi::dt_is_ary)) {
        if (const auto* array = static_cast<const int*>(args.data[1].m_pAryData);
            array && array[0] > 0 && array[0] <= 32) {
            std::size_t total = 1;
            for (int i = 1; i <= array[0]; ++i) {
                if (array[i] <= 0 || total > INT_MAX / static_cast<std::size_t>(array[i])) return found;
                total *= static_cast<std::size_t>(array[i]);
            }
            const auto* indexes = array + 1 + array[0];
            for (std::size_t i = 0; i < total; ++i) add(indexes[i]);
        }
    } else if (const int index = args.integer(1); index == -1) {
        found.assign(shapes.begin(), shapes.end());
    } else {
        add(index);
    }
    return found;
}

void return_indexes(abi::mdata_inf& result, const Shapes& shapes, bool selected) {
    std::vector<int> values{1, 0};
    for (std::size_t i = 0; i < shapes.size(); ++i) {
        if (!selected || shapes[i]->selected) values.push_back(static_cast<int>(i));
    }
    values[1] = static_cast<int>(values.size() - 2);
    const auto size = values.size() * sizeof(int);
    if (auto data = edk::host::alloc(size)) {
        std::memcpy(data, values.data(), size);
        result.m_pAryData = data;
    }
}

void window_command(int command, FigureWindow& window, abi::mdata_inf& result, const Arguments& args) {
    auto& current = window.num(doc_index);
    switch (command) {
    case 20: {
        int position = args.integer(2, -1);
        if (position < 0 || std::cmp_greater(position, window.documents.size()))
            position = static_cast<int>(window.documents.size());
        auto name = std::string(args.text(1));
        if (name.empty()) name = edk::os::from_wide(L"文档 " + std::to_wstring(window.documents.size() + 1));
        window.documents.insert(window.documents.begin() + position, {std::move(name), {}});
        if (position <= current) ++current;
        result.m_int = position;
        break;
    }
    case 22: {
        const int position = args.integer(1);
        if (position < 0 || std::cmp_greater_equal(position, window.documents.size())) return;
        window.reset_interaction();
        for (auto& shape : window.documents[position].shapes) shape->deleted = true;
        window.documents.erase(window.documents.begin() + position);
        if (position == current) current = -1;
        else if (position < current) --current;
        window.apply(doc_index);
        result.m_bool = TRUE;
        break;
    }
    case 25:
        window.compact();
        return_references(result, get_references(window.shapes(), args),
                          std::dynamic_pointer_cast<FigureWindow>(native::find(window.window)));
        return;
    case 26: {
        const int type = std::max(0, args.integer(1, 3));
        result.m_int = -1;
        if (!window.document()) return;
        auto shape = std::make_shared<Shape>();
        shape->type = type;
        shape->window = window.window;
        window.compact();
        auto& shapes = window.shapes();
        shapes.push_back(std::move(shape));
        result.m_int = static_cast<int>(shapes.size() - 1);
        break;
    }
    case 27: case 28: {
        RECT area{};
        GetClientRect(window.window, &area);
        const bool vertical = command == 28;
        const int extent = vertical ? area.bottom : area.right;
        result.m_int = window.document() ? window.mapping.to_units(extent, vertical) : extent;
        return;
    }
    case 29: case 30:
        window.compact();
        return_indexes(result, window.shapes(), command == 30);
        return;
    case 39: break;
    default: return;
    }
    window.update();
}

void align_shape(RECT& bounds, const RECT& anchor, int direction) {
    switch (direction) {
    case 1: OffsetRect(&bounds, 0, anchor.top - bounds.top); break;
    case 2: OffsetRect(&bounds, 0, anchor.bottom - bounds.bottom); break;
    case 3: OffsetRect(&bounds, anchor.left - bounds.left, 0); break;
    case 4: OffsetRect(&bounds, anchor.right - bounds.right, 0); break;
    case 5: bounds.right = bounds.left + (anchor.right - anchor.left); break;
    case 6: bounds.bottom = bounds.top + (anchor.bottom - anchor.top); break;
    }
}

void nudge_shape(RECT& bounds, SIZE step, int direction) {
    switch (direction) {
    case 1: OffsetRect(&bounds, 0, -step.cy); break;
    case 2: OffsetRect(&bounds, 0, step.cy); break;
    case 3: OffsetRect(&bounds, -step.cx, 0); break;
    case 4: OffsetRect(&bounds, step.cx, 0); break;
    case 5: bounds.bottom = std::max(bounds.top + 1, bounds.bottom - step.cy); break;
    case 6: bounds.bottom += step.cy; break;
    case 7: bounds.right = std::max(bounds.left + 1, bounds.right - step.cx); break;
    case 8: bounds.right += step.cx; break;
    }
}

Shapes live_shapes(const References& refs) {
    Shapes shapes;
    std::unordered_set<const Shape*> seen;
    for (const auto& ref : refs) {
        auto shape = ref.lock();
        if (shape && !shape->deleted && seen.insert(shape.get()).second)
            shapes.push_back(std::move(shape));
    }
    return shapes;
}

void edit_shapes(int command, const References& refs, int direction) {
    const auto shapes = live_shapes(refs);
    if (shapes.empty()) return;

    const auto window = shapes.front()->window;
    const auto canvas = std::dynamic_pointer_cast<FigureWindow>(native::find(window));
    switch (command) {
    case 111: {
        if (!canvas || (direction != 1 && direction != 2)) return;
        auto* document = canvas->document_shapes(shapes.front());
        if (!document) return;
        // Preserve the relative order of the moved shapes and of the others.
        const bool to_top = direction == 1;
        std::unordered_set<const Shape*> affected;
        for (const auto& shape : shapes) affected.insert(shape.get());
        std::stable_partition(document->begin(), document->end(), [&](const ShapePtr& shape) {
            return affected.contains(shape.get()) != to_top;
        });
        break;
    }
    case 112: {
        if (shapes.size() < 2 || direction < 1 || direction > 6) return;
        const RECT anchor = shapes.back()->bounds;
        for (const auto& shape : shapes | std::views::take(shapes.size() - 1)) {
            if (!shape->locked) align_shape(shape->bounds, anchor, direction);
        }
        break;
    }
    case 113: {
        if (direction < 1 || direction > 8) return;
        const SIZE step = canvas ? SIZE{std::max(1L, canvas->mapping.to_units(1)),
                                        std::max(1L, canvas->mapping.to_units(1, true))} : SIZE{1, 1};
        for (const auto& shape : shapes) nudge_shape(shape->bounds, step, direction);
        break;
    }
    case 114:
        if (direction != 1 && direction != 2) return;
        for (const auto& shape : shapes) {
            auto& flipped = direction == 1 ? shape->flip_horizontal : shape->flip_vertical;
            flipped = !flipped;
        }
        break;
    }
    InvalidateRect(window, nullptr, FALSE);
}

std::string clipboard_text(std::wstring_view text) {
    return edk::text::u16_to_u8(edk::os::os_string_to_u16(text));
}

std::wstring clipboard_wide(std::string_view text) {
    return edk::os::u16_to_os_string(edk::text::u8_to_u16(text));
}

constexpr auto clipboard_format = L"EasyToolchain.Figures.Shapes.1";
constexpr std::uint32_t clipboard_version = 1;
constexpr std::size_t clipboard_size_limit = 64 * 1024 * 1024;

void store_rect(edk::archive_writer& out, RECT rect) {
    for (const auto edge : {rect.left, rect.top, rect.right, rect.bottom})
        out << static_cast<std::int32_t>(edge);
}

void load_rect(edk::archive_reader& in, RECT& rect) {
    for (auto* edge : {&rect.left, &rect.top, &rect.right, &rect.bottom}) {
        std::int32_t coordinate{};
        in >> coordinate;
        if (coordinate < -100000000 || coordinate > 100000000)
            throw edk::archive_error("Figures rectangle out of range");
        *edge = coordinate;
    }
}

void store_shape(edk::archive_writer& out, const Shape& s, int depth = 0) {
    if (depth > 32) throw edk::archive_error("Figures group nesting too deep");
    store_rect(out, s.bounds);
    store_rect(out, s.original_group_bounds);
    out << s.type << s.fill_type << s.fill_pattern << s.image_placement << s.fill << s.fill_back
        << s.line_type << s.line << s.line_width << s.horizontal << s.vertical
        << clipboard_text(s.font_face) << s.font_points << s.text_color
        << s.bold << s.italic << s.underline << s.strike
        << s.shadow_direction << s.shadow_color << s.shadow_width
        << s.angle << clipboard_text(edk::os::to_wide(s.document_link))
        << clipboard_text(edk::os::to_wide(s.text)) << s.locked << s.flip_horizontal << s.flip_vertical;
    const auto* path = reinterpret_cast<const abi::byte_t*>(s.outline.data());
    out << edk::bytes_view(path, s.outline.size() * sizeof(std::uint16_t)) << s.image_data;
    const auto live = std::ranges::count_if(s.children, [](const auto& child) { return !child->deleted; });
    out << static_cast<std::uint32_t>(live);
    for (const auto& child : s.children)
        if (!child->deleted) store_shape(out, *child, depth + 1);
}

ShapePtr load_shape(edk::archive_reader& in, HWND owner, int depth = 0) {
    if (depth > 32) throw edk::archive_error("Figures group nesting too deep");
    auto shape = std::make_shared<Shape>();
    auto& s = *shape;
    std::string face, link, text;
    edk::bytes path, data;
    std::uint32_t count{};
    load_rect(in, s.bounds);
    load_rect(in, s.original_group_bounds);
    in >> s.type >> s.fill_type >> s.fill_pattern >> s.image_placement >> s.fill >> s.fill_back
       >> s.line_type >> s.line >> s.line_width >> s.horizontal >> s.vertical
       >> face >> s.font_points >> s.text_color >> s.bold >> s.italic >> s.underline >> s.strike
       >> s.shadow_direction >> s.shadow_color >> s.shadow_width >> s.angle >> link >> text
       >> s.locked >> s.flip_horizontal >> s.flip_vertical >> path >> data >> count;
    if (s.type < 0 || s.fill_type < 0 || s.fill_type > 4 || s.line_type < 0 || s.line_type > 6 ||
        s.image_placement < 0 || s.image_placement > 12 || s.shadow_direction < 0 ||
        s.shadow_direction > 8 || count > 10000 || count > in.remaining() / 32)
        throw edk::archive_error("invalid Figures clipboard record");
    s.shadow_width = bounded(s.shadow_width);
    s.line_width = std::clamp(s.line_width, 0, 100);
    if (!path.empty() && !figure_paths::decode(path, s.outline))
        throw edk::archive_error("invalid Figures drawing data");
    if (!data.empty()) set_picture(s, data);
    s.font_face = clipboard_wide(face).substr(0, LF_FACESIZE - 1);
    s.document_link = edk::os::from_wide(clipboard_wide(link));
    s.text = edk::os::from_wide(clipboard_wide(text));
    s.window = owner;
    s.children.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) s.children.push_back(load_shape(in, owner, depth + 1));
    return shape;
}

bool copy_shapes(HWND owner, const Shapes& shapes) {
    if (shapes.empty() || shapes.size() > 10000) return false;
    const UINT format = RegisterClipboardFormatW(clipboard_format);
    if (!format) return false;
    edk::bytes data;
    edk::archive_writer writer(data);
    writer << clipboard_version << static_cast<std::uint32_t>(shapes.size());
    for (const auto& shape : shapes) {
        store_shape(writer, *shape);
        if (data.size() > clipboard_size_limit) return false;
    }
    const auto handle = GlobalAlloc(GMEM_MOVEABLE, data.size());
    if (!handle) return false;
    auto* memory = GlobalLock(handle);
    if (!memory) { GlobalFree(handle); return false; }
    std::memcpy(memory, data.data(), data.size());
    GlobalUnlock(handle);
    bool copied = false;
    if (OpenClipboard(owner)) {
        copied = EmptyClipboard() && SetClipboardData(format, handle);
        CloseClipboard();
    }
    if (!copied) GlobalFree(handle);
    return copied;
}

Shapes paste_shapes(HWND owner) {
    const UINT format = RegisterClipboardFormatW(clipboard_format);
    if (!format || !OpenClipboard(owner)) return {};
    edk::bytes data;
    try {
        if (const auto handle = GetClipboardData(format)) {
            const auto size = GlobalSize(handle);
            if (size && size <= clipboard_size_limit) {
                data.resize(size);
                if (const auto memory = GlobalLock(handle)) {
                    std::memcpy(data.mutable_data(), memory, size);
                    GlobalUnlock(handle);
                } else data.clear();
            }
        }
    } catch (...) {
        CloseClipboard();
        throw;
    }
    CloseClipboard();
    if (data.empty()) return {};
    edk::archive_reader reader(data);
    std::uint32_t version{}, count{};
    reader >> version >> count;
    if (version != clipboard_version || count > 10000 || count > reader.remaining() / 32) return {};
    Shapes pasted;
    pasted.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) pasted.push_back(load_shape(reader, owner));
    return pasted;
}

void ungroup_shape(const Shape& group, Shapes& result) {
    const auto transform = shape_transform(group.bounds, group.angle, group.flip_horizontal, group.flip_vertical);
    for (auto& child : group.children) {
        if (child->deleted) continue;
        RECT bounds = child_rectangle(group, group.bounds, child->bounds);
        const POINT center{(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
        const POINT moved = transform_point(center, transform);
        OffsetRect(&bounds, moved.x - center.x, moved.y - center.y);
        child->bounds = bounds;
        const int child_angle = child->angle % 3600;
        child->angle = (group.angle % 3600 + ((group.flip_horizontal != group.flip_vertical) ? -child_angle : child_angle)) % 3600;
        child->flip_horizontal ^= group.flip_horizontal;
        child->flip_vertical ^= group.flip_vertical;
        child->selected = false;
        result.push_back(child);
    }
}

void document_edit(int command, const Operation& op) {
    const auto canvas = op.window.lock();
    if (!canvas) return;
    if (command == 106) {
        if (auto* active = canvas->document()) {
            auto pasted = paste_shapes(canvas->window);
            active->shapes.insert(active->shapes.end(), pasted.begin(), pasted.end());
            canvas->update();
        }
        return;
    }
    auto shapes = live_shapes(op.shapes);
    if (command == 115) {
        if (!shapes.empty()) canvas->jump(shapes.front()->document_link);
        return;
    }

    if (!canvas->document()) return;
    std::erase_if(shapes, [&](const auto& shape) { return canvas->index(shape) < 0; });
    auto& document = canvas->shapes();
    if (shapes.empty()) return;
    if (command == 105 || command == 108) {
        if (copy_shapes(canvas->window, shapes) && command == 108) {
            for (const auto& shape : shapes) shape->deleted = true;
            canvas->compact();
            canvas->update();
        }
        return;
    }
    std::unordered_set<const Shape*> selected;
    for (const auto& shape : shapes) selected.insert(shape.get());
    if (command == 116) {
        auto group = std::make_shared<Shape>();
        group->type = 0;
        group->window = canvas->window;
        group->bounds = shapes.front()->bounds;
        group->children.reserve(shapes.size());
        for (const auto& shape : document) {
            if (!selected.contains(shape.get())) continue;
            group->children.push_back(shape);
            RECT next{};
            UnionRect(&next, &group->bounds, &shape->bounds);
            group->bounds = next;
        }
        group->original_group_bounds = group->bounds;
        document.reserve(document.size() + 1);
        for (const auto& child : group->children) child->selected = false;
        std::erase_if(document, [&](const auto& shape) { return selected.contains(shape.get()); });
        document.push_back(std::move(group));
    } else if (command == 117) {
        std::size_t count = document.size();
        for (const auto& shape : shapes) count += shape->children.size();
        Shapes result;
        result.reserve(count);
        for (const auto& shape : document) {
            if (selected.contains(shape.get()) && !shape->children.empty()) {
                ungroup_shape(*shape, result);
                shape->deleted = true;
            } else {
                result.push_back(shape);
            }
        }
        document.swap(result);
    }
    canvas->update();
}

void shape_command(int command, Shape& s, abi::mdata_inf& result, const Arguments& args) {
    const auto canvas = (command == 67 || command == 68)
        ? std::dynamic_pointer_cast<FigureWindow>(native::find(s.window)) : nullptr;
    switch (command) {
    case 64: case 102: break;
    case 65: {
        const LONG width = s.bounds.right - s.bounds.left, height = s.bounds.bottom - s.bounds.top;
        s.bounds.left = bounded(args.integer(1, s.bounds.left));
        s.bounds.top = bounded(args.integer(2, s.bounds.top));
        s.bounds.right = s.bounds.left + bounded(args.integer(3, width));
        s.bounds.bottom = s.bounds.top + bounded(args.integer(4, height));
        result.m_bool = TRUE;
        break;
    }
    case 67: {
        if (!canvas) return;
        RECT pixels = canvas->screen(s.bounds);
        if (args.has(1)) pixels.left = bounded(args.integer(1));
        if (args.has(2)) pixels.top = bounded(args.integer(2));
        if (args.has(3)) pixels.right = pixels.left + bounded(args.integer(3));
        if (args.has(4)) pixels.bottom = pixels.top + bounded(args.integer(4));
        const auto& map = canvas->mapping;
        s.bounds = {map.to_units(pixels.left), map.to_units(pixels.top, true),
                    map.to_units(pixels.right), map.to_units(pixels.bottom, true)};
        result.m_bool = TRUE;
        break;
    }
    case 66: case 68: {
        if (command == 68 && !canvas) return;
        const RECT b = canvas ? canvas->screen(s.bounds) : s.bounds;
        args.output(1, b.left);
        args.output(2, b.top);
        args.output(3, b.right - b.left);
        args.output(4, b.bottom - b.top);
        result.m_bool = TRUE;
        return;
    }
    case 69:
        s.line_type = std::clamp(args.integer(1, s.line_type), 0, 6);
        s.line = static_cast<COLORREF>(args.integer(2, static_cast<int>(s.line)));
        s.line_width = std::clamp(args.integer(3, s.line_width), 0, 100);
        result.m_bool = TRUE;
        break;
    case 70:
        args.output(1, s.line_type);
        args.output(2, static_cast<int>(s.line));
        args.output(3, s.line_width);
        result.m_bool = TRUE;
        return;
    case 71:
        s.horizontal = std::clamp(args.integer(1, s.horizontal), 0, 3);
        s.vertical = std::clamp(args.integer(2, s.vertical), 0, 3);
        result.m_bool = TRUE;
        break;
    case 72:
        args.output(1, s.horizontal);
        args.output(2, s.vertical);
        result.m_bool = TRUE;
        return;
    case 73:
        s.text = args.text(1);
        result.m_bool = TRUE;
        break;
    case 74: {
        auto* text = static_cast<char*>(edk::host::alloc(s.text.size() + 1));
        if (text) std::memcpy(text, s.text.c_str(), s.text.size() + 1);
        result.m_pText = text;
        return;
    }
    case 75: {
        // The legacy composite-font setter changes height and color. The
        // individual font attributes are controlled by SetFontBase.
        struct FontValue { int angle, bold, italic, strike, underline, points; const char* face; };
        if (args.has(1) && args.data[1].m_pCompoundData)
            s.font_points = static_cast<const FontValue*>(args.data[1].m_pCompoundData)->points;
        s.text_color = static_cast<COLORREF>(args.integer(2, static_cast<int>(s.text_color)));
        result.m_bool = TRUE;
        break;
    }
    case 76:
        if (args.has(1)) s.font_face = edk::os::to_wide(args.text(1)).substr(0, LF_FACESIZE - 1);
        s.font_points = args.integer(2, s.font_points);
        s.text_color = static_cast<COLORREF>(args.integer(3, static_cast<int>(s.text_color)));
        s.bold = args.integer(4, s.bold) != 0;
        s.italic = args.integer(5, s.italic) != 0;
        s.underline = args.integer(6, s.underline) != 0;
        s.strike = args.integer(7, s.strike) != 0;
        result.m_bool = TRUE;
        break;
    case 77:
        if (args.has(1) && args.data[1].m_ppText) {
            auto* name = edk::host::clone_text(edk::os::from_wide(s.font_face));
            if (name) {
                edk::host::free(*args.data[1].m_ppText);
                *args.data[1].m_ppText = name;
            }
        }
        args.output(2, s.font_points);
        args.output(3, static_cast<int>(s.text_color));
        args.output(4, s.bold);
        args.output(5, s.italic);
        args.output(6, s.underline);
        args.output(7, s.strike);
        result.m_bool = TRUE;
        return;
    case 78:
        s.angle = args.integer(1, s.angle);
        result.m_bool = TRUE;
        break;
    case 79:
        args.output(1, s.angle);
        result.m_bool = TRUE;
        return;
    case 80:
        s.shadow_direction = std::clamp(args.integer(1, s.shadow_direction), 0, 8);
        s.shadow_color = static_cast<COLORREF>(args.integer(2, static_cast<int>(s.shadow_color)));
        s.shadow_width = bounded(args.integer(3, s.shadow_width));
        result.m_bool = TRUE;
        break;
    case 81:
        args.output(1, s.shadow_direction);
        args.output(2, static_cast<int>(s.shadow_color));
        args.output(3, s.shadow_width);
        result.m_bool = TRUE;
        return;
    case 82: {
        const int type = args.integer(1, s.fill_type);
        if (type < 0 || type > 4) return;
        s.fill_type = type;
        result.m_bool = TRUE;
        break;
    }
    case 83:
        s.fill_pattern = std::clamp(args.integer(1, s.fill_pattern), 0, 53);
        result.m_bool = TRUE;
        break;
    case 84:
        s.fill = static_cast<COLORREF>(args.integer(1, static_cast<int>(s.fill)));
        s.fill_back = static_cast<COLORREF>(args.integer(2, static_cast<int>(s.fill_back)));
        result.m_bool = TRUE;
        break;
    case 85:
        result.m_bool = assign_picture(s, args);
        break;
    case 86:
        args.output(1, s.fill_type);
        args.output(2, static_cast<int>(s.fill));
        args.output(3, s.fill_pattern);
        args.output(4, static_cast<int>(s.fill_back));
        args.output(5, s.image_placement);
        result.m_bool = TRUE;
        return;
    case 96: {
        const int type = args.integer(1);
        if (!supported(type)) return;
        s.type = type;
        s.outline.clear();
        result.m_bool = TRUE;
        break;
    }
    case 97: result.m_int = s.type; return;
    case 98:
        s.type = 0;
        s.outline.clear();
        result.m_bool = figure_paths::decode(args.bytes(1), s.outline);
        break;
    case 99: {
        const auto path = s.type == 0 ? s.outline : figure_paths::builtin(s.type);
        const auto* bytes = reinterpret_cast<const abi::byte_t*>(path.data());
        auto result_path = edk::bytes_view(bytes, path.size() * sizeof(std::uint16_t));
        result.m_pBin = edk::host::clone_bin(result_path);
        return;
    }
    case 104: result.m_bool = s.selected; return;
    case 107: s.deleted = true; break;
    case 109: s.locked = true; break;
    case 110: s.locked = false; break;
    default: return;
    }
    if (IsWindow(s.window)) InvalidateRect(s.window, nullptr, FALSE);
}

} // namespace

} // namespace detail

void execute(int command, abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept {
    using namespace detail;
    abi::mdata_inf unused{};
    if (!result) result = &unused;
    *result = {};
    const Arguments arguments{args, argc};
    try {
        if (command <= 39) {
            if (command == 20 || command == 26) result->m_int = -1;
            if (auto unit = arguments.unit<FigureWindow>()) window_command(command, *unit, *result, arguments);
            return;
        }
        if (command <= 41) {
            if (auto unit = arguments.unit<Figure>()) {
                if (command == 40) return_references(*result, {unit->shape});
                else InvalidateRect(unit->window, nullptr, FALSE);
            }
            return;
        }
        if (argc < 1 || !args || !args[0].m_pCompoundData) return;
        const auto record = args[0].m_pCompoundData;
        if (command == 60) {
            store_references(record, nullptr);
        } else if (command == 61) {
            const auto src = argc > 1 ? args[1].m_pCompoundData : nullptr;
            if (record == src) return;
            const auto source = references(src);
            // Some hosts first copy the entire record into the destination.
            store_references(record, nullptr);
            if (source) store_references(record, new Operation(*source));
        } else if (command == 62) {
            delete references(record);
            store_references(record, nullptr);
        } else if (const auto list = references(record)) {
            if (command == 105 || command == 106 || command == 108 || (command >= 115 && command <= 117)) {
                document_edit(command, *list);
                return;
            }
            if (command == 103) {
                if (auto canvas = list->window.lock()) {
                    for (auto& shape : canvas->shapes()) shape->selected = false;
                    for (const auto& ref : list->shapes) {
                        if (auto shape = ref.lock(); shape && !shape->deleted && canvas->index(shape) >= 0)
                            shape->selected = true;
                    }
                    canvas->update();
                }
                return;
            }
            if (command >= 111 && command <= 114) {
                edit_shapes(command, list->shapes, arguments.integer(1));
                return;
            }
            const bool getter = command == 66 || command == 68 || command == 70 || command == 72 ||
                                command == 74 || command == 77 || command == 79 || command == 81 ||
                                command == 86 || command == 97 || command == 99 || command == 104;
            for (const auto& ref : list->shapes) {
                auto shape = ref.lock();
                if (!shape || shape->deleted) continue;
                shape_command(command, *shape, *result, arguments);
                if (getter) break;
            }
        }
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    }
}

} // namespace support_components
