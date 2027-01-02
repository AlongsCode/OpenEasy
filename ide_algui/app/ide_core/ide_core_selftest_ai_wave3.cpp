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

    // OpenAI & Anthropic 请求构造与跨分片 UTF-8 SSE 流式解析 + 非流式 JSON 回退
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
            "Anthropic 请求/SSE 与非流式 JSON 回退");

        // OpenAI Responses API (/v1/responses)：请求体、推理模型温度豁免、5 字节分片 SSE、failed 错误提取与非流式回退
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
            "OpenAI Responses 请求体、5 字节分片 SSE、failed 错误与非流式回退");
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
        (void)commit_assembly_source(ec_mod.raw, 0, ".版本 2\n.程序集 程序集1\n.子程序 算热值, 整数型, 公开\n返回 (80)\n", sdk, cr);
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
            const bool has_easy_skills =
                std::any_of(rkb.skills.begin(), rkb.skills.end(),
                            [](const AiSkillEntry& s) { return s.name == "easy-modern-syntax"; }) &&
                std::any_of(rkb.skills.begin(), rkb.skills.end(),
                            [](const AiSkillEntry& s) { return s.name == "easy-attributes"; }) &&
                std::any_of(rkb.skills.begin(), rkb.skills.end(),
                            [](const AiSkillEntry& s) { return s.name == "easy-backend-concurrency"; });
            std::string sk_new, sk_legacy, sk_err;
            const bool alias_ok =
                read_ai_skill_content(rkb, "easy-modern-syntax", sk_new, sk_err) &&
                read_ai_skill_content(rkb, "e26-modern-syntax", sk_legacy, sk_err) &&
                !sk_new.empty() && sk_new == sk_legacy;
            req(!rkb.merged_agents_md.empty() && rkb.skills.size() >= 6 && has_easy_skills && alias_ok,
                "加载仓库内置 tools/ai 知识规范与全部内置技能（升级 easy-* 名称并兼容旧名回退读取）");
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
        (void)commit_assembly_source(udoc.raw, cls_i, ".版本 2\n.类 计数类, , 公开\n.子程序 增, 整数型, 公开\n返回 (1)\n", sdk, cr);
        (void)commit_dll_commands_source(udoc.raw, ".版本 2\n.DLL命令 滴答, 整数型, \"kernel32.dll\", \"GetTickCount\", 公开\n", sdk, cr);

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
            "共目录 *.eproj 保留 sourceDir、Win32 legacyBlob 二进制属性与输出 exe 命名");
    }


    run_core_tests_ai_multimodal(ctx, ai_sdk);
    run_core_tests_ai_mcp_plugins(ctx, ai_sdk);
}

} // namespace easycore_ide::core_selftest
