#include "arguments.hpp"
#include "components.hpp"
#include "eva.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_map>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")

namespace support_components {
namespace {
namespace native = EVectorAFrame_native;
using native::Arguments;

constexpr int file_property = 8, timer_property = 9;
constexpr UINT_PTR playback_timer = 1;
constexpr std::uint32_t max_file_size = 64 * 1024 * 1024 + 40;

struct Animation;
std::mutex handles_mutex;
void forget(Animation &, bool);
std::uint32_t next_handle = 1;

struct Animation final : native::Unit {
  Animation() : Unit({0, 0, 0, 0, std::string{}, 1, 0, 0, std::string{}, -1}) {
    version = 1;
  }
  eva::Movie movie;
  std::vector<unsigned> keys;
  std::size_t frame{};
  ULONGLONG clock{};
  std::uint64_t phase{};
  bool playing{};
  bool loaded{};

  LPCWSTR window_class() const override {
    constexpr auto name = L"EasyToolchain.EVectorAFrame.Canvas";
    static const bool registered = [] {
      WNDCLASSW info{};
      info.style = CS_DBLCLKS;
      info.lpfnWndProc = DefWindowProcW;
      info.hInstance = GetModuleHandleW(nullptr);
      info.hCursor = LoadCursorW(nullptr, IDC_ARROW);
      info.lpszClassName = L"EasyToolchain.EVectorAFrame.Canvas";
      return RegisterClassW(&info) ||
             GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }();
    return registered ? name : L"STATIC";
  }
  DWORD style() override { return WS_CLIPCHILDREN; }

  void archive(edk::archive_reader *input,
               edk::archive_writer *output) override {
    archive_version(input, output, 2);
    // 5.9 writes a reserved DWORD between the version and the filename.
    if(input && version==2){
        unsigned reserved{};
        *input >> reserved;
        version=1;
    }
    fields(input, output, {file_property, timer_property});
  }
  void convert(abi::pfn_cnv_t fn, intptr_t user) override {
    native::convert_string(str(file_property), fn, user);
  }
  void apply(int property) override {
    if (property == file_property ||
        (property == -1 && !str(file_property).empty())) {
      if (str(file_property).empty()) {
        clear();
      } else {
        std::ifstream input(edk::os::to_path(str(file_property)),
                            std::ios::binary | std::ios::ate);
        const auto size = input.tellg();
        if (size <= 0 || size > max_file_size) {
          clear();
        } else {
          std::vector<abi::byte_t> data(static_cast<std::size_t>(size));
          input.seekg(0);
          if (input.read(reinterpret_cast<char *>(data.data()), size))
            load(data);
          else
            clear();
        }
      }
    }
    if (property == timer_property && playing)
      configure_timer();
  }

  void clear() {
    stop();
    forget(*this, false);
    movie = {};
    frame = 0;
    loaded = false;
    InvalidateRect(window, nullptr, FALSE);
  }
  bool load(edk::bytes_view data) {
    if (data.empty())
      return false;
    try {
      forget(*this, false);
      movie = eva::decode(data);
      hover = -1;
      loaded = true;
      frame = 0;
      play();
    } catch (const edk::archive_error &) {
      clear();
    }
    InvalidateRect(window, nullptr, FALSE);
    // The original command acknowledges any nonempty byte set.
    return true;
  }
  void configure_timer() {
    const int configured = num(timer_property);
    const UINT interval =
        configured > 0 ? static_cast<UINT>(std::clamp(configured, 1, 1000))
                       : 15;
    if (!SetTimer(window, playback_timer, interval, nullptr))
      playing = false;
  }
  void play() {
    if (movie.frames.empty())
      return;
    clock = GetTickCount64();
    phase = 0;
    playing = true;
    configure_timer();
  }
  void stop() {
    playing = false;
    KillTimer(window, playback_timer);
  }
  bool jump(int index) {
    if (index < 0 || std::cmp_greater_equal(index, movie.frames.size()))
      return false;
    frame = static_cast<std::size_t>(index);
    InvalidateRect(window, nullptr, FALSE);
    return true;
  }

  void tick() {
    if (movie.frames.empty())
      return;
    auto now = GetTickCount64();
    auto dt = now - clock;
    clock = now;
    bool changed = false;
    for (auto &n : movie.objects[1])
      if (n.playing && !n.frames.empty()) {
        n.phase += dt * n.speed;
        auto steps = n.phase / 1000;
        n.phase %= 1000;
        if (!steps)
          continue;
        auto end = n.frame + steps;
        n.cycles += int(end / n.frames.size());
        if (n.repeat >= 0 && n.cycles > n.repeat) {
          n.playing = false;
          n.frame = int(n.frames.size()) - 1;
        } else
          n.frame = int(end % n.frames.size());
        changed = true;
      }
    if (playing) {
      phase += dt * movie.rate;
      auto steps = phase / 1000;
      phase %= 1000;
      if (steps) {
        auto end = frame + steps;
        auto &root = movie.root;
        root.cycles += int(end / movie.frames.size());
        if (root.repeat >= 0 && root.cycles > root.repeat) {
          playing = false;
          frame = movie.frames.size() - 1;
        } else
          frame = end % movie.frames.size();
        changed = true;
        fire(14, {-1, int(frame)});
      }
    }
    if (changed && window)
      InvalidateRect(window, nullptr, FALSE);
  }
  int hover = -1;
  void event(int index, int target, std::initializer_list<int> args) {
    auto n = movie.find(target);
    if (!n || target == -1 || id.design || !ready)
      return;
    abi::event_notify2 e{};
    e.m_dwFormId = id.form;
    e.m_dwUnitId = id.unit;
    e.m_nEventIndex = index;
    auto add = [&](int v) {
      auto &arg = e.m_arg[e.m_nArgCount++].m_inf;
      arg.m_dtDataType = abi::sdt_int;
      arg.m_int = v;
    };
    for (auto v : args)
      add(v);
    if (index <= 10)
      add(n->kind);
    add(n->id);
    std::string name = n->name;
    auto &label = e.m_arg[e.m_nArgCount++].m_inf;
    label.m_dtDataType = abi::sdt_text;
    label.m_pText = name.data();
    edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&e));
  }
  void input(UINT msg, WPARAM wp, LPARAM lp) {
    if (!loaded)
      return;
    int flags = (GetKeyState(VK_CONTROL) < 0 ? 1 : 0) |
                (GetKeyState(VK_SHIFT) < 0 ? 2 : 0) |
                (GetKeyState(VK_MENU) < 0 ? 4 : 0);
    if (msg == WM_MOUSEWHEEL) {
      fire(5, {GET_WHEEL_DELTA_WPARAM(wp), flags});
      return;
    }
    if (msg == WM_KEYDOWN || msg == WM_KEYUP) {
      event(msg == WM_KEYDOWN ? 11 : 12, movie.focus, {int(wp), flags});
      return;
    }
    if (msg == WM_CHAR) {
      if (auto n = movie.find(movie.focus); n && n->kind == 4 && !n->readOnly) {
        auto s = edk::os::to_wide(n->text);
        auto pos = std::min(s.size(), size_t(n->cursor));
        if (wp == 8 && pos)
          s.erase(--pos, 1);
        else if (wp >= 32) {
          s.insert(pos, 1, wchar_t(wp));
          ++pos;
        }
        n->cursor = n->anchor = int(pos);
        n->text = edk::os::from_wide(s);
        InvalidateRect(window, nullptr, FALSE);
      }
      event(13, movie.focus, {int(wp)});
      return;
    }
    if (msg == WM_MOUSELEAVE) {
      int old = hover;
      hover = -1;
      event(8, old, {flags});
      return;
    }
    POINT pt{short(LOWORD(lp)), short(HIWORD(lp))};
    int hit = -1;
    for (auto it = movie.order.rbegin(); it != movie.order.rend(); ++it) {
      auto n = movie.get(it->first, it->second);
      if (n && n->visible && !n->hidden && PtInRect(&n->hit, pt)) {
        if (hit == -1 || n->kind == 2 || n->kind == 4)
          hit = n->id;
        if (n->kind == 2 || n->kind == 4)
          break;
      }
    }
    int index = 6;
    if (msg == WM_MOUSEMOVE) {
      TRACKMOUSEEVENT e{sizeof(e), TME_LEAVE, window, 0};
      TrackMouseEvent(&e);
      if (hit != hover) {
        auto old = hover;
        hover = hit;
        event(8, old, {flags});
        event(7, hit, {flags});
      }
    } else if (msg == WM_LBUTTONDOWN) {
      index = 0;
      movie.pressed = hit;
      SetFocus(window);
      if (movie.focus != hit) {
        auto old = movie.focus;
        movie.focus = hit;
        event(10, old, {});
        event(9, hit, {});
      }
    } else if (msg == WM_LBUTTONUP) {
      index = 1;
      movie.pressed = -1;
    } else if (msg == WM_LBUTTONDBLCLK)
      index = 2;
    else if (msg == WM_RBUTTONDOWN)
      index = 3;
    else if (msg == WM_RBUTTONUP)
      index = 4;
    if (index != 6)
      InvalidateRect(window, nullptr, FALSE);
    event(index, hit, {pt.x, pt.y, flags});
  }
  native::Reply message(UINT msg, WPARAM wp, LPARAM lp) override {
    switch (msg) {
    case WM_NCDESTROY:
      stop();
      forget(*this, true);
      return {};
    case WM_MOUSEMOVE:
    case WM_MOUSELEAVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MOUSEWHEEL:
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_CHAR:
      input(msg, wp, lp);
      return {};
    case WM_ERASEBKGND:
      return 1;
    case WM_SIZE:
      InvalidateRect(window, nullptr, FALSE);
      return {};
    case WM_TIMER:
      if (wp == playback_timer) {
        tick();
        return 0;
      }
      return {};
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      const auto dc = BeginPaint(window, &ps);
      const auto color = loaded ? movie.background : RGB(255, 255, 255);
      const auto background = CreateSolidBrush(color);
      FillRect(dc, &ps.rcPaint,
               background ? background : GetSysColorBrush(COLOR_WINDOW));
      if (background)
        DeleteObject(background);
      if (!movie.frames.empty()) {
        RECT area{};
        GetClientRect(window, &area);
        eva::paint(dc, area, movie, movie.frames[frame]);
      }
      EndPaint(window, &ps);
      return 0;
    }
    default:
      return {};
    }
  }
};

struct Ref {
  std::weak_ptr<Animation> owner;
  int object = -1, frame = -1, layer = -1;
};
std::unordered_map<unsigned, Ref> refs;
std::uint32_t bind_object(const std::shared_ptr<Animation> &a, int obj,
                          int frame = -1, int layer = -1) {
  std::lock_guard lock(handles_mutex);
  for (auto key : a->keys) {
    auto &v = refs.at(key);
    if (v.object == obj && v.frame == frame && v.layer == layer)
      return key;
  }
  if (!next_handle)
    return 0;
  auto key = next_handle++;
  refs.emplace(key, Ref{a, obj, frame, layer});
  a->keys.push_back(key);
  return key;
}
Ref resolve(const void *data) {
  if (!data)
    return {};
  std::uint32_t key{};
  memcpy(&key, data, 4);
  std::lock_guard lock(handles_mutex);
  auto i = refs.find(key);
  return i == refs.end() ? Ref{} : i->second;
}
void forget(Animation &a, bool all) {
  std::lock_guard lock(handles_mutex);
  std::erase_if(a.keys, [&](auto k) {
    auto it = refs.find(k);
    if (it == refs.end())
      return true;
    if (!all && it->second.object == -1 && it->second.frame < 0)
      return false;
    refs.erase(it);
    return true;
  });
}
void output(abi::mdata_inf &ret, const std::shared_ptr<Animation> &a,
            eva::Node *n, int frame = -1, int layer = -1) {
  auto id = n ? bind_object(a, n->id, frame, layer) : 0;
  if (auto p = edk::host::alloc(4)) {
    memcpy(p, &id, 4);
    ret.m_pCompoundData = p;
  }
}
eva::Node *lookup(eva::Movie &m, const native::Arguments &args, int k,
                  int wanted) {
  if (!args.has(k))
    return nullptr;
  auto &v = args.data[k];
  if (v.m_dtDataType == abi::sdt_text) {
    for (auto &list : m.objects)
      for (auto &n : list)
        if ((!wanted || wanted == n.kind) && !n.hidden && !n.name.empty() &&
            n.name == args.text(k))
          return &n;
    return nullptr;
  }
  if (v.m_dtDataType != abi::sdt_int && v.m_dtDataType != abi::sdt_short &&
      v.m_dtDataType != abi::sdt_byte && v.m_dtDataType != abi::sdt_double) {
    auto ref = resolve(v.m_pCompoundData);
    auto owner = ref.owner.lock();
    return owner && &owner->movie == &m ? m.find(ref.object) : nullptr;
  }
  int id = v.m_dtDataType == abi::sdt_double ? int(v.m_double) : v.m_int;
  auto n = m.find(id);
  return n && (!wanted || n->kind == wanted) ? n : nullptr;
}
void dispatch(int cmd, abi::mdata_inf &out, const native::Arguments &arg) {
  int x = arg.integer(1), y = arg.integer(2);
  if (cmd >= 34 && cmd <= 43) {
    auto a = arg.unit<Animation>();
    if (!a)
      return;
    auto &m = a->movie;
    if (cmd == 40) {
      out.m_bool = a->load(arg.bytes(1));
      return;
    }
    if (cmd == 34) {
      output(out, a, &m.root);
      return;
    }
    if (cmd <= 39) {
      static constexpr int kinds[] = {1, 3, 4, 2, 5};
      output(out, a, lookup(m, arg, 1, kinds[cmd - 35]));
      return;
    }
    auto *n = lookup(m, arg, 1, 0);
    if (!n || n == &m.root)
      return;
    if (cmd == 42) {
      n->hidden = true;
      out.m_bool = 1;
    }
    if (cmd == 43) {
      n->depth = arg.integer(3);
      out.m_bool = 1;
    }
    if (cmd == 41) {
      auto parent = m.find(arg.integer(2, -1));
      if (!parent)
        return;
      auto &frames = parent == &m.root ? m.frames : parent->frames;
      auto frame = arg.integer(3);
      if (frame < 0 || size_t(frame) >= frames.size())
        return;
      auto k = n->kind;
      auto &list = m.objects[k];
      auto source = n->index;
      auto copy = *n;
      copy.id = m.next++;
      copy.index = int(list.size());
      copy.name.clear();
      if (k == 3)
        m.shapes.push_back(m.shapes.at(source));
      out.m_int = copy.id;
      list.push_back(std::move(copy));
      auto &dest = frames.at(frame);
      eva::Placement place;
      place.kind = k;
      place.shape = unsigned(list.size() - 1);
      place.layer = arg.integer(4);
      dest.push_back(place);
    }
    InvalidateRect(a->window, nullptr, FALSE);
    return;
  }
  if (!arg.data || arg.size < 1 || !arg.data[0].m_pCompoundData)
    return;
  switch (cmd) {
  case 44:
  case 60:
  case 67:
  case 73:
  case 78:
  case 111:
  case 120:
    memset(arg.data[0].m_pCompoundData, 0, 4);
    return;
  case 45:
  case 61:
  case 68:
  case 74:
  case 79:
  case 112:
  case 121:
    return;
  }
  auto ref = resolve(arg.data[0].m_pCompoundData);
  auto a = ref.owner.lock();
  if (!a)
    return;
  auto &m = a->movie;
  auto node = m.find(ref.object);
  if (!node)
    return;
  auto &n = *node;
  bool root = node == &m.root;
  auto &frames = root ? m.frames : n.frames;
  auto frame = ref.frame >= 0 && size_t(ref.frame) < frames.size()
                   ? &frames[ref.frame]
                   : nullptr;
  auto string = [&](std::string_view s) {
    out.m_pText = edk::host::clone_text(s);
  };
  auto redraw = [&]() { InvalidateRect(a->window, nullptr, FALSE); };
  if (cmd >= 4 && cmd <= 27) {
    int *props[] = {&n.x,  &n.y,     &n.width, &n.height, &n.sx,
                    &n.sy, &n.angle, &n.alpha, &n.depth};
    auto ix = (cmd - 4) / 2;
    if (cmd % 2 == 0) {
      out.m_int = cmd == 12   ? n.visible
                  : cmd == 24 ? n.drag
                  : cmd == 26 ? n.tab
                              : *props[ix - (cmd > 12)];
      return;
    }
    if (cmd == 13)
      n.visible = x != 0;
    else if (cmd == 25)
      n.drag = x != 0;
    else if (cmd == 27)
      n.tab = x != 0;
    else {
      if (cmd == 5 || cmd == 7) {
        if (x < -10000000 || x > 10000000)
          return;
        if (cmd == 5)
          n.movedX = true;
        else
          n.movedY = true;
      }
      if (cmd == 21 && (x < 0 || x > 100))
        return;
      if (cmd == 9 && n.width)
        n.sx = int(std::clamp(double(n.sx) * x / n.width, -10000., 10000.));
      if (cmd == 11 && n.height)
        n.sy = int(std::clamp(double(n.sy) * x / n.height, -10000., 10000.));
      *props[ix - (cmd > 13)] = x;
    }
    out.m_bool = TRUE;
    if (arg.integer(2, 1))
      redraw();
    return;
  }
  switch (cmd) {
  case 1:
    out.m_int = n.id;
    return;
  case 2:
    string(n.name);
    return;
  case 3:
    n.name = arg.text(1);
    out.m_bool = 1;
    return;
  case 28:
    out.m_bool = 1;
    return;
  case 46:
    out.m_int = int(frames.size());
    return;
  case 47:
    out.m_bool = root;
    return;
  case 48:
    if (root)
      a->play();
    else {
      n.playing = true;
      n.cycles = 0;
      if (!a->playing)
        a->configure_timer();
    }
    return;
  case 49:
    if (root)
      a->stop();
    else
      n.playing = false;
    return;
  case 50:
    if (root)
      out.m_bool = a->jump(x);
    else if (x >= 0 && size_t(x) < frames.size()) {
      n.frame = x;
      n.phase = 0;
      out.m_bool = 1;
      redraw();
    }
    return;
  case 51:
    out.m_int = root ? int(a->frame) : n.frame;
    return;
  case 52:
    output(out, a, x >= 0 && size_t(x) < frames.size() ? node : nullptr, x);
    return;
  case 53:
    out.m_int = n.repeat;
    return;
  case 54:
    n.repeat = std::max(x, -1);
    n.cycles = 0;
    return;
  case 55:
    out.m_int = root ? m.rate : n.speed;
    return;
  case 56:
    if (x > 0 && x <= 1000) {
      n.speed = x;
      if (root)
        m.rate = x;
    }
    return;
  case 57:
    out.m_bool = root ? a->playing : n.playing;
    return;
  case 62:
    if (frame)
      out.m_int = int(frame->depths.size());
    return;
  case 63:
    output(out, a,
           frame && x >= 0 && size_t(x) < frame->depths.size() ? node : nullptr,
           ref.frame, x);
    return;
  case 69:
  case 70:
  case 71:
    if (frame && ref.layer >= 0 && size_t(ref.layer) < frame->depths.size()) {
      auto &depth = frame->depths[ref.layer];
      if (cmd == 69)
        out.m_int =
            int(std::count_if(frame->begin(), frame->end(),
                              [&](auto &p) { return p.layer == ref.layer; }));
      if (cmd == 70)
        out.m_int = depth;
      if (cmd == 71)
        depth = x;
    }
    return;
  case 80:
    string(n.text);
    return;
  case 81:
    n.text = arg.text(1);
    n.cursor = n.anchor = 0;
    break;
  case 82:
    out.m_int = n.color;
    return;
  case 83:
    n.color = x;
    break;
  case 84:
    out.m_int = n.background;
    return;
  case 85:
    n.background = x;
    break;
  case 86:
    if (arg.has(1))
      n.face = arg.text(1);
    if (y > 0)
      n.fontSize = std::min(y, 256);
    if (arg.has(3))
      n.fontStyle = arg.integer(3);
    break;
  case 87:
    string(n.face);
    return;
  case 88:
    out.m_int = n.fontSize;
    return;
  case 89:
    out.m_int = n.fontStyle;
    return;
  case 104: {
    auto w = edk::os::to_wide(n.text);
    auto i = std::min(n.cursor, n.anchor), j = std::max(n.cursor, n.anchor);
    if (size_t(i) < w.size())
      string(edk::os::from_wide(w.substr(i, j - i)));
    return;
  }
  case 105:
    m.focus = n.id;
    SetFocus(a->window);
    return;
  case 113:
  case 114:
  case 115:
  case 116: {
    if (x < 0 || x >= 4 || y < 0)
      return;
    int kind = cmd < 115 ? 3 : 4;
    for (auto &part : n.states[x]) {
      if (part.kind != kind || y-- != 0)
        continue;
      if (cmd & 1)
        output(out, a, m.get(kind, part.shape));
      else if (auto other = lookup(m, arg, 3, kind);
               other && other->kind == kind) {
        part.shape = other->index;
        out.m_bool = 1;
        redraw();
      }
      return;
    }
    return;
  }
  case 122:
    out.m_pBin = edk::host::clone_bin(n.sound);
    return;
  case 123: {
    auto b = arg.bytes(1);
    n.sound.assign(b.data(), b.size());
    return;
  }
  default:
    if (cmd >= 90 && cmd <= 103) {
      int *props[] = {&n.readOnly, &n.selectable, &n.wrap,  &n.multiline,
                      &n.align,    &n.cursor,     &n.anchor};
      auto &v = *props[(cmd - 90) / 2];
      if (!(cmd & 1)) {
        out.m_int = v;
        return;
      }
      v = cmd >= 101 ? std::clamp(x, 0, int(edk::os::to_wide(n.text).size()))
                     : x;
    } else
      return;
  }
  redraw();
}

abi::bool_t EDK_WINAPI get_property(abi::hunit_t unit, int index,
                                    abi::unit_property_value *value) {
  if (index < 0 || index > 1)
    return FALSE;
  const auto fn =
      reinterpret_cast<abi::pfn_get_property_data_t>(native::interface_for(
          abi::InterfaceId::GetPropertyData, nullptr, nullptr));
  return fn(unit, index + file_property, value);
}

abi::bool_t EDK_WINAPI set_property(abi::hunit_t unit, int index,
                                    abi::unit_property_value *value,
                                    char **tip) {
  if (index < 0 || index > 1)
    return FALSE;
  const auto fn = reinterpret_cast<abi::pfn_notify_property_changed_t>(
      native::interface_for(abi::InterfaceId::NotifyPropertyChanged, nullptr,
                            nullptr));
  return fn(unit, index + file_property, value, tip);
}
} // namespace

abi::hunit_t EDK_WINAPI Type0::EVectorAFrame_VectorAnimationFrame_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent,
    std::uint32_t id, abi::handle_t, int x, int y, int width, int height,
    abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
  return native::create(native::make<Animation>, data, size, style,
                        static_cast<HWND>(parent), id, x, y, width, height,
                        form, unit, design != FALSE);
}

abi::pfn_interface_t EDK_WINAPI Type0::GetInterface(abi::InterfaceId id) {
  switch (id) {
  case abi::InterfaceId::GetPropertyData:
    return reinterpret_cast<abi::pfn_interface_t>(&get_property);
  case abi::InterfaceId::NotifyPropertyChanged:
    return reinterpret_cast<abi::pfn_interface_t>(&set_property);
  default:
    return native::interface_for(id,
                                 EVectorAFrame_VectorAnimationFrame_CreateUnit,
                                 reinterpret_cast<abi::pfn_interface_t>(
                                     &native::convert_for<Animation>));
  }
}

void execute(int command, abi::mdata_inf *result, int argc,
             abi::mdata_inf *args) noexcept {
  abi::mdata_inf ignored{};
  if (!result)
    result = &ignored;
  *result = {};
  const native::Arguments arguments{args, argc};
  try {
    dispatch(command, *result, arguments);
  } catch (const std::exception &e) {
    edk::host::report_error(e.what());
  }
}

} // namespace support_components

extern "C" abi::pfn_interface_t EDK_WINAPI
evectoraframe_GetInterface_VectorAnimationFrame(abi::InterfaceId id) {
  return support_components::Type0::GetInterface(id);
}
