#include "metainfo.hpp"
#include <libtorrent/session.hpp>
#include <libtorrent/session_params.hpp>
#include <libtorrent/posix_disk_io.hpp>
#include <libtorrent/alert_types.hpp>
#include <libtorrent/announce_entry.hpp>
#include <libtorrent/extensions.hpp>
#include <libtorrent/peer_connection_handle.hpp>
#include <libtorrent/peer_info.hpp>
#include <libtorrent/http_stream.hpp>
#include <libtorrent/socks5_stream.hpp>
#include <libtorrent/torrent_status.hpp>
#include <boost/asio/steady_timer.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <thread>

#ifdef _WIN32
#define BT_CALL __stdcall
#else
#define BT_CALL
#endif

namespace bt {
namespace {
using namespace std::chrono_literals;
using Pack=lt::settings_pack;
using ServerFn=int(BT_CALL*)(Handle,int,const char*,int,int,double);
using PeerFn=int(BT_CALL*)(Handle,int,int,int,const char*);
using OtherFn=int(BT_CALL*)(Handle,int,int,int,const char*,const char*);
std::mutex config_mutex;
Settings defaults;
Settings settings() {
    std::lock_guard lock(config_mutex);
    return defaults;
}
bool valid_port(int p) { return p>0 && p<=65535; }
int seconds(int ms,int minimum) { return (std::max)(minimum,ms/1000); }

template<class Stream>
bool probe(const Settings& cfg, std::string_view host, int port) {
    lt::io_context io;
    Stream stream(io);
    stream.set_proxy(cfg.proxy,cfg.proxy_port);
    if (!cfg.user.empty()) stream.set_username(cfg.user,cfg.password);
    lt::error_code error;
    auto addr=boost::asio::ip::make_address(std::string(host),error);
    if (error) {
        if constexpr (std::is_same_v<Stream,lt::http_stream>) stream.set_host(std::string(host));
        else stream.set_dst_name(std::string(host));
    }
    bool connected=false;
    boost::asio::steady_timer deadline(io,std::chrono::seconds(seconds(cfg.peer_ms,20)));
    deadline.async_wait([&](const auto& e){if (!e) io.stop();});
    stream.async_connect(lt::tcp::endpoint(addr,static_cast<unsigned short>(port)),
        [&](lt::error_code const& e){connected=!e;io.stop();});
    io.run();
    return connected;
}

struct Control {
    int maximum=10, down=0, up=0;
    bool paused=false;
    std::vector<lt::tcp::endpoint> peers;
    std::vector<std::string> trackers;
    Bytes replacement;
};

struct Notice {
    lt::tcp::endpoint endpoint;
    int event, value;
};
struct Job {
    std::vector<Notice> notices;
    std::mutex mutex;
    Control control;
    std::shared_ptr<Meta> meta;
    Pieces pieces;
    std::atomic<bool> stopping{false}, discarded{false}, finished{false};
    std::atomic<std::int64_t> down{0},up{0};
    std::atomic<bool> seeding{false};
    Request task;
    Settings cfg;
    Handle number;

    bool active() const {return !stopping && !finished;}
    void log(int event, int a=0, int b=0, const char* t="") const {
        if (!discarded) other_log(task.other,number,event,a,b,t);
    }
    void peer(int event,int no,int value=0,const char* text="") const {
        if (task.peer && !discarded)
            reinterpret_cast<PeerFn>(task.peer)(number,event,no,value,text);
    }
    void server(int event,const char* value,int port=0,int n=0) const {
        if (!task.tracker || discarded) return;
        reinterpret_cast<ServerFn>(task.tracker)(number,event,value,port,n,local_date(std::time(nullptr)));
    }
    void server_address(int event,const char* url) const {
        const Tracker t(url);
        server(event,t.host.c_str(),t.port);
    }
};

// The platform integer is the address of the owning instance, just as in
// the legacy library. A worker only keeps its own job alive during callbacks.
struct Instance {
    std::mutex mutex;
    std::shared_ptr<Job> job;
    std::thread worker;
    int down=0,up=0;
    ~Instance() {
        {
            std::lock_guard lock(mutex);
            if (job) {job->discarded=true;job->stopping=true;}
        }
        if (worker.joinable()) {
            if (worker.get_id()==std::this_thread::get_id()) worker.detach();
            else worker.join();
        }
    }
};
Instance* instance(Handle h) {return reinterpret_cast<Instance*>(h);}
std::shared_ptr<Job> current(Handle id) {
    if (!id) return {};
    auto& owner=*instance(id);
    std::lock_guard lock(owner.mutex);
    return owner.job;
}

// Libtorrent invokes the extension on its own network thread. Never invoke
// host code there. An upload surplus applies until the download completes.
struct PeerPolicy final : lt::peer_plugin {
    lt::peer_connection_handle connection;
    Job& job;
    using Counts=std::map<lt::address,int>;
    std::shared_ptr<Counts> counts;
    lt::address address;
    bool throttled=false, excess=false, upload_ready=false;
    PeerPolicy(lt::peer_connection_handle c, Job& j,std::shared_ptr<Counts> table)
        :connection(c),job(j),counts(std::move(table)),address(c.remote().address()) {
        const int n=++(*counts)[address];
        excess=job.cfg.per_host>0 && n>job.cfg.per_host;
    }
    ~PeerPolicy() override {
        auto it=counts->find(address);
        if (--it->second==0) counts->erase(it);
    }
    void notify(int event,int value=0) {
        if (!job.task.peer) return;
        std::lock_guard lock(job.mutex);
        job.notices.push_back({connection.remote(),event,value});
    }
    bool reject_excess() {
        if (excess && !connection.is_disconnecting())
            connection.disconnect(lt::errors::too_many_connections,lt::operation_t::bittorrent);
        return excess;
    }
    bool on_handshake(lt::span<char const>) override {
        if (!reject_excess()) notify(6);
        return true;
    }
    bool on_bitfield(lt::bitfield const& bits) override {
        if (bits.size()) notify(7,int(100LL*bits.count()/bits.size()));
        return false;
    }
    bool on_have_all() override { notify(7,100); return false; }
    bool on_have_none() override { notify(7); return false; }
    bool on_unchoke() override { notify(9); return false; }
    bool on_request(lt::peer_request const&) override {
        if (!upload_ready) { notify(8); upload_ready=true; }
        return false;
    }
    void tick() override {
        if (connection.is_disconnecting() || connection.is_connecting() || reject_excess()) return;
        lt::peer_info p;
        connection.get_peer_info(p);
        if (!job.seeding && job.cfg.choke_kib>0 &&
            p.total_upload-p.total_download>std::int64_t(job.cfg.choke_kib)*1024) {
            if (!connection.is_choked()) connection.choke_this_peer();
            throttled=true;
        } else if (throttled) {
            connection.maybe_unchoke_this_peer();
            throttled=false;
        }
    }
};
struct Policy final : lt::torrent_plugin {
    Job& job;
    std::shared_ptr<PeerPolicy::Counts> counts=std::make_shared<PeerPolicy::Counts>();
    explicit Policy(Job& j):job(j){}
    std::shared_ptr<lt::peer_plugin> new_connection(lt::peer_connection_handle const& c) override {
        return std::make_shared<PeerPolicy>(c,job,counts);
    }
};

lt::session_params parameters(const Job& job) {
    const auto& c=job.cfg;
    Pack p;
    p.set_bool(Pack::enable_upnp,false);
    p.set_bool(Pack::enable_natpmp,false);
    p.set_bool(Pack::enable_lsd,false);
    p.set_bool(Pack::enable_dht,false);
    p.set_bool(Pack::validate_https_trackers,true);
    p.set_bool(Pack::allow_multiple_connections_per_ip,c.per_host!=1);
    p.set_str(Pack::listen_interfaces,"0.0.0.0:"+std::to_string(c.first));
    p.set_int(Pack::max_retry_port_bind,c.last-c.first);
    p.set_bool(Pack::listen_system_port_fallback,false);
    p.set_int(Pack::peer_timeout,seconds(c.idle_ms,1));
    p.set_int(Pack::peer_connect_timeout,seconds(c.peer_ms,20));
    p.set_int(Pack::tracker_completion_timeout,seconds(c.tracker_ms,10));
    p.set_int(Pack::torrent_connect_boost,(std::max)(0,job.task.active));
    p.set_int(Pack::connection_speed,(std::max)(1,job.task.active));
    p.set_int(Pack::alert_mask,static_cast<std::uint32_t>(lt::alert_category::error |
        lt::alert_category::tracker | lt::alert_category::connect | lt::alert_category::status |
        lt::alert_category::piece_progress | lt::alert_category::block_progress | lt::alert_category::upload));
    if (c.proxy_type) {
        p.set_str(Pack::proxy_hostname,c.proxy);
        p.set_int(Pack::proxy_port,c.proxy_port);
        p.set_int(Pack::proxy_type,c.proxy_type==1 ?
                  (c.user.empty()?Pack::http:Pack::http_pw) :
                  (c.user.empty()?Pack::socks5:Pack::socks5_pw));
        p.set_str(Pack::proxy_username,c.user);
        p.set_str(Pack::proxy_password,c.password);
        p.set_bool(Pack::proxy_peer_connections,true);
        p.set_bool(Pack::proxy_tracker_connections,true);
        p.set_bool(Pack::proxy_hostnames,true);
    }
    lt::session_params result(p);
    result.disk_io_constructor=lt::posix_disk_io_constructor;
    return result;
}

struct Events {
    Job& job;
    const lt::torrent_info& info;
    int serial=0, port=0;
    std::map<lt::tcp::endpoint,int> ids;
    std::map<lt::piece_index_t,int> writers;
    int number(const lt::tcp::endpoint& ep) const {
        const auto it=ids.find(ep);
        return it==ids.end() ? -1 : it->second;
    }
    int block(lt::piece_index_t i,int index) const {
        return (std::min)(16384,info.piece_size(i)-index*16384);
    }
    void notify() const {
        std::vector<Notice> pending;
        {
            std::lock_guard lock(job.mutex);
            pending.swap(job.notices);
        }
        for (const auto& n:pending) {
            if (job.stopping) break;
            job.peer(n.event,number(n.endpoint),n.value);
        }
    }
    int handle(lt::alert* alert) {
        if (auto a=lt::alert_cast<lt::listen_succeeded_alert>(alert)) {
            if (a->socket_type==lt::socket_type_t::tcp && port!=a->port) { port=a->port; job.log(3,port); }
        } else if (auto a=lt::alert_cast<lt::tracker_announce_alert>(alert)) {
            job.server_address(2,a->tracker_url());
        } else if (auto a=lt::alert_cast<lt::tracker_reply_alert>(alert)) {
            job.server(6,"");
            job.server(10,"",a->num_peers);
        } else if (auto a=lt::alert_cast<lt::tracker_error_alert>(alert)) {
            if (a->op==lt::operation_t::sock_write) job.server(5,"");
            else if (a->op==lt::operation_t::sock_read) job.server(7,"");
            else if (a->error==lt::errors::invalid_tracker_response || a->error==lt::errors::tracker_failure ||
                     a->error==lt::errors::invalid_peers_entry) job.server(9,a->error.message().c_str());
            else job.server_address(3,a->tracker_url());
        } else if (auto a=lt::alert_cast<lt::peer_connect_alert>(alert)) {
            const auto& ep=a->endpoint;
            const int no=ids[ep]=++serial;
            const auto address=ep.address().to_string();
            if (a->direction==lt::peer_connect_alert::direction_t::out) job.peer(2,-1,ep.port(),address.c_str());
            job.peer(4,no,ep.port(),address.c_str());
            job.log(2,ep.port(),0,address.c_str());
        } else if (auto a=lt::alert_cast<lt::peer_disconnected_alert>(alert)) {
            const auto no=number(a->endpoint);
            if (a->error==lt::errors::too_many_connections)
                job.peer(3,no,a->endpoint.port(),a->endpoint.address().to_string().c_str());
            else job.peer(no<0 ? 5 : 12,no);
            ids.erase(a->endpoint);
        } else if (auto a=lt::alert_cast<lt::block_finished_alert>(alert)) {
            const auto no=number(a->endpoint);
            if (job.task.peer) writers[a->piece_index]=no;
            job.peer(10,no,block(a->piece_index,a->block_index));
        } else if (auto a=lt::alert_cast<lt::block_uploaded_alert>(alert)) {
            job.peer(11,number(a->endpoint),block(a->piece_index,a->block_index));
        } else if (auto a=lt::alert_cast<lt::piece_finished_alert>(alert)) {
            // A local file recheck also emits piece_finished, without a disk write.
            if (auto it=writers.find(a->piece_index);it!=writers.end()) {
                job.peer(13,it->second,info.piece_size(a->piece_index));
                writers.erase(it);
            }
        } else if (auto a=lt::alert_cast<lt::hash_failed_alert>(alert)) {
            writers.erase(a->piece_index);
        } else if (lt::alert_cast<lt::file_error_alert>(alert) || lt::alert_cast<lt::torrent_error_alert>(alert)) {
            return -2;
        }
        return 0;
    }
};

int transfer(Job& job, bool& replace) {
    auto meta=std::make_shared<Meta>(job.task.torrent);
    if (!safe_name(job.task.name) || job.task.dir.empty()) return -2;
    lt::add_torrent_params p;
    p.ti=meta->ti;
    p.save_path=job.task.dir;
    if (!job.task.name.empty() && p.ti->num_files()==1)
        p.renamed_files[lt::file_index_t{0}]=job.task.name;
    p.flags&=~lt::torrent_flags::auto_managed;
    p.flags|=lt::torrent_flags::paused;
    p.flags|=lt::torrent_flags::disable_dht | lt::torrent_flags::disable_pex | lt::torrent_flags::disable_lsd;
    p.extensions.emplace_back([&job](lt::torrent_handle const&,lt::client_data_t){
        return std::make_shared<Policy>(job);
    });
    meta->parse(job.task.resume,p.have_pieces);
    {
        std::lock_guard lock(job.mutex);
        job.meta=meta;
        job.pieces=p.have_pieces;
        p.max_connections=job.control.maximum;
        p.download_limit=job.control.down ? job.control.down : -1;
        p.upload_limit=job.control.up ? job.control.up : -1;
    }
    if (job.stopping) return 0;
    // libtorrent expands 0.0.0.0 into multiple interfaces. Concurrent binds
    // could otherwise split two jobs across the same pair of ports. The
    // synchronous query waits for the network thread to finish opening them.
    static std::mutex bind_mutex;
    auto params=parameters(job);
    std::unique_lock binding(bind_mutex);
    lt::session session(std::move(params));
    const auto listening=session.listen_port();
    binding.unlock();
    if (!listening && !job.cfg.proxy_type && !session.is_listening()) return -4;
    lt::error_code ec;
    auto handle=session.add_torrent(std::move(p),ec);
    if (ec) return -2;
    Events events{job,*meta->ti};
    for (const auto& t:meta->ti->trackers()) job.server_address(1,t.url.c_str());
    std::int64_t downloaded=0,uploaded=0;
    bool paused=true, checked=false;
    int maximum=-1,down=-1,up=-1;
    for (;;) {
        Control next;
        {
            std::lock_guard lock(job.mutex);
            next.maximum=job.control.maximum;
            next.paused=job.control.paused;
            next.down=job.control.down;
            next.up=job.control.up;
            next.replacement.swap(job.control.replacement);
            if (next.replacement.empty()) {
                if (checked && !next.paused) next.peers.swap(job.control.peers);
                next.trackers.swap(job.control.trackers);
            }
        }
        if (!next.replacement.empty()) {
            job.task.resume=std::move(next.replacement);
            replace=true;
            return 0;
        }
        if (maximum!=next.maximum) handle.set_max_connections(maximum=next.maximum);
        if (down!=next.down) { down=next.down; handle.set_download_limit(down?down:-1); }
        if (up!=next.up) { up=next.up; handle.set_upload_limit(up?up:-1); }
        if (paused!=next.paused) {
            paused=next.paused;
            if (paused) handle.pause(); else handle.resume();
        }
        for (const auto& url:next.trackers) {
            handle.add_tracker(lt::announce_entry(url));
            handle.force_reannounce();
        }
        // The legacy command only supplies an IP and a TCP port. Don't claim
        // that this peer advertised uTP, encryption or hole punching.
        for (const auto& ep:next.peers) handle.connect_peer(ep,{},{});
        const auto status=handle.status(lt::torrent_handle::query_pieces);
        if (status.errc) return -2;
        // Include peer protocol bytes. libtorrent resets the totals at pause.
        job.down+=status.total_download-(status.total_download<downloaded ? 0 : downloaded);
        job.up+=status.total_upload-(status.total_upload<uploaded ? 0 : uploaded);
        downloaded=status.total_download;
        uploaded=status.total_upload;
        job.seeding=status.is_seeding;
        if (status.state!=lt::torrent_status::checking_resume_data &&
            status.state!=lt::torrent_status::checking_files && status.pieces.size()==meta->ti->num_pieces()) {
            {
                std::lock_guard lock(job.mutex);
                job.pieces=status.pieces;
            }
            if (!checked) {
                checked=true;
                job.log(1,int(100LL*status.pieces.count()/status.pieces.size()),int(status.total_done/1024));
            }
        }
        if (job.stopping) return 0;
        session.wait_for_alert(100ms);
        std::vector<lt::alert*> alerts;
        session.pop_alerts(&alerts);
        for (auto alert:alerts) {
            if (job.stopping) break;
            if (const auto rc=events.handle(alert)) return rc;
        }
        if (job.task.peer) events.notify();
    }
}
void work(std::shared_ptr<Job> job) noexcept {
    int rc=0;
    try {
        bool replace;
        do {
            replace=false;
            rc=transfer(*job,replace);
        } while (replace && !job->stopping);
    } catch (const std::exception&) {rc=-1;}
    job->stopping=true;
    job->log(5,rc);
    job->finished=true;
}
} // namespace

void other_log(std::uintptr_t callback, Handle id, int event, int a,int b,const char* text,const char* extra) {
    if (callback) reinterpret_cast<OtherFn>(callback)(id,event,a,b,text,extra);
}
Handle create() {return reinterpret_cast<Handle>(new Instance);}
void destroy(Handle id) {delete instance(id);}
bool configure(Settings c) {
    if (!c.first && !c.last) { c.first=9001; c.last=9100; }
    if (!valid_port(c.first) || !valid_port(c.last) || c.last<c.first ||
        c.per_host<0 || c.choke_kib<0 || c.proxy_type<0 || c.proxy_type>2 ||
        (c.proxy_type && (c.proxy.empty() || !valid_port(c.proxy_port)))) return false;
    std::lock_guard lock(config_mutex);
    defaults=std::move(c);
    return true;
}
bool test_proxy(std::string_view host,int port) noexcept {
    try {
        const auto cfg=settings();
        if (!cfg.proxy_type || !valid_port(port) || host.empty() || host.size()>255 ||
            host.find_first_of("\r\n")!=host.npos) return false;
        if (cfg.proxy_type==1) return probe<lt::http_stream>(cfg,host,port);
        return probe<lt::socks5_stream>(cfg,host,port);
    } catch (...) {return false;}
}
bool start(Handle id,Request task) {
    if (!id) return false;
    auto& owner=*instance(id);
    std::lock_guard lock(owner.mutex);
    // Legacy command acknowledges the request even when one is already running.
    if (owner.job && !owner.job->finished) return true;
    if (owner.worker.joinable()) owner.worker.join();
    auto job=std::make_shared<Job>();
    job->cfg=settings();
    job->control.down=owner.down;
    job->control.up=owner.up;
    job->control.maximum=task.maximum>0 ? task.maximum : 10;
    job->number=id;
    job->task=std::move(task);
    owner.worker=std::thread(work,job);
    owner.job=std::move(job);
    return true;
}
bool pause(Handle id) {
    auto j=current(id);
    if (!j || !j->active()) return false;
    std::lock_guard lock(j->mutex);
    if (j->control.paused) return false;
    return j->control.paused=true;
}
bool resume(Handle id, Bytes data) {
    auto j=current(id);
    if (!j || !j->active()) return false;
    std::lock_guard lock(j->mutex);
    if (!j->control.paused) return false;
    j->control.paused=false;
    if (!data.empty()) j->control.replacement=std::move(data);
    return true;
}
bool stop(Handle id) {
    auto j=current(id);
    if (!j) return false;
    j->stopping=true;
    return true;
}
bool stopped(Handle id) {
    auto j=current(id);
    return !j || j->stopping;
}
bool add(Handle id,std::string host,int port) {
    const auto j=current(id);
    if (!j || !j->active()) return false;
    lt::tcp::endpoint ep;
    if (!host.empty()) {
        if (!valid_port(port)) return false;
        ep={boost::asio::ip::make_address(host),static_cast<unsigned short>(port)};
    }
    std::lock_guard lock(j->mutex);
    if (!host.empty()) j->control.peers.push_back(ep);
    if (j->control.maximum<INT32_MAX) ++j->control.maximum;
    return true;
}
bool reduce(Handle id) {
    auto j=current(id);
    if (!j || !j->active()) return false;
    std::lock_guard lock(j->mutex);
    if (j->control.maximum<=1) return false;
    --j->control.maximum;
    return true;
}
bool tracker(Handle id,std::string url,int port) {
    auto j=current(id);
    if (!j || !j->active() || url.empty() || !valid_port(port)) return false;
    if (url.find("://")==url.npos) url="http://"+url+":"+std::to_string(port)+"/announce";
    std::lock_guard lock(j->mutex);
    j->control.trackers.push_back(std::move(url));
    return true;
}
bool limit(Handle id,bool up,int bytes) {
    if (!id || bytes<0) return false;
    auto& owner=*instance(id);
    std::lock_guard lock(owner.mutex);
    (up?owner.up:owner.down)=bytes;
    if (auto j=owner.job) {
        std::lock_guard inner(j->mutex);
        (up?j->control.up:j->control.down)=bytes;
    }
    return true;
}
int rate(Handle id,bool up) {
    auto j=current(id);
    if (!j) return 0;
    return static_cast<int>((std::min<std::int64_t>)(INT32_MAX,(up?j->up:j->down).exchange(0)));
}
bool snapshot(Handle id,Bytes& data) {
    auto j=current(id);
    if (!j) return false;
    std::shared_ptr<Meta> meta;
    Pieces pieces;
    {
        std::lock_guard lock(j->mutex);
        meta=j->meta;
        pieces=j->pieces;
    }
    if (meta) data=meta->encode(pieces);
    return true;
}
}
