#include "eva.hpp"
#include <array>
#include <map>
#include <stdexcept>
#include <zlib.h>
namespace eva {
namespace {
using byte = abi::byte_t;
using Bytes = edk::bytes;
constexpr size_t limit = 64 * 1024 * 1024;
void require(bool ok) {
  if (!ok)
    throw std::runtime_error("不支持的 SWF 特性或数据损坏");
}
struct Bits {
  edk::bytes_view data;
  size_t pos{};
  unsigned take(int n) {
    require(n >= 0 && n <= 31 && pos + n <= data.size() * 8);
    unsigned v = 0;
    while (n--) {
      v = v * 2 + ((data[pos / 8] >> (7 - pos % 8)) & 1);
      ++pos;
    }
    return v;
  }
  int signed_bits(int n) {
    if (n == 0)
      return 0;
    unsigned a = take(n), mask = 1u << (n - 1);
    return int((a ^ mask) - mask);
  }
  void align() { pos = (pos + 7) & ~size_t(7); }
  unsigned word() {
    unsigned x = take(8);
    return x | take(8) << 8;
  }
  unsigned dword() {
    unsigned x = word();
    return x | word() << 16;
  }
  Bits block(size_t n) {
    require(pos % 8 == 0 && n <= data.size() - pos / 8);
    Bits r{data.subspan(pos / 8, n)};
    pos += 8 * n;
    return r;
  }
  auto rect() {
    int n = take(5);
    std::array<int, 4> r{};
    for (auto &x : r)
      x = signed_bits(n);
    align();
    return r;
  }
  unsigned color(bool alpha) {
    auto r = take(8), g = take(8), b = take(8), a = alpha ? take(8) : 255;
    return r | g << 8 | b << 16 | a << 24;
  }
};
struct Out {
  Bytes b;
  template <class T> void put(const T &x) {
    require(b.size() <= limit - sizeof x);
    b.append(&x, sizeof x);
  }
  void zero(int n) {
    while (n-- > 0)
      put(byte{});
  }
  void append(const Out &o) {
    require(o.b.size() <= limit - b.size());
    b.append(o.b);
  }
  void blob(const Out &o) {
    put(unsigned(o.b.size()));
    append(o);
  }
};
struct Display {
  unsigned shape{}, type{};
  float a = 1, b = 0, c = 0, d = 1;
  int x{}, y{};
  void matrix(Bits &v) {
    if (v.take(1)) {
      int n = v.take(5);
      a = v.signed_bits(n) / 65536.f;
      d = v.signed_bits(n) / 65536.f;
    }
    if (v.take(1)) {
      int n = v.take(5);
      b = v.signed_bits(n) / 65536.f;
      c = v.signed_bits(n) / 65536.f;
    }
    auto n = v.take(5);
    x = v.signed_bits(n);
    y = v.signed_bits(n);
    v.align();
  }
};
struct Converter {
  unsigned fills{}, shapes{}, frames{}, background = 0xffffffff;
  Out colors, geometry, animation;
  std::map<unsigned, Display> defs, placed;
  void shape(Bits &v, int tag) {
    unsigned id = v.word();
    auto box = v.rect();
    require(!defs.contains(id) && shapes < 20000);
    defs[id] = {shapes++, unsigned(tag)};
    geometry.put(id);
    geometry.zero(30);
    geometry.put(box);
    int base = fills;
    unsigned count = v.take(8);
    if (count == 255 && tag != 2)
      count = v.word();
    require(fills + count <= 20000);
    fills += count;
    for (unsigned i = 0; i < count; ++i) {
      require(v.take(8) == 0);
      colors.put(byte{});
      colors.put(v.color(tag == 32));
      std::array<float, 6> ident{1, 0, 0, 1, 0, 0};
      colors.put(ident);
      colors.put(0);
      colors.put(0);
      colors.put(ident);
    }
    require(v.take(8) == 0);
    int f = v.take(4), line = v.take(4);
    int x = 0, y = 0, l = -1, r = -1;
    Out edges;
    int n = 0;
    auto style = [&]() {
      auto index = v.take(f);
      require(index <= count);
      return index ? base + int(index) - 1 : -1;
    };
    auto add = [](int a, int b) {
      auto sum = int64_t(a) + b;
      require(sum >= -0x3fffffff && sum <= 0x3fffffff);
      return int(sum);
    };
    while (true) {
      if (!v.take(1)) {
        auto flags = v.take(5);
        if (!flags)
          break;
        require(!(flags & 16));
        if (flags & 1) {
          auto bits = v.take(5);
          x = v.signed_bits(bits);
          y = v.signed_bits(bits);
        }
        if (flags & 2)
          l = style();
        if (flags & 4)
          r = style();
        if (flags & 8)
          require(v.take(line) == 0);
        continue;
      }
      bool straight = v.take(1);
      int width = v.take(4) + 2;
      int cx = -1, cy = -1;
      require(++n <= 20000);
      edges.put(0);
      edges.put(x);
      edges.put(y);
      if (straight) {
        bool both = v.take(1);
        bool vertical = !both && v.take(1);
        if (!vertical)
          x = add(x, v.signed_bits(width));
        if (vertical || both)
          y = add(y, v.signed_bits(width));
      } else {
        cx = add(x, v.signed_bits(width));
        cy = add(y, v.signed_bits(width));
        x = add(cx, v.signed_bits(width));
        y = add(cy, v.signed_bits(width));
      }
      edges.put(0);
      edges.put(x);
      edges.put(y);
      edges.put(0);
      edges.put(cx);
      edges.put(cy);
      edges.put(-1);
      edges.put(l);
      edges.put(r);
      edges.put(0);
    }
    geometry.put(n);
    geometry.append(edges);
  }
  void show() {
    require(++frames <= 20000 && placed.size() <= 20000);
    Out view;
    view.put(unsigned(placed.size()));
    for (auto &[depth, p] : placed) {
      Out layer;
      layer.put(depth);
      layer.put(0);
      layer.put(1);
      layer.put(uint16_t(p.type));
      layer.put(p.shape);
      layer.zero(30);
      layer.put(1);
      layer.zero(20);
      layer.put(p.a);
      layer.put(p.b);
      layer.put(p.c);
      layer.put(p.d);
      layer.put(p.x);
      layer.put(p.y);
      layer.zero(8);
      for (int i = 0; i < 4; ++i)
        layer.put(256);
      layer.zero(16);
      layer.put(1);
      layer.put(0);
      view.blob(layer);
    }
    animation.blob(view);
  }
  Bytes run(edk::bytes_view raw) {
    require(raw.size() >= 8 && raw.size() < limit && raw[1] == 'W' &&
            raw[2] == 'S');
    Bits head{raw};
    head.pos = 32;
    auto size = head.dword();
    require(size >= 8 && size <= limit);
    std::vector<byte> buffer;
    Bits v{raw.subspan(8)};
    if (raw[0] == 'C') {
      uLongf length = size - 8;
      buffer.resize(length);
      require(uncompress(buffer.data(), &length, raw.data() + 8,
                         unsigned(raw.size() - 8)) == Z_OK &&
              length == size - 8);
      v = Bits{edk::bytes_view(buffer.data(), buffer.size())};
    } else
      require(raw[0] == 'F' && raw.size() == size);
    auto bounds = v.rect();
    auto rate = v.word() >> 8, expected = v.word();
    require(rate && rate <= 250 && expected);
    while (true) {
      auto header = v.word();
      unsigned tag = header >> 6, length = header & 63;
      if (length == 63)
        length = v.dword();
      auto t = v.block(length);
      if (!tag)
        break;
      switch (tag) {
      case 1:
        show();
        break;
      case 2:
      case 22:
      case 32:
        shape(t, tag);
        break;
      case 9:
        background = t.color(false);
        break;
      case 4: {
        auto id = t.word(), depth = t.word();
        require(defs.contains(id));
        auto &n = placed[depth] = defs[id];
        n.matrix(t);
        require(t.pos == length * 8);
        break;
      }
      case 26: {
        auto flags = t.take(8), depth = t.word();
        require(!(flags & ~7u));
        if (flags & 2) {
          auto id = t.word();
          require(defs.contains(id));
          placed[depth] = defs[id];
        }
        require(placed.contains(depth));
        if (flags & 4)
          placed[depth].matrix(t);
        break;
      }
      case 5:
        t.word();
        [[fallthrough]];
      case 28:
        placed.erase(t.word());
        break;
      case 43:
      case 69:
      case 77:
      case 86:
        break;
      default:
        throw std::runtime_error("此 SWF 包含不支持的标签 " +
                                 std::to_string(tag));
      }
    }
    require(frames == expected);
    Out empty;
    empty.put(0);
    Out content;
    content.blob(empty);
    Out fill;
    fill.put(fills);
    fill.append(colors);
    content.blob(fill);
    for (int i = 0; i < 4; i++)
      content.blob(empty);
    Out shapesBlock;
    shapesBlock.put(shapes);
    shapesBlock.append(geometry);
    content.blob(shapesBlock);
    for (int i = 0; i < 5; i++)
      content.blob(empty);
    content.zero(40);
    Out root;
    root.put(rate);
    root.put(background);
    root.put(frames);
    root.append(animation);
    Out sprites;
    sprites.put(1);
    sprites.put(-1);
    sprites.zero(31);
    sprites.blob(root);
    content.blob(sprites);
    Out out;
    out.put(0x20415645u);
    out.put(1);
    out.zero(8);
    out.put(bounds);
    uLongf packed = compressBound(unsigned(content.b.size()));
    std::vector<byte> z(packed);
    require(compress(z.data(), &packed, content.b.data(),
                     unsigned(content.b.size())) == Z_OK);
    out.put(unsigned(packed));
    out.put(unsigned(content.b.size()));
    out.b.append(z.data(), packed);
    return std::move(out.b);
  }
};
} // namespace
edk::bytes from_swf(edk::bytes_view raw) {
  auto converted = Converter{}.run(raw);
  decode(converted);
  return converted;
}
} // namespace eva
