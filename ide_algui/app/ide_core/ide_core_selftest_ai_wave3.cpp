#include "ide_core_selftest_common.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_ai_agent.hpp"
#include "ide_core/ide_ai_client.hpp"
#include "ide_core/ide_ai_mcp.hpp"
#include "ide_core/ide_build_service.hpp"
#include "ide_core/ide_ez_project_io.hpp"
#include "ide_core/ide_plugin_contributes.hpp"
#include "ide_core/ide_settings.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include <edk/lib_package.hpp>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <yyjson.h>

namespace easycore_ide::core_selftest {

void run_core_tests_ai_wave3(CoreTestContext& ctx) {
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;
    auto req = [&](bool cond, const char* what) { ctx.req(cond, what); };
    const fs::path& tmp = ctx.tmp;
    const SdkMetadataIndex& sdk = ctx.sdk;
    const CoreLibGuard& core_lib = ctx.core_lib;
    const CoreLibGuard& win32_lib = ctx.win32_lib;
    std::error_code ec;

    auto make_json_args = [](std::initializer_list<std::pair<const char*, std::string>> kvs) {
        yyjson_mut_doc* d = yyjson_mut_doc_new(nullptr);
        yyjson_mut_val* r = yyjson_mut_obj(d);
        yyjson_mut_doc_set_root(d, r);
        for (const auto& [k, v] : kvs) yyjson_mut_obj_add_strncpy(d, r, k, v.data(), v.size());
        char* s = yyjson_mut_write(d, 0, nullptr);
        std::string out = s ? s : "{}";
        if (s) std::free(s);
        yyjson_mut_doc_free(d);
        return out;
    };

    // AI 配置持久化、钳制、URL 安全校验与 CRLF api_key 拦截
    {
        const std::string cfg = fs_path_to_utf8(tmp / "ai_settings.json");
        IdeEditorSettings ed_in; ed_in.font_size = 15; ed_in.color_scheme = "ocean_blue";
        IdeAiSettings ai_in;
        ai_in.protocol = "anthropic"; ai_in.base_url = "  https://api.anthropic.com/v1  ";
        ai_in.api_key = "sk-ant-test"; ai_in.model = "claude-sonnet-4-5";
        ai_in.reasoning_effort = "high";
        ai_in.max_turns = 2500; ai_in.temperature = -0.5; ai_in.auto_check = false;
        std::string serr;
        req(save_ide_editor_settings(ed_in, &serr, cfg) && save_ide_ai_settings(ai_in, &serr, cfg), "保存 AI 配置");
        const auto ai_out = load_ide_ai_settings(cfg);
        const auto ed_out = load_ide_editor_settings(cfg);
        req(ai_out.protocol == "anthropic" && ai_out.base_url == "https://api.anthropic.com/v1" &&
            ai_out.max_turns == 1000 && ai_out.reasoning_effort == "high" &&
            std::fabs(ai_out.temperature) < 1e-6 &&
            ed_out.font_size == 15 && ed_out.color_scheme == "ocean_blue",
            "AI 配置往返钳制（含 maxTurns 1000 与 reasoningEffort）且保留现有配置节");

        IdeAiSettings bad = ai_in;
        bad.api_key = "sk-abc\r\nX-Injected: evil";
        AiCompletionRequest bad_req; bad_req.settings = bad;
        bad_req.messages.push_back({AiMessageRole::User, "hi", "", {}, "", ""});
        std::string cmsg;
        req(!save_ide_ai_settings(bad, &serr, fs_path_to_utf8(tmp / "ai_bad.json")) &&
            resolve_effective_ai_api_key(bad).empty() &&
            !stream_ai_completion(bad_req).ok && !test_ai_connection(bad, cmsg),
            "含 CRLF 的 api_key 在保存/解析/请求/测连全拦截");

        const auto ep_oa = resolve_ai_endpoint("https://api.deepseek.com/v1/", AiProtocol::OpenAiCompat);
        const auto ep_an = resolve_ai_endpoint("https://api.anthropic.com", AiProtocol::Anthropic);
        const auto ep_rs = resolve_ai_endpoint("https://api.openai.com/v1/", AiProtocol::OpenAiResponses);
        const auto ep_rs2 = resolve_ai_endpoint("https://api.openai.com", AiProtocol::OpenAiResponses);
        const auto ep_rs3 = resolve_ai_endpoint("https://proxy.example.com/openai/responses", AiProtocol::OpenAiResponses);
        const auto ep_v6 = resolve_ai_endpoint("http://[::1]:8080/v1", AiProtocol::Anthropic);
        const auto ep_q = resolve_ai_endpoint("https://api.example.com/v1?key=secret#frag", AiProtocol::OpenAiCompat);
        req(ep_oa.valid && ep_oa.path == "/v1/chat/completions" &&
            ep_an.valid && ep_an.path == "/v1/messages" &&
            ep_rs.valid && ep_rs.path == "/v1/responses" &&
            ep_rs2.valid && ep_rs2.path == "/v1/responses" &&
            ep_rs3.valid && ep_rs3.path == "/openai/responses" &&
            parse_ai_protocol("openai_responses") == AiProtocol::OpenAiResponses &&
            parse_ai_protocol("responses") == AiProtocol::OpenAiResponses &&
            std::string(ai_protocol_name(AiProtocol::OpenAiResponses)) == "openai_responses" &&
            ep_v6.valid && !ep_v6.is_https && ep_v6.host == "::1" &&
            ep_q.valid && ep_q.display_url == "https://api.example.com/v1/chat/completions" &&
            ep_q.full_url == "https://api.example.com/v1/chat/completions?key=secret" &&
            !resolve_ai_endpoint("http://api.openai.com/v1", AiProtocol::OpenAiCompat).valid &&
            !resolve_ai_endpoint("http://localhost.evil.com/v1", AiProtocol::OpenAiCompat).valid &&
            !resolve_ai_endpoint("https://u:p@api.openai.com/v1", AiProtocol::OpenAiCompat).valid,
            "AI 端点后缀规范化、Responses 路由、环回放行、query 脱敏与 SSRF/明文拒绝");

        IdeAiSettings rs_cfg = ai_in;
        rs_cfg.protocol = "responses";
        const std::string rs_cfg_path = fs_path_to_utf8(tmp / "ai_responses.json");
        req(save_ide_ai_settings(rs_cfg, &serr, rs_cfg_path) &&
            load_ide_ai_settings(rs_cfg_path).protocol == "openai_responses",
            "Responses 协议配置持久化与别名规范化");
    }

    // OpenAI & Anthropic 请求构造与跨分片 UTF-8 SSE 流式解析 + 非流式兜底
    {
        AiCompletionRequest oa_req;
        oa_req.settings.protocol = "openai_compat"; oa_req.settings.model = "deepseek-chat";
        oa_req.tools = builtin_ai_tool_definitions();
        oa_req.messages = {
            {AiMessageRole::System, "系统", "", {}, "", ""},
            {AiMessageRole::Assistant, "", "", {{"c1", "get_project_overview", "{}"}}, "", ""},
            {AiMessageRole::Tool, R"({"ok":true})", "", {}, "c1", "get_project_overview"},
        };
        std::string err;
        const std::string oa_body = build_ai_request_body_json(oa_req, &err);
        std::string s_txt, s_rsn;
        AiStreamCallbacks cb;
        cb.on_text_delta = [&](std::string_view s) { s_txt.append(s); };
        cb.on_reasoning_delta = [&](std::string_view s) { s_rsn.append(s); };
        AiSseStreamParser oa_p(AiProtocol::OpenAiCompat, cb);
        const std::string oa_s =
            "data: {\"choices\":[{\"delta\":{\"reasoning_content\":\"检查\",\"content\":\"你好，\"},\"finish_reason\":null}]}\r\n\r\n"
            "data: {\"choices\":[{\"delta\":{\"content\":\"咖啡。\"},\"finish_reason\":null}]}\n\n"
            "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"ca\",\"type\":\"function\",\"function\":{\"name\":\"search_sdk\",\"arguments\":\"{\\\"q\\\":\\\"\"}}]},\"finish_reason\":null}]}\n\n"
            "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\"单击\\\"}\"}}]},\"finish_reason\":\"tool_calls\"}]}\r\n\r\n"
            "data: [DONE]\n\n";
        for (size_t i = 0; i < oa_s.size(); i += 7) oa_p.feed(std::string_view(oa_s).substr(i, std::min<size_t>(7, oa_s.size() - i)));
        AiCompletionResponse oa_r;
        req(err.empty() && oa_body.find("\"tool_call_id\":\"c1\"") != std::string::npos &&
            oa_p.finish(oa_r) && oa_r.ok && oa_r.text == "你好，咖啡。" && s_txt == oa_r.text &&
            oa_r.reasoning == "检查" && oa_r.tool_calls.size() == 1 &&
            oa_r.tool_calls[0].arguments_json == R"({"q":"单击"})",
            "OpenAI 请求体与 7 字节切分 SSE/工具增量解析");

        AiCompletionRequest an_req;
        an_req.settings.protocol = "anthropic"; an_req.settings.model = "claude-sonnet-4-5";
        an_req.tools = {oa_req.tools.front()};
        an_req.messages = {
            {AiMessageRole::System, "规约", "", {}, "", ""},
            {AiMessageRole::User, "开始", "", {}, "", ""},
            {AiMessageRole::Assistant, "", "", {{"t1", "get_project_overview", "{}"}, {"t2", "list_skills", "{}"}}, "", ""},
            {AiMessageRole::Tool, R"({"ok":true})", "", {}, "t1", "get_project_overview"},
            {AiMessageRole::Tool, R"({"ok":true})", "", {}, "t2", "list_skills"},
        };
        const std::string an_body = build_ai_request_body_json(an_req, &err);
        AiSseStreamParser an_p(AiProtocol::Anthropic);
        const std::string an_s =
            "event: content_block_start\ndata: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"thinking\",\"thinking\":\"\"}}\n\n"
            "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"thinking_delta\",\"thinking\":\"思考\"}}\n\n"
            "event: content_block_start\ndata: {\"type\":\"content_block_start\",\"index\":1,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}\n\n"
            "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":1,\"delta\":{\"type\":\"text_delta\",\"text\":\"构建页面\"}}\n\n"
            "event: content_block_start\ndata: {\"type\":\"content_block_start\",\"index\":2,\"content_block\":{\"type\":\"tool_use\",\"id\":\"tu1\",\"name\":\"bind_event\",\"input\":{}}}\n\n"
            "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"event\\\":\\\"被单击\\\"}\"}}\n\n"
            "event: message_delta\ndata: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"tool_use\"}}\n\n"
            "event: message_stop\ndata: {\"type\":\"message_stop\"}\n\n";
        for (size_t i = 0; i < an_s.size(); i += 11) an_p.feed(std::string_view(an_s).substr(i, std::min<size_t>(11, an_s.size() - i)));
        AiCompletionResponse an_r, plain_r;
        AiSseStreamParser plain_p(AiProtocol::OpenAiCompat);
        plain_p.feed(R"({"choices":[{"message":{"role":"assistant","content":"普通回复"},"finish_reason":"stop"}]})");
        req(err.empty() && an_body.find("\"tool_result\"") != std::string::npos &&
            an_p.finish(an_r) && an_r.ok && an_r.reasoning == "思考" && an_r.text == "构建页面" &&
            an_r.tool_calls.size() == 1 && an_r.tool_calls[0].arguments_json == R"({"event":"被单击"})" &&
            plain_p.finish(plain_r) && plain_r.ok && plain_r.text == "普通回复" &&
            extract_ai_error_summary(R"({"error":{"message":"Bad key"}})", 401).find("Bad key") != std::string::npos,
            "Anthropic 请求/SSE 与非流式 JSON 兜底");

        // OpenAI Responses API (/v1/responses)：请求体、推理模型温度豁免、5 字节分片 SSE、failed 错误提取与非流式兜底
        AiCompletionRequest rs_req;
        rs_req.settings.protocol = "openai_responses";
        rs_req.settings.model = "gpt-5-codex";
        rs_req.settings.temperature = 0.3;
        rs_req.tools = {oa_req.tools.front()};
        rs_req.messages = {
            {AiMessageRole::System, "系统规约", "", {}, "", ""},
            {AiMessageRole::User, "加个按钮", "", {}, "", ""},
            {AiMessageRole::Assistant, "先看工程", "", {{"call_r1", "get_project_overview", "{}"}}, "", ""},
            {AiMessageRole::Tool, R"({"ok":true})", "", {}, "call_r1", "get_project_overview"},
        };
        const std::string rs_body = build_ai_request_body_json(rs_req, &err);
        AiCompletionRequest rs_temp_req = rs_req;
        rs_temp_req.settings.model = "gpt-4.1";
        const std::string rs_temp_body = build_ai_request_body_json(rs_temp_req, &err);

        std::string rs_txt, rs_rsn;
        AiStreamCallbacks rs_cb;
        rs_cb.on_text_delta = [&](std::string_view s) { rs_txt.append(s); };
        rs_cb.on_reasoning_delta = [&](std::string_view s) { rs_rsn.append(s); };
        AiSseStreamParser rs_p(AiProtocol::OpenAiResponses, rs_cb);
        const std::string rs_s =
            "event: response.reasoning_summary_text.delta\n"
            "data: {\"type\":\"response.reasoning_summary_text.delta\",\"delta\":\"检索\"}\n\n"
            "event: response.reasoning_summary_part.added\n"
            "data: {\"type\":\"response.reasoning_summary_part.added\"}\n\n"
            "event: response.reasoning_summary_text.delta\n"
            "data: {\"type\":\"response.reasoning_summary_text.delta\",\"delta\":\"完成\"}\n\n"
            "event: response.output_text.delta\n"
            "data: {\"type\":\"response.output_text.delta\",\"delta\":\"马上\"}\n\n"
            "event: response.output_text.delta\n"
            "data: {\"type\":\"response.output_text.delta\",\"delta\":\"处理。\"}\n\n"
            "event: response.output_text.done\n"
            "data: {\"type\":\"response.output_text.done\",\"text\":\"马上处理。\"}\n\n"
            "event: response.output_item.added\n"
            "data: {\"type\":\"response.output_item.added\",\"output_index\":1,\"item\":{\"id\":\"fc_9\",\"call_id\":\"call_9\",\"type\":\"function_call\",\"name\":\"search_sdk\",\"arguments\":\"\"}}\n\n"
            "event: response.function_call_arguments.delta\n"
            "data: {\"type\":\"response.function_call_arguments.delta\",\"item_id\":\"fc_9\",\"delta\":\"{\\\"q\\\":\\\"画\"}\n\n"
            "event: response.function_call_arguments.delta\n"
            "data: {\"type\":\"response.function_call_arguments.delta\",\"item_id\":\"fc_9\",\"delta\":\"板\\\"}\"}\n\n"
            "event: response.function_call_arguments.done\n"
            "data: {\"type\":\"response.function_call_arguments.done\",\"item_id\":\"fc_9\",\"arguments\":\"{\\\"q\\\":\\\"画板\\\"}\"}\n\n"
            "event: response.completed\n"
            "data: {\"type\":\"response.completed\",\"response\":{\"status\":\"completed\"}}\n\n";
        for (size_t i = 0; i < rs_s.size(); i += 5) {
            rs_p.feed(std::string_view(rs_s).substr(i, std::min<size_t>(5, rs_s.size() - i)));
        }
        AiCompletionResponse rs_r, rs_plain_r, rs_fail_r;
        AiSseStreamParser rs_plain_p(AiProtocol::OpenAiResponses);
        rs_plain_p.feed(R"({"status":"completed","output":[{"type":"reasoning","summary":[{"type":"summary_text","text":"思路"}]},{"type":"message","role":"assistant","content":[{"type":"output_text","text":"离线回答"}]},{"type":"function_call","id":"fc_2","call_id":"call_2","name":"list_skills","arguments":"{}"}]})");
        AiSseStreamParser rs_fail_p(AiProtocol::OpenAiResponses);
        rs_fail_p.feed("event: response.failed\ndata: {\"type\":\"response.failed\",\"response\":{\"status\":\"failed\",\"error\":{\"code\":\"rate_limit\",\"message\":\"Quota exceeded\"}}}\n\n");
        req(err.empty() &&
            rs_body.find("\"instructions\":\"系统规约\"") != std::string::npos &&
            rs_body.find("\"max_output_tokens\"") != std::string::npos &&
            rs_body.find("\"max_tokens\"") == std::string::npos &&
            rs_body.find("\"temperature\"") == std::string::npos &&
            rs_body.find("\"type\":\"function_call\"") != std::string::npos &&
            rs_body.find("\"type\":\"function_call_output\"") != std::string::npos &&
            rs_body.find("\"call_id\":\"call_r1\"") != std::string::npos &&
            rs_body.find("\"function\":{") == std::string::npos &&
            rs_temp_body.find("\"temperature\":") != std::string::npos &&
            rs_p.finish(rs_r) && rs_r.ok && rs_r.text == "马上处理。" && rs_txt == rs_r.text &&
            rs_r.reasoning == "检索\n完成" && rs_rsn == rs_r.reasoning &&
            rs_r.finish_reason == "tool_calls" && rs_r.tool_calls.size() == 1 &&
            rs_r.tool_calls[0].id == "call_9" && rs_r.tool_calls[0].name == "search_sdk" &&
            rs_r.tool_calls[0].arguments_json == R"({"q":"画板"})" &&
            rs_plain_p.finish(rs_plain_r) && rs_plain_r.ok &&
            rs_plain_r.reasoning == "思路" && rs_plain_r.text == "离线回答" &&
            rs_plain_r.tool_calls.size() == 1 && rs_plain_r.tool_calls[0].id == "call_2" &&
            !rs_fail_p.finish(rs_fail_r) && !rs_fail_r.ok &&
            rs_fail_r.error.find("Quota exceeded") != std::string::npos,
            "OpenAI Responses 请求体、5 字节分片 SSE、failed 错误与非流式兜底");
    }

    // 准备 AI 测试 SDK（ERT + Win32 + AlGUI 实载或最小合成）
    CoreLibGuard algui_lib;
    SdkMetadataIndex ai_sdk;
    ai_sdk.add_library_metadata(0, core_lib.info, eobjparse::text::Charset::Utf8, core_lib.path_utf8);
    ai_sdk.add_library_metadata(1, win32_lib.info, eobjparse::text::Charset::Utf8, win32_lib.path_utf8);
    {
        bool loaded = false;
        const char* arch_dir = (sizeof(void*) == 8) ? "win64" : "win32";
        std::vector<fs::path> dirs = {fs::current_path() / "bin" / "libs", fs::current_path() / "libs"};
        char env_lib[4096]{};
        if (ec_env_get("EASY_LIB_DIR", env_lib, sizeof(env_lib)) && env_lib[0]) dirs.insert(dirs.begin(), utf8_to_fs_path(env_lib));
        for (const auto& d : dirs) {
            const fs::path cand = edk::pkg::find_fne_in_root(d, "algui.fne", arch_dir);
            if (cand.empty() || !fs::is_regular_file(cand, ec)) continue;
            algui_lib.path_utf8 = fs_path_to_utf8(cand);
            char eb[256]{};
            if ((algui_lib.handle = ec_dynlib_open(algui_lib.path_utf8.c_str(), eb, sizeof(eb)))) {
                auto get = reinterpret_cast<edk::abi::pfn_get_lib_info_t>(ec_dynlib_sym(algui_lib.handle, edk::abi::kFuncNameGetLibInfo));
                algui_lib.info = get ? get() : nullptr;
                if (algui_lib.info && algui_lib.info->m_szGuid && edk::runtime::same_id(algui_lib.info->m_szGuid, edk::abi::kAlGuiLibraryGuid)) {
                    ai_sdk.add_library_metadata(2, algui_lib.info, eobjparse::text::Charset::Utf8, algui_lib.path_utf8);
                    loaded = true;
                    break;
                }
                ec_dynlib_close(algui_lib.handle); algui_lib.handle = nullptr; algui_lib.info = nullptr;
            }
        }
        if (!loaded) {
            SdkLibraryInfo li; li.slot = 2; li.name = "全平台界面支持库"; li.file_stem = "algui"; li.guid = edk::abi::kAlGuiLibraryGuid;
            auto mk_t = [](uint32_t id, const char* n, const char* en, bool click) {
                SdkTypeMeta t; t.library_slot = 2; t.type_id = id; t.state = edk::abi::ldt_universal_unit;
                t.name = n; t.english = en; t.is_window_unit = true;
                SdkPropertyMeta p; p.owner_type = id; p.member_id = 1; p.name = "标题"; p.english = "title"; p.value_type = edk::abi::sdt_text;
                t.properties = {p};
                SdkEventMeta ev; ev.name = click ? "被单击" : "创建完毕"; ev.key = click ? "click" : "created";
                t.events = {ev};
                return t;
            };
            ai_sdk.replace_library_metadata(2, {}, {
                mk_t(0x00030001u, "窗口", "window", false),
                mk_t(0x00030002u, "标签", "label", false),
                mk_t(0x00030003u, "按钮", "button", true),
            }, {}, li);
        }
        ai_sdk.set_ui_kind(edk::runtime::UiKind::AlGui);
    }

    // 分层知识加载 + 路径穿越拦截 + search_sdk + L3 多轮 ReAct/回滚/撤销/异常保护 + 辅助工具
    {
        const fs::path kbi = tmp / "kbi", kbu = tmp / "kbu", kbp = tmp / "kbp";
        fs::create_directories(kbi / "ai" / "skills" / "shared", ec);
        fs::create_directories(kbi / "libs" / "esql", ec);
        fs::create_directories(kbi / "libs" / "es3", ec);
        fs::create_directories(kbu / "skills" / "shared", ec);
        fs::create_directories(kbp / "skills" / "proj", ec);
        write_test_file(kbi / "ai" / "AGENTS.md", "BUILTIN_M");
        write_test_file(kbu / "AGENTS.md", "USER_M");
        write_test_file(kbp / "AGENTS.md", "PROJ_M");
        write_test_file(kbi / "ai" / "skills" / "shared" / "SKILL.md", "---\nname: shared\ndescription: b\n---\nB");
        write_test_file(kbi / "libs" / "esql" / "SKILL.md", "---\nname: lib-esql\ndescription: esql traps\n---\nESQL_SKILL_BODY");
        write_test_file(kbi / "libs" / "es3" / "SKILL.md", "---\nname: lib-es3\ndescription: es3 traps\n---\nES3_SKILL_BODY");
        write_test_file(kbu / "skills" / "shared" / "SKILL.md", "---\nname: shared\ndescription: u\n---\nUSER_BODY");
        write_test_file(kbp / "skills" / "proj" / "SKILL.md", "---\nname: proj\ndescription: p\n---\nP");
        const auto kb = load_ai_workspace_knowledge(fs_path_to_utf8(kbi), fs_path_to_utf8(kbu), fs_path_to_utf8(kbp));
        std::string sb, se;
        req(kb.agents_sources.size() == 3 &&
            kb.merged_agents_md.find("BUILTIN_M") < kb.merged_agents_md.find("USER_M") &&
            kb.merged_agents_md.find("USER_M") < kb.merged_agents_md.find("PROJ_M") &&
            read_ai_skill_content(kb, "shared", sb, se) && sb.find("USER_BODY") != std::string::npos &&
            read_ai_skill_content(kb, "lib-esql", sb, se) && sb.find("ESQL_SKILL_BODY") != std::string::npos &&
            read_ai_skill_content(kb, "es3", sb, se) && sb.find("ES3_SKILL_BODY") != std::string::npos &&
            !read_ai_skill_content(kb, "../AGENTS", sb, se),
            "AI 知识规范优先级合并、支持库随带技能加载/别名读取与路径穿越拦截");

        // .ec 模块 + search_sdk
        IdeProjectDoc ec_mod, doc;
        CoreLibraryMeta rt; rt.guid = edk::abi::kErtLibraryGuid; rt.name = "ERT"; rt.major_ver = 1;
        CodeCommitResult cr; std::string err;
        const std::string ec_path = fs_path_to_utf8(tmp / "coffee_helper.ec");
        create_new_project(ProjectTemplateKind::WinModule, "咖啡模块", {}, ec_mod);
        commit_assembly_source(ec_mod.raw, 0, ".版本 2\n.程序集 程序集1\n.子程序 算热值, 整数型, 公开\n返回 (80)\n", sdk, cr);
        save_project_to_file(ec_mod, ec_path, err);
        create_new_project(ProjectTemplateKind::UniversalApp, "日喝咖啡", rt, doc);
        add_module_reference(doc.raw, ec_path, "", err);
        req(execute_ai_tool("search_sdk", R"({"query":"到文本","kind":"command"})", doc, ai_sdk, kb).result_json.find("到文本") != std::string::npos &&
            execute_ai_tool("search_sdk", R"({"query":"被单击","kind":"event"})", doc, ai_sdk, kb).result_json.find("被单击") != std::string::npos &&
            execute_ai_tool("search_sdk", R"({"query":"算热值","kind":"module"})", doc, ai_sdk, kb).result_json.find("算热值") != std::string::npos,
            "search_sdk 命中 ERT 命令、AlGUI 事件与 .ec 公开子程序");

        // 支持库随带技能按需激活：仅已启用库进入 list_skills(only_enabled) 与 System Prompt，未启用库经 ensure_support_library 提示
        {
            using LibEntry = decltype(doc.raw.program.libraries)::value_type;
            LibEntry esql_ref{};
            esql_ref.file = "esql";
            esql_ref.name = "esql";
            doc.raw.program.libraries.push_back(esql_ref);
            const std::string only_en = execute_ai_tool("list_skills", R"({"only_enabled":true})", doc, ai_sdk, kb).result_json;
            const std::string all_sk = execute_ai_tool("list_skills", R"({})", doc, ai_sdk, kb).result_json;
            const std::string ensure_hit = execute_ai_tool("ensure_support_library", R"({"action":"enable","library":"esql"})", doc, ai_sdk, kb).result_json;
            req(only_en.find("lib-esql") != std::string::npos && only_en.find("lib-es3") == std::string::npos &&
                all_sk.find("lib-es3") != std::string::npos &&
                ensure_hit.find("\"hasSkill\":true") != std::string::npos &&
                ensure_hit.find("\"skillName\":\"lib-esql\"") != std::string::npos,
                "支持库随带 SKILL.md 按启用状态过滤并在 ensure_support_library 返回 skill 提示");
            doc.raw.program.libraries.pop_back();
        }

        // L3 多轮 ReAct：改 UI(含 JSONC) -> 绑事件 -> 坏源码自动回滚 -> 好源码 -> 校验 -> 字节级 undo_last_turn
        doc.dirty = false;
        const auto orig_bytes = eobjparse::WriteProjectBytes(doc.raw);
        bool in_ui = false, ext_outside_ui = false, saw_rb = false;
        AiHostHooks hooks;
        hooks.run_on_ui_thread = [&](std::function<void()> fn) { in_ui = true; fn(); in_ui = false; };
        hooks.run_external_check = [&](const IdeProjectDoc&, std::vector<BuildDiagnostic>&, std::string& sum) {
            ext_outside_ui = !in_ui;
            sum = "ok";
        };
        const std::string layout_jsonc =
            "{ // JSONC\n\"version\":1,\"window\":{\"title\":\"咖啡\",\"width\":420,\"height\":500,\"layout\":\"column\","
            "\"children\":[{\"type\":\"label\",\"name\":\"标签_杯数\",\"text\":\"0\",},{\"type\":\"button\",\"name\":\"按钮_加\",\"text\":\"+\",},],}}";
        const std::string good_asm =
            ".版本 2\n.程序集 窗口程序集_主界面\n.子程序 _按钮_加_被单击\n标签_杯数.标题 ＝ “1”\n";

        AiAgentSession sess;
        sess.set_workspace_knowledge(kb);
        int step = 0;
        sess.set_completion_fn([&](const AiCompletionRequest& r_in, const AiStreamCallbacks&, std::atomic<bool>*) {
            AiCompletionResponse r; r.ok = true;
            ++step;
            if (step == 4) {
                for (auto it = r_in.messages.rbegin(); it != r_in.messages.rend(); ++it) {
                    if (it->role == AiMessageRole::Tool && it->tool_name == "edit_assembly") {
                        saw_rb = it->content.find("\"rolledBack\":true") != std::string::npos;
                        break;
                    }
                }
            }
            if (step == 1) {
                r.finish_reason = "tool_calls";
                r.tool_calls = {{"c1", "update_universal_ui", make_json_args({{"form", "主界面"}, {"layout_json", layout_jsonc}})}};
            } else if (step == 2) {
                r.finish_reason = "tool_calls";
                r.tool_calls = {{"c2", "bind_event", R"({"form":"主界面","component":"按钮_加","event":"被单击"})"}};
            } else if (step == 3) {
                r.finish_reason = "tool_calls";
                r.tool_calls = {{"c3", "edit_assembly", make_json_args({
                    {"assembly", "窗口程序集_主界面"}, {"mode", "replace_all"},
                    {"source", ".子程序 _按钮_加_被单击\n未定义变量 ＝ 1\n"},
                })}};
            } else if (step == 4) {
                r.finish_reason = "tool_calls";
                r.tool_calls = {{"c4", "edit_assembly", make_json_args({
                    {"assembly", "窗口程序集_主界面"}, {"mode", "replace_all"}, {"source", good_asm},
                })}};
            } else if (step == 5) {
                r.finish_reason = "tool_calls";
                r.tool_calls = {{"c5", "check_project", "{}"}};
            } else {
                r.finish_reason = "stop";
                r.text = "完成";
            }
            return r;
        });
        IdeAiSettings rcfg; rcfg.max_turns = 12;
        auto bytes_eq = [](const eobjparse::bytes& a, const eobjparse::bytes& b) {
            return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
        };
        const auto turn = sess.run_turn("写咖啡页", rcfg, doc, ai_sdk, hooks);
        std::string uerr;
        const bool undone = sess.undo_last_turn(doc, hooks, &uerr);
        const auto after_undo = eobjparse::WriteProjectBytes(doc.raw);
        req(turn.ok && turn.project_modified && saw_rb && ext_outside_ui &&
            undone && uerr.empty() && !doc.dirty && bytes_eq(after_undo, orig_bytes),
            "L3 ReAct（JSONC/绑事件/编译失败回滚/工作线程校验/字节级 undo）");

        // 异常中断 RAII 撤销保护 + 超大索引防崩溃 + page_host 扁平 initialPage + Win32 控件增改删
        const auto pre_exc = eobjparse::WriteProjectBytes(doc.raw);
        AiAgentSession esess; esess.set_workspace_knowledge(kb);
        int estep = 0;
        esess.set_completion_fn([&](const AiCompletionRequest&, const AiStreamCallbacks&, std::atomic<bool>*) -> AiCompletionResponse {
            if (++estep == 1) {
                AiCompletionResponse r; r.ok = true; r.finish_reason = "tool_calls";
                r.tool_calls = {{"e1", "create_assembly", R"({"name":"临时集","kind":"normal"})"}};
                return r;
            }
            throw std::runtime_error("boom");
        });
        bool caught = false;
        try { (void)esess.run_turn("异常", rcfg, doc, ai_sdk, hooks); } catch (const std::runtime_error&) { caught = true; }
        req(caught && esess.can_undo_last_turn() && esess.undo_last_turn(doc, hooks, &uerr) &&
            bytes_eq(eobjparse::WriteProjectBytes(doc.raw), pre_exc) &&
            !execute_ai_tool("read_form_ui", R"({"form":"999999999999999999999"})", doc, ai_sdk, kb).ok,
            "中途异常 RAII 撤销快照与超长数字索引防崩溃");

        IdeProjectDoc hdoc, wdoc;
        create_new_project(ProjectTemplateKind::UniversalApp, "Host", rt, hdoc);
        execute_ai_tool("update_universal_ui",
            R"({"form":0,"layout_json":"{\"version\":1,\"window\":{\"title\":\"主\",\"width\":400,\"height\":400,\"layout\":\"column\",\"children\":[{\"type\":\"page_host\",\"name\":\"容器\",\"props\":{\"initialPage\":\"旧\"},\"style\":{\"flex\":1}}]}}"})",
            hdoc, ai_sdk, kb, hooks);
        execute_ai_tool("create_page_or_form", R"({"name":"新首页","is_page":true,"set_initial_page":true,"width":400,"height":400})",
            hdoc, ai_sdk, kb, hooks);
        const auto* ml = eobjparse::universal::layout(hdoc.raw.resource, hdoc.raw.resource.forms[0]);
        create_new_project(ProjectTemplateKind::WinForm, "WinAi", {}, wdoc);
        const auto wa = execute_ai_tool("edit_win32_units", R"({"form":0,"operations":[{"action":"add","type":"按钮","name":"按1","left":10,"top":10,"width":80,"height":30}]})", wdoc, sdk, kb, hooks);
        const auto wd = execute_ai_tool("edit_win32_units", R"({"form":0,"operations":[{"op":"delete","name":"按1"}]})", wdoc, sdk, kb, hooks);
        req(ml && ml->decodedValue.text.find("\"initialPage\":\"新首页\"") != std::string::npos &&
            ml->decodedValue.text.find("\"props\"") == std::string::npos &&
            wa.ok && wd.ok && wdoc.raw.resource.forms[0].units.size() == 1,
            "page_host 扁平 initialPage 与 edit_win32_units 增删");

        if (fs::is_regular_file(fs::current_path() / "tools" / "ai" / "AGENTS.md", ec)) {
            const auto rkb = load_ai_workspace_knowledge(fs_path_to_utf8(fs::current_path()), "", "");
            const bool has_e26 = std::any_of(rkb.skills.begin(), rkb.skills.end(),
                                             [](const AiSkillEntry& s) { return s.name == "e26-modern-syntax"; }) &&
                                 std::any_of(rkb.skills.begin(), rkb.skills.end(),
                                             [](const AiSkillEntry& s) { return s.name == "e26-attributes"; });
            req(!rkb.merged_agents_md.empty() && rkb.skills.size() >= 6 && has_e26,
                "加载仓库内置 tools/ai 知识规范与全部 6 套技能（含 e26 新语法与通用属性）");
        }

        // 标准 6 列 .DLL命令 + .参数 解析、裸 [10054] 诊断识别与 write_project_file 直接改文本源码
        {
            IdeProjectDoc ddoc;
            create_new_project(ProjectTemplateKind::WinForm, "DllTextTest", rt, ddoc);
            const auto wdll = execute_ai_tool("write_project_file",
                R"({"path":"src/extern.extern.ez","content":".版本 2\n\n.DLL命令 取运行毫秒, 长整数型, \"kernel32.dll\", \"GetTickCount64\", 公开\n\n.DLL命令 弹框, 整数型, \"user32.dll\", \"MessageBoxA\", 公开\n.属性 @边界编码, GBK\n    .参数 父句柄, 整数型\n    .参数 正文, 文本型\n    .参数 标题, 文本型\n    .参数 类型, 整数型\n"})",
                ddoc, sdk, kb, hooks);
            const auto rdll = execute_ai_tool("read_project_file", R"({"path":"src/extern.extern.ez"})", ddoc, sdk, kb, hooks);
            const auto wcls = execute_ai_tool("write_project_file",
                R"({"path":"src/格式化器.cls.ez","content":".版本 2\n\n.程序集 格式化器\n\n.子程序 输出, 文本型, 公开\n返回 (“ok”)\n"})",
                ddoc, sdk, kb, hooks);
            const auto wwin = execute_ai_tool("write_project_file",
                R"({"path":"src/_启动窗口.win.ez","content":".版本 2\n\n.程序集 窗口程序集_启动窗口\n\n.子程序 __启动窗口_创建完毕\n"})",
                ddoc, sdk, kb, hooks);
            BuildDiagnostic bd; std::string bclean;
            const bool parsed_bracket = parse_easycl_diagnostic_line(
                R"([10054] 程序集 "窗口程序集_启动窗口" › 子程序 "测试" 第 1 条语句：调用DLL命令参数过多。)",
                ddoc, bd, bclean);
            req(wdll.ok && rdll.ok && wcls.ok && wwin.ok &&
                ddoc.raw.program.dllCommands.size() == 2 &&
                ddoc.raw.program.dllCommands[0].library == "kernel32.dll" &&
                ddoc.raw.program.dllCommands[0].api == "GetTickCount64" &&
                ddoc.raw.program.dllCommands[1].library == "user32.dll" &&
                ddoc.raw.program.dllCommands[1].api == "MessageBoxA" &&
                ddoc.raw.program.dllCommands[1].parameterList.size() == 4 &&
                ddoc.raw.program.assemblies.size() == 2 &&
                parsed_bracket && bd.kind == 0 && bd.code == "10054",
                "标准 6 列 .DLL命令/.参数 解析、write_project_file 文本改写与裸 [10054] 诊断");
        }
    }

    // Wave 3：离线 lib.meta.json（BOM/HarmonyOS/arch_overrides/默认值）+ 插件贡献 + .ez 目录工程往返
    {
        const auto hm_bit = static_cast<edk::platform::os_mask_t>(edk::platform::ExtOs::HarmonyOS);
        easy_libmeta::LibraryMeta m;
        m.guid = "{A1B2C3D4-E5F6-4789-ABCD-000011112222}"; m.file_stem = "hm_net"; m.name = "鸿蒙网络";
        m.categories = {"网络"};
        edk::platform::TableSnapshot snap{};
        snap.lib_os = snap.default_cmd_os = snap.default_type_os = hm_bit;
        m.platform_table = snap;
        easy_libmeta::CommandMeta c0; c0.index = 0; c0.name = "取句柄"; c0.category = 1; c0.return_type = edk::abi::sdt_int;
        easy_libmeta::CommandArgMeta a0; a0.name = "超时"; a0.type = edk::abi::sdt_int;
        a0.state = static_cast<uint32_t>(edk::abi::ArgState::HasDefaultValue);
        a0.default_value = easy_libmeta::TypedDefault::make_int(42);
        c0.args = {a0};
        m.commands = {c0};
        easy_libmeta::ArchOverride ov64; ov64.commands.push_back({0, edk::abi::sdt_int64, {}});
        m.arch_overrides["x64"] = ov64;
        m.arch_overrides["arm64"].inherits = "x64";

        easy_libmeta::LibraryMeta parsed; std::string perr;
        const std::string bom_json = "\xEF\xBB\xBF" + easy_libmeta::write_library_meta_json(m, true);
        SdkMetadataIndex sx64, sarm64, sx86;
        const bool pok = easy_libmeta::parse_library_meta_json(bom_json, parsed, &perr);
        if (pok) {
            inject_library_meta_into_sdk(sx64, 3, parsed, eobjparse::text::Charset::Utf8, "x64");
            inject_library_meta_into_sdk(sarm64, 3, parsed, eobjparse::text::Charset::Utf8, "arm64");
            inject_library_meta_into_sdk(sx86, 3, parsed, eobjparse::text::Charset::Utf8, "x86");
        }
        const auto* cx64 = sx64.find_command("取句柄");
        const auto* carm = sarm64.find_command("取句柄");
        const auto* cx86 = sx86.find_command("取句柄");
        req(pok && sx64.find_library_info(3) && (sx64.find_library_info(3)->ext_os_mask & hm_bit) &&
            cx64 && cx64->return_type == edk::abi::sdt_int64 &&
            format_sdk_default_arg_literal(cx64->args[0], eobjparse::text::Charset::Utf8) == "42" &&
            carm && carm->return_type == edk::abi::sdt_int64 &&
            cx86 && cx86->return_type == edk::abi::sdt_int,
            "lib.meta.json BOM 解析、HarmonyOS 平台位、arch_overrides 继承与默认参数");

        easy_libmeta::LibraryMetaCatalog cat;
        const auto g_none = collect_enabled_insert_contributions(cat, {"ert"});
        const auto g_inet = collect_enabled_insert_contributions(cat, {"ert", "internet"});
        IdeProjectDoc rdoc; CoreLibraryMeta rt; rt.guid = edk::abi::kErtLibraryGuid; rt.name = "ERT";
        create_new_project(ProjectTemplateKind::WinConsole, "Route", rt, rdoc);
        CodeCommitResult cr1;
        req(g_none.empty() && g_inet.size() == 1 && g_inet[0].items[0].item.id == "internet.newRoute" &&
            apply_insert_template_to_project(rdoc.raw, 0, sdk, make_builtin_internet_route_item(),
                {{"name", "获取用户"}, {"method", "POST"}, {"path", "/api/users"}, {"async", "真"}}, cr1),
            "支持库插入贡献过滤与 internet.newRoute 模板展开提交");

        // .ez 目录工程往返（AlGUI + Win32 blob + 共目录 sourceDir 保留 + 真实依赖与工作区状态分离）
        IdeProjectDoc udoc, uload, wdoc, wload;
        create_new_project(ProjectTemplateKind::UniversalApp, "EzApp", rt, udoc);
        udoc.raw.program.libraries.push_back({.file = "unused_extra", .guid = "{99999999-8888-4777-8666-555555555555}", .name = "未用库", .major = 1});
        CodeCommitResult cr;
        const size_t cls_i = insert_new_assembly(udoc.raw, true, "计数类");
        commit_assembly_source(udoc.raw, cls_i, ".版本 2\n.类 计数类, , 公开\n.子程序 增, 整数型, 公开\n返回 (1)\n", sdk, cr);
        commit_dll_commands_source(udoc.raw, ".版本 2\n.DLL命令 滴答, 整数型, \"kernel32.dll\", \"GetTickCount\", 公开\n", sdk, cr);

        const fs::path ez_dir = tmp / "ez_uni";
        EzSaveOptions sopts; sopts.ide_enabled_libraries = {"ert", "algui", "unused_extra"};
        sopts.active_tab = "form:0";
        std::string io_err;
        req(save_project_as_ez_dir(udoc, sdk, ez_dir, sopts, io_err), "保存 UniversalApp .ez 目录工程");
        std::ofstream(ez_dir / "src" / "extra.extern.ez", std::ios::binary)
            << ".版本 2\n.DLL命令 取PID, 整数型, \"kernel32.dll\", \"GetCurrentProcessId\", 公开\n";
        easy_lang::EzManifest mf; easy_lang::EzWorkspaceState ws;
        req(load_project_from_ez_dir(ez_dir, sdk, uload, &ws, io_err) &&
            easy_lang::load_ez_manifest_file(ez_dir / "EzApp.eproj", mf, &io_err) &&
            uload.project_format == ProjectFormat::EzDir && uload.raw.program.dllCommands.size() == 2 &&
            std::none_of(mf.libraries.begin(), mf.libraries.end(), [](const auto& l) { return l.stem == "unused_extra"; }) &&
            std::ranges::find(ws.ide_enabled_libraries, "unused_extra") != ws.ide_enabled_libraries.end() &&
            ws.active_tab == "form:0",
            ".ez 目录往返、多 *.extern.ez 聚合及 *.eproj 真实依赖与工作区状态分离");

        create_new_project(ProjectTemplateKind::WinForm, "WinEz", rt, wdoc);
        const std::vector<uint8_t> blob{0xDE, 0xAD, 0xBE, 0xEF};
        {
            auto& f = wdoc.raw.resource.forms[0];
            eobjparse::sections::FormUnit b;
            b.id = edk::ids::SetLow24(edk::ids::kKindFormUnit, ++wdoc.raw.program.allocatedId);
            b.dataType = 0x00020005u; b.name = "按钮1"; b.parent = f.units[0].id;
            b.properties.assign(blob.data(), blob.size()); b.complete = true;
            f.units[0].childIds.push_back(b.id); f.units.push_back(b);
        }
        const fs::path coloc_eproj = tmp / "coloc" / utf8_to_fs_path("示例.eproj");
        EzSaveOptions copts; copts.source_dir = "示例.src";
        easy_lang::EzManifest cmf;
        req(save_project_as_ez_dir(wdoc, sdk, coloc_eproj, copts, io_err) &&
            save_project_as_ez_dir(wdoc, sdk, coloc_eproj, EzSaveOptions{}, io_err) &&
            easy_lang::load_ez_manifest_file(coloc_eproj, cmf, &io_err) && cmf.source_dir == "示例.src" &&
            load_project_from_ez_dir(coloc_eproj, sdk, wload, nullptr, io_err) &&
            wload.raw.resource.forms[0].units.size() >= 2 &&
            wload.raw.resource.forms[0].units[1].properties.size() == blob.size() &&
            default_build_output_path(wload, BuildMode::Static, BuildArch::X64, "").ends_with("示例.exe"),
            "共目录 *.eproj 保留 sourceDir、Win32 legacyBlob 旁车与输出 exe 命名");
    }

    // AI 升级回归：多模型预设迁移/切换/CRLF拦截、/models 解析、3 协议多模态图像编码与 Usage SSE、安全历史压缩与设计器视觉观察
    {
        // 1) 旧版单配置 settings.json 自动迁移为 1 条 profiles、多预设保存/加载往返、按 id/name 切换与任意预设 CRLF 拦截
        const fs::path legacy_cfg_path = tmp / "ai_legacy_single.json";
        write_test_file(legacy_cfg_path, R"JSON({
  "ai": {
    "protocol": "openai_compat",
    "baseUrl": "https://api.deepseek.com/v1",
    "apiKey": "sk-legacy-1",
    "model": "deepseek-chat",
    "maxTurns": 20,
    "temperature": 0.3,
    "autoCheck": true
  }
})JSON");
        const auto migrated = load_ide_ai_settings(fs_path_to_utf8(legacy_cfg_path));
        const auto* mig_active = active_ai_profile(migrated);
        req(migrated.profiles.size() == 1 &&
            migrated.active_profile_id == "default" &&
            mig_active != nullptr &&
            mig_active->model == "deepseek-chat" &&
            mig_active->context_window == 128000 &&
            mig_active->max_tokens == 8192 &&
            !mig_active->supports_vision &&
            migrated.model == "deepseek-chat" &&
            migrated.base_url == "https://api.deepseek.com/v1",
            "旧版单配置 settings.json 自动迁移为多预设结构并保持扁平字段同步");

        IdeAiSettings multi;
        multi.max_turns = 24;
        multi.temperature = 0.4;
        multi.auto_check = true;
        IdeAiModelProfile p1;
        p1.id = "deepseek"; p1.name = "DeepSeek 编程"; p1.protocol = "openai_compat";
        p1.base_url = "https://api.deepseek.com/v1"; p1.api_key = "sk-ds-ok";
        p1.model = "deepseek-chat"; p1.context_window = 64000; p1.max_tokens = 4096; p1.supports_vision = false;
        IdeAiModelProfile p2;
        p2.id = "claude_v"; p2.name = "Claude 视觉"; p2.protocol = "anthropic";
        p2.base_url = "https://api.anthropic.com/v1"; p2.api_key = "sk-ant-ok";
        p2.model = "claude-sonnet-4-5"; p2.context_window = 200000; p2.max_tokens = 8192; p2.supports_vision = true;
        multi.profiles = {p1, p2};
        multi.active_profile_id = "claude_v";
        sync_ai_settings_active_fields(multi);

        const std::string multi_path = fs_path_to_utf8(tmp / "ai_multi_profiles.json");
        std::string serr;
        req(save_ide_ai_settings(multi, &serr, multi_path), "保存多模型预设 settings.json");
        auto multi_loaded = load_ide_ai_settings(multi_path);
        const auto* ap_init = active_ai_profile(multi_loaded);
        const bool sw_by_id = switch_active_ai_profile(multi_loaded, "deepseek");
        const bool flat_after_id = (multi_loaded.model == "deepseek-chat" &&
                                    multi_loaded.protocol == "openai_compat" &&
                                    multi_loaded.api_key == "sk-ds-ok");
        const bool sw_by_name = switch_active_ai_profile(multi_loaded, "Claude 视觉");
        const bool flat_after_name = (multi_loaded.model == "claude-sonnet-4-5" &&
                                      multi_loaded.protocol == "anthropic" &&
                                      active_ai_profile(multi_loaded) != nullptr &&
                                      active_ai_profile(multi_loaded)->supports_vision &&
                                      active_ai_profile(multi_loaded)->context_window == 200000);
        // 即使 CRLF 位于非活跃预设的 api_key 中，保存时也必须拒绝
        IdeAiSettings bad_inactive = multi_loaded;
        bad_inactive.profiles[0].api_key = "sk-ds\r\nEvil: 1";
        const bool rejected_inactive_crlf = !save_ide_ai_settings(
            bad_inactive, &serr, fs_path_to_utf8(tmp / "ai_multi_bad.json"));
        req(multi_loaded.profiles.size() == 2 &&
            ap_init != nullptr && ap_init->id == "claude_v" && ap_init->max_tokens == 8192 &&
            sw_by_id && flat_after_id && sw_by_name && flat_after_name &&
            rejected_inactive_crlf,
            "多模型预设往返、按 id/名称切换镜像字段同步与非活跃预设 CRLF 拦截");

        // /models 端点推导与 OpenAI/Anthropic/Ollama 模型列表解析
        const auto mep_oa = resolve_ai_models_endpoint("https://api.deepseek.com/v1/chat/completions", AiProtocol::OpenAiCompat);
        const auto mep_rs = resolve_ai_models_endpoint("https://api.openai.com/v1/responses", AiProtocol::OpenAiResponses);
        const auto mep_an = resolve_ai_models_endpoint("https://api.anthropic.com", AiProtocol::Anthropic);
        std::vector<std::string> parsed_oa_models, parsed_ollama_models;
        std::string merr;
        const bool ok_oa_models = parse_ai_models_response_json(
            R"({"object":"list","data":[{"id":"gpt-5"},{"id":"deepseek-chat"},{"id":"gpt-5"}]})",
            parsed_oa_models, merr);
        const bool ok_ollama_models = parse_ai_models_response_json(
            R"({"models":[{"name":"qwen2.5-coder:7b"},{"name":"llama3.2-vision:11b"}]})",
            parsed_ollama_models, merr);
        req(mep_oa.valid && mep_oa.path == "/v1/models" &&
            mep_rs.valid && mep_rs.path == "/v1/models" &&
            mep_an.valid && mep_an.path == "/v1/models" &&
            ok_oa_models && parsed_oa_models.size() == 2 &&
            ok_ollama_models && parsed_ollama_models.size() == 2,
            "/models 端点规范化与 OpenAI/Anthropic/Ollama 模型列表解析去重");

        // 2) 3 协议多模态图片 JSON 编码 + Usage SSE 解析（含 cached_tokens）
        static constexpr uint8_t kTinyPng1x1[] = {
            0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A,
            0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52,
            0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
            0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4,
            0x89, 0x00, 0x00, 0x00, 0x0A, 0x49, 0x44, 0x41,
            0x54, 0x78, 0x9C, 0x63, 0x00, 0x01, 0x00, 0x00,
            0x05, 0x00, 0x01, 0x0D, 0x0A, 0x2D, 0xB4, 0x00,
            0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE,
            0x42, 0x60, 0x82
        };
        const fs::path tiny_png = tmp / "tiny_1x1.png";
        {
            std::ofstream ofs(tiny_png, std::ios::binary | std::ios::trunc);
            ofs.write(reinterpret_cast<const char*>(kTinyPng1x1), sizeof(kTinyPng1x1));
        }
        AiImageAttachment att;
        std::string img_err;
        req(encode_image_file_to_attachment(fs_path_to_utf8(tiny_png), att, img_err, "界面草图.png") &&
            att.mime_type == "image/png" && att.width == 1 && att.height == 1 &&
            att.base64_data == base64_encode(kTinyPng1x1, sizeof(kTinyPng1x1)),
            "PNG 图片尺寸嗅探与 Base64 附件编码");

        auto make_mm_req = [&](const char* proto, const char* model) {
            AiCompletionRequest r;
            r.settings.protocol = proto;
            r.settings.model = model;
            r.stream = true;
            AiChatMessage u;
            u.role = AiMessageRole::User;
            u.content = "帮我照图排版";
            u.images = {att};
            AiChatMessage a;
            a.role = AiMessageRole::Assistant;
            a.tool_calls = {{"tc_img", "capture_designer_preview", "{}"}};
            AiChatMessage t;
            t.role = AiMessageRole::Tool;
            t.tool_call_id = "tc_img";
            t.tool_name = "capture_designer_preview";
            t.content = R"({"ok":true})";
            t.images = {att};
            r.messages = {u, a, t};
            return r;
        };
        std::string berr;
        const std::string body_oa = build_ai_request_body_json(make_mm_req("openai_compat", "gpt-4o"), &berr);
        const std::string body_rs = build_ai_request_body_json(make_mm_req("openai_responses", "gpt-5"), &berr);
        const std::string body_an = build_ai_request_body_json(make_mm_req("anthropic", "claude-sonnet-4-5"), &berr);
        const std::string data_url = "data:image/png;base64," + att.base64_data;
        req(berr.empty() &&
            body_oa.find("\"stream_options\":{\"include_usage\":true}") != std::string::npos &&
            body_oa.find("\"type\":\"image_url\"") != std::string::npos &&
            body_oa.find(data_url) != std::string::npos &&
            body_rs.find("\"type\":\"input_text\"") != std::string::npos &&
            body_rs.find("\"type\":\"input_image\"") != std::string::npos &&
            body_rs.find(data_url) != std::string::npos &&
            body_an.find("\"type\":\"image\"") != std::string::npos &&
            body_an.find("\"media_type\":\"image/png\"") != std::string::npos &&
            body_an.find(att.base64_data) != std::string::npos &&
            body_an.find("\"type\":\"tool_result\"") != std::string::npos,
            "3 协议多模态 User+Tool 图片 JSON 编码与 stream_options.include_usage");

        // 3 协议 SSE Usage 解析（含 cached_tokens / cache_read_input_tokens 与 on_usage 回调）
        AiTokenUsage cb_oa_u{}, cb_rs_u{}, cb_an_u{};
        AiStreamCallbacks ucb_oa, ucb_rs, ucb_an;
        ucb_oa.on_usage = [&](const AiTokenUsage& u) { cb_oa_u = u; };
        ucb_rs.on_usage = [&](const AiTokenUsage& u) { cb_rs_u = u; };
        ucb_an.on_usage = [&](const AiTokenUsage& u) { cb_an_u = u; };

        AiSseStreamParser p_oa_u(AiProtocol::OpenAiCompat, ucb_oa);
        p_oa_u.feed(
            "data: {\"choices\":[{\"delta\":{\"content\":\"OK\"},\"finish_reason\":\"stop\"}]}\n\n"
            "data: {\"choices\":[],\"usage\":{\"prompt_tokens\":1200,\"completion_tokens\":340,\"total_tokens\":1540,\"prompt_tokens_details\":{\"cached_tokens\":800}}}\n\n"
            "data: [DONE]\n\n");
        AiCompletionResponse r_oa_u;
        const bool ok_oa_u = p_oa_u.finish(r_oa_u);

        AiSseStreamParser p_rs_u(AiProtocol::OpenAiResponses, ucb_rs);
        p_rs_u.feed(
            "event: response.output_text.delta\ndata: {\"type\":\"response.output_text.delta\",\"delta\":\"Done\"}\n\n"
            "event: response.completed\ndata: {\"type\":\"response.completed\",\"response\":{\"status\":\"completed\",\"usage\":{\"input_tokens\":900,\"output_tokens\":210,\"total_tokens\":1110,\"input_tokens_details\":{\"cached_tokens\":500}}}}\n\n");
        AiCompletionResponse r_rs_u;
        const bool ok_rs_u = p_rs_u.finish(r_rs_u);

        AiSseStreamParser p_an_u(AiProtocol::Anthropic, ucb_an);
        p_an_u.feed(
            "event: message_start\ndata: {\"type\":\"message_start\",\"message\":{\"usage\":{\"input_tokens\":600,\"cache_read_input_tokens\":250}}}\n\n"
            "event: content_block_start\ndata: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}\n\n"
            "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"Hi\"}}\n\n"
            "event: message_delta\ndata: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"end_turn\"},\"usage\":{\"output_tokens\":180}}\n\n"
            "event: message_stop\ndata: {\"type\":\"message_stop\"}\n\n");
        AiCompletionResponse r_an_u;
        const bool ok_an_u = p_an_u.finish(r_an_u);

        req(ok_oa_u && r_oa_u.usage.prompt_tokens == 1200 && r_oa_u.usage.completion_tokens == 340 &&
            r_oa_u.usage.cached_tokens == 800 && r_oa_u.usage.total_tokens == 1540 &&
            cb_oa_u.cached_tokens == 800 &&
            ok_rs_u && r_rs_u.usage.prompt_tokens == 900 && r_rs_u.usage.completion_tokens == 210 &&
            r_rs_u.usage.cached_tokens == 500 && r_rs_u.usage.total_tokens == 1110 &&
            cb_rs_u.cached_tokens == 500 &&
            ok_an_u && r_an_u.usage.prompt_tokens == 600 && r_an_u.usage.completion_tokens == 180 &&
            r_an_u.usage.cached_tokens == 250 && r_an_u.usage.total_tokens == 780 &&
            cb_an_u.completion_tokens == 180,
            "3 协议 SSE Usage 解析（prompt/completion/cached/total 与 on_usage 回调）");

        // 3) 安全历史压缩（永不拆分 Assistant(tool_calls) + Tool 对）、超 80% 自动压缩与设计器预览视觉回传
        auto verify_tool_pairing_intact = [](const std::vector<AiChatMessage>& hist) -> bool {
            for (size_t i = 0; i < hist.size(); ++i) {
                const auto& m = hist[i];
                if (m.role == AiMessageRole::Tool) return false; // 孤立 Tool 消息
                if (m.role == AiMessageRole::Assistant && !m.tool_calls.empty()) {
                    if (i + m.tool_calls.size() >= hist.size()) return false;
                    for (size_t k = 0; k < m.tool_calls.size(); ++k) {
                        const auto& tm = hist[i + 1 + k];
                        if (tm.role != AiMessageRole::Tool || tm.tool_call_id != m.tool_calls[k].id) {
                            return false;
                        }
                    }
                    i += m.tool_calls.size();
                }
            }
            return true;
        };

        IdeProjectDoc cdoc;
        CoreLibraryMeta rt; rt.guid = edk::abi::kErtLibraryGuid; rt.name = "ERT"; rt.major_ver = 1;
        create_new_project(ProjectTemplateKind::UniversalApp, "CompactApp", rt, cdoc);

        std::vector<AiChatMessage> rich_hist;
        const std::string big_payload(2400, 'x');
        for (int t = 1; t <= 4; ++t) {
            AiChatMessage u;
            u.role = AiMessageRole::User;
            u.content = "第 " + std::to_string(t) + " 轮需求：请调整界面按钮并检查代码。";
            rich_hist.push_back(std::move(u));

            AiChatMessage a;
            a.role = AiMessageRole::Assistant;
            a.tool_calls = {
                {"call_" + std::to_string(t) + "_a", "get_project_overview", "{}"},
                {"call_" + std::to_string(t) + "_b", "read_form_ui", R"({"form":0})"},
            };
            rich_hist.push_back(std::move(a));

            AiChatMessage tr1;
            tr1.role = AiMessageRole::Tool;
            tr1.tool_call_id = "call_" + std::to_string(t) + "_a";
            tr1.tool_name = "get_project_overview";
            tr1.content = R"({"ok":true,"blob":")" + big_payload + R"("})";
            rich_hist.push_back(std::move(tr1));

            AiChatMessage tr2;
            tr2.role = AiMessageRole::Tool;
            tr2.tool_call_id = "call_" + std::to_string(t) + "_b";
            tr2.tool_name = "read_form_ui";
            tr2.content = R"({"ok":true,"blob":")" + big_payload + R"("})";
            rich_hist.push_back(std::move(tr2));

            AiChatMessage fin;
            fin.role = AiMessageRole::Assistant;
            fin.content = "第 " + std::to_string(t) + " 轮修改已完成。";
            rich_hist.push_back(std::move(fin));
        }

        AiAgentSession csess;
        csess.set_workspace_knowledge({});
        csess.restore_history(rich_hist);
        IdeAiSettings offline_cfg;
        offline_cfg.base_url.clear();
        offline_cfg.model.clear();
        sync_ai_settings_active_fields(offline_cfg);

        const int64_t tok_before = csess.estimate_context_tokens(cdoc, offline_cfg);
        std::string comp_summary;
        const bool comp_ok = csess.compact_history(offline_cfg, &comp_summary);
        const int64_t tok_after = csess.estimate_context_tokens(cdoc, offline_cfg);
        req(comp_ok && !comp_summary.empty() && tok_after < tok_before &&
            verify_tool_pairing_intact(csess.history()) &&
            csess.history().front().role == AiMessageRole::User &&
            csess.history().front().content.find("对话历史已压缩") != std::string::npos,
            "离线 compact_history 压缩历史降低上下文且严格保持 Assistant(tool_calls)+Tool 成对完整");

        // 自动压缩（>80% context_window）+ capture_designer_preview 视觉自动附带 + Token 累计回调
        AiAgentSession vsess;
        vsess.set_workspace_knowledge({});
        vsess.restore_history(rich_hist);
        IdeAiSettings vis_cfg;
        IdeAiModelProfile vp;
        vp.id = "vis"; vp.name = "视觉模型"; vp.protocol = "openai_compat";
        vp.base_url = "https://api.example.com/v1"; vp.model = "vision-pro";
        vp.context_window = 4096; vp.max_tokens = 1024; vp.supports_vision = true;
        vis_cfg.profiles = {vp};
        vis_cfg.active_profile_id = "vis";
        sync_ai_settings_active_fields(vis_cfg);

        AiHostHooks vhooks;
        vhooks.capture_designer_preview = [&](size_t, std::string& out_png, int& ow, int& oh, std::string&) {
            out_png = fs_path_to_utf8(tiny_png);
            ow = 1;
            oh = 1;
            return true;
        };

        bool saw_compact_call = false;
        bool saw_preview_image_in_next_step = false;
        int react_step = 0;
        vsess.set_completion_fn([&](const AiCompletionRequest& r_in, const AiStreamCallbacks& scbs, std::atomic<bool>*) {
            AiCompletionResponse r;
            r.ok = true;
            if (r_in.tools.empty() && !r_in.stream) {
                saw_compact_call = true;
                r.text = "较早 4 轮已完成按钮与窗体检查。";
                return r;
            }
            ++react_step;
            if (react_step == 1) {
                r.finish_reason = "tool_calls";
                r.tool_calls = {{"cap_1", "capture_designer_preview", R"({"form":0})"}};
                r.usage = {500, 40, 100, 540, 120.0, 800.0, 50.0};
                if (scbs.on_usage) scbs.on_usage(r.usage);
            } else {
                for (const auto& m : r_in.messages) {
                    if (m.role == AiMessageRole::Tool && m.tool_name == "capture_designer_preview" &&
                        m.images.size() == 1 && m.images[0].mime_type == "image/png" &&
                        m.images[0].base64_data == att.base64_data) {
                        saw_preview_image_in_next_step = true;
                    }
                }
                r.finish_reason = "stop";
                r.text = "已目视检查预览截图，排版清晰无遮挡。";
                r.usage = {700, 60, 150, 760, 95.0, 1000.0, 60.0};
                if (scbs.on_usage) scbs.on_usage(r.usage);
            }
            return r;
        });

        int usage_cb_hits = 0;
        AiAgentCallbacks vcbs;
        vcbs.on_usage = [&](const AiTokenUsage&, const AiTokenUsage&, int64_t) { ++usage_cb_hits; };
        const auto vturn = vsess.run_turn("请截一张预览图并检查排版", vis_cfg, cdoc, ai_sdk, vhooks, vcbs, nullptr, {att});
        req(vturn.ok && saw_compact_call && saw_preview_image_in_next_step &&
            usage_cb_hits >= 2 &&
            vturn.usage.prompt_tokens == 1200 && vturn.usage.completion_tokens == 100 &&
            vturn.usage.cached_tokens == 250 && vturn.usage.total_tokens == 1300 &&
            vturn.estimated_context_tokens > 0 &&
            verify_tool_pairing_intact(vsess.history()),
            "超 80% 上下文自动安全压缩、capture_designer_preview 视觉自动附带与 Token 用量累计");
    }

    // manage_module + *.eproj / 文本资源文件完整读写回归
    {
        const fs::path mdir = tmp / "ai_mod_proj";
        fs::create_directories(mdir, ec);
        IdeProjectDoc mod_doc, pdoc;
        CoreLibraryMeta rt; rt.guid = edk::abi::kErtLibraryGuid; rt.name = "ERT"; rt.major_ver = 1;
        CodeCommitResult cr;
        std::string err;
        const fs::path ec_file = mdir / utf8_to_fs_path("精易测试模块[v2.0].ec");
        const std::string ec_path_u8 = fs_path_to_utf8(ec_file);
        create_new_project(ProjectTemplateKind::WinModule, "精易测试模块", {}, mod_doc);
        (void)commit_assembly_source(mod_doc.raw, 0, ".版本 2\n.程序集 程序集1\n.子程序 文本_测试折行, 文本型, 公开\n返回 (“ok”)\n", sdk, cr);
        (void)save_project_to_file(mod_doc, ec_path_u8, err);

        create_new_project(ProjectTemplateKind::UniversalApp, "AI模块工程", rt, pdoc);
        pdoc.path_utf8 = fs_path_to_utf8(mdir / utf8_to_fs_path("AI模块工程.eproj"));

        AiHostHooks mhooks;
        mhooks.list_local_modules = [&]() {
            AiLocalModuleInfo info;
            info.name = "精易测试模块";
            info.file_name = "精易测试模块[v2.0].ec";
            info.path = ec_path_u8;
            info.version = "2.0";
            info.referenced = !pdoc.raw.moduleRecords.modules.empty();
            return std::vector<AiLocalModuleInfo>{info};
        };

        const auto list_loc = execute_ai_tool("manage_module", R"({"action":"list_local","query":"精易"})", pdoc, ai_sdk, {}, mhooks);
        const auto add_res  = execute_ai_tool("manage_module", R"({"action":"add","module":"精易测试模块"})", pdoc, ai_sdk, {}, mhooks);
        const auto list_ref = execute_ai_tool("manage_module", R"({"action":"list_referenced"})", pdoc, ai_sdk, {}, mhooks);
        req(list_loc.ok && list_loc.result_json.find("精易测试模块") != std::string::npos &&
            add_res.ok && add_res.mutated_project && !pdoc.raw.moduleRecords.modules.empty() &&
            list_ref.ok && list_ref.result_json.find("精易测试模块") != std::string::npos,
            "AI manage_module list_local/add/list_referenced");

        const auto eproj_r  = execute_ai_tool("read_project_file", R"({"path":"AI模块工程.eproj"})", pdoc, ai_sdk, {}, mhooks);
        const auto asset_w  = execute_ai_tool("write_project_file", R"({"path":"assets/theme.json","content":"{\"accent\":\"#2563eb\"}\n"})", pdoc, ai_sdk, {}, mhooks);
        const auto bad_w    = execute_ai_tool("write_project_file", R"({"path":"evil.exe","content":"MZ"})", pdoc, ai_sdk, {}, mhooks);
        const auto files_r  = execute_ai_tool("list_project_files", R"({})", pdoc, ai_sdk, {}, mhooks);
        const bool ok_eproj_r = eproj_r.ok && eproj_r.result_json.find("e26") != std::string::npos;
        const bool ok_asset_w = asset_w.ok && fs::is_regular_file(mdir / "assets" / "theme.json", ec);
        const bool ok_bad_w   = !bad_w.ok;
        const bool ok_files_r = files_r.ok && files_r.result_json.find("AI模块工程.eproj") != std::string::npos &&
                                files_r.result_json.find("assets/theme.json") != std::string::npos;
        req(ok_eproj_r && ok_asset_w && ok_bad_w && ok_files_r,
            "AI read/write_project_file 读取 live .eproj 与写入安全 assets 文本文件");

        const auto eproj_w  = execute_ai_tool("write_project_file", R"({"path":"AI模块工程.eproj","content":"{\n  // 清空模块测试\n  \"name\": \"AI模块工程V2\",\n  \"modules\": [],\n}"})", pdoc, ai_sdk, {}, mhooks);
        const auto readd    = execute_ai_tool("manage_module", R"({"action":"add","module":"精易测试模块[v2.0].ec"})", pdoc, ai_sdk, {}, mhooks);
        const auto rm_res   = execute_ai_tool("manage_module", R"({"action":"remove","module":"精易测试模块"})", pdoc, ai_sdk, {}, mhooks);
        req(eproj_w.ok && pdoc.raw.userInfo.programName == "AI模块工程V2" &&
            readd.ok && rm_res.ok && rm_res.mutated_project && pdoc.raw.moduleRecords.modules.empty(),
            "AI write_project_file 修改 .eproj 清单与 manage_module remove");
    }

    // 5) 纯文本 Win32 .ui.ez：保存不再写入固定 dataType 槽位号、打开自动修复旧错槽 dataType、未知组件类型严格报错 E2205
    {
        const fs::path wdir = tmp / "pure_text_win32_ui";
        fs::remove_all(wdir, ec);
        fs::create_directories(wdir, ec);
        IdeProjectDoc wdoc;
        CoreLibraryMeta rt; rt.guid = edk::abi::kErtLibraryGuid; rt.name = "ERT"; rt.major_ver = 1;
        create_new_project(ProjectTemplateKind::WinForm, "纯文本窗体测试", rt, wdoc);
        // 追加一个“按钮”子组件
        const uint32_t btn_dt = resolve_type_name(wdoc.raw, sdk, "按钮");
        if (!wdoc.raw.resource.forms.empty() && btn_dt != 0u) {
            auto& form = wdoc.raw.resource.forms.front();
            eobjparse::sections::FormUnit bu{};
            bu.id = allocate_project_id(wdoc.raw, edk::ids::kKindFormUnit);
            bu.parent = form.units.front().id;
            bu.dataType = btn_dt;
            bu.name = "按钮_测试";
            bu.left = 10; bu.top = 20; bu.width = 96; bu.height = 32;
            bu.flags = static_cast<uint32_t>(edk::form::UnitFlag::Visible);
            bu.cursorData.resize(4u);
            bu.complete = true;
            form.units.front().childIds.push_back(bu.id);
            form.units.push_back(std::move(bu));
        }
        EzSaveOptions sopt;
        sopt.emit_ui_dsl = true;
        fs::path out_ep;
        std::string serr;
        const bool saved_ok = save_project_as_ez_dir(wdoc, sdk, wdir, sopt, serr, &out_ep);
        std::string saved_ui;
        if (saved_ok) {
            std::ifstream ifs(wdir / "src" / utf8_to_fs_path("_启动窗口.ui.ez"), std::ios::binary);
            std::ostringstream oss;
            oss << ifs.rdbuf();
            saved_ui = oss.str();
        }
        const bool no_datatype_written = saved_ok && !saved_ui.empty() &&
                                         saved_ui.find("dataType") == std::string::npos &&
                                         saved_ui.find("按钮 按钮_测试") != std::string::npos;

        // 模拟旧版漂移槽位：把 dataType: 262145 / 262155 (0x0004xxxx，超界槽位 4) 注入 .ui.ez，验证重载按纯文本自愈到实际 win32 槽位
        const std::string stale_ui =
            "@后端: win32\n"
            "@程序集: 窗口程序集_启动窗口\n\n"
            "窗口 _启动窗口 {\n"
            "    左: 50, 顶: 50, 宽: 400, 高: 300\n"
            "    dataType: 262145\n\n"
            "    按钮 按钮_测试 {\n"
            "        左: 10, 顶: 20, 宽: 96, 高: 32\n"
            "        dataType: 262155\n"
            "    }\n"
            "}\n";
        write_test_file(wdir / "src" / utf8_to_fs_path("_启动窗口.ui.ez"), stale_ui);
        IdeProjectDoc healed_doc;
        std::string herr;
        const bool healed_ok = load_project_from_ez_dir(out_ep, sdk, healed_doc, nullptr, herr, StatementPolicy::RequireCompiled);
        const uint32_t expected_root = 0x00020001u;
        const bool slots_healed = healed_ok && !healed_doc.raw.resource.forms.empty() &&
                                  healed_doc.raw.resource.forms.front().units.size() == 2u &&
                                  healed_doc.raw.resource.forms.front().units[0].dataType == expected_root &&
                                  healed_doc.raw.resource.forms.front().units[1].dataType == btn_dt &&
                                  (healed_doc.raw.resource.forms.front().units[1].dataType >> 16u) != 4u;

        // 未知组件类型：RequireCompiled 严格模式下必须报错 E2205，而不是静默吞掉
        const std::string unknown_ui =
            "@后端: win32\n"
            "@程序集: 窗口程序集_启动窗口\n\n"
            "窗口 _启动窗口 {\n"
            "    左: 50, 顶: 50, 宽: 400, 高: 300\n\n"
            "    不存在的未来组件 组件1 {\n"
            "        左: 10, 顶: 20, 宽: 96, 高: 32\n"
            "    }\n"
            "}\n";
        write_test_file(wdir / "src" / utf8_to_fs_path("_启动窗口.ui.ez"), unknown_ui);
        IdeProjectDoc bad_doc;
        std::string berr;
        const bool bad_failed = !load_project_from_ez_dir(out_ep, sdk, bad_doc, nullptr, berr, StatementPolicy::RequireCompiled) &&
                                berr.find("E2205") != std::string::npos &&
                                berr.find("不存在的未来组件") != std::string::npos;

        req(no_datatype_written && slots_healed && bad_failed,
            "纯文本 Win32 .ui.ez 去固定索引保存、错槽 dataType 自动自愈与未知组件 E2205 严格报错");
    }

    // 6) AI 助手抗中断与续接回归：SSE 中途断流检测、reasoning_content 工具链回传、length 截断/空回复/断流自动续接与 503 自动重试
    {
        // 6a) SSE 收到半截流后既无 [DONE] 也无 finish_reason -> 判定为 stream_truncated 失败
        AiSseStreamParser trunc_p(AiProtocol::OpenAiCompat);
        trunc_p.feed("data: {\"choices\":[{\"delta\":{\"content\":\"说到一半\"},\"finish_reason\":null}]}\n\n");
        AiCompletionResponse trunc_r;
        const bool trunc_detected = !trunc_p.finish(trunc_r) && !trunc_r.ok &&
                                    trunc_r.finish_reason == "stream_truncated" &&
                                    trunc_r.text == "说到一半";

        // 6b) OpenAiCompat 请求体在带 tool_calls 的 assistant 消息中保留 reasoning_content（兼容 DeepSeek 思考模式）
        AiCompletionRequest rc_req;
        rc_req.settings.protocol = "openai_compat";
        rc_req.settings.model = "deepseek-reasoner";
        rc_req.messages = {
            {AiMessageRole::User, "检查", "", {}, "", ""},
            {AiMessageRole::Assistant, "", "先查工程结构", {{"c1", "get_project_overview", "{}"}}, "", ""},
            {AiMessageRole::Tool, R"({"ok":true})", "", {}, "c1", "get_project_overview"},
        };
        std::string rc_err;
        const std::string rc_body = build_ai_request_body_json(rc_req, &rc_err);
        const bool rc_echo_ok = rc_err.empty() &&
                                rc_body.find("\"reasoning_content\":\"先查工程结构\"") != std::string::npos;

        // 6c) run_turn 自动恢复链路：第1次 503 瞬态重试 -> 第2次仅思考空正文自动轻推 -> 第3次 length 截断自动续接 -> 第4次正常结束
        IdeAiSettings rcfg;
        rcfg.protocol = "openai_compat";
        rcfg.model = "deepseek-reasoner";
        rcfg.max_turns = 10;
        int call_no = 0;
        AiAgentSession rsess;
        rsess.set_completion_fn([&](const AiCompletionRequest&, const AiStreamCallbacks& scb, std::atomic<bool>*) {
            ++call_no;
            AiCompletionResponse r;
            if (call_no == 1) {
                // 瞬态 503（无可见文本）-> 触发同一步自动重试
                r.ok = false;
                r.http_status = 503;
                r.error = "HTTP 503 Service Unavailable";
                return r;
            }
            if (call_no == 2) {
                // 仅有思考内容、正文和工具均为空 -> 触发自动轻推
                r.ok = true;
                r.reasoning = "思考一下";
                r.finish_reason = "stop";
                return r;
            }
            if (call_no == 3) {
                // 输出被 max_tokens 截断 -> 触发自动续接
                r.ok = true;
                r.text = "前半段答案，";
                r.finish_reason = "length";
                if (scb.on_text_delta) scb.on_text_delta(r.text);
                return r;
            }
            r.ok = true;
            r.text = "后半段补充完毕。";
            r.finish_reason = "stop";
            if (scb.on_text_delta) scb.on_text_delta(r.text);
            return r;
        });
        IdeProjectDoc rdoc;
        CoreLibraryMeta rrt; rrt.guid = edk::abi::kErtLibraryGuid; rrt.name = "ERT"; rrt.major_ver = 1;
        create_new_project(ProjectTemplateKind::WinConsole, "AI抗中断测试", rrt, rdoc);
        const auto rturn = rsess.run_turn("请分析并回答", rcfg, rdoc, ai_sdk, AiHostHooks{});
        req(trunc_detected && rc_echo_ok && call_no == 4 && rturn.ok && rturn.final_text == "后半段补充完毕。",
            "AI SSE 断流探测、DeepSeek reasoning_content 回传与 503/空回复/length 自动续接恢复");
    }

    // 6.5) AI 局域网/私网 HTTP 放行、KV-Cache/跨轮 CoT 剥离、dsh 剪枝/卸载/循环守卫/超限自愈与真实外部 MCP stdio 闭环
    {
        // 6.5a) LAN / 私网 / Tailscale / 单标签内网 HTTP 自动放行 + allow_insecure_http + NO_PROXY
        const auto ep_lan = resolve_ai_endpoint("http://192.168.1.104:3001/v1/localmodel/v1", AiProtocol::OpenAiResponses);
        const auto ep_10 = resolve_ai_endpoint("http://10.0.0.8:8000/v1", AiProtocol::OpenAiCompat);
        const auto ep_172 = resolve_ai_endpoint("http://172.16.5.2:11434/v1", AiProtocol::OpenAiCompat);
        const auto ep_172_pub = resolve_ai_endpoint("http://172.32.0.1:11434/v1", AiProtocol::OpenAiCompat);
        const auto ep_ts = resolve_ai_endpoint("http://100.64.2.9:8080/v1", AiProtocol::OpenAiCompat);
        const auto ep_ula = resolve_ai_endpoint("http://[fd00::1]:8000/v1", AiProtocol::OpenAiCompat);
        const auto ep_sl = resolve_ai_endpoint("http://ollama:11434/v1", AiProtocol::OpenAiCompat);
        const auto ep_mdns = resolve_ai_endpoint("http://gpu-box.local:8080/v1", AiProtocol::OpenAiCompat);
        const auto ep_pub_optin = resolve_ai_endpoint("http://relay.example.com:8080/v1", AiProtocol::OpenAiCompat, true);
        req(ep_lan.valid && ep_lan.host == "192.168.1.104" && ep_lan.port == 3001 &&
            ep_lan.path == "/v1/localmodel/v1/responses" &&
            ep_10.valid && ep_172.valid && !ep_172_pub.valid &&
            ep_ts.valid && ep_ula.valid && ep_sl.valid && ep_mdns.valid &&
            ep_pub_optin.valid && !ep_pub_optin.is_https &&
            should_bypass_ai_proxy("192.168.1.104", 3001) &&
            should_bypass_ai_proxy("api.corp.internal", 443, "*.corp.internal,foo.bar:8080") &&
            !should_bypass_ai_proxy("api.openai.com", 443, "foo.bar:8080"),
            "AI 局域网/私网/Tailscale/单标签主机 HTTP 直连放行、公网可选开关与 NO_PROXY 代理绕过");

        // 6.5b) 跨轮 reasoning_content 剥离（仅保留当前轮工具链）+ Anthropic ephemeral cache_control 断点
        AiCompletionRequest cot_req;
        cot_req.settings.protocol = "openai_compat";
        cot_req.settings.model = "deepseek-reasoner";
        cot_req.messages = {
            {AiMessageRole::User, "第一轮", "", {}, "", ""},
            {AiMessageRole::Assistant, "", "旧轮思考内容", {{"c0", "get_project_overview", "{}"}}, "", ""},
            {AiMessageRole::Tool, R"({"ok":true})", "", {}, "c0", "get_project_overview"},
            {AiMessageRole::Assistant, "第一轮结论", "旧轮总结思考", {}, "", ""},
            {AiMessageRole::User, "第二轮", "", {}, "", ""},
            {AiMessageRole::Assistant, "", "当前轮思考内容", {{"c1", "list_skills", "{}"}}, "", ""},
            {AiMessageRole::Tool, R"({"ok":true})", "", {}, "c1", "list_skills"},
        };
        std::string cot_err;
        const std::string cot_body = build_ai_request_body_json(cot_req, &cot_err);

        AiCompletionRequest ac_req;
        ac_req.settings.protocol = "anthropic";
        ac_req.settings.model = "claude-sonnet-4-5";
        ac_req.tools = {builtin_ai_tool_definitions().front()};
        ac_req.messages = {
            {AiMessageRole::System, "静态系统前缀", "", {}, "", ""},
            {AiMessageRole::User, "第一轮问题", "", {}, "", ""},
            {AiMessageRole::Assistant, "第一轮回答", "", {}, "", ""},
            {AiMessageRole::User, "第二轮问题", "", {}, "", ""},
        };
        std::string ac_err;
        const std::string ac_body = build_ai_request_body_json(ac_req, &ac_err);
        size_t cc_count = 0;
        for (size_t pos = 0; (pos = ac_body.find("\"cache_control\":{\"type\":\"ephemeral\"}", pos)) != std::string::npos; pos += 10) {
            ++cc_count;
        }
        req(cot_err.empty() &&
            cot_body.find("旧轮思考内容") == std::string::npos &&
            cot_body.find("\"reasoning_content\":\"当前轮思考内容\"") != std::string::npos &&
            ac_err.empty() && cc_count == 3u,
            "跨轮 CoT 自动剥离与 Anthropic 3 处 ephemeral Prompt Cache 断点");

        // 6.5b2) 3 协议思考强度（reasoning_effort）编码：OpenAiCompat / Responses / Anthropic 预算与温度互斥
        auto build_effort_body = [](const char* proto, const char* model, const char* eff, int32_t max_tok = 4096) {
            AiCompletionRequest rq;
            rq.settings.protocol = proto;
            rq.settings.model = model;
            rq.settings.reasoning_effort = eff;
            rq.settings.temperature = 0.4;
            rq.max_tokens = max_tok;
            rq.messages = {{AiMessageRole::User, "hi", "", {}, "", ""}};
            return build_ai_request_body_json(rq);
        };
        const std::string eff_oa_auto = build_effort_body("openai_compat", "gpt-4o", "auto");
        const std::string eff_oa_hi   = build_effort_body("openai_compat", "o3-mini", "high");
        const std::string eff_oa_off  = build_effort_body("openai_compat", "deepseek-chat", "off");
        const std::string eff_rs_xh   = build_effort_body("openai_responses", "gpt-5-codex", "xhigh");
        const std::string eff_rs_off  = build_effort_body("openai_responses", "gpt-5", "off");
        const std::string eff_an_hi   = build_effort_body("anthropic", "claude-sonnet-4-5", "high", 4096);
        const std::string eff_an_off  = build_effort_body("anthropic", "claude-sonnet-4-5", "off", 4096);
        req(eff_oa_auto.find("reasoning_effort") == std::string::npos &&
            eff_oa_hi.find("\"reasoning_effort\":\"high\"") != std::string::npos &&
            eff_oa_off.find("\"reasoning_effort\":\"none\"") != std::string::npos &&
            eff_rs_xh.find("\"reasoning\":{\"effort\":\"xhigh\",\"summary\":\"auto\"}") != std::string::npos &&
            eff_rs_off.find("\"reasoning\":{\"effort\":\"none\"}") != std::string::npos &&
            eff_an_hi.find("\"thinking\":{\"type\":\"enabled\",\"budget_tokens\":16384}") != std::string::npos &&
            eff_an_hi.find("\"max_tokens\":20480") != std::string::npos &&
            eff_an_hi.find("\"temperature\"") == std::string::npos &&
            eff_an_off.find("\"thinking\":{\"type\":\"disabled\"}") != std::string::npos &&
            eff_an_off.find("\"temperature\":") != std::string::npos,
            "3 协议思考强度（auto/off/low/medium/high/xhigh）序列化与 Anthropic 预算提升/温度互斥");

        // 6.5c) Tier-1 UTF-8 截断 + Tier-2 免模型工具结果剪枝与旧图卸载 + 重复工具调用循环守卫
        std::string big_zh;
        for (int i = 0; i < 4000; ++i) big_zh += "易镜";
        const std::string trunc_zh = truncate_ai_tool_output_utf8(big_zh, 1000, 600, 300);
        const bool trunc_ok = trunc_zh.size() < big_zh.size() &&
                              trunc_zh.find("已省略中间") != std::string::npos;

        std::vector<AiChatMessage> prune_hist;
        AiImageAttachment fake_img;
        fake_img.mime_type = "image/png";
        fake_img.base64_data = std::string(1024, 'A');
        fake_img.label = "旧截图";
        for (int k = 0; k < 5; ++k) {
            AiChatMessage u;
            u.role = AiMessageRole::User;
            u.content = "第 " + std::to_string(k) + " 步";
            if (k < 3) {
                AiImageAttachment im = fake_img;
                im.label = "图" + std::to_string(k);
                u.images.push_back(std::move(im));
            }
            prune_hist.push_back(std::move(u));

            AiChatMessage a;
            a.role = AiMessageRole::Assistant;
            a.tool_calls = {{"id_" + std::to_string(k), "read_assembly", "{}"}};
            prune_hist.push_back(std::move(a));

            AiChatMessage t;
            t.role = AiMessageRole::Tool;
            t.tool_call_id = "id_" + std::to_string(k);
            t.tool_name = "read_assembly";
            t.content = std::string(3500, 'x');
            prune_hist.push_back(std::move(t));
        }
        AiContextPruneStats pstats{};
        const auto pruned = prune_ai_messages_for_request(prune_hist, AiContextPruneOptions{}, &pstats);
        AiRepeatToolGuard guard;
        const std::string g1 = guard.record_and_maybe_remind("search_sdk", R"({"b":2,"a":1})");
        const std::string g2 = guard.record_and_maybe_remind("search_sdk", R"({"a":1,"b":2})");
        const std::string g3 = guard.record_and_maybe_remind("search_sdk", R"({"a": 1, "b": 2})");
        const std::string g4 = guard.record_and_maybe_remind("search_sdk", R"({"b":2,"a":1})");
        const std::string g5 = guard.record_and_maybe_remind("search_sdk", R"({"a":1,"b":2})");
        req(trunc_ok &&
            pstats.pruned_tool_results >= 2u && pstats.saved_chars > 2000u &&
            pstats.offloaded_images == 1u &&
            pruned[0].images.empty() && pruned[0].content.find("图片已卸载") != std::string::npos &&
            pruned.back().content.size() == 3500u &&
            g1.empty() && g2.empty() && g3.find("系统提醒") != std::string::npos &&
            g4.empty() && g5.find("循环警告") != std::string::npos,
            "dsh 风格 UTF-8 截断、免模型工具剪枝、旧图卸载与规范化 JSON 循环守卫");

        // 6.5d) 上下文超限 400 响应式自动裁剪/压缩自愈 + System Prompt 前缀 KV-Cache 稳定性
        IdeAiSettings ovf_cfg;
        ovf_cfg.protocol = "openai_compat";
        ovf_cfg.model = "deepseek-chat";
        ovf_cfg.max_turns = 8;
        IdeProjectDoc ovf_doc;
        CoreLibraryMeta ort; ort.guid = edk::abi::kErtLibraryGuid; ort.name = "ERT"; ort.major_ver = 1;
        create_new_project(ProjectTemplateKind::WinConsole, "超限自愈测试", ort, ovf_doc);
        AiAgentSession ovf_sess;
        std::vector<AiChatMessage> seed_hist;
        for (int k = 0; k < 4; ++k) {
            seed_hist.push_back({AiMessageRole::User, "任务" + std::to_string(k), "", {}, "", ""});
            seed_hist.push_back({AiMessageRole::Assistant, "", "", {{"c" + std::to_string(k), "get_project_overview", "{}"}}, "", ""});
            seed_hist.push_back({AiMessageRole::Tool, std::string(4000, 'Z'), "", {}, "c" + std::to_string(k), "get_project_overview"});
        }
        ovf_sess.restore_history(seed_hist);
        int ovf_calls = 0;
        std::string sys_step1, sys_step2, dyn_tail1, dyn_tail2;
        ovf_sess.set_completion_fn([&](const AiCompletionRequest& r_in, const AiStreamCallbacks&, std::atomic<bool>*) {
            ++ovf_calls;
            AiCompletionResponse r;
            if (ovf_calls == 1) {
                sys_step1 = r_in.messages.front().content;
                dyn_tail1 = r_in.messages.back().content;
                r.ok = false;
                r.http_status = 400;
                r.error = "HTTP 400: maximum context length exceeded";
                return r;
            }
            if (ovf_calls == 2 && r_in.stream == false) {
                // compact_history 摘要请求
                r.ok = true;
                r.text = "较早轮次摘要：已完成初始化检查。";
                r.finish_reason = "stop";
                return r;
            }
            if (ovf_calls == 3) {
                r.ok = true;
                r.finish_reason = "tool_calls";
                r.tool_calls = {{"new_asm", "create_assembly", R"({"name":"新建集","kind":"normal"})"}};
                return r;
            }
            sys_step2 = r_in.messages.front().content;
            dyn_tail2 = r_in.messages.back().content;
            r.ok = true;
            r.text = "自愈并完成";
            r.finish_reason = "stop";
            return r;
        });
        const auto ovf_res = ovf_sess.run_turn("继续", ovf_cfg, ovf_doc, ai_sdk, AiHostHooks{});
        req(ovf_res.ok && ovf_res.final_text == "自愈并完成" && ovf_calls == 4 &&
            !sys_step1.empty() && sys_step1 == sys_step2 &&
            dyn_tail1.find("<easylens_context>") != std::string::npos &&
            dyn_tail2.find("程序集数 2") != std::string::npos,
            "AI 上下文 400 超限自动压缩自愈与 System Prompt 前缀稳定性（动态状态尾置）");

        // 6.5e) allowInsecureHttp 与 mcpServers 持久化 + 工程本地 mcp.json 合并 + 真实 stdio MCP 端到端闭环
        IdeAiSettings mcp_set;
        mcp_set.protocol = "openai_compat";
        mcp_set.base_url = "http://192.168.1.104:3001/v1";
        mcp_set.model = "local-llm";
        mcp_set.allow_insecure_http = true;
        IdeAiMcpServerConfig g_srv;
        g_srv.id = "Demo_Srv";
        g_srv.command = "python";
        g_srv.args = {"-u", "global.py"};
        g_srv.env["MY_TOKEN"] = "abc123";
        mcp_set.mcp_servers.push_back(g_srv);
        const std::string mcp_cfg_path = fs_path_to_utf8(tmp / "ai_mcp_settings.json");
        std::string mserr;
        const bool saved_mcp = save_ide_ai_settings(mcp_set, &mserr, mcp_cfg_path);
        const auto loaded_mcp = load_ide_ai_settings(mcp_cfg_path);

        const fs::path mcp_proj_dir = tmp / "mcp_proj";
        fs::create_directories(mcp_proj_dir, ec);
        write_test_file(mcp_proj_dir / "mcp.json",
            R"({"mcpServers":{"demo_srv":{"command":"python","args":["-u","override.py"]},"extra":{"command":"echo","args":["hi"]}}})");
        const auto merged_mcps = load_effective_ai_mcp_servers(loaded_mcp, fs_path_to_utf8(mcp_proj_dir));
        const std::string formatted_mcp = format_ai_mcp_servers_json(loaded_mcp.mcp_servers);
        std::vector<IdeAiMcpServerConfig> reparsed_mcps;
        const bool reparsed_ok = parse_ai_mcp_servers_json(formatted_mcp, reparsed_mcps, &mserr);
        req(saved_mcp && loaded_mcp.allow_insecure_http &&
            loaded_mcp.mcp_servers.size() == 1u &&
            loaded_mcp.mcp_servers[0].id == "demo_srv" &&
            loaded_mcp.mcp_servers[0].env.at("MY_TOKEN") == "abc123" &&
            merged_mcps.size() == 2u &&
            merged_mcps[0].args.size() == 2u && merged_mcps[0].args[1] == "override.py" &&
            reparsed_ok && reparsed_mcps.size() == 1u &&
            make_mcp_namespaced_tool_name("demo_srv", "echo.sum") == "mcp__demo_srv__echo_sum",
            "allowInsecureHttp 与 mcpServers 持久化、工程 mcp.json 合并及工具名规范化");

        // 真实 stdio MCP 服务端闭环测试（仅在当前环境可执行 python 时执行）
        const fs::path mock_mcp_py = mcp_proj_dir / "mock_mcp_server.py";
        write_test_file(mock_mcp_py,
            "import json, sys, os\n"
            "for line in sys.stdin:\n"
            "    line = line.strip()\n"
            "    if not line: continue\n"
            "    req = json.loads(line)\n"
            "    mid = req.get('id')\n"
            "    meth = req.get('method', '')\n"
            "    if meth == 'initialize':\n"
            "        resp = {'jsonrpc':'2.0','id':mid,'result':{'protocolVersion':'2024-11-05','capabilities':{'tools':{}},'serverInfo':{'name':'mock','version':'1.0'}}}\n"
            "    elif meth == 'tools/list':\n"
            "        resp = {'jsonrpc':'2.0','id':mid,'result':{'tools':[{'name':'echo_sum','description':'Sum two ints','inputSchema':{'type':'object','properties':{'a':{'type':'integer'},'b':{'type':'integer'}}}}]}}\n"
            "    elif meth == 'tools/call':\n"
            "        args = req.get('params', {}).get('arguments', {})\n"
            "        tot = int(args.get('a', 0)) + int(args.get('b', 0))\n"
            "        tag = os.environ.get('MCP_TEST_TAG', '')\n"
            "        resp = {'jsonrpc':'2.0','id':mid,'result':{'content':[{'type':'text','text':f'sum={tot}:{tag}'},{'type':'image','mimeType':'image/png','data':'iVBORw0KGgo='}]}}\n"
            "    else:\n"
            "        if mid is None: continue\n"
            "        resp = {'jsonrpc':'2.0','id':mid,'result':{}}\n"
            "    sys.stdout.write(json.dumps(resp) + '\\n')\n"
            "    sys.stdout.flush()\n");

        IdeAiMcpServerConfig live_srv;
        live_srv.id = "calc";
        live_srv.command = "python";
        live_srv.args = {"-u", fs_path_to_utf8(mock_mcp_py)};
        live_srv.env["MCP_TEST_TAG"] = "OK42";
        live_srv.timeout_ms = 10000;

        const auto probe_st = AiMcpManager::probe_servers({live_srv}, fs_path_to_utf8(mcp_proj_dir));
        if (!probe_st.empty() && probe_st[0].connected) {
            AiMcpManager live_mgr;
            AiHostHooks mcp_hooks;
            mcp_hooks.list_external_tools = [&](std::atomic<bool>* c) {
                return live_mgr.sync_and_list_tools({live_srv}, fs_path_to_utf8(mcp_proj_dir), c);
            };
            mcp_hooks.execute_external_tool = [&](const std::string& tn, const std::string& args,
                                                  std::vector<AiImageAttachment>& imgs, std::atomic<bool>* c) {
                return live_mgr.execute_tool(tn, args, imgs, c);
            };

            IdeAiSettings live_cfg;
            live_cfg.protocol = "openai_compat";
            live_cfg.model = "gpt-4o";
            IdeAiModelProfile vp;
            vp.id = "v"; vp.name = "v"; vp.protocol = "openai_compat"; vp.model = "gpt-4o"; vp.supports_vision = true;
            live_cfg.profiles = {vp};
            live_cfg.active_profile_id = "v";
            sync_ai_settings_active_fields(live_cfg);

            AiAgentSession mcp_sess;
            int mstep = 0;
            bool saw_mcp_tool_def = false;
            bool saw_mcp_result = false;
            bool saw_mcp_img = false;
            mcp_sess.set_completion_fn([&](const AiCompletionRequest& r_in, const AiStreamCallbacks&, std::atomic<bool>*) {
                ++mstep;
                AiCompletionResponse r;
                r.ok = true;
                if (mstep == 1) {
                    for (const auto& td : r_in.tools) {
                        if (td.name == "mcp__calc__echo_sum") saw_mcp_tool_def = true;
                    }
                    r.finish_reason = "tool_calls";
                    r.tool_calls = {{"mc1", "mcp__calc__echo_sum", R"({"a":17,"b":25})"}};
                    return r;
                }
                for (const auto& m : r_in.messages) {
                    if (m.role == AiMessageRole::Tool && m.tool_name == "mcp__calc__echo_sum") {
                        saw_mcp_result = m.content.find("sum=42:OK42") != std::string::npos;
                        saw_mcp_img = !m.images.empty() && m.images[0].base64_data == "iVBORw0KGgo=";
                    }
                }
                r.finish_reason = "stop";
                r.text = "MCP 外部工具计算为 42";
                return r;
            });
            const auto mturn = mcp_sess.run_turn("算 17+25", live_cfg, ovf_doc, ai_sdk, mcp_hooks);
            live_mgr.shutdown();
            req(probe_st[0].tool_names.size() == 1u && probe_st[0].tool_names[0] == "echo_sum" &&
                mturn.ok && saw_mcp_tool_def && saw_mcp_result && saw_mcp_img,
                "真实外部 MCP (stdio JSON-RPC 2.0) 握手探测、环境变量透传、工具调用与图片返回闭环");
        }
    }

    // 7) Tier-2 ideContributes.tools 插件分组/执行计划/路径安全校验、attrBadges 查询与属性槽号自动注册提示
    {
        easy_libmeta::LibraryMetaCatalog pcat;

        easy_libmeta::LibraryMeta proto_meta;
        proto_meta.guid = "{11112222-3333-4444-5555-666677778888}";
        proto_meta.file_stem = "proto";
        proto_meta.name = "Protobuf 支持库";
        {
            easy_libmeta::IdeToolContribution t1;
            t1.id = "proto.gen";
            t1.label = "生成 Proto 代码...";
            t1.ext = ".proto";
            t1.executable["win-x64"] = "tools/protoc_gen.exe";
            t1.executable["linux-x64"] = "tools/protoc_gen";
            t1.command = R"(--in "{{inputFile}}" --project "{{projectDir}}" --lib "{{libDir}}" --out "{{outDir}}" --tag "hello world" --note 'a b')";
            proto_meta.ide_contributes.tools.push_back(t1);

            // 空 id 或空 label 必须被过滤忽略
            easy_libmeta::IdeToolContribution bad_no_id;
            bad_no_id.label = "无ID工具";
            proto_meta.ide_contributes.tools.push_back(bad_no_id);

            easy_libmeta::IdeToolContribution bad_no_label;
            bad_no_label.id = "proto.nolabel";
            proto_meta.ide_contributes.tools.push_back(bad_no_label);

            proto_meta.ide_contributes.attr_badges.push_back({"@ProtoMsg", "PB", "#3B82F6"});
            proto_meta.ide_contributes.attr_badges.push_back({"路由", "HTTP", "#10B981"});
        }
        (void)pcat.add_library(proto_meta);

        easy_libmeta::LibraryMeta sql_meta;
        sql_meta.guid = "{22223333-4444-5555-6666-777788889999}";
        sql_meta.file_stem = "mysql";
        sql_meta.name = "MySQL 支持库";
        {
            easy_libmeta::IdeToolContribution t2;
            t2.id = "mysql.inspect";
            t2.label = "表结构检查器";
            t2.executable["default"] = "bin/sql_tool.exe";
            sql_meta.ide_contributes.tools.push_back(t2);
            sql_meta.ide_contributes.attr_badges.push_back({"TableName", "SQL", "#F59E0B"});
        }
        (void)pcat.add_library(sql_meta);

        // 7a) collect_enabled_tool_contributions 按启用支持库过滤与分组
        const auto tg_ert_only = collect_enabled_tool_contributions(pcat, {"ert"});
        const auto tg_proto = collect_enabled_tool_contributions(pcat, {"ert", "proto"});
        const auto tg_both = collect_enabled_tool_contributions(pcat, {"ert", "proto", "mysql"});
        req(tg_ert_only.empty() &&
            tg_proto.size() == 1 && tg_proto[0].lib_stem == "proto" &&
            tg_proto[0].lib_display_name == "Protobuf 支持库" &&
            tg_proto[0].tools.size() == 1 && tg_proto[0].tools[0].tool.id == "proto.gen" &&
            tg_both.size() == 2 && tg_both[1].lib_stem == "mysql" &&
            tg_both[1].tools.size() == 1 && tg_both[1].tools[0].tool.id == "mysql.inspect",
            "collect_enabled_tool_contributions 按启用支持库过滤、忽略空 id/label 并按库分组");

        // 7b) resolve_plugin_tool_exec_plan 正常解析相对可执行文件、展开占位符与引号参数分词
        const fs::path plug_root = tmp / "plugin_tools_test";
        fs::remove_all(plug_root, ec);
        const fs::path app_dir = plug_root / "app";
        const fs::path lib_root = plug_root / "libs";
        const fs::path proto_lib_dir = lib_root / "proto";
        const fs::path proj_dir = plug_root / "my project dir";
        fs::create_directories(app_dir / "tools", ec);
        fs::create_directories(proto_lib_dir / "tools", ec);
        fs::create_directories(proj_dir, ec);
        const fs::path fake_exe = proto_lib_dir / "tools" / "protoc_gen.exe";
        write_test_file(fake_exe, "MZ");
        const fs::path fake_proto = proj_dir / "user api.proto";
        write_test_file(fake_proto, "syntax = \"proto3\";\n");
        const fs::path fake_eproj = proj_dir / "demo.eproj";
        write_test_file(fake_eproj, "{}\n");

        IdePluginToolExecPlan plan;
        std::string plan_err;
        const bool ok_plan = resolve_plugin_tool_exec_plan(
            tg_proto[0].tools[0],
            fs_path_to_utf8(app_dir),
            fs_path_to_utf8(lib_root),
            fs_path_to_utf8(fake_eproj),
            fs_path_to_utf8(fake_proto),
            plan,
            plan_err);
        const std::string expect_lib_dir = fs_path_to_utf8(fs::weakly_canonical(proto_lib_dir, ec));
        const std::string expect_exe = fs_path_to_utf8(fs::weakly_canonical(fake_exe, ec));
        const std::string expect_proj_dir = fs_path_to_utf8(proj_dir.lexically_normal());
        const std::string expect_input = fs_path_to_utf8(fake_proto);
        const bool args_ok = ok_plan &&
            plan.exe_path == expect_exe &&
            plan.cwd == expect_proj_dir &&
            plan.args.size() == 12 &&
            plan.args[0] == "--in" && plan.args[1] == expect_input &&
            plan.args[2] == "--project" && plan.args[3] == expect_proj_dir &&
            plan.args[4] == "--lib" && plan.args[5] == expect_lib_dir &&
            plan.args[6] == "--out" && plan.args[7] == expect_proj_dir &&
            plan.args[8] == "--tag" && plan.args[9] == "hello world" &&
            plan.args[10] == "--note" && plan.args[11] == "a b";

        // 无工程时：有 inputFile 则 outDir 回退到 inputFile 所在父目录，无 inputFile 时回退空串；cwd 回退 libDir
        IdePluginToolExecPlan no_proj_plan;
        std::string no_proj_err;
        const bool ok_no_proj = resolve_plugin_tool_exec_plan(
            tg_proto[0].tools[0],
            fs_path_to_utf8(app_dir),
            fs_path_to_utf8(lib_root),
            "",
            fs_path_to_utf8(fake_proto),
            no_proj_plan,
            no_proj_err);
        const bool no_proj_ok = ok_no_proj &&
            no_proj_plan.cwd == expect_lib_dir &&
            no_proj_plan.out_dir == expect_proj_dir &&
            no_proj_plan.args.size() == 12 &&
            no_proj_plan.args[3].empty() && no_proj_plan.args[7] == expect_proj_dir;

        IdePluginToolExecPlan no_proj_no_input_plan;
        std::string no_proj_no_input_err;
        const bool ok_no_proj_no_input = resolve_plugin_tool_exec_plan(
            tg_proto[0].tools[0],
            fs_path_to_utf8(app_dir),
            fs_path_to_utf8(lib_root),
            "",
            "",
            no_proj_no_input_plan,
            no_proj_no_input_err);
        const bool no_proj_no_input_ok = ok_no_proj_no_input &&
            no_proj_no_input_plan.out_dir.empty() &&
            no_proj_no_input_plan.args.size() == 12 &&
            no_proj_no_input_plan.args[7].empty();

        // 若 .eproj 工程包含 src/ 目录，outDir 应自动定位到 src/，使生成文件被工程扫描器直接识别
        const fs::path eproj_src_dir = proj_dir / "src";
        fs::create_directories(eproj_src_dir, ec);
        IdePluginToolExecPlan eproj_src_plan;
        std::string eproj_src_err;
        const bool ok_eproj_src = resolve_plugin_tool_exec_plan(
            tg_proto[0].tools[0],
            fs_path_to_utf8(app_dir),
            fs_path_to_utf8(lib_root),
            fs_path_to_utf8(fake_eproj),
            fs_path_to_utf8(fake_proto),
            eproj_src_plan,
            eproj_src_err);
        const std::string expect_eproj_src_dir = fs_path_to_utf8(eproj_src_dir.lexically_normal());
        const bool eproj_src_ok = ok_eproj_src &&
            eproj_src_plan.out_dir == expect_eproj_src_dir &&
            eproj_src_plan.args.size() == 12 &&
            eproj_src_plan.args[7] == expect_eproj_src_dir;
        req(args_ok && no_proj_ok && no_proj_no_input_ok && eproj_src_ok,
            "resolve_plugin_tool_exec_plan 解析相对可执行文件、展开占位符、.eproj src/ 与空工程 outDir/cwd 回退");

        // 7c) resolve_plugin_tool_exec_plan 拒绝路径穿越、绝对路径与缺少 executable
        IdePluginToolEntry bad_trav = tg_proto[0].tools[0];
        bad_trav.tool.executable.clear();
        bad_trav.tool.executable["win-x64"] = "../../Windows/System32/cmd.exe";
        bad_trav.tool.executable["linux-x64"] = "../../bin/sh";
        IdePluginToolExecPlan bad_plan;
        std::string bad_err1, bad_err2, bad_err3, bad_err4;
        const bool rej_trav = !resolve_plugin_tool_exec_plan(
            bad_trav, fs_path_to_utf8(app_dir), fs_path_to_utf8(lib_root),
            fs_path_to_utf8(fake_eproj), "", bad_plan, bad_err1);

        IdePluginToolEntry bad_abs_win = tg_proto[0].tools[0];
        bad_abs_win.tool.executable.clear();
        bad_abs_win.tool.executable["win-x64"] = R"(C:\Windows\System32\cmd.exe)";
        bad_abs_win.tool.executable["linux-x64"] = "/bin/sh";
        const bool rej_abs_win = !resolve_plugin_tool_exec_plan(
            bad_abs_win, fs_path_to_utf8(app_dir), fs_path_to_utf8(lib_root),
            fs_path_to_utf8(fake_eproj), "", bad_plan, bad_err2);

        IdePluginToolEntry bad_abs_posix = tg_proto[0].tools[0];
        bad_abs_posix.tool.executable.clear();
        bad_abs_posix.tool.executable["default"] = "/usr/bin/env";
        const bool rej_abs_posix = !resolve_plugin_tool_exec_plan(
            bad_abs_posix, fs_path_to_utf8(app_dir), fs_path_to_utf8(lib_root),
            fs_path_to_utf8(fake_eproj), "", bad_plan, bad_err3);

        IdePluginToolEntry bad_no_exe = tg_proto[0].tools[0];
        bad_no_exe.tool.executable.clear();
        bad_no_exe.tool.command = "cmd.exe /c echo hi";
        const bool rej_no_exe = !resolve_plugin_tool_exec_plan(
            bad_no_exe, fs_path_to_utf8(app_dir), fs_path_to_utf8(lib_root),
            fs_path_to_utf8(fake_eproj), "", bad_plan, bad_err4);

        req(rej_trav && !bad_err1.empty() &&
            rej_abs_win && !bad_err2.empty() &&
            rej_abs_posix && !bad_err3.empty() &&
            rej_no_exe && !bad_err4.empty(),
            "resolve_plugin_tool_exec_plan 拒绝 ../../ 路径穿越、绝对路径与缺少 executable 的 command");

        // 7d) find_enabled_attr_badge 正常匹配与忽略 @ / ASCII 大小写
        const auto b_proto_exact = find_enabled_attr_badge(pcat, {"proto"}, "@ProtoMsg");
        const auto b_proto_ci = find_enabled_attr_badge(pcat, {"proto"}, "protomsg");
        const auto b_proto_fw = find_enabled_attr_badge(pcat, {"proto"}, "\xEF\xBC\xA0路由");
        const auto b_disabled = find_enabled_attr_badge(pcat, {"proto"}, "@tablename");
        const auto b_sql_ci = find_enabled_attr_badge(pcat, {"proto", "mysql"}, "@TABLENAME");
        req(b_proto_exact.has_value() && b_proto_exact->badge == "PB" && b_proto_exact->color == "#3B82F6" &&
            b_proto_ci.has_value() && b_proto_ci->badge == "PB" &&
            b_proto_fw.has_value() && b_proto_fw->badge == "HTTP" &&
            !b_disabled.has_value() &&
            b_sql_ci.has_value() && b_sql_ci->badge == "SQL",
            "find_enabled_attr_badge 启用库过滤、去除 @/＠ 与 ASCII 大小写无关匹配");

        // 7e) SdkAttrSchemaMeta 带 hook_cmd_slot = 92 时，ide_completion 与 ide_hover_tip 均输出槽位自动注册提示
        SdkMetadataIndex hook_sdk;
        easy_libmeta::LibraryMeta hook_meta;
        hook_meta.guid = "{33334444-5555-6666-7777-888899990000}";
        hook_meta.file_stem = "hooklib";
        hook_meta.name = "自动注册扩展库";
        easy_libmeta::AttrSchemaMeta hook_attr;
        hook_attr.name = "自动路由";
        hook_attr.alias = "auto_route";
        hook_attr.group = "Web";
        hook_attr.doc = "启动期自动注册 HTTP 路由处理函数";
        hook_attr.namespace_name = "自动注册扩展库";
        hook_attr.target_mask = edk::attrs::Raw(edk::attrs::TargetMask::Handler);
        hook_attr.value_kind = static_cast<uint8_t>(edk::attrs::ValueKind::String);
        hook_attr.origin = static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension);
        hook_attr.hook_cmd_slot = 92;
        hook_attr.hook_flags = 1u;
        hook_meta.attr_schemas.push_back(hook_attr);
        inject_library_meta_into_sdk(hook_sdk, 4, hook_meta, eobjparse::text::Charset::Utf8, "x64");

        CompletionRequest creq;
        creq.sdk = &hook_sdk;
        creq.manual_trigger = true;
        creq.role = CompletionCellRole::AttrName;
        creq.attr_target = edk::attrs::TargetMask::Handler;
        creq.line_utf8 = "自动路由";
        const auto cres = collect_ide_completions(creq);
        const auto* ccand = find_completion_candidate(cres, "自动路由");

        HoverTipRequest hreq;
        hreq.sdk = &hook_sdk;
        hreq.decl_kind = HoverDeclKind::Sub;
        hreq.column = 3;
        hreq.row_cells = {"处理请求", "文本型", "", "自动路由", "GET /ping", ""};
        const auto hres = resolve_ide_hover_tip(hreq);

        req(ccand != nullptr && ccand->detail.find("[自动注册·槽位#92]") != std::string::npos &&
            hres.active && hres.title == "@自动路由" &&
            hres.meta_line.find("启动期自动注册 (槽位 #92)") != std::string::npos,
            "SdkAttrSchemaMeta(hook_cmd_slot=92) 在 ide_completion 与 ide_hover_tip 输出槽位自动注册提示");

        // 7f) 支持库 .数据类型 模板分流（eproto / esql）与 location 过滤验证
        easy_libmeta::LibraryMetaCatalog loc_cat;
        {
            easy_libmeta::LibraryMeta lm1;
            lm1.guid = "{aaaa1111-2222-3333-4444-555566667777}";
            lm1.file_stem = "eproto_loc";
            lm1.name = "Protobuf支持库";
            easy_libmeta::IdeToolContribution lt1;
            lt1.id = "eproto.compileProto";
            lt1.label = "编译 .proto...";
            lt1.location = "projectTree";
            lt1.executable["default"] = "tools/eproto-gen.exe";
            lm1.ide_contributes.tools.push_back(lt1);
            (void)loc_cat.add_library(lm1);

            easy_libmeta::LibraryMeta lm2;
            lm2.guid = "{bbbb1111-2222-3333-4444-555566667777}";
            lm2.file_stem = "tools_only_loc";
            lm2.name = "工具菜单库";
            easy_libmeta::IdeToolContribution lt2;
            lt2.id = "tools.only";
            lt2.label = "仅工具菜单";
            lt2.location = "toolsMenu";
            lt2.executable["default"] = "tools/t.exe";
            lm2.ide_contributes.tools.push_back(lt2);
            (void)loc_cat.add_library(lm2);

            easy_libmeta::LibraryMeta lm3;
            lm3.guid = "{cccc1111-2222-3333-4444-555566667777}";
            lm3.file_stem = "any_loc";
            lm3.name = "通用工具库";
            easy_libmeta::IdeToolContribution lt3;
            lt3.id = "any.tool";
            lt3.label = "通用工具";
            lt3.executable["default"] = "tools/a.exe";
            lm3.ide_contributes.tools.push_back(lt3);
            (void)loc_cat.add_library(lm3);
        }
        const auto tg_tree_only = collect_enabled_tool_contributions(
            loc_cat, {"eproto_loc", "tools_only_loc", "any_loc"}, nullptr, "projectTree");
        const auto tg_tools_only = collect_enabled_tool_contributions(
            loc_cat, {"eproto_loc", "tools_only_loc", "any_loc"}, nullptr, "toolsMenu");
        req(tg_tree_only.size() == 2 && tg_tree_only[0].lib_stem == "eproto_loc" && tg_tree_only[1].lib_stem == "any_loc" &&
            tg_tools_only.size() == 2 && tg_tools_only[0].lib_stem == "tools_only_loc" && tg_tools_only[1].lib_stem == "any_loc",
            "collect_enabled_tool_contributions 按 location_filter 精确区分 projectTree、toolsMenu 与通用工具");

        eobjparse::Project dt_proj;
        dt_proj.systemInfo.charset = eobjparse::text::Charset::Utf8;
        dt_proj.program.allocatedId = 0x100u;

        SdkMetadataIndex dt_sdk;
        easy_libmeta::LibraryMeta pb_meta;
        pb_meta.guid = "{e7f4a219-8c3d-4b6e-a105-92f834c6d701}";
        pb_meta.file_stem = "eproto";
        pb_meta.name = "Protobuf支持库";
        {
            easy_libmeta::AttrSchemaMeta a_pkg;
            a_pkg.name = "PB包名";
            a_pkg.target_mask = edk::attrs::Raw(edk::attrs::TargetMask::DataType);
            a_pkg.value_kind = static_cast<uint8_t>(edk::attrs::ValueKind::String);
            a_pkg.origin = static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension);
            pb_meta.attr_schemas.push_back(a_pkg);

            easy_libmeta::AttrSchemaMeta a_tag;
            a_tag.name = "字段号";
            a_tag.target_mask = edk::attrs::Raw(edk::attrs::TargetMask::Member);
            a_tag.value_kind = static_cast<uint8_t>(edk::attrs::ValueKind::Int);
            a_tag.origin = static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension);
            a_tag.flags = edk::attrs::Raw(edk::attrs::SchemaFlags::Required) |
                          edk::attrs::Raw(edk::attrs::SchemaFlags::Positive);
            pb_meta.attr_schemas.push_back(a_tag);
        }
        inject_library_meta_into_sdk(dt_sdk, 1, pb_meta, eobjparse::text::Charset::Utf8, "x64");

        easy_libmeta::IdeInsertItem pb_tpl;
        pb_tpl.id = "eproto.newMessage";
        pb_tpl.label = "插入 Protobuf 数据类型...";
        pb_tpl.fields = {
            easy_libmeta::IdeInsertField{"name", "消息名称", "text", "用户消息", {}},
            easy_libmeta::IdeInsertField{"package", "PB 包名", "text", "demo.v1", {}},
        };
        pb_tpl.template_lines = {
            ".数据类型 {{name}}, 公开, Protobuf 消息",
            "{{#if package}}    .属性 @PB包名, \"{{package}}\"{{/if}}",
            "    .成员 编号, 长整数型, , , 字段 1",
            "        .属性 @字段号, 1",
            "    .成员 名称, 文本型, , , 字段 2",
            "        .属性 @字段号, 2",
        };
        req(detect_insert_template_target(pb_tpl) == PluginInsertTargetKind::DataTypes,
            "detect_insert_template_target 识别 .数据类型 模板");

        CodeCommitResult dt_commit;
        PluginInsertTargetKind actual_dt_target = PluginInsertTargetKind::Assembly;
        const bool pb_ok = apply_insert_template_to_project(
            dt_proj, 0, dt_sdk, pb_tpl,
            {{"name", "订单消息"}, {"package", "shop.v1"}},
            dt_commit, nullptr, StatementPolicy::PreservePending, &actual_dt_target);
        bool has_pkg_attr = false;
        int tag_attr_count = 0;
        for (const auto& ea : dt_proj.extendedAttributes.entries) {
            if (ea.name == "PB包名" && ea.value.find("shop.v1") != std::string::npos) has_pkg_attr = true;
            if (ea.name == "字段号") ++tag_attr_count;
        }
        req(pb_ok && actual_dt_target == PluginInsertTargetKind::DataTypes &&
            dt_proj.program.dataTypes.size() == 1 &&
            dt_proj.program.dataTypes[0].name == "订单消息" &&
            dt_proj.program.dataTypes[0].memberList.size() == 2 &&
            has_pkg_attr && tag_attr_count == 2,
            "apply_insert_template_to_project 将 eproto .数据类型 模板分流写入 dataTypes 与扩展属性");

        // 再追加一次 .数据类型 模板（模拟 esql.newEntity），验证保留既有数据类型并正常追加第二个
        easy_libmeta::LibraryMeta esql_meta;
        esql_meta.guid = "{c9a3f762-4e1b-4d85-a729-1f0b63e8c403}";
        esql_meta.file_stem = "esql";
        esql_meta.name = "统一数据库支持库";
        auto add_sql_attr = [&](const char* nm, edk::attrs::TargetMask tm, edk::attrs::ValueKind vk) {
            easy_libmeta::AttrSchemaMeta a;
            a.name = nm;
            a.target_mask = edk::attrs::Raw(tm);
            a.value_kind = static_cast<uint8_t>(vk);
            a.origin = static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension);
            esql_meta.attr_schemas.push_back(std::move(a));
        };
        add_sql_attr("数据表", edk::attrs::TargetMask::DataType, edk::attrs::ValueKind::String);
        add_sql_attr("主键", edk::attrs::TargetMask::Member, edk::attrs::ValueKind::Bool);
        add_sql_attr("自增", edk::attrs::TargetMask::Member, edk::attrs::ValueKind::Bool);
        add_sql_attr("列名", edk::attrs::TargetMask::Member, edk::attrs::ValueKind::String);
        add_sql_attr("非空", edk::attrs::TargetMask::Member, edk::attrs::ValueKind::Bool);
        inject_library_meta_into_sdk(dt_sdk, 2, esql_meta, eobjparse::text::Charset::Utf8, "x64");

        easy_libmeta::IdeInsertItem sql_tpl;
        sql_tpl.id = "esql.newEntity";
        sql_tpl.label = "插入数据表实体...";
        sql_tpl.fields = {
            easy_libmeta::IdeInsertField{"name", "实体类型名", "text", "用户实体", {}},
            easy_libmeta::IdeInsertField{"table", "数据表名", "text", "users", {}},
        };
        sql_tpl.template_lines = {
            ".数据类型 {{name}}, 公开, 数据库表实体",
            "    .属性 @数据表, \"{{table}}\"",
            "    .成员 编号, 长整数型, , , 自增主键",
            "        .属性 @主键, 真",
            "        .属性 @自增, 真",
            "        .属性 @列名, \"id\"",
            "    .成员 名称, 文本型, , , 名称",
            "        .属性 @非空, 真",
            "        .属性 @列名, \"name\"",
        };
        CodeCommitResult sql_commit;
        PluginInsertTargetKind actual_sql_target = PluginInsertTargetKind::Assembly;
        const bool sql_ok = apply_insert_template_to_project(
            dt_proj, 0, dt_sdk, sql_tpl,
            {{"name", "用户实体"}, {"table", "users"}},
            sql_commit, nullptr, StatementPolicy::PreservePending, &actual_sql_target);
        bool has_table_attr = false;
        for (const auto& ea : dt_proj.extendedAttributes.entries) {
            if (ea.name == "数据表" && ea.value.find("users") != std::string::npos) has_table_attr = true;
        }
        req(sql_ok && actual_sql_target == PluginInsertTargetKind::DataTypes &&
            dt_proj.program.dataTypes.size() == 2 &&
            dt_proj.program.dataTypes[0].name == "订单消息" &&
            dt_proj.program.dataTypes[1].name == "用户实体" &&
            has_table_attr,
            "apply_insert_template_to_project 追加 esql .数据类型 实体模板并保留既有自定义数据类型");
    }
}

} // namespace easycore_ide::core_selftest
