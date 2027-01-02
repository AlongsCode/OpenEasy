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

void run_core_tests_ai_multimodal(CoreTestContext& ctx, const core::SdkMetadataIndex& ai_sdk) {
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;
    auto req = [&](bool cond, const char* what) { ctx.req(cond, what); };
    const fs::path& tmp = ctx.tmp;
    const SdkMetadataIndex& sdk = ctx.sdk;
    std::error_code ec;
    (void)sdk;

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
        const bool ok_eproj_r = eproj_r.ok &&
                                eproj_r.result_json.find("standard") != std::string::npos &&
                                eproj_r.result_json.find("easy") != std::string::npos;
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

        // 6c) run_turn 自动恢复流程：第1次 503 瞬态重试 -> 第2次仅思考空正文自动轻推 -> 第3次 length 截断自动续接 -> 第4次正常结束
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

}

} // namespace easycore_ide::core_selftest
