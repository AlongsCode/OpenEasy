#pragma once

#include "ide_core/ide_ai_mcp.hpp"

#include <yyjson.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/types.h>
#endif

namespace easycore_ide::core {

namespace mcp_detail {

using DocPtr    = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;

std::string trim_copy(std::string_view sv);
std::string lower_ascii(std::string_view sv);
uint32_t fnv1a_32(std::string_view s) noexcept;
std::string sanitize_tool_ident_part(std::string_view raw);
std::string make_mcp_error_json(std::string_view err, std::string_view server = {}, std::string_view tool = {});
std::string serialize_json_val(yyjson_val* v);
std::string make_server_fingerprint(const IdeAiMcpServerConfig& cfg, std::string_view effective_cwd);

} // namespace mcp_detail

struct AiMcpManager::ServerRuntime {
    IdeAiMcpServerConfig config;
    std::string          effective_cwd;
    std::string          fingerprint;

#ifdef _WIN32
    HANDLE job_handle = nullptr;
    HANDLE proc_handle = nullptr;
    HANDLE stdin_write = nullptr;
    HANDLE stdout_read = nullptr;
    HANDLE stderr_read = nullptr;
#else
    pid_t child_pid = -1;
    int   stdin_fd = -1;
    int   stdout_fd = -1;
    int   stderr_fd = -1;
#endif

    std::mutex              write_mtx;
    std::mutex              state_mtx;
    std::condition_variable cv;
    bool                    alive = false;
    bool                    reader_eof = false;
    int64_t                 next_req_id = 1;
    std::unordered_map<int64_t, std::string> responses;
    std::string             stderr_tail;

    std::thread stdout_thread;
    std::thread stderr_thread;

    std::vector<AiToolDefinition>                    cached_tools;
    std::vector<std::string>                         raw_tool_names;
    std::vector<std::pair<std::string, std::string>> ns_to_raw_pairs;

    ~ServerRuntime();

    void append_stderr_locked(std::string_view chunk);
    std::string get_stderr_summary();
    bool write_all(std::string_view data);
    void handle_incoming_json_message(std::string_view msg_json);
    void consume_stdout_buffer(std::string& buf);
    bool start(std::string& out_error);
    void stop();
    bool send_notification(std::string_view method, std::string_view params_json = {});
    bool send_request(std::string_view method,
                      std::string_view params_json,
                      int32_t timeout_ms,
                      std::string& out_response_json,
                      std::string& out_error,
                      std::atomic<bool>* cancel);

    bool initialize_and_discover(std::atomic<bool>* cancel, std::string& out_error);
    AiToolExecutionResult call_tool(std::string_view raw_tool_name,
                                    std::string_view arguments_json,
                                    std::vector<AiImageAttachment>& out_images,
                                    std::atomic<bool>* cancel);
};

} // namespace easycore_ide::core
