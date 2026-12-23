#pragma once
#include "library.hpp"
#include <array>
#include <string>
namespace eva {
struct Point {
  std::int32_t x{}, y{};
  bool operator==(const Point &) const = default;
};
struct Edge {
  Point start, end, control;
  bool curve{};
};
using Contour = std::vector<Edge>;
struct Fill {
  COLORREF color{};
  std::vector<Contour> contours;
};
struct Shape {
  std::vector<Fill> fills;
};
struct Placement {
  std::uint32_t shape{};
  float a = 1, b = 0, c = 0, d = 1;
  Point translation{};
  int kind = 3, layer{}, depth{};
  bool visible = true;
};
struct Frame : std::vector<Placement> {
  std::vector<int> depths;
};
struct Node {
  int id{}, kind{}, index{}, repeat = -1, speed = 24, frame{}, cycles{};
  bool playing = true, visible = true, drag{}, tab{}, hidden{}, frozen{};
  int x{}, y{}, width{}, height{}, sx = 100, sy = 100, angle{}, alpha = 100,
                                   depth{};
  bool movedX{}, movedY{}, placed{};
  RECT bounds{}, hit{};
  unsigned long long phase{};
  std::string name, text, face = "宋体";
  int fontSize = 16, fontStyle = 0, color = 0, background = -1;
  int readOnly{}, selectable = 1, wrap{}, multiline{}, align{}, cursor{},
                  anchor{};
  std::vector<Frame> frames;
  std::array<Frame, 4> states;
  edk::bytes sound;
};
struct Movie {
  std::int32_t left{}, right{}, top{}, bottom{};
  unsigned rate{};
  COLORREF background{};
  std::vector<Shape> shapes;
  std::vector<Frame> frames;
  std::array<std::vector<Node>, 6> objects;
  Node root{.id = -1};
  int next = 1, focus = -1, pressed = -1;
  std::vector<std::pair<int, int>> order;
  Node *get(int k, int i) {
    return k == 0 ? &root
           : k > 0 && k < 6 && i >= 0 && size_t(i) < objects[k].size()
               ? &objects[k][i]
               : nullptr;
  }
  Node *find(int id) {
    if (id == -1)
      return &root;
    for (auto &list : objects)
      for (auto &n : list)
        if (n.id == id && !n.hidden)
          return &n;
    return nullptr;
  }
};
edk::bytes from_swf(edk::bytes_view raw);
Movie decode(edk::bytes_view bytes);
void paint(HDC dc, RECT area, Movie &movie, const Frame &frame);
} // namespace eva
