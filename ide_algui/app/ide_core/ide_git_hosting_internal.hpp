#pragma once

#include "ide_core/ide_git_hosting.hpp"

#include <yyjson.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core::git_hosting_detail {

std::string trim_copy(std::string_view sv);
bool contains_crlf(std::string_view s) noexcept;
std::string base64_encode(const uint8_t* data, size_t len);
std::vector<uint8_t> base64_decode(std::string_view in);
std::string url_encode(std::string_view s);

GitHttpResponse default_http_request(const GitHttpRequest& req);
GitHttpResponse invoke_http(const GitHttpRequest& req, const GitHttpTransportFn& transport);

std::string json_str(yyjson_val* obj, const char* key);
bool json_bool(yyjson_val* obj, const char* key, bool fallback = false);
std::string extract_api_error(const GitHttpResponse& resp, std::string_view fallback);

} // namespace easycore_ide::core::git_hosting_detail
