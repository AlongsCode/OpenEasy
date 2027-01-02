#include "test_easy_lang_harness.hpp"

#include "eobjparse/sections/conditional_flow.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace easy_lang_test {

namespace {

// Minimal self-contained JSON reader for spec/easy_conformance/manifest.json
struct MiniJson {
    enum class Kind : uint8_t { Null, Bool, Int, String, Array, Object };
    Kind kind = Kind::Null;
    bool bool_val = false;
    int64_t int_val = 0;
    std::string str_val;
    std::vector<MiniJson> arr_val;
    std::map<std::string, MiniJson> obj_val;

    const MiniJson* get(const std::string& key) const {
        if (kind != Kind::Object) return nullptr;
        auto it = obj_val.find(key);
        return (it != obj_val.end()) ? &it->second : nullptr;
    }

    std::string str_or(const std::string& key, std::string_view def = {}) const {
        const MiniJson* v = get(key);
        return (v && v->kind == Kind::String) ? v->str_val : std::string(def);
    }

    bool bool_or(const std::string& key, bool def = false) const {
        const MiniJson* v = get(key);
        return (v && v->kind == Kind::Bool) ? v->bool_val : def;
    }

    int64_t int_or(const std::string& key, int64_t def = -1) const {
        const MiniJson* v = get(key);
        return (v && v->kind == Kind::Int) ? v->int_val : def;
    }
};

class MiniJsonParser {
public:
    explicit MiniJsonParser(std::string_view src) : src_(src) {
        if (src_.size() >= 3u &&
            static_cast<unsigned char>(src_[0]) == 0xEFu &&
            static_cast<unsigned char>(src_[1]) == 0xBBu &&
            static_cast<unsigned char>(src_[2]) == 0xBFu) {
            pos_ = 3u;
        }
    }

    bool parse(MiniJson& out) {
        skip_ws();
        if (!parse_value(out)) return false;
        skip_ws();
        return pos_ == src_.size();
    }

private:
    std::string_view src_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < src_.size() &&
               (src_[pos_] == ' ' || src_[pos_] == '\t' || src_[pos_] == '\r' || src_[pos_] == '\n')) {
            ++pos_;
        }
    }

    bool parse_value(MiniJson& out) {
        skip_ws();
        if (pos_ >= src_.size()) return false;
        const char c = src_[pos_];
        if (c == '{') return parse_object(out);
        if (c == '[') return parse_array(out);
        if (c == '"') {
            out = MiniJson{};
            out.kind = MiniJson::Kind::String;
            return parse_string(out.str_val);
        }
        if (src_.substr(pos_).starts_with("true")) {
            pos_ += 4;
            out = MiniJson{};
            out.kind = MiniJson::Kind::Bool;
            out.bool_val = true;
            return true;
        }
        if (src_.substr(pos_).starts_with("false")) {
            pos_ += 5;
            out = MiniJson{};
            out.kind = MiniJson::Kind::Bool;
            out.bool_val = false;
            return true;
        }
        if (src_.substr(pos_).starts_with("null")) {
            pos_ += 4;
            out = MiniJson{};
            out.kind = MiniJson::Kind::Null;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return parse_int(out);
        return false;
    }

    bool parse_int(MiniJson& out) {
        bool neg = false;
        if (src_[pos_] == '-') {
            neg = true;
            ++pos_;
        }
        if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') return false;
        int64_t val = 0;
        while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
            val = val * 10 + (src_[pos_] - '0');
            ++pos_;
        }
        out = MiniJson{};
        out.kind = MiniJson::Kind::Int;
        out.int_val = neg ? -val : val;
        return true;
    }

    bool parse_string(std::string& out) {
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                const char esc = src_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"');  break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/');  break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > src_.size()) return false;
                        uint32_t cp = 0;
                        for (int k = 0; k < 4; ++k) {
                            const char h = src_[pos_++];
                            uint32_t d = 0;
                            if (h >= '0' && h <= '9') d = static_cast<uint32_t>(h - '0');
                            else if (h >= 'a' && h <= 'f') d = static_cast<uint32_t>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') d = static_cast<uint32_t>(h - 'A' + 10);
                            else return false;
                            cp = (cp << 4u) | d;
                        }
                        if (cp <= 0x7Fu) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp <= 0x7FFu) {
                            out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
                            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        } else {
                            out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
                            out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
                            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        }
                        break;
                    }
                    default:
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parse_array(MiniJson& out) {
        ++pos_; // '['
        out = MiniJson{};
        out.kind = MiniJson::Kind::Array;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (pos_ < src_.size()) {
            MiniJson elem;
            if (!parse_value(elem)) return false;
            out.arr_val.push_back(std::move(elem));
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < src_.size() && src_[pos_] == ']') {
                ++pos_;
                return true;
            }
            return false;
        }
        return false;
    }

    bool parse_object(MiniJson& out) {
        ++pos_; // '{'
        out = MiniJson{};
        out.kind = MiniJson::Kind::Object;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return true;
        }
        while (pos_ < src_.size()) {
            skip_ws();
            std::string key;
            if (!parse_string(key)) return false;
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') return false;
            ++pos_;
            MiniJson val;
            if (!parse_value(val)) return false;
            out.obj_val.emplace(std::move(key), std::move(val));
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < src_.size() && src_[pos_] == '}') {
                ++pos_;
                return true;
            }
            return false;
        }
        return false;
    }
};

std::filesystem::path locate_conformance_dir() {
    auto find_under = [](const std::filesystem::path& root) -> std::filesystem::path {
        const auto easy_dir = root / "spec" / "easy_conformance";
        if (std::filesystem::is_regular_file(easy_dir / "manifest.json")) {
            return easy_dir;
        }
        const auto legacy_dir = root / "spec" / "e26_conformance";
        if (std::filesystem::is_regular_file(legacy_dir / "manifest.json")) {
            return legacy_dir;
        }
        return {};
    };
    if (const char* env_root = std::getenv("OPENEASY_REPO_ROOT"); env_root && *env_root != '\0') {
        if (auto found = find_under(easy_lang::utf8_to_fs_path(env_root)); !found.empty()) {
            return found;
        }
    }
    std::filesystem::path cur = std::filesystem::path(__FILE__).parent_path();
    for (int i = 0; i < 6 && !cur.empty(); ++i) {
        if (auto found = find_under(cur); !found.empty()) {
            return found;
        }
        cur = cur.parent_path();
    }
    return {};
}

easy_lang::EzFileKind parse_file_kind_str(std::string_view name) {
    using namespace easy_lang;
    if (name == "Class") return EzFileKind::Class;
    if (name == "WindowAssembly") return EzFileKind::WindowAssembly;
    if (name == "Globals") return EzFileKind::Globals;
    if (name == "DataTypes") return EzFileKind::DataTypes;
    if (name == "Constants") return EzFileKind::Constants;
    if (name == "ExternalLibrary") return EzFileKind::ExternalLibrary;
    if (name == "UiDsl") return EzFileKind::UiDsl;
    if (name == "UiJson") return EzFileKind::UiJson;
    return EzFileKind::Assembly;
}

bool eval_cond_flow_for_target(std::string_view content,
                               eobjparse::sections::MacroTarget target,
                               std::vector<std::string>& out_active_lines,
                               std::string* out_err = nullptr) {
    using namespace eobjparse::sections;
    CompileConditions cc;
    cc.target = target;
    ConditionalFlow flow;
    out_active_lines.clear();
    for (const auto& raw : split_lines_utf8(content)) {
        const auto consumed = flow.consume(raw, cc, 0);
        if (!consumed) {
            if (out_err) *out_err = consumed.error();
            return false;
        }
        if (!*consumed && flow.active()) {
            const std::string_view t = trim_line_sv(raw);
            if (!t.empty()) out_active_lines.emplace_back(t);
        }
    }
    if (!flow.empty()) {
        if (out_err) *out_err = "条件判断块未闭合";
        return false;
    }
    return true;
}

} // namespace

// 统一条件编译表达式（前缀 '!' / '！' / '非' 与旧式 '=假' 互通、宏名边界保护与 ez_decl_parser 透传）
void test_conditional_compilation_unification() {
    using namespace easy_lang;
    using namespace eobjparse::sections;

    // 1. ConditionalFlow 统一求值：!ANDROID / ！ANDROID / 非 ANDROID / ANDROID=假 / 复合嵌套
    {
        const std::string src =
            ".条件判断开始 (!ANDROID 且 WINDOWS)\n"
            "平台 ＝ “win-not-android”\n"
            ".条件判断 (非 WINDOWS 且 非 LINUX)\n"
            "平台 ＝ “mobile-branch”\n"
            ".条件默认\n"
            "平台 ＝ “other”\n"
            ".条件判断结束\n"
            ".条件判断开始 (！ANDROID)\n"
            "全角非 ＝ 真\n"
            ".条件判断结束\n"
            ".条件判断开始 (ANDROID=假)\n"
            "兼容假 ＝ 真\n"
            ".条件判断结束\n";

        std::vector<std::string> win_lines, android_lines, linux_lines;
        std::string err;
        CHECK(eval_cond_flow_for_target(src, MacroTarget{.windowsX64 = true}, win_lines, &err));
        CHECK(std::find(win_lines.begin(), win_lines.end(), "平台 ＝ “win-not-android”") != win_lines.end());
        CHECK(std::find(win_lines.begin(), win_lines.end(), "全角非 ＝ 真") != win_lines.end());
        CHECK(std::find(win_lines.begin(), win_lines.end(), "兼容假 ＝ 真") != win_lines.end());

        CHECK(eval_cond_flow_for_target(src, MacroTarget{.androidArm64 = true}, android_lines, &err));
        CHECK(android_lines.size() == 1u && android_lines[0] == "平台 ＝ “mobile-branch”");

        CHECK(eval_cond_flow_for_target(src, MacroTarget{.linuxX64 = true}, linux_lines, &err));
        CHECK(std::find(linux_lines.begin(), linux_lines.end(), "平台 ＝ “other”") != linux_lines.end());
        CHECK(std::find(linux_lines.begin(), linux_lines.end(), "全角非 ＝ 真") != linux_lines.end());
        CHECK(std::find(linux_lines.begin(), linux_lines.end(), "兼容假 ＝ 真") != linux_lines.end());
    }

    // 2. 自定义宏名边界保护（“非常量”不得被切分为 “非” + “常量”）与双重否定
    {
        CompileConditions cc;
        cc.present = true;
        cc.activeIndex = 0;
        cc.labels = {"默认"};
        cc.macros = {"非常量, PRO"};
        cc.target = MacroTarget{.windowsX64 = true};

        ConditionalFlow flow;
        std::vector<std::string> active;
        const std::string src =
            ".条件判断开始 (非常量 且 !!PRO)\n"
            "命中非常量 ＝ 1\n"
            ".条件判断结束\n"
            ".条件判断开始 (非 非常量)\n"
            "不应命中 ＝ 1\n"
            ".条件判断结束\n"
            ".条件判断开始 (非 (ANDROID 或 LINUX))\n"
            "命中非移动非Linux ＝ 1\n"
            ".条件判断结束\n";
        for (const auto& raw : split_lines_utf8(src)) {
            const auto consumed = flow.consume(raw, cc, 0);
            CHECK(consumed.has_value());
            if (consumed && !*consumed && flow.active()) {
                const auto t = trim_line_sv(raw);
                if (!t.empty()) active.emplace_back(t);
            }
        }
        CHECK(flow.empty() && active.size() == 2u &&
              active[0] == "命中非常量 ＝ 1" && active[1] == "命中非移动非Linux ＝ 1");
    }

    // 3. load_ez_project_for_compile 原样保留 .条件判断开始 / .条件判断 / .条件默认 / .条件判断结束
    {
        const auto tag = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        const auto tmp = std::filesystem::temp_directory_path() / ("easy_lang_cond_load_" + tag);
        std::error_code ec;
        std::filesystem::remove_all(tmp, ec);
        write_file_utf8(tmp / "cond.eproj",
                        R"({"standard":"easy","name":"CondTest","target":"WinConsole","entry":{"subprogram":"_启动子程序"},"libraries":["ert"]})");
        write_file_utf8(tmp / "src" / "main.ez",
                        ".版本 2\n.程序集 启动\n.子程序 _启动子程序, 整数型, 公开\n"
                        "    .条件判断开始 (!ANDROID)\n"
                        "    返回 (1)\n"
                        "    .条件判断 (非 WINDOWS)\n"
                        "    返回 (2)\n"
                        "    .条件默认\n"
                        "    返回 (0)\n"
                        "    .条件判断结束\n");
        EzCompileLoadResult lr;
        EzCompileLoadOptions opts;
        opts.require_manifest = true;
        CHECK(load_ez_project_for_compile(tmp / "cond.eproj", lr, opts) && lr.ok);
        CHECK(lr.project.program.handlers.size() == 1u && !lr.project.program.handlers[0].code.statements.empty());
        std::filesystem::remove_all(tmp, ec);
    }
}

// 共享 Easy 合规语料回归（优先加载 spec/easy_conformance，回退 spec/e26_conformance，覆盖 shared 与 desktop 用例）
void test_easy_conformance_corpus() {
    using namespace easy_lang;
    const auto conformance_dir = locate_conformance_dir();
    CHECK(!conformance_dir.empty());
    if (conformance_dir.empty()) return;

    bool read_ok = false;
    const std::string manifest_text = read_file_utf8(conformance_dir / "manifest.json", &read_ok);
    CHECK(read_ok && !manifest_text.empty());

    MiniJson manifest;
    MiniJsonParser parser(manifest_text);
    CHECK(parser.parse(manifest));
    CHECK(is_supported_project_standard(manifest.str_or("standard")));
    if (const std::string ed = manifest.str_or("edition"); !ed.empty()) {
        CHECK(language_edition_from_string(ed).has_value());
    }

    const MiniJson* cases_arr = manifest.get("cases");
    CHECK(cases_arr != nullptr && cases_arr->kind == MiniJson::Kind::Array && !cases_arr->arr_val.empty());
    if (!cases_arr) return;

    size_t executed = 0;
    size_t shared_executed = 0;
    size_t desktop_executed = 0;

    for (const auto& c : cases_arr->arr_val) {
        const std::string id = c.str_or("id");
        const std::string stage = c.str_or("stage");
        const std::string capability = c.str_or("capability");
        const std::string expect = c.str_or("expect");
        const std::string rel_file = c.str_or("file");
        const bool expect_pass = (expect == "pass");

        if (capability != "shared" && capability != "desktop") {
            continue;
        }
        ++executed;
        if (capability == "shared") ++shared_executed;
        else ++desktop_executed;

        bool file_ok = false;
        const std::string content = read_file_utf8(conformance_dir / utf8_to_fs_path(rel_file), &file_ok);
        CHECK(file_ok);
        if (!file_ok) continue;

        if (stage == "lex") {
            const LexResult lr = lex_source(content);
            CHECK(lr.ok == expect_pass);
            if (!expect_pass) {
                CHECK(!lr.diagnostics.empty());
            } else {
                if (const MiniJson* exp_strs = c.get("expected_strings");
                    exp_strs && exp_strs->kind == MiniJson::Kind::Array) {
                    for (const auto& sv : exp_strs->arr_val) {
                        const bool found = std::any_of(lr.tokens.begin(), lr.tokens.end(), [&](const Token& t) {
                            return t.kind == TokenKind::String && t.text == sv.str_val;
                        });
                        if (!found) {
                            std::cerr << "[conformance] case " << id << " missing string literal: " << sv.str_val << "\n";
                        }
                        CHECK(found);
                    }
                }
                if (const MiniJson* exp_ids = c.get("expected_idents");
                    exp_ids && exp_ids->kind == MiniJson::Kind::Array) {
                    for (const auto& iv : exp_ids->arr_val) {
                        const bool found = std::any_of(lr.tokens.begin(), lr.tokens.end(), [&](const Token& t) {
                            return t.kind == TokenKind::Ident && t.text == iv.str_val;
                        });
                        if (!found) {
                            std::cerr << "[conformance] case " << id << " missing ident: " << iv.str_val << "\n";
                        }
                        CHECK(found);
                    }
                }
            }
        } else if (stage == "decl") {
            EzManifest m;
            m.name = id;
            const EzFileKind fkind = parse_file_kind_str(c.str_or("file_kind", "Assembly"));
            const auto skel = parse_ez_declarations(m, {{rel_file, fkind, content}});
            CHECK(skel.ok == expect_pass);
            if (expect_pass) {
                if (const int64_t eg = c.int_or("expected_globals"); eg >= 0) {
                    CHECK(static_cast<int64_t>(skel.project.program.globals.size()) == eg);
                }
                if (const int64_t edt = c.int_or("expected_datatypes"); edt >= 0) {
                    CHECK(static_cast<int64_t>(skel.project.program.dataTypes.size()) == edt);
                }
                if (const int64_t eh = c.int_or("expected_handlers"); eh >= 0) {
                    CHECK(static_cast<int64_t>(skel.project.program.handlers.size()) == eh);
                }
                if (const int64_t ec = c.int_or("expected_constants"); ec >= 0) {
                    CHECK(static_cast<int64_t>(skel.project.resource.constants.size()) == ec);
                }
                if (const int64_t ed = c.int_or("expected_dlls"); ed >= 0) {
                    CHECK(static_cast<int64_t>(skel.project.program.dllCommands.size()) == ed);
                }
                if (const int64_t ea = c.int_or("expected_attrs"); ea >= 0) {
                    CHECK(static_cast<int64_t>(skel.project.extendedAttributes.entries.size()) == ea);
                }
            } else {
                const std::string exp_code = c.str_or("expected_error_code");
                if (!exp_code.empty()) {
                    CHECK(!skel.diagnostics.empty() && skel.diagnostics[0].code == exp_code);
                }
            }
        } else if (stage == "parse") {
            const LexResult lr = lex_source(content);
            EzManifest m;
            m.name = id;
            const EzFileKind fkind = parse_file_kind_str(c.str_or("file_kind", "Assembly"));
            const auto skel = parse_ez_declarations(m, {{rel_file, fkind, content}});

            bool body_ok = lr.ok && skel.ok;
            std::string body_err;
            if (body_ok) {
                size_t handler_idx = 0;
                std::vector<std::string> cur_body;
                bool in_handler = false;
                auto flush_handler = [&]() {
                    if (!in_handler) return;
                    ConformanceStatementEnv env;
                    if (handler_idx < skel.project.program.handlers.size()) {
                        const auto& h = skel.project.program.handlers[handler_idx];
                        for (const auto& p : h.argumentVariables) env.register_var(p.name, p.type);
                        for (const auto& lv : h.localVariables) env.register_var(lv.name, lv.type);
                    }
                    if (!compile_stmt_lines_sequence(cur_body, env, false, &body_err)) {
                        body_ok = false;
                    }
                    cur_body.clear();
                    ++handler_idx;
                };
                for (const auto& raw : split_lines_utf8(content)) {
                    const std::string_view t = trim_line_sv(raw);
                    if (t.empty() || t.starts_with("'") || t.starts_with("//")) continue;
                    if (t.starts_with(".子程序")) {
                        flush_handler();
                        in_handler = true;
                        continue;
                    }
                    if (t.starts_with(".版本") || t.starts_with(".程序集") || t.starts_with(".类") ||
                        t.starts_with(".参数") || t.starts_with(".局部变量") || t.starts_with(".属性")) {
                        continue;
                    }
                    if (in_handler) cur_body.push_back(raw);
                }
                flush_handler();
            }
            if (body_ok != expect_pass) {
                std::cerr << "[conformance] parse case " << id << " mismatch (expect_pass="
                          << expect_pass << ", actual=" << body_ok << ", err=" << body_err << ")\n";
            }
            CHECK(body_ok == expect_pass);
        } else if (stage == "stmt") {
            ConformanceStatementEnv env;
            std::string stmt_err;
            const bool fallible = c.bool_or("handler_is_fallible", false);
            const bool ok = compile_stmt_lines_sequence(split_lines_utf8(content), env, fallible, &stmt_err);
            if (ok != expect_pass) {
                std::cerr << "[conformance] stmt case " << id << " mismatch (expect_pass="
                          << expect_pass << ", actual=" << ok << ", err=" << stmt_err << ")\n";
            }
            CHECK(ok == expect_pass);
        } else if (stage == "cond") {
            std::vector<std::string> active_android;
            std::vector<std::string> active_win64;
            std::string err_a, err_w;
            const bool ok_a = eval_cond_flow_for_target(
                content, eobjparse::sections::MacroTarget{.androidArm64 = true}, active_android, &err_a);
            const bool ok_w = eval_cond_flow_for_target(
                content, eobjparse::sections::MacroTarget{.windowsX64 = true}, active_win64, &err_w);
            const bool ok = ok_a && ok_w;
            if (ok != expect_pass) {
                std::cerr << "[conformance] cond case " << id << " mismatch (expect_pass="
                          << expect_pass << ", actual=" << ok << ", err_a=" << err_a << ", err_w=" << err_w << ")\n";
            }
            CHECK(ok == expect_pass);
            if (expect_pass) {
                if (const MiniJson* exp_a = c.get("expected_active_android");
                    exp_a && exp_a->kind == MiniJson::Kind::Array) {
                    for (const auto& s : exp_a->arr_val) {
                        CHECK(std::find(active_android.begin(), active_android.end(), s.str_val) != active_android.end());
                    }
                }
                if (const MiniJson* exp_na = c.get("expected_active_non_android");
                    exp_na && exp_na->kind == MiniJson::Kind::Array) {
                    for (const auto& s : exp_na->arr_val) {
                        CHECK(std::find(active_win64.begin(), active_win64.end(), s.str_val) != active_win64.end());
                    }
                }
            }
        } else if (stage == "ui_dsl") {
            const auto j1 = eui_to_json(content);
            if (j1.ok != expect_pass) {
                std::cerr << "[conformance] ui_dsl case " << id << " mismatch (expect_pass="
                          << expect_pass << ", actual=" << j1.ok << ", err=" << j1.error << ")\n";
            }
            CHECK(j1.ok == expect_pass);
            if (expect_pass) {
                const auto e2 = json_to_eui(j1.output);
                const auto j2 = eui_to_json(e2.output);
                CHECK(e2.ok && j2.ok && ui_json_structurally_equal(j1.output, j2.output));
            }
        } else {
            std::cerr << "[conformance] unknown stage: " << stage << "\n";
            CHECK(false);
        }
    }

    CHECK(shared_executed >= 28u);
    CHECK(desktop_executed >= 12u);
    CHECK(executed >= 40u);
    std::cout << "easy_lang conformance (" << fs_path_to_utf8(conformance_dir.filename())
              << "): executed " << executed
              << " cases (shared=" << shared_executed << ", desktop=" << desktop_executed << ")\n";
}

} // namespace easy_lang_test
