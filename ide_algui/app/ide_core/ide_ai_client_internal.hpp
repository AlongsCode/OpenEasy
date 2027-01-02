#pragma once

#include "ide_core/ide_ai_client.hpp"

#include <yyjson.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core::ai_client_detail {

std::string trim_copy(std::string_view sv);
std::string lower_ascii(std::string_view sv);

bool effective_allow_insecure_http(const IdeAiSettings& settings) noexcept;
std::string normalize_reasoning_effort_local(std::string_view raw);
std::string effective_reasoning_effort(const IdeAiSettings& settings);

bool contains_header_control_chars(std::string_view sv) noexcept;
std::string get_env_utf8_local(const char* name);

std::string_view json_str_view(yyjson_val* obj, const char* key) noexcept;
int64_t json_i64(yyjson_val* obj, const char* key) noexcept;
std::string serialize_json_val(yyjson_val* v);
std::string split_complete_utf8(std::string& carry, std::string_view chunk);

bool parse_openai_usage_obj(yyjson_val* usage, AiTokenUsage& dst) noexcept;
bool parse_responses_usage_obj(yyjson_val* usage, AiTokenUsage& dst) noexcept;
bool parse_anthropic_usage_obj(yyjson_val* usage, AiTokenUsage& dst) noexcept;

bool has_valid_image(const std::vector<AiImageAttachment>& images) noexcept;
std::string make_image_data_uri(const AiImageAttachment& img);

#ifdef _WIN32
std::wstring utf8_to_wide(std::string_view s);
#endif

} // namespace easycore_ide::core::ai_client_detail
