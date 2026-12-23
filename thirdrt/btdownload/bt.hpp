#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <span>

namespace bt {
using Handle = std::intptr_t;
using Bytes = std::vector<std::uint8_t>;
struct Settings {
    int per_host=1, first=9001, last=9100, choke_kib=2048, idle_ms=60000, proxy_type=0;
    std::string proxy;
    int proxy_port=0;
    std::string user, password;
    int tracker_ms=30000, peer_ms=30000;
};
struct Request {
    std::string torrent, dir, name;
    std::uintptr_t tracker=0, peer=0, other=0;
    int active=5, maximum=10;
    Bytes resume;
};
struct Info {
    std::string trackers, comment, creator, name, hash;
    std::int64_t bytes=0;
    int piece_size=0, count=0;
    double created=0;
    std::vector<std::string> names;
    std::vector<std::int64_t> sizes;
};
struct Check {
    Bytes resume;
    std::int64_t bytes=0;
    int percent=0;
};

int make(int kind, const std::string& source, const std::string& trackers,
         const std::string& destination, int size, const char* comment, const char* creator);
Info inspect(const std::string& torrent);
Check recheck(const Request& task);
void other_log(std::uintptr_t callback, Handle id, int event, int a=0, int b=0,
               const char* text="", const char* extra="");
Handle create();
void destroy(Handle id);
bool configure(Settings settings);
bool test_proxy(std::string_view host, int port) noexcept;
bool start(Handle id, Request task);
bool pause(Handle id);
bool resume(Handle id, Bytes data);
bool stop(Handle id);
bool stopped(Handle id);
bool add(Handle id, std::string host, int port);
bool reduce(Handle id);
bool tracker(Handle id, std::string url, int port);
bool limit(Handle id, bool up, int bytes);
int rate(Handle id, bool up);
bool snapshot(Handle id, Bytes& data);
}
