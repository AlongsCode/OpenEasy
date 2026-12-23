#include "eva.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <unordered_map>
#include <zlib.h>

namespace eva {
namespace {

constexpr std::size_t max_movie_bytes = 64 * 1024 * 1024;
constexpr unsigned max_count = 20000;

class Reader {
  edk::bytes_view data;

public:
  explicit Reader(edk::bytes_view data) : data(data) {}
  edk::bytes_view take(std::size_t count) {
    if (count > data.size())
      throw edk::archive_error("EVA 数据不完整");
    const auto result = data.first(count);
    data = data.subspan(count);
    return result;
  }
  edk::bytes_view ztext() {
    auto it = std::find(data.begin(), data.end(), 0);
    return take(size_t(it - data.begin()) + 1);
  }
  void skip(std::size_t count) { take(count); }
  template <class T = std::uint32_t> T read() {
    T value{};
    const auto bytes = take(sizeof(value));
    std::memcpy(&value, bytes.data(), sizeof(value));
    return value;
  }
  std::uint32_t count() {
    const auto value = read();
    if (value > max_count)
      throw edk::archive_error("EVA 对象数量超出限制");
    return value;
  }
  Reader block() { return Reader(take(read())); }
  bool empty() const { return data.empty(); }
  void finish() const {
    if (!empty())
      throw edk::archive_error("EVA 数据块长度不一致");
  }
};

struct Color {
  COLORREF rgb{};
  bool solid{};
};

COLORREF rgb(Reader &input) {
  const auto bytes = input.take(4);
  return RGB(bytes[0], bytes[1], bytes[2]);
}

Point point(Reader &input) {
  return {input.read<std::int32_t>(), input.read<std::int32_t>()};
}

std::vector<Color> read_fills(Reader input) {
  const auto count = input.count();
  std::vector<Color> fills;
  fills.reserve(count);
  for (unsigned i = 0; i < count; ++i) {
    const auto type = input.read<std::uint8_t>();
    const auto color = rgb(input);
    input.skip(24);
    const auto stops = input.count();
    input.skip(stops * 16);
    input.skip(28);
    fills.push_back({color, type == 0});
  }
  input.finish();
  return fills;
}

std::uint64_t point_key(Point p) {
  return std::uint64_t(std::uint32_t(p.x)) << 32 | std::uint32_t(p.y);
}

std::vector<Contour> contours(std::vector<Edge> &edges) {
  std::unordered_multimap<std::uint64_t, std::size_t> starts;
  for (std::size_t index = 0; index < edges.size(); ++index)
    starts.emplace(point_key(edges[index].start), index);
  std::vector<Contour> result;
  std::vector<bool> used(edges.size());
  for (std::size_t index = 0; index < edges.size(); ++index) {
    if (used[index])
      continue;
    used[index] = true;
    Contour path{edges[index]};
    while (path.back().end != path.front().start) {
      const auto [first, last] = starts.equal_range(point_key(path.back().end));
      const auto next = std::find_if(
          first, last, [&](const auto &item) { return !used[item.second]; });
      if (next == last)
        break;
      used[next->second] = true;
      path.push_back(edges[next->second]);
    }
    if (path.back().end == path.front().start)
      result.push_back(std::move(path));
  }
  return result;
}

bool valid_transform(const Placement &);

std::string legacy(edk::bytes_view data) {
  auto end = std::find(data.begin(), data.end(), 0);
  int size = int(end - data.begin());
  if (!size)
    return {};
  auto p = reinterpret_cast<const char *>(data.data());
  int n = MultiByteToWideChar(936, 0, p, size, nullptr, 0);
  std::wstring wide(n, 0);
  MultiByteToWideChar(936, 0, p, size, wide.data(), n);
  return edk::os::from_wide(wide);
}
Node definition(Reader &r, Movie &m, int k) {
  Node n;
  n.kind = k;
  n.id = r.read<int>();
  n.name = legacy(r.take(30));
  n.index = int(m.objects[k].size());
  if (n.id > 0 && n.id < 0x7fffffff)
    m.next = std::max(m.next, n.id + 1);
  return n;
}
void bounds(Reader &r, Node &n) {
  n.bounds.left = r.read<int>();
  n.bounds.right = r.read<int>();
  n.bounds.top = r.read<int>();
  n.bounds.bottom = r.read<int>();
  n.width = int((double(n.bounds.right) - n.bounds.left) / 20);
  n.height = int((double(n.bounds.bottom) - n.bounds.top) / 20);
}
int kind(int tag) {
  switch (tag) {
  case 2:
  case 22:
  case 32:
    return 3;
  case 39:
    return 1;
  case 7:
  case 34:
    return 2;
  case 37:
    return 4;
  default:
    return 0;
  }
}
void read_texts(Reader r, Reader fonts, Movie &m) {
  std::unordered_map<int, std::string> faces;
  if (!fonts.empty()) {
    auto count = fonts.count();
    for (unsigned i = 0; i < count; ++i) {
      auto k = fonts.read<int>();
      fonts.skip(4);
      faces[k] = legacy(fonts.take(30));
    }
  }
  if (r.empty())
    return;
  auto count = r.count();
  for (unsigned i = 0; i < count; ++i) {
    auto n = definition(r, m, 4);
    bounds(r, n);
    auto flags = r.read<unsigned short>();
    auto face = r.read<int>();
    n.fontSize = std::clamp(r.read<int>() / 20, 1, 256);
    n.color = rgb(r);
    r.skip(25);
    auto txt = r.ztext();
    n.text = legacy(txt);
    if (faces.contains(face) && !faces[face].empty())
      n.face = faces[face];
    n.readOnly = (flags & 0x1000) != 0;
    n.multiline = (flags & 0x2000) != 0;
    n.wrap = (flags & 0x4000) != 0;
    m.objects[4].push_back(std::move(n));
  }
}
void read_buttons(Reader r, Movie &m) {
  if (r.empty())
    return;
  auto count = r.count();
  for (unsigned i = 0; i < count; ++i) {
    auto n = definition(r, m, 2);
    for (auto &state : n.states) {
      auto size = r.count();
      for (unsigned k = 0; k < size; ++k) {
        Placement p;
        p.kind = kind(r.read<int>());
        p.shape = r.read();
        p.depth = r.read<int>();
        p.a = r.read<float>();
        p.b = r.read<float>();
        p.c = r.read<float>();
        p.d = r.read<float>();
        p.translation = point(r);
        r.skip(40);
        if (p.kind && valid_transform(p))
          state.push_back(p);
      }
    }
    m.objects[2].push_back(std::move(n));
  }
}

std::vector<Shape> read_shapes(Reader input, const std::vector<Color> &colors,
                               Movie &m) {
  const auto count = input.count();
  std::vector<Shape> shapes;
  shapes.reserve(count);
  for (unsigned i = 0; i < count; ++i) {
    auto n = definition(input, m, 3);
    bounds(input, n);
    m.objects[3].push_back(std::move(n));
    const auto edges = input.count();
    Shape shape;
    std::map<std::int32_t, std::vector<Edge>> by_fill;
    for (unsigned index = 0; index < edges; ++index) {
      input.skip(4);
      const auto start = point(input);
      input.skip(4);
      const auto end = point(input);
      input.skip(4);
      const auto control = point(input);
      input.skip(4); // Stroke style.
      const auto left = input.read<std::int32_t>();
      const auto right = input.read<std::int32_t>();
      input.skip(4);
      if (left == right)
        continue;
      const bool curve = control != Point{-1, -1};
      if (left >= 0)
        by_fill[left].push_back({end, start, control, curve});
      if (right >= 0)
        by_fill[right].push_back({start, end, control, curve});
    }
    for (auto &[index, edges_in_fill] : by_fill) {
      if (static_cast<std::size_t>(index) >= colors.size())
        throw edk::archive_error("EVA 填充索引无效");
      if (!colors[index].solid)
        continue;
      shape.fills.push_back({colors[index].rgb, contours(edges_in_fill)});
    }
    shapes.push_back(std::move(shape));
  }
  input.finish();
  return shapes;
}

bool valid_transform(const Placement &item) {
  for (const auto value : {item.a, item.b, item.c, item.d})
    if (!std::isfinite(value) || std::abs(value) > 10000)
      return false;
  return true;
}

Frame read_frame(Reader frame, std::size_t shape_count) {
  Frame items;
  const auto layers = frame.count();
  for (unsigned i = 0; i < layers; ++i) {
    auto layer = frame.block();
    items.depths.push_back(layer.read<int>());
    layer.skip(4);
    const auto elements = layer.count();
    if (items.size() + elements > max_count)
      throw edk::archive_error("EVA 帧包含过多图形");
    for (unsigned j = 0; j < elements; ++j) {
      const auto type = layer.read<std::uint16_t>();
      const auto shape = layer.read();
      layer.skip(30);
      const auto visible = layer.read();
      layer.skip(20);
      Placement item{shape,
                     layer.read<float>(),
                     layer.read<float>(),
                     layer.read<float>(),
                     layer.read<float>(),
                     point(layer)};
      layer.skip(48); // Color transform and optional resource references.
      item.kind = kind(type);
      item.layer = int(i);
      item.depth = items.depths.back();
      item.visible = visible != 0;
      if (!item.kind || !valid_transform(item))
        continue;
      if (item.kind == 3 && item.shape >= shape_count)
        continue;
      items.push_back(item);
    }
    layer.finish();
  }
  frame.finish();
  return items;
}

void read_root(Reader input, Movie &movie) {
  auto control = input.block();
  const auto sprites = control.count();
  bool found = false;
  for (unsigned i = 0; i < sprites; ++i) {
    auto n = definition(control, movie, 1);
    control.skip(1);
    auto sprite = control.block();
    n.speed = sprite.read<int>();
    auto bg = rgb(sprite);
    if (n.speed <= 0 || n.speed > 250)
      n.speed = 24;
    const auto count = sprite.count();
    n.frames.reserve(count);
    for (unsigned frame = 0; frame < count; ++frame)
      n.frames.push_back(read_frame(sprite.block(), movie.shapes.size()));
    if (n.id == -1) {
      if (found)
        throw edk::archive_error("EVA 有多个根精灵");
      found = true;
      movie.frames = std::move(n.frames);
      movie.rate = n.speed;
      movie.background = bg;
      movie.root = std::move(n);
      movie.root.kind = 0;
    } else
      movie.objects[1].push_back(std::move(n));
  }
  control.finish();
  if (!found)
    throw edk::archive_error("EVA 缺少根精灵");
}

} // namespace

Movie decode(edk::bytes_view bytes) {
  Reader header(bytes);
  if (header.read() != 0x20415645 || header.read() > 1)
    throw edk::archive_error("EVA 文件头或版本无效");
  header.skip(8);
  Movie movie;
  movie.left = header.read<std::int32_t>();
  movie.right = header.read<std::int32_t>();
  movie.top = header.read<std::int32_t>();
  movie.bottom = header.read<std::int32_t>();
  if (movie.right <= movie.left || movie.bottom <= movie.top)
    throw edk::archive_error("EVA 画布尺寸无效");
  const auto packed = header.read();
  const auto unpacked = header.read();
  if (!unpacked || unpacked > max_movie_bytes || packed > max_movie_bytes)
    throw edk::archive_error("EVA 数据长度无效");
  const auto encoded = header.take(packed ? packed : unpacked);
  std::vector<abi::byte_t> buffer;
  if (packed) {
    buffer.resize(unpacked);
    uLongf size = unpacked;
    if (uncompress(buffer.data(), &size, encoded.data(), packed) != Z_OK ||
        size != unpacked)
      throw edk::archive_error("EVA 数据解压失败");
  }
  Reader content(packed ? edk::bytes_view(buffer.data(), buffer.size())
                        : encoded);
  content.block(); // Bitmaps.
  const auto colors = read_fills(content.block());
  for (int i = 0; i < 3; ++i)
    content.block();
  auto fonts = content.block();
  movie.shapes = read_shapes(content.block(), colors, movie);
  read_texts(content.block(), fonts, movie);
  read_buttons(content.block(), movie);
  for (int k = 0; k < 3; ++k)
    content.block();
  content.skip(40);
  read_root(content, movie);
  for (auto &frame : movie.frames)
    for (auto &p : frame)
      if (auto *n = movie.get(p.kind, p.shape); n && !n->placed) {
        n->x = p.translation.x / 20;
        n->y = p.translation.y / 20;
        n->depth = p.depth;
        n->placed = true;
        n->visible = p.visible;
      }
  return movie;
}

void draw_shapes(HDC dc, RECT area, const Movie &movie, const Frame &frame) {
  const double sx =
      (area.right - area.left) / (double(movie.right) - movie.left);
  const double sy =
      (area.bottom - area.top) / (double(movie.bottom) - movie.top);
  const auto previous = SetPolyFillMode(dc, WINDING);
  for (const auto &item : frame) {
    const auto transform = [&](double x, double y) -> POINT {
      const double px =
          (item.a * x + item.c * y + item.translation.x - movie.left) * sx;
      const double py =
          (item.b * x + item.d * y + item.translation.y - movie.top) * sy;
      return {std::lround(std::clamp(px, -1048576.0, 1048576.0)) + area.left,
              std::lround(std::clamp(py, -1048576.0, 1048576.0)) + area.top};
    };
    for (const auto &fill : movie.shapes[item.shape].fills) {
      if (fill.contours.empty() || !BeginPath(dc))
        continue;
      for (const auto &path : fill.contours) {
        const auto start =
            transform(path.front().start.x, path.front().start.y);
        MoveToEx(dc, start.x, start.y, nullptr);
        for (const auto &edge : path) {
          const auto end = transform(edge.end.x, edge.end.y);
          if (edge.curve) {
            const POINT cubic[]{
                transform((edge.start.x + 2.0 * edge.control.x) / 3,
                          (edge.start.y + 2.0 * edge.control.y) / 3),
                transform((edge.end.x + 2.0 * edge.control.x) / 3,
                          (edge.end.y + 2.0 * edge.control.y) / 3),
                end};
            PolyBezierTo(dc, cubic, 3);
          } else
            LineTo(dc, end.x, end.y);
        }
        CloseFigure(dc);
      }
      if (!EndPath(dc)) {
        AbortPath(dc);
        continue;
      }
      const auto brush = CreateSolidBrush(fill.color);
      if (!brush) {
        AbortPath(dc);
        continue;
      }
      const auto old = SelectObject(dc, brush);
      FillPath(dc);
      SelectObject(dc, old);
      DeleteObject(brush);
    }
  }
  if (previous)
    SetPolyFillMode(dc, previous);
}

Placement combine(const Placement &u, Placement p) {
  double x = p.translation.x, y = p.translation.y;
  auto old = p;
  p.translation.x =
      int(std::clamp(u.a * x + u.c * y + u.translation.x, -1e8, 1e8));
  p.translation.y =
      int(std::clamp(u.b * x + u.d * y + u.translation.y, -1e8, 1e8));
  p.a = u.a * old.a + u.c * old.b;
  p.b = u.b * old.a + u.d * old.b;
  p.c = u.a * old.c + u.c * old.d;
  p.d = u.b * old.c + u.d * old.d;
  return p;
}
void paint(HDC dc, RECT area, Movie &m, const Frame &frame) {
  if (!m.root.visible)
    return;
  double sx = (area.right - area.left) / (double(m.right) - m.left),
         sy = (area.bottom - area.top) / (double(m.bottom) - m.top);
  m.order.clear();
  int budget = 30000;
  auto visit = [&](auto &&self, const Frame &list, Placement parent,
                   int depth) -> RECT {
    RECT hits{};
    if (depth >= 24 || budget < 1)
      return hits;
    for (auto p : list) {
      if (--budget < 0)
        break;
      auto n = m.get(p.kind, int(p.shape));
      if (!n || n->hidden || !n->visible || n->alpha <= 0)
        continue;
      if (n->movedX)
        p.translation.x = n->x * 20;
      if (n->movedY)
        p.translation.y = n->y * 20;
      if (n->sx != 100 || n->sy != 100 || n->angle) {
        double r = n->angle * 0.01745329251994;
        Placement scale;
        scale.a = float(cos(r) * n->sx / 100);
        scale.b = float(sin(r) * n->sx / 100);
        scale.c = float(-sin(r) * n->sy / 100);
        scale.d = float(cos(r) * n->sy / 100);
        auto local = combine(p, scale);
        local.shape = p.shape;
        local.kind = p.kind;
        p = local;
      }
      p = combine(parent, p);
      if (!valid_transform(p))
        continue;
      RECT rect{};
      if (p.kind == 1 && !n->frames.empty())
        rect = self(self, n->frames[n->frame % n->frames.size()], p, depth + 1);
      else if (p.kind == 2)
        rect = self(self, n->states[m.pressed == n->id ? 2 : 0], p, depth + 1);
      else {
        auto point = [&](double x, double y) -> POINT {
          return {LONG(std::clamp(
                      (p.a * x + p.c * y + p.translation.x - m.left) * sx, -1e6,
                      1e6)),
                  LONG(std::clamp(
                      (p.b * x + p.d * y + p.translation.y - m.top) * sy, -1e6,
                      1e6))};
        };
        auto a = point(n->bounds.left, n->bounds.top),
             b = point(n->bounds.right, n->bounds.bottom);
        rect = {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x),
                std::max(a.y, b.y)};
        if (p.kind == 3 && p.shape < m.shapes.size()) {
          Frame one;
          one.push_back(p);
          draw_shapes(dc, area, m, one);
        }
        if (p.kind == 4) {
          int state = SaveDC(dc);
          auto text = edk::os::to_wide(n->text);
          auto font = CreateFontW(
              -std::clamp(int(n->fontSize * 20 * sy * std::abs(p.d)), 1, 512),
              0, 0, 0, (n->fontStyle & 1) ? FW_BOLD : FW_NORMAL,
              n->fontStyle & 2, n->fontStyle & 4, 0, DEFAULT_CHARSET, 0, 0, 0,
              0, edk::os::to_wide(n->face).c_str());
          if (font)
            SelectObject(dc, font);
          if (n->background >= 0) {
            SetDCBrushColor(dc, n->background);
            FillRect(dc, &rect, (HBRUSH)GetStockObject(DC_BRUSH));
          }
          SetTextColor(dc, n->color);
          SetBkMode(dc, TRANSPARENT);
          DrawTextW(dc, text.data(), int(text.size()), &rect,
                    DT_NOPREFIX |
                        (n->align == 1   ? DT_CENTER
                         : n->align == 2 ? DT_RIGHT
                                         : DT_LEFT) |
                        (n->wrap ? DT_WORDBREAK : 0) |
                        (n->multiline ? 0 : DT_SINGLELINE));
          RestoreDC(dc, state);
          if (font)
            DeleteObject(font);
        }
      }
      n->hit = rect;
      UnionRect(&hits, &hits, &rect);
      m.order.emplace_back(n->kind, n->index);
    }
    return hits;
  };
  visit(visit, frame, {}, 0);
}

} // namespace eva
