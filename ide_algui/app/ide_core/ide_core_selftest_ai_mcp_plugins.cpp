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

void run_core_tests_ai_mcp_plugins(CoreTestContext& ctx, const core::SdkMetadataIndex& ai_sdk) {
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;
    auto req = [&](bool cond, const char* what) { ctx.req(cond, what); };
    const fs::path& tmp = ctx.tmp;
    const SdkMetadataIndex& sdk = ctx.sdk;
    std::error_code ec;
    (void)sdk;

    // 6.5) AI 局域网/私网 HTTP 放行、KV-Cache/跨轮 CoT 剥离、dsh 剪枝/卸载/循环守卫/超限自愈与真实外部 MCP stdio 集成测试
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

        // 6.5e) allowInsecureHttp 与 mcpServers 持久化 + 工程本地 mcp.json 合并 + 真实 stdio MCP 集成测试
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

        // 真实 stdio MCP 服务端集成测试（仅在当前环境可执行 python 时执行）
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
                "真实外部 MCP (stdio JSON-RPC 2.0) 握手探测、环境变量传递、工具调用与图片返回");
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
