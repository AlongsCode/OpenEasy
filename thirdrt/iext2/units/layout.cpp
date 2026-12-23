#include "scene.hpp"
#include <set>
namespace iext2 {
namespace {
// 旧布局中的资源指针只用作 32 位重定位键。存档和内存对象均不保存本进程地址。
struct Resource {
    int kind{}, key{}, size{}, references{};
    edk::bytes bytes;
    std::vector<Frame> frames;
};
struct ResourceRefs {
    int font{}, current{}, original{}, destroy{}, collision{};
};
void save_string(edk::archive_writer &out, const std::string &value) {
    out << edk::bytes_view(reinterpret_cast<const uint8_t *>(value.data()), value.size());
}
std::string load_string(edk::archive_reader &in) {
    edk::bytes b;
    in >> b;
    return std::string(b.begin(), b.end());
}
void check(bool ok) {
    if (!ok)
        throw edk::archive_error("Invalid iext2 animation layout");
}
void save_frame_set(edk::archive_writer &out, const std::vector<Frame> &frames) {
    int w = frames.empty() ? 0 : frames[0].image->width(), h = frames.empty() ? 0 : frames[0].image->height();
    out << 1 << w << h << int(frames.size());
    for (auto &f : frames) {
        out << f.key << f.delay;
        auto pixels = f.image->pixels(f.index, w, h);
        out.write_raw(pixels);
    }
}
std::vector<Frame> load_frame_set(edk::archive_reader &in) {
    int v, w, h, n;
    in >> v >> w >> h >> n;
    check(v >= 0 && v <= 1 && w >= 0 && h >= 0 && n >= 0);
    uint64_t size = uint64_t(w) * h * 4;
    check(!n || (w && h && size <= UINT_MAX - 54 && uint64_t(n) <= in.remaining() / (8 + size)));
    std::vector<Frame> frames;
    for (int i = 0; i < n; ++i) {
        int key, delay;
        in >> key >> delay;
        auto data = in.read_raw(static_cast<size_t>(size));
        BITMAPFILEHEADER f{};
        f.bfType = 0x4d42;
        f.bfOffBits = 54;
        f.bfSize = 54 + DWORD(size);
        BITMAPINFOHEADER bi{sizeof bi, w, -h, 1, 32, BI_RGB};
        edk::bytes bmp;
        edk::archive_writer out(bmp);
        out.write_raw({reinterpret_cast<const uint8_t *>(&f), sizeof f});
        out.write_raw({reinterpret_cast<const uint8_t *>(&bi), sizeof bi});
        out.write_raw(data);
        auto image = std::make_shared<Image>(bmp);
        check(image->valid());
        frames.push_back({image, 0, key, delay});
    }
    return frames;
}
int resource(std::vector<Resource> &resources, const edk::bytes &data) {
    if (data.empty())
        return 0;
    int key = 1 + int(resources.size());
    resources.push_back({1, key, int(data.size()), 1, data, {}});
    return key;
}
} // namespace
edk::bytes Scene::layout() {
    edk::bytes bytes;
    edk::archive_writer out(bytes);
    box.archive(nullptr, &out);
    out << 1 << next_id << int(objects.size());
    std::vector<Resource> resources;
    for (auto &[id, p] : objects) {
        ResourceRefs refs{};
        refs.font = resource(resources, p->font);
        if (!p->frames.empty()) {
            refs.original = refs.current = 1 + int(resources.size());
            resources.push_back({0, refs.original, 0, 2, {}, p->frames});
        }
        refs.destroy = resource(resources, p->destroy_sound);
        refs.collision = resource(resources, p->collision_sound);
        out << 1 << id << p->type << p->x << p->y << int(p->visible) << p->color << refs.font << refs.current
            << refs.original << p->frame << p->delay << p->iterations << p->trend << p->depth << p->light
            << p->alpha << p->zoom_x << p->zoom_y << p->layer << p->angle << int(p->follow) << p->flip
            << refs.destroy << int(p->destroy_sound.size()) << int(p->collide) << refs.collision
            << int(p->collision_sound.size());
        save_string(out, p->text);
        save_string(out, p->extra);
    }
    out << int(resources.size());
    for (auto &res : resources) {
        out << res.kind << res.key << res.size << res.references;
        if (res.kind == 1)
            out.write_raw(res.bytes);
        else
            save_frame_set(out, res.frames);
    }
    return bytes;
}
bool Scene::restore(edk::bytes_view bytes) {
    try {
        edk::archive_reader in(bytes);
        CartoonBox props;
        props.archive(&in, nullptr);
        int ver, next, count;
        in >> ver >> next >> count;
        check(ver >= 0 && ver <= 1 && next > 0 && count >= 0 && size_t(count) <= in.remaining() / 100);
        std::map<int, std::shared_ptr<Sprite>> loaded;
        std::map<int, ResourceRefs> refs;
        std::map<int, Resource> pool;
        for (int j = 0; j < count; ++j) {
            auto p = std::make_shared<Sprite>();
            int ov, vis, follow, collide, dlen, clen;
            ResourceRefs ref;
            in >> ov >> p->id >> p->type >> p->x >> p->y >> vis >> p->color >> ref.font >> ref.current >>
                ref.original >> p->frame >> p->delay >> p->iterations >> p->trend >> p->depth >> p->light >>
                p->alpha >> p->zoom_x >> p->zoom_y >> p->layer >> p->angle >> follow >> p->flip >> ref.destroy >>
                dlen >> collide >> ref.collision >> clen;
            check(ov >= 0 && ov <= 1 && p->id > 0 && p->id < next && std::isfinite(p->x) && std::isfinite(p->y));
            p->visible = vis;
            p->follow = follow;
            p->collide = collide;
            p->text = load_string(in);
            p->extra = load_string(in);
            check(loaded.emplace(p->id, p).second);
            refs.emplace(p->id, ref);
        }
        int n;
        in >> n;
        check(n >= 0 && size_t(n) <= in.remaining() / 16);
        for (int i = 0; i < n; ++i) {
            Resource res;
            in >> res.kind >> res.key >> res.size >> res.references;
            check(res.size >= 0);
            if (res.kind == 1) {
                auto b = in.read_raw(res.size);
                res.bytes = edk::bytes(b.data(), b.size());
            } else {
                check(res.kind == 0);
                res.frames = load_frame_set(in);
            }
            if (res.key)
                check(pool.emplace(res.key, std::move(res)).second);
        }
        for (auto &[id, p] : loaded) {
            auto &ref = refs.at(id);
            for (auto [key, dst] : {std::pair{ref.font, &p->font},
                                    {ref.destroy, &p->destroy_sound},
                                    {ref.collision, &p->collision_sound}}) {
                if (key) {
                    auto &res = pool.at(key);
                    check(res.kind == 1);
                    *dst = res.bytes;
                }
            }
            if (auto key = ref.current ? ref.current : ref.original) {
                auto &res = pool.at(key);
                check(res.kind == 0);
                p->frames = res.frames;
            }
        }
        check(!in.remaining());
        props.num(CartoonBox::Border) = box.num(CartoonBox::Border);
        box.props = std::move(props.props);
        box.version = props.version;
        objects.swap(loaded);
        next_id = next;
        box.apply(-1);
        return true;
    } catch (const std::exception &) {
        return false;
    }
}
} // namespace iext2
