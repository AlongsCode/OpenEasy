// EDK receives UTF-8, while a template may still use GBK. Let eobjparse own all
// section serialization.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <eobjparse/program/statement.hpp>
#include <eobjparse/project.hpp>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
using namespace eobjparse;
namespace {
using namespace std;
using namespace eobjparse::sections;
struct Part {
  const u8 *p;
  size_t n;
  string str() const { return n ? string((const char *)p, n) : string{}; }
};
struct Op {
  int cmd, item, prop, kind;
  Part key, arg, value;
};
using Vars = unordered_map<string, Op>;
void check(bool good, const string &msg) {
  if (!good)
    throw runtime_error(msg);
}
u32 at(const bytes &b, size_t i) {
  check(i <= b.size() && b.size() - i >= 4, "模板偏移越界");
  u32 v;
  memcpy(&v, b.data() + i, 4);
  return v;
}
void append(bytes &b, u32 v) { b.append(&v, 4); }
void replace(bytes &b, u32 lo, u32 hi, const bytes &v) {
  check(lo <= hi && hi <= b.size(), "无效的程序段范围");
  bytes r;
  if (lo)
    r.append(b.data(), lo);
  r.append(v);
  if (hi < b.size())
    r.append(b.data() + hi, b.size() - hi);
  b = move(r);
}
bytes slice(const bytes &b, size_t lo, size_t hi) {
  bytes x;
  if (lo < hi && hi <= b.size())
    x.append(b.data() + lo, hi - lo);
  return x;
}
bytes field(const string &s, bool zero) {
  bytes out;
  append(out, u32(s.size() + zero));
  out.append(s.c_str(), s.size() + zero);
  return out;
}
void splice(HandlerCode &c, u32 lo, u32 hi, const bytes &content,
            optional<pair<u32, u32>> copy = {}) {
  int delta = int(content.size()) - int(hi - lo);
  auto shift = [&](u32 v) { return v >= hi ? u32(v + delta) : v; };
  for (auto b : {&c.statementOffsets, &c.callReferences, &c.constantReferences,
                 &c.variableReferences}) {
    vector<u32> pos;
    for (size_t i = 0; i < b->size(); i += 4) {
      auto v = at(*b, i);
      if (v < lo || v >= hi)
        pos.push_back(shift(v));
      if (copy && v >= copy->first && v < copy->second)
        pos.push_back(lo + v - copy->first);
    }
    sort(pos.begin(), pos.end());
    b->clear();
    for (auto v : pos)
      append(*b, v);
  }
  bytes pairs;
  for (size_t i = 0; i < c.blocks.size(); i += 9) {
    u32 a = at(c.blocks, i + 1), b = at(c.blocks, i + 5);
    bool l = a >= lo && a < hi, r = b >= lo && b < hi;
    check(l == r, "标记跨越了循环或分支");
    auto put = [&](u32 x, u32 y) {
      pairs.append(c.blocks.data() + i, 1);
      append(pairs, x);
      append(pairs, y);
    };
    if (!l)
      put(shift(a), shift(b));
    if (copy && a >= copy->first && b < copy->second)
      put(lo + a - copy->first, lo + b - copy->first);
  }
  c.blocks = move(pairs);
  replace(c.statements, lo, hi, content);
}
using St = program::Statement;
pair<u32, u32> range(const vector<St> &lines, const string &key) {
  optional<u32> begin;
  for (auto &s : lines) {
    if (s.secondText.find("$(" + key + ")") != string::npos)
      return {s.offset, s.offset + s.span};
    if (s.secondText.find("$(" + key + "/)") != string::npos)
      begin = s.offset;
    if (begin && s.secondText.find("$(/" + key + ")") != string::npos)
      return {*begin, s.offset + s.span};
  }
  throw runtime_error("未找到程序段标记 " + key);
}
void remark(HandlerCode &code, const St &s, string value, text::Charset cs) {
  auto &b = code.statements;
  auto pos = s.offset + 9;
  pos += 4 + at(b, pos);
  auto end = pos + 4 + at(b, pos);
  check(end <= s.offset + s.span, "语句备注位置无效");
  splice(code, pos, end,
         field(text::EncodeFromUtf8(value, cs), !value.empty()));
}
void stripmarks(string &v) {
  for (size_t i = 0; (i = v.find("$(", i)) != string::npos;) {
    auto end = v.find(')', i + 2);
    if (end == string::npos)
      break;
    v.erase(i, end - i + 1);
  }
}
bool cond(const string &s, const Vars &vars) {
  for (auto op : {"!=", "<>", "="}) {
    auto pos = s.find(op);
    if (pos == string::npos)
      continue;
    auto it = vars.find(s.substr(0, pos));
    bool same = it != vars.end() &&
                it->second.value.str() == s.substr(pos + strlen(op));
    return op[0] == '=' ? same : !same;
  }
  if (s.starts_with("!"))
    return !vars.contains(s.substr(1));
  return vars.contains(s);
}
void expand(HandlerCode &c, const Vars &vars, text::Charset cs) {
  auto lines =
      program::DecodeStatements({c.statements.data(), c.statements.size()}, cs);
  if (!lines)
    return;
  struct Patch {
    u32 begin, end;
    bytes v;
  };
  vector<Patch> edits;
  vector<pair<bool, bool>> stack;
  bool active = true;
  for (auto &s : *lines) {
    auto v = s.secondText;
    bool was = active;
    if (s.hasCall) {
      auto marker = [&](string key) -> optional<bool> {
        bool result = false;
        bool seen = false;
        for (size_t i = 0; (i = v.find(key + "(", i)) != string::npos;) {
          auto last = v.find(')', i + key.size() + 1);
          if (last == string::npos)
            break;
          seen = true;
          result |= cond(
              v.substr(i + key.size() + 1, last - i - key.size() - 1), vars);
          v.erase(i, last - i + 1);
        }
        if (!seen)
          return {};
        return result;
      };
      auto test = marker("$如果");
      if (!test)
        test = marker("$if");
      if (test) {
        stack.emplace_back(active, *test);
        active &= *test;
      } else if (!stack.empty() && (v.find("$否则") != string::npos ||
                                    v.find("$else") != string::npos)) {
        auto test = marker("$否则");
        if (!test)
          test = marker("$else");
        auto &[parent, used] = stack.back();
        active = parent && !used && test.value_or(true);
        used |= active;
        v.clear();
      } else if (!stack.empty() && (v.find("$结束") != string::npos ||
                                    v.find("$end") != string::npos)) {
        active = stack.back().first;
        stack.pop_back();
        v.clear();
        was = active;
      }
      if (!active) {
        edits.push_back({s.offset, s.offset + s.span, {}});
        continue;
      }
      stripmarks(v);
      if (v != s.secondText) {
        auto pos = s.offset + 9;
        pos += 4 + at(c.statements, pos);
        auto end = pos + 4 + at(c.statements, pos);
        check(end <= s.offset + s.span, "模板备注越界");
        edits.push_back(
            {pos, end, field(text::EncodeFromUtf8(v, cs), !v.empty())});
      }
    }
    if (!active && !s.hasCall) {
      edits.push_back({s.offset, s.offset + s.span, {}});
      continue;
    }
    if (vars.empty())
      continue;
    for (auto &[key, op] : vars) {
      string a = text::EncodeFromUtf8("$(" + key + ")", cs);
      for (size_t i = s.offset; i + 5 + a.size() <= s.offset + s.span; ++i) {
        if (c.statements[i] != 0x1a)
          continue;
        auto size = at(c.statements, i + 1);
        if ((size != a.size() && size != a.size() + 1) ||
            i + 5 + size > s.offset + s.span ||
            memcmp(c.statements.data() + i + 5, a.data(), a.size()))
          continue;
        bytes b;
        if (op.kind == 1 || op.kind == 4) {
          u8 tag = op.kind == 4 ? 0x19 : 0x17;
          b.append(&tag, 1);
          double n = stod(op.value.str());
          b.append(&n, 8);
        } else if (op.kind == 2) {
          u8 tag = 0x18;
          b.append(&tag, 1);
          short n = short(atoi(op.value.str().c_str()));
          b.append(&n, 2);
        } else {
          u8 tag = 0x1a;
          b.append(&tag, 1);
          b.append(field(text::EncodeFromUtf8(op.value.str(), cs), true));
        }
        edits.push_back({u32(i), u32(i + 5 + size), move(b)});
        i += 4 + size;
      }
    }
  }
  check(stack.empty(), "模板条件缺少结束标记");
  sort(edits.begin(), edits.end(),
       [](auto &a, auto &b) { return a.begin > b.begin; });
  for (auto &e : edits)
    splice(c, e.begin, e.end, e.v);
}
void control(FormUnit &u, const string &name, const string &v, text::Charset cs,
             bool root) {
  int n = atoi(v.c_str());
  if (name == "名称")
    u.name = v;
  else if (name == "标记")
    u.tag = v;
  else if (name == "备注")
    u.remark = v;
  else if (name == "左边")
    u.left = n;
  else if (name == "顶边")
    u.top = n;
  else if (name == "宽度")
    u.width = n;
  else if (name == "高度")
    u.height = n;
  else if (name == "可视" || name == "禁止") {
    u32 mask = name == "可视" ? 1 : 2;
    if (n)
      u.flags |= mask;
    else
      u.flags &= ~mask;
  } else if ((root && name == "标题") || (!root && name == "内容")) {
    auto &b = u.properties;
    auto ver = at(b, 0);
    size_t pos = root ? 76 : 70;
    if (root) {
      check(ver == 6, "窗口标题存档版本不支持");
    } else
      check((u.dataType >> 16) == 1, "仅支持核心编辑框内容");
    for (int i = 0; i < (root ? 4 : 1); ++i)
      pos += 4 + at(b, pos);
    auto len = at(b, pos);
    check(pos + 4 + len <= b.size(), "属性存档无效");
    bool nul = len && b[pos + 3 + len] == 0;
    replace(b, u32(pos), u32(pos + 4 + len),
            field(text::EncodeFromUtf8(v, cs), nul));
  } else
    throw runtime_error("暂不支持组件属性 " + name);
}
void edit(Project &doc, const Op *ops, size_t count) {
  auto &pg = doc.program;
  auto &res = doc.resource;
  auto &info = doc.userInfo;
  auto cs = static_cast<text::Charset>(doc.systemInfo.charset);
  auto newid = [&](u32 id) {
    return (id & 0xff000000u) | (++pg.allocatedId & 0xffffffu);
  };
  Vars vars;
  for (size_t idx = 0; idx < count; ++idx) {
    const auto &op = ops[idx];
    auto key = op.key.str(), arg = op.arg.str(), v = op.value.str();
    int n = atoi(v.c_str());
    if (op.cmd == 10) {
      vars[key] = op;
      continue;
    }
    if (op.cmd == 11) {
      vars.erase(key);
      continue;
    }
    if (op.cmd == 8) {
      doc.hasUserInfo = true;
      if (!op.item)
        info.programName = v;
      else if (op.item == 1) {
        static constexpr u32 targets[] = {0, 0, 1, 2, 1000, 10000, 11000};
        check(n >= 1 && n <= 6, "错误的程序类型");
        doc.systemInfo.target = static_cast<CompileTarget>(targets[n]);
      } else if (op.item == 2)
        info.programDescription = v;
      else if (op.item == 3)
        sscanf_s(v.c_str(), "%u.%u.%u.%u", &info.major, &info.minor,
                 &info.build, &info.revision);
      else
        pg.programIcon.assign(op.value.p, op.value.n);
      continue;
    }
    if (op.cmd == 9) {
      doc.hasUserInfo = true;
      string *fields[] = {&info.author,   &info.postalCode, &info.address,
                          &info.phone,    &info.fax,        &info.email,
                          &info.homepage, &info.copyright};
      *fields[op.item] = v;
      continue;
    }
    if (op.cmd == 14 || op.cmd == 15) {
      auto &mods = doc.moduleRecords;
      mods.present = true;
      if (op.cmd == 14) {
        ModuleRecord m;
        m.path = key;
        m.name = key.substr(key.find_last_of("/\\") + 1);
        mods.modules.push_back(m);
      } else
        erase_if(mods.modules, [&](auto &m) {
          return m.name == key ||
                 m.path.substr(m.path.find_last_of("/\\") + 1) == key;
        });
      continue;
    }
    if (op.cmd == 1 || op.cmd == 3 || op.cmd == 7) {
      auto it = find_if(pg.handlers.begin(), pg.handlers.end(), [&](auto &h) {
        if (h.name == key)
          return true;
        for (auto &a : pg.assemblies)
          if (a.id == h.assembly && a.name + "." + h.name == key)
            return true;
        return false;
      });
      check(it != pg.handlers.end(), "未找到子程序 " + key);
      auto &c = it->code;
      auto lines = program::DecodeStatements(
          {c.statements.data(), c.statements.size()}, cs);
      check(bool(lines), "无法读取语句表");
      auto [lo, hi] = range(*lines, arg);
      if (op.cmd == 1) {
        auto dest = range(*lines, v).first;
        splice(c, dest, dest, slice(c.statements, lo, hi), pair(lo, hi));
      } else if (op.cmd == 3)
        splice(c, lo, hi, {});
      else
        for (auto &s : *lines)
          if (s.offset == lo)
            remark(c, s, v, cs);
      continue;
    }
    if (op.cmd == 6) {
      auto dot = key.find_last_of('.');
      check(dot != string::npos, "无效的组件属性名称");
      auto path = key.substr(0, dot);
      bool found = false;
      for (auto &form : res.forms)
        for (auto &u : form.units) {
          bool root = &u == form.units.data();
          if ((root && path == form.name) ||
              (!root && path == form.name + "." + u.name)) {
            control(u, key.substr(dot + 1), v, cs, root);
            found = true;
          }
        }
      check(found, "找不到组件 " + path);
      continue;
    }
    bool found = false;
    unordered_set<u32> removed;
    auto apply = [&]<class T>(vector<T> &items, int type, string parent = "") {
      if (op.cmd != 4 && op.item != type)
        return;
      for (auto it = items.begin(); it != items.end();) {
        auto &x = *it;
        if (op.cmd == 4 ? x.remark.find("$(" + key + ")") == string::npos
                        : !(key == x.name || key == parent + "." + x.name)) {
          ++it;
          continue;
        }
        found = true;
        if (op.cmd == 2 || op.cmd == 4) {
          removed.insert(x.id);
          it = items.erase(it);
          continue;
        }
        if (op.cmd == 0) {
          check(!arg.empty() && none_of(items.begin(), items.end(),
                                        [&](auto &y) { return y.name == arg; }),
                "程序项重名");
          if constexpr (is_same_v<T, Form> || is_same_v<T, Assembly>)
            throw runtime_error("暂不支持复制完整窗口或程序集");
          T copy = x;
          copy.id = newid(x.id);
          copy.name = arg;
          if constexpr (is_same_v<T, FormUnit>)
            copy.childIds.clear();
          if constexpr (is_same_v<T, Handler>) {
            check(copy.localVariables.empty() && copy.argumentVariables.empty(),
                  "复制子程序需要重新分配参数 ID");
            for (auto &a : pg.assemblies)
              if (a.id == copy.assembly)
                a.members.push_back(copy.id);
          }
          if constexpr (is_same_v<T, Variable>)
            copy.rawBody.clear();
          items.push_back(move(copy));
          break;
        }
        if (op.prop == 1)
          x.name = v;
        else if (op.prop == 2)
          x.remark = v;
        else if constexpr (is_same_v<T, Variable>) {
          if (op.prop == 4)
            x.type = n ? 0x80000000u | u32(n) << 8 | 1 : 0;
          else if (op.prop >= 6 && op.prop <= 9) {
            u32 bit = 1u << (op.prop - 6);
            x.flags = n ? x.flags | bit : x.flags & ~bit;
          } else
            throw runtime_error("不支持的变量属性");
        } else if constexpr (is_same_v<T, ResourceConstant>) {
          if (op.prop == 9)
            x.hidden = !n;
          else if (op.prop == 3) {
            auto &z = x.decodedValue;
            using K = ConstantValue::Kind;
            if (op.kind == 1) {
              z.kind = K::Number;
              z.number = stod(v);
            } else if (op.kind == 2) {
              z.kind = K::Boolean;
              z.booleanRaw = n;
            } else if (op.kind == 3) {
              z.kind = K::Binary;
              z.binary.assign(op.value.p, op.value.n);
            } else {
              z.kind = K::Text;
              z.text = v;
            }
          } else
            throw runtime_error("不支持的常量属性");
        } else if constexpr (is_same_v<T, DllCommand>) {
          if (op.prop == 11)
            x.library = v;
          else if (op.prop == 12)
            x.api = v;
          else if (op.prop == 4)
            x.returnType = n;
          else if (op.prop == 9)
            x.flags = (x.flags & ~1u) | !!n;
          else
            throw runtime_error("不支持的 DLL 属性");
        } else if constexpr (is_same_v<T, Handler>) {
          if (op.prop == 4)
            x.resultType = n;
          else if (op.prop == 9)
            x.flags = (x.flags & ~8u) | (!!n << 3);
          else if (op.prop == 10)
            x.flags = (x.flags & ~1u) | !!n;
          else
            throw runtime_error("不支持的子程序属性");
        } else if constexpr (is_same_v<T, DataType>) {
          if (op.prop == 9)
            x.flags = (x.flags & ~1u) | !!n;
          else
            throw runtime_error("不支持的类型属性");
        } else
          throw runtime_error("不支持的程序项属性");
        if constexpr (is_same_v<T, Variable>)
          x.rawBody.clear();
        ++it;
      }
    };
    apply(pg.assemblies, 1);
    apply(pg.globals, 4);
    apply(pg.dataTypes, 64);
    apply(pg.dllCommands, 256);
    apply(res.constants, 4096);
    apply(res.forms, 1024);
    for (auto &a : pg.assemblies)
      apply(a.variableList, 8, a.name);
    for (auto &h : pg.handlers) {
      apply(h.localVariables, 16, h.name);
      apply(h.argumentVariables, 32, h.name);
    }
    for (auto &d : pg.dataTypes)
      apply(d.memberList, 128, d.name);
    for (auto &d : pg.dllCommands)
      apply(d.parameterList, 512, d.name);
    for (auto &a : pg.assemblies)
      if (key.starts_with(a.name + ".")) {
        key.erase(0, a.name.size() + 1);
        break;
      }
    apply(pg.handlers, 2);
    erase_if(pg.handlers,
             [&](auto &h) { return removed.contains(h.assembly); });
    for (auto &a : pg.assemblies)
      erase_if(a.members, [&](auto id) { return removed.contains(id); });
    for (auto &f : res.forms) {
      auto prior = f.units.size() + f.menus.size();
      apply(f.units, 2048, f.name);
      apply(f.menus, 2048, f.name);
      if (prior != f.units.size() + f.menus.size())
        f.itemOrder.clear();
      for (auto &u : f.units) {
        erase_if(u.childIds, [&](auto id) { return removed.contains(id); });
        erase_if(u.events,
                 [&](auto &e) { return removed.contains(e.handlerId); });
      }
    }
    if (op.cmd != 4 && op.cmd != 2)
      check(found, "未找到程序项 " + key);
  }
  for (auto &h : pg.handlers) {
    stripmarks(h.remark);
    expand(h.code, vars, cs);
  }
  for (auto &f : res.forms) {
    stripmarks(f.remark);
    for (auto &u : f.units)
      stripmarks(u.remark);
  }
}
} // namespace
extern "C" bool ew_render(Part input, const Op *ops, size_t count, void *ctx,
                          void (*save)(void *, Part)) noexcept {
  try {
    auto project = LoadProjectBytes({input.p, input.n});
    check(project && project->hasProgram, "模板不是有效的易语言源程序");
    if (count)
      edit(*project, ops, count);
    WriteProjectOptions options;
    options.rebuildVariableTables = count != 0;
    options.rebuildConstantValues = count != 0;
    auto data = WriteProjectBytes(*project, options);
    check(bool(LoadProjectBytes({data.data(), data.size()})),
          "写出程序未通过回读检查");
    save(ctx, {data.data(), data.size()});
    return true;
  } catch (const std::exception &e) {
    save(ctx, {(const u8 *)e.what(), strlen(e.what())});
    return false;
  } catch (...) {
    const char *s = "无法处理模板程序";
    save(ctx, {(const u8 *)s, strlen(s)});
    return false;
  }
}
