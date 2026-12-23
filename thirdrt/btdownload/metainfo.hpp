#pragma once
#include "bt.hpp"
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/bitfield.hpp>
#include <memory>
#include <ctime>

namespace bt {
using Pieces = lt::typed_bitfield<lt::piece_index_t>;
struct Meta {
    std::shared_ptr<lt::torrent_info> ti;
    lt::sha1_hash legacy;
    std::vector<int> order;
    explicit Meta(const std::string& path);
    bool parse(std::span<const std::uint8_t> record, Pieces& pieces);
    Bytes encode(const Pieces& pieces) const;
};
struct Tracker {
    std::string host;
    int port;
    explicit Tracker(const std::string& url);
};
double local_date(std::time_t value);
bool safe_name(const std::string& name);
}
