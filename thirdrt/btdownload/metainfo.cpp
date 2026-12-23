#include "metainfo.hpp"
#include <libtorrent/bencode.hpp>
#include <libtorrent/bdecode.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/hasher.hpp>
#include <libtorrent/parse_url.hpp>
#include <chrono>
#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace bt {
namespace fs = std::filesystem;
namespace {
constexpr char marker[] = "EECLBTHANDER";
std::string utf8(const fs::path& path) {
    const auto u = path.u8string();
    return {reinterpret_cast<const char*>(u.data()), u.size()};
}
std::uint32_t word(const std::uint8_t* p) {
    return p[0] | (p[1]<<8) | (p[2]<<16) | (std::uint32_t(p[3])<<24);
}
void append(Bytes& data, std::uint32_t n) {
    for (int i=0; i<4; ++i) data.push_back(std::uint8_t(n >> (i*8)));
}
void set_trackers(lt::create_torrent& torrent, const std::string& urls) {
    int tier=0;
    for (size_t pos=0; pos<urls.size();) {
        const auto next=urls.find(';',pos);
        auto url=urls.substr(pos,next-pos);
        if (!url.empty() && url.find("://")==url.npos) url="http://"+url+"/announce";
        if (!url.empty()) torrent.add_tracker(url, tier++);
        if (next==std::string::npos) break;
        pos=next+1;
    }
}
}

Tracker::Tracker(const std::string& url) {
    lt::error_code error;
    auto [scheme,auth,hostname,number,path]=lt::parse_url_components(url,error);
    host=std::move(hostname);
    port=number>0 ? number : (scheme=="https" ? 443 : 80);
}

double local_date(std::time_t value) {
    std::tm t{};
#ifdef _WIN32
    if (localtime_s(&t,&value)) return 0;
#else
    if (!localtime_r(&value,&t)) return 0;
#endif
    using namespace std::chrono;
    const auto date=sys_days{year(t.tm_year+1900)/unsigned(t.tm_mon+1)/unsigned(t.tm_mday)};
    const auto time=date.time_since_epoch()+hours(t.tm_hour)+minutes(t.tm_min)+seconds(t.tm_sec);
    return 25569.0+duration<double,std::ratio<86400>>(time).count();
}

bool safe_name(const std::string& name) {
    return name!="." && name!=".." && name.find_first_of("/\\:")==std::string::npos;
}

Meta::Meta(const std::string& path) : ti(std::make_shared<lt::torrent_info>(path)) {
    if (!ti->info_hashes().has_v1()) throw std::invalid_argument("A v1 info dictionary is required");
    // Keep the network hash in torrent_info. Old recovery records use a
    // re-encoded dictionary even when the input keys were out of order.
    const auto node=lt::bdecode(ti->info_section());
    std::vector<char> canonical;
    lt::bencode(std::back_inserter(canonical), lt::entry(node));
    legacy=lt::hasher(canonical).final();
}

bool Meta::parse(std::span<const std::uint8_t> record, Pieces& pieces) {
    order.clear();
    pieces.clear();
    if (record.size()<36 || std::memcmp(record.data(),marker,12)!=0) return false;
    const auto n=word(record.data()+12);
    if (n>std::uint32_t(ti->num_pieces()) || record.size()!=36ULL+4ULL*n) return false;
    if (std::memcmp(record.data()+16,legacy.data(),20)!=0 &&
        std::memcmp(record.data()+16,ti->info_hashes().v1.data(),20)!=0) return false;
    Pieces found(ti->num_pieces(),false);
    std::vector<int> indices;
    indices.reserve(n);
    for (size_t pos=36; pos<record.size(); pos+=4) {
        const auto x=word(record.data()+pos);
        if (x>=std::uint32_t(ti->num_pieces())) return false;
        const lt::piece_index_t i{int(x)};
        if (found[i]) return false;
        found.set_bit(i);
        indices.push_back(int(x));
    }
    order=std::move(indices);
    pieces=std::move(found);
    return true;
}

Bytes Meta::encode(const Pieces& pieces) const {
    Bytes out;
    if (pieces.size()!=ti->num_pieces()) return out;
    const auto n=pieces.count();
    if (n>(INT32_MAX-36)/4) return out;
    out.reserve(36+size_t(n)*4);
    out.insert(out.end(),marker,marker+12);
    append(out,n);
    out.insert(out.end(),legacy.data(),legacy.data()+20);
    auto remaining=pieces;
    for (auto x:order) {
        const lt::piece_index_t i{x};
        if (remaining[i]) { append(out,x); remaining.clear_bit(i); }
    }
    for (auto i:ti->piece_range()) if (remaining[i]) append(out,int(i));
    return out;
}

Info inspect(const std::string& torrent) {
    Meta meta(torrent);
    const auto& ti=*meta.ti;
    Info result;
    for (const auto& t:ti.trackers()) {
        const Tracker tracker(t.url);
        if (!tracker.host.empty()) {
            if (tracker.host.find(':')!=std::string::npos) result.trackers+="["+tracker.host+"]";
            else result.trackers+=tracker.host;
            result.trackers+=":"+std::to_string(tracker.port)+";";
        }
    }
    result.comment=ti.comment();
    result.creator=ti.creator();
    result.name=ti.name();
    result.bytes=ti.total_size();
    result.piece_size=ti.piece_length();
    result.count=ti.num_pieces();
    result.created=local_date(ti.creation_date());
    constexpr char digits[]="0123456789abcdef";
    for (auto c:meta.legacy) {
        const auto x=std::uint8_t(c);
        result.hash+=digits[x>>4];
        result.hash+=digits[x&15];
    }
    if (!ti.info("files")) return result;
    const auto& files=ti.files();
    for (auto i:files.file_range()) {
        if (files.pad_file_at(i)) continue;
        auto path=files.file_path(i);
        if (path.starts_with(result.name)) path.erase(0,result.name.size());
        result.names.push_back(std::move(path));
        result.sizes.push_back(files.file_size(i));
    }
    return result;
}

int make(int kind, const std::string& source, const std::string& trackers,
         const std::string& destination, int size, const char* comment, const char* creator) {
    if ((kind!=1 && kind!=2) || size<1 || size>7 || source.empty() || destination.empty())
        return -1;
    try {
        auto path=fs::absolute(fs::u8path(source)).lexically_normal();
        if (!path.has_filename()) path=path.parent_path();
        if (kind==1 ? !fs::is_directory(path) : !fs::is_regular_file(path)) return -1;
        lt::file_storage files;
        lt::add_files(files,utf8(path),[](const std::string& p){
            return !fs::is_symlink(fs::u8path(p));
        },lt::create_torrent::v1_only);
        if (files.total_size()<=0) return -1;
        auto output=fs::u8path(destination);
        if (fs::is_directory(output)) output/=fs::u8path(files.name()+".torrent");
        for (auto i:files.file_range()) {
            if (fs::exists(output) && fs::equivalent(output,path.parent_path()/fs::u8path(files.file_path(i))))
                return -1;
        }
        lt::create_torrent builder(files,16384<<size,lt::create_torrent::v1_only);
        set_trackers(builder,trackers);
        if (comment && *comment) builder.set_comment(comment);
        builder.set_creator(creator ? creator : "ebit");
        lt::error_code error;
        lt::set_piece_hashes(builder,utf8(path.parent_path()),error);
        if (error) return -4;
        const auto data=builder.generate_buf();
        std::ofstream file(output,std::ios::binary);
        file.write(data.data(),static_cast<std::streamsize>(data.size()));
        file.close();
        return file ? 0 : -3;
    } catch (const fs::filesystem_error&) { return -1; }
      catch (const std::exception&) { return -2; }
}

// Independent of any active session. Missing, short and corrupt pieces must
// never be counted as complete. A piece may span several files.
Check recheck(const Request& task) {
    if (!safe_name(task.name)) throw std::invalid_argument("invalid local name");
    Meta meta(task.torrent);
    const auto& ti=*meta.ti;
    const auto& files=ti.files();
    const auto base=fs::u8path(task.dir);
    Pieces valid(ti.num_pieces(),false);
    Check result;
    std::array<char,65536> buffer;
    std::ifstream stream;
    lt::file_index_t current{-1};
    for (auto i:ti.piece_range()) {
        const auto size=ti.piece_size(i);
        lt::hasher h;
        bool ok=true;
        for (const auto& slice:files.map_block(i,0,size)) {
            const bool pad=files.pad_file_at(slice.file_index);
            if (!pad) {
                if (current!=slice.file_index) {
                    stream.close();
                    current=slice.file_index;
                    const auto path=files.num_files()==1 && !task.name.empty() ?
                        task.name : files.file_path(current);
                    stream.open(base/fs::u8path(path),std::ios::binary);
                }
                if (!stream.is_open()) { ok=false; break; }
                stream.clear();
                stream.seekg(slice.offset);
            }
            for (auto left=slice.size; left>0;) {
                const auto chunk=int((std::min<std::int64_t>)(left,buffer.size()));
                if (pad) std::fill_n(buffer.data(),chunk,0);
                else if (!stream.read(buffer.data(),chunk)) {ok=false;break;}
                h.update(buffer.data(),chunk);
                left-=chunk;
            }
            if (!ok) break;
        }
        if (ok && h.final()==ti.hash_for_piece(i)) valid.set_bit(i);
        other_log(task.other,Handle{},4,int(i)+1,ti.num_pieces());
    }
    if (ti.num_pieces()) result.percent=int(std::int64_t(valid.count())*100/ti.num_pieces());
    // The old command reports N full pieces, capped at the total size.
    result.bytes=(std::min)(ti.total_size(),std::int64_t(valid.count())*ti.piece_length());
    result.resume=meta.encode(valid);
    return result;
}
}
